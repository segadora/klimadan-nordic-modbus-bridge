"""3D-printable case for the bridge PCB: base + lid, 4 x M3 through lid, PCB and base posts.

    python3 case.py [out_dir]      # writes bridge-case-base.stl/.step, bridge-case-lid.stl/.step

Needs build123d (Apache-2.0); `make` here runs it in a python:3.12-slim container. The
board outline, mounting holes and connector positions are read from
hardware/bridge/tools/gen_pcb.py (W, H, PLACE), so the case follows the PCB layout.

Frame: X right, Y up, Z up; board (x, y) from gen_pcb.py (y down) maps to (x, -y). The
base is printed floor down, the lid upside down (flat top on the bed, sleeves up).

Heights (C: KiCad 10 STEP models, measured with build123d 2026-11-10; I: estimate):
- SG terminals J3/J4 (Phoenix MKDS 1,5/2-5,08 horizontal) 13.8 mm above the PCB, pins 3.5 below.
- ESP32 socket 8.5 mm, pins 3.1 below; the DevKitC on it adds its 2.5 mm pin-header spacer,
  1.6 mm PCB and ~3.5 mm of parts (I): ~16.1 mm. C1 10.5 mm, relays 5.6 mm.
- J1/J2 (TE 5499910-1 latched IDC headers) have no KiCad model. Housing 13.94 mm, latch
  tips 23.09 mm above the PCB, and an open latch reaches 15.37 mm from the end pin column
  (C, TE drawing 5499910 rev C1). The lid has a window over each header's full latch
  swing, open to the top, so the plugs, ribbons and ejector latches never touch the lid.
"""
import ast
import os
import sys

from build123d import Align, Box, Cylinder, Pos, Rot, export_step, export_stl

HERE = os.path.dirname(os.path.abspath(__file__))
GEN_PCB = os.path.join(HERE, "..", "bridge", "tools", "gen_pcb.py")

# ---- printing / fit parameters (mm) ---------------------------------------------------
WALL = 2.0           # side walls
FLOOR = 2.0          # base floor
LID = 2.0            # lid plate
GAP = 0.6            # PCB edge to inner wall, each side
POST_H = 6.0         # floor to PCB underside: clears the 3.5 mm THT pins
POST_D = 7.0         # base post outer diameter (MountingHole_3.2mm_M3 courtyard is 7 mm)
SCREW_PILOT = 2.6    # M3 self-tapping into PLA/PETG; use 4.0 for M3 heat-set inserts
SCREW_CLEAR = 3.4    # M3 clearance in lid and sleeves
SLEEVE_D = 6.5       # lid sleeves that clamp the PCB from above
HEAD_D, HEAD_H = 6.2, 1.8   # counterbore for the M3 head in the lid
ABOVE_PCB = 17.5     # PCB top to lid underside: DevKitC ~16.1 mm + margin
PCB_T = 1.6
LIP = 1.2            # lid locating lip, inside the walls
LIP_H = 2.0
FIT = 0.25           # lip to wall clearance
TAB_W, TAB_L, TAB_T, TAB_HOLE = 12.0, 22.0, 3.5, 4.5   # screw tabs, Ø4.5 for M4/#8 screws

# Footprint extents relative to the placed origin (board frame, y down), from the KiCad 10
# courtyards and STEP models: IDC 2x05 latch header at rotation 90, MKDS horizontal.
IDC_Y = (-6.2, 3.7)
# Open ejector latches: from 15.37 mm before pin 1's column to 15.37 mm past pin 9's
# (TE drawing 5499910 rev C1, note 5; LATCH_OPEN in gen_pcb.py).
IDC_OPEN_X = (-15.37, 4 * 2.54 + 15.37)
TERM_X = (-3.3, 7.7)        # MKDS body; wire entry faces +y (the board's bottom edge)


