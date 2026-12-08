# PicoDuino (ATtiny85, Bobricius) hardware notes

Board: PicoDuino, designer Bobricius (SK), older PCB-edge USB-A plug PCB. Digispark-derived ATtiny85 USB board, Micronucleus bootloader.
Retired on Tindie; a USB-C successor exists (not covered).

**Start with `picoduino-datasheet.pdf`** (source `picoduino-datasheet.typ`; rebuild with `typst compile docs/hardware/picoduino-datasheet.typ`). It supersedes the notes below where they differ. For the kit shopping list (relay driver, addressable LED swap) see `parts.md`.

## Files

| File | Source |
|---|---|
| `picoduino-datasheet.pdf`, `picoduino-datasheet.typ` | Board datasheet compiled from everything here plus measurements on the daihitsu unit |
| `parts.md` | Digi-Key shopping list: PDTA114ET, flyback diode, WS2812-class LED replacements |
| `picoduino-tindie-product-page.html` | SingleFile archive of https://www.tindie.com/products/bobricius/picoduino-attiny85-arduino-rgb-led/ saved 2026-11-22 (untrusted; open in a browser, do not run) |
| `picoduino-tindie-*.jpg` | Product photos from that page, downloaded at 1032x688 from the img.tindie.com URLs in the archive (the archive embeds only thumbnails and one 516px image): `front-2018` (DSC08408), `front-closeup-2018` (DSC08414), `back-2018` (DSC08415, PB1/RST buttons, PeMi.Technology legend), `pinout-card-2016` ("navod 2016 NT"), `in-fingers-2015`, `servo-demo-2014`, `motor-demo-2014`, `i2c-lcd-demo-2014` |
| `components/SK6812MINI-3535-datasheet.pdf` | https://cdn-shop.adafruit.com/product-files/2686/SK6812MINI_REV.01-1-2.pdf |
| `components/Inolux-IN-PI20TAT-2020-datasheet.pdf` | https://inolux-corp.com/datasheet/SMDLED/Addressable%20LED/IN-PI20TAT%28X%29R%28X%29G%28X%29B_v1.3%20%281%29.pdf |
| `components/onsemi-1N4148WS-datasheet.pdf` | https://www.onsemi.com/pub/Collateral/1N4148WS-D.PDF (candidate D2 flyback diode; D2 is unnamed on the schematics) |
| `components/Yageo-YC-TC164-resistor-array-datasheet.pdf` | https://yageogroup.com/content/datasheet/asset/file/PYU-YC_TC_GROUP_51_ROHS_L (representative of the "680"/"152" 4 x 0603 arrays; maker unknown) |
| PDTA114ET datasheet (not stored) | https://assets.nexperia.com/documents/data-sheet/PDTA114ET.pdf returns 403 to curl and WebFetch |
| `picoduino-tindie-schematic.png` | https://media.tindie.com/datasheets/1283/2014-05-16-09-19-53/schema_bw.png (linked as "datasheet" on the Tindie product page; 2014 version, has "FULL version" power LED note) |
| `picoduino-schematic-duino4projects.jpg` | https://duino4projects.com/wp-content/uploads/2017/05/schematic-of-PicoDuino-Digispak-RGB-LED-Button-Relay-Driver.jpg (article https://duino4projects.com/?p=24061, copy of the Hackster text; newer revision: adds D3 diode on VUSB and a 3-pad solder jumper D10/D2 for the button) |
| `picoduino-board-photo-duino4projects.jpg` | https://duino4projects.com/wp-content/uploads/2017/05/PicoDuino-Digispak-RGB-LED-Button-Relay-Driver.jpg |
| `attiny25-45-85-datasheet-Atmel-2586.pdf` | https://ww1.microchip.com/downloads/en/DeviceDoc/atmel-2586-avr-8-bit-microcontroller-attiny25-attiny45-attiny85_datasheet.pdf (Atmel-2586 rev; the newer DS40002196G URL returned 403) |
| `micronucleus-Readme.md` | https://raw.githubusercontent.com/micronucleus/micronucleus/master/Readme.md (repo https://github.com/micronucleus/micronucleus) |
| `digispark-schematic-digistump.pdf` | https://s3.amazonaws.com/digistump-resources/files/97a1bb28_DigisparkSchematic.pdf (CC BY-SA 3.0) |

V-USB (not downloaded): https://www.obdev.at/products/vusb/index.html . Micronucleus is built on it.

