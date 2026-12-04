"""Relay module R1 — enclosure (base + lid) for FDM, exported as one 3MF for OrcaSlicer.

Frame = the PCB top view (mm): x right, y up, board corner at (0, 0); z up from the
bottom of the base. Lid is exported already flipped (top face on the bed).

Run:  python tools/make_case.py      (from hardware/relay-module)
"""
import math
import os
import sys

import numpy as np
import trimesh
from manifold3d import Manifold, CrossSection, FillRule, JoinType, set_circular_segments

sys.path.insert(0, os.path.dirname(__file__))
import make_pcb as pcb                      # noqa: E402  (board size, holes, part positions)
from textgeom import text_poly, place       # noqa: E402

set_circular_segments(96)
OUT = os.path.join(pcb.ROOT, 'case')
W, H = pcb.W, pcb.H

# ---------------------------------------------------------------- dimensions
CL = 0.6            # board edge to inner wall
WALL = 2.2
R_OUT = 5.0         # outer corner radius (plan view)
FLOOR = 2.0
STANDOFF_TOP = 9.0  # PCB bottom: room for SuperMini + USB-C (~4.5) and trimmed leads
PCB_T = 1.6
PCB_TOP = STANDOFF_TOP + PCB_T
INNER_TOP = PCB_TOP + 16.8          # HLK-PM01 15 mm, relay 15.6 mm + air
LID_T = 2.2
TOTAL = INNER_TOP + LID_T

INSERT_D = 4.0      # hole for M3 x L4 x OD4.2 heat-set insert
INSERT_DEPTH = 5.5
SCREW_D = 3.4
HEAD_D = 6.2        # M3 head 5.5 + play
HEAD_SEAT = 25.0    # M3x20: tip at 5.0, fully through the 4 mm insert
LIP_GAP = 0.25
LIP_W = 1.6
LIP_H = 2.5
FONT = pcb.FONT
FONT_L = pcb.FONT_L
DEBOSS = 0.6

X0, Y0, X1, Y1 = -CL, -CL, W + CL, H + CL                 # cavity
OX0, OY0, OX1, OY1 = X0 - WALL, Y0 - WALL, X1 + WALL, Y1 + WALL


# ---------------------------------------------------------------- helpers
def rrect(x0, y0, x1, y1, r):
    r = min(r, (x1 - x0) / 2 - 0.01, (y1 - y0) / 2 - 0.01)
    sq = CrossSection.square((x1 - x0 - 2 * r, y1 - y0 - 2 * r)).translate((x0 + r, y0 + r))
    return sq.offset(r, JoinType.Round, circular_segments=64)


def prism(cs, z0, z1):
    return cs.extrude(z1 - z0).translate((0, 0, z0))


def filleted_block(x0, y0, x1, y1, r_plan, z0, z1, r_bot=0.0, r_top=0.0, steps=8):
    """Rounded-rectangle block with rounded bottom/top edges (hull of slices)."""
    parts = []
    for i in range(steps + 1):
        t = i / steps * math.pi / 2
        if r_bot:
            inset = r_bot * (1 - math.sin(t))
            z = z0 + r_bot * (1 - math.cos(t))
            parts.append(prism(rrect(x0 + inset, y0 + inset, x1 - inset, y1 - inset, r_plan - inset), z, z + 0.01))
        if r_top:
            inset = r_top * (1 - math.sin(t))
            z = z1 - r_top * (1 - math.cos(t))
            parts.append(prism(rrect(x0 + inset, y0 + inset, x1 - inset, y1 - inset, r_plan - inset), z - 0.01, z))
    parts.append(prism(rrect(x0, y0, x1, y1, r_plan), z0 + r_bot, z1 - r_top))
    return Manifold.batch_hull(parts)


def cyl(x, y, r, z0, z1):
    return Manifold.cylinder(z1 - z0, r).translate((x, y, z0))


def cone(x, y, r0, r1, z0, z1):
    return Manifold.cylinder(z1 - z0, r0, r1).translate((x, y, z0))


def shapely_to_cs(g):
    rings = []
    for p in (g.geoms if hasattr(g, 'geoms') else [g]):
        if p.geom_type != 'Polygon' or p.is_empty:
            continue
        for ring in [p.exterior, *p.interiors]:
            rings.append([list(c) for c in list(ring.coords)[:-1]])
    return CrossSection(rings, FillRule.EvenOdd)


def wall_window(axis, pos, c1, c2, w1, w2, r):
    """Rounded window through a wall. axis 'x': wall normal x, window in (y, z) plane."""
    cs = rrect(c1 - w1 / 2, c2 - w2 / 2, c1 + w1 / 2, c2 + w2 / 2, r)
    m = cs.extrude(10).translate((0, 0, -5))          # in (u, v, n)
    if axis == 'x':      # u=y, v=z, n=x
        m = m.transform(np.array([[0, 0, 1, pos], [1, 0, 0, 0], [0, 1, 0, 0]], dtype=float))
    else:                # u=x, v=z, n=y
        m = m.transform(np.array([[1, 0, 0, 0], [0, 0, 1, pos], [0, 1, 0, 0]], dtype=float))
    return m


