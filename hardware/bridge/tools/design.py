"""The bridge circuit: one description, from which the schematic and the board are made.

Every part lists its pins, the net each pin joins and its Mouser part number. The
pin -> net table is the netlist; the generators never invent connections. "NC" marks a
pin deliberately left open (gets a no-connect flag in the schematic).

Cable pin functions (J1/J2) follow hardware/bridge/DESIGN.md §2 (owner, 2026-11-10).
Nothing on this board joins two different cable pins, so a wrong pin map could not
short two cable pins together.

All parts are surface mount except the connectors that have to be through hole:
the two cable headers (IDC ribbon headers are not made with latches in SMD), the
SG screw terminals, the ESP32 socket and the mounting holes.
"""

# --- cable pin functions (DESIGN.md §2, owner 2026-11-10) ---------------------------
# The supply pins carry 12 V (owner measurement, 2026-12-09). The design assumed 24 V
# before that, and the nets were named "24V" (fused supply, now "12V") and "CBL_24V"
# (cable pin 1, now "CBL_12V").
CABLE = {1: "12V", 2: "12V", 3: "GND", 4: "12V", 5: "A", 6: "A", 7: "B", 8: "B", 9: "GND", 10: "GND"}
TAP_12V = 1   # the only cable pin the board draws the supply (12 V) from
TAP_GND = 9   # the only cable pin tied to board ground

FP = {
    "idc": "Connector_IDC:IDC-Header_2x05_P2.54mm_Latch_Vertical",
    "term2": "TerminalBlock_Phoenix:TerminalBlock_Phoenix_MKDS-1,5-2-5.08_1x02_P5.08mm_Horizontal",
    "r0805": "Resistor_SMD:R_0805_2012Metric",
    "c0805": "Capacitor_SMD:C_0805_2012Metric",
    "cp63": "Capacitor_SMD:CP_Elec_6.3x5.8",
    "cp8": "Capacitor_SMD:CP_Elec_8x10.5",
    "fuse1206": "Fuse:Fuse_1206_3216Metric",
    "sod123": "Diode_SMD:D_SOD-123",
    "soic8": "Package_SO:SOIC-8_3.9x4.9mm_P1.27mm",
    "tsrsmd": "bridge:Converter_DCDC_TRACO_TSR1-2433SM_SMD",
    "sj": "Jumper:SolderJumper-2_P1.3mm_Open_Pad1.0x1.5mm",
    "g6k": "Relay_SMD:Relay_DPDT_Omron_G6K-2F-Y",
    "sot23": "Package_TO_SOT_SMD:SOT-23",
    "tp": "TestPoint:TestPoint_Pad_D1.5mm",
    "hole": "MountingHole:MountingHole_3.2mm_M3",
    "esp": "bridge:ESP32-DevKitC-V4_Socket",
}

# ESP32-DevKitC V4 header pins (Espressif user guide, J2 left / J3 right, pin 1 at the
# antenna end). Symbol/footprint pin n: J2.n for n = 1..19, J3.(n-19) for n = 20..38.
DEVKITC_J2 = ["3V3", "EN", "VP", "VN", "IO34", "IO35", "IO32", "IO33", "IO25", "IO26",
              "IO27", "IO14", "IO12", "GND", "IO13", "D2", "D3", "CMD", "5V"]
DEVKITC_J3 = ["GND", "IO23", "IO22", "TX", "RX", "IO21", "GND", "IO19", "IO18", "IO5",
              "IO17", "IO16", "IO4", "IO0", "IO2", "IO15", "D1", "D0", "CLK"]
DEVKITC_PINS = DEVKITC_J2 + DEVKITC_J3

ESP_NETS = {   # header pin name -> net; everything else is NC
    "3V3": "3V3", "GND": "GND",
    "IO18": "U1_RO", "IO19": "U1_DI", "IO21": "U1_DE",
    "IO22": "U2_RO", "IO23": "U2_DI", "IO4": "U2_DE",
    "IO25": "RLY_BYP", "IO26": "RLY_SG1", "IO27": "RLY_SG2",
}

PARTS = []
TESTPOINTS = []