Not obtained: the Hackster page (https://www.hackster.io/bobricius/picoduino-digispak-rgb-led-button-relay-driver-7f2e1e) returned 403 to curl/WebFetch.
The duino4projects article (via web.archive.org 2023 snapshot) is a verbatim copy of it. Tindie pages
(https://www.tindie.com/products/bobricius/picoduino-attiny85-arduino-rgb-led/ and .../picoduino/) were read as text only (same page, saved nothing). No
EasyEDA/GitHub/hackaday source for the PicoDuino was found.

## Answers

### RGB LED
- Part: schematic symbol `LED-TRICOLOR`, pins RED / BLU / GRN and a single common pin `A` tied to VCC. So **common anode**, active LOW (pin low = channel on). Source: both PicoDuino schematics. Plain RGB (3 discrete channels, each through a 1k5 resistor-network element RN2B/C/D), **not addressable** (no data line). Tindie/Hackster text only say "On-board RGB led"; anode/cathode is from the schematic.
- **Observed on the board (2026-11-22): PB0 = blue, PB1 = green, PB2 = red**. Common anode through 1k5 resistor-array elements, so a channel lights when its pin drives LOW.
- The schematics' labels (SDA/PB0 -> RED, SCL/PB2 -> BLU) are wrong for this unit. The back silkscreen (PB0 B, PB1 R, PB2 G) is right for PB0 but swaps PB1 and PB2. The designer's 2016 pinout card (`picoduino-tindie-pinout-card-2016.jpg`: 0 = B, 1 = G, 2 = R) matches the observation. `firmware/src/main.c` still assumes R = PB0, B = PB2.
- Package: 4-pad PLCC-type, about 3.5 x 2.8 mm (3528 class), judged from photos (moderate confidence). See `parts.md`.
- Hardware PWM: PB1 (OC0B/OC1A), PB0 (OC0A), PB4 (OC1B). PB2 has no hardware PWM on the ATtiny85 (datasheet). Tindie: "PWM on 3 pins".
- PB1 also drives the relay transistor and (Tindie) one button label, so LED/relay/button share pins; PB0/PB2 are also I2C SDA/SCL (with 1k5 LED resistors acting as the only pull path; the schematic shows no separate SDA/SCL pull-ups, inferred).
- Green LED flashes during the Micronucleus classic bootloader (Tindie).

### Buttons
This unit (older PeMi.Technology PCB) has **two buttons, RESET and PB1**, matching the Tindie text and the back-side photo `picoduino-tindie-back-2018.jpg`. The single-button jumper described next belongs to a later revision.

Tindie lists "RESET button" and "PB1 button" on the back; duino4projects/Hackster describes ONE button on a **solder jumper** that selects Reset (bootloader entered by pressing; no unplug) or **PB0 / Digital 0** (bootloader entered by holding while plugging in; button readable in sketch, "good for one key keyboard"). The newer schematic shows the jumper D10/D2 (3 pads) between SDA(PB0), the button, and RES. The user's "two tactile buttons" is not confirmed by the schematics (only one switch is drawn, to GND). The Tindie "PB1 button" label conflicts with the Hackster "PB0" jumper text; schematic net is SDA = PB0. Inferred: second button, if populated, is the other jumper option.

### Unpopulated relay-driver footprints
- Schematic block (boxed, "Only in FULL version" on the old one): **T1 = PDTA114ET** (a digital PNP transistor with built-in bias resistors, SOT-23, not a MOSFET), base from **PB1**, emitter VCC, collector to net **REL** (edge pad 3 of header U$2, the pad labelled OUT on the silkscreen, inferred), and **D2** flyback diode from REL to GND. Tindie: "optional transistor with diode for driving small motor or relay on PB1, max 100 mA".
- Because the transistor is PNP high-side, PB1 LOW turns the load ON (inferred from the symbol, and from PB1 also being the LED green channel, so the LED lights when the relay is driven).
- Parts to fit: PDTA114ET (or any digital PNP, 10k/10k) + flyback diode D2 (drawn anode GND, cathode REL, i.e. reverse-biased in normal use; inferred from symbol) + a relay/small motor (max 100 mA per Tindie) between REL and GND. The POWER LED + 1k5 is in the same "FULL version only" box.
- Other edge-header nets: GND, VCC, SDA, SCL, PB1, REL, RES, USBM, USBP (10-pin U$2).

### Power LED, USB, clock
- Power LED: drawn VCC -> LED -> 1k5 -> GND, FULL version only (old schematic); likely unpopulated on a basic board.
- USB: 68R series resistors RN1A/RN1D on D- (PB3) and D+ (PB4); dual 3.6 V zener to GND (labelled "3.6V dual zener" on the old schematic; D1/D4 on the new); **1k5 pull-up from VCC to D-** (RN2A; Tindie text: "Pin 3 has a 1.5k pull-up", D- is PB3 per schematic). 100n decoupling C1 on VCC. Digispark original uses 66.5R, 1k5, 3.6 V zeners (digispark-schematic-digistump.pdf).
- Newer PicoDuino schematic: D3 diode with solder jumper JUMPER1 between VCC and VUSB (fuse/jumper on old). It is a protection footprint, bridged by default; the 2016 pinout card says "cut trace here and add any protection (PTC fuse, schottky diode)". Why it is optional is in datasheet §3.6. No regulator on PicoDuino (Digispark has 78M05 + 5V Schottky); VCC is USB 5 V.
- Clock: no crystal in any schematic. The 16.5 MHz comes from the internal RC oscillator via PLL, tuned by Micronucleus/V-USB; not stated in the PicoDuino sources (datasheet: internal PLL 64 MHz/ 16 MHz mode; micronucleus README: see file). Inferred, not sourced for this board.
- Datasheet/bootloader: Micronucleus t85 variants (classic = bootloader on every plug-in; "Activated with RESET"; "Activated with Button HOLD") per Hackster/duino4projects. Reset fuse left enabled, programmable by USBASP/Arduino ISP. Flash ~6 KB after bootloader.
