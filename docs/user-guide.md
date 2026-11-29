# User's Guide: Calling Your First BBS

Once your modem is connected to Wi-Fi (see [Getting Started](getting-started.md)), you control it by typing classic `AT` commands directly into your terminal program—just like a 1990s USRobotics or Hayes modem.

---

## 1. Dialing a Bulletin Board System (BBS)

Instead of dialing a 7-digit telephone number, type `ATDT` followed by the internet address (`hostname` or `hostname:port`) of any Telnet BBS:

```text
ATDT bbs.fozztexx.com:23
```

If you have a speaker connected, you'll hear:
1. The mechanical click of the phone relay going off-hook.
2. A dial tone, interrupted by Touch-Tone (DTMF) dialing beeps.
3. A ringback tone while the modem reaches the remote BBS across the internet.
4. The modem handshake screech and equalizer training, followed by `CONNECT 33600` on your screen.

### Prefer Rotary Pulse Dialing?
If you want to hear the rapid mechanical clicking of an old rotary phone (`10 pulses per second`) instead of Touch-Tone beeps, dial with `ATDP`:
```text
ATDP bbs.fozztexx.com:23
```

### Calling TLS-Secured Modern BBSs (`ATDTS`)
Vintage 1980s and 1990s machines lack the CPU horsepower and modern cipher suites to negotiate TLS 1.2 / TLS 1.3 natively. Add the **`S`** dial modifier (`ATDTS` or `ATDPS`) to have the ESP32-S3 wrap the connection in TLS (defaulting to `telnets` port `992` if no port is specified):
```text
ATDTS bbs.example.com:992
```
By default, certificate verification is permissive (`AT$TLSVFY=0`) to support self-signed hobbyist BBS certificates; enable strict root CA verification with `AT$TLSVFY=1`.

---

## 2. Time-Traveling Through Modem Eras & Speeds

By default, the modem connects like a mid-1990s **33.6k (V.34)** modem. If you want to experience the authentic handshake audio and exact text-scrolling speed of an earlier era, set register **`S37`** before dialing:

| Command | Era & Handshake Sound | Connection Speed |
| :--- | :--- | :--- |
| `ATS37=1` | **Bell 103 (Late 1970s / Early 1980s)** — Simple two-tone whistle | **300 bps** |
| `ATS37=3` | **Bell 212A (Mid 1980s)** — Classic 1200-baud home computer modem | **1,200 bps** |
| `ATS37=5` | **ITU-T V.22bis (Late 1980s)** — Two-stage 2400-baud static burst | **2,400 bps** |
| `ATS37=10` | **ITU-T V.32bis (Early 1990s)** — Iconic "bong-bong" echo-canceller training | **14,400 bps** |
| `ATS37=13` | **ITU-T V.34 (Mid 1990s, Default)** — Warble, dual-bong, and line-probing screech | **33,600 bps** |
| `ATS37=14` | **ITU-T V.90 (Late 1990s)** — 56k dial-up era | **56,000 bps** |

> **Fun Easter Egg for 300-Baud Fans:**  
> If you select 300 baud (`ATS37=1`) and keep the speaker turned on during the call (`ATM2`), the modem feeds the actual live characters arriving from the BBS through its 300-baud audio modulator. You'll hear the real text chirping out of the speaker as it prints across your screen, just like an old acoustic coupler!

---

## 3. Saving Favorite BBSs to the Phonebook

You can store up to 10 favorite BBS addresses (slots `0` through `9`) inside the modem's permanent memory so you don't have to type long hostnames every time:

```text
AT&Z0=bbs.fozztexx.com:23
AT&Z1=particlesbbs.dyndns.org:6400
AT&W0
```

To dial any saved slot, just type `ATDS` and the slot number:
```text
ATDS0
```

To see all your saved phonebook numbers and current settings:
```text
AT&V
```

---

## 4. Controlling the Built-In Speaker

You can adjust the speaker volume or mute it at any time:

### Speaker Volume (`ATL`)
- `ATL0` — Very quiet
- `ATL1` — Low
- `ATL2` — Medium (default)
- `ATL3` — Loud

### Speaker Behavior (`ATM`)
- `ATM0` — Always muted
- `ATM1` — On during dialing and handshake, then muted once connected (default)
- `ATM2` — Always on (even after connected)
- `ATM3` — Muted while dialing, on during the handshake, muted once connected

*(Remember to type `AT&W0` if you want to save your volume setting as the power-on default!)*

---

## 5. Handy Everyday Commands

| What You Want to Do | What to Type |
| :--- | :--- |
| **Repeat the last command** (great for redialing a busy BBS) | `A/` *(executes immediately without pressing Enter)* |
| **Pause a call to enter a command** without hanging up | Wait 1 second, type `+++`, and wait 1 second |
| **Resume your call** after typing `+++` | `ATO` |
| **Hang up the call** | `ATH` |
| **View device & firmware info** | `ATI0` or `ATI3` |
| **View current settings & phonebook** | `AT&V` |
| **Save current settings to permanent memory** | `AT&W0` |
| **Restore factory default settings** | `AT&F` |
| **Change local RS-232 serial port baud rate** (`300`..`230400`) | `AT$BAUD=9600` *(or `AT$BAUD?` to query)* |
| **Select active host port** (`AUTO`, `RS232`, or `USB`) | `AT$PORT=AUTO` / `AT$PORT=RS232` / `AT$PORT=USB` *(or `AT$PORT?`)* |
| **Dial a TLS-secured BBS & configure TLS certificate verification** | `ATDTS host:992`, `AT$TLS=0\|1`, `AT$TLSVFY=0\|1` |
| **Enable/disable classic `AT` auto-baud & Legacy Serial PnP ID** | `AT$ABAUD=0\|1` / `AT$PNP=0\|1` |
| **Windows 95/98 & OS/2 Warp data-modem class queries** | `AT+FCLASS=?`, `AT+FCLASS=0`, `AT#CLS=?`, `AT+GCI?` |
| **Preview handshake sounds as `.wav` files on your PC** | Run `make wav` in the project folder |

---

## 6. S-Register Reference

Query any S-register with `ATS<n>?` or set it with `ATS<n>=<value>`:

| Register | Default | Function |
| :---: | :---: | :--- |
| `S0` | `0` | Rings before Auto-Answer (`0` = auto-answer disabled) |
| `S1` | `0` | Incoming ring counter |
| `S2` | `43` (`'+'`) | TIES escape sequence character (`>127` disables `+++` escape) |
| `S3` | `13` (`CR`) | Command line termination character |
| `S4` | `10` (`LF`) | Response line feed character |
| `S5` | `8` (`BS`) | Command line backspace character |
| `S6` | `2` | Wait time for dial tone (seconds) |
| `S7` | `60` | Wait time for carrier completion / TCP connect timeout (seconds) |
| `S8` | `2` | Duration of `,` dial pause modifier (seconds) |
| `S9` | `6` | Carrier detect response time (`0.1s` units) |
| `S10` | `14` | Carrier loss disconnect delay (`0.1s` units) |
| `S11` | `70` | DTMF tone duration and inter-digit spacing (milliseconds) |
| `S12` | `50` | Escape Prompt Delay (`+++`) guard time in `20 ms` units (`50` = `1000 ms`) |
| `S37` | `13` | Desired DCE connection speed & modulation (`0`/`14`=56k V.90, `1`=300 Bell 103, `2`=300 V.21, `3`=1200 Bell 212A, `4`=1200 V.22, `5`=2400 V.22bis, `6`=4800 V.32, `9`=9600 V.32, `10`=14400 V.32bis, `12`=28800 V.34, `13`=33600 V.34) |
