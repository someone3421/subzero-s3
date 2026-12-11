# SubZero-S3 // Multi-Protocol Wireless CyberDeck

A pocket-sized, multi-band RF, NFC, IR, HID, and LAN security research multitool built on the **ESP32-S3 (N16R8)**. Designed with a custom 128x64 OLED HUD, non-blocking tactile haptics, and persistent NVS XP progression (`CyberPet`).

## Core Capabilities

- **NFC / RFID (`PN532`):** Read, inspect, and authenticate 13.56 MHz tags via I2C.
- **Sub-GHz RF (`CC1101`):** 433 MHz signal reception and spectrum analysis over SPI.
- **2.4 GHz Transceiver (`NRF24L01+`):** 2.4 GHz packet sniffing and wireless diagnostics over SPI.
- **Infrared (`IR TX/RX`):** Capture and replay IR remote signals (`GPIO 7` / `GPIO 16`).
- **USB HID Key Vault:** Emulate a USB keyboard for personal automation and authorized workflow macros.
- **LAN Pager & Web Dashboard:** Local network UDP messaging on port `4210` and a local status page on port `80`.
- **GPS Telemetry (`NEO-6M`):** Real-time NMEA coordinate and satellite tracking over UART.
- **Tactile Haptics & CyberPet XP:** Non-blocking vibration feedback (`GPIO 14`) and NVS-saved leveling system displayed on the top HUD bar.

## Hardware & Pinout

| Module | Interface | ESP32-S3 Pin(s) | Notes |
| :--- | :--- | :--- | :--- |
| **SH1106G OLED (128x64)** | I2C (`0x3C`) | `SDA: GPIO 8`, `SCL: GPIO 9` | Primary UI & status HUD |
| **PN532 NFC/RFID** | I2C | `SDA: GPIO 8`, `SCL: GPIO 9` | Shared I2C bus |
| **CC1101 (433 MHz)** | SPI | Standard SPI bus | Sub-GHz transceiver |
| **NRF24L01+ (2.4 GHz)** | SPI | Standard SPI bus | 2.4 GHz transceiver |
| **MicroSD Card** | HSPI | Dedicated HSPI pins | Logging & dumps |
| **NEO-6M GPS** | UART | Hardware Serial RX/TX | NMEA parser |
| **IR TX / RX** | Digital GPIO | `GPIO 7`, `GPIO 16` | Remote capture & replay |
| **Coin Vibration Motor** | Digital GPIO | `GPIO 14` | Non-blocking haptic pulse engine |
| **Onboard RGB LED** | NeoPixel | `GPIO 48` | Status indicator |

## Setup & Flashing

1. Install the ESP32 core in Arduino IDE and select **ESP32S3 Dev Module** (`16MB Flash`, `OPI PSRAM`).
2. Install `Adafruit GFX Library`, `Adafruit SH110X`, `Adafruit PN532`, `SmartRC-CC1101-Driver-Lib`, `RF24`, `IRremoteESP8266`, `TinyGPSPlus`, and `Adafruit NeoPixel`.
3. Replace placeholder Wi-Fi credentials, HID payloads, and NFC UIDs in your sketch before flashing.
4. Connect over USB-C, compile, and upload.

## Legal Disclaimer & Terms of Use

1. **Educational & Research Purpose Only:** This hardware design, firmware, and documentation are provided strictly for educational purposes, personal electronics experimentation, hardware prototyping, and authorized security auditing.
2. **Authorization Required:** You must only use this software and hardware on devices, networks, RFID/NFC tags, and radio frequencies that you personally own or have explicit, written permission from the owner to test. Unauthorized access, interception, jamming, replay attacks, or interference with computer systems, access control systems, or wireless communications is illegal under applicable local and international laws.
3. **Radio Frequency (RF) Compliance:** Transmitting on Sub-GHz (e.g., 433 MHz) or 2.4 GHz bands is subject to national telecommunications regulations. Users are solely responsible for ensuring their hardware configuration, transmit power, duty cycle, and operating frequencies comply with local wireless licensing laws.
4. **No Warranty & Limitation of Liability:** This project is provided **"AS IS"**, without warranty of any kind, express or implied. In no event shall the author(s) or contributor(s) be held liable for any direct, indirect, incidental, consequential, or legal damages, data loss, hardware damage, or unlawful actions resulting from the use, misuse, or inability to use this code or hardware schematics. By downloading, compiling, or using this repository, you accept full personal and legal responsibility for your actions.

## License

Released under the [MIT License](LICENSE).
