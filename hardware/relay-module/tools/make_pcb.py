"""Relay module R1 — single-sided PCB for laser paint ablation (LaserGRBL).

All coordinates are TOP view (component side), mm, origin bottom-left, y up.
Copper is on the BOTTOM. Outputs are rendered as seen looking AT the copper
(mirrored), which is how the blank lies under the laser: no mirroring in LaserGRBL.

Run:  python tools/make_pcb.py      (from hardware/relay-module)
"""
import math
import os
import sys
from collections import defaultdict

from shapely.geometry import Point, LineString, box
from shapely.ops import unary_union
from PIL import Image, ImageDraw, ImageChops

sys.path.insert(0, os.path.dirname(__file__))
from textgeom import text_poly, place  # noqa: E402

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.dirname(HERE)
OUT = os.path.join(ROOT, 'pcb')

FONT = 'C:/Windows/Fonts/seguisb.ttf'      # Segoe UI Semibold
FONT_L = 'C:/Windows/Fonts/segoeuisl.ttf'  # Segoe UI Semilight (logo)

# ---------------------------------------------------------------- board
W, H = 62.0, 47.0
HOLES = [(3.5, 3.5), (3.0, 25.5), (56.5, 31.5), (56.5, 42.0)]   # M3
HOLE_D = 3.2
SLOT = dict(x=24.5, y0=19.0, y1=H, w=1.6)                       # HV/LV saw cut

# component bodies (top side unless noted) for drawings and the enclosure
BODIES = {
    'K1':  dict(rect=(9.6, 1.7, 29.4, 17.3), h=15.6, label='Реле SRD-05VDC'),
    'PS1': dict(rect=(10.54, 25.0, 44.54, 45.0), h=15.2, label='HLK-PM01'),
    'J1':  dict(rect=(0.6, 32.4, 8.2, 43.5), h=10.5, label='IN 230V'),
    'J2':  dict(rect=(0.6, 7.4, 8.2, 18.5), h=10.5, label='OUT'),
    'U1':  dict(rect=(38.0, 0.3, 56.0, 22.82), h=-4.6, label='ESP32-C3 SuperMini (низ)'),
}
USB = dict(x=47.0, y=0.3, w=9.2, protrude=1.2)   # USB-C centre x, module edge y

HV = {'L', 'N', 'LP', 'LF', 'NC'}

pads = []      # dict(net, geom, drill, ref)
traces = []    # (net, LineString-buffered geom)
labels = []    # (geom, kind)  kind: 'etch' (cut from pour) / 'copper' (island)
refpts = {}    # ref -> (x, y, text) for assembly drawing


def tht(ref, net, x, y, d, drill):
    pads.append(dict(net=net, geom=Point(x, y).buffer(d / 2, 48), drill=drill, ref=ref, xy=(x, y)))


def smd(ref, net, cx, cy, w, h):
    r = min(w, h) * 0.25
    g = box(cx - w / 2 + r, cy - h / 2 + r, cx + w / 2 - r, cy + h / 2 - r).buffer(r, 8)
    pads.append(dict(net=net, geom=g, drill=None, ref=ref, xy=(cx, cy)))


def trace(net, pts, w):
    traces.append((net, LineString(pts).buffer(w / 2, 16)))


def two_pin(ref, kind, cx, cy, orient, net_a, net_b):
    """2-pin SMD on the bottom. net_a at the left/bottom (top view), net_b at right/top."""
    dims = {'0603': (0.85, 1.0, 1.0), '0805': (1.05, 1.2, 1.4),
            'SMA': (2.15, 2.4, 1.8), '2410': (2.6, 2.8, 2.0)}
    off, pw, ph = dims[kind]
    if orient == 'h':
        smd(ref, net_a, cx - off, cy, pw, ph)
        smd(ref, net_b, cx + off, cy, pw, ph)
    else:
        smd(ref, net_a, cx, cy - off, ph, pw)
        smd(ref, net_b, cx, cy + off, ph, pw)
    refpts[ref] = (cx, cy, orient, kind)


