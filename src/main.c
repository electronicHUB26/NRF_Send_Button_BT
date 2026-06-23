/*
 * BLE Button Remote - XIAO nRF52840
 * Fitur:
 *   - 3 tombol dengan BLE Notification ke HP
 *   - Nama device unik otomatis dari MAC address (SRS_XXXX)
 *   - Service UUID di scan response untuk filter di Flutter
 *   - Auto sleep (System Off) setelah IDLE_TIMEOUT_SEC tidak ada aktivitas
 *   - Wake up via GPIO sense dari tombol mana saja
 *   - Connection interval optimal untuk stabilitas
 *   - LED indicator:
 *       Advertising : kedip cepat (200ms)
 *       Connected   : kedip lambat (3 detik sekali)
 *       System Off  : LED mati total
 */

#include <zephyr/kernel.h>
#include <zephyr/bluetooth/bluetooth.h>
#include <zephyr/bluetooth/hci.h>
#include <zephyr/bluetooth/conn.h>
#include <zephyr/bluetooth/uuid.h>
#include <zephyr/bluetooth/gatt.h>
#include <zephyr/drivers/gpio.h>
#include <zephyr/sys/poweroff.h>
#include <zephyr/logging/log.h>
#include <hal/nrf_gpio.h>

LOG_MODULE_REGISTER(ble_btn, LOG_LEVEL_INF);

/* ============================================================
 * KONFIGURASI
 * ============================================================ */
#define IDLE_TIMEOUT_SEC    300   /* System Off setelah 5 menit idle */
#define ADV_TIMEOUT_SEC     180   /* Stop advertising jika tidak ada yang connect */
#define DEBOUNCE_MS          80   /* Debounce tombol */

/* LED blink interval */
#define LED_ADV_ON_MS       100   /* Advertising: nyala 100ms  */
#define LED_ADV_OFF_MS      100   /* Advertising: mati 100ms → kedip cepat 200ms */
#define LED_CONN_ON_MS      100   /* Connected: nyala 100ms */
#define LED_CONN_OFF_MS    2900   /* Connected: mati 2900ms → kedip setiap 3 detik */

/* ============================================================
 * LED
 * LED bawaan XIAO nRF52840 terhubung ke P0.26 (active LOW)
 * ============================================================ */
#define LED_PIN     NRF_GPIO_PIN_MAP(0, 26)

typedef enum {
    LED_MODE_OFF,
    LED_MODE_ADVERTISING,
    LED_MODE_CONNECTED,
} led_mode_t;

static led_mode_t led_mode = LED_MODE_OFF;
static struct k_work_delayable led_work;

/* ============================================================
 * DEBOUNCE - per tombol
 * ============================================================ */
static int64_t btn1_last_press = 0;
static int64_t btn2_last_press = 0;
static int64_t btn3_last_press = 0;

/* ============================================================
 * BLE UUID
 * Service  : 12345678-1234-5678-1234-56789abcdef0
 * Button   : 12345678-1234-5678-1234-56789abcdef1
 * Battery  : 12345678-1234-5678-1234-56789abcdef2
 * ============================================================ */
#define BT_UUID_BTN_SERVICE \
    BT_UUID_DECLARE_128(BT_UUID_128_ENCODE(0x12345678, 0x1234, 0x5678, 0x1234, 0x56789abcdef0))
#define BT_UUID_BTN_CHAR \
    BT_UUID_DECLARE_128(BT_UUID_128_ENCODE(0x12345678, 0x1234, 0x5678, 0x1234, 0x56789abcdef1))
#define BT_UUID_BATT_CHAR \
    BT_UUID_DECLARE_128(BT_UUID_128_ENCODE(0x12345678, 0x1234, 0x5678, 0x1234, 0x56789abcdef2))

/* ============================================================
 * DEVICE NAME - dibuat dinamis dari MAC address
 * Format: SRS_XXXX (4 digit terakhir MAC)
 * ============================================================ */
static char device_name[12];

/* ============================================================
 * ADVERTISING DATA
 * ============================================================ */
#define BTN_SERVICE_UUID_ADV                              \
    0xf0, 0xde, 0xbc, 0x9a, 0x78, 0x56, 0x34, 0x12,    \
    0x78, 0x56, 0x34, 0x12, 0x78, 0x56, 0x34, 0x12

