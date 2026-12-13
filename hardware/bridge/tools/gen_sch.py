"""Write bridge.kicad_sch and the project symbol library from design.py.

Runs inside the kicad/kicad image (needs the stock symbol libraries). Every pin gets a
short wire stub with a net label at its end, so the netlist is exactly design.py.
"""
import math
import os
import sys
import uuid

sys.path.insert(0, os.path.dirname(__file__))
from sexp import Sym, dump, find, find_all, parse  # noqa: E402
import design  # noqa: E402

KICAD_SYMS = os.environ.get("KICAD_SYMBOL_DIR", "/usr/share/kicad/symbols")
HERE = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
PROJECT = "bridge"
NS = uuid.UUID("6f1c2b1e-9b7e-4a8e-9c1d-3d1e0b7a5c42")
ROOT_UUID = str(uuid.uuid5(NS, "root"))
STUB = 2.54


def uid(*parts):
    return str(uuid.uuid5(NS, "/".join(str(p) for p in parts)))


def font(size=1.27):
    return [Sym("effects"), [Sym("font"), [Sym("size"), size, size]]]


def hidden_font():
    return [Sym("effects"), [Sym("font"), [Sym("size"), 1.27, 1.27]], [Sym("hide"), Sym("yes")]]


# ---- library loading and flattening ----------------------------------------------

_libs = {}


def lib_symbols(lib):
    if lib not in _libs:
        tree = parse(open(os.path.join(KICAD_SYMS, lib + ".kicad_sym")).read())
        _libs[lib] = {s[1]: s for s in find_all(tree, "symbol")}
    return _libs[lib]


def flatten(lib, name):
    """Return the symbol as KiCad embeds it in a schematic: 'Lib:Name', no `extends`."""
    syms = lib_symbols(lib)
    if name not in syms:
        raise KeyError(f"symbol {lib}:{name} not found in {lib}.kicad_sym"
                       " (stock libraries move symbols between releases;"
                       " check the KiCad version in the image and design.py)")
    sym = syms[name]
    ext = find(sym, "extends")
    if ext:
        base = flatten(lib, ext[1])
        base_name = ext[1]
        # KiCad keeps the parent's value where the derived symbol leaves a field empty
        own_props = {p[1]: p for p in find_all(sym, "property") if p[2] != ""}
        out = [Sym("symbol"), f"{lib}:{name}"]
        for item in base[2:]:
            if isinstance(item, list) and item[0] == "property" and item[1] in own_props:
                out.append(own_props.pop(item[1]))
            elif isinstance(item, list) and item[0] == "symbol":
                sub = list(item)
                sub[1] = sub[1].replace(base_name, name, 1)
                out.append(sub)
            else:
                out.append(item)
        # properties only the derived symbol has go before the units
        idx = next(i for i, x in enumerate(out) if isinstance(x, list) and x[0] == "symbol")
        for p in own_props.values():
            out.insert(idx, p)
            idx += 1
        return out
    out = list(sym)
    out[1] = f"{lib}:{name}"
    return out


def esp32_symbol():
    """Custom symbol for the ESP32-DevKitC V4: J2 pins on the left, J3 on the right."""
    pins_l = design.DEVKITC_J2
    pins_r = design.DEVKITC_J3
    h = 2.54 * (len(pins_l) + 1)
    top = h / 2
    body = [Sym("symbol"), "ESP32-DevKitC-V4_0_1",
            [Sym("rectangle"), [Sym("start"), -10.16, top], [Sym("end"), 10.16, -top],
             [Sym("stroke"), [Sym("width"), 0.254], [Sym("type"), Sym("default")]],
             [Sym("fill"), [Sym("type"), Sym("background")]]]]
    unit = [Sym("symbol"), "ESP32-DevKitC-V4_1_1"]
    for i, name in enumerate(pins_l):
        y = top - 2.54 * (i + 1)
        unit.append([Sym("pin"), Sym("passive"), Sym("line"), [Sym("at"), -15.24, y, 0], [Sym("length"), 5.08],
                     [Sym("name"), name, font()], [Sym("number"), str(i + 1), font()]])
    for i, name in enumerate(pins_r):
        y = top - 2.54 * (i + 1)
        unit.append([Sym("pin"), Sym("passive"), Sym("line"), [Sym("at"), 15.24, y, 180], [Sym("length"), 5.08],
                     [Sym("name"), name, font()], [Sym("number"), str(i + 20), font()]])

    def prop(k, v, at, hide=False):
        return [Sym("property"), k, v, [Sym("at"), *at], hidden_font() if hide else font()]

    return [Sym("symbol"), "ESP32-DevKitC-V4",
            [Sym("pin_names"), [Sym("offset"), 1.016]],
            [Sym("exclude_from_sim"), Sym("no")], [Sym("in_bom"), Sym("yes")], [Sym("on_board"), Sym("yes")],
            prop("Reference", "A", (0, top + 2.54, 0)),
            prop("Value", "ESP32-DevKitC-V4", (0, -top - 2.54, 0)),
            prop("Footprint", design.FP["esp"], (0, 0, 0), True),
            prop("Datasheet", "https://docs.espressif.com/projects/esp-dev-kits/en/latest/esp32/esp32-devkitc/user_guide.html", (0, 0, 0), True),
            prop("Description", "ESP32-DevKitC V4 devboard, 2x19 pins, rows 25.4 mm apart", (0, 0, 0), True),
            body, unit]