def sot23(ref, cx, cy, rot_cv, g, s, d):
    """SOT-23 on the bottom. rot_cv: rotation (deg CCW) as seen from the copper side,
    0 = pin3 (drain) up. Pin1 G, pin2 S, pin3 D (Si2302)."""
    local = {g: (-0.95, -1.1), s: (0.95, -1.1), d: (0.0, 1.1)}
    a = math.radians(rot_cv)
    for net, (x, y) in local.items():
        xr = x * math.cos(a) - y * math.sin(a)
        yr = x * math.sin(a) + y * math.cos(a)
        ww, hh = (1.0, 1.3) if abs(math.sin(a)) < 0.5 else (1.3, 1.0)
        smd(ref, net, cx - xr, cy + yr, ww, hh)          # mirror: bottom side
    refpts[ref] = (cx, cy, rot_cv, 'SOT23')


# ---------------------------------------------------------------- HV part
# J1 = IN (L, N), J2 = OUT (N, L'), KF301-2P 5.08, wire entry to the left edge
tht('J1', 'L', 4.5, 40.5, 3.0, 1.3)
tht('J1', 'N', 4.5, 35.42, 3.0, 1.3)
tht('J2', 'N', 4.5, 15.5, 3.0, 1.3)
tht('J2', 'LP', 4.5, 10.42, 3.0, 1.3)
# K1 SRD-05VDC-SL-C, COM end to the right
tht('K1', 'L', 28.0, 9.5, 3.0, 1.3)          # COM
tht('K1', 'LP', 13.85, 15.55, 3.0, 1.3)      # NO
tht('K1', 'NC', 13.8, 3.5, 3.0, 1.3)         # NC (unused)
tht('K1', 'P5V', 26.05, 15.55, 2.5, 1.0)     # coil
tht('K1', 'COILN', 26.05, 3.55, 2.5, 1.0)    # coil
# PS1 HLK-PM01, AC end to the left
tht('PS1', 'LF', 13.0, 37.5, 2.4, 1.0)
tht('PS1', 'N', 13.0, 32.5, 2.4, 1.0)
tht('PS1', 'GND', 42.08, 42.5, 2.4, 1.0)     # -Vo
tht('PS1', 'P5V', 42.08, 27.5, 2.4, 1.0)     # +Vo
# F1 fuse 2410 SMD (T 0.5A 250V) or a wire link
two_pin('F1', '2410', 16.5, 39.5, 'v', 'LF', 'L')

trace('L', [(4.5, 40.5), (6.5, 43.8), (20.5, 43.8), (20.5, 18.5)], 2.5)
trace('L', [(20.5, 18.5), (20.5, 9.5), (28.0, 9.5)], 2.0)
trace('L', [(16.5, 42.1), (16.5, 43.8)], 2.0)
trace('LF', [(16.5, 36.9), (14.5, 37.5), (13.0, 37.5)], 1.5)
trace('N', [(4.5, 35.42), (8.5, 32.5), (8.5, 17.5), (6.5, 15.5), (4.5, 15.5)], 2.5)
trace('N', [(8.5, 32.5), (13.0, 32.5)], 1.5)
trace('LP', [(13.85, 15.55), (11.5, 12.2), (9.5, 10.42), (4.5, 10.42)], 2.5)

# ---------------------------------------------------------------- LV part
# U1 ESP32-C3 SuperMini soldered flat on the copper, USB-C at the bottom edge.
U1 = dict(x0=38.0, y0=0.3, x1=56.0, y1=22.82)
COL_R = U1['x0'] + 1.38 + 15.24        # 5V/GND/3V3/IO4..IO0 column (top view: right)
COL_L = U1['x0'] + 1.38
PIN_Y = [U1['y0'] + 1.4 + 2.54 * k for k in range(8)]
right_nets = ['P5V', 'GND', 'U3V3', 'U4', 'U3', 'U2', 'IO1', 'U0']
left_nets = ['U5', 'U6', 'U7', 'U8', 'U9', 'U10', 'U20', 'U21']
for k, y in enumerate(PIN_Y):
    # right column: pad runs 0.6 past the module edge so the iron can reach it
    pads.append(dict(net=right_nets[k], drill=None, ref='U1', xy=(COL_R, y),
                     geom=box(COL_R - 0.9, y - 0.8, U1['x1'] + 0.62, y + 0.8).buffer(0.15)))
    pads.append(dict(net=left_nets[k], drill=None, ref='U1', xy=(COL_L, y),
                     geom=box(U1['x0'] + 0.3, y - 0.8, COL_L + 0.9, y + 0.8).buffer(0.15)))

