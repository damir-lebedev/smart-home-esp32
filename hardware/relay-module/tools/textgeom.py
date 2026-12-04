"""Text -> shapely polygons (mm) straight from a TrueType font, no raster step."""
from fontTools.ttLib import TTFont
from fontTools.pens.basePen import BasePen
from shapely.geometry import Polygon, MultiPolygon
from shapely.ops import unary_union
from shapely import affinity

_FONTS = {}


def _font(path):
    if path not in _FONTS:
        _FONTS[path] = TTFont(path)
    return _FONTS[path]


class _FlattenPen(BasePen):
    def __init__(self, glyphset, steps=8):
        super().__init__(glyphset)
        self.contours, self.cur, self.steps = [], [], steps

    def _moveTo(self, p):
        self.cur = [p]

    def _lineTo(self, p):
        self.cur.append(p)

    def _curveToOne(self, p1, p2, p3):
        p0 = self.cur[-1]
        for i in range(1, self.steps + 1):
            t = i / self.steps
            mt = 1 - t
            self.cur.append((
                mt**3 * p0[0] + 3 * mt**2 * t * p1[0] + 3 * mt * t**2 * p2[0] + t**3 * p3[0],
                mt**3 * p0[1] + 3 * mt**2 * t * p1[1] + 3 * mt * t**2 * p2[1] + t**3 * p3[1]))

    def _qCurveToOne(self, p1, p2):
        p0 = self.cur[-1]
        for i in range(1, self.steps + 1):
            t = i / self.steps
            mt = 1 - t
            self.cur.append((mt * mt * p0[0] + 2 * mt * t * p1[0] + t * t * p2[0],
                             mt * mt * p0[1] + 2 * mt * t * p1[1] + t * t * p2[1]))

    def _closePath(self):
        if len(self.cur) >= 3:
            self.contours.append(self.cur)
        self.cur = []

    _endPath = _closePath


def text_poly(s, font, cap_mm, tracking=0.0):
    """Polygon of string s; baseline at y=0, starts at x=0, cap height = cap_mm.
    tracking: extra spacing in em fractions (Apple-style wide caps ~0.12-0.25)."""
    f = _font(font)
    gs = f.getGlyphSet()
    cmap = f.getBestCmap()
    upm = f['head'].unitsPerEm
    cap = getattr(f['OS/2'], 'sCapHeight', 0) or int(upm * 0.7)
    scale = cap_mm / cap
    hmtx = f['hmtx']
    x = 0.0
    shapes = []
    for ch in s:
        gname = cmap.get(ord(ch))
        if gname is None:
            gname = '.notdef'
        pen = _FlattenPen(gs)
        gs[gname].draw(pen)
        geom = None
        for c in pen.contours:
            p = Polygon(c)
            if not p.is_valid:
                p = p.buffer(0)
            geom = p if geom is None else geom.symmetric_difference(p)
        if geom is not None and not geom.is_empty:
            shapes.append(affinity.translate(geom, xoff=x))
        x += hmtx[gname][0] + tracking * upm
    if not shapes:
        return MultiPolygon()
    g = unary_union(shapes)
    return affinity.scale(g, xfact=scale, yfact=scale, origin=(0, 0))


def place(g, x, y, anchor='l', rot=0, mirror=False):
    """Move text so its anchor ('l','c','r' on baseline) sits at (x, y)."""
    minx, miny, maxx, maxy = g.bounds
    ax = {'l': minx, 'c': (minx + maxx) / 2, 'r': maxx}[anchor]
    g = affinity.translate(g, -ax, 0)
    if mirror:
        g = affinity.scale(g, xfact=-1, yfact=1, origin=(0, 0))
    if rot:
        g = affinity.rotate(g, rot, origin=(0, 0))
    return affinity.translate(g, x, y)
