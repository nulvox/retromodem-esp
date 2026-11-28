# RetroModem-ESP — ESP32-S3 Authentic ITU-T / Bell DSP & Hayes Smartmodem

An ESP32-S3 bare-metal/FreeRTOS recreation of a classic external dial-up modem (USRobotics Courier / Hayes Smartmodem style) that bridges vintage RS-232 and modern USB-CDC computers to internet-hosted Telnet/TCP BBSs over Wi-Fi.

Unlike Raspberry Pi Linux-based projects (which suffer from 20+ second boot times and SD card corruption on hard power-off) or sample-playback toys, **RetroModem-ESP** runs a real-time **24 kHz 16-bit DSP synthesizer on Core 1** using actual ITU-T / Bell building blocks (32-bit phase-continuous DDS oscillators, self-synchronizing polynomial LFSR scramblers, FSK/DPSK/QAM symbol modulators, and a 300–3400 Hz PSTN line filter) and exposes **all 8 RS-232 DCE signals** (`TXD`, `RXD`, `RTS`, `CTS`, `DTR`, `DSR`, `DCD`, `RI`).

---

## Key Features

- **Zero-Setup Reproducible Builds:** Build either via **Nix Flakes** (`flake.nix`) or an **OCI-compliant container** (`Containerfile` with Podman or Docker and volume mounts for output artifacts).
- **Full 8-Wire RS-232 DCE Compliance:** Drives `DCD`, `DSR`, `RI`, `CTS`, and `RXD` and monitors `DTR`, `RTS`, and `TXD` via `MAX3243` (or `2× MAX3232`) so vintage DOS/Amiga/Mac terminal software (Telix, Procomm Plus, Terminate, JR-Comm, ZTerm) works with hardware flow control (`AT&K3`) and DTR hangup (`AT&D2`).
- **Real-Time 24 kHz ITU-T / Bell DSP Engine (Core 1):**
  - **Call Progress:** Mechanical off-hook relay transient, North American (`350+440 Hz`) & European (`425 Hz`) dial tones, DTMF matrix (`ATDT`, `S11` timing), 10 pps rotary pulse clicks (`ATDP`), ringback (`440+480 Hz`), busy, and fast-busy reorder tones.
  - **ITU-T Self-Synchronizing Scramblers:** V.22bis ($1 + x^{-14} + x^{-17}$ with 64-zero guard) and V.32/V.34 Call/Answer polynomials ($1 + x^{-18} + x^{-23}$ and $1 + x^{-5} + x^{-23}$).
  - **Authentic Handshake Sequencers:** Bell 103 (300), ITU-T V.21 (300), Bell 212A (1200), ITU-T V.22bis (2400), ITU-T V.32bis (14400 with 2100 Hz ANSam & 600/3000 Hz `AA/BB` echo-canceller ping-pong), and ITU-T V.34 / V.90 (V.8 CI/CM/JM warble, 21-tone L1/L2 line probing comb, Tone A/B phase reversals, and 3200-baud QAM equalizer training).
  - **Live 300-Baud FSK Acoustic Data (`ATM2`):** Modulates real TX/RX bytes into audible full-duplex Bell 103 / V.21 FSK tones during 300 bps sessions.
- **ZMODEM-Clean RFC 854 Telnet & Time-Guarded `+++` Escape:**
  - Exact Hayes TIES `+++` guard-time state machine (`S2` escape char, `S12` guard time in 20 ms ticks).
  - RFC 854 `0xFF` binary doubling/unescaping for error-free ZMODEM/XMODEM/YMODEM transfers.
  - Sub-millisecond token-bucket DCE baud rate pacer (`300` to `56000` bps) with TCP window backpressure.

---

## Building the Firmware (No Manual Toolchain Setup Required)

You do **not** need to manually install ESP-IDF, Python virtualenvs, or Xtensa toolchains. Choose either the **OCI Container** workflow or the **Nix Flake** workflow.

### Option 1: OCI Container Build (Podman or Docker)