def P(ref, lib, value, fp, pins, sch, dnp=False, note="", bom=True, mpn=""):
    p = dict(ref=ref, lib=lib, value=value, fp=FP[fp] if fp else "", pins=pins,
             sch=sch, dnp=dnp, note=note, bom=bom, mpn=mpn)
    PARTS.append(p)
    return p


# ---- display cable ----------------------------------------------------------------
P("J1", "Connector_Generic:Conn_02x05_Odd_Even", "TFT", "idc",
  {str(p): ("GND" if p == TAP_GND else "CBL_12V" if p == TAP_12V else
            f"TFT_P{p}" if p in (5, 6, 7, 8) else f"CBL_P{p}") for p in range(1, 11)},
  (40.64, 50.8), note="2x5 latched IDC header (TE AMP-LATCH 5499910-1), to the TFT",
  mpn="571-5499910-1")
P("J2", "Connector_Generic:Conn_02x05_Odd_Even", "BOTTOM", "idc",
  {str(p): ("GND" if p == TAP_GND else "CBL_12V" if p == TAP_12V else
            f"BOT_P{p}" if p in (5, 6, 7, 8) else f"CBL_P{p}") for p in range(1, 11)},
  (40.64, 88.9), note="2x5 latched IDC header (TE AMP-LATCH 5499910-1), to the bottom board",
  mpn="571-5499910-1")

# ---- bypass relays: NC = straight through, NO = bridge ------------------------------
# Omron G6K-2F-Y DC12 (DPDT, SMD, gold-clad contacts, 12 V coil 9.1 mA / 1,315 ohm,
# must operate 9.6 V, max 18 V; C, Omron G6K datasheet K106-E1-11). The cable supply is
# 12 V (owner, 2026-12-09): the DC24 relays fitted until then never pulled in at 12 V
# (must operate 19.2 V). Polarised coil:
# terminal 1 = coil +, terminal 8 = coil - (C, Omron G6K datasheet, top view).
# Pole 1: NC 2, COM 3, NO 4. Pole 2: NO 5, COM 6, NC 7 (C, same drawing).
# KiCad 10's stock library renamed the symbol to Omron_G6K-2 and renumbered its
# pads/symbol pins from the datasheet terminals: 1/8 -> A1/A2, 2/3/4 -> 12/11/14 and
# 5/6/7 -> 24/21/22. Same physical arrangement; touch nets here via the new numbers.
# K1 switches cable pins 5 (A) and 7 (B); K2 switches pins 6 (A) and 8 (B).
G6K = dict(lib="Relay:Omron_G6K-2", value="G6K-2F-Y DC12", fp="g6k", mpn="653-G6K-2F-Y-DC12")
P("K1", G6K["lib"], G6K["value"], G6K["fp"],
  {"A1": "12V", "A2": "BYP_COIL",
   "11": "BOT_P5", "12": "TFT_P5", "14": "U2_A",
   "21": "BOT_P7", "22": "TFT_P7", "24": "U2_B"}, (104.14, 50.8), mpn=G6K["mpn"])
P("K2", G6K["lib"], G6K["value"], G6K["fp"],
  {"A1": "12V", "A2": "BYP_COIL",
   "11": "BOT_P6", "12": "TFT_P6", "14": "NC",
   "21": "BOT_P8", "22": "TFT_P8", "24": "NC"}, (104.14, 88.9), mpn=G6K["mpn"])

# ---- RS485 transceivers --------------------------------------------------------------
P("U1", "Interface_UART:MAX3485", "SN65HVD72", "soic8",
  {"1": "U1_RO", "2": "U1_DE", "3": "U1_DE", "4": "U1_DI", "5": "GND",
   "6": "TFT_P5", "7": "TFT_P7", "8": "3V3"}, (172.72, 50.8), note="TFT side",
  mpn="595-SN65HVD72DR")
P("U2", "Interface_UART:MAX3485", "SN65HVD72", "soic8",
  {"1": "U2_RO", "2": "U2_DE", "3": "U2_DE", "4": "U2_DI", "5": "GND",
   "6": "U2_A", "7": "U2_B", "8": "3V3"}, (172.72, 101.6), note="bottom-board side",
  mpn="595-SN65HVD72DR")
P("C4", "Device:C", "100n 50V X7R", "c0805", {"1": "3V3", "2": "GND"}, (200.66, 45.72),
  mpn="80-C0805C104K5R")
