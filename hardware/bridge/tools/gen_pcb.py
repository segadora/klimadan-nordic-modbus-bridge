"""Build bridge.kicad_pcb (placement, nets, outline, texts) from design.py.

Runs inside the kicad/kicad image (pcbnew Python). Routing is a separate step
(`make route`: Specctra DSN -> Freerouting -> SES), after which `finish` imports the
routed session. The board has no copper pours.

    python3 tools/gen_pcb.py place    # new board, unrouted
    python3 tools/gen_pcb.py dsn      # export bridge.dsn for the autorouter
    python3 tools/gen_pcb.py finish   # import bridge.ses
"""
import math
import os
import sys

import pcbnew as pc

sys.path.insert(0, os.path.dirname(__file__))
import design  # noqa: E402
import gen_sch  # noqa: E402  (symbol UUIDs, so footprints link to their symbols)

HERE = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
PCB = os.path.join(HERE, "bridge.kicad_pcb")
W, H = 99.0, 85.0            # board size, mm; stays under 100 x 100 (fab price tier)

# Footprint origin (pad 1, or the centre for the 2-terminal SMD parts) and rotation in
# degrees, mm from the top-left board corner.
#
# J1 and J2 are staggered in two rows. An open ejector latch of the TE 5499910-1 needs
# LATCH_OPEN = 15.37 mm from the end pin column (C, TE drawing 5499910 rev C1, note 5),
# 3.85 mm more than KiCad's courtyard, so two headers end to end plus the devboard do not
# fit in 100 mm. With J2 one row down and to the right, every latch swings over free
# board: J1's reach x 0.6..41.5, J2's x 26.6..67.5, and the devboard socket starts at
# x 69.0. `check_latches` below fails the build if a placement breaks this.
#   J1 row (y 4-14), J2 row (y 15-25), the devboard down the right edge
#   row A (y 35-50)  K1/K2 bypass relays, their driver, U1 and U2 with their passives
#   row B (y 53-67)  12 V supply input: TP10, F1, TP1, C1, C2, U3, C3
#   row C (y 68-85)  SG relays with drivers, J3/J4 on the bottom edge (wire entry outward)
LATCH_OPEN = 15.37           # end pin column to the tip of an open latch, mm
IDC_SPAN = 4 * 2.54          # pin 1 column to pin 9 column
IDC_ROWS = (-6.21, 3.68)     # courtyard across the header, relative to pin 1 (rotation 90)
HOLE_KEEPOUT = 4.0           # no tracks or vias within this radius of a mounting hole
PLACE = {
    "J1": (16, 10, 90), "J2": (42, 21, 90),
    "K1": (6, 40.5, 0), "K2": (17, 40.5, 0),
    "Q1": (25, 37, 0), "R9": (25, 40.5, 0), "R12": (25, 43.5, 0), "D3": (25, 47, 0),
    "U1": (38.5, 40.5, 0), "C4": (45, 38.5, 0), "R1": (45, 42, 0),
    "R3": (36, 46.5, 0), "JP3": (40.5, 46.5, 0), "R5": (45, 45.5, 0), "R6": (45, 48.5, 0),
    "U2": (57.5, 40.5, 0), "C5": (64, 38.5, 0), "R2": (64, 42, 0),
    "R4": (55, 46.5, 0), "JP4": (59.5, 46.5, 0), "R7": (64, 45.5, 0), "R8": (64, 48.5, 0),
    # pin 1 at the antenna end (top); 8.5 mm down so H2 fits in the top-right corner
    "A1": (70.3, 16, 0),
    "F1": (7.5, 59, 0), "C1": (20.5, 59, 0), "C2": (32, 59, 0), "U3": (41, 65, 0), "C3": (60, 59, 0),
    "K3": (19.5, 75, 0), "Q2": (11, 70.5, 0), "R10": (11, 74, 0), "R13": (11, 77, 0), "D4": (11, 80.5, 0),
    "K4": (49.5, 75, 0), "Q3": (41, 70.5, 0), "R11": (41, 74, 0), "R14": (41, 77, 0), "D5": (41, 80.5, 0),
    "J3": (29, 79, 0), "J4": (59, 79, 0),
    "H1": (4, 22, 0), "H2": (95, 4, 0), "H3": (4, 81, 0), "H4": (95, 81, 0),
}
# Test points sit beside the pin they measure, not in a separate row.
PLACE.update({
    "TP10": (3, 59, 0),    # CBL_12V: F1 input
    "TP1": (12, 59, 0),    # 12V: between F1 and C1
    "TP3": (24.5, 66, 0),  # GND: under C1's - pad
    "TP2": (58, 65.5, 0),  # 3V3: C3 + pad / U3 output
    "TP4": (32.5, 38, 0), "TP6": (32.5, 41, 0), "TP5": (32.5, 44, 0),  # U1 RO, DE, DI
    "TP7": (51.5, 38, 0), "TP9": (51.5, 41, 0), "TP8": (51.5, 44, 0),  # U2 RO, DE, DI
})
TP_LABEL_LEFT = {"TP4", "TP5", "TP6", "TP7", "TP8", "TP9"}