# 5V: module -> right edge -> top edge -> down to the coil; HLK +Vo as a stub
trace('P5V', [(U1['x1'] + 0.5, PIN_Y[0]), (60.6, PIN_Y[0]), (60.6, 46.0), (28.5, 46.0),
              (28.5, 19.5), (26.05, 15.55)], 1.0)
trace('P5V', [(42.08, 27.5), (60.6, 27.5)], 1.0)
two_pin('C1', '0805', 46.0, 29.25, 'v', 'P5V', 'GND')
two_pin('C2', '0805', 50.0, 29.25, 'v', 'P5V', 'GND')
trace('P5V', [(46.0, 27.5), (46.0, 28.2)], 1.0)
trace('P5V', [(50.0, 27.5), (50.0, 28.2)], 1.0)

# GND: module pin -> strip along the right edge (pour does the rest)
trace('GND', [(U1['x1'] + 0.5, PIN_Y[1]), (59.0, PIN_Y[1])], 1.0)

# coil low side: Q1 Si2302, D1 SS16 flyback, R1 100R gate, R2 10k pull-down
D1Y = 26.6
two_pin('D1', 'SMA', 31.9, D1Y, 'h', 'P5V', 'COILN')     # cathode (left) to +5V
trace('P5V', [(28.5, D1Y), (29.75, D1Y)], 1.0)
trace('COILN', [(34.05, D1Y), (36.2, D1Y)], 0.8)
trace('COILN', [(36.2, 28.6), (36.2, 1.2), (27.5, 1.2), (26.05, 3.55)], 0.8)
sot23('Q1', 34.0, 32.2, 180, g='G1', s='GND', d='COILN')
trace('COILN', [(34.0, 31.1), (34.0, 28.6), (36.2, 28.6)], 0.8)

# IO1: module -> along the module top -> JP1 wire link over COILN -> under D1 -> R1
JA, JB = (39.1, 24.2), (34.0, 23.6)
tht('JP1', 'IO1', *JA, 1.8, 0.8)
tht('JP1', 'IO1', *JB, 1.8, 0.8)
trace('IO1', [(U1['x1'] + 0.5, PIN_Y[6]), (57.55, PIN_Y[6]), (57.55, 24.2), JA], 0.5)
trace('IO1', [JB, (31.9, 24.4), (31.9, 29.1)], 0.45)
two_pin('R1', '0603', 31.9, 30.0, 'v', 'IO1', 'G1')
trace('G1', [(31.9, 30.85), (31.9, 33.3), (33.05, 33.3)], 0.45)
two_pin('R2', '0603', 31.0, 35.2, 'h', 'G1', 'GND')
trace('G1', [(30.15, 35.2), (30.15, 34.2), (31.9, 33.3)], 0.45)


# ---------------------------------------------------------------- geometry
def net_copper(include_pour=None):
    d = defaultdict(list)
    for p in pads:
        d[p['net']].append(p['geom'])
    for n, g in traces:
        d[n].append(g)
    out = {n: unary_union(gs) for n, gs in d.items()}
    if include_pour is not None:
        out['GND'] = unary_union([out['GND'], include_pour])
    return out


board = box(0, 0, W, H)
slot_poly = box(SLOT['x'] - SLOT['w'] / 2, SLOT['y0'], SLOT['x'] + SLOT['w'] / 2, SLOT['y1'] + 1)
hole_polys = [Point(x, y).buffer(HOLE_D / 2, 32) for x, y in HOLES]


