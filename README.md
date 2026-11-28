# RetroModem-ESP

**Turn an ESP32-S3 into a classic desktop dial-up modem that connects vintage (or modern) computers to internet BBSs over Wi-Fi.**

Remember typing `ATDT` in a terminal program, hearing the click of the phone relay, the dial tone, the Touch-Tone beeps, and that unmistakable screech-and-warble of two modems negotiating a connection?

**RetroModem-ESP** brings that full experience back:
- **Works with real vintage hardware & modern PCs:** Plug an old DOS PC, Amiga, Mac, or CP/M machine into the DB9 serial port—or plug a modern computer into the USB-C port.
- **Real modem sounds (not pre-recorded MP3s):** An onboard audio synthesizer generates real dial tones, DTMF/rotary dialing, and authentic handshake sounds for **300 baud** (Bell 103), **1200/2400 baud** (V.22bis), **14.4k** (V.32bis), and **33.6k / 56k** (V.34 / V.90) through a small built-in speaker.
- **Classic blinking front-panel lights:** Supports the 9 classic modem status LEDs (`PWR`, `WIFI`, `AA`, `OH`, `SD`, `RD`, `TR`, `CS`, `CD`) plus a small OLED status screen.
- **Instant-on & power-switch safe:** Boots in under a second on an ESP32-S3 microcontroller. Flip the physical power switch off whenever you're done—there's no Linux OS or SD card to corrupt.
- **File-transfer ready:** Supports hardware flow control (`RTS`/`CTS`) and clean binary mode so **ZMODEM**, **XMODEM**, and **YMODEM** downloads work without corrupting files.

---

## 1. Flashing Your ESP32-S3 (No Toolchain Setup Needed)

You do **not** need to install ESP-IDF, Python environments, or compiler toolchains. Just plug your ESP32-S3 board into your computer with a USB cable and pick **any one** of the methods below.