static struct bt_data ad_data[2];

static const struct bt_data sd_data[] = {
    BT_DATA_BYTES(BT_DATA_UUID128_ALL, BTN_SERVICE_UUID_ADV),
};

/* ============================================================
 * GPIO - TOMBOL
 * XIAO nRF52840: D0=P0.02, D1=P0.03, D2=P0.28
 * ============================================================ */
static const struct gpio_dt_spec btn1 = GPIO_DT_SPEC_GET(DT_ALIAS(sw0), gpios);
static const struct gpio_dt_spec btn2 = GPIO_DT_SPEC_GET(DT_ALIAS(sw1), gpios);
static const struct gpio_dt_spec btn3 = GPIO_DT_SPEC_GET(DT_ALIAS(sw2), gpios);

static struct gpio_callback btn1_cb, btn2_cb, btn3_cb;

/* ============================================================
 * STATE
 * ============================================================ */
static struct bt_conn *current_conn = NULL;
static bool notify_enabled = false;
static uint8_t btn_value = 0x00;
static uint8_t batt_level = 100;

static struct k_work_delayable idle_work;
static struct k_work_delayable adv_timeout_work;

/* ============================================================
 * FORWARD DECLARATIONS
 * ============================================================ */
static void reset_idle_timer(void);
static void idle_timeout_handler(struct k_work *work);
static void adv_timeout_handler(struct k_work *work);
static void enter_system_off(void);
static void led_set_mode(led_mode_t mode);

/* ============================================================
 * LED - menggunakan nrf_gpio langsung (tanpa device tree)
 * LED XIAO nRF52840 active LOW: set 0 = nyala, set 1 = mati
 * ============================================================ */
static void led_init(void)
{
    nrf_gpio_cfg_output(LED_PIN);
    nrf_gpio_pin_set(LED_PIN); /* mati dulu (active LOW) */
}

static void led_on(void)
{
    nrf_gpio_pin_clear(LED_PIN); /* active LOW → clear = nyala */
}

static void led_off(void)
{
    nrf_gpio_pin_set(LED_PIN); /* active LOW → set = mati */
}

static void led_work_handler(struct k_work *work)
{
    static bool is_on = false;

    switch (led_mode) {
    case LED_MODE_OFF:
        led_off();
        return; /* tidak reschedule */

    case LED_MODE_ADVERTISING:
        is_on = !is_on;
        is_on ? led_on() : led_off();
        k_work_reschedule(&led_work,
                          is_on ? K_MSEC(LED_ADV_ON_MS) : K_MSEC(LED_ADV_OFF_MS));
        break;

    case LED_MODE_CONNECTED:
        is_on = !is_on;
        is_on ? led_on() : led_off();
        k_work_reschedule(&led_work,
                          is_on ? K_MSEC(LED_CONN_ON_MS) : K_MSEC(LED_CONN_OFF_MS));
        break;
    }
}

static void led_set_mode(led_mode_t mode)
{
    led_mode = mode;
    k_work_cancel_delayable(&led_work);

    if (mode == LED_MODE_OFF) {
        led_off();
        return;
    }

    k_work_schedule(&led_work, K_NO_WAIT);
}

/* ============================================================
 * GATT CALLBACKS
 * ============================================================ */
static void btn_ccc_changed(const struct bt_gatt_attr *attr, uint16_t value)
{
    notify_enabled = (value == BT_GATT_CCC_NOTIFY);
    LOG_INF("Button notification: %s", notify_enabled ? "ENABLED" : "DISABLED");
}

static ssize_t read_batt(struct bt_conn *conn, const struct bt_gatt_attr *attr,
                         void *buf, uint16_t len, uint16_t offset)
{
    return bt_gatt_attr_read(conn, attr, buf, len, offset,
                             &batt_level, sizeof(batt_level));
}

/* ============================================================
 * GATT SERVICE DEFINITION
 * ============================================================ */
