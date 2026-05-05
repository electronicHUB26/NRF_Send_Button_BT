# 📡 NRF_SEND_BTN — BLE Button Data Sender

[![Zephyr RTOS](https://img.shields.io/badge/Zephyr-RTOS-blue?logo=zephyrproject)](https://zephyrproject.org/)
[![nRF52840](https://img.shields.io/badge/Nordic-nRF52840-orange)](https://www.nordicsemi.com/)
[![BLE](https://img.shields.io/badge/Wireless-BLE%205.0-blueviolet)]()
[![License: MIT](https://img.shields.io/badge/License-MIT-green.svg)](LICENSE)

A Zephyr-based firmware for the **Seeed XIAO nRF52840** that sends data over **Bluetooth Low Energy (BLE)** whenever a button is pressed. Ideal for simple wireless trigger applications.

---

## 📋 Table of Contents

- [Overview](#-overview)
- [Hardware Requirements](#-hardware-requirements)
- [Software Requirements](#-software-requirements)
- [Project Structure](#-project-structure)
- [Getting Started](#-getting-started)
- [How to Use](#-how-to-use)
- [BLE Configuration](#-ble-configuration)
- [Troubleshooting](#-troubleshooting)
- [License](#-license)

---

## 🔍 Overview

This firmware enables the Seeed XIAO nRF52840 to act as a BLE peripheral. When the onboard or external button is pressed, it transmits a data packet to a connected BLE central device (e.g., smartphone, PC, or another microcontroller).

**Key Features:**
- BLE notification triggered by button press
- Built on Zephyr RTOS for reliability and portability
- Configurable BLE service and characteristic
- Low power consumption

---

## 🛠 Hardware Requirements

| Component | Details |
|---|---|
| **Board** | Seeed XIAO nRF52840 |
| **Button** | Onboard USER button (or external button on GPIO pin) |
| **Power** | USB-C or 3.7V LiPo battery |
| **Optional** | USB-C cable for flashing and serial monitor |

### Pin Configuration

| Function | Pin |
|---|---|
| Button Input | `D0` / `P0.02` \| `D1` / `P0.03` \| `D2` / `P0.28` (default) |
| Status LED | Onboard RGB LED |
 
---

## 💻 Software Requirements

| Tool | Version | Link |
|---|---|---|
| **nRF Connect SDK** | v2.5.0 or later | [Download](https://www.nordicsemi.com/Products/Development-software/nRF-Connect-SDK) |
| **VS Code** | Latest | [Download](https://code.visualstudio.com/) |
| **nRF Connect for VS Code** | Latest | [Extension](https://marketplace.visualstudio.com/items?itemName=nordic-semiconductor.nrf-connect) |
| **nRF Connect for Mobile** | Latest | [iOS](https://apps.apple.com/app/nrf-connect-for-mobile/id1054362403) / [Android](https://play.google.com/store/apps/details?id=no.nordicsemi.android.mcp) |

---

## 📁 Project Structure

```
NRF_SEND_BTN/
├── src/
│   └── main.c              # Main application logic
├── build/                  # Auto-generated build files (do not edit)
├── CMakeLists.txt          # CMake build configuration
├── prj.conf                # Zephyr project configuration (BLE, GPIO, etc.)
└── xiao_ble.overlay        # Board-specific device tree overlay
```

---

## 🚀 Getting Started

### 1. Clone the Repository

```bash
git clone https://github.com/your-username/NRF_SEND_BTN.git
cd NRF_SEND_BTN
```

### 2. Open in VS Code

Open the folder in VS Code with the **nRF Connect** extension installed.

```bash
code .
```

### 3. Build the Firmware

Using the **nRF Connect for VS Code** extension:

1. Open the **nRF Connect** panel in the sidebar
2. Click **"Add Build Configuration"**
3. Select board: `xiao_ble` (Seeed XIAO nRF52840)
4. Click **"Build"**

Or via terminal:

```bash
west build -b xiao_ble
```

### 4. Flash to Device

#### Step 1 — Enter Bootloader Mode
Before flashing, the XIAO nRF52840 must be in **bootloader mode**:

1. Connect the board to your PC via **USB-C**
2. **Double-press** the small **RESET button** on the board quickly
3. The onboard LED will pulse **green** — this means bootloader mode is active
4. A new drive called **`XIAO-SENSE`** or **`NRF52BOOT`** will appear in your File Explorer

https://github.com/user-attachments/assets/714162c7-e1c0-4687-ad50-88b885253da8

> ⚠️ If the drive does not appear, try double-pressing faster or slower.

#### Step 2 — Build the Firmware
In the **nRF Connect for VS Code** panel:
1. Click **"Build"** and wait until the build completes successfully
2. Make sure there are no errors in the terminal output

#### Step 3 — Flash the Firmware
After build is successful, click **"Flash"** in the nRF Connect panel,  
or run in terminal:

```bash
west flash
```

The board will automatically reboot and run the new firmware after flashing.

---

## 📲 How to Use

### Step 1 — Power the Device
Connect the XIAO nRF52840 via USB-C or battery. The device will start advertising as a BLE peripheral automatically.

### Step 2 — Connect via BLE
1. Open **nRF Connect for Mobile** on your smartphone
2. Tap **Scan** to discover nearby devices
3. Find **`SRS_XXXX`** in the list and tap **Connect**

### Step 3 — Enable Notifications
1. After connecting, navigate to the **BLE Service**
2. Find the characteristic and tap the **Subscribe / Notify** button (bell icon)

### Step 4 — Press the Button
Press the button on the XIAO nRF52840. You will see the data notification appear in the app in real time.

---

## 📡 BLE Configuration

| Parameter | Value |
|---|---|
| **Device Name** | `NRF_SEND_BTN` |
| **Role** | Peripheral (advertiser) |
| **Service** | Custom / Nordic UART Service (NUS) |
| **Data on Button Press** | `0x01` (or custom payload) |
| **Connection Interval** | Default Zephyr BLE settings |

> ⚙️ BLE settings can be modified in `prj.conf` and `src/main.c`.

---

## 🔧 Troubleshooting

| Problem | Solution |
|---|---|
| Device not found during scan | Make sure device is powered and check if it appears in nRF Connect. Try resetting the board. |
| Flash fails | Ensure the correct COM port is selected. Try entering bootloader mode by double-pressing the reset button. |
| No notification received | Make sure you tapped **Subscribe** on the characteristic before pressing the button. |
| Build error | Verify your nRF Connect SDK version matches the requirement (`v2.5.0+`). |

---

## 📄 License

This project is licensed under the **MIT License** — see the [LICENSE](LICENSE) file for details.

---

## 🙋 Support

If you have any questions or issues, please open an [Issue](https://github.com/your-username/NRF_SEND_BTN/issues) on GitHub.

---

*Made with ❤️ using Zephyr RTOS & Nordic nRF52840*
