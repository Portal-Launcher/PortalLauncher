# Puts filled play, pause and stop signs into the icon font, at 0xe900 to 0xe902 (see IconMap.js).
#   python tools/dev/solid-icons.py <Lucide's font> launcher/qml/Portal/fonts/lucide.ttf
# Needs fonttools. It checks that every sign that was there before is still drawn the same.
import math, sys
from fontTools.ttLib import TTFont
from fontTools.pens.ttGlyphPen import TTGlyphPen
src, dst = sys.argv[1:3]
f = TTFont(src); before = TTFont(src)
def rounded(pen, pts, r):
    # pts clockwise with y up; every corner an arc of radius r touching both sides
    n = len(pts); first = True
    for i, p in enumerate(pts):
        a, b = pts[i-1], pts[(i+1) % n]
        u = [(a[k]-p[k]) / math.dist(a, p) for k in (0, 1)]; v = [(b[k]-p[k]) / math.dist(b, p) for k in (0, 1)]
        half = math.acos(u[0]*v[0] + u[1]*v[1]) / 2
        d = r / math.tan(half); m = [u[k]+v[k] for k in (0, 1)]; ln = math.hypot(*m)
        c = [p[k] + m[k]/ln * r/math.sin(half) for k in (0, 1)]
        s = [p[k]+u[k]*d for k in (0, 1)]; e = [p[k]+v[k]*d for k in (0, 1)]
        t0 = math.atan2(s[1]-c[1], s[0]-c[0]); t1 = math.atan2(e[1]-c[1], e[0]-c[0])
        sweep = (t1-t0+math.pi) % (2*math.pi) - math.pi
        steps = 4; w = sweep/steps
        (pen.moveTo if first else pen.lineTo)((round(s[0]), round(s[1]))); first = False
        for k in range(steps):
            mid, end = t0+w*(k+.5), t0+w*(k+1); R = r/math.cos(w/2)
            pen.qCurveTo((round(c[0]+R*math.cos(mid)), round(c[1]+R*math.sin(mid))), (round(c[0]+r*math.cos(end)), round(c[1]+r*math.sin(end))))
    pen.closePath()
box = lambda x0, y0, x1, y1: [(x0, y0), (x0, y1), (x1, y1), (x1, y0)]
def out(pts, g):
    # the triangle with a line of width 2g round it, as one shape: every side moved outwards by g
    n = len(pts); L = []
    for i in range(n):
        a, b = pts[i], pts[(i+1) % n]; l = math.dist(a, b); nx, ny = -(b[1]-a[1])/l, (b[0]-a[0])/l
        L.append(((a[0]+nx*g, a[1]+ny*g), (b[0]+nx*g, b[1]+ny*g)))
    R = []
    for i in range(n):
        (p, q), (s, t) = L[i-1], L[i]
        d = (p[0]-q[0])*(s[1]-t[1]) - (p[1]-q[1])*(s[0]-t[0]); A = p[0]*q[1]-p[1]*q[0]; B = s[0]*t[1]-s[1]*t[0]
        R.append(((A*(s[0]-t[0]) - (p[0]-q[0])*B)/d, (A*(s[1]-t[1]) - (p[1]-q[1])*B)/d))
    return R
shapes = {
    'play-solid': [(out([(270, 180), (270, 820), (850, 500)], 65), 65)],
    'pause-solid': [(box(160, 120, 400, 880), 80), (box(600, 120, 840, 880), 80)],
    'stop-solid': [(box(140, 140, 860, 860), 140)],
}
order = f.getGlyphOrder()
for i, (name, parts) in enumerate(shapes.items()):
    pen = TTGlyphPen(None)
    for pts, r in parts: rounded(pen, pts, r)
    g = pen.glyph(); f['glyf'][name] = g; g.recalcBounds(f['glyf']); f['hmtx'][name] = (1000, g.xMin)
    for t in f['cmap'].tables:
        if t.isUnicode(): t.cmap[0xe900+i] = name
    print(name, g.xMin, g.yMin, g.xMax, g.yMax)
f['post'].extraNames = []
# The old file wrote 0 as every left edge. Saving works the real ones out, and the widths table has to say the same,
# or everything that was there before moves to the left.
for n in f.getGlyphOrder():
    g = f['glyf'][n]; g.recalcBounds(f['glyf']); f['hmtx'][n] = (f['hmtx'][n][0], g.xMin if g.numberOfContours else 0)
f.save(dst)
from fontTools.pens.recordingPen import DecomposingRecordingPen
after = TTFont(dst); a, b = before.getBestCmap(), after.getBestCmap(); A, B = before.getGlyphSet(), after.getGlyphSet()
def drawn(G, n):
    p = DecomposingRecordingPen(G); G[n].draw(p); return p.value, G[n].width
assert set(b) - set(a) == {0xe900, 0xe901, 0xe902} and not set(a) - set(b)
moved = [hex(c) for c in a if drawn(A, a[c]) != drawn(B, b[c])]
assert not moved, moved[:5]
print(len(a), 'old signs, drawn differently:', len(moved), moved[:5], '| tables', set(before.keys()) ^ set(after.keys()))