BT_GATT_SERVICE_DEFINE(btn_svc,
    BT_GATT_PRIMARY_SERVICE(BT_UUID_BTN_SERVICE),
    BT_GATT_CHARACTERISTIC(BT_UUID_BTN_CHAR,
                           BT_GATT_CHRC_NOTIFY,
                           BT_GATT_PERM_NONE,
                           NULL, NULL, &btn_value),
    BT_GATT_CCC(btn_ccc_changed, BT_GATT_PERM_READ | BT_GATT_PERM_WRITE),
    BT_GATT_CHARACTERISTIC(BT_UUID_BATT_CHAR,
                           BT_GATT_CHRC_READ,
                           BT_GATT_PERM_READ,
                           read_batt, NULL, &batt_level),
);

/* ============================================================
 * KIRIM NOTIFIKASI TOMBOL
 * ============================================================ */
static void send_button_notify(uint8_t btn_id)
{
    if (!current_conn || !notify_enabled) {
        LOG_WRN("Not Connected or Notify Disabled");
        return;
    }
    btn_value = btn_id;
    int err = bt_gatt_notify(current_conn, &btn_svc.attrs[1],
                             &btn_value, sizeof(btn_value));
    if (err) {
        LOG_ERR("Notify gagal (err %d)", err);
    } else {
        LOG_INF("Tombol %d dikirim ke HP", btn_id);
    }
}

/* ============================================================
 * IDLE TIMER
 * ============================================================ */
static void reset_idle_timer(void)
{
    k_work_reschedule(&idle_work, K_SECONDS(IDLE_TIMEOUT_SEC));
}

/* ============================================================
 * MASUK SYSTEM OFF
 * ============================================================ */
static void enter_system_off(void)
{
    LOG_INF("Masuk System Off...");
    LOG_INF("Tekan tombol untuk wake up.");
    k_sleep(K_MSEC(100));

    /* Matikan LED */
    led_set_mode(LED_MODE_OFF);
    k_sleep(K_MSEC(50));

    /* Konfigurasi GPIO sense untuk wake-up */
    nrf_gpio_cfg_sense_input(NRF_GPIO_PIN_MAP(0, 2),
                             NRF_GPIO_PIN_PULLUP,
                             NRF_GPIO_PIN_SENSE_LOW);
    nrf_gpio_cfg_sense_input(NRF_GPIO_PIN_MAP(0, 3),
                             NRF_GPIO_PIN_PULLUP,
                             NRF_GPIO_PIN_SENSE_LOW);
    nrf_gpio_cfg_sense_input(NRF_GPIO_PIN_MAP(0, 28),
                             NRF_GPIO_PIN_PULLUP,
                             NRF_GPIO_PIN_SENSE_LOW);

    sys_poweroff();
}

/* ============================================================
 * IDLE TIMEOUT → SYSTEM OFF
 * ============================================================ */
static void idle_timeout_handler(struct k_work *work)
{
    LOG_INF("Idle timeout %d detik!", IDLE_TIMEOUT_SEC);

    if (current_conn) {
        bt_conn_disconnect(current_conn, BT_HCI_ERR_REMOTE_USER_TERM_CONN);
        k_sleep(K_MSEC(200));
    }

    bt_le_adv_stop();
    k_sleep(K_MSEC(100));

    enter_system_off();
}

/* ============================================================
 * ADV TIMEOUT → SYSTEM OFF
 * ============================================================ */
static void adv_timeout_handler(struct k_work *work)
{
    if (current_conn == NULL) {
        LOG_INF("Tidak ada yang connect dalam %ds.", ADV_TIMEOUT_SEC);
        bt_le_adv_stop();
        k_sleep(K_MSEC(100));
        enter_system_off();
    }
}

/* ============================================================
 * BUTTON DEBOUNCE
 * ============================================================ */
static bool debounce_check_btn(int64_t *last_time)
{
    int64_t now = k_uptime_get();
    if ((now - *last_time) < DEBOUNCE_MS) {
        return false;
    }
    *last_time = now;
    return true;
}

/* ============================================================
 * BUTTON INTERRUPT HANDLERS
 * ============================================================ */
static void btn1_handler(const struct device *dev, struct gpio_callback *cb, uint32_t pins)
{
    if (!debounce_check_btn(&btn1_last_press)) return;
    if (gpio_pin_get_dt(&btn1) != 1) return;
    LOG_INF("Tombol 1 ditekan");
    reset_idle_timer();
    send_button_notify(0x01);
}