def build_pour(cu):
    hv = unary_union([g for n, g in cu.items() if n in HV])
    area = board.buffer(-0.6)
    area = area.difference(hv.buffer(6.0))
    area = area.difference(slot_poly.buffer(1.0))
    for hp in hole_polys:
        area = area.difference(hp.buffer(1.2))
    # nothing under the module except its pads; keep the antenna end clean
    area = area.difference(box(U1['x0'] - 0.3, U1['y0'] - 1, U1['x1'] + 0.3, U1['y1'] + 0.3))
    for n, g in cu.items():
        if n != 'GND':
            area = area.difference(g.buffer(0.5))
    area = area.buffer(-0.3).buffer(0.3)     # no slivers thinner than 0.6 mm
    # keep only pour islands that touch a GND pad / trace
    gnd = cu['GND']
    polys = list(area.geoms) if hasattr(area, 'geoms') else [area]
    keep = [p for p in polys if p.buffer(0.01).intersects(gnd) and p.area > 0.5]
    return unary_union(keep)


def drills():
    return [(p['xy'], p['drill']) for p in pads if p['drill']]


def drc(cu):
    probs = []
    nets = list(cu)
    # relay-internal / module-internal spacing is the part's own geometry
    allowed = {frozenset(('L', 'P5V')): 3.2, frozenset(('L', 'COILN')): 3.4,
               frozenset(('LF', 'N')): 2.3, frozenset(('L', 'N')): 1.9,
               frozenset(('LP', 'N')): 1.9, frozenset(('L', 'LF')): 1.6}
    for i, a in enumerate(nets):
        for b in nets[i + 1:]:
            d = cu[a].distance(cu[b])
            hva, hvb = a in HV, b in HV
            if hva and hvb:
                need = 2.5
                if {a, b} in ({'L', 'NC'},):
                    continue
            elif hva or hvb:
                need = 6.0
            else:
                need = 0.4
            need = min(need, allowed.get(frozenset((a, b)), need))
            if d < need - 1e-6:
                probs.append(f'{a:6s} - {b:6s}: {d:.2f} mm < {need}')
    for n, g in cu.items():
        parts = list(g.geoms) if hasattr(g, 'geoms') else [g]
        if n.startswith('U') or n in ('NC', 'IO1'):
            continue
        # every pad of the net must sit on the same copper piece (letter counters
        # etched into the pour are allowed to float)
        owners = {i for p in pads if p['net'] == n
                  for i, part in enumerate(parts) if part.intersects(p['geom'])}
        if len(owners) > 1:
            probs.append(f'{n} pads are on {len(owners)} separate copper pieces')
    io = cu['IO1']
    if hasattr(io, 'geoms') and len(io.geoms) != 2:
        probs.append(f'IO1 should be exactly 2 pieces (JP1 joins them), got {len(io.geoms)}')
    for n, g in cu.items():
        if g.distance(board.exterior) < 0.5:
            probs.append(f'{n} too close to the board edge')
        if g.intersects(slot_poly):
            probs.append(f'{n} crosses the saw slot')
        for hp in hole_polys:
            lim = 2.5 if n in HV else 0.8
            if g.distance(hp) < lim:
                probs.append(f'{n} too close to a mounting hole ({g.distance(hp):.2f})')
    return probs


# ---------------------------------------------------------------- text
def add_labels(pour):
    """Returns (pour_with_text_etched, copper_text_islands, etched_text)."""
    M = dict(mirror=True)   # every label must read correctly from the copper side
    etch = [
        # logo block, etched out of the ground pour
        place(text_poly('Lebedev', FONT, 2.9, 0.01), 45.6, 36.9, 'c', **M),
        place(text_poly('PROD.', FONT_L, 1.3, 0.55), 45.6, 34.75, 'c', **M),
        place(text_poly('Smart Relay R1', FONT, 0.95, 0.06), 45.6, 33.0, 'c', **M),
        # saw-cut call-out right next to the slot
        place(text_poly('ПРОПИЛ →', FONT, 1.15, 0.04), 33.6, 43.2, 'c', **M),
        place(text_poly('ТБ: 230 В', FONT, 1.0, 0.04), 33.6, 41.3, 'c', **M),
        # reference designators
        place(text_poly('C1', FONT, 0.9), 46.0, 31.35, 'c', **M),
        place(text_poly('C2', FONT, 0.9), 50.0, 31.35, 'c', **M),
        place(text_poly('Q1', FONT, 0.9), 36.6, 33.9, 'c', **M),
        place(text_poly('R2', FONT, 0.9), 33.2, 35.3, 'c', **M),
    ]
    etch_u = unary_union(etch)
    pour2 = pour.difference(etch_u.buffer(0.08))
    # copper islands in the empty HV gap between N and L (>= 3 mm from both)
    islands = [place(text_poly('230V~', FONT, 1.7, 0.05), 15.45, 23.9, 'c', rot=90, **M)]
    return pour2, unary_union(islands), etch_u


