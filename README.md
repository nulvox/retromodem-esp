# RetroModem-ESP

Back in the 1980s and 1990s, going online was a physical, sensory event. You flipped a heavy rocker switch on a desktop modem, watched a row of red indicator lights blink to life, typed a phone number into your favorite terminal program, and listened as the modem clicked off-hook, dialed the number, and sang its familiar chorus of warbles and static while negotiating a connection to a local Bulletin Board System (BBS).

**RetroModem-ESP** brings that entire experience back—without needing a landline. It turns an inexpensive ESP32-S3 microcontroller into a classic external dial-up modem that bridges vintage (and modern) computers to internet-hosted BBSs over Wi-Fi.

---

## What It Feels Like to Use

- **Sounds like the real thing:** Instead of playing back canned MP3 recordings, the modem synthesizes its own dial tones, Touch-Tone beeps, rotary pulse clicks, and handshake audio live through a built-in speaker. You can even choose which era of modem you want to hear—from a 300-baud acoustic coupler from 1980 up to a 56k modem from 1998.
- **Looks the part:** Drives the classic strip of 9 front-panel status lights (`PWR`, `WIFI`, `AA`, `OH`, `SD`, `RD`, `TR`, `CS`, `CD`) that blink in time with your data, plus a small status screen.
- **Works with old and new computers alike:** Plug a vintage DOS PC, Amiga, Macintosh, or CP/M machine into the 9-pin serial port, or plug a modern computer into the USB-C port.
- **Flip-the-switch simple:** Because it runs directly on a microcontroller rather than a miniature Linux computer, it turns on in under a second and can be powered off with a physical switch at any time without corrupting an SD card.

---

## Documentation & Guides

Whether you just want to try the firmware on a bare board, dial into your first BBS, or build a full desktop unit, start with the guide that fits what you're doing:

- **[Getting Started & Flashing Guide](docs/getting-started.md)**  
  How to load the firmware onto an ESP32-S3 board (using your web browser, a container, or Nix—no developer tools required) and get it on your Wi-Fi network.

- **[User's Guide: Calling Your First BBS](docs/user-guide.md)**  
  How to dial BBSs from a terminal program, save your favorite boards to the built-in phonebook, adjust the speaker volume, and switch between classic modem speeds.

- **[Hardware & Wiring Guide](docs/hardware.md)**  
  The parts list and pin connections for wiring up the speaker amplifier, RS-232 serial port, status lights, and OLED screen.

- **[Engineering & DSP Architecture](docs/architecture.md)**  
  For the curious and the builders who want to look under the hood: how the 24 kHz DSP audio synthesizer, ITU-T/Bell handshake state machines, RS-232 signaling, and dual-core firmware work.
