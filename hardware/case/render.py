"""Pictures of the case for the README: images/*.png (committed, see AGENTS.md rule 6).

    python3 render.py [images_dir]     # needs build123d and matplotlib; `make images`

The board parts are simplified boxes and cylinders placed from gen_pcb.py's PLACE, for
context only. The fit check is the courtyard/height test in README.md, not these pictures.
"""
import os
import sys

import matplotlib
matplotlib.use("Agg")
import matplotlib.pyplot as plt  # noqa: E402
import numpy as np  # noqa: E402
from build123d import Align, Axis, Box, Cylinder, Pos  # noqa: E402
from mpl_toolkits.mplot3d.art3d import Poly3DCollection  # noqa: E402

import case  # noqa: E402

HERE = os.path.dirname(os.path.abspath(__file__))
MIN = (Align.CENTER, Align.CENTER, Align.MIN)


def box(x0, x1, y0, y1, z0, h):
    """Board-frame box (y down), z from z0 upwards."""
    return Pos((x0 + x1) / 2, -(y0 + y1) / 2, z0) * Box(x1 - x0, y1 - y0, h, align=MIN)


def board_parts():
    W, H, p = case.board()
    z = case.FLOOR + case.POST_H
    top = z + case.PCB_T
    parts = [(box(0, W, 0, H, z, case.PCB_T), "#1f6b33")]
    for r in ("K1", "K2", "K3", "K4"):
        x, y, _ = p[r]
        parts.append((box(x - 3.25, x + 3.25, y - 5, y + 5, top, 5.6), "#f2f2f2"))
    for r in ("J3", "J4"):
        x, y, _ = p[r]
        parts.append((box(x - 3.3, x + 7.7, y - 5.2, y + 4.6, top, 13.8), "#2e9e5b"))
    for r in ("J1", "J2"):
        x, y, _ = p[r]
        parts.append((box(x - 4.5, x + 14.7, y - 5.5, y + 3.0, top, 9.0), "#333333"))
    for r, d, h in (("C1", 8.0, 10.5), ("C2", 6.3, 5.8), ("C3", 6.3, 5.8)):
        x, y, _ = p[r]
        parts.append((Pos(x, -y, top) * Cylinder(d / 2, h, align=MIN), "#c0c0c0"))
    ux, uy, _ = p["U3"]
    parts.append((box(ux - 2.5, ux + 12.7, uy - 10.2, uy - 0.9, top, 7.6), "#222222"))
    for r in ("U1", "U2"):
        x, y, _ = p[r]
        parts.append((box(x - 2.5, x + 2.5, y - 2, y + 2, top, 1.7), "#222222"))
    ax, ay, _ = p["A1"]
    for col in (0.0, 25.4):   # two 1x19 sockets, then the DevKitC on top
        parts.append((box(ax + col - 1.27, ax + col + 1.27, ay - 1.27, ay + 46.99, top, 8.5), "#222222"))
    parts.append((box(ax - 1.25, ax + 26.65, ay - 6.5, ay + 47.9, top + 11.0, 1.6), "#1a3c8c"))
    parts.append((box(ax + 3.0, ax + 22.4, ay - 6.0, ay + 12.0, top + 12.6, 3.1), "#b8b8b8"))
    return parts


def mesh(items):
    """One flat list of shaded triangles, so matplotlib depth-sorts them together."""
    light = np.array([-0.4, -0.5, 1.0])
    light /= np.linalg.norm(light)
    polys, colors = [], []
    for shape, color in items:
        vs, fs = shape.tessellate(0.15, 0.3)
        v = np.array([(q.X, q.Y, q.Z) for q in vs])
        base = np.array(matplotlib.colors.to_rgb(color))
        for f in fs:
            tri = v[list(f)]
            n = np.cross(tri[1] - tri[0], tri[2] - tri[0])
            nn = np.linalg.norm(n)
            k = 0.55 + 0.45 * abs(np.dot(n / nn, light)) if nn else 0.8
            for t in split(tri):
                polys.append(t)
                colors.append(np.clip(base * k, 0, 1))
    return polys, colors


def split(tri, size=4.0):
    """Cut long triangles into small ones: matplotlib depth-sorts each polygon by its centre,
    and the long slivers of big flat faces otherwise draw over parts in front of them."""
    a, b, c = tri
    edges = [np.linalg.norm(b - a), np.linalg.norm(c - b), np.linalg.norm(a - c)]
    if max(edges) <= size:
        return [tri]
    i = int(np.argmax(edges))
    p, q, r = [(a, b, c), (b, c, a), (c, a, b)][i]
    m = (p + q) / 2
    return split(np.array([p, m, r]), size) + split(np.array([m, q, r]), size)


def view(ax, items, elev, azim, title, lim):
    polys, colors = mesh(items)
    ax.add_collection3d(Poly3DCollection(polys, facecolors=colors, edgecolors="none"))
    (x0, x1), (y0, y1), (z0, z1) = lim
    ax.set_xlim(x0, x1); ax.set_ylim(y0, y1); ax.set_zlim(z0, z1)
    ax.set_box_aspect((x1 - x0, y1 - y0, z1 - z0))
    ax.view_init(elev, azim)
    ax.set_axis_off()
    ax.set_title(title, fontsize=13)


def save(name, items, elev, azim, title, lim, out):
    fig = plt.figure(figsize=(9, 6.5), dpi=120)
    view(fig.add_subplot(projection="3d"), items, elev, azim, title, lim)
    fig.subplots_adjust(0, 0, 1, 0.95)
    fig.savefig(os.path.join(out, name))
    plt.close(fig)


def main():
    out = sys.argv[1] if len(sys.argv) > 1 else os.path.join(HERE, "images")
    os.makedirs(out, exist_ok=True)
    base, lid, _ = case.build()
    BASE, LID = "#4a7fc1", "#e0a050"
    lift = 25.0
    lim = ((-20, 120), (-90, 10), (-2, 30))
    lim_x = ((-20, 120), (-90, 10), (-2, 30 + lift))
    pcb = board_parts()
    save("case-assembled.png", [(base, BASE), (lid, LID)], 28, -62, "Assembled", lim, out)
    save("case-open.png", [(base, BASE)] + pcb, 40, -62, "Base with the PCB (parts simplified)", lim, out)
    save("case-exploded.png", [(base, BASE)] + pcb + [(Pos(0, 0, lift) * lid, LID)], 22, -62,
         "Exploded: lid, PCB, base", lim_x, out)
    flipped = lid.rotate(Axis.X, 180)          # as printed: flat top down, sleeves up
    bb = flipped.bounding_box()
    flipped = Pos(0, -bb.min.Y - 80, -bb.min.Z) * flipped
    save("case-lid-underside.png", [(flipped, LID)], 40, -62, "Lid underside (print orientation)",
         ((-20, 120), (-90, 10), (-2, 30)), out)
    print("images in", out)


if __name__ == "__main__":
    main()