TEXTS = [  # (text, x, y, size, rotation)
    ("J1  TFT", 21, 2.2, 1.5, 0),
    ("J2  BOTTOM BOARD", 55, 27, 1.5, 0),
    # at the devboard's USB end
    ("NO USB WHILE 12V ON", 83, 69.5, 1.2, 0),
    # beside the J3/J4 references, above the terminal bodies
    ("SG1", 35.5, 72.7, 1.0, 0),
    ("SG2", 65.5, 72.7, 1.0, 0),
]


def mm(v):
    return pc.FromMM(v)


def check_latches():
    """Every J1/J2 ejector latch must be able to open fully (see LATCH_OPEN above)."""
    ax, ay, _ = PLACE["A1"]
    blocks = [("A1 socket", ax - 1.27, ay - 1.27, W, ay + 18 * 2.54 + 1.27)]
    spans = {}
    for ref in ("J1", "J2"):
        x, y, rot = PLACE[ref]
        if rot != 90:
            raise SystemExit(f"{ref}: check_latches assumes rotation 90")
        spans[ref] = (x - LATCH_OPEN, y + IDC_ROWS[0], x + IDC_SPAN + LATCH_OPEN, y + IDC_ROWS[1])
        blocks.append((ref + " body", x - 11.52, y + IDC_ROWS[0], x + IDC_SPAN + 11.52, y + IDC_ROWS[1]))
    for ref, (x1, y1, x2, y2) in spans.items():
        if x1 < 0 or x2 > W:
            raise SystemExit(f"{ref}: open latch reaches x {x1:.2f}..{x2:.2f}, off the board")
        for name, bx1, by1, bx2, by2 in blocks:
            if not name.startswith(ref) and x1 < bx2 and bx1 < x2 and y1 < by2 and by1 < y2:
                raise SystemExit(f"{ref}: open latch (x {x1:.2f}..{x2:.2f}) hits {name}")


def lib_path(lib):
    if lib == "bridge":
        return os.path.join(HERE, "lib", "bridge.pretty")
    return f"/usr/share/kicad/footprints/{lib}.pretty"


def add_line(board, x1, y1, x2, y2, layer=pc.Edge_Cuts, width=0.1):
    s = pc.PCB_SHAPE(board)
    s.SetShape(pc.SHAPE_T_SEGMENT)
    s.SetStart(pc.VECTOR2I_MM(x1, y1))
    s.SetEnd(pc.VECTOR2I_MM(x2, y2))
    s.SetLayer(layer)
    s.SetWidth(mm(width))
    board.Add(s)


def add_text(board, txt, x, y, size, rot=0, layer=pc.F_SilkS):
    t = pc.PCB_TEXT(board)
    t.SetText(txt)
    t.SetPosition(pc.VECTOR2I_MM(x, y))
    t.SetTextAngleDegrees(rot)
    t.SetLayer(layer)
    t.SetTextSize(pc.VECTOR2I_MM(size, size))
    t.SetTextThickness(mm(size * 0.15))
    board.Add(t)