# ---------------------------------------------------------------- base
def make_base():
    body = filleted_block(OX0, OY0, OX1, OY1, R_OUT, 0, INNER_TOP, r_bot=1.6)
    cavity = prism(rrect(X0, Y0, X1, Y1, R_OUT - WALL), FLOOR, INNER_TOP + 1)
    base = body - cavity

    # PCB standoffs with heat-set inserts
    for x, y in pcb.HOLES:
        base = base + cyl(x, y, 3.6, FLOOR - 0.1, STANDOFF_TOP)
        base = base - cyl(x, y, INSERT_D / 2, STANDOFF_TOP - INSERT_DEPTH, STANDOFF_TOP + 1)
        base = base - cone(x, y, INSERT_D / 2 + 0.4, INSERT_D / 2, STANDOFF_TOP - 0.4, STANDOFF_TOP + 0.01)
        base = base - cyl(x, y, 1.5, FLOOR + 0.6, STANDOFF_TOP)

    # countersunk holes for wood screws (wall / junction box mount), heads flush
    for x, y in MOUNT_SCREWS:
        base = base + cyl(x, y, 6.0, FLOOR - 0.1, FLOOR + 1.6)
        base = base - cyl(x, y, 2.2, -1, FLOOR + 3)
        base = base - cone(x, y, 2.2, 4.6, FLOOR + 1.6 - 2.4, FLOOR + 1.6 + 0.01)

    # USB-C: the receptacle on the upside-down SuperMini sits under the PCB
    usb_z = STANDOFF_TOP - 1.0 - 1.65
    base = base - wall_window('y', OY0 + WALL / 2, pcb.USB['x'], usb_z, 12.8, 7.4, 2.4)

    # wires into J1 (IN) and J2 (OUT): one slot per terminal
    for ref in ('J1', 'J2'):
        r = pcb.BODIES[ref]['rect']
        yc = (r[1] + r[3]) / 2
        base = base - wall_window('x', OX0 + WALL / 2, yc, PCB_TOP + 4.0, 10.6, 6.6, 2.2)

    # underside: Apple-style small print (reads correctly from below -> mirrored)
    lines = [('Designed by Lebedev Prod.', FONT, 2.6, 0.02),
             ('Assembled by hand.', FONT_L, 2.2, 0.02),
             ('Smart Relay R1  ·  230V~ 50Hz  ·  5A max', FONT_L, 1.7, 0.03)]
    ys = [H / 2 + 4.0, H / 2 - 0.4, H / 2 - 6.0]
    for (s, f, cap, tr), y in zip(lines, ys):
        g = place(text_poly(s, f, cap, tr), W / 2, y, 'c', mirror=True)
        base = base - prism(shapely_to_cs(g), -0.1, DEBOSS)
    return base


MOUNT_SCREWS = [(17.0, 22.5), (47.0, 36.5)]


# ---------------------------------------------------------------- lid
def make_lid():
    lid = filleted_block(OX0, OY0, OX1, OY1, R_OUT, INNER_TOP, TOTAL, r_top=2.0)
    g = LIP_GAP
    lip = prism(rrect(X0 + g, Y0 + g, X1 - g, Y1 - g, R_OUT - WALL - g), INNER_TOP - LIP_H, INNER_TOP + 0.01) - \
        prism(rrect(X0 + g + LIP_W, Y0 + g + LIP_W, X1 - g - LIP_W, Y1 - g - LIP_W,
                    max(0.5, R_OUT - WALL - g - LIP_W)), INNER_TOP - LIP_H - 1, INNER_TOP + 1)
    lid = lid + lip
    # screw posts press the PCB onto the standoffs; heads sink into the lid
    inside = prism(rrect(X0 + g, Y0 + g, X1 - g, Y1 - g, R_OUT - WALL - g), PCB_TOP - 1, INNER_TOP + 0.1)
    for x, y in pcb.HOLES:
        post = cyl(x, y, 3.0, PCB_TOP, INNER_TOP + 0.1) + cyl(x, y, 4.6, HEAD_SEAT - 1.5, INNER_TOP + 0.1) +             cone(x, y, 3.0, 4.6, HEAD_SEAT - 3.0, HEAD_SEAT - 1.5)
        lid = lid + (post ^ inside)
        lid = lid - cyl(x, y, SCREW_D / 2, PCB_TOP - 1, TOTAL + 1)
        lid = lid - cyl(x, y, HEAD_D / 2, HEAD_SEAT, TOTAL + 1)

    # top face graphics (debossed)
    marks = [
        place(text_poly('Lebedev', FONT, 6.2, 0.0), W / 2 - 3, H / 2 + 0.5, 'c'),
        place(text_poly('PROD.', FONT_L, 2.0, 0.6), W / 2 - 3, H / 2 - 4.6, 'c'),
        place(text_poly('IN', FONT, 2.0, 0.12), 2.0, 37.0, 'l'),
        place(text_poly('OUT', FONT, 2.0, 0.12), 2.0, 12.0, 'l'),
        place(text_poly('←', FONT, 2.4), 2.2, 40.6, 'l'),
        place(text_poly('←', FONT, 2.4), 2.2, 15.6, 'l'),
        place(text_poly('USB-C', FONT, 1.7, 0.1), pcb.USB['x'], 1.2, 'c'),
        place(text_poly('230V~', FONT_L, 1.7, 0.08), W - 0.5, H - 1.6, 'r'),
    ]
    for g in marks:
        lid = lid - prism(shapely_to_cs(g), TOTAL - DEBOSS, TOTAL + 1)
    return lid


