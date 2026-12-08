// PicoDuino (ATtiny85, Bobricius) board datasheet.
// Build: typst compile docs/hardware/picoduino-datasheet.typ   (from the repo root)
// Colours: body #000 on #fff (21:1); title band #fff on #1b2f4b (13:1);
// table head #000 on #e6e9ee (17:1); warning #7a0000 on #fff (11:1). All meet WCAG AAA 7:1.

#let ink = rgb("#000000")
#let navy = rgb("#1b2f4b")
#let pale = rgb("#e6e9ee")
#let warn = rgb("#7a0000")
#let docrev = "Rev. A, 2026-11-22"

#set document(title: "PicoDuino ATtiny85 USB board: datasheet", author: "daihitsu project")
#set page(
  paper: "a4",
  margin: (x: 16mm, top: 20mm, bottom: 18mm),
  header: context if counter(page).get().first() > 1 [
    #set text(8pt)
    PicoDuino (ATtiny85) board datasheet #h(1fr) #docrev
    #line(length: 100%, stroke: 0.4pt + ink)
  ],
  footer: context [
    #set text(8pt)
    Community datasheet; not issued by the designer.
    #h(1fr) Page #counter(page).display() / #counter(page).final().first()
  ],
)
#set text(font: ("Helvetica Neue", "Helvetica", "Arial"), size: 9.5pt, fill: ink)
#set par(justify: true, leading: 0.55em)
#let sb(x) = box(text(size: 0.7em, baseline: 0.25em, x))
#set table(align: left + horizon)
#show table: set par(justify: false)
#set heading(numbering: "1.1")
#show heading.where(level: 1): it => block(above: 1.3em, below: 0.6em, width: 100%)[
  #set text(12pt, weight: "bold")
  #it
  #v(-0.5em)
  #line(length: 100%, stroke: 0.8pt + navy)
]
#show heading.where(level: 2): set text(10.5pt)
#set table(stroke: 0.4pt + ink, inset: (x: 4pt, y: 3pt))
#show table.cell.where(y: 0): set text(weight: "bold")
#set table(fill: (_, y) => if y == 0 { pale })
#show figure.caption: set text(8.5pt)

#let inferred = text(fill: warn, weight: "bold")[(inferred)]
#let observed = text(weight: "bold")[(observed)]
#let note(body) = block(stroke: (left: 2pt + warn), inset: (left: 6pt, y: 3pt), width: 100%, body)

// ---------------- Title block ----------------
#block(fill: navy, inset: 10pt, width: 100%, radius: 2pt)[
  #set text(fill: white)
  #grid(columns: (1.3fr, 1fr), gutter: 12pt, align: (left + horizon, right + horizon),
    [#text(20pt, weight: "bold")[PicoDuino]\
     #text(11pt)[ATtiny85 USB development board with RGB LED, two buttons and relay driver]],
    [#text(9pt)[Designer: Bobricius (PeMi.Technology, SK)\
     Board: PCB-edge USB plug, 12 × 23 mm, 2013–2014 design\
     Document: #docrev]],
  )
]

