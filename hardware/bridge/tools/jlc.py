"""JLCPCB assembly files: out/bom-jlcpcb.csv and out/cpl-jlcpcb.csv.

Runs inside the kicad image (pcbnew Python), from hardware/bridge, after the board is
routed. A part is assembled when design.py gives it an LCSC number and it is not DNP;
everything else (J1/J2, the ESP32 devboard, test pads, solder jumpers, holes, the DNP
bias resistors) is left out of both files.

BOM columns follow JLCPCB's template: Comment, Designator, Footprint, JLCPCB Part #.
CPL columns: Designator, Mid X, Mid Y, Layer, Rotation. Mid X/Y is the centre of the
part's pads, not the footprint origin (U3, J3 and J4 have their origin on pin 1), in
the Gerber frame (Y up, i.e. the board's Y negated, as KiCad's own position files).
Rotation is the footprint rotation; JLCPCB's placement preview shows where its library
orientation differs from KiCad's for a part, and those are corrected there.
"""
import csv
import os
import sys

import pcbnew as pc

sys.path.insert(0, os.path.dirname(__file__))
import design  # noqa: E402

HERE = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
OUT = os.path.join(HERE, "out")


def main():
    board = pc.LoadBoard(os.path.join(HERE, "bridge.kicad_pcb"))
    fps = {fp.GetReference(): fp for fp in board.GetFootprints()}
    parts = [p for p in design.PARTS if p.get("lcsc") and not p.get("dnp")]

    # one line per JLCPCB part (J3 "SG1" and J4 "SG2" are the same terminal block)
    groups = {}
    for p in parts:
        groups.setdefault((p["fp"].split(":")[1], p["lcsc"]), []).append(p)
    with open(os.path.join(OUT, "bom-jlcpcb.csv"), "w", newline="") as f:
        w = csv.writer(f)
        w.writerow(["Comment", "Designator", "Footprint", "JLCPCB Part #"])
        rows = []
        for (fp, lcsc), ps in groups.items():
            refs = sorted((p["ref"] for p in ps), key=natural)
            values = "/".join(dict.fromkeys(p["value"] for p in sorted(ps, key=lambda p: natural(p["ref"]))))
            rows.append((natural(refs[0]), [values, ",".join(refs), fp, lcsc]))
        for _, row in sorted(rows):
            w.writerow(row)

    with open(os.path.join(OUT, "cpl-jlcpcb.csv"), "w", newline="") as f:
        w = csv.writer(f)
        w.writerow(["Designator", "Mid X", "Mid Y", "Layer", "Rotation"])
        for p in sorted(parts, key=lambda p: natural(p["ref"])):
            fp = fps[p["ref"]]
            box = None
            for pad in fp.Pads():
                b = pad.GetBoundingBox()
                if box is None:
                    box = b
                else:
                    box.Merge(b)
            c = box.GetCenter()
            layer = "Bottom" if fp.IsFlipped() else "Top"
            w.writerow([p["ref"], f"{pc.ToMM(c.x):.4f}mm", f"{-pc.ToMM(c.y):.4f}mm", layer,
                        f"{fp.GetOrientationDegrees() % 360:g}"])
    print(f"bom-jlcpcb.csv: {len(groups)} lines, cpl-jlcpcb.csv: {len(parts)} parts")


def natural(ref):
    head = ref.rstrip("0123456789")
    return head, int(ref[len(head):] or 0)


if __name__ == "__main__":
    main()