P("C5", "Device:C", "100n 50V X7R", "c0805", {"1": "3V3", "2": "GND"}, (200.66, 96.52),
  mpn="80-C0805C104K5R")
P("R1", "Device:R", "10k", "r0805", {"1": "U1_DE", "2": "GND"}, (147.32, 63.5), mpn="603-RC0805FR-0710KL")
P("R2", "Device:R", "10k", "r0805", {"1": "U2_DE", "2": "GND"}, (147.32, 114.3), mpn="603-RC0805FR-0710KL")
# termination (solder jumper) and fail-safe bias (not fitted by default), per port
P("R3", "Device:R", "120", "r0805", {"1": "TFT_P5", "2": "TERM1"}, (210.82, 63.5), mpn="603-RC0805FR-07120RL")
P("JP3", "Jumper:SolderJumper_2_Open", "TERM TFT", "sj", {"1": "TERM1", "2": "TFT_P7"}, (223.52, 68.58))
P("R4", "Device:R", "120", "r0805", {"1": "U2_A", "2": "TERM2"}, (210.82, 114.3), mpn="603-RC0805FR-07120RL")
P("JP4", "Jumper:SolderJumper_2_Open", "TERM BOT", "sj", {"1": "TERM2", "2": "U2_B"}, (223.52, 119.38))
P("R5", "Device:R", "680", "r0805", {"1": "3V3", "2": "TFT_P5"}, (236.22, 45.72), dnp=True, mpn="603-RC0805FR-07680RL")
P("R6", "Device:R", "680", "r0805", {"1": "TFT_P7", "2": "GND"}, (248.92, 45.72), dnp=True, mpn="603-RC0805FR-07680RL")
P("R7", "Device:R", "680", "r0805", {"1": "3V3", "2": "U2_A"}, (236.22, 96.52), dnp=True, mpn="603-RC0805FR-07680RL")
P("R8", "Device:R", "680", "r0805", {"1": "U2_B", "2": "GND"}, (248.92, 96.52), dnp=True, mpn="603-RC0805FR-07680RL")

# ---- ESP32 devboard -------------------------------------------------------------------
P("A1", "bridge:ESP32-DevKitC-V4", "ESP32-DevKitC V4", "esp",
  {str(i + 1): ESP_NETS.get(name, "NC") for i, name in enumerate(DEVKITC_PINS)},
  (299.72, 76.2), note="plug-in devboard in two 1x19 female headers",
  mpn="356-ESP32-DEVKITC32E")

# ---- power (12 V straight from the cable, no reverse-polarity diode) --------------------
P("F1", "Device:Polyfuse", "0.35A 30V", "fuse1206", {"1": "CBL_12V", "2": "12V"}, (40.64, 165.1),
  note="Littelfuse 1206L035/30WR polyfuse, 30 V rated, on the 12 V cable supply", mpn="576-1206L035/30WR")
P("C1", "Device:C_Polarized", "100u 35V", "cp8", {"1": "12V", "2": "GND"}, (63.5, 172.72),
  note="Panasonic EEE-FK1V101P, SMD 8 x 10.2 mm", mpn="667-EEE-FK1V101P")
P("C2", "Device:C_Polarized", "22u 35V", "cp63", {"1": "12V", "2": "GND"}, (78.74, 172.72),
  note="Panasonic EEE-HD1V220AP, SMD 6.3 x 5.8 mm", mpn="667-EEE-HD1V220AP")
P("U3", "bridge:TSR_1-2433SM", "TSR 1-2433SM", "tsrsmd",
  {"1": "12V", "5": "3V3", "6": "NC", "7": "GND", "9": "GND", "10": "NC"},
  (101.6, 165.1), note="SMD10, pads 1 +Vin, 5 +Vout, 7/9 GND, 6/10 NC, 12 V -> 3.3 V 1 A",
  mpn="495-TSR1-2433SM")
P("C3", "Device:C_Polarized", "22u 35V", "cp63", {"1": "3V3", "2": "GND"}, (124.46, 172.72),
  note="same part as C2", mpn="667-EEE-HD1V220AP")

