# Bridge PCB: design notes

Tags as in klimadan-firmware: **C** confirmed (measured or from a datasheet), **I** inferred,
**?** open. Open items block the parts of the design they touch.

Revision **0.3** (2026-12-09): G6K-2F-Y DC12 relays for the 12 V cable supply the owner
measured (§3, §6), nets `12V`/`CBL_12V` and the silkscreen "NO USB WHILE 12V ON".
Copper, footprints and placement are unchanged from 0.2, so a v0.2 board (DC24 relays)
becomes a v0.3 board by replacing K1–K4 (`docs/bringup.md`).

## 1. Purpose

The board sits on the display cable between the Klimadan TFT and the bottom board:

```
TFT ──ribbon── J1 (screen side)                         J2 (board side) ──ribbon── bottom board
                │  all 10 pins 1:1 except A/B ──────────────────┤
                │  A/B ── U1 SN65HVD72 ── ESP32 ── U2 SN65HVD72 ── A/B
                │  pins 5-8 (A, A, B, B) ═══ K1 + K2 bypass relays, NC contacts ═══ pins 5-8
SG1 terminal ── K3        SG2 terminal ── K4
```

- **Bypass (K1/K2 off, the power-up and failure state):** J1 pins 5–8 are joined straight
  to J2 pins 5–8 through the NC contacts, so the TFT talks to the bottom board exactly as
  without the bridge. U1 still sits on that bus, so the ESP32 can listen, and act as a
  second master with the timing in `klimadan-firmware/docs/rs485_protocol.md` §6.
  Bypass is therefore not fully passive: a transceiver whose DE stayed high (ESP32 GPIO21
  stuck by a firmware fault) would hold the display bus until the ESP32 resets. The 10 k
  pull-down covers reset, boot and an unplugged devboard, where the pin floats (owner to
  accept or change, R2 in §11).
- **Bridge (K1/K2 on):** the TFT segment (J1, U1) and the bottom-board segment (J2, U2) are
  separate. The ESP32 forwards frames between them and can insert its own. U2 uses J2
  pins 5 (A) and 7 (B); the NO contacts for pins 6 and 8 are left open, which assumes the
  bottom board joins its two A pins and its two B pins internally like the TFT does (C,
  owner measurement 2026-12-09, O5 closed in §10).
- **K3 / K4** close the heat pump's Smart Grid inputs SG1 (T9) and SG2 (DI2) with dry
  contacts, independently: the four SG modes need every combination (Normal = both open,
  EVU = SG1 only, Komfort = SG2 only, Boost = both). Both open is also the state when the
  bridge has no power.

## 2. Display cable connector (J1, J2)

2×5 boxed header, 2.54 mm, with latches (KiCad `Connector_IDC:IDC-Header_2x05_P2.54mm_Latch_Vertical`).
The ribbon is 10-way (C, owner).

The part is the TE 5499910-1 (§8). Its ejector latches swing outwards along the header:
an open latch needs **15.37 mm from the end pin column** (C, TE customer drawing 5499910
rev C1, "distance required by ejection latches in the open position"). The housing with
closed latches is 32.0 mm long, which is what the KiCad courtyard covers (11.5 mm from
the end pins), so the courtyard alone does not keep the latches free (§7).

Owner measurement of the TFT board header, rows as seen in the owner's solder-side photo
(2026-11-09), C:

| Row | Left | Right |
|---|---|---|
| 1 | 12 V | 12 V |
| 2 | GND | 12 V |
| 3 | A (ST3485 pin 6) | A |
| 4 | B (ST3485 pin 7) | B |
| 5 | GND | GND |

Pin numbering, from the owner (2026-11-10), C:

| Pin | 1 | 2 | 3 | 4 | 5 | 6 | 7 | 8 | 9 | 10 |
|---|---|---|---|---|---|---|---|---|---|---|
| Net | 12V | 12V | GND | 12V | A | A | B | B | GND | GND |

The supply pins were written "24 V" until the owner measured **12 V** on 2026-12-09 (C,
§3); which pins carry the supply did not change. In the schematic and on the board,
`CBL_12V` is cable pin 1 and `12V` the fused supply behind F1. Until 2026-12-09 these nets
were called `CBL_24V` and `24V`, and v0.2 boards carry the old names.

