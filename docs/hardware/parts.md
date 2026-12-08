# PicoDuino kit: Digi-Key shopping list

Parts to populate the optional relay driver and to swap the plain RGB LED for an addressable one.
Each Digi-Key number below was checked on digikey.com on 2026-11-22 (status Active, in stock that day).
Stock moves; re-check before ordering. Items marked **unverified** were not confirmed against a primary source.

## (a) Relay / motor driver (T1, D2)

| Ref | Part | Manufacturer P/N | Digi-Key P/N | Package | Notes |
|---|---|---|---|---|---|
| T1 | Nexperia PNP resistor-equipped transistor, 10 k/10 k, −50 V, −100 mA | PDTA114ET,215 | 1727-5127-1-ND (cut tape) | SOT-23 (TO-236AB) | Named on both schematics and on the back silkscreen. Datasheet: https://assets.nexperia.com/documents/data-sheet/PDTA114ET.pdf |
| D2 | onsemi small-signal diode, 75 V, 150 mA | 1N4148WS | 1N4148WSFSCT-ND (cut tape) | SOD-323F | Use if the D2 footprint is a 2-pad SOD-323/0805-size land. Datasheet in `components/onsemi-1N4148WS-datasheet.pdf` |
| D2 (alt.) | Diotec small-signal diode, 75 V, 215 mA | BAS16 | 4878-BAS16CT-ND (cut tape) | SOT-23 | Use if the D2 footprint is a 3-pad SOT-23 land |

The schematics give no part number or package for D2. In the Tindie back-side photo (`picoduino-tindie-back-2018.jpg`), the PDTA114ET land sits next to another small land whose shape cannot be read at that resolution, so the D2 package is **unverified**. Look at the board before ordering: two pads means a SOD-323 diode, three pads means a SOT-23 diode. 1N4148-class diodes are fine as flyback diodes for a 5 V relay coil at under 100 mA.

Load: connect a 5 V relay coil or small motor between OUT and GND. PB1 LOW switches it on. PB1 is shared with the green LED channel and the PB1 button. The PDTA114E gets only about 0.36 mA of base drive from its 10 k/10 k divider, so plan for a coil of a few tens of mA rather than the full 100 mA (inferred; see datasheet §3.5).

## (b) Addressable RGB LED to replace the plain RGB LED

### What is fitted now
- A 4-pad PLCC-type RGB LED, common anode, with a round lens in a light square body. It measures about **3.5 × 2.8 mm (3528 class)**, scaled from the 0.8 mm pad pitch and 3.2 × 1.6 mm body of the "680"/"152" resistor arrays beside it in `picoduino-tindie-front-closeup-2018.jpg` and `picoduino-tindie-in-fingers-2015.jpg`.
- Confidence: moderate, about 70 %. It is certainly a 4-pad PLCC-style part, 3–3.5 mm on a side. A 3.5 × 3.5 mm (3535) body cannot be ruled out from the photos. No part number is published.
- Pads: one anode (to VCC) and three cathodes, each through a 1.5 kΩ element of RN2. Cathodes go to PB0 (blue), PB1 (green) and PB2 (red), observed on the board. The physical order of the four pads is **unverified**: map it with a meter in diode mode before you remove the LED.

### Candidates (WS2812 protocol)

| Pick | Part | Manufacturer P/N | Digi-Key P/N | Size | Pinout (datasheet) | VDD |
|---|---|---|---|---|---|---|
| 1, closest footprint | SK6812MINI (3535) NeoPixel Mini, black, 10-pack | Adafruit 2686 | 1528-1541-ND | 3.5 × 3.5 mm | 1 DOUT, 2 VSS, 3 DIN, 4 VDD | 3.5–5.5 V |
| 2 | WS2812B-2020 NeoPixel Nano, 10-pack | Adafruit 4684 | 1528-4684-ND | 2.0 × 2.0 mm | 1 DOUT, 2 GND, 3 DIN, 4 VDD (**unverified**: Worldsemi datasheet not checked) | 3.7–5.3 V (**unverified**) |
| 3 | Inolux 2020 RGB with integrated IC | IN-PI20TAT5R5G5B | 1830-IN-PI20TAT5R5G5BCT-ND (cut tape) | 2.0 × 2.0 mm | 1 VDD, 2 DOUT, 3 GND, 4 DIN | 3.7–5.5 V |