# ---------------------------------------------------------------- export
def to_trimesh(m):
    mesh = m.to_mesh()
    return trimesh.Trimesh(vertices=np.asarray(mesh.vert_properties)[:, :3],
                           faces=np.asarray(mesh.tri_verts), process=True)


def write_3mf(path, parts):
    """Plain 3MF core spec (millimetres): one object per part, all on one plate."""
    import zipfile
    from xml.sax.saxutils import quoteattr
    nl = '\n'
    objs, items = [], []
    for i, (name, m) in enumerate(parts, start=1):
        v = nl.join(f'<vertex x="{a:.4f}" y="{b:.4f}" z="{c:.4f}"/>' for a, b, c in m.vertices)
        t = nl.join(f'<triangle v1="{a}" v2="{b}" v3="{c}"/>' for a, b, c in m.faces)
        objs.append(f'<object id="{i}" name={quoteattr(name)} type="model"><mesh>'
                    f'<vertices>{nl}{v}{nl}</vertices><triangles>{nl}{t}{nl}</triangles>'
                    f'</mesh></object>')
        items.append(f'<item objectid="{i}"/>')
    model = nl.join([
        '<?xml version="1.0" encoding="UTF-8"?>',
        '<model unit="millimeter" xml:lang="en-US" '
        'xmlns="http://schemas.microsoft.com/3dmanufacturing/core/2015/02">',
        '<metadata name="Title">Lebedev Prod. Smart Relay R1 case</metadata>',
        '<resources>', *objs, '</resources>',
        '<build>', *items, '</build>',
        '</model>', ''])
    ctypes = ('<?xml version="1.0" encoding="UTF-8"?>'
              '<Types xmlns="http://schemas.openxmlformats.org/package/2006/content-types">'
              '<Default Extension="rels" '
              'ContentType="application/vnd.openxmlformats-package.relationships+xml"/>'
              '<Default Extension="model" '
              'ContentType="application/vnd.ms-package.3dmanufacturing-3dmodel+xml"/>'
              '</Types>')
    rels = ('<?xml version="1.0" encoding="UTF-8"?>'
            '<Relationships xmlns="http://schemas.openxmlformats.org/package/2006/relationships">'
            '<Relationship Target="/3D/3dmodel.model" Id="rel0" '
            'Type="http://schemas.microsoft.com/3dmanufacturing/2013/01/3dmodel"/>'
            '</Relationships>')
    with zipfile.ZipFile(path, 'w', zipfile.ZIP_DEFLATED) as z:
        z.writestr('[Content_Types].xml', ctypes)
        z.writestr('_rels/.rels', rels)
        z.writestr('3D/3dmodel.model', model)


def check_fit(base, lid):
    """Cheap sanity checks on the assembled pair."""
    msgs = []
    inter = (base ^ lid).volume()
    msgs.append(f'base/lid overlap volume: {inter:.2f} mm3 (should be ~0)')
    for ref, b in pcb.BODIES.items():
        x0, y0, x1, y1 = b['rect']
        h = b['h']
        if h > 0:
            part = Manifold.cube((x1 - x0, y1 - y0, h)).translate((x0, y0, PCB_TOP + 0.01))
        else:
            part = Manifold.cube((x1 - x0, y1 - y0, -h)).translate((x0, y0, STANDOFF_TOP + h - 0.01))
        hit = (part ^ (base + lid)).volume()
        msgs.append(f'{ref:4s} body vs case: {hit:.2f} mm3')
    return msgs


def main():
    os.makedirs(OUT, exist_ok=True)
    base = make_base()
    lid = make_lid()
    for line in check_fit(base, lid):
        print(line)
    # print orientation: lid upside down, next to the base
    lid_print = lid.rotate((180, 0, 0)).translate((0, 0, TOTAL))
    bb = lid_print.bounding_box()
    lid_print = lid_print.translate((OX1 - bb[0] + 8, OY0 - bb[1] + (OY1 - OY0) - (bb[4] - bb[1]) + 0, -bb[2]))
    tb, tl = to_trimesh(base), to_trimesh(lid_print)
    tb.export(os.path.join(OUT, 'relay-r1-base.stl'))
    tl.export(os.path.join(OUT, 'relay-r1-lid.stl'))
    write_3mf(os.path.join(OUT, 'relay-r1-case.3mf'), [('R1 base', tb), ('R1 lid', tl)])
    print(f'outer {OX1 - OX0:.1f} x {OY1 - OY0:.1f} x {TOTAL:.1f} mm; '
          f'base watertight={tb.is_watertight} lid watertight={tl.is_watertight}')


if __name__ == '__main__':
    main()
