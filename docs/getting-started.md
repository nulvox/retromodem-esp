# Getting Started & Flashing Guide

You can test **RetroModem-ESP** on a bare ESP32-S3 development board using nothing more than a USB-C cable—you don't even need the speaker or serial port wired up just to try your first call.

Best of all, you **do not** need to install any embedded development toolchains on your computer. Pick whichever flashing method below feels easiest.

---

## Step 1: Load the Firmware onto Your ESP32-S3

Plug your ESP32-S3 board into your computer with a USB data cable, then choose **Option A**, **Option B**, or **Option C**:

### Option A: Flash in Your Web Browser (Easiest)
1. Download **`retromodem_esp_merged.bin`** from the project's [**Releases**](../../releases) page.
2. Open **[ESPConnect / ESP Web Tool](https://esp.huhn.me/)** in Chrome or Edge.
3. Click **Connect** and select your ESP32-S3 USB port.
4. Choose `retromodem_esp_merged.bin`, set the flash offset to **`0x0`**, and click **Program**.

---

### Option B: Flash with Podman or Docker
If you use Podman or Docker, a helper script will automatically detect your ESP32-S3's USB port and flash it inside a pre-packaged container.

- **If you downloaded `retromodem_esp_merged.bin` from Releases:**
  ```bash
  FIRMWARE=./retromodem_esp_merged.bin ./scripts/flash-container.sh
  ```
- **If you want to build from source and flash in one step:**
  ```bash
  make container-flash
  ```
  *(To only build the firmware files into `./dist/` without flashing, run `make container-build`.)*

---

### Option C: Flash with Nix
If you have Nix with Flakes enabled, Nix will grab the flashing tool automatically:

- **If you downloaded `retromodem_esp_merged.bin` from Releases:**
  ```bash
  FIRMWARE=./retromodem_esp_merged.bin nix run .#flash
  ```
- **If you want to build from source and flash in one step:**
  ```bash
  make nix-flash
  ```
  *(To only build the firmware files into `./dist/` without flashing, run `make nix-firmware`.)*

> **Tip:** Have multiple USB serial cables plugged in? You can point the flasher at a specific port by adding `PORT=/dev/ttyACM0` (for example: `PORT=/dev/ttyACM0 make container-flash`).

---

## Step 2: Open a Terminal Program

Once your board is flashed:
1. Open your favorite serial terminal program:
   - **On a modern computer:** SyncTERM, minicom, picocom, PuTTY, or CoolTerm.
   - **On a vintage computer (via the RS-232 port):** Telix, Procomm Plus, Terminate, JR-Comm, ZTerm, or NComm.
2. Connect to the modem's serial port at **115200 baud, 8 data bits, no parity, 1 stop bit (8N1)** with **RTS/CTS hardware flow control** enabled.
3. Type `AT` and press **Enter**. The modem will reply:
   ```text
   OK
   ```

---

## Step 3: Connect to Your Wi-Fi (One-Time Setup)

Tell the modem your Wi-Fi network name and password:
```text
AT+WIFI="YourNetworkName","YourWiFiPassword"
```
The modem saves these credentials in permanent memory so it reconnects automatically whenever you turn it on.

You can check that you're connected (and see your IP address) at any time by typing:
```text
AT+WIFI?
```

---

## Next Step

You're ready to make your first call! Head over to the **[User's Guide: Calling Your First BBS](user-guide.md)**.
