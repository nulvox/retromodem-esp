# Hardware & Wiring Guide

You can build **RetroModem-ESP** incrementally: start with just an ESP32-S3 board over USB, add the speaker amplifier when you want to hear the dial tones and handshakes, and wire up the RS-232 transceiver, status LEDs, and OLED display when you're ready to put it in a desktop case or connect a vintage computer.

---

## 1. Parts List

| Component | Recommended Part | What It Does |
| :--- | :--- | :--- |
| **Microcontroller** | **ESP32-S3-WROOM-1** dev board (`N8R2` or `N8R8`) | Runs the modem firmware, Wi-Fi, USB serial port, and audio synthesizer |
| **Speaker Amplifier** | **MAX98357A** I2S Class-D mono amp breakout | Converts digital audio from the ESP32-S3 directly to drive a speaker |
| **Speaker** | 28mm–40mm 4Ω or 8Ω (2W–3W) speaker | Plays the relay click, dial tone, Touch-Tones, and handshake audio |
| **RS-232 Transceiver** | **MAX3243** (or **2× MAX3232**) + DB9 connector | Converts 3.3V signals to real ±10V RS-232 levels for vintage computers |
| **Status Screen (Optional)** | 0.96" or 1.3" **128×64 I2C OLED** (`SSD1306` / `SH1106`) | Shows connection state, speed, Wi-Fi status, and call timer |
| **Front-Panel Lights (Optional)** | 9× 3mm diffused LEDs + 330Ω–1kΩ resistors | Classic front-panel modem indicator strip |

> **Why a MAX3243 (or two MAX3232 chips) instead of a single cheap 4-pin RS-232 module?**  
> Vintage DOS, Amiga, and Macintosh communication programs rely on hardware control lines like **Carrier Detect (`DCD`)**, **Data Terminal Ready (`DTR`)**, **Data Set Ready (`DSR`)**, and **Hardware Flow Control (`RTS`/`CTS`)**. Cheap 4-pin modules only wire `TX` and `RX`, which causes vintage terminal programs to freeze or refuse to dial. Wiring all 8 serial lines makes the modem behave identically to real 1990s hardware.

---

## 2. Wiring Connections

All pin assignments below are compatible with both **N8R2** and **N8R8** ESP32-S3 modules (they avoid the internal flash/PSRAM pins and boot strapping pins).

### Audio Speaker Amplifier (`MAX98357A`)
| MAX98357A Pin | ESP32-S3 Pin | Notes |
| :--- | :---: | :--- |
| **`BCLK`** | `GPIO10` | I2S Bit Clock |
| **`LRC` / `WS`** | `GPIO11` | I2S Word Select / Left-Right Clock |
| **`DIN`** | `GPIO12` | I2S Digital Audio Out |
| **`VIN`** | `5V` (or `3.3V`) | Power for the amplifier |
| **`GND`** | `GND` | Common ground |

---

### OLED Status Display & Optional USRobotics-Style DIP Switch Bank (`I2C`)
| Device / Pin | ESP32-S3 Pin | Notes |
| :--- | :---: | :--- |
| **`SDA`** | `GPIO8` | Shared I2C Data (`0x3C` OLED @ 400 kHz, `0x20` `PCF8574` 8-switch DIP expander) |
| **`SCL`** | `GPIO9` | Shared I2C Clock |
| **`VCC`** | `3.3V` | Power |
| **`GND`** | `GND` | Common ground |

If a **0.96" (`SSD1306`) or 1.3" (`SH1106`) 128×64 monochrome I2C OLED** is connected at address `0x3C`, the firmware automatically detects the controller on boot and refreshes a 3-zone status dashboard at 10 Hz (showing Wi-Fi RSSI signal bars, IPv4 address, active DTE port `RS232`/`USB` and baud rate, connection state banner, remote BBS hostname:port, live `HH:MM:SS` call timer, live `TX`/`RX` byte counters, and active modulation profile).

If an optional **`PCF8574` I2C 8-bit expander** (`0x20`) is wired to an 8-position physical DIP switch bank, the firmware automatically detects it on power-up, `ATZ`, and `AT&F` and applies classic USRobotics Courier switch overrides (`SW1`: `&D2`/`&D0`, `SW2`: `V1`/`V0`, `SW3`: `Q0`/`Q1`, `SW4`: `E1`/`E0`, `SW5`: `S0=1`/`S0=0`, `SW6`: `&C1`/`&C0`, `SW7`: `$NET=1`/`$NET=0`, `SW8`: Profile speed vs forced 2400 bps `V.22bis`).

---

### Vintage DB9 RS-232 Serial Port (Wired as DCE / Modem)
Connect these ESP32-S3 pins through your `MAX3243` (or `2× MAX3232`) level shifter to the DB9 serial connector:

| DB9 Pin | Signal Name | ESP32-S3 Pin | Direction (From Modem's Perspective) |
| :---: | :--- | :---: | :--- |
| **Pin 1** | **DCD** (Carrier Detect) | `GPIO6` | **Output** (Modem → Computer) |
| **Pin 2** | **RXD** (Received Data) | `GPIO17` | **Output** (Modem sends data → Computer receives) |
| **Pin 3** | **TXD** (Transmitted Data) | `GPIO18` | **Input** (Computer sends data → Modem receives) |
| **Pin 4** | **DTR** (Terminal Ready) | `GPIO4` | **Input** (Computer → Modem; dropping DTR hangs up) |
| **Pin 5** | **GND** (Signal Ground) | `GND` | Common ground |
| **Pin 6** | **DSR** (Data Set Ready) | `GPIO5` | **Output** (Modem → Computer) |
| **Pin 7** | **RTS** (Request to Send) | `GPIO16` | **Input** (Computer → Modem hardware flow control) |
| **Pin 8** | **CTS** (Clear to Send) | `GPIO15` | **Output** (Modem → Computer hardware flow control) |
| **Pin 9** | **RI** (Ring Indicator) | `GPIO7` | **Output** (Modem → Computer; pulses on incoming call) |

---

### Front-Panel Indicator LEDs
Wire each LED from the ESP32-S3 pin through a current-limiting resistor (`330Ω`–`1kΩ`) to `GND`:

| Front-Panel Label | Meaning | ESP32-S3 Pin |
| :---: | :--- | :---: |
| **`PWR`** | Power On | Hardwired to `3.3V` rail |
| **`WIFI`** | Wi-Fi Connected | `GPIO1` |
| **`AA`** | Auto-Answer / Incoming Ring | `GPIO2` |
| **`OH`** | Off-Hook (Phone line active) | `GPIO13` |
| **`SD`** | Send Data (Computer → Modem) | `GPIO14` |
| **`RD`** | Receive Data (Modem → Computer) | `GPIO21` |
| **`TR`** | Terminal Ready (`DTR` active) | `GPIO38` |
| **`CS`** | Clear to Send (`CTS` active) | `GPIO39` |
| **`CD`** | Carrier Detect (Online with BBS) | `GPIO40` |

*(If you prefer to drive all 8 status LEDs using only 3 pins via a `74HC595` shift register, `GPIO41` (`DATA`), `GPIO42` (`CLK`), and `GPIO47` (`LATCH`) are reserved in [`components/modem_core/include/modem_pins.h`](../components/modem_core/include/modem_pins.h).)*