Datasheets: `components/SK6812MINI-3535-datasheet.pdf` (from Adafruit) and `components/Inolux-IN-PI20TAT-2020-datasheet.pdf`.

- The SK6812MINI is the closest drop-in. A 3.5 mm square body over 3.5 × 2.8 mm pads overhangs about 0.35 mm on the short axis, and its four corner pads should land on the existing lands (**unverified** until the land pattern is measured). Adafruit warns it is for hand soldering, not reflow.
- The 2020 parts are much smaller than the 3528 lands. They need careful hand placement, or short wire bridges if their pads do not reach.

### Rework for any of them
A WS2812-type LED needs VDD, GND, DIN and DOUT. The board offers VCC on the anode pad and three GPIO-through-1.5 kΩ pads. There is no GND at the LED.

1. Rotate the new LED so its **VDD** pin lands on the old anode pad. That pad is already on VCC, so it needs no change.
2. The pad under the new **GND** pin: cut its trace to RN2 and run a short wire to GND (C1's ground end or the GND edge pad). This is one trace cut and one wire.
3. The pad under **DIN** keeps its 1.5 kΩ series element. A series resistor on DIN is normal; Inolux asks for one. The data rate is unaffected: 1.5 kΩ × a few pF is a few ns. That GPIO becomes the data pin. Prefer it to be **PB0 or PB2**. Do not use PB1 for data: the PB1 button and the relay transistor base share it.
4. The pad under **DOUT** drives its GPIO through 1.5 kΩ. That is harmless if the GPIO is an input or unused. If DOUT lands on PB1, cut that trace too: DOUT idles low and would read as a button press and switch on the relay.

Expect one or two trace cuts and one wire. Which pin lands where depends on the old pad order (see above) and the new part's pin order, so plan the rotation with the board in hand.

### Supply and logic levels
- VCC is USB 5 V with no regulator, which suits all three parts. Logic HIGH from the ATtiny85 at 5 V (V_OH ≥ 4.3 V) meets V_IH (SK6812MINI 3.4 V min; Inolux 0.7 × VDD = 3.5 V).
- With the optional Schottky fitted on VUSB, VDD is about 4.5 V, still in range.
- 3.3 V operation is not supported: the SK6812MINI needs 3.5 V minimum and the 2020 parts need 3.7 V. The PicoDuino never runs at 3.3 V anyway.
- A white WS2812-class LED at full brightness draws about 12 mA per colour, about 36 mA. The plain LED drew about 2 mA per channel. Still within a USB 100 mA budget.

### Data timing with V-USB
- At 16.5 MHz one cycle is 60.6 ns, so an 800 kHz bit (1.25 µs) is about 20 cycles. Datasheet windows: SK6812MINI T0H 0.3 µs, T1H 0.6 µs, ±0.15 µs; Inolux T0H 0.2–0.4 µs, T1H 0.58–1.0 µs; reset ≥ 80 µs. A cycle-counted bit-bang such as light_ws2812 handles this with interrupts off.
- With interrupts off, one LED frame (24 bits) blocks for about 30 µs. V-USB needs its pin-change interrupt serviced within a few cycles, so a USB packet that arrives in that window is lost and the host must retry (inferred from V-USB's interrupt-latency rules). Send LED updates rarely, right after `usbPoll()`, and not during a typing burst. Some commercial ATtiny85 + V-USB + WS2812 devices exist (for example BlinkStick, **unverified**), so the combination works in practice.
- The daihitsu firmware's Timer1 software PWM for the third channel would no longer be needed.

## Not included
- Optional D3 Schottky / PTC fuse for the VUSB line: no part chosen. The footprint size is unknown.
- 3.6 V zeners (D1, D4) and the resistor arrays: the schematics give values only. Representative types: BZV55-C3V6 (MiniMELF) and Yageo YC164 (4 × 0603 convex array, datasheet in `components/`). No Digi-Key numbers were checked for these.
