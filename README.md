# daihitsu

**A USB HID hardware keyboard dongle (`hitsu`) that lets CLI tools and AI agents type into isolated consoles where clipboard paste and SSH cannot reach.**

*(Named after **daihitsu** (代筆) — Japanese for "writing on someone's behalf" / amanuensis; its CLI binary **`hitsu`** (筆, "brush / pen") is what does the actual typing.)*

> **NavistAuLabs project:** Built by **[Navist](https://navist.com.au)** as part of the **[Navist Secrets Ecosystem](https://navist.com.au/case-studies/setec-astronomy)** — pair `daihitsu` with **[shuhi](https://github.com/NavistAu/shuhi)** and **[inkan](https://github.com/NavistAu/inkan)** to inject secrets directly into paste-blocked consoles without ever touching the clipboard or revealing values to an agent.

Built for **Proxmox noVNC/SPICE consoles**, **PiKVM / JetKVM screens**, **BIOS/UEFI & IPMI/iDRAC/BMC consoles**, **bare-metal recovery prompts**, and remote desktop windows that block paste — as well as password fields where OS-level synthetic input is ignored.

To the target machine (or browser-hosted KVM console), `daihitsu` is a standard USB HID boot keyboard. Your host drives it over silent vendor control requests on endpoint 0 using the `hitsu` CLI.

## How it works

```mermaid
flowchart LR
    A["AI Agent / Script / CLI<br/>(shuhi → hitsu type)"] -->|"USB vendor control<br/>requests (EP0)"| B["daihitsu Dongle<br/>(ATtiny85 avr_lsusb or<br/>RP2040/SAMD21/ESP32-S3 TinyUSB)"]
    B -->|"Standard USB HID<br/>Boot Keyboard"| C["Target Console<br/>(Proxmox noVNC · PiKVM ·<br/>BIOS/BMC · Paste-blocked UI)"]
```

## Why daihitsu?

- **Built for agentic infrastructure automation:** When an AI agent is provisioning a VM through a Proxmox console, walking a PiKVM screen, or recovering a host before networking/SSH is up, `hitsu type` delivers real hardware keystrokes with configurable cadence, jitter, and target-process guards (`-pid`).
- **Zero-paste, zero-clipboard:** Pipe text on stdin or pass via environment variable (`HITSU_TYPE=... hitsu type`) — nothing touches the clipboard or process command line.
- **Clean-room, multi-board firmware (zero GPL / V-USB):**
  - **ATtiny85** boards run our clean-room [`avr_lsusb`](docs/clean-room-lsusb.md) low-speed USB 1.1 stack with host-side protocol unit tests.
  - **RP2040, SAMD21, and ESP32-S3** boards run on **TinyUSB** (MIT).
- **Hardware status feedback:** Built-in RGB/single-pin LED modes (`solid`, `blink`, `breathe`, `fade`, `idle`) show at a glance when the dongle is armed, typing, or idle.
- **Seamless with the rest of the secrets stack:** Feed `HITSU_TYPE` from **[shuhi](https://github.com/NavistAu/shuhi)** (backed by **[inkan](https://github.com/NavistAu/inkan)** + **[ffsop](https://github.com/NavistAuLabs/ffsop)** locally or **[ironbark](https://github.com/NavistAu/ironbark)** on servers) — or use the included Hammerspoon glue (`hammerspoon/hitsu.lua`) when a login form refuses clipboard paste.

## Supported hardware

10 board targets are pre-configured in [`firmware/platformio.ini`](firmware/platformio.ini):

| MCU family | USB stack | PlatformIO environments |
| --- | --- | --- |
| **ATtiny85** | Clean-room `avr_lsusb` (16.5 MHz) | `picoduino`, `digispark`, `trinket` |
| **RP2040** | TinyUSB (MIT) | `trinkey_qt2040`, `rp2040_one` |
| **SAMD21** | TinyUSB (MIT) | `trinket_m0`, `neo_trinkey` |
| **ESP32-S3** | TinyUSB (MIT) | `waveshare_esp32s3_lcd147`, `lilygo_tdongle_s3`, `m5stack_atoms3u` |

Default USB identity is `1209:0001` (`pid.codes` test ID, product `"USB Keyboard"`), overridable at build time or stored in EEPROM at runtime via `hitsu identity`.

## Quick Start

### 1. Build the `hitsu` CLI

Requires `libusb` (`brew install libusb` on macOS, `apt install libusb-1.0-0-dev` on Debian/Ubuntu) and Go 1.22+:

```sh
cd cli && go build -o ~/.local/bin/hitsu .
```

### 2. Build & flash firmware

```sh
cd firmware
uvx platformio run -e picoduino                      # or any board env from platformio.ini
../tools/flash .pio/build/picoduino/firmware.hex     # triggers `hitsu bootloader`, then uploads
```

For TinyUSB boards (`trinkey_qt2040`, `rp2040_one`, `trinket_m0`, `lilygo_tdongle_s3`, etc.), use `uvx platformio run -e <env> -t upload`.

### 3. Type into a console

```sh
# Pipe a command into a focused Proxmox / PiKVM / BIOS console
printf 'ip addr show\n' | hitsu type -layout us -cps 25

# Guard typing so it only fires if the expected terminal/browser PID is focused
printf 'systemctl restart sshd\n' | hitsu type -pid 48210 -cps 20 -jitter 0.2

# Pass a secret via environment variable (e.g. injected by shuhi, never on the command line or clipboard)
shuhi bootstrap run -- hitsu type -enter

# Check dongle status, LEDs, or abort an in-progress burst
hitsu status
hitsu led breathe cyan -period 2000 -brightness 40
hitsu abort
```

### Runtime USB identity

```sh
hitsu identity                                             # print current VID:PID and strings
hitsu identity set 1209:0001 -product "Daihitsu Keyboard"  # store custom ID in EEPROM
hitsu identity reset                                       # restore blank-EEPROM default
```

## Architecture & Docs

- [`docs/protocol.md`](docs/protocol.md) — USB endpoint-0 vendor control protocol (`TYPE`, `STATUS`, `ABORT`, `LED`, `BOOTLOADER`, `IDENTITY`).
- [`docs/clean-room-lsusb.md`](docs/clean-room-lsusb.md) — design notes for the clean-room ATtiny85 USB 1.1 stack.
- [`docs/hardware/`](docs/hardware/) — PicoDuino pinout notes, parts list, and Typst datasheet.
- [`hammerspoon/hitsu.lua`](hammerspoon/hitsu.lua) — optional macOS Hammerspoon hotkey integration (`⌃⌥⌘V`).

### ATtiny85 bootloader (optional)

Stock PicoDuino/Digispark boards ship micronucleus 1.x (5-second boot delay on every plug-in). `firmware/bootloader/daihitsu_t85` builds an on-request watchdog-only bootloader so plug-in goes straight to keyboard mode and `hitsu bootloader` enters flashing mode on demand:

```sh
tools/build-bootloader                                   # firmware/bootloader/build/{upgrade,main}.hex
tools/flash firmware/bootloader/build/upgrade.hex        # rewrites bootloader
HITSU=/nonexistent tools/flash firmware/.pio/build/picoduino/firmware.hex
```

## Limits

- Only characters present in the active layout table can be typed (`us` today; see [`cli/layout.go`](cli/layout.go)). The target console's keyboard layout must match `-layout`.
- Keystroke timing is quantised to the 10 ms USB HID interrupt poll interval.
- The dongle presents as a standard USB HID boot keyboard with whatever VID/PID and strings you configure (generic, not stealth).

## Part of the Navist Secrets Ecosystem

- **[shuhi](https://github.com/NavistAu/shuhi)** — least-privilege secret injector, trust review TUI, and leak auditor for agents (feeds `HITSU_TYPE` without exposing values).
- **[inkan](https://github.com/NavistAu/inkan)** — purpose-built macOS Touch ID approval UI and `inkan-op` SDK adapter.
- **[ffsop](https://github.com/NavistAuLabs/ffsop)** — read-only fast local 1Password SQLite reader accelerated under `inkan-op`.
- **[ironbark](https://github.com/NavistAu/ironbark)** — OpenBao-backed secrets & policy infrastructure, paired with **[openbao-plugin-secrets-onepassword](https://github.com/NavistAu/openbao-plugin-secrets-onepassword)** and **[openbao-plugin-secrets-voidstar](https://github.com/NavistAu/openbao-plugin-secrets-voidstar)**.

## Licensing

- **Noncommercial use** (personal, hobby, homelab, education, non-profit): **[PolyForm Noncommercial License 1.0.0](LICENSE)**.
- **Commercial use & hardware sales** (e.g. selling pre-flashed dongles or commercial deployment): requires a commercial licence — see **[COMMERCIAL.md](COMMERCIAL.md)**.
- **Contributors:** PRs are accepted under **[CLA.md](CLA.md)**.

---

*Built by **[Navist](https://navist.com.au)** — for more information and the full architecture story, see **[Setec Astronomy](https://navist.com.au/case-studies/setec-astronomy)**.*
