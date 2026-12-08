# Clean-Room Specification: ATtiny85 USB 1.1 Low-Speed Device Stack (`avr_lsusb`)

This specification is derived solely from:
- Universal Serial Bus Specification, Revision 1.1 / 2.0 (Low-Speed 1.5 Mbps signaling, NRZI, bit stuffing, packet formats, Chapter 8 & Chapter 9)
- USB Device Class Definition for Human Interface Devices (HID) 1.11
- Atmel/Microchip ATtiny25/45/85 Datasheet (8-bit AVR instruction set, cycle timings, PCINT/INT0, PLL 16.5 MHz RC oscillator `OSCCAL`, PORTB I/O)
- `docs/protocol.md` (the `daihitsu` host-device vendor control request protocol)

**Clean-room rule:** Implementers of `firmware/avr_lsusb/` must work strictly from this specification and standard USB/AVR datasheets. Do not read or reference any third-party AVR USB library.

---

## 1. Electrical & Timing Target (ATtiny85 @ 16.5 MHz)

- **MCU:** ATtiny85 (`-mmcu=attiny85`), 8 KB flash (~6 KB usable with bootloader), 512 bytes SRAM, 512 bytes EEPROM.
- **System clock:** 16.5 MHz derived from the ATtiny85 internal 8 MHz RC oscillator + 8× PLL divided by 4 (`CLKSEL = 0001`, HF PLL clock, nominal 16.0 MHz tuned upward to **16.5 MHz** via `OSCCAL`).
- **Bit rate:** USB 1.1 Low-Speed is **1.500 Mbps ± 1.5%** (bit period = 666.67 ns).
- **Cycles per bit:** `16.5 MHz / 1.5 MHz = 11.000` CPU cycles per USB bit time (exact integer!).
- **Pins (configurable via compile-time macros, same port `PORTB`):**
  - `LSUSB_PORT` = `PORTB`, `LSUSB_DDR` = `DDRB`, `LSUSB_PIN` = `PINB`
  - `LSUSB_DMINUS_BIT` = `3` (PB3, physical pin 2 on DIP-8) — has external 1.5 kΩ pull-up to 3.3–3.6 V (Low-Speed idle = `J` state: D− high, D+ low).
  - `LSUSB_DPLUS_BIT` = `4` (PB4, physical pin 3 on DIP-8).
  - `LSUSB_MASK` = `(1 << LSUSB_DMINUS_BIT) | (1 << LSUSB_DPLUS_BIT)` (`0x18`).
  - Both pins sit on `PCINT0_vect` (`GIMSK |= (1<<PCIE)`, `PCMSK |= (1<<LSUSB_DPLUS_BIT)` or `DMINUS_BIT`).
- **Bus states (Low-Speed):**
  - `J` (idle): D− = 1, D+ = 0 (`PINB & MASK == (1 << DMINUS_BIT)`)
  - `K`: D− = 0, D+ = 1 (`PINB & MASK == (1 << DPLUS_BIT)`)
  - `SE0` (Single-Ended Zero): D− = 0, D+ = 0 (`PINB & MASK == 0`)
  - `SE1` (invalid): D− = 1, D+ = 1
- **Disconnect / Reconnect:**
  - `lsusb_disconnect()`: drive both D+ and D− low as outputs (`DDRB |= MASK; PORTB &= ~MASK;`) to present SE0 (bus reset / detach).
  - `lsusb_connect()`: release both pins to high-Z inputs (`DDRB &= ~MASK; PORTB &= ~MASK;`) so the external 1.5 kΩ pull-up on D− pulls D− high (`J` idle).

---

## 2. Clock Calibration (`OSCCAL`)

- USB Low-Speed hosts emit a **Keep-Alive EOP** (`SE0` for 2 bit times = 1.33 µs) every **1.000 ms ± 0.05%** (every 16,500 CPU cycles at 16.5 MHz).
- On USB bus reset (sustained `SE0` > 2.5 µs, typically 10 ms), after `SE0` ends and `J` resumes, measure the cycle count between two consecutive Keep-Alive `SE0` pulses (or measure a 1 ms frame interval using a tight loop of known cycle count, e.g. 5 cycles/iter -> target 3,300 iterations = 16,500 cycles) and binary-search / step `OSCCAL` until within ±0.5% of 16.5 MHz.
- Calibration must feed the watchdog (`wdr`) or complete within < 30 ms so it never trips the 1 s WDT.