# ---- relay drivers --------------------------------------------------------------------
P("Q1", "Transistor_BJT:MMBT3904", "MMBT3904", "sot23", {"1": "Q1_B", "2": "GND", "3": "BYP_COIL"},
  (213.36, 165.1), mpn="863-MMBT3904LT1G")
P("R9", "Device:R", "1k", "r0805", {"1": "RLY_BYP", "2": "Q1_B"}, (198.12, 157.48), mpn="603-RC0805FR-071KL")
P("R12", "Device:R", "10k", "r0805", {"1": "Q1_B", "2": "GND"}, (198.12, 177.8), mpn="603-RC0805FR-0710KL")
P("D3", "Diode:1N4148W", "1N4148W", "sod123", {"1": "12V", "2": "BYP_COIL"}, (228.6, 154.94),
  note="flyback for K1 and K2 (coils in parallel)", mpn="621-1N4148W-F")

# SG1 and SG2 need independent relays: EVU = SG1 only, Komfort = SG2 only. Both poles
# of each relay are paralleled (COM 3+6, NO 4+5) for contact redundancy on the
# low-level heat pump inputs.
P("K3", G6K["lib"], G6K["value"], G6K["fp"],
  {"A1": "12V", "A2": "SG1_COIL", "11": "SG1_COM", "21": "SG1_COM", "14": "SG1_NO",
   "24": "SG1_NO", "12": "NC", "22": "NC"}, (330.2, 165.1), mpn=G6K["mpn"], note="SG1 relay")
P("K4", G6K["lib"], G6K["value"], G6K["fp"],
  {"A1": "12V", "A2": "SG2_COIL", "11": "SG2_COM", "21": "SG2_COM", "14": "SG2_NO",
   "24": "SG2_NO", "12": "NC", "22": "NC"}, (330.2, 215.9), mpn=G6K["mpn"], note="SG2 relay")
P("Q2", "Transistor_BJT:MMBT3904", "MMBT3904", "sot23", {"1": "Q2_B", "2": "GND", "3": "SG1_COIL"},
  (284.48, 165.1), mpn="863-MMBT3904LT1G")
P("R10", "Device:R", "1k", "r0805", {"1": "RLY_SG1", "2": "Q2_B"}, (269.24, 157.48), mpn="603-RC0805FR-071KL")
P("R13", "Device:R", "10k", "r0805", {"1": "Q2_B", "2": "GND"}, (269.24, 177.8), mpn="603-RC0805FR-0710KL")
P("D4", "Diode:1N4148W", "1N4148W", "sod123", {"1": "12V", "2": "SG1_COIL"}, (299.72, 154.94), mpn="621-1N4148W-F")

P("Q3", "Transistor_BJT:MMBT3904", "MMBT3904", "sot23", {"1": "Q3_B", "2": "GND", "3": "SG2_COIL"},
  (284.48, 215.9), mpn="863-MMBT3904LT1G")
P("R11", "Device:R", "1k", "r0805", {"1": "RLY_SG2", "2": "Q3_B"}, (269.24, 208.28), mpn="603-RC0805FR-071KL")
P("R14", "Device:R", "10k", "r0805", {"1": "Q3_B", "2": "GND"}, (269.24, 228.6), mpn="603-RC0805FR-0710KL")
P("D5", "Diode:1N4148W", "1N4148W", "sod123", {"1": "12V", "2": "SG2_COIL"}, (299.72, 205.74), mpn="621-1N4148W-F")

P("J3", "Connector:Screw_Terminal_01x02", "SG1", "term2", {"1": "SG1_COM", "2": "SG1_NO"}, (370.84, 165.1),
  note="dry contact to heat pump SG1 (T9), Phoenix MKDS 1,5/2-5,08", mpn="651-1715721")
P("J4", "Connector:Screw_Terminal_01x02", "SG2", "term2", {"1": "SG2_COM", "2": "SG2_NO"}, (370.84, 215.9),
  note="dry contact to heat pump SG2 (DI2), Phoenix MKDS 1,5/2-5,08", mpn="651-1715721")

for i, net in enumerate(["12V", "3V3", "GND", "U1_RO", "U1_DI", "U1_DE",
                         "U2_RO", "U2_DI", "U2_DE", "CBL_12V"]):
    ref = f"TP{i + 1}"
    TESTPOINTS.append(ref)
    P(ref, "Connector:TestPoint", net, "tp", {"1": net}, (60.96 + 15.24 * i, 236.22), bom=False,
      mpn="611-5000")   # Keystone 5000 pad