static void btn2_handler(const struct device *dev, struct gpio_callback *cb, uint32_t pins)
{
    if (!debounce_check_btn(&btn2_last_press)) return;
    if (gpio_pin_get_dt(&btn2) != 1) return;
    LOG_INF("Tombol 2 ditekan");
    reset_idle_timer();
    send_button_notify(0x02);
}

static void btn3_handler(const struct device *dev, struct gpio_callback *cb, uint32_t pins)
{
    if (!debounce_check_btn(&btn3_last_press)) return;
    if (gpio_pin_get_dt(&btn3) != 1) return;
    LOG_INF("Tombol 3 ditekan");
    reset_idle_timer();
    send_button_notify(0x03);
}

/* ============================================================
 * INISIALISASI TOMBOL
 * ============================================================ */
static int init_buttons(void)
{
    if (!gpio_is_ready_dt(&btn1)) { LOG_ERR("BTN1 tidak siap"); return -1; }
    gpio_pin_configure_dt(&btn1, GPIO_INPUT | GPIO_PULL_UP);
    gpio_pin_interrupt_configure_dt(&btn1, GPIO_INT_EDGE_TO_ACTIVE);
    gpio_init_callback(&btn1_cb, btn1_handler, BIT(btn1.pin));
    gpio_add_callback(btn1.port, &btn1_cb);

    if (!gpio_is_ready_dt(&btn2)) { LOG_ERR("BTN2 tidak siap"); return -1; }
    gpio_pin_configure_dt(&btn2, GPIO_INPUT | GPIO_PULL_UP);
    gpio_pin_interrupt_configure_dt(&btn2, GPIO_INT_EDGE_TO_ACTIVE);
    gpio_init_callback(&btn2_cb, btn2_handler, BIT(btn2.pin));
    gpio_add_callback(btn2.port, &btn2_cb);

    if (!gpio_is_ready_dt(&btn3)) { LOG_ERR("BTN3 tidak siap"); return -1; }
    gpio_pin_configure_dt(&btn3, GPIO_INPUT | GPIO_PULL_UP);
    gpio_pin_interrupt_configure_dt(&btn3, GPIO_INT_EDGE_TO_ACTIVE);
    gpio_init_callback(&btn3_cb, btn3_handler, BIT(btn3.pin));
    gpio_add_callback(btn3.port, &btn3_cb);

    LOG_INF("3 tombol siap");
    return 0;
}

/* ============================================================
 * SET NAMA UNIK DARI MAC ADDRESS
 * ============================================================ */
static void set_unique_device_name(void)
{
    bt_addr_le_t addr;
    size_t count = 1;

    bt_id_get(&addr, &count);

    snprintf(device_name, sizeof(device_name),
             "SRS_%02X%02X",
             addr.a.val[1],
             addr.a.val[0]);

    bt_set_name(device_name);
    LOG_INF("Device name: %s", device_name);
    LOG_INF("MAC: %02X:%02X:%02X:%02X:%02X:%02X",
            addr.a.val[5], addr.a.val[4], addr.a.val[3],
            addr.a.val[2], addr.a.val[1], addr.a.val[0]);
}

/* ============================================================
 * SIAPKAN ADVERTISING DATA
 * ============================================================ */
static void prepare_adv_data(void)
{
    static uint8_t flags = BT_LE_AD_GENERAL | BT_LE_AD_NO_BREDR;
    ad_data[0].type     = BT_DATA_FLAGS;
    ad_data[0].data_len = 1;
    ad_data[0].data     = &flags;

    ad_data[1].type     = BT_DATA_NAME_COMPLETE;
    ad_data[1].data_len = strlen(device_name);
    ad_data[1].data     = (const uint8_t *)device_name;
}

/* ============================================================
 * BLE CONNECTION CALLBACKS
 * ============================================================ */