A (pins 5, 6) goes to transceiver pin 6, B (pins 7, 8) to transceiver pin 7 (C, owner).
This closes O1: pin 1 is at the supply/supply end. It also corrects the earlier mirrored
reading of the solder-side photo (I), which had pin 3 = supply and pin 4 = GND. The copper
was not affected by that error: the board takes the supply only from pin 1 and GND only
from pin 9, and passes pins 3 and 4 straight through.

Design rules that follow from it:
- J1 pin n is wired to J2 pin n for all ten pins (pins 5–8 through K1/K2). The board
  **never connects two different cable pins together**, not even the two A pins or the
  two B pins: each of pins 5–8 has its own relay pole (two DPDT relays, coils in parallel).
  So even a wrong pin map cannot short the heat pump's supply to GND through the bridge.
- The 12 V supply is taken from one pin only (pin 1), GND from one pin (pin 9).
- The bring-up checklist (`docs/bringup.md`) verifies the mapping passively, with the TFT
  unpowered, before anything is powered.

## 3. Power

- **Single source: 12 V DC from the display cable** (C, owner measurement on the bottom
  board, 2026-12-09). The design assumed 24 V until then (I, from the TFT board's 50 V
  input capacitor) and had DC24 relays, which cannot pull in at 12 V (O6, closed in §10).
  There is no external supply input and no reverse-polarity diode by the owner's
  request: get the polarity right the first time.
- Input: 1206 polyfuse F1 (0.35 A hold, 30 V) → 100 µF/35 V + 22 µF/35 V →
  **Traco TSR 1-2433SM** (U3; SMD10, 15.2 × 9.3 mm, 4.75–36 V in, 3.3 V 1 A out) → 22 µF.
  All of these were chosen for 24 V and have the same or more margin at 12 V.
- U3 footprint (C, TSR 1SM datasheet rev. Oct 2026 p. 4, recommended pad layout, top view):
  pads 1 +Vin and 5 +Vout in one row, 10.16 mm apart; pads 10, 9, 7, 6 (NC, GND, GND, NC)
  in the other row at x = 0 / 2.54 / 7.62 / 10.16 mm, 11.2 mm above pads 1/5 (9.7 mm
  between pad edges + 1.5 mm pad). Pads 1.5 × 1.5 mm. The datasheet asks for no traces
  under the converter: the board has a rule area (no tracks/vias) under its body.
- 3.3 V feeds both transceivers and the ESP32 devboard's 3V3 pin **directly** (no jumper).
  **Hazard:** Espressif allows only one supply at a time (USB, 5 V pin or 3V3 pin). With
  the cable supply applied, **do not plug in USB** — two 3.3 V sources would meet. The
  board is silkscreened "NO USB WHILE 12V ON" (v0.2 boards say "24V";
  same meaning); flash the ESP32 before fitting it or with the cable unplugged.
- Budget from 12 V, worst case (I): ESP32 Wi-Fi peaks ≈ 400 mA at 3.3 V ≈ 130 mA at 12 V
  (the same ≈ 85 % converter efficiency the 24 V budget assumed), four relay coils 9.1 mA
  each (C, Omron G6K-2F-Y DC12), total ≈ 165 mA peak with bridge mode and both SG relays
  on — about twice the 85 mA the 24 V design needed. **O2 is mandatory:** the bottom
  board's 12 V supply must have this much spare before the bridge is left connected.

## 4. RS485

