"""Project footprint library and library tables.

ESP32-DevKitC V4 in two 1x19 female headers. Rows 25.4 mm apart and 19 x 2.54 mm long
(Espressif dimension drawing: 25.4 / 27.94 / 48.26 mm). Pin 1 (3V3, J2) is at the
antenna end; pads 1..19 are J2, 20..38 are J3.
"""
import os
import sys
import uuid

sys.path.insert(0, os.path.dirname(__file__))
from sexp import Sym, dump  # noqa: E402

HERE = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
NS = uuid.UUID("0b8d3e0e-1d7a-4f5e-8a33-2a3a0e9e4c11")
ROW = 25.4
PITCH = 2.54
N = 19
# DevKitC board outline relative to pad 1 (estimate; the antenna end overhangs pin 1).
OUT_X = (-1.27, ROW + 1.27)
OUT_Y = (-7.0, (N - 1) * PITCH + 3.2)
ANTENNA_Y = (-7.0, -1.5)   # WROOM antenna region, kept free of copper on the bridge


def uid(*p):
    return str(uuid.uuid5(NS, "/".join(map(str, p))))


def line(x1, y1, x2, y2, layer, w):
    return [Sym("fp_line"), [Sym("start"), x1, y1], [Sym("end"), x2, y2],
            [Sym("stroke"), [Sym("width"), w], [Sym("type"), Sym("solid")]], [Sym("layer"), layer],
            [Sym("uuid"), uid("l", x1, y1, x2, y2, layer)]]


def rect(x1, y1, x2, y2, layer, w):
    return [line(x1, y1, x2, y1, layer, w), line(x2, y1, x2, y2, layer, w),
            line(x2, y2, x1, y2, layer, w), line(x1, y2, x1, y1, layer, w)]


def text(kind, value, x, y, layer, hide=False):
    eff = [Sym("effects"), [Sym("font"), [Sym("size"), 1, 1], [Sym("thickness"), 0.15]]]
    node = [Sym("property"), kind, value, [Sym("at"), x, y, 0], [Sym("layer"), layer]]
    if hide:
        node.append([Sym("hide"), Sym("yes")])
    node += [[Sym("uuid"), uid("t", kind)], eff]
    return node


def tsr_smd():
    """Traco TSR 1-2433SM: SMD10 package, 15.2 x 9.3 mm (C, TSR 1SM datasheet rev.
    Oct 2026, p. 4, "Recommended Solder Pad Layout", top view).

    Pinout: 1 = +Vin, 5 = +Vout, 7 and 9 = GND, 6 and 10 = NC. Pads 1.5 x 1.5 mm.
    Pads 1 and 5 form the lower row, 10.16 mm apart. The upper row holds pads 10, 9,
    7, 6 at x = 0, 2.54, 7.62, 10.16 (pad 10 above pad 1, pad 6 above pad 5). The
    datasheet gives 9.7 mm between the inner pad edges, so the row centres are
    9.7 + 1.5 = 11.2 mm apart, with the 4-pad row *above* (negative y) in the top
    view. Origin = pad 1. The datasheet also asks for no traces under the converter;
    gen_pcb.py adds a rule area there.
    """
    name = "Converter_DCDC_TRACO_TSR1-2433SM_SMD"
    fp = [Sym("footprint"), name, [Sym("version"), 20241229], [Sym("generator"), "bridge_gen"],
          [Sym("generator_version"), "10.0"], [Sym("layer"), "F.Cu"],
          [Sym("descr"), "Traco TSR 1-2433SM, SMD10, 4.75-36 V in, 3.3 V 1 A out, 15.2 x 9.3 mm"],
          [Sym("tags"), "dc-dc traco tsr smd smd10"],
          text("Reference", "REF**", 5.08, -13.0, "F.SilkS"),
          text("Value", name, 5.08, 2.2, "F.Fab"),
          text("Footprint", "", 0, 0, "F.Fab", hide=True),
          text("Datasheet", "", 0, 0, "F.Fab", hide=True),
          text("Description", "", 0, 0, "F.Fab", hide=True),
          [Sym("attr"), Sym("smd")]]
    row = -11.2                        # upper pad row (pads 10, 9, 7, 6)
    body = (-2.52, -10.25, 12.68, -0.95)   # 15.2 x 9.3, centred between the pad rows
    fp += rect(*body, "F.Fab", 0.1)
    fp += rect(body[0], body[1] + 0.6, body[2], body[3] - 0.6, "F.SilkS", 0.12)
    fp += rect(-3.0, row - 1.0, 13.2, 1.0, "F.CrtYd", 0.05)
    fp.append(line(-2.52, -2.0, -1.2, -0.95, "F.SilkS", 0.12))   # pin 1 corner mark
    pads = ((1, 0.0, 0.0), (5, 10.16, 0.0),
            (10, 0.0, row), (9, 2.54, row), (7, 7.62, row), (6, 10.16, row))
    for num, x, y in pads:
        shape = Sym("rect") if num == 1 else Sym("roundrect")
        pad = [Sym("pad"), str(num), Sym("smd"), shape, [Sym("at"), x, y],
               [Sym("size"), 1.5, 1.5], [Sym("layers"), "F.Cu", "F.Paste", "F.Mask"]]
        if shape == Sym("roundrect"):
            pad.append([Sym("roundrect_rratio"), 0.25])
        pad.append([Sym("uuid"), uid("pad", "tsr", num)])
        fp.append(pad)
    return fp