Builds the host unit tests and the ESP32-S3 firmware inside an OCI container (`Containerfile` based on `docker.io/espressif/idf:v5.3.2`) and writes the flashable output artifacts into a host-mounted volume (`./dist` by default):

```bash
# Auto-detects podman or docker and exports artifacts to ./dist/
./scripts/build-container.sh

# Or choose a custom output directory:
OUT_DIR=/tmp/retromodem-artifacts ./scripts/build-container.sh
```

Or invoke `podman` / `docker` directly with explicit volume mounts:

```bash
podman build -f Containerfile -t retromodem-esp-builder .
mkdir -p ./dist
podman run --rm --userns=keep-id \
  -v "$PWD:/workspace:ro,Z" \
  -v "$PWD/dist:/out:rw,Z" \
  retromodem-esp-builder
```

**Exported Artifacts in `./dist/`:**
- `retromodem_esp_merged.bin` — Single merged flash image (flash at `0x0`)
- `bootloader.bin`
- `partition-table.bin`
- `retromodem_esp.bin`
- `retromodem_esp.elf`
- `flash_args`

### Option 2: Nix Flake Build (`flake.nix`)

If you use Nix with Flakes enabled:

```bash
# Run host unit tests & build the 24 kHz WAV handshake synthesizer in a pure Nix sandbox:
nix flake check
nix build .#host-tools

# Build the ESP32-S3 firmware directly to ./dist using Nix-packaged ESP-IDF:
nix run .#build-firmware

# Or drop into a pre-configured ESP32-S3 development shell with idf.py, esptool, picocom, gcc:
nix develop
```

### Host Unit Tests & Handshake WAV Auditioning

All core DSP, AT parser, TIES `+++` escape, Telnet `0xFF`, and token-bucket pacer modules are written in portable C11 and can be tested and auditioned directly on any host machine:

```bash
# Compile and run the unit test suite:
make test

# Render 24 kHz WAV files of V.34, V.32bis, V.22bis, and Bell 103 dial & handshake sequences:
make wav
```

---

## ESP32-S3-WROOM-1 Hardware Pin Map (`include/modem_pins.h`)

Compatible with both **N8R2** (Quad PSRAM) and **N8R8** (Octal PSRAM, avoiding `GPIO26`–`GPIO37`) as well as all ESP32-S3 strapping pins:

| Signal | ESP32-S3 GPIO | DB9 Pin (DCE) | Direction (Modem Perspective) |
| :--- | :---: | :---: | :--- |
| **RS-232 DCD (CD)** | `GPIO6` | Pin 1 | Output (Modem → Host) |
| **RS-232 RXD (RD)** | `GPIO17` | Pin 2 | Output (Modem UART1 TX → Host RXD) |
| **RS-232 TXD (SD)** | `GPIO18` | Pin 3 | Input (Host TXD → Modem UART1 RX) |
| **RS-232 DTR (TR)** | `GPIO4` | Pin 4 | Input (Host → Modem, edge-monitored) |
| **RS-232 DSR** | `GPIO5` | Pin 6 | Output (Modem → Host) |
| **RS-232 RTS** | `GPIO16` | Pin 7 | Input (Host → Modem hardware flow control) |
| **RS-232 CTS (CS)** | `GPIO15` | Pin 8 | Output (Modem → Host hardware flow control) |
| **RS-232 RI** | `GPIO7` | Pin 9 | Output (Modem → Host ring indicator) |
| **USB OTG D- / D+** | `GPIO19` / `20` | USB-C | Native TinyUSB CDC-ACM Port |
| **I2S Audio (MAX98357A)** | `GPIO10/11/12` | `BCLK/WS/DOUT` | 24 kHz 16-bit Audio Output |
| **I2C OLED (SSD1306)** | `GPIO8` / `9` | `SDA` / `SCL` | 128×64 Status Display (`0x3C`) |
| **Front-Panel LEDs** | `GPIO1,2,13,14,21,38,39,40` | `WIFI..CD` | 8 Status LEDs (+ hardwired `PWR`) |