---

## 3. Physical Layer (`lsusb_phy.S`)

### 3.1 USB 1.1 Low-Speed Line Coding
- **Bit order:** LSB first on the wire.
- **NRZI:** A logical `0` is encoded as a **transition** (`J↔K`); a logical `1` is encoded as **no transition**.
- **Bit stuffing:** After **6 consecutive logical `1`s**, the transmitter MUST insert a single logical `0` (a forced transition). The receiver MUST discard the bit immediately following 6 consecutive `1`s.
- **SYNC pattern:** 8 bits `00000001` (LSB first -> `K, J, K, J, K, J, K, K` on the wire). The final two `K`s (`1`) mark the end of SYNC; the first bit of the PID follows immediately.
- **EOP (End of Packet):** `SE0` for **2 bit times** (22 cycles) followed by `J` for **1 bit time** (11 cycles), then release bus to high-Z.

### 3.2 Receive Path (ISR on `PCINT0_vect`)
- Triggered on the start of SYNC (`J -> K` transition on D+/D−).
- **Sampling timing:** Synchronize to the `K, K` end-of-SYNC transition, then sample each subsequent bit near the middle of its **11-cycle** bit window.
- **Edge resynchronization (DPLL):** On every observed `J↔K` transition, nudge the sample phase back to the center of the bit cell to tolerate ±1.5% clock drift over a full 11-byte packet (PID + 8 data bytes + 2 CRC16 bytes = 88 bits + up to 14 stuffed bits = 102 bits).
- **Bit unstuffing:** Track consecutive `1`s; when count reaches 6, skip the next bit (verify it is a transition / `0`, else abort packet).
- **Packet termination:** Detect `SE0` (`(PINB & MASK) == 0`). Store received byte count (including PID and CRC) into a small receive buffer (`LSUSB_RX_BUF_SIZE = 12` bytes: 1 PID + 8 data + 2 CRC16 + 1 spare).
- **Maximum ISR latency / turnaround:** USB 1.1 requires device response (`ACK`, `NAK`, `STALL`, or `DATA0`/`DATA1`) within **7.5 bit times** (82.5 cycles at 16.5 MHz) of the host's EOP!
  - Therefore, for time-critical tokens (`IN`, `DATA0`/`DATA1` after `OUT`/`SETUP`), the ISR must either send the immediate handshake (`ACK`/`NAK`/`STALL`) or pre-staged TX buffer **directly from the ISR** within the turnaround window, while handing decoded SETUP/OUT payloads to `lsusb_poll()` in the main loop.

### 3.3 Transmit Path (`lsusb_tx_packet`)
- Given a buffer `[PID, payload..., CRC_lo, CRC_hi]` of length `1..=11` bytes (already including PID and CRC):
  1. Drive `J` then transition into SYNC (`K J K J K J K K`), **11 cycles per bit** exact.
  2. For each byte, LSB first:
     - If bit == `1`: keep line state (`J` or `K`), increment `ones` counter. If `ones == 6`, wait 11 cycles, toggle line state (`0` stuff bit), reset `ones = 0`.
     - If bit == `0`: toggle line state (`J↔K`), reset `ones = 0`.
     - Every bit cell MUST be **exactly 11 cycles** (including branch/loop/byte-load paths).
  3. Emit EOP: drive `SE0` for **22 cycles** (2 bit times), drive `J` for **11 cycles** (1 bit time), then switch `DDRB &= ~MASK` (high-Z).

---

## 4. Protocol Layer (`lsusb_proto.c`, Pure Portable C)

Must compile cleanly both with `avr-gcc` (for ATtiny85) AND with host `clang`/`gcc` (for unit/protocol simulation tests).