### Option A: Download a Pre-Built Release
1. Grab **`retromodem_esp_merged.bin`** from the [**Releases**](../../releases) page.
2. Flash it using **Podman/Docker**, **Nix**, or your **Web Browser**:
   - **With Podman or Docker:**
     ```bash
     FIRMWARE=./retromodem_esp_merged.bin ./scripts/flash-container.sh
     ```
   - **With Nix:**
     ```bash
     FIRMWARE=./retromodem_esp_merged.bin nix run .#flash
     ```
   - **In Chrome / Edge (no command line needed):**
     Open [esp.huhn.me](https://esp.huhn.me/), click **Connect**, select your ESP32-S3, and flash `retromodem_esp_merged.bin` at address **`0x0`**.

---

### Option B: Build & Flash from Source in One Command

If you cloned this repository, both the container script and the Nix flake will automatically compile the firmware, find your ESP32-S3's USB port, and flash it for you:

- **Using Podman or Docker:**
  ```bash
  make container-flash
  ```
  *(To only build the firmware files into `./dist/` without flashing, run `make container-build`.)*

- **Using Nix:**
  ```bash
  make nix-flash
  ```
  *(To only build the firmware files into `./dist/` without flashing, run `make nix-firmware`.)*

> **Tip:** If you have multiple USB serial devices plugged in, you can pick a specific port with `PORT=/dev/ttyACM0 make container-flash` (or `PORT=/dev/ttyACM0 make nix-flash`).

---

## 2. Using the Modem (Everyday Commands)

Open any terminal program on your vintage or modern computer (Telix, Procomm Plus, Terminate, ZTerm, minicom, picocom, PuTTY, or SyncTERM) set to **115200 baud, 8N1** with **RTS/CTS hardware flow control**.

### Step 1: Connect to Wi-Fi (One-Time Setup)
Type this once—the modem saves your Wi-Fi details in permanent flash memory:
```text
AT+WIFI="YourNetworkName","YourWiFiPassword"
```
To check your connection and IP address at any time:
```text
AT+WIFI?
```

### Step 2: Dial a BBS!
Instead of a 7-digit phone number, dial any BBS internet address (`hostname` or `hostname:port`):
```text
ATDT bbs.fozztexx.com:23
```
Want to hear old-school **rotary pulse dialing** clicks instead of Touch-Tone beeps? Use `ATDP`:
```text
ATDP bbs.fozztexx.com:23
```

### Step 3: Change Modem Era & Speed (Optional)
Want the modem to sound and run at the exact speed of a 1983 300-baud modem or a 1992 14.4k modem? Set register **`S37`** before dialing:

| Command | Modem Era & Sound | Simulated Speed |
| :--- | :--- | :--- |
| `ATS37=1` | **Bell 103** (late 1970s / early 1980s acoustic-coupler tones) | **300 bps** |
| `ATS37=3` | **Bell 212A** (classic 1980s 1200 baud) | **1200 bps** |
| `ATS37=5` | **ITU-T V.22bis** (late 1980s 2400 baud) | **2400 bps** |
| `ATS37=10` | **ITU-T V.32bis** (early 1990s "ping-pong" echo training) | **14,400 bps** |
| `ATS37=13` | **ITU-T V.34** (mid-1990s warble + dual-bong + screech, default) | **33,600 bps** |
| `ATS37=14` | **ITU-T V.90** (late 1990s 56k handshake) | **56,000 bps** |

> **Easter Egg for 300-Baud Fans:** If you set `ATS37=1` (300 baud) and turn the speaker to "always on" (`ATM2`), you will hear the actual live characters coming from the BBS chirping as real 300-baud FSK audio while text scrolls across your screen!

### Step 4: Save Favorite BBSs in the Phonebook
You can save up to 10 BBS addresses (`0`–`9`) so you don't have to retype them:
```text
AT&Z0=bbs.fozztexx.com:23
AT&W0
```
Then dial slot `0` anytime with:
```text
ATDS0
```

### Useful Everyday Commands
| Command | What It Does |
| :--- | :--- |
| `+++` | Pause for 1 second, type `+++`, and pause 1 second to drop to command mode without hanging up |
| `ATO` | Return back to your online BBS call after typing `+++` |
| `ATH` | Hang up the current call |
| `A/` | Immediately repeat the last command you ran (no `<Enter>` needed) |
| `ATL0` .. `ATL3` | Set speaker volume: `ATL0` (Quiet), `ATL1` (Low), `ATL2` (Medium), `ATL3` (Loud) |
| `ATM0` .. `ATM2` | Speaker mode: `ATM0` (Muted), `ATM1` (On during dialing/handshake only), `ATM2` (Always on) |
| `AT&V` | View all current settings, S-registers, and saved phonebook entries |
| `AT&W0` | Save your current settings as the power-on default |
| `AT&F` | Reset settings back to factory defaults |

---

## 3. Hardware Wiring Guide

You can run the firmware on a bare **ESP32-S3-WROOM-1** dev board over USB right away to test it out, and wire up the speaker amp, RS-232 chip, LEDs, and OLED screen as you build your enclosure.

### Parts List
- **Microcontroller:** ESP32-S3-WROOM-1 development board (`N8R2` or `N8R8`)
- **Speaker Amplifier:** `MAX98357A` I2S Class-D mono amplifier breakout + small 4Ω or 8Ω speaker
- **RS-232 Level Shifter (for vintage DB9 serial port):** `MAX3243` (or `2× MAX3232`) wired to a DB9 connector
- **Display (optional):** 0.96" or 1.3" 128×64 I2C OLED (`SSD1306` / `SH1106`)
- **Front-Panel Lights (optional):** 9× 3mm LEDs (`PWR`, `WIFI`, `AA`, `OH`, `SD`, `RD`, `TR`, `CS`, `CD`)

### Pin Connections (`components/modem_core/include/modem_pins.h`)

| Function | ESP32-S3 Pin | Connects To |
| :--- | :---: | :--- |
| **Audio BCLK** | `GPIO10` | MAX98357A `BCLK` |
| **Audio LRCLK / WS** | `GPIO11` | MAX98357A `LRC` |
| **Audio Data Out** | `GPIO12` | MAX98357A `DIN` |
| **OLED I2C SDA** | `GPIO8` | OLED `SDA` |
| **OLED I2C SCL** | `GPIO9` | OLED `SCL` |
| **RS-232 DCD (CD)** | `GPIO6` | DB9 Pin 1 (via RS-232 driver out to PC) |
| **RS-232 RXD (RD)** | `GPIO17` | DB9 Pin 2 (via RS-232 driver out to PC) |
| **RS-232 TXD (SD)** | `GPIO18` | DB9 Pin 3 (via RS-232 receiver in from PC) |
| **RS-232 DTR (TR)** | `GPIO4` | DB9 Pin 4 (via RS-232 receiver in from PC) |
| **RS-232 DSR** | `GPIO5` | DB9 Pin 6 (via RS-232 driver out to PC) |
| **RS-232 RTS** | `GPIO16` | DB9 Pin 7 (via RS-232 receiver in from PC) |
| **RS-232 CTS (CS)** | `GPIO15` | DB9 Pin 8 (via RS-232 driver out to PC) |
| **RS-232 RI** | `GPIO7` | DB9 Pin 9 (via RS-232 driver out to PC) |
| **Front-Panel LEDs** | `GPIO1, 2, 13, 14, 21, 38, 39, 40` | `WIFI`, `AA`, `OH`, `SD`, `RD`, `TR`, `CS`, `CD` (`PWR` to 3.3V) |

---

## 4. Previewing the Modem Sounds on Your Computer

Want to hear the synthesized modem handshakes right on your computer without even plugging in an ESP32?
```bash
make wav
```
This compiles the synthesizer locally and generates four 24 kHz `.wav` audio files (`handshake_v34.wav`, `handshake_v32bis.wav`, `handshake_v22bis.wav`, and `handshake_bell103.wav`) that you can play in any audio player.

---

## 5. Releases & Deeper Technical Docs

- **Cutting a Release:** Pushing any git tag formatted `vX.Y.Z` (for example, `git tag v0.1.0 && git push origin v0.1.0`) triggers the GitHub Actions workflow in [`.github/workflows/release.yml`](.github/workflows/release.yml), which runs the test suite, compiles the firmware, and publishes ready-to-flash `.bin` and preview `.wav` files to GitHub Releases.
- **Engineering Architecture:** For the full deep-dive into the ITU-T DSP signal synthesis, scrambler polynomials, RS-232 DCE electrical design, and dual-core RTOS architecture, see [`plan.md`](plan.md).