- U1 (TFT side), U2 (bottom-board side): **SN65HVD72DR** (TI), SOIC-8, 3.3 V supply,
  250 kbps, −40…125 °C, true failsafe. Same standard pinout as the MAX3485 the design
  originally specced — pin 1 RO, 2 /RE, 3 DE, 4 DI, 5 GND, 6 A, 7 B, 8 VCC. Swapped
  2026-11: first to THVD1450 (MAX had no Mouser stock and cost ~€7.5 single), then to
  the SN65HVD75 (THVD1450DR went on a 26-week backorder), then on 2026-11-10 to the
  ADM3065E after SN65HVD75DR also went backordered, then on 2026-11-25 to the
  SN65HVD72DR because the owner could not buy the ADM3065EBRZ. **The owner ordered the
  SN65HVD72DR from LCSC (C48125) on 2026-11-25** (C, owner). The 250 kbps limit is
  well above the bus's 115200 baud (`rs485_protocol.md` §1). The true failsafe (open,
  short or idled bus gives a defined receiver output) suits the half-duplex bus with its
  ~100 ms quiet windows, so the 680 Ω bias stays DNP.
  JLCPCB still assembles the exact THVD1450DR (C2671361, pin-compatible), so assembled
  boards get THVD1450 silicon; hand-built boards get SN65HVD72.
  The KiCad symbol is still `Interface_UART:MAX3485` (pin-identical); only the value
  and Mouser MPN changed.
- DE and /RE tied together and driven by the ESP32's hardware RS485 half-duplex mode (RTS
  as DE). A 10 k pull-down keeps both transceivers in receive mode during boot.
- Per port: a 120 Ω resistor behind a solder jumper (JP3, JP4) for termination, and
  680 Ω fail-safe bias (R5–R8, **DNP** by default). Not needed: the cables are short and
  the existing ends are terminated.
- 100 nF decoupling at each VCC pin.

## 5. ESP32 devboard

ESP32-DevKitC V4 (ESP32-WROOM-32/32E), 38 pins, two 1×19 rows **25.4 mm apart** (C,
Espressif dimension drawing), in female headers. WROVER boards are fine too: GPIO16/17
are not used.

| Function | GPIO | Note |
|---|---|---|
| U1 RO → RX (UART1) | 18 | |
| U1 DI ← TX (UART1) | 19 | |
| U1 DE//RE | 21 | 10 k pull-down |
| U2 RO → RX (UART2) | 22 | |
| U2 DI ← TX (UART2) | 23 | |
| U2 DE//RE | 4 | 10 k pull-down |
| K1/K2 bypass relays | 25 | 10 k pull-down on the transistor base |
| K3 SG1 relay | 26 | same |
| K4 SG2 relay | 27 | same |

Strapping pins (0, 2, 5, 12, 15), flash pins (6–11) and UART0 (1, 3, USB console) are left
alone.

## 6. Relays

- All four relays: **Omron G6K-2F-Y DC12** (DPDT, SMD gull-wing, gold-clad contacts).
  12 V coil: 9.1 mA / 1,315 Ω, ≈ 100 mW; must operate at 80 % max (9.6 V), must release at
  10 % min (1.2 V), maximum 150 % (18 V, instantaneous) — at 23 °C; the must-operate
  voltage rises with temperature (C, Omron G6K datasheet K106-E1-11, pp. 3–4).
  Footprint `Relay_SMD:Relay_DPDT_Omron_G6K-2F-Y` (the -Y pitch 3.2 / 2.2 / 2.2 mm).
- Changed from **DC24** (4.6 mA / 5.22 kΩ, must operate 19.2 V) on 2026-12-09, when the
  owner measured the cable supply at 12 V: the DC24 relays never pulled in, so bridge mode
  and SG1/SG2 could not work (O6, §10). Same footprint, pinout and coil polarity; only the
  coil differs. Do not put a DC12 relay on a 24 V supply (above its 18 V maximum).
- **The coil is polarised** ("check carefully the coil polarity", Omron): pin 1 = +, pin
  8 = − (C, terminal arrangement, top view). Every coil has pin 1 on the 12 V supply (net
  `12V`) and pin 8 on its driver transistor. Contacts: pole 1 NC 2, COM 3, NO 4; pole 2
  NO 5, COM 6, NC 7 (C, same drawing and KiCad `Relay:G6K-2` symbol; KiCad 10 renamed it `Relay:Omron_G6K-2` and
  renumbered its pins to A1/A2 + 11/12/14 + 21/22/24 with the same arrangement —
  `design.py` maps nets via the new numbers, the physical part is unchanged).
- K1, K2: bypass, coils in parallel on one driver. Each pole connects J2 pin → J1 pin
  (bypass, NC) or J2 pin → U2 (bridge, NO).