static void connected(struct bt_conn *conn, uint8_t err)
{
    if (err) {
        LOG_ERR("Connect gagal (err %u)", err);
        return;
    }
    current_conn = bt_conn_ref(conn);
    LOG_INF("Connected! Device: %s", device_name);

    k_work_cancel_delayable(&adv_timeout_work);

    /* LED: connected mode */
    led_set_mode(LED_MODE_CONNECTED);

    /* Connection parameter optimal */
    struct bt_le_conn_param param = {
        .interval_min = 0x00A0, /* 200ms */
        .interval_max = 0x01F4, /* 500ms */
        .latency = 2,
        .timeout = 1000,        /* 10 detik */
    };
    bt_conn_le_param_update(conn, &param);

    reset_idle_timer();
}

static void disconnected(struct bt_conn *conn, uint8_t reason)
{
    LOG_INF("Disconnected (reason 0x%02x)", reason);

    if (current_conn) {
        bt_conn_unref(current_conn);
        current_conn = NULL;
    }
    notify_enabled = false;
    k_work_cancel_delayable(&idle_work);

    /* Delay sebelum re-advertising */
    k_sleep(K_MSEC(500));

    /* LED: advertising mode */
    led_set_mode(LED_MODE_ADVERTISING);

    struct bt_le_adv_param param = {
        .id = BT_ID_DEFAULT,
        .sid = 0,
        .secondary_max_skip = 0,
        .options = BT_LE_ADV_OPT_CONNECTABLE,
        .interval_min = BT_GAP_ADV_FAST_INT_MIN_2,
        .interval_max = BT_GAP_ADV_FAST_INT_MAX_2,
        .peer = NULL,
    };

    int ret = bt_le_adv_start(&param, ad_data, ARRAY_SIZE(ad_data),
                               sd_data, ARRAY_SIZE(sd_data));
    if (ret == 0) {
        LOG_INF("Re-advertising... (timeout %ds)", ADV_TIMEOUT_SEC);
        k_work_schedule(&adv_timeout_work, K_SECONDS(ADV_TIMEOUT_SEC));
    }
}

BT_CONN_CB_DEFINE(conn_callbacks) = {
    .connected    = connected,
    .disconnected = disconnected,
};

/* ============================================================
 * MAIN
 * ============================================================ */
int main(void)
{
    int err;

    LOG_INF("=============================");
    LOG_INF("  BLE Button Remote - Boot   ");
    LOG_INF("=============================");

    /* Init LED */
    led_init();
    k_work_init_delayable(&led_work, led_work_handler);

    /* Init tombol */
    err = init_buttons();
    if (err) {
        LOG_ERR("Gagal init tombol!");
        return err;
    }

    /* Init work items */
    k_work_init_delayable(&idle_work, idle_timeout_handler);
    k_work_init_delayable(&adv_timeout_work, adv_timeout_handler);

    /* Init Bluetooth */
    err = bt_enable(NULL);
    if (err) {
        LOG_ERR("bt_enable gagal (err %d)", err);
        return err;
    }
    LOG_INF("Bluetooth active");

    /* Set nama unik dari MAC address */
    set_unique_device_name();

    /* Siapkan advertising data */
    prepare_adv_data();

    /* Mulai advertising */
    struct bt_le_adv_param adv_param = {
        .id = BT_ID_DEFAULT,
        .sid = 0,
        .secondary_max_skip = 0,
        .options = BT_LE_ADV_OPT_CONNECTABLE,
        .interval_min = BT_GAP_ADV_FAST_INT_MIN_2,
        .interval_max = BT_GAP_ADV_FAST_INT_MAX_2,
        .peer = NULL,
    };

    err = bt_le_adv_start(&adv_param, ad_data, ARRAY_SIZE(ad_data),
                           sd_data, ARRAY_SIZE(sd_data));
    if (err) {
        LOG_ERR("Advertising gagal (err %d)", err);
        return err;
    }

    LOG_INF("Advertising... nama: \"%s\"", device_name);
    LOG_INF("Auto sleep in %ds if not connected", ADV_TIMEOUT_SEC);

    /* LED: advertising mode - kedip cepat */
    led_set_mode(LED_MODE_ADVERTISING);

    /* Jadwalkan adv timeout */
    k_work_schedule(&adv_timeout_work, K_SECONDS(ADV_TIMEOUT_SEC));

    /* Loop utama */
    while (1) {
        k_sleep(K_FOREVER);
    }

    return 0;
}