def slot_dashes():
    x = SLOT['x']
    ds = []
    y = SLOT['y0'] + 0.3
    while y < H - 0.6:
        ds.append(box(x - 0.25, y, x + 0.25, min(y + 1.2, H - 0.6)))
        y += 2.0
    return unary_union(ds)


# ---------------------------------------------------------------- render
DPI = 1270            # 0.02 mm per pixel
MARGIN = 3.0


def to_px(x, y, mirror=True):
    s = DPI / 25.4
    xx = (W - x) if mirror else x
    return ((xx + MARGIN) * s, (H - y + MARGIN) * s)


def draw_geom(im, g, mirror=True):
    """OR one geometry into the image (white = copper). Holes stay local to it."""
    polys = list(g.geoms) if hasattr(g, 'geoms') else [g]
    for p in polys:
        if p.is_empty or p.geom_type != 'Polygon':
            continue
        ext = [to_px(x, y, mirror) for x, y in p.exterior.coords]
        xs = [q[0] for q in ext]
        ys = [q[1] for q in ext]
        x0, y0 = int(min(xs)) - 1, int(min(ys)) - 1
        x1, y1 = int(max(xs)) + 2, int(max(ys)) + 2
        layer = Image.new('L', (x1 - x0, y1 - y0), 0)
        dr = ImageDraw.Draw(layer)
        dr.polygon([(a - x0, b - y0) for a, b in ext], fill=255)
        for r in p.interiors:
            dr.polygon([(a - x0, b - y0) for a, b in (to_px(x, y, mirror) for x, y in r.coords)], fill=0)
        region = im.crop((x0, y0, x1, y1))
        im.paste(ImageChops.lighter(region, layer), (x0, y0))


def render_laser(copper, path, mirror=True):
    s = DPI / 25.4
    size = (int((W + 2 * MARGIN) * s), int((H + 2 * MARGIN) * s))
    im = Image.new('L', size, 0)            # black = burn (paint removed -> copper etched)
    draw_geom(im, copper, mirror)           # white = copper stays under paint
    dr = ImageDraw.Draw(im)
    for (x, y), d in drills():              # drill centring dot in every THT pad
        cx, cy = to_px(x, y, mirror)
        r = 0.35 * s
        dr.ellipse([cx - r, cy - r, cx + r, cy + r], fill=0)
    for (x, y) in [(0, 0), (W, 0), (0, H), (W, H)]:   # crop marks outside the board
        sx = -1 if x == 0 else 1
        sy = -1 if y == 0 else 1
        for (ax, ay, bx, by) in [(0.6, 0.6, 2.8, 0.95), (0.6, 0.6, 0.95, 2.8)]:
            xa, xb = sorted((x + sx * ax, x + sx * bx))
            ya, yb = sorted((y + sy * ay, y + sy * by))
            draw_geom(im, box(xa, ya, xb, yb), mirror)
    im.save(path, dpi=(DPI, DPI))
    return im


def svg_path(g, mirror=True):
    out = []
    polys = list(g.geoms) if hasattr(g, 'geoms') else [g]
    for p in polys:
        if p.geom_type != 'Polygon':
            continue
        for ring in [p.exterior, *p.interiors]:
            pts = [((W - x if mirror else x) + MARGIN, H - y + MARGIN) for x, y in ring.coords]
            out.append('M' + ' L'.join(f'{a:.3f},{b:.3f}' for a, b in pts) + ' Z')
    return ' '.join(out)


def write_svg(copper, path):
    """Vector copy: black = burn. Board + margin rectangle minus copper, evenodd."""
    frame = box(-MARGIN, -MARGIN, W + MARGIN, H + MARGIN)
    burn = frame.difference(copper)
    for (x, y), d in drills():
        burn = burn.union(Point(x, y).buffer(0.35, 16))
    w, h = W + 2 * MARGIN, H + 2 * MARGIN
    with open(path, 'w', encoding='utf8') as f:
        f.write(f'<svg xmlns="http://www.w3.org/2000/svg" width="{w}mm" height="{h}mm" '
                f'viewBox="0 0 {w} {h}">\n<rect width="{w}" height="{h}" fill="white"/>\n'
                f'<path fill="black" fill-rule="evenodd" d="{svg_path(burn)}"/>\n</svg>\n')