- K3 (SG1), K4 (SG2): one relay per Smart Grid input, both poles in parallel (COM 3+6,
  NO 4+5) for contact redundancy; NC unused. Gold contacts suit the low-level
  sensor/digital inputs. Dry contacts only: never wire mains here.
- Drivers: MMBT3904 (SOT-23), 1 k base resistor from the GPIO, 10 k base pull-down, 1N4148W
  (SOD-123) across the coil(s). At 12 V, Q1 switches the K1 and K2 coils together, 18 mA;
  the base gets ≈ 2.5 mA from the 3.3 V GPIO, enough to keep it saturated (I).

## 7. Board

- 99 × 85 mm, two layers: under 100 × 100 mm (the cheap fab tier). Compacted 2026-11-10
  from 160 × 100 mm, then 11 mm taller on 2026-11-12 for the latches. Surface mount
  throughout, except the parts that have to be through hole: J1/J2 (latched IDC headers are not made in SMD), J3/J4 (screw terminals),
  the ESP32's 1×19 female headers and the mounting holes.
- Layout: J1 and J2 are staggered in two rows, J2 one row down and 26 mm to the right.
  Two headers end to end need 2 × (10.16 + 2 × 15.37) = 81.8 mm for their open latches,
  which does not fit beside the 29 mm devboard. Staggered, every latch swings over free
  board: J1 reaches x 0.6–41.5, J2 x 26.6–67.5, and the devboard socket starts at x 69.0.
  `gen_pcb.py` (`check_latches`) refuses a placement where an open latch leaves the board
  or meets the other header or the socket. The devboard sits on the right edge, 8.5 mm
  down, so H2 fits in the top-right corner. Its antenna still sits over the copper-free
  rule area. H1 sits below J1. The silkscreen carries no title or cable pin legend
  (removed by the owner 2026-11-10); J3/J4 are labelled SG1/SG2. Three rows sit below
  the headers, to the left of the devboard: bypass relays + transceivers, then the 12 V input and converter, then the SG
  relays. J3/J4 sit on the bottom edge with the wire entry facing out. Nothing is placed
  under the devboard.
