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

---

## 3. Bill of Materials (DevKit + Breakout Carrier Sled & Jumpers Build)

The canonical machine-readable Bill of Materials for the **No-PCB DevKit + Breakouts + Jumpers** build is maintained at [`hardware/enclosure/bom_devkit_jumpers.csv`](../hardware/enclosure/bom_devkit_jumpers.csv) and verified against [`components/modem_core/include/modem_pins.h`](../components/modem_core/include/modem_pins.h) and the OpenSCAD mechanical parameters via `make enclosure`.

| # | Qty | Ref | Component | Recommended Part / Specification | Key Mechanical Datum | Status |
| :-: | :-: | :--- | :--- | :--- | :--- | :---: |
| **1** | 1 | `U1` | **ESP32-S3-DevKitC-1 v1.1** (`N8R2` or `N8R8`) | Espressif `ESP32-S3-DevKitC-1-N8R8` | `25.40 × 62.74 mm` PCB; `22.86 mm` (`0.900"`) header row pitch | **Required** |
| **2** | 1 | `U2` | **MAX98357A I2S Mono Amp Breakout** | Adafruit `#3006` (or `17.78 × 19.05 mm` breakout) | `17.78 × 19.05 mm` PCB; 2× M2.5 holes at `12.70 mm` (`0.500"`) pitch | **Required** |
| **3** | 1 | `SPK1` | **40mm 4Ω or 8Ω 2W–3W Speaker** | 40mm round mylar/paper cone speaker (`5–7 mm` height) | `40.00 mm` frame OD; seats in `top_shell.stl` acoustic baffle ring | **Required** |
| **4** | 1 | `U3` | **8-Channel RS-232 Transceiver Breakout** | Pololu `23201a` (`MAX3243E`) or `2× MAX3232` on `30×40 mm` mini-perf | `32.00 × 34.00 mm` universal cradle pocket on `devkit_carrier_sled.stl` | **Required** |
| **5** | 1 | `J1` | **Panel-Mount DB9 Female DCE Connector** | Amphenol `L17D09S` solder-cup or breakout with `#4-40` jackscrews | `30.81 × 12.55 mm` flange; `25.00 mm` (`24.99 mm`) screw spacing | **Required** |
| **6** | 1 | `DISP1` | **0.96" 128×64 I2C OLED Module** (4-pin) | `SSD1306` 0.96" I2C OLED (`0x3C`) | `27.30 × 27.80 mm` PCB; 4× M2 holes on `23.00 × 23.50 mm` grid | Optional |
| **7** | 9 | `LED1..9` | **3mm (T-1) Diffused THT LEDs** | Standard DIN 41868 3.0mm diffused red/amber/green LEDs | `3.15 mm` lens bore + `3.25 mm` split friction-fit collar at `8.50 mm` pitch | Optional |
| **8** | 9 | `R1..9` | **330Ω–1kΩ 1/4W Axial Resistors** | `470Ω` 1/4W through-hole resistors | Inline with LED anode leads or on mini distribution strip | Optional |
| **9** | 1 | `SW1` | **KCD11 Snap-In Mini Rocker Switch** | `KCD11-101` SPST (`15 × 10.5 mm` bezel) | `13.60 × 9.20 mm` rear panel cutout | Optional |
| **10** | 1 | `SW2_EXP` | **PCF8574 I2C Expander + 8-Pos DIP Switch** | `PCF8574T` (`0x20`) + 8-pos 2.54mm DIP switch | `22.40 × 7.20 mm` rear cutout (use `dip_blanking_plug.stl` if omitted) | Optional |
| **11** | 1 | `W1` | **40-Pin 20cm Female-to-Female DuPont Ribbon** | 26AWG 2.54mm F-F jumper wires + 1×2 housings | Routes through `devkit_carrier_sled.stl` troughs and zip-tie slots | **Required** |
| **12** | 6 | `H1` | **M3 × 8mm Pan/Socket Machine Screws** | ISO 7380 / DIN 7985 `M3×8mm` | 4× mount `devkit_carrier_sled.stl` (`92.0 × 72.0 mm`); 2× lock `front_bezel.stl` | **Required** |
| **13** | 8 | `H2` | **M2 × 5mm / M2.5 × 5mm Screws** | DIN 7985 `M2×5mm` (OLED) & `M2.5×5mm` (Amp + Speaker) | `1.75 mm` (M2) and `2.15 mm` (M2.5) self-tapping pilot bores | **Required** |
| **14** | 2 | `H3` | **#4-40 Female Hex Jackscrew Standoffs** | `#4-40 × 3/16"` hex standoffs + nuts | `3.30 mm` through-holes at `25.00 mm` centers on rear DB9 cutout | **Required** |
| **15** | 1 | `P1..P4` | **3D-Printed Enclosure Kit** (PLA / PETG) | `top_shell.stl`, `front_bezel.stl`, `devkit_carrier_sled.stl`, `dip_blanking_plug.stl` | `128.0 × 108.0 × 32.0 mm` low-profile vintage desktop envelope | **Required** |

---

## 4. 3D-Printable Vintage Desktop Enclosure (`hardware/enclosure/`)

Parametric OpenSCAD source files for the **DevKit + Breakout Carrier Sled (Jumper Build)** live in [`hardware/enclosure/`](../hardware/enclosure/):