def tsr_symbol():
    """Custom symbol for the Traco TSR 1-2433SM (SMD10): only the six pads it has."""
    def prop(k, v, at, hide=False):
        return [Sym("property"), k, v, [Sym("at"), *at], hidden_font() if hide else font()]

    def pin(kind, name, num, at, length=2.54):
        return [Sym("pin"), Sym(kind), Sym("line"), [Sym("at"), *at], [Sym("length"), length],
                [Sym("name"), name, font()], [Sym("number"), num, font()]]

    body = [Sym("symbol"), "TSR_1-2433SM_0_1",
            [Sym("rectangle"), [Sym("start"), -7.62, 5.08], [Sym("end"), 7.62, -7.62],
             [Sym("stroke"), [Sym("width"), 0.254], [Sym("type"), Sym("default")]],
             [Sym("fill"), [Sym("type"), Sym("background")]]]]
    unit = [Sym("symbol"), "TSR_1-2433SM_1_1",
            pin("power_in", "+Vin", "1", (-10.16, 2.54, 0)),
            pin("power_out", "+Vout", "5", (10.16, 2.54, 180)),
            pin("power_in", "GND", "7", (0, -10.16, 90)),
            pin("power_in", "GND", "9", (0, -10.16, 90)),
            pin("passive", "NC", "6", (-5.08, 7.62, 270)),
            pin("passive", "NC", "10", (5.08, 7.62, 270))]
    return [Sym("symbol"), "TSR_1-2433SM",
            [Sym("pin_names"), [Sym("offset"), 1.016]],
            [Sym("exclude_from_sim"), Sym("no")], [Sym("in_bom"), Sym("yes")], [Sym("on_board"), Sym("yes")],
            prop("Reference", "U", (-7.62, 6.35, 0)),
            prop("Value", "TSR_1-2433SM", (2.54, 6.35, 0)),
            prop("Footprint", design.FP["tsrsmd"], (0, 0, 0), True),
            prop("Datasheet", "https://www.tracopower.com/products/tsr1sm.pdf", (0, 0, 0), True),
            prop("Description", "Traco TSR 1-2433SM, SMD10, 4.75-36 V in, 3.3 V 1 A out", (0, 0, 0), True),
            body, unit]


def symbol_for(lib_id):
    lib, name = lib_id.split(":")
    if lib == "bridge":
        s = list(tsr_symbol() if name == "TSR_1-2433SM" else esp32_symbol())
        s[1] = lib_id
        return s
    return flatten(lib, name)


def pins_of(sym):
    """pin number -> (x, y, angle) in symbol coordinates (y up)."""
    out = {}
    for unit in find_all(sym, "symbol"):
        for p in find_all(unit, "pin"):
            at = find(p, "at")
            out[str(find(p, "number")[1])] = (float(at[1]), float(at[2]), float(at[3]))
    return out


# ---- schematic ------------------------------------------------------------------------

def snap(v):
    return round(round(v / 1.27) * 1.27, 4)


def instance(part, sym, at):
    ref = part["ref"]
    x, y = at
    props = {p[1]: p for p in find_all(sym, "property")}

    def prop(k, v, dx, dy, hide=False):
        return [Sym("property"), k, v, [Sym("at"), x + dx, y + dy, 0], hidden_font() if hide else font()]

    lib_bom = find(sym, "in_bom")
    in_bom = Sym("no") if (ref.startswith("#") or not part.get("bom", True)
                          or (lib_bom and lib_bom[1] == "no")) else Sym("yes")
    node = [Sym("symbol"), [Sym("lib_id"), part["lib"]], [Sym("at"), x, y, 0], [Sym("unit"), 1],
            [Sym("exclude_from_sim"), Sym("no")], [Sym("in_bom"), in_bom],            [Sym("on_board"), Sym("no") if ref.startswith("#") else Sym("yes")],
            [Sym("dnp"), Sym("yes") if part.get("dnp") else Sym("no")],
            [Sym("uuid"), uid("sym", ref)],
            prop("Reference", ref, 0, -2.54 if not ref.startswith("#") else 3.81, ref.startswith("#")),
            prop("Value", part["value"], 0, 2.54),
            prop("Footprint", part["fp"], 0, 0, True),
            prop("Datasheet", props["Datasheet"][2] if "Datasheet" in props else "", 0, 0, True),
            prop("Description", part.get("note") or (props["Description"][2] if "Description" in props else ""), 0, 0, True),
            prop("Mouser", part.get("mpn", ""), 0, 0, True),
            prop("LCSC", part.get("lcsc", ""), 0, 0, True)]
    for num in pins_of(sym):
        node.append([Sym("pin"), num, [Sym("uuid"), uid("pin", ref, num)]])
    node.append([Sym("instances"), [Sym("project"), PROJECT,
                 [Sym("path"), "/" + ROOT_UUID, [Sym("reference"), ref], [Sym("unit"), 1]]]])
    return node