### 4.1 PIDs & CRCs (USB 1.1 §8.3)
- Token PIDs: `OUT = 0xE1`, `IN = 0x69`, `SETUP = 0x2D`
- Data PIDs: `DATA0 = 0xC3`, `DATA1 = 0x4B`
- Handshake PIDs: `ACK = 0xD2`, `NAK = 0x5A`, `STALL = 0x1E`
- **CRC5** (tokens, 11-bit `{addr[6:0], endp[3:0]}`): polynomial `x^5 + x^2 + 1` (reflected `0x14`), init `0x1F`, final XOR `0x1F`.
- **CRC16** (data payloads, 0..8 bytes): polynomial `x^16 + x^15 + x^2 + 1` (reflected `0xA001`), init `0xFFFF`, final XOR `0xFFFF`, transmitted LSB first.

### 4.2 Endpoints
- **EP0 (Control, max packet size 8 bytes):**
  - Standard Device requests:
    - `GET_STATUS` (`0x00`) -> 2 zero bytes
    - `CLEAR_FEATURE` (`0x01`) / `SET_FEATURE` (`0x03`) -> zero-length ACK
    - `SET_ADDRESS` (`0x05`) -> adopt new 7-bit address **only after** the zero-length Status IN stage completes!
    - `GET_DESCRIPTOR` (`0x06`) -> delegates to app callback for `DEVICE (1)`, `CONFIGURATION (2)`, `STRING (3)`, `HID (0x21)`, `HID_REPORT (0x22)`. Splits responses > 8 bytes into 8-byte `DATA1`/`DATA0` alternating packets (and sends ZLP if exact multiple of 8 and shorter than `wLength`).
    - `GET_CONFIGURATION` (`0x08`) / `SET_CONFIGURATION` (`0x09`)
  - HID Class & Vendor requests (`(bmRequestType & 0x60) != 0`):
    - Delegates SETUP packet (`uint8_t setup[8]`) to application callback `lsusb_on_setup(const uint8_t setup[8], const uint8_t **reply_ptr, uint16_t *reply_len)`:
      - Return `LSUSB_SETUP_REPLY` (send `*reply_ptr` of `*reply_len` bytes in IN stage, or ZLP if 0)
      - Return `LSUSB_SETUP_DATA_OUT` (expect OUT data stage chunks passed to `lsusb_on_out_data(const uint8_t *data, uint8_t len, uint8_t is_last)`)
      - Return `LSUSB_SETUP_STALL` (stall EP0)
- **EP1 IN (Interrupt, max packet size 8 bytes, polling interval 10 ms):**
  - Holds a single 8-byte staged HID report buffer with DATA0/DATA1 toggle (reset to DATA0 on `SET_CONFIGURATION` and bus reset).
  - If a report is staged, `IN` to EP1 transmits `DATA0`/`DATA1` + 8 bytes + CRC16; on host `ACK` (or after TX completion), marks EP1 ready (`lsusb_ep1_ready() == 1`) and flips the data toggle.
  - If no report is staged, `IN` to EP1 responds with `NAK`.

### 4.3 Public C API (`lsusb.h`)
```c
#define LSUSB_SETUP_STALL    0
#define LSUSB_SETUP_REPLY    1
#define LSUSB_SETUP_DATA_OUT 2

void    lsusb_init(void);
void    lsusb_poll(void);
void    lsusb_disconnect(void);
void    lsusb_connect(void);
uint8_t lsusb_ep1_ready(void);
void    lsusb_ep1_send(const uint8_t *data, uint8_t len); /* len <= 8 */

/* Application callbacks: */
uint8_t lsusb_on_setup(const uint8_t setup[8], const uint8_t **reply, uint16_t *reply_len);
void    lsusb_on_out_data(const uint8_t *data, uint8_t len, uint8_t is_last);
```

### 4.4 Resource Budget (ATtiny85)
- **Flash:** `avr_lsusb` <= 2,800 bytes (leaving > 3,200 bytes for `daihitsu` app + descriptors + LEDs).
- **SRAM:** `avr_lsusb` <= 120 bytes (leaving ~390 bytes for `daihitsu`'s 160-byte queue + stack).
- **Interrupt safety:** Must tolerate brief 1-instruction naked Timer1 ISRs (`cbi`/`sbi` + `reti`) or allow the app to disable Timer1 during active USB packets.