def rect_zone(board, x1, y1, x2, y2, rule_area=False, net=None, layers=(pc.F_Cu, pc.B_Cu), name="ANTENNA_KEEPOUT",
              points=None):
    z = pc.ZONE(board)
    ls = pc.LSET()
    for layer in layers:
        ls.AddLayer(layer)
    z.SetLayerSet(ls)
    outline = z.Outline()
    outline.NewOutline()
    for x, y in points or ((x1, y1), (x2, y1), (x2, y2), (x1, y2)):
        outline.Append(mm(x), mm(y))
    if rule_area:
        z.SetIsRuleArea(True)
        z.SetDoNotAllowTracks(True)
        z.SetDoNotAllowVias(True)
        # KiCad <= 9: SetDoNotAllowCopperPour (renamed in v10's Python API)
        getattr(z, "SetDoNotAllowZoneFills",
                getattr(z, "SetDoNotAllowCopperPour", None))(True)
        z.SetDoNotAllowPads(False)
        z.SetDoNotAllowFootprints(False)
        z.SetZoneName(name)
    else:
        z.SetNet(net)
        z.SetMinThickness(mm(0.25))
        z.SetLocalClearance(mm(0.4))
        z.SetPadConnection(pc.ZONE_CONNECTION_THERMAL)
        z.SetThermalReliefGap(mm(0.5))
        z.SetThermalReliefSpokeWidth(mm(0.5))
        z.SetIslandRemovalMode(pc.ISLAND_REMOVAL_MODE_ALWAYS)
    board.Add(z)
    return z


POWER_NETS = ["/12V*", "/CBL_12V", "/VIN", "/GND", "/3V3", "/CBL_P*"]


def netclasses(board):
    """Default 0.3 mm tracks; 0.8 mm for the supply, ground, 3.3 V and the cable feed-through."""
    ns = board.GetDesignSettings().m_NetSettings
    d = ns.GetDefaultNetclass()
    d.SetTrackWidth(mm(0.3))
    d.SetClearance(mm(0.25))
    d.SetViaDiameter(mm(0.8))
    d.SetViaDrill(mm(0.4))
    pw = pc.NETCLASS("Power")
    pw.SetTrackWidth(mm(0.8))
    pw.SetClearance(mm(0.3))
    pw.SetViaDiameter(mm(1.0))
    pw.SetViaDrill(mm(0.5))
    pw.SetPriority(0)
    ns.SetNetclass("Power", pw)
    ns.ClearNetclassPatternAssignments()
    for pat in POWER_NETS:
        ns.SetNetclassPatternAssignment(pat, "Power")
    ns.RecomputeEffectiveNetclasses()
    for _, net in board.GetNetsByName().items():
        net.SetNetClass(ns.GetEffectiveNetClass(net.GetNetname()))


def schematic_netlist():
    """(ref, pad) -> net name, from KiCad's own netlist export of bridge.kicad_sch.

    Using KiCad's names ('/12V', 'unconnected-(...)') keeps the board in exact parity
    with the schematic. The export is cross-checked against design.py.
    """
    from sexp import find, find_all, parse
    tree = parse(open(os.path.join(HERE, "out", "bridge.net")).read())
    pads = {}
    for net in find_all(find(tree, "nets"), "net"):
        name = find(net, "name")[1]
        for node in find_all(net, "node"):
            pads[(find(node, "ref")[1], str(find(node, "pin")[1]))] = name
    for part in design.PARTS:
        for pin, net in part["pins"].items():
            got = pads.get((part["ref"], pin), "")
            want_nc = net == "NC"
            if want_nc != got.startswith("unconnected-") or (not want_nc and got != "/" + net):
                raise SystemExit(f"netlist mismatch {part['ref']}.{pin}: design {net}, schematic {got}")
    return pads