- [`hardware/enclosure/params.scad`](../hardware/enclosure/params.scad) — Single source of truth for all datasheet dimensions (verified against the official Espressif `ESP32-S3-DevKitC-1 v1.1` DXF, Adafruit `#3006` `MAX98357A` CAD board file, IEC 60807-2 DB9 panel cutout spec, and DIN 41868 3mm T-1 LED tolerances).
- [`hardware/enclosure/front_bezel.scad`](../hardware/enclosure/front_bezel.scad) — 9× 3mm LED light-pipe bores (`PWR`, `WIFI`, `AA`, `OH`, `SD`, `RD`, `TR`, `CS`, `CD`) with rear split friction-fit retention collars and light-baffle tubes (so loose 3mm THT LEDs on 2-pin DuPont female housings snap directly into the bezel without hot glue), plus a recessed viewport window and 4× M2 mounting bosses for the 0.96" I2C OLED.
- [`hardware/enclosure/devkit_carrier_sled.scad`](../hardware/enclosure/devkit_carrier_sled.scad) — Drop-in `100.0 × 80.0 mm` internal carrier sled (`92.0 × 72.0 mm` 4× M3 hole pattern) with an elevated cradle and dual `22.86 mm` (`0.900"`) header clearance troughs for the `ESP32-S3-DevKitC-1`, 2× M2.5 mounting bosses (`12.70 mm` pitch) for the `MAX98357A` breakout, a `32 × 34 mm` rear-left pocket for the `MAX3243` / `2× MAX3232` RS-232 transceiver, and zip-tie harness channels.
- [`hardware/enclosure/top_shell.scad`](../hardware/enclosure/top_shell.scad) — Vintage 1980s/1990s low-profile desktop shell (`128 × 108 × 32 mm`) with top cooling louvers, an internal 40mm downward speaker acoustic baffle ring, rear DB9 / USB-C / KCD11 rocker switch / 8-position DIP switch cutouts, and 4× internal M3 ceiling pillars that hold `devkit_carrier_sled.stl`.
- [`hardware/enclosure/dip_blanking_plug.scad`](../hardware/enclosure/dip_blanking_plug.scad) — Snap-in rear blanking cover when the optional 8-position DIP switch is omitted.
- [`hardware/enclosure/assembly_devkit.scad`](../hardware/enclosure/assembly_devkit.scad) — Full assembled (or exploded via `-D explode=25`) multi-part fitment model.

### Downloading or Building the STLs

Pre-rendered, verified `.stl` files (`top_shell.stl`, `front_bezel.stl`, `devkit_carrier_sled.stl`, `dip_blanking_plug.stl`), `bom_devkit_jumpers.csv`, and PNG preview renders (`enclosure_renders.tar.gz`) are automatically built and attached to every [GitHub Release](https://github.com/nulvox/retromodem-esp/releases) (and uploaded as downloadable CI build artifacts on every commit).

To compile all four printable STL meshes locally into `dist/enclosure/` and run the automated ground-truth dimensional, 2-manifold, and 3D boolean collision checks (`scripts/verify-enclosure.py`):

```bash
make enclosure
# or via Nix Flake:
nix build .#enclosure-stls
```

### DevKit + Jumpers Assembly Sequence

1. **Print the 4 parts** (`top_shell.stl`, `front_bezel.stl`, `devkit_carrier_sled.stl`, and `dip_blanking_plug.stl` if not installing a rear DIP switch) in PLA or PETG at `0.20 mm` layer height (`top_shell.stl` upside-down on its flat roof, `front_bezel.stl` face-down on its front surface, and `devkit_carrier_sled.stl` flat on its base—zero supports required).
2. **Populate the Front Bezel (`front_bezel.stl`):**
   - Press the 9× 3mm diffused LEDs into the rear split friction-fit retention collars from left to right (`PWR`, `WIFI`, `AA`, `OH`, `SD`, `RD`, `TR`, `CS`, `CD`) until their base flanges seat, then slide 2-pin female DuPont jumper housings (with inline `470Ω` resistors on the anode leads) onto each LED's pins.
   - If using the 0.96" I2C OLED (`0x3C`), seat the display into the rear alignment pocket and fasten with 4× `M2 × 5mm` screws.
3. **Populate the Carrier Sled (`devkit_carrier_sled.stl`):**
   - Seat the `ESP32-S3-DevKitC-1` into the elevated right-hand cradle with its dual USB-C ports facing the rear edge; the two 22-pin header rows sit inside the `22.86 mm`-spaced clearance troughs so female DuPont jumpers can plug onto the pins from below or above.
   - Fasten the `MAX98357A` I2S amplifier breakout onto the front-left bosses (`12.70 mm` spacing) using 2× `M2.5 × 5mm` screws.
   - Secure your `MAX3243` (or `2× MAX3232`) RS-232 breakout in the rear-left pocket and connect the 8 DCE serial jumpers + `3.3V`/`GND`.
4. **Mount Speaker & Rear Panel Hardware in `top_shell.stl`:**
   - Seat the 40mm speaker into the internal downward acoustic baffle ring under the top shell roof and secure with `M2.5 × 5mm` screws, wiring its leads to the `MAX98357A` output terminals.
   - Mount the panel-mount DB9 female connector into the rear `RS-232 DCE` cutout using 2× `#4-40` hex jackscrew standoffs, snap the `KCD11` rocker switch into the `POWER` cutout, and snap `dip_blanking_plug.stl` (or an 8-position DIP switch) into the `SW1-8` window.
5. **Final Assembly:**
   - Slide `front_bezel.stl` into the front bay of `top_shell.stl` and lock both sides with 2× `M3 × 8mm` screws through the lateral holes.
   - Lower the wired `devkit_carrier_sled.stl` onto the 4× internal M3 corner standoff pillars (`92.0 × 72.0 mm` pattern) and fasten with 4× `M3 × 8mm` screws.