#v(4pt)
#grid(columns: (1.15fr, 1fr), gutter: 10pt,
  [
    = Overview
    The PicoDuino is a Digispark-derived ATtiny85 board that plugs straight into a USB port.
    A Micronucleus bootloader lets it be reprogrammed over USB with no programmer; the reset pin is left
    enabled, so an ISP programmer can also replace or repair the bootloader. The board adds a common-anode
    RGB LED, a RESET button and a PB1 button, and footprints for a high-side transistor that switches a small
    relay or motor (max. 100 mA) from PB1.

    == Features
    - ATtiny85 (8 KB flash, 512 B SRAM, 512 B EEPROM), 16.5 MHz from the internal RC oscillator and PLL #inferred
    - USB 1.1 low-speed via V-USB (bit-banged): D− on PB3, D+ on PB4, 68 Ω series, 3.6 V zener clamps, 1.5 kΩ pull-up on D−
    - Micronucleus bootloader (as shipped: v1.11, USB 16d0:0753; daihitsu replaces it with an on-request 2.6 build), about 6 KB free for the application
    - Reset enabled: ISP with USBasp, AVR Dragon or Arduino-as-ISP
    - RGB LED, common anode, 1.5 kΩ per channel; PB0 blue, PB1 green, PB2 red #observed
    - RESET button and PB1 button on the back
    - Optional relay driver: PDTA114ET digital PNP + flyback diode, output pad OUT
    - I²C (USI) on PB0/PB2, SPI (USI), PWM on PB0, PB1, PB4, ADC on PB2–PB5
    - Optional fuse/diode footprint with bypass jumper on the USB 5 V line
  ],
  [
    #figure(image("picoduino-tindie-front-closeup-2018.jpg", width: 100%),
      caption: [Front: ATtiny85 (SOIC-8), RGB LED, resistor arrays "680" (RN1, 68 Ω) and "152" (RN2, 1.5 kΩ). Tindie product photo.])
    #figure(image("picoduino-tindie-back-2018.jpg", width: 100%),
      caption: [Back: PB1 and RST buttons, PDTA114ET footprint, "cut for…" jumper, www.PeMi.Technology pin legend. Tindie product photo.])
  ],
)

#pagebreak()
= Pinout

