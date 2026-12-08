# Host protocol

The dongle is a USB HID boot keyboard (one interface, one interrupt-in endpoint).
The host drives it with vendor control requests on endpoint 0 addressed to the
device. These appear in no descriptor, so the device looks like a plain keyboard.

| bRequest | Direction | Data | Effect |
|---|---|---|---|
| 1 `TYPE` | OUT (`0x40`) | N × 4 bytes | Queue N key events |
| 2 `STATUS` | IN (`0xc0`) | 4 bytes | `{firmware version, free event slots, queued events, host LED bits}` |
| 3 `ABORT` | OUT | none | Drop the queue and release all keys |
| 4 `LED` | OUT | 6 bytes | `{mode, r, g, b, period ms lo, period ms hi}` |
| 5 `BOOTLOADER` | OUT | none | Reboot into micronucleus (by watchdog reset) |
| 6 `IDENTITY` | OUT | 5–55 bytes, or none | Store USB ID and names in EEPROM, then reconnect as that device; no data restores the defaults |

`wValue` and `wIndex` are unused (0).

## Key events

Each event is `{modifiers, usage, hold ms, gap ms}`:

- `modifiers`: HID modifier bits (0x01 LCtrl, 0x02 LShift, 0x04 LAlt, 0x08 LGUI, 0x10–0x80 right-hand).
- `usage`: HID keyboard usage (page 0x07), e.g. 0x04 = A. 0 sends modifiers alone, or with
  modifiers 0 is a pure pause.
- `hold`: ms between key down and key up.
- `gap`: ms after key up before the next event.

The queue holds 39 events. A `TYPE` request bigger than the free space, or not a
multiple of 4 bytes, is dropped without queuing anything, so check `STATUS` first.
Low-speed control transfers are limited to 254 bytes (63 events) per request.

Timing granularity is the 10 ms interrupt poll interval: a key event takes at least
two polls (down, up).

## LED modes

| mode | |
|---|---|
| 0 off | |
| 1 solid | `r,g,b` |
| 2 blink | on for half of `period`, off for half |
| 3 breathe | triangle fade 0 → `r,g,b` → 0 over `period` |
| 4 fade | from the current colour to `r,g,b` over `period`, then hold |
| 5 idle | the power-on state: a dim blue breathe at a Mac sleep light's pace (5 s, eased, never fully off), showing the firmware is running; `r,g,b,period` ignored |

Values are linear PWM duty (0–255). The CLI applies brightness and perceptual scaling.

## Identity

`IDENTITY` data: `{vid lo, vid hi, pid lo, pid hi, n, product[n], m, manufacturer[m]}`,
names printable ASCII, at most 24 characters each; an empty name is left out of the
descriptors. About 50 ms after the request the firmware writes EEPROM and drops off
the bus for 0.5 s so the host re-enumerates it. With blank EEPROM it defaults to
`1209:0001` (`pid.codes` test ID), product `"USB Keyboard"`, no manufacturer, and no serial number.

Because the ID can be anything, the host finds the dongle by behaviour: it sends
`STATUS` to low-speed USB devices and takes the one that answers with 4 bytes.

## Bootloader

The board runs micronucleus 2.6 built with `ENTRYMODE ENTRY_WATCHDOG`
(`firmware/bootloader/daihitsu_t85`): it starts only after a watchdog reset, so a
plug-in goes straight to the keyboard and never shows the bootloader's `16d0:0753`.
`BOOTLOADER` triggers that reset; so does the firmware's own 1 s watchdog if it hangs,
which makes a hung app recoverable over USB. A board with no app always stays in the
bootloader.
