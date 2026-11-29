# Engineering & DSP Architecture

**RetroModem-ESP** recreates the electrical, protocol, and acoustic behavior of a classic external dial-up modem (USRobotics Courier / Hayes Smartmodem style) on an **ESP32-S3 microcontroller** running dual-core real-time firmware (`ESP-IDF`).

Rather than playing back pre-recorded audio files, the firmware locally synthesizes authentic ITU-T and Bell modem waveforms using the same digital signal processing (DSP) building blocks—phase-continuous DDS oscillators, self-synchronizing LFSR polynomial scramblers, FSK/DPSK/QAM passband modulators, and 300–3400 Hz PSTN line filtering—that real hardware modems used.

---

## 1. Dual-Core Real-Time Architecture

The firmware splits protocol handling and real-time 24 kHz audio synthesis across the ESP32-S3's two Xtensa LX7 cores:

```text
  Core 0 (Protocol & I/O Task)                 Core 1 (DSP Audio Synthesis Task)
  +-------------------------------------+      +----------------------------------+
  | - Dual-Host Serial Mux (RS232 / USB)|      | - 24 kHz 16-bit I2S DMA Feeder   |
  | - Hayes AT Stream Parser & S-Regs   | ---> | - Sequencer Command Queue        |
  | - Token-Bucket DCE Baud Rate Pacer  |      | - DDS Phase Accumulators (x24)   |
  | - RFC 854 Telnet IAC Filter / Raw   |      | - ITU-T LFSR Scramblers          |
  | - Non-Blocking TCP & Mbed TLS Client|      | - FSK / DPSK / QAM Modulators    |
  | - 128x64 I2C OLED (10 Hz) & 8 LEDs  |      | - 300-3400 Hz PSTN Biquad Filter |
  +-------------------------------------+      +----------------------------------+
```

- **Zero Dynamic Allocation in the Data Path:** Fixed static buffers for Serial RX/TX, Telnet IAC escaping, OLED framebuffer rendering, and FSK audio FIFOs.
- **Lock-Free Cross-Core Audio Control:** Core 0 sends compact `audio_cmd_t` messages over a FreeRTOS queue (`audio_cmd_q`) and live 300-baud FSK bytes over `fsk_byte_q` to Core 1. Core 1 renders 256-sample blocks at 24 kHz into the I2S0 GDMA engine and signals completion when a call-progress or carrier training sequence finishes.

---

## 2. 24 kHz ITU-T / Bell DSP Audio Synthesizer (Core 1)

### 2.1 DSP Building Blocks

1. **32-Bit Phase-Continuous DDS Oscillators:**
   - 32-bit phase accumulator (`phase_inc = round(freq * 2^32 / 24000.0)`), guaranteeing zero phase discontinuity across FSK symbol transitions, DTMF bursts, and V.8/V.34 probing tones (`SFDR > 45 dB`).
2. **ITU-T Self-Synchronizing Polynomial Scramblers (LFSR):**
   - Real modems feed training and carrier bits through a polynomial scrambler so the transmitted spectrum is flat and receiver symbol-clock recovery stays locked:
     - **ITU-T V.22bis (§3.3):** $G(x) = 1 + x^{-14} + x^{-17}$ with the mandatory 64-consecutive-1s guard bit inverter.
     - **ITU-T V.32 / V.32bis / V.34 Call Mode ($GPC$):** $1 + x^{-18} + x^{-23}$
     - **ITU-T V.32 / V.32bis / V.34 Answer Mode ($GPA$):** $1 + x^{-5} + x^{-23}$
3. **Passband Symbol Modulators (FSK / DPSK / QAM):**
   - **FSK:** Continuous-phase frequency shift keying at 300 baud (Bell 103, ITU-T V.21, ITU-T V.8 CI/CM/JM frames).
   - **DPSK / QAM:** Complex baseband constellation mapper ($I_k, Q_k$ driven by the ITU-T scrambler) shaped and mixed onto the passband carrier ($1200\text{ Hz}$, $1800\text{ Hz}$, $1920\text{ Hz}$, or $2400\text{ Hz}$):
     $$s[n] = I[n]\cos(\omega_c n) - Q[n]\sin(\omega_c n)$$
4. **PSTN 300–3400 Hz Butterworth Bandpass Cascade:**
   - 4th-order biquad cascade with exact $-3.01\text{ dB}$ corners at $300.0\text{ Hz}$ and $3400.0\text{ Hz}$, reproducing authentic telephone central-office line bandwidth.

### 2.2 ITU-T / Bell Handshake State Machines

Selected via `S37` or `AT+MS`:

| Standard | Speeds (bps) | Synthesized Training Sequence |
| :--- | :--- | :--- |
| **Bell 103** | 300 | Answer modem sends **2225 Hz** Mark tone; Originate modem replies with **1270 Hz** Mark tone. Full-duplex FSK (Originate: 1070/1270 Hz; Answer: 2025/2225 Hz). |
| **ITU-T V.21** | 300 | Answer sends **2100 Hz** CED tone, 75 ms silence, then 300-baud FSK (Ch1: 980/1180 Hz; Ch2: 1650/1850 Hz). |
| **Bell 212A** | 1200 | Answer sends **2225 Hz** answer tone, followed by 600-baud 4-DPSK on **1200 Hz** (Originate) and **2400 Hz** (Answer) scrambled with $1 + x^{-14} + x^{-17}$. |
| **ITU-T V.22bis** | 2400 | **2100 Hz** Answer tone $\rightarrow$ 75 ms silence $\rightarrow$ unscrambled binary `1`s (600-baud 4-DPSK on 2400 Hz) + Originate `S1` alternating `00/11` pattern (100 ms) $\rightarrow$ scrambled 1200 bps 4-DPSK $\rightarrow$ 2400 bps 16-QAM equalizer training. |
| **ITU-T V.32bis** | 4800 – 14400 | **2100 Hz ANS_PR** with 450 ms $180^\circ$ phase reversals $\rightarrow$ **600 Hz (Tone A) / 3000 Hz (Tone B)** `AA/BB` echo-canceller ping-pong on 1800 Hz carrier $\rightarrow$ conditioning pattern `S` / $\bar{\text{S}}$ and $GPC$/$GPA$-scrambled 2400-baud Trellis QAM `TRN`. |
| **ITU-T V.34 / V.90** | 28800 – 56000 | **Phase 1 (V.8):** **2100 Hz ANSam** (20% 15 Hz AM + 450 ms phase reversals) + V.21(L)/V.21(H) `CI`/`CM`/`JM` FSK negotiation frames.<br>**Phase 2 (Probing):** **1200 Hz / 2400 Hz Tone A/B** phase reversals + **21-tone L1/L2 Line Probing Comb** ($150\text{ Hz}$ spacing from $150\text{ Hz}$ to $3750\text{ Hz}$ with ITU-T notches at $900, 1200, 1800, 2400\text{ Hz}$ and $-10\text{ dB}$ L1$\rightarrow$L2 step).<br>**Phase 3 & 4:** 3200-baud QAM equalizer training (`S`, `PP`, `TRN`, `MP`) on 1920 Hz carrier. |

### 2.3 Live 300-Baud Acoustic Coupler Mode (`ATM2` + `ATS37=1` or `2`)
When connected at 300 bps (Bell 103 or ITU-T V.21) with the speaker left on during carrier (`ATM2`), every byte transmitted and received over the network is pushed into the full-duplex 8N1 FSK modulator FIFOs. The speaker emits real, demodulatable 300-baud FSK audio matching the live terminal text.

---

## 3. DCE Protocol & Transport Layer (Core 0)

### 3.1 Dual-Host Serial Multiplexer (DB9 RS-232 + Native USB-C CDC-ACM)
- Monitors both `UART_NUM_1` (the 8-wire DB9 RS-232 DCE port) and the ESP32-S3 native USB OTG CDC-ACM port (`GPIO19`/`GPIO20`) when `AT$PORT=AUTO` and idle in `MODEM_STATE_COMMAND`.
- Locks to whichever port receives the first `AT` command for the duration of the session—isolating RX, TX, and `DTR`/`RTS` tracking to prevent cross-talk—and releases back to `AUTO` on hangup.
- Emits standard 10-byte USB PSTN `CDC_NOTIF_SERIAL_STATE` (`0x20`) interrupt notifications for virtual `DCD`, `DSR`, and `RI` over USB-C alongside the physical RS-232 output pins.

### 3.2 Sub-Millisecond Token-Bucket DCE Baud Rate Pacer
- Accrues fixed-point bit tokens (`1024` sub-tokens per bit) at the negotiated DCE line speed ($300\text{ bps}$ to $56000\text{ bps}$) regardless of the local DTE serial baud rate ($300$ to $230400\text{ bps}$).
- Each byte read from the TCP/TLS socket consumes 10 bit tokens (8N1) and is read from the socket **only as tokens are available**, applying natural TCP window backpressure to the remote BBS and preventing multi-kilobyte runaway buffering.
- Clamps maximum idle burst accumulation to a 25 ms window (or 2 bytes at low speeds).

### 3.3 Patented Hayes TIES (`+++`) Time-Guarded Escape State Machine
Implements the full 4-state microsecond guard-time detector (`WAIT_PRE_GUARD` $\rightarrow$ `ARMED` $\rightarrow$ `COUNTING` $\rightarrow$ `POST_GUARD`) controlled by registers `S2` (escape char, default `'+'`; $>127$ disables escape) and `S12` (guard time in 20 ms units, default $50 = 1.0\text{ s}$):
- Requires $\ge T_{\text{guard}}$ of DTE TX silence before the first `+`, $< T_{\text{guard}}$ between each of the three `+` characters, and $\ge T_{\text{guard}}$ of silence after the third `+`.
- If any character arrives early during `COUNTING` or `POST_GUARD`, or if fewer than three `+` characters are followed by $\ge T_{\text{guard}}$ of silence, the withheld `+` characters are flushed transparently to the remote host so ZMODEM binary transfers and ASCII art never false-trigger an escape.

### 3.4 RFC 854 / 856 / 1091 / 1073 Telnet & Mbed TLS Transport
- **Telnet IAC State Machine (`AT$NET=1`):** Negotiates `BINARY` (0), `ECHO` (1), `SGA` (3), `TTYPE` (24 $\rightarrow$ `ANSI`), and `NAWS` (31 $\rightarrow$ `80×24`), while doubling outbound `0xFF` bytes (`0xFF 0xFF`) and unescaping inbound `0xFF 0xFF` sequences for 8-bit ZMODEM cleanliness.
- **Non-Blocking Mbed TLS (`ATDTS` / `AT$TLS=1`):** Performs the TLS 1.2/1.3 handshake non-blockingly during the Ringback call-progress phase with SNI set to `dial_host`, `TCP_NODELAY`, coalesced TX record batching, and configurable X.509 certificate verification (`AT$TLSVFY=0|1` via `CONFIG_MBEDTLS_CERTIFICATE_BUNDLE`).