def schematic_fields():
    """ref -> {field name: value}, from the same netlist export.

    KiCad 10's schematic-parity check compares the symbol fields with the
    footprint fields, so the Mouser/Datasheet/Description values must be copied
    onto the footprints exactly as gen_sch.py writes them.
    """
    from sexp import find, find_all, parse
    tree = parse(open(os.path.join(HERE, "out", "bridge.net")).read())
    fields = {}
    for comp in find_all(find(tree, "components"), "comp"):
        ref = find(comp, "ref")[1]
        # (fields (field (name "Mouser") "value") ...); empty fields have no value atom
        wrapped = find(comp, "fields")
        fields[ref] = {find(f, "name")[1]: (f[2] if len(f) > 2 else "")
                       for f in (find_all(wrapped, "field") if wrapped else [])}
    return fields


def tp_labels(board):
    """Stacked test points get their label beside the pad (after placement)."""
    for fp in board.GetFootprints():
        ref = fp.GetReference()
        if ref in TP_LABEL_LEFT:
            x, y, _ = PLACE[ref]
            fp.Reference().SetPosition(pc.VECTOR2I_MM(x - 3.2, y))


def hide_fields(board):
    """Keep the BOM fields (Mouser, Datasheet, Description) off the silkscreen.

    The parity check needs them on the footprints, but they belong in the BOM, not on
    the board; only the reference stays visible.
    """
    for fp in board.GetFootprints():
        for name in ("Mouser", "LCSC", "Datasheet", "Description"):
            if fp.HasField(name):   # KiCad 10: GetField(name); no GetFieldByName
                fp.GetField(name).SetVisible(False)


def labels():
    """Silkscreen and field touch-ups on a routed board (no re-route needed): test point
    labels, BOM fields copied from the schematic netlist (parity) and hidden."""
    board = pc.LoadBoard(PCB)
    tp_labels(board)
    fields = schematic_fields()
    for fp in board.GetFootprints():
        for name in ("Mouser", "LCSC", "Datasheet", "Description"):
            fp.SetField(name, fields.get(fp.GetReference(), {}).get(name, ""))
    hide_fields(board)
    pc.SaveBoard(PCB, board)
    print("test point labels placed, BOM fields hidden")