def build():
    cu = net_copper()
    pour = build_pour(cu)
    pour_t, islands, etch = add_labels(pour)
    final = net_copper(pour_t)
    final = {n: g for n, g in final.items()}
    return final, islands, etch


def main():
    final, islands, etch = build()
    probs = drc(final)
    hv = unary_union([g for n, g in final.items() if n in HV])
    lv = unary_union([g for n, g in final.items() if n not in HV])
    for n in ('L', 'N', 'LP', 'LF'):
        if islands.distance(final[n]) < 3.0:
            probs.append(f'HV text island too close to {n}')
    copper = unary_union(list(final.values()) + [islands, slot_dashes()])
    os.makedirs(OUT, exist_ok=True)
    render_laser(copper, os.path.join(OUT, 'relay-r1-copper-laser.png'))
    write_svg(copper, os.path.join(OUT, 'relay-r1-copper-laser.svg'))
    print('\n'.join(probs) if probs else 'DRC clean')
    print(f'HV-LV min copper gap: {hv.distance(lv):.2f} mm')
    print(f'board {W} x {H} mm, image {(W + 2 * MARGIN):.1f} x {(H + 2 * MARGIN):.1f} mm')
    return final, copper




# ---------------------------------------------------------------- assembly drawings
def render_assembly(final, path_top, path_bot):
    from PIL import ImageFont
    S = 22.0                     # px per mm
    m = 6.0
    fnt = ImageFont.truetype(FONT, 22)
    fnt_s = ImageFont.truetype(FONT, 17)
    fnt_t = ImageFont.truetype(FONT, 30)

    def P(x, y, mirror):
        return (((W - x) if mirror else x) + m) * S, (H - y + m + 3) * S

    def poly(dr, g, mirror, fill, outline=None):
        for p in (g.geoms if hasattr(g, 'geoms') else [g]):
            if p.geom_type == 'Polygon':
                dr.polygon([P(x, y, mirror) for x, y in p.exterior.coords], fill=fill, outline=outline)

    def rect(dr, r, mirror, **kw):
        (x0, y0), (x1, y1) = P(r[0], r[1], mirror), P(r[2], r[3], mirror)
        dr.rounded_rectangle([min(x0, x1), min(y0, y1), max(x0, x1), max(y0, y1)], radius=6, **kw)

    def text(dr, x, y, s, mirror, f=fnt, fill=(20, 20, 20)):
        X, Y = P(x, y, mirror)
        dr.text((X, Y), s, font=f, fill=fill, anchor='mm')

    size = (int((W + 2 * m) * S), int((H + 2 * m + 6) * S))
    for mirror, path in ((False, path_top), (True, path_bot)):
        im = Image.new('RGB', size, (250, 250, 248))
        dr = ImageDraw.Draw(im)
        rect(dr, (0, 0, W, H), mirror, fill=(232, 214, 160) if not mirror else (205, 125, 70),
             outline=(90, 90, 90), width=3)
        copper = unary_union(list(final.values()))
        if mirror:
            poly(dr, copper, mirror, (226, 160, 105))
        else:
            for p in pads:
                if p['drill']:
                    poly(dr, p['geom'], mirror, (190, 150, 90))
        (sx0, sy0), (sx1, sy1) = P(SLOT['x'] - SLOT['w'] / 2, H, mirror), P(SLOT['x'] + SLOT['w'] / 2, SLOT['y0'], mirror)
        dr.rectangle([min(sx0, sx1), sy0, max(sx0, sx1), sy1], fill=(250, 250, 248))
        for (x, y) in HOLES:
            X, Y = P(x, y, mirror)
            r = HOLE_D / 2 * S
            dr.ellipse([X - r, Y - r, X + r, Y + r], fill=(250, 250, 248), outline=(60, 60, 60), width=2)
        for p in pads:
            if p['drill']:
                X, Y = P(*p['xy'], mirror)
                r = p['drill'] / 2 * S
                dr.ellipse([X - r, Y - r, X + r, Y + r], fill=(250, 250, 248))
        if not mirror:
            title = 'Сторона деталей (вид сверху)'
            for ref, b in BODIES.items():
                if ref == 'U1':
                    rect(dr, b['rect'], mirror, outline=(70, 110, 200), width=3)
                    continue
                rect(dr, b['rect'], mirror, outline=(30, 60, 140), width=4)
                cx, cy = (b['rect'][0] + b['rect'][2]) / 2, (b['rect'][1] + b['rect'][3]) / 2
                text(dr, cx, cy + 1.2, ref, mirror, fnt_t, (30, 60, 140))
                text(dr, cx, cy - 1.8, b['label'], mirror, fnt_s, (30, 60, 140))
            text(dr, 47.0, 11.5, 'U1 — под платой', mirror, fnt_s, (70, 110, 200))
            # pin legends
            text(dr, 10.2, 40.5, 'L', mirror, fnt, (200, 30, 30))
            text(dr, 10.2, 35.4, 'N', mirror, fnt, (30, 30, 200))
            text(dr, 10.2, 15.5, 'N', mirror, fnt, (30, 30, 200))
            text(dr, 10.2, 10.4, 'L→', mirror, fnt, (200, 30, 30))
            # JP1 wire link
            (ax, ay), (bx, by) = P(*JA, mirror), P(*JB, mirror)
            dr.line([ax, ay, bx, by], fill=(20, 20, 20), width=6)
            text(dr, (JA[0] + JB[0]) / 2, JA[1] + 1.4, 'JP1 перемычка', mirror, fnt_s)
        else:
            title = 'Сторона меди: SMD и SuperMini (вид снизу)'
            rect(dr, (U1['x0'], U1['y0'], U1['x1'], U1['y1']), mirror, outline=(40, 70, 170), width=4)
            text(dr, 47.0, 14.0, 'ESP32-C3', mirror, fnt_t, (40, 70, 170))
            text(dr, 47.0, 11.0, 'SuperMini', mirror, fnt, (40, 70, 170))
            text(dr, 47.0, 7.5, 'чипом и USB-C', mirror, fnt_s, (40, 70, 170))
            text(dr, 47.0, 5.5, 'НАРУЖУ', mirror, fnt_s, (40, 70, 170))
            text(dr, 47.0, -1.6, 'USB-C ↓', mirror, fnt, (40, 70, 170))
            text(dr, 53.0, 3.0, '5V', mirror, fnt_s, (160, 20, 20))
            text(dr, 53.0, 5.55, 'G', mirror, fnt_s)
            text(dr, 53.0, 18.2, 'IO1', mirror, fnt_s, (20, 110, 40))
            names = {'Q1': 'Q1 Si2302', 'R1': 'R1 100', 'R2': 'R2 10k', 'C1': 'C1 10µ', 'C2': 'C2 10µ',
                     'D1': 'D1 SS16', 'F1': 'F1 T0.5A'}
            offs = {'Q1': (3.6, 0.6), 'R1': (-2.6, 0), 'R2': (0, 1.6), 'C1': (0, -2.3), 'C2': (0, -2.3),
                    'D1': (0, -2.1), 'F1': (4.2, 0)}
            for ref, (cx, cy, o, kind) in refpts.items():
                dx, dy = offs.get(ref, (0, 2))
                text(dr, cx + dx, cy + dy, names.get(ref, ref), mirror, fnt_s, (10, 10, 10))
            # D1 cathode bar
            (kx, ky) = P(29.75, D1Y, mirror)
            dr.rectangle([kx - 3, ky - 22, kx + 3, ky + 22], fill=(10, 10, 10))
            text(dr, 29.75, D1Y - 2.3, 'K', mirror, fnt_s)
        dr.text((size[0] / 2, 24), title, font=fnt_t, fill=(10, 10, 10), anchor='mt')
        im.save(path)


if __name__ == '__main__':
    fin, _c = main()
    render_assembly(fin, os.path.join(OUT, 'relay-r1-assembly-top.png'),
                    os.path.join(OUT, 'relay-r1-assembly-bottom.png'))