#figure(
  table(columns: (auto, auto, 1.5fr, 2.2fr, auto),
    table.header[SOIC pin][Port][ATtiny85 functions (datasheet §1)][Board usage][Pad label],
    [1], [PB5], [RESET, dW, ADC0, PCINT5], [Reset (RST button to GND, ISP reset). Reset fuse not disabled.], [RES],
    [2], [PB3], [ADC3, XTAL1, CLKI, #overline[OC1B], PCINT3], [USB D− via 68 Ω (RN1A); 1.5 kΩ pull-up to VCC (RN2A); 3.6 V zener], [3 / D−],
    [3], [PB4], [ADC2, XTAL2, CLKO, OC1B (PWM), PCINT4], [USB D+ via 68 Ω (RN1D); 3.6 V zener], [4 / D+],
    [4], [GND], [Ground], [Ground, USB GND], [GND],
    [5], [PB0], [MOSI, DI, SDA, AIN0, OC0A (PWM), #overline[OC1A], AREF, PCINT0], [LED *blue* via 1.5 kΩ (RN2B) #observed; I²C SDA; ISP MOSI], [0 / SDA],
    [6], [PB1], [MISO, DO, AIN1, OC0B (PWM), OC1A (PWM), PCINT1], [LED *green* via 1.5 kΩ (RN2D) #observed; PB1 button; T1 base (relay); ISP MISO], [1],
    [7], [PB2], [SCK, USCK, SCL, ADC1, T0, INT0, PCINT2], [LED *red* via 1.5 kΩ (RN2C) #observed; I²C SCL; ISP SCK. No hardware PWM.], [2 / SCL],
    [8], [VCC], [Supply], [USB 5 V (via jumper / optional fuse or diode)], [+5 / +5V],
  ),
  caption: [Pin assignment. "Observed" entries were measured on the unit described here and override the schematic and silkscreen (see Errata).],
)

#grid(columns: (1fr, 1fr), gutter: 10pt,
  [
    == Edge pads
    Ten edge pads, schematic header U\$2 (10\_PIN\_EDGE). Top side (even pins): GND, VCC (+5), SDA (0), SCL (2), PB1 (1).
    Bottom side (odd pins): GND, REL (OUT), RES, USBM (3 D−), USBP (4 D+). The USB plug fingers carry GND, D+, D−, +5V.
    Pads 0, 1, 2, GND and +5 form one row that fits a breadboard (Tindie).

    == ISP connection
    #table(columns: (auto, auto, auto),
      table.header[ISP signal][Port][Pad],
      [MOSI], [PB0], [0 / SDA], [MISO], [PB1], [1], [SCK], [PB2], [2 / SCL],
      [RESET], [PB5], [RES], [VCC], [—], [+5], [GND], [—], [GND],
    )
    The designer's pinout card: "+5V from programmer. Do not connect to USB while programming."
  ],
  [
    #figure(image("picoduino-tindie-pinout-card-2016.jpg", width: 100%),
      caption: [Designer's 2016 pinout card (Tindie). Its LED colours (0 = B, 2 = R, 1 = G) match the observed mapping. It describes a later revision with one button on a PB0/RESET solder jumper.])
  ],
)

= Functional description

== Microcontroller
ATtiny85 in SOIC-8 (body size suggests the 208-mil 8S2 package of the ATtiny85-20SU #inferred). There is no crystal; V-USB needs
16.5 MHz, which Micronucleus gets from the internal 8 MHz RC oscillator through the 64 MHz PLL (CKSEL = 0001, ÷4) and tunes against
USB frame timing #inferred. C1 (100 nF) decouples VCC. Fuse settings were not read from this unit.

== USB interface
D− (PB3) and D+ (PB4) each pass through a 68 Ω element of resistor array RN1 (marking "680"). A 3.6 V zener from each line to
GND (D1, D4 on the newer schematic; "3.6V dual zener" on the 2014 schematic) clamps the 5 V port levels to USB signalling levels.
RN2A (1.5 kΩ) pulls D− to VCC, which identifies a low-speed device. The pull-up stays connected, so PB3 reads high unless driven
low (Tindie: "you'd have to overpower this to pull this pin low"). PB3 and PB4 are free for other uses only when the sketch does not use USB.

#note[The Tindie text calls Pin 3 "USB+" and Pin 4 "USB−". Both schematics, the PCB legend ("4 D+", "3 D−") and the 1.5 kΩ pull-up on Pin 3 say PB3 = D−, PB4 = D+.]

== RGB LED
Plain (not addressable) RGB LED, common anode tied to VCC; each cathode reaches its port pin through a 1.5 kΩ element of RN2
(marking "152"). A channel lights when its pin drives LOW. With VCC = 5 V the channel current is about (5 V − V#sb[F]) / 1.5 kΩ,
roughly 2 mA red and 1.3 mA green or blue #inferred. Only PB0 (blue) and PB1 (green) have hardware PWM; red on PB2 needs software PWM.

Package: a 4-pad PLCC-type RGB LED with a round lens, about 3.5 × 2.8 mm (3528 class), scaled from the 0.8 mm pad pitch of the
3.2 × 1.6 mm resistor arrays in the product photos #inferred. The part number is not published.

The LED paths double as weak pull-ups: a floating pin sits near VCC − V#sb[F] through its LED. The designer sells this as
"integrated I²C pull-up". Expect the LED to glow on SDA/SCL traffic and the bus high level to be soft; add proper pull-ups for
fast or long buses #inferred.

== Buttons
Two tactile buttons on the back, labelled PB1 and RST (Tindie: "RESET button on back, PB1 button on back"). Each closes to GND #inferred.
RST resets the MCU, which restarts the bootloader. Pressing PB1 pulls PB1 low, so the green LED lights and, if fitted, the relay
transistor turns on #inferred. Read PB1 with the internal pull-up enabled.

== Relay / motor driver (optional)
T1 = PDTA114ET, a PNP resistor-equipped transistor (R1 = R2 = 10 kΩ, −50 V, −100 mA, SOT-23). Emitter to VCC, base from PB1,
collector to net REL (pad OUT). D2 sits between REL (cathode) and GND (anode) as a flyback diode. Connect the load between
OUT and GND (pinout card). PB1 LOW switches the load ON, so the load runs whenever the green LED is on or the PB1 button is pressed,
including the green flashes during bootloader activity #inferred.

#note[The 100 mA rating is the transistor's limit. With PB1 at 0 V the built-in 10 k/10 k divider gives only about 0.36 mA of base
current, so the transistor saturates well only up to a few tens of mA. Near 100 mA it drops several volts and may exceed its
250 mW dissipation #inferred. Check the Nexperia datasheet before you size a load.]

== Power
There is no regulator: VCC is the USB 5 V (VBUS) line. Between VUSB and VCC sits a footprint for an optional series part,
bridged by default by a solder jumper. The 2014 schematic draws it as FUSE + JUMPER, the newer one as D3 + JUMPER1. The pinout
card says: "You can cut trace here and add any protection (PTC fuse, schottky diode)" and warns "5V is direct from USB. Do not
connect external power supply if you are connected to USB".

*What it is for* (sourced from the card above, plus reasoning marked #inferred):
- A PTC fuse protects the host port from a short or overload on +5 or OUT (motor, relay, miswired shield).
- A Schottky diode (anode VUSB, cathode VCC) stops an external 5 V supply on the +5 pad from back-feeding the host's VBUS,
  so the board can be powered externally while plugged in #inferred.

*Why it is optional* #inferred:
- A Schottky drops about 0.3–0.45 V, so VCC falls to about 4.3–4.7 V on a healthy port and lower on a weak hub or long cable.
  The ATtiny85 (non-V) speed grade is 10 MHz at 2.7 V rising linearly to 20 MHz at 4.5 V (datasheet §21.3, Fig. 21-2). Read that way,
  16.5 MHz needs about 3.9 V, and the full-speed grade needs 4.5 V. The diode eats much of the margin, and every millivolt of drop also
  dims the blue and green LEDs (V#sb[F] about 3 V) and lowers the USB high level.
- A PTC adds resistance and voltage drop under load and costs board space and money. A bare USB stick rarely needs either.
- So the board ships bridged, which is the Digispark behaviour without its MBR0520 diode and 78M05. Builders who power from
  an external supply cut the jumper and fit a part.

#note[The newer schematic draws D3 with its anode on VCC and its cathode on VUSB. That orientation would block USB power if the jumper were cut.
A diode fitted for back-feed protection must point from VUSB (anode) to VCC (cathode) #inferred.]

Power LED: the 2014 schematic shows a power LED and 1.5 kΩ, "Only in FULL version". It is likely absent on this unit.

= Electrical characteristics
Board values are from the schematics or measurements, or are #inferred. Chip limits are quoted from the Atmel ATtiny25/45/85
datasheet, 2586Q–AVR–08/2013, §21 ("DS").

#table(columns: (2.2fr, auto, auto, auto, auto, 2fr),
  table.header[Parameter][Min][Typ][Max][Unit][Source / condition],
  [Supply voltage VCC (from USB)], [—], [5.0], [—], [V], [USB VBUS, no regulator],
  [Max. operating voltage (abs. max.)], [], [], [6.0], [V], [DS §21.1],
  [Voltage on I/O pins (abs. max.)], [−0.5], [], [VCC+0.5], [V], [DS §21.1],
  [Voltage on RESET (abs. max.)], [−0.5], [], [13.0], [V], [DS §21.1 (HV programming)],
  [DC current per I/O pin (abs. max.)], [], [], [40], [mA], [DS §21.1],
  [DC current VCC/GND pins (abs. max.)], [], [], [200], [mA], [DS §21.1],
  [Σ I#sb[OL] or Σ I#sb[OH], all ports], [], [], [60], [mA], [DS Table 21-1 notes 4, 5],
  [V#sb[OL] at I#sb[OL] = 10 mA, VCC = 5 V], [], [], [0.6], [V], [DS Table 21-1],
  [V#sb[OH] at I#sb[OH] = −10 mA, VCC = 5 V], [4.3], [], [], [V], [DS Table 21-1],
  [V#sb[IL] / V#sb[IH] (VCC 2.4–5.5 V)], [], [], [0.3 / 0.6], [×VCC], [DS Table 21-1 (V#sb[IH] is min.)],
  [I/O pull-up resistor], [20], [], [50], [kΩ], [DS Table 21-1],
  [RESET pull-up resistor], [30], [], [60], [kΩ], [DS Table 21-1],
  [Clock for USB], [], [16.5], [], [MHz], [internal RC + PLL #inferred],
  [Min. VCC for 16.5 MHz], [3.9], [], [], [V], [DS Fig. 21-2, linear interpolation #inferred],
  [MCU supply current, active 8 MHz, 5 V], [], [5], [8], [mA], [DS Table 21-1 (more at 16.5 MHz)],
  [LED channel current (pin LOW)], [], [1.3–2], [], [mA], [1.5 kΩ, V#sb[F] 2–3 V #inferred],
  [OUT load current (T1)], [], [], [100], [mA], [Tindie; see §3.5 note],
  [T1 collector–emitter voltage], [], [], [50], [V], [Nexperia PDTA114ET],
  [USB D− pull-up], [], [1.5], [], [kΩ], [schematic RN2A],
  [USB series resistors], [], [68], [], [Ω], [schematic RN1A, RN1D],
  [USB line clamp (zener)], [], [3.6], [], [V], [schematic],
)

= Schematics

#figure(image("picoduino-schematic-duino4projects.jpg", width: 92%),
  caption: [Newer schematic (via duino4projects / Hackster, about 2017). Adds D3 with JUMPER1 on VUSB and a 3-pad jumper D10/D2 that puts one button on SDA (PB0) or RES. LED colour labels are wrong for this unit (see Errata).])

#figure(image("picoduino-tindie-schematic.png", width: 92%),
  caption: [2014 schematic linked as "Datasheet" on the Tindie page (media.tindie.com/datasheets/1283/…/schema_bw.png). FUSE + JUMPER on VUSB; relay driver and power LED boxed "Only in FULL version".])

= Mechanical
#grid(columns: (1fr, 1fr), gutter: 10pt,
  [
    - Outline: 12 × 23 mm (Tindie: "slim design 12x23 mm"). A 2015 Tindie banner says 12 × 27 mm, probably including the plug fingers or an earlier outline #inferred.
    - 12 mm is the width of a USB-A plug; the board plugs in directly through PCB-edge fingers. Fingers and edge pads are gold plated (Tindie review).
    - Edge pads at the far end: one row of five per side, pitch matching a 2.54 mm header (Tindie photos show a header fitted).
    - Thickness, hole positions and exact pad dimensions: not published, not measured.
    - The board "can be covered by transparent or white heat shrink tube" (Tindie).
  ],
  [
    #figure(image("picoduino-tindie-front-2018.jpg", width: 90%),
      caption: [Size reference (Tindie product photo).])
  ],
)

= Bootloader and programming
== Micronucleus (USB)
As shipped, the unit carried Micronucleus *v1.11* (USB VID:PID 16d0:0753, bcdDevice 0x010B), leaving *6012 bytes* for the application. daihitsu replaces it with micronucleus 2.6 built to start only after a watchdog reset (6650 bytes free); see the daihitsu README.
The bootloader runs after every reset or plug-in, waits for the host for a few seconds, then starts the application. The Tindie text says
the green LED flashes during bootloader activity ("only on Micronucleus classic (Digispark) bootloader").
Upload with the `micronucleus` command-line tool. The V2.x tool is backwards compatible with V1.x bootloaders (micronucleus README).
In the Arduino IDE, use the Digispark board package ("Tools → Board → Digispark", programmer "Digispark").
Micronucleus patches itself into the reset vector of the user program. Keep application code out of the top 2 KB of flash.

== ISP
Reset is not disabled, so any AVR ISP programmer (USBasp, AVR Dragon, Arduino-as-ISP) can read fuses, erase the chip,
reflash Micronucleus (another version, or another bootloader such as the Trinket/Gemma one) or remove the bootloader for the full 8 KB.
Power the board from the programmer and not from USB at the same time. Read the existing fuses first
(`avrdude -c usbasp -p t85 -U lfuse:r:-:h -U hfuse:r:-:h -U efuse:r:-:h`). Do not program RSTDISBL: once reset is disabled, only a
high-voltage programmer can recover the chip.

= Errata and label mismatches
#table(columns: (1.1fr, 1.6fr, 1.6fr),
  table.header[Item][Document says][Observed on this unit],
  [LED colour, PB0], [Schematics: SDA → RED. Back silkscreen: "PB0 B".], [*Blue.* Silkscreen right, schematic wrong.],
  [LED colour, PB1], [Schematics: PB1 → GRN. Silkscreen: "PB1 R".], [*Green.* Schematic right, silkscreen wrong.],
  [LED colour, PB2], [Schematics: SCL → BLU. Silkscreen: "PB2 G".], [*Red*. Both wrong.],
  [USB D+/D− in Tindie text], [Pin 3 = USB+, Pin 4 = USB−], [PB3 = D−, PB4 = D+ (schematic, PCB legend, pull-up)],
  [Buttons], [Newer schematic: one button on jumper PB0/RES], [Two buttons: RST and PB1 (Tindie text, back photo)],
  [D3 polarity], [Anode VCC, cathode VUSB], [Not fitted; correct orientation is anode VUSB #inferred],
)
The 2016 pinout card (0 = B, 1 = G, 2 = R) agrees with the observed mapping. Software written for the schematic labels swaps red and blue.

= Bill of materials
Designators are from the schematics. Values come from the schematics. Packages and markings come from the product photos #inferred.
#table(columns: (auto, 1.6fr, 1.2fr, 1.8fr),
  table.header[Ref.][Value / part][Package][Notes],
  [IC1], [ATtiny85 (-20SU)], [SOIC-8], [Micronucleus v1.11 preloaded],
  [C1], [100 nF], [0603/0805], [VCC decoupling],
  [RN1], [4 × 68 Ω array (RN1A D−, RN1D D+)], [4 × 0603 convex, 3.2 × 1.6 mm, marking "680"], [YC164 class; maker unknown],
  [RN2], [4 × 1.5 kΩ array (A: D− pull-up; B, C, D: LED)], [as RN1, marking "152"], [YC164 class; maker unknown],
  [D1, D4], [Zener 3.6 V], [not named (glass MiniMELF on 2015 board)], [USB line clamps; generic, e.g. BZV55-C3V6],
  [LED1], [RGB LED, common anode], [PLCC-4, about 3.5 × 2.8 mm], [Part number not published],
  [SW1, SW2], [Tactile switch, RESET and PB1], [SMD, back side], [To GND],
  [T1], [PDTA114ET (Nexperia)], [SOT-23], [Optional; relay/motor driver],
  [D2], [Flyback diode (not named)], [small SMD, unknown], [Optional; generic, e.g. 1N4148WS / BAS16],
  [D3 / FUSE], [Schottky or PTC (optional)], [footprint, bridged], [JUMPER1 bridges it by default],
  [LED2], [Power LED + 1.5 kΩ], [—], ["FULL version" only],
  [X3], [USB-A plug], [PCB-edge fingers], [],
)

= Revision history and sources
#table(columns: (auto, auto, 1fr),
  table.header[Rev.][Date][Change],
  [A], [2026-11-22], [First issue, compiled for the daihitsu project.],
)

Sources (copies in `docs/hardware/` unless noted):
- Tindie product page, saved 2026-11-22 (`picoduino-tindie-product-page.html`): https://www.tindie.com/products/bobricius/picoduino-attiny85-arduino-rgb-led/ . Photos from img.tindie.com: `picoduino-tindie-*.jpg`.
- 2014 schematic: https://media.tindie.com/datasheets/1283/2014-05-16-09-19-53/schema_bw.png
- Newer schematic: https://duino4projects.com/wp-content/uploads/2017/05/schematic-of-PicoDuino-Digispak-RGB-LED-Button-Relay-Driver.jpg (copy of https://www.hackster.io/bobricius/picoduino-digispak-rgb-led-button-relay-driver-7f2e1e)
- ATtiny25/45/85 datasheet, Atmel 2586Q: https://ww1.microchip.com/downloads/en/DeviceDoc/atmel-2586-avr-8-bit-microcontroller-attiny25-attiny45-attiny85_datasheet.pdf
- Nexperia PDTA114ET: https://www.nexperia.com/product/PDTA114ET , datasheet https://assets.nexperia.com/documents/data-sheet/PDTA114ET.pdf (not stored; the server refuses scripted downloads)
- Micronucleus: https://github.com/micronucleus/micronucleus (v1.11: https://github.com/micronucleus/micronucleus/tree/v1.11)
- Digispark schematic (CC BY-SA 3.0): https://s3.amazonaws.com/digistump-resources/files/97a1bb28_DigisparkSchematic.pdf
- V-USB: https://www.obdev.at/products/vusb/index.html
- Measurements on the daihitsu unit (LED mapping, bootloader version, buttons), 2026-11-22.