def place():
    check_latches()
    board = pc.BOARD()
    pads = schematic_netlist()
    fields = schematic_fields()
    nets = {}
    for name in sorted(set(pads.values())):
        n = pc.NETINFO_ITEM(board, name)
        board.Add(n)
        nets[name] = n
    for part in design.PARTS:
        lib, name = part["fp"].split(":")
        fp = pc.FootprintLoad(lib_path(lib), name)
        if fp is None:
            raise SystemExit(f"footprint not found: {part['fp']}")
        fp.SetFPID(pc.LIB_ID(lib, name))
        fp.SetReference(part["ref"])
        fp.SetValue(part["value"])
        # KiCad 10's schematic-parity check compares these fields; copy exactly
        # what the schematic carries (Mouser empty for BOM-less parts).
        for name in ("Mouser", "LCSC", "Datasheet", "Description"):
            fp.SetField(name, fields.get(part["ref"], {}).get(name, ""))
        fp.SetPath(pc.KIID_PATH("/" + gen_sch.uid("sym", part["ref"])))
        fp.SetSheetname("Root")
        fp.SetSheetfile("bridge.kicad_sch")
        if part.get("dnp"):
            fp.SetDNP(True)
        if part["ref"].startswith("H"):
            fp.Reference().SetVisible(False)
        x, y, rot = PLACE[part["ref"]]
        fp.SetPosition(pc.VECTOR2I_MM(x, y))
        fp.SetOrientationDegrees(rot)
        for pad in fp.Pads():
            net = pads.get((part["ref"], pad.GetNumber()))
            if net:
                pad.SetNet(nets[net])
        board.Add(fp)
    for (x1, y1, x2, y2) in ((0, 0, W, 0), (W, 0, W, H), (W, H, 0, H), (0, H, 0, 0)):
        add_line(board, x1, y1, x2, y2)
    for txt, x, y, size, rot in TEXTS:
        add_text(board, txt, x, y, size, rot)
    # no copper under the ESP32 module antenna (top end of the devboard)
    ax, ay, _ = PLACE["A1"]
    rect_zone(board, ax - 2.5, 0, W, ay - 1.5, rule_area=True)
    # Freerouting does not see KiCad's 0.5 mm copper-to-edge rule; on the compact board
    # it ran tracks along the left and right edges (past K1 and the devboard's outer
    # header), and on 2026-11-10 also along the top edge with /RLY_SG1 — 0.37 mm
    # copper-to-edge, a DRC error, reproducible across router runs. Keep it 0.8 mm off
    # the vertical edges and 0.7 mm off the horizontal ones; 0.8 mm on all four edges
    # left the router too little room to finish (17-23 unrouted).
    eh, ev = 0.8, 0.7
    for i, (x1, y1, x2, y2) in enumerate((
            (0, 0, eh, H), (W - eh, 0, W, H), (0, 0, W, ev), (0, H - ev, W, H))):
        rect_zone(board, x1, y1, x2, y2, rule_area=True, name=f"EDGE_KEEPOUT_{i + 1}")
    # No tracks or vias under a screw head, washer, standoff or the case's posts and
    # sleeves (7 mm): the router had put bus line A 0.6 mm from H1's hole.
    for ref in ("H1", "H2", "H3", "H4"):
        hx, hy, _ = PLACE[ref]
        ring = [(hx + HOLE_KEEPOUT * math.cos(math.radians(a)), hy + HOLE_KEEPOUT * math.sin(math.radians(a)))
                for a in range(0, 360, 30)]
        rect_zone(board, 0, 0, 0, 0, rule_area=True, name=f"HOLE_KEEPOUT_{ref}", points=ring)
    # Traco: "avoid routing PCB traces under the converter" (TSR 1SM datasheet p. 4)
    ux, uy, _ = PLACE["U3"]
    rect_zone(board, ux - 2.52, uy - 10.25, ux + 12.68, uy - 0.95, rule_area=True, name="U3_KEEPOUT")
    tp_labels(board)
    hide_fields(board)
    pc.SaveBoard(PCB, board)
    # reload so the board is attached to bridge.kicad_pro, then store the net classes there
    board = pc.LoadBoard(PCB)
    netclasses(board)
    pc.SaveBoard(PCB, board)
    print("placed", len(design.PARTS), "footprints")


def dsn():
    board = pc.LoadBoard(PCB)
    if not pc.ExportSpecctraDSN(board, os.path.join(HERE, "bridge.dsn")):
        raise SystemExit("DSN export failed")
    print("wrote bridge.dsn")


def finish():
    board = pc.LoadBoard(PCB)
    ses = os.path.join(HERE, "bridge.ses")
    if os.path.exists(ses) and not pc.ImportSpecctraSES(board, ses):
        raise SystemExit("SES import failed")
    # No copper pours: GND is fully routed with 0.8 mm tracks, the bus is slow
    # (115200 baud, differential), and through-hole joints solder more easily without
    # planes. Pours also left isolated islands at GND pads (starved thermals).
    for z in list(board.Zones()):
        if not z.GetIsRuleArea():
            board.Remove(z)
    pc.SaveBoard(PCB, board)
    print("routed board saved")


def models():
    """Copy the 3D models of the project footprints into the board without re-routing."""
    board = pc.LoadBoard(PCB)
    for fp in board.GetFootprints():
        fpid = fp.GetFPID()
        if str(fpid.GetLibNickname()) != "bridge":
            continue
        lib_fp = pc.FootprintLoad(lib_path("bridge"), str(fpid.GetLibItemName()))
        fp.Models().clear()
        for m in lib_fp.Models():
            fp.Models().push_back(m)
        print(fp.GetReference(), "models:", len(fp.Models()))
    pc.SaveBoard(PCB, board)


if __name__ == "__main__":
    {"place": place, "dsn": dsn, "finish": finish, "models": models, "labels": labels}[sys.argv[1]]()