- Fabrication: `tools/fab.sh` exports with the settings from JLCPCB's KiCad guide:
  Protel extensions, paste layers, soldermask subtracted from silk, Excellon in mm with
  decimal zeros, absolute origin, alternate oval mode, separate PTH/NPTH files and a
  Gerber X2 drill map. The script fails if a layer is missing. Upload
  `bridge-gerbers.zip` as is. Checked against JLCPCB's 2-layer 1 oz limits (2026-11-10,
  C: jlcpcb.com capabilities page):
  - thinnest track 0.225 mm (the router's necks at pads; limit 0.10);
  - vias 0.4 mm drill with a ring of at least 0.15 mm (limit: diameter at least drill + 0.1);
  - PTH ring at least 0.35 mm (limit 0.18, 0.25 recommended);
  - NPTH 3.2 mm (limit 0.5);
  - copper-to-edge rule 0.5 mm (limit 0.2);
  - silk text at least 1.0 mm high with a 0.15 mm stroke (both at the limit).

  The only item below a recommendation is KiCad's stock footprint silk outlines at
  0.12 mm, under JLCPCB's 0.15 mm legibility figure. They print but may look faint.
  Vias are tented on both sides.
- Silkscreen carries references and labels only. The Mouser/Datasheet/Description fields
  stay on the footprints (the parity check needs them) but are hidden (`hide_fields` in
  `gen_pcb.py`).
- Freerouting ignores KiCad's 0.5 mm copper-to-edge rule, so no-track strips run along
  the edges: 0.8 mm left and right, 0.7 mm top and bottom. The 99 × 85 mm board routed
  completely in 18 of 21 runs (2026-11-12); rerun `make board` until DRC passes.
- No copper pours: GND is fully routed with 0.8 mm tracks. The bus is slow (115200 baud,
  differential).
- Net classes: 0.3 mm default; 0.8 mm for the 12 V supply (nets `CBL_12V`, `12V`), GND,
  3.3 V and the cable feed-through pins.
- J1 and J2 on the top edge with identical orientation, pin map and slot side (▲) in the
  silkscreen.
- No copper under the ESP32 module antenna (rule area at the devboard's pin-1 end).
- Test points TP1–TP10 (SMD pads) sit beside the pin they measure, not in a separate row:
  TP4/TP6/TP5 (U1 RO/DE/DI) and TP7/TP9/TP8 (U2 RO/DE/DI) left of each transceiver,
  TP10 (cable 12 V) and TP1 (fused 12 V) either side of F1, TP3 (GND) at C1, TP2 (3.3 V)
  at C3 / the regulator output.
- 4 × M3 mounting holes, each with a no-track/no-via rule area of 4 mm radius, so a
  screw head, washer, standoff or the case's 7 mm posts never sit on a track.
- KiCad 10 moved the project to `kicad/kicad:10.0` and re-routed the board from the same
  place (freerouting is not deterministic, so the new route distribution is intentional).
  KiCad 10 also redraws the stock footprints' silkscreen and warns about silk over copper /
  overlapping silk by default — those three checks are set to `ignore` in
  `bridge.kicad_pro` (cosmetic-only; reviewed and accepted 2026-11-10).

## 8. Parts

The BOM (`make fab` → `out/bom.csv`) carries a Mouser part number for every part and
the JLCPCB/LCSC number of every part JLCPCB assembles (`LCSC` in `tools/design.py`):

| Refs | Part | Mouser | JLCPCB |
|---|---|---|---|
| A1 | ESP32-DevKitC V4 (ESP32-WROOM-32E) | 356-ESP32-DEVKITC32E | — (plug-in) |
| U1, U2 | TI SN65HVD72DR (ordered from LCSC, C48125) | 595-SN65HVD72DR | C2671361 (assembles exact THVD1450DR, pin-compatible) |
| U3 | Traco TSR 1-2433SM | 495-TSR1-2433SM | C6339585 |
| K1–K4 | Omron G6K-2F-Y DC12 | 653-G6K-2F-Y-DC12 | C397194 |
| F1 | Littelfuse 1206L035/30WR (0.35 A hold, 30 V) | 576-1206L035/30WR | C2153989 |
| Q1–Q3 | MMBT3904LT1G (SOT-23) | 863-MMBT3904LT1G | C20526 (basic) |
| D3–D5 | 1N4148W (SOD-123) | 621-1N4148W-F | C81598 (basic) |
| C1 | Panasonic EEE-FK1V101P, 100 µF 35 V, SMD 8 × 10.2 mm | 667-EEE-FK1V101P | C128462 |
| C2, C3 | Panasonic EEE-HD1V220AP, 22 µF 35 V, SMD 6.3 × 5.8 mm | 667-EEE-HD1V220AP | C86605 (substitute, below) |
| C4, C5 | KEMET C0805C104K5RACTU, 100 nF 50 V X7R 0805 | 80-C0805C104K5R | C49678 (basic) |
| R1, R2, R12–R14 | 10 k 0805 | 603-RC0805FR-0710KL | C17414 (basic) |
| R3, R4 | 120 R 0805 | 603-RC0805FR-07120RL | C17437 (basic) |
| R5–R8 (DNP) | 680 R 0805 | 603-RC0805FR-07680RL | C17798 (basic, not placed) |
| R9–R11 | 1 k 0805 | 603-RC0805FR-071KL | C17513 (basic) |
| J3, J4 | Phoenix MKDS 1,5/2-5,08 (1715721) | 651-1715721 | C480516 (through hole) |
| J1, J2 | TE AMP-LATCH 5499910-1, 2×5 2.54 mm header with latches | 571-5499910-1 (Mouser, backordered) — order at DigiKey: AHE10H-ND | — (hand-solder) |

JLCPCB numbers were taken from JLCPCB's parts API on 2026-11-10 (C), stock as listed then:
- Basic passives and semiconductors are JLCPCB "basic" parts of the same value, size,
  tolerance and rating (UNI-ROYAL resistors, YAGEO MLCC, CJ MMBT3904), not the Mouser
  makers. Basic parts carry no extended-part fee.
- K1–K4 (re-checked 2026-12-09, C: JLCPCB parts API, Mouser listing): G6K-2F-Y DC12, tube
  C397194, 24,350 in stock; the same relay on tape and reel (G6K-2F-Y-TR DC12) is C397192,
  405 in stock. Until 2026-12-09 the BOM had the DC24 relay (C5278023, Mouser
  653-G6K-2F-Y-DC24), which does not work on the 12 V cable supply (§6).
- C2, C3: Panasonic EEE-HD1V220AP (C336244) had 3 in stock. JLCPCB gets Honor
  RVT1V220M0605: 22 µF 35 V, a 6.3 mm can 5.4 mm tall, so it fits the 6.3 × 5.8 mm
  footprint, −55…105 °C. It is rated 2000 h at 105 °C against the Panasonic part's 5000 h.
- J1, J2: the TE header (C591548) had 1 in stock, so it stays out of the JLCPCB files and
  is hand-soldered (through hole).

Assembly files (`make fab`, `tools/jlc.py`): `out/bom-jlcpcb.csv` (Comment, Designator,
Footprint, JLCPCB Part #) and `out/cpl-jlcpcb.csv` (Designator, Mid X, Mid Y, Layer,
Rotation). They list only the parts with a JLCPCB number that are not DNP. Mid X/Y is the
centre of the pads in the Gerber frame, not the footprint origin, because U3, J3 and J4
have their origin on pin 1. Rotations are KiCad's. JLCPCB's placement preview has to be
checked before ordering, and any part whose library orientation differs from KiCad's
(typically SOT-23, SOIC, polarised caps) is rotated there.

Not on the board (order separately): 2 × 1×19 female header for the ESP32 socket,
1 × 10-way ribbon (1.27 mm) with two 2×5 IDC plugs, e.g. 3M 89110-0101 (bottom board → J2).

Distributor stock was re-checked on 2026-11-10 after four Mouser lines failed:

| Was | Problem | Now |
|---|---|---|
| 771-1N4148W115 (Vishay 1N4148W) | not in Mouser's catalogue | 621-1N4148W-F (Diodes Inc 1N4148W-7-F, same SOD-123, 100 V/300 mA), in stock |
| 512-MMBT3904 (onsemi) | onsemi no longer produces the bare OPN | 863-MMBT3904LT1G (onsemi's active LT1G variant, same SOT-23/pinout, AEC-Q101), in stock |
| 595-THVD1450DR | backordered, 26-week lead | 595-SN65HVD75DR was tried first (same SOIC-8 pinout) but went backordered within days — then 584-ADM3065EBRZ (ADI), which the owner could not buy — final (2026-11-25): TI SN65HVD72DR (−40…125 °C, true failsafe, 250 kbps), ordered by the owner from LCSC (C48125); JLCPCB still assembles the exact THVD1450DR (C2671361, pin-compatible) |
| 571-5499910-1 | backordered with long lead time | exact part ordered at DigiKey (AHE10H-ND, in stock); Mouser may restock but no need to wait |

The Q/D swaps change no footprint, pinout or JLCPCB line (JLCPCB assembles its own
equivalents regardless of the Mouser maker — see the LCSC map in `tools/design.py`).

## 9. How the files are made

`tools/design.py` is the circuit; edit it, not the KiCad files.

| Step | Command | Result |
|---|---|---|
| schematic | `make sch erc` | `bridge.kicad_sch` from design.py, ERC must be clean |
| placement | `make place` | `bridge.kicad_pcb`, nets taken from KiCad's own netlist export |
| routing | `make board` | Freerouting (Specctra DSN/SES), then DRC with schematic parity |
| outputs | `make fab` (`tools/fab.sh`, `tools/jlc.py`) | JLCPCB-ready Gerbers + drill + drill map zip, BOM with Mouser and LCSC numbers, JLCPCB BOM + CPL (`out/`, not committed) |
| views | `make pcb-svg render` | SVG and 3D PNG (`out/`) |

Freerouting is not deterministic; `make board` fails unless DRC reports 0 violations and
0 unconnected pads, and is simply re-run until it passes. The routed `bridge.kicad_pcb` is
committed and can be tidied by hand in KiCad afterwards (then keep `make drc` clean).

## 10. Open items

| Id | Question | Blocks |
|---|---|---|
| O2 | Spare current of the bottom board's 12 V supply (≈ 165 mA peak, §3) | running from the cable; there is now no other supply input |

O6 (the cable supply is **12 V, not 24 V**, owner 2026-12-09) is closed by the change to
G6K-2F-Y DC12 relays (§6, §8). With the DC24 relays (must operate 19.2 V) K1–K4 never
pulled in, so bridge mode and SG1/SG2 did not work: on 2026-12-09 no relay clicked, and
in "bridge" mode the bottom board's replies kept arriving on U1 (the relays had stayed in
bypass) until the fail-safe switched back. v0.2 boards (DC24 relays) need them
replaced (`docs/bringup.md`).

O5 (A/A and B/B joined on the bottom board) is closed: owner measured 0 Ω across cable pins
5–6, 7–8 and 9–10 at J1 with the TFT unplugged, the bottom board on J2, the bridge unpowered
(relays at rest, J1⇄J2 through the NC contacts), 2026-12-09.

O4 (latch length vs. the KiCad courtyard) is closed: see §2 and §7.

## 11. Review 2026-11-10

Findings in the SMD redesign (commits `fa9ccf0`, `eda681b`), all fixed in this revision:

| Problem | Effect | Fix |
|---|---|---|
| SG1 and SG2 on one relay (K3), but `design.py` still drove a separate SG2 coil net that went to no coil | SG2 could never switch alone; EVU and Komfort modes impossible; Q3/D5/R11 drove nothing | K3 (SG1) and K4 (SG2) as separate relays, GPIO26/27 |
| U3 footprint: pad rows 9.3 mm apart, 4-pad row on the wrong side (mirrored), pad 7 at 5.08 mm | The TSR 1-2433SM could not be soldered | Rebuilt from the datasheet pad layout (§3) |
| C1–C3 Mouser numbers were Kemet ESK **radial through-hole** parts on SMD footprints | Wrong parts ordered | Panasonic FK / HD SMD parts, C2/C3 footprint 6.3 × 5.8 mm |
| J1/J2 "Molex 89110-0101" is a **3M ribbon-cable plug**, not a PCB header | Wrong part ordered | TE 5499910-1 |
| ESP32 / fuse / 100 nF / terminal Mouser numbers malformed or wrong part (`…-DEVKITC-32E`, `…/30`, `…K5RAC`, `651-1732444`) | Mouser BOM import fails or wrong part | Corrected (§8) |
| Kemet EE2 relays | owner wants Omron | Omron G6K-2F-Y DC24, polarity observed (DC12 since 2026-12-09, §6) |

## 12. Review 2026-11-12

| Id | Problem | Effect | Fix |
|---|---|---|---|
| R1 | J1 and J2 end to end, 2 mm between the housings; J1 0.5 mm from the board edge | The two inner ejector latches could not open (each needs 4.45 mm more than the housing), the outer J1 latch hit the case wall | Headers staggered in two rows, board 99 × 85 mm, placement check in `gen_pcb.py`, case windows as long as the latch swing |
| R2 | U1 stays on the display bus in bypass | A stuck DE would jam the TFT link until the ESP32 resets | **Not changed.** Noted in §1 for the owner to accept or change |
| R3 | Bus line A (`TFT_P6`) routed 0.6 mm from H1's hole, a via 2.8 mm from its centre | A metal standoff or washer would bear on a bus track | 4 mm rule areas around H1–H4 |
| R4 | Bottom board's A/A and B/B joining only inferred, not in the open items | Bridge mode might not communicate | Open item O5 |
| R5 | J3/J4 had no function on the silkscreen | Wiring by reference only | SG1/SG2 labels |
| R6 | Schematic symbols drawn over each other (J3/J4 on A1, SG drivers on K3/K4) | Hard to read, no electrical effect | SG driver blocks moved to free sheet area; title block Rev 0.2 |

Left as they are: the board has no copper pours, so each decoupling capacitor's ground
return is whatever the router made of it (this route: C4 → U1 pin 5 15 mm, C5 → U2 pin 5
17 mm, C3 → U3 GND 24 mm). The route kept is the best of 18 passing router runs by that
measure. It is not a concern at 115200 baud, but a pour or hand-routed links would be shorter.