def footprint():
    name = "ESP32-DevKitC-V4_Socket"
    fp = [Sym("footprint"), name, [Sym("version"), 20241229], [Sym("generator"), "bridge_gen"],
          [Sym("generator_version"), "10.0"], [Sym("layer"), "F.Cu"],
          [Sym("descr"), "ESP32-DevKitC V4 in 2x 1x19 female headers, rows 25.4 mm, pin 1 = 3V3 at antenna end"],
          [Sym("tags"), "ESP32 DevKitC devboard socket"],
          text("Reference", "REF**", ROW / 2, OUT_Y[0] - 1.5, "F.SilkS"),
          text("Value", name, ROW / 2, OUT_Y[1] + 1.5, "F.Fab"),
          text("Footprint", "", 0, 0, "F.Fab", hide=True),
          text("Datasheet", "", 0, 0, "F.Fab", hide=True),
          text("Description", "", 0, 0, "F.Fab", hide=True),
          [Sym("attr"), Sym("through_hole")]]
    fp += rect(OUT_X[0], OUT_Y[0], OUT_X[1], OUT_Y[1], "F.SilkS", 0.12)
    fp += rect(OUT_X[0] - 0.5, OUT_Y[0] - 0.5, OUT_X[1] + 0.5, OUT_Y[1] + 0.5, "F.CrtYd", 0.05)
    fp += rect(OUT_X[0], OUT_Y[0], OUT_X[1], OUT_Y[1], "F.Fab", 0.1)
    fp.append(line(OUT_X[0], ANTENNA_Y[1], OUT_X[1], ANTENNA_Y[1], "F.SilkS", 0.12))
    fp.append([Sym("fp_text"), Sym("user"), "ANTENNA", [Sym("at"), ROW / 2, (ANTENNA_Y[0] + ANTENNA_Y[1]) / 2, 0],
               [Sym("layer"), "F.SilkS"], [Sym("uuid"), uid("ant")],
               [Sym("effects"), [Sym("font"), [Sym("size"), 1, 1], [Sym("thickness"), 0.15]]]])
    fp.append([Sym("fp_text"), Sym("user"), "USB", [Sym("at"), ROW / 2, OUT_Y[1] - 1.5, 0],
               [Sym("layer"), "F.SilkS"], [Sym("uuid"), uid("usb")],
               [Sym("effects"), [Sym("font"), [Sym("size"), 1, 1], [Sym("thickness"), 0.15]]]])
    for col, x in ((0, 0.0), (1, ROW)):
        for i in range(N):
            num = i + 1 + col * N
            shape = Sym("rect") if num == 1 else Sym("circle")
            fp.append([Sym("pad"), str(num), Sym("thru_hole"), shape, [Sym("at"), x, i * PITCH],
                       [Sym("size"), 1.7, 1.7], [Sym("drill"), 1.0], [Sym("layers"), "*.Cu", "*.Mask"],
                       [Sym("remove_unused_layers"), Sym("no")], [Sym("uuid"), uid("pad", num)]])
    # 3D: the two female headers from KiCad's stock models (the devboard itself has none)
    for x in (0.0, ROW):
        fp.append([Sym("model"),
                   "${KICAD9_3DMODEL_DIR}/Connector_PinSocket_2.54mm.3dshapes/PinSocket_1x19_P2.54mm_Vertical.step",
                   [Sym("offset"), [Sym("xyz"), x, 0, 0]], [Sym("scale"), [Sym("xyz"), 1, 1, 1]],
                   [Sym("rotate"), [Sym("xyz"), 0, 0, 0]]])
    return fp


def main():
    d = os.path.join(HERE, "lib", "bridge.pretty")
    os.makedirs(d, exist_ok=True)
    with open(os.path.join(d, "ESP32-DevKitC-V4_Socket.kicad_mod"), "w") as f:
        f.write(dump(footprint()) + "\n")
    with open(os.path.join(d, "Converter_DCDC_TRACO_TSR1-2433SM_SMD.kicad_mod"), "w") as f:
        f.write(dump(tsr_smd()) + "\n")
    with open(os.path.join(HERE, "fp-lib-table"), "w") as f:
        f.write('(fp_lib_table\n\t(version 7)\n\t(lib (name "bridge")(type "KiCad")(uri "${KIPRJMOD}/lib/bridge.pretty")'
                '(options "")(descr "Bridge project footprints"))\n)\n')
    with open(os.path.join(HERE, "sym-lib-table"), "w") as f:
        f.write('(sym_lib_table\n\t(version 7)\n\t(lib (name "bridge")(type "KiCad")(uri "${KIPRJMOD}/lib/bridge.kicad_sym")'
                '(options "")(descr "Bridge project symbols"))\n)\n')
    print("wrote lib/bridge.pretty and library tables")


if __name__ == "__main__":
    main()
