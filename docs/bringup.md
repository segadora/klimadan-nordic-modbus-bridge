# Bridge bring-up checklist

Do every step in order. Do not connect the bridge to the heat pump until all earlier
steps pass. Switch the heat pump off at the mains whenever you plug or unplug cables.

## 0. Before ordering the PCB

- Cable pin map (owner, 2026-11-10; was open item O1): supply = 1, 2, 4; GND = 3, 9, 10;
  A = 5, 6; B = 7, 8. Step 3 still checks it passively before anything is powered.
- The supply is **12 V** (owner measurement, 2026-12-09), not the 24 V the design first
  assumed. Its nets are `12V` (TP1) and `CBL_12V` (TP10); v0.2 boards call them `24V` /
  `CBL_24V` and say "NO USB WHILE 24V ON" on the silkscreen. K1–K4 must be the **DC12**
  relays (`DESIGN.md` §6).
- [ ] Measure the DevKitC you bought: header rows 25.4 mm apart, 2×19 pins, pin 1 = 3V3
      at the antenna end.

## 1. Bare board (no parts)

- [ ] Continuity J1 pin n ↔ J2 pin n for pins 1, 2, 3, 4, 9, 10 (straight through).
- [ ] No continuity between any two different J1 pins.

## 2. Assembled, no ESP32, no cables, bench supply

**Polarity first:** there is no reverse-polarity diode. Check the bench supply's + and −
against the board's `12V` and `GND` test points with a meter **before** connecting the
supply. Put the supply on TP1 (+) and TP3 (−) through a 100 mA current limit, **12 V**.
Never 24 V: the DC12 relay coils take 18 V at most.

- [ ] K1–K4 read **12 VDC** on top (G6K-2F-Y DC12). If they read 24 VDC, do the rework
      below first.
- [ ] Current < 20 mA, nothing warm.
- [ ] TP1 ≈ 12 V, TP2 (3.3 V) 3.2–3.4 V.
- [ ] With the relays unpowered, continuity J1.5 ↔ J2.5, J1.6 ↔ J2.6, J1.7 ↔ J2.7,
      J1.8 ↔ J2.8 (bypass, NC contacts).

If you power it backwards even briefly, F1 may be the only thing between the supply and the
transceivers. Check F1 and U1/U2 afterwards.

## 3. Passive cable check (without power)

Heat pump **off at the mains**. Plug the TFT's ribbon into J1 only. Bridge unpowered.

- [ ] TP10 (CBL_12V, J1 pin 1) has continuity to the TFT board's supply input (the SS14
      diode / LM2596 VIN node).
- [ ] J1 pin 9 has continuity to the TFT board's GND.
- [ ] J1 pin 5 has continuity to the TFT's ST3485 pin 6 (A), J1 pin 7 to its pin 7 (B).

If any of these fails, stop: the cable mapping is wrong (`DESIGN.md` §2).

## 4. ESP32

- [ ] **Flash the ESP32 over USB with the cable supply disconnected.** There is no jumper between
      the devboard's 3V3 pin and the board rail any more; USB and the bridge supply must
      never be connected at the same time. Easiest is the browser flasher at the
      project's GitHub Pages URL (`firmware/flasher/README.md`); a plain `esptool`
      write_flash at 0x1000 / 0x8000 / 0x10000 works too. Erase formats the bridge's
      NVS, not anything on the display side.
- [ ] Fit the devboard, power from the cable: the board boots and K1–K4 stay off.

## 5. On the heat pump

Heat pump off at the mains. Ribbon TFT → J1, new ribbon J2 → bottom board.

- [ ] Confirm **O2**: the bottom board's 12 V supply has ≈ 165 mA spare (measure the
      supply current before and after fitting the bridge). There is no other supply input.
- [ ] Power on: the TFT works exactly as before (relays off = bypass).
- [ ] The ESP32 sees the TFT's polls on U1 (listen only).
- [x] **O5**, heat pump off: on the bottom board's header, continuity between pins 5 and 6
      (A) and between pins 7 and 8 (B). Bridge mode drives pins 5 and 7 only. Done
      2026-12-09: 0 Ω on both pairs (`DESIGN.md` §10).
- [ ] Only then: bridge mode (K1/K2 on) and the SG relay tests, one at a time. In bridge
      mode the bottom board's frames arrive on U2; if they still arrive on U1, K1/K2 did
      not pull in (that is how the DC24 relays showed up on 2026-12-09).

## Rework: v0.2 boards (DC24 relays)

v0.2 boards carry G6K-2F-Y **DC24** relays (24 VDC on top). They
never pull in on the 12 V cable supply, so bridge mode and SG1/SG2 do not work; bypass and
reading values do.

- [ ] Heat pump off, cable and ESP32 unplugged. Replace K1–K4 with G6K-2F-Y DC12
      (LCSC C397194, Mouser 653-G6K-2F-Y-DC12). Same footprint; keep the orientation mark
      at pin 1 (coil +) where the old relay had it. K1/K2 are needed for bridge mode,
      K3/K4 for SG1/SG2.
- [ ] Repeat step 2 (12 V bench supply) before the board goes back on the heat pump.

## Parts not on the board

- 2 × 1×19 female header, 2.54 mm (ESP32 socket)
- 1 × 10-way ribbon cable with two 2×5 IDC plugs, e.g. 3M 89110-0101 (J2 → bottom board)
- 4 × M3 screws