for i in range(4):
    P(f"H{i + 1}", "Mechanical:MountingHole", "M3", "hole", {}, (60.96 + 12.7 * i, 259.08), bom=False)

# JLCPCB/LCSC part numbers for assembly, keyed by the Mouser number (2026-11-10, C: JLCPCB
# parts API, MPN and stock as listed there; "base" = JLCPCB basic part, no extended fee).
# Where JLCPCB stocks the exact part it is that part; the passives use JLCPCB basic parts
# of the same value, size, tolerance and rating (an equivalent, not the Mouser maker).
LCSC = {
    "603-RC0805FR-0710KL": "C17414",    # UNI-ROYAL 0805W8F1002T5E, 10k 1% 0805, base
    "603-RC0805FR-071KL": "C17513",     # UNI-ROYAL 0805W8F1001T5E, 1k 1% 0805, base
    "603-RC0805FR-07120RL": "C17437",   # UNI-ROYAL 0805W8F1200T5E, 120R 1% 0805, base
    "603-RC0805FR-07680RL": "C17798",   # UNI-ROYAL 0805W8F6800T5E, 680R 1% 0805, base (DNP)
    "80-C0805C104K5R": "C49678",        # YAGEO CC0805KRX7R9BB104, 100n 50V X7R 0805, base
    "863-MMBT3904LT1G": "C20526",        # CJ MMBT3904 SOT-23, base
    "621-1N4148W-F": "C81598",           # 1N4148W SOD-123, base
    # U1/U2 are SN65HVD72DR (owner ordered it from LCSC, C48125, 2026-11-25); JLCPCB
    # still assembles the THVD1450DR — pin-compatible SOIC-8, both happy at 3.3 V, so
    # assembled boards get THVD1450 and hand-built boards get SN65HVD72.
    "595-SN65HVD72DR": "C2671361",       # TI THVD1450DR, same pinout, exact part at JLCPCB
    "576-1206L035/30WR": "C2153989",    # Littelfuse 1206L035/30WR, exact part
    "667-EEE-FK1V101P": "C128462",      # Panasonic EEEFK1V101P, exact part
    # Panasonic EEEHD1V220AP is C336244 but JLCPCB had 3 in stock; Honor RVT1V220M0605:
    # 22u 35V, 6.3 mm can 5.4 mm high (fits the 6.3 x 5.8 footprint), -55..105 C, 2000 h
    "667-EEE-HD1V220AP": "C86605",
    "495-TSR1-2433SM": "C6339585",      # Traco TSR 1-2433SM, exact part
    # 2026-12-09: G6K-2F-Y DC12 (tube), 24,350 in stock; the same relay on tape and reel
    # (G6K-2F-Y-TR DC12) is C397192, 405 in stock. Until then: DC24, C5278023.
    "653-G6K-2F-Y-DC12": "C397194",     # Omron G6K-2F-Y DC12, exact part
    "651-1715721": "C480516",           # Phoenix 1715721, exact part (through hole)
    # Not assembled by JLCPCB: the TE 5499910-1 IDC header (C591548) had 1 in stock, so
    # J1/J2 are hand-soldered; the exact part was backordered at Mouser on 2026-11-10, so
    # it is ordered at DigiKey (AHE10H-ND, in stock). The ESP32 devboard plugs into
    # headers ordered separately.
    "571-5499910-1": "",
    "356-ESP32-DEVKITC32E": "",
}
for _p in PARTS:
    _p["lcsc"] = LCSC.get(_p["mpn"], "")


# Nets that need a PWR_FLAG for ERC (driven only through passive parts).
PWR_FLAGS = ["GND", "12V"]


def nets():
    """net -> [(ref, pin)]"""
    out = {}
    for p in PARTS:
        for pin, net in p["pins"].items():
            if net != "NC":
                out.setdefault(net, []).append((p["ref"], pin))
    return out


if __name__ == "__main__":
    for net, conns in sorted(nets().items()):
        print(f"{net:12} {' '.join(f'{r}.{p}' for r, p in conns)}")