def board():
    """W, H and PLACE as gen_pcb.py defines them (parsed, not imported: no pcbnew here)."""
    tree = ast.parse(open(GEN_PCB).read())
    vals, place = {}, {}
    for node in tree.body:
        if isinstance(node, ast.Assign) and isinstance(node.targets[0], ast.Tuple):
            names = [t.id for t in node.targets[0].elts]
            vals.update(zip(names, ast.literal_eval(node.value)))
        elif isinstance(node, ast.Assign) and getattr(node.targets[0], "id", "") == "PLACE":
            place.update(ast.literal_eval(node.value))
        elif (isinstance(node, ast.Expr) and isinstance(node.value, ast.Call)
              and getattr(node.value.func, "attr", "") == "update"
              and getattr(node.value.func.value, "id", "") == "PLACE"):
            place.update(ast.literal_eval(node.value.args[0]))
    return vals["W"], vals["H"], place


def build():
    W, H, place = board()
    holes = [place[h][:2] for h in ("H1", "H2", "H3", "H4")]

    ix0, iy0 = -GAP, -GAP                     # inner cavity, board frame
    iw, ih = W + 2 * GAP, H + 2 * GAP
    ow, oh = iw + 2 * WALL, ih + 2 * WALL
    cx, cy = W / 2, -H / 2                    # cavity centre in case XY
    pcb_bottom = FLOOR + POST_H
    pcb_top = pcb_bottom + PCB_T
    wall_top = pcb_top + ABOVE_PCB            # = lid underside

    # ---- base -------------------------------------------------------------------------
    base = Pos(cx, cy, 0) * Box(ow, oh, wall_top, align=(Align.CENTER, Align.CENTER, Align.MIN))
    base -= Pos(cx, cy, FLOOR) * Box(iw, ih, wall_top, align=(Align.CENTER, Align.CENTER, Align.MIN))
    for x, y in holes:
        base += Pos(x, -y, FLOOR) * Cylinder(POST_D / 2, POST_H, align=(Align.CENTER, Align.CENTER, Align.MIN))
        # pilot hole down into the floor, leaving a 1 mm skin
        base -= Pos(x, -y, FLOOR - 1.0) * Cylinder(
            SCREW_PILOT / 2, POST_H + 1.0, align=(Align.CENTER, Align.CENTER, Align.MIN))

    # SG wire exits: open the front wall (board bottom edge) in front of J3/J4, from just
    # above the PCB to the top, as wide as the terminal body plus 1 mm each side.
    for ref in ("J3", "J4"):
        x, _, _ = place[ref]
        x0, x1 = x + TERM_X[0] - 1.0, x + TERM_X[1] + 1.0
        base -= Pos((x0 + x1) / 2, -(H + GAP + WALL / 2), pcb_top + 0.5) * Box(
            x1 - x0, WALL + 2, wall_top, align=(Align.CENTER, Align.CENTER, Align.MIN))

    # Screw tabs on the left and right walls, at floor level, centred vertically.
    for side in (-1, 1):
        tx = cx + side * (ow / 2 + TAB_W / 2)
        tab = Pos(tx, cy, 0) * Box(TAB_W, TAB_L, TAB_T, align=(Align.CENTER, Align.CENTER, Align.MIN))
        tab -= Pos(tx + side * 1.0, cy, 0) * Cylinder(TAB_HOLE / 2, TAB_T, align=(Align.CENTER, Align.CENTER, Align.MIN))
        base += tab

    # ---- lid (modelled in place, exported flipped) ---------------------------------------
    lid = Pos(cx, cy, wall_top) * Box(ow, oh, LID, align=(Align.CENTER, Align.CENTER, Align.MIN))
    lip_w, lip_h = iw - 2 * FIT, ih - 2 * FIT
    ring = Pos(cx, cy, wall_top - LIP_H) * Box(lip_w, lip_h, LIP_H, align=(Align.CENTER, Align.CENTER, Align.MIN))
    ring -= Pos(cx, cy, wall_top - LIP_H) * Box(lip_w - 2 * LIP, lip_h - 2 * LIP, LIP_H,
                                               align=(Align.CENTER, Align.CENTER, Align.MIN))
    # the lip stops at the SG wire exits
    for ref in ("J3", "J4"):
        x, _, _ = place[ref]
        x0, x1 = x + TERM_X[0] - 1.0, x + TERM_X[1] + 1.0
        ring -= Pos((x0 + x1) / 2, -(H + GAP - LIP / 2), wall_top - LIP_H) * Box(
            x1 - x0, LIP * 3, LIP_H, align=(Align.CENTER, Align.CENTER, Align.MIN))
    lid += ring
    for x, y in holes:
        lid += Pos(x, -y, pcb_top) * Cylinder(SLEEVE_D / 2, wall_top - pcb_top,
                                              align=(Align.CENTER, Align.CENTER, Align.MIN))
        lid -= Pos(x, -y, pcb_top) * Cylinder(SCREW_CLEAR / 2, wall_top - pcb_top + LID,
                                              align=(Align.CENTER, Align.CENTER, Align.MIN))
        lid -= Pos(x, -y, wall_top + LID - HEAD_H) * Cylinder(HEAD_D / 2, HEAD_H,
                                                              align=(Align.CENTER, Align.CENTER, Align.MIN))

    # Windows over J1 and J2, each as long as its open latches reach plus 1 mm. The
    # headers sit in two staggered rows, so the two windows join into one opening. Where
    # a window would reach the wall it stops at the inner wall and cuts the locating lip.
    for ref in ("J1", "J2"):
        jx, jy, _ = place[ref]
        x0, x1 = max(jx + IDC_OPEN_X[0] - 1.0, ix0 + FIT), min(jx + IDC_OPEN_X[1] + 1.0, W + GAP - FIT)
        y0, y1 = max(jy + IDC_Y[0] - 1.0, iy0 + FIT), jy + IDC_Y[1] + 1.0
        lid -= Pos((x0 + x1) / 2, -(y0 + y1) / 2, wall_top - LIP_H) * Box(
            x1 - x0, y1 - y0, LID + LIP_H, align=(Align.CENTER, Align.CENTER, Align.MIN))

    # Ventilation: slots over the DC/DC converter U3 (pad 1 origin; body x -3..13, y -12..1).
    ux, uy, _ = place["U3"]
    for i in range(6):
        sx = ux - 1.0 + i * 2.6
        lid -= Pos(sx, -(uy - 5.5), wall_top) * Box(1.4, 10.0, LID, align=(Align.CENTER, Align.CENTER, Align.MIN))

    return base, lid, dict(W=W, H=H, outer=(ow + 2 * TAB_W, oh, wall_top + LID),
                           screw_max=(wall_top + LID - HEAD_H) - (FLOOR - 1.0),
                           screw_min=(wall_top + LID - HEAD_H) - pcb_bottom + 4.0)


def main():
    out = sys.argv[1] if len(sys.argv) > 1 else os.path.join(HERE, "out")
    os.makedirs(out, exist_ok=True)
    base, lid, info = build()
    # print orientation: lid flat top down
    lid_print = Rot(180, 0, 0) * lid
    lid_print = Pos(0, 0, -lid_print.bounding_box().min.Z) * lid_print
    for name, part in (("base", base), ("lid", lid_print)):
        export_stl(part, os.path.join(out, f"bridge-case-{name}.stl"))
        export_step(part, os.path.join(out, f"bridge-case-{name}.step"))
    bb = base.bounding_box()
    print(f"board {info['W']} x {info['H']} mm; case {bb.size.X:.1f} x {bb.size.Y:.1f} x "
          f"{info['outer'][2]:.1f} mm (with tabs); lid screws M3, length "
          f"{info['screw_min']:.1f}..{info['screw_max']:.1f} mm")


if __name__ == "__main__":
    main()