def label(net, x, y, angle):
    just = {0: [Sym("left"), Sym("bottom")], 90: [Sym("left"), Sym("bottom")],
            180: [Sym("right"), Sym("bottom")], 270: [Sym("right"), Sym("bottom")]}[angle]
    return [Sym("label"), net, [Sym("at"), x, y, angle], [Sym("fields_autoplaced"), Sym("yes")],
            [Sym("effects"), [Sym("font"), [Sym("size"), 1.27, 1.27]], [Sym("justify"), *just]],
            [Sym("uuid"), uid("label", net, x, y)]]


def wire(x1, y1, x2, y2):
    return [Sym("wire"), [Sym("pts"), [Sym("xy"), x1, y1], [Sym("xy"), x2, y2]],
            [Sym("stroke"), [Sym("width"), 0], [Sym("type"), Sym("default")]],
            [Sym("uuid"), uid("wire", x1, y1, x2, y2)]]


def no_connect(x, y):
    return [Sym("no_connect"), [Sym("at"), x, y], [Sym("uuid"), uid("nc", x, y)]]


def build():
    parts = list(design.PARTS)
    for i, net in enumerate(design.PWR_FLAGS):
        parts.append(dict(ref=f"#FLG0{i + 1}", lib="power:PWR_FLAG", value="PWR_FLAG", fp="",
                          pins={"1": net}, sch=(35.56 + 25.4 * i, 20.32), dnp=False, note=""))

    lib_ids = sorted({p["lib"] for p in parts})
    syms = {lid: symbol_for(lid) for lid in lib_ids}

    items = []
    seen = set()
    for part in parts:
        sym = syms[part["lib"]]
        sx, sy = part["sch"]
        items.append(instance(part, sym, (sx, sy)))
        for num, (px, py, ang) in pins_of(sym).items():
            net = part["pins"].get(num, "NC")
            ex, ey = snap(sx + px), snap(sy - py)
            key = (part["ref"], ex, ey)
            if key in seen:          # stacked pins share one stub
                continue
            seen.add(key)
            if net == "NC":
                items.append(no_connect(ex, ey))
                continue
            a = math.radians(ang)
            dx, dy = -math.cos(a), math.sin(a)
            lx, ly = snap(ex + dx * STUB), snap(ey + dy * STUB)
            items.append(wire(ex, ey, lx, ly))
            if abs(dx) > abs(dy):
                angle = 0 if dx > 0 else 180
            else:
                angle = 90 if dy < 0 else 270
            items.append(label(net, lx, ly, angle))

    sch = [Sym("kicad_sch"), [Sym("version"), 20250114], [Sym("generator"), "bridge_gen"],
           [Sym("generator_version"), "10.0"], [Sym("uuid"), ROOT_UUID], [Sym("paper"), "A3"],
           [Sym("title_block"), [Sym("title"), "Klimadan RS485 bridge"], [Sym("rev"), "0.3"],
            [Sym("comment"), 1, "Generated from tools/design.py - edit that, not this file"],
            [Sym("comment"), 2, "Cable pin map: owner 2026-11-10 (DESIGN.md §2)"],
            [Sym("comment"), 3, "Cable supply 12 V: owner 2026-12-09 (DESIGN.md §3)"]],
           [Sym("lib_symbols"), *syms.values()],
           *items,
           [Sym("sheet_instances"), [Sym("path"), "/", [Sym("page"), "1"]]],
           [Sym("embedded_fonts"), Sym("no")]]
    return sch


def write_atomic(path, text):
    """Write via a temp file + rename: a mid-run failure must never leave a
    truncated target in the tree (the schematic is regenerated, but CI compares
    against the committed one, so an empty file would fail every check anyway)."""
    tmp = path + ".tmp"
    with open(tmp, "w") as f:
        f.write(text)
        f.flush()
        os.fsync(f.fileno())
    os.rename(tmp, path)


def write_symbol_lib():
    lib = [Sym("kicad_symbol_lib"), [Sym("version"), 20241209], [Sym("generator"), "bridge_gen"],
           [Sym("generator_version"), "10.0"], esp32_symbol(), tsr_symbol()]
    os.makedirs(os.path.join(HERE, "lib"), exist_ok=True)
    write_atomic(os.path.join(HERE, "lib", "bridge.kicad_sym"), dump(lib) + "\n")


if __name__ == "__main__":
    write_symbol_lib()
    write_atomic(os.path.join(HERE, f"{PROJECT}.kicad_sch"), dump(build()) + "\n")
    print("wrote", PROJECT + ".kicad_sch")
