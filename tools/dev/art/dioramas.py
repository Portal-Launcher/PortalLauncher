"""Small block dioramas for the places in the launcher that have nothing to show yet.

Each one is built out of little cubes in this file and drawn from one fixed
corner view with one sun, so the set reads as one hand. They are cut out, with
no sky behind them, so they sit on a dark card and on a light one alike.

    python tools/dev/art/dioramas.py            every scene, into its place under launcher/qml/Portal
    python tools/dev/art/dioramas.py nopacks    just that one

Same file, same pictures: nothing here is random between runs.
"""
import math
import sys
from pathlib import Path

from PIL import Image, ImageDraw

OUT = Path(__file__).resolve().parents[3] / "launcher" / "qml" / "Portal"

# ---- colour


def rgb(h):
    h = h.lstrip("#")
    return tuple(int(h[i:i + 2], 16) / 255.0 for i in (0, 2, 4))


STONE = rgb("#5a5384")
STONE_DEEP = rgb("#48406e")
STONE_PALE = rgb("#8079a6")
DIRT = rgb("#7d5873")
GRASS = rgb("#5fae93")
GRASS_DEEP = rgb("#4a957f")
MOSS = rgb("#7cc4a4")
LEAF = rgb("#3f8f86")
LEAF_PALE = rgb("#57a898")
BLOSSOM = rgb("#a57bff")
BLOSSOM_PALE = rgb("#cdb4ff")
WOOD = rgb("#b98558")
WOOD_DEEP = rgb("#8c5f42")
PLANK = rgb("#d1a06d")
BARK = rgb("#6d4a44")
IRON = rgb("#c9c6dc")
IRON_DEEP = rgb("#8f8aa8")
GOLD = rgb("#ffc861")
OBSIDIAN = rgb("#3f3364")
OBSIDIAN_VEIN = rgb("#9a6bff")
VIOLET = rgb("#b46cff")
VIOLET_PALE = rgb("#e3d0ff")
AMBER = rgb("#ffb347")
AMBER_PALE = rgb("#ffe6ad")
EMBER = rgb("#ff7a45")
CLOTH = rgb("#b46cff")
CLOTH_DEEP = rgb("#8a4fd6")
SNOW = rgb("#e9e6f7")
WATER = rgb("#5a8fe0")
ASH = rgb("#4a4560")

# Light: one sun high on the left and behind, so shadows fall forward and to the right
# where they can be seen, and a cool sky fills what the sun does not reach.
SUN = (-0.52, 0.30, 0.80)
SUN_TINT = (1.00, 0.95, 0.86)
SKY_TINT = (0.60, 0.60, 0.86)
SUN_POWER = 0.74
SKY_POWER = 0.60
# The side the sun never reaches picks up a little of the brand's violet, as if from a gate out of frame.
FILL = {"top": (0.60, 0.60, 0.86), "left": (0.60, 0.60, 0.86), "right": (0.68, 0.56, 0.98)}


def norm(v):
    n = math.sqrt(sum(c * c for c in v))
    return tuple(c / n for c in v)


SUN = norm(SUN)


def grain(x, y, z, salt=0):
    """A steady number from 0 to 1 for a place, the same every run."""
    n = (x * 73856093) ^ (y * 19349663) ^ (z * 83492791) ^ (salt * 2654435761)
    n = (n ^ (n >> 13)) * 1274126177
    n &= 0xFFFFFFFF
    return ((n ^ (n >> 16)) & 0xFFFF) / 65535.0


# ---- the model


class Model:
    def __init__(self):
        self.cubes = {}
        self.lamps = []

    def put(self, x, y, z, colour, lit=False):
        self.cubes[(x, y, z)] = (colour, lit)

    def cut(self, x, y, z):
        self.cubes.pop((x, y, z), None)

    def has(self, x, y, z):
        return (x, y, z) in self.cubes

    def box(self, x0, y0, z0, x1, y1, z1, colour, lit=False, block=0):
        """Both ends included. With `block`, each block-sized lump gets its own slight shade."""
        for x in range(x0, x1 + 1):
            for y in range(y0, y1 + 1):
                for z in range(z0, z1 + 1):
                    c = colour
                    if block:
                        k = grain(x // block, y // block, z // block, 7) - 0.5
                        c = tuple(min(1.0, max(0.0, v * (1.0 + 0.16 * k))) for v in colour)
                    self.put(x, y, z, c, lit)

    def clear(self, x0, y0, z0, x1, y1, z1):
        for x in range(x0, x1 + 1):
            for y in range(y0, y1 + 1):
                for z in range(z0, z1 + 1):
                    self.cut(x, y, z)

    def lamp(self, x, y, z, colour, reach, power=1.0):
        self.lamps.append(((x, y, z), colour, reach, power))


# ---- drawing

COS30 = math.cos(math.radians(30))
FACES = {
    # normal, the corner the face starts at, and its two edges
    "top": ((0, 0, 1), (0, 0, 1), (1, 0, 0), (0, 1, 0)),
    "left": ((0, 1, 0), (0, 1, 0), (1, 0, 0), (0, 0, 1)),
    "right": ((1, 0, 0), (1, 0, 0), (0, 1, 0), (0, 0, 1)),
}
# Where the sky is looked for from a point on a face: a loose fan around its normal.
FAN = [(0.0, 0.0), (0.7, 0.0), (-0.7, 0.0), (0.0, 0.7), (0.0, -0.7), (0.5, 0.5), (-0.5, 0.5), (0.5, -0.5), (-0.5, -0.5)]


def extent(cubes):
    """Width and height of the model on the page, in cube edges."""
    xs, ys = [], []
    for (x, y, z) in cubes:
        for (a, b, c) in ((x, y + 1, z), (x + 1, y, z), (x + 1, y + 1, z), (x, y, z + 1)):
            xs.append((a - b) * COS30)
            ys.append((a + b) * 0.5 - c)
    return max(xs) - min(xs), max(ys) - min(ys)


def render(model, size=(640, 480), over=3, cells=3, pad=12, most=16.0, zoom=1.0, hold="middle"):
    """Fitted to the frame. With `zoom` over 1 it is drawn larger than fits and `hold` says which
    edge stays inside: "top" keeps the tallest thing whole and lets the hanging rock run off the foot."""
    cubes = model.cubes
    wide, tall = extent(cubes)
    unit = min(most, (size[0] - 2 * pad) / (wide + 0.5), (size[1] - 2 * pad) / (tall + 1.5)) * zoom
    u = unit * over

    def spot(x, y, z):
        return ((x - y) * COS30 * u, (x + y) * 0.5 * u - z * u)

    def filled(px, py, pz):
        return (math.floor(px), math.floor(py), math.floor(pz)) in cubes

    def shaded(p, n):
        """True when something stands between this point and the sun."""
        if sum(a * b for a, b in zip(n, SUN)) <= 0:
            return True
        x, y, z = (p[i] + n[i] * 0.02 for i in range(3))
        for step in range(1, 90):
            t = step * 0.35
            if filled(x + SUN[0] * t, y + SUN[1] * t, z + SUN[2] * t):
                return True
        return False

    def closed(p, n, a, b):
        """How much of the sky near this point is walled in, 0 to 1."""
        hits = 0
        for i, j in FAN:
            for reach in (0.6, 1.3):
                q = tuple(p[k] + n[k] * reach + a[k] * i * reach + b[k] * j * reach for k in range(3))
                if filled(*q):
                    hits += 1
        return hits / (len(FAN) * 2)

    order = sorted(cubes, key=lambda c: (c[0] + c[1] + c[2], c[2]))
    polys = []
    lo_x = lo_y = 1e9
    hi_x = hi_y = -1e9
    for (x, y, z) in order:
        colour, lit = cubes[(x, y, z)]
        for name, (n, start, ea, eb) in FACES.items():
            if (x + n[0], y + n[1], z + n[2]) in cubes:
                continue
            ox, oy, oz = x + start[0], y + start[1], z + start[2]
            sun_facing = max(0.0, sum(a * b for a, b in zip(n, SUN)))
            up = 0.5 + 0.5 * n[2]
            for i in range(cells):
                for j in range(cells):
                    f0, f1 = i / cells, (i + 1) / cells
                    g0, g1 = j / cells, (j + 1) / cells
                    corners = []
                    for (f, g) in ((f0, g0), (f1, g0), (f1, g1), (f0, g1)):
                        corners.append(spot(ox + ea[0] * f + eb[0] * g, oy + ea[1] * f + eb[1] * g, oz + ea[2] * f + eb[2] * g))
                    fm, gm = (f0 + f1) / 2, (g0 + g1) / 2
                    mid = (ox + ea[0] * fm + eb[0] * gm, oy + ea[1] * fm + eb[1] * gm, oz + ea[2] * fm + eb[2] * gm)
                    if lit:
                        tone = colour
                    else:
                        sun = 0.0 if shaded(mid, n) else sun_facing
                        sky = (0.70 + 0.30 * up) * (1.0 - 0.80 * closed(mid, n, ea, eb))
                        fill = FILL[name]
                        tone = []
                        for k in range(3):
                            light = SUN_POWER * sun * SUN_TINT[k] * 1.25 + SKY_POWER * sky * fill[k]
                            tone.append(colour[k] * light)
                        for (lp, lc, reach, power) in model.lamps:
                            d = [lp[k] + 0.5 - mid[k] for k in range(3)]
                            dist = math.sqrt(sum(c * c for c in d))
                            if dist >= reach:
                                continue
                            facing = max(0.0, sum(d[k] * n[k] for k in range(3)) / max(dist, 0.001))
                            fall = (1.0 - dist / reach) ** 2 * (0.35 + 0.65 * facing) * power
                            for k in range(3):
                                tone[k] += colour[k] * lc[k] * fall * 1.1 + lc[k] * fall * 0.10
                    polys.append((corners, tuple(max(0, min(255, round(255 * (c ** 0.92)))) for c in tone)))
                    for (sx, sy) in corners:
                        lo_x, hi_x = min(lo_x, sx), max(hi_x, sx)
                        lo_y, hi_y = min(lo_y, sy), max(hi_y, sy)

    w, h = size[0] * over, size[1] * over
    room_w, room_h = w - 2 * pad * over, h - 2 * pad * over
    have_w, have_h = hi_x - lo_x, hi_y - lo_y
    dx = (w - have_w) / 2 - lo_x
    dy = (h - have_h) / 2 - lo_y if hold == "middle" else pad * over - lo_y
    im = Image.new("RGBA", (w, h), (0, 0, 0, 0))
    draw = ImageDraw.Draw(im)
    for corners, tone in polys:
        pts = [(round(sx + dx), round(sy + dy)) for (sx, sy) in corners]
        draw.polygon(pts, fill=tone + (255,), outline=tone + (255,))
    return im.resize(size, Image.LANCZOS)


# ---- things to build with


def island(m, radius, depth=7, cx=0, cy=0, squash=1.0, salt=1, top=GRASS, lump=2, soil=DIRT, rock=STONE, rock_deep=STONE_DEEP):
    """A floating piece of ground with its top at z = 0, stepped at the rim like blocks, hanging rock below."""
    r = int(radius) + 3
    for bx in range(-r, r + 1, lump):
        for by in range(-r, r + 1, lump):
            mx, my = bx + lump / 2, by + lump / 2
            ang = math.atan2(my * squash, mx)
            wob = 1.0 + 0.10 * math.sin(ang * 3 + salt) + 0.06 * math.sin(ang * 5 + salt * 2.3)
            d = math.hypot(mx, my * squash) / (radius * wob)
            if d > 1.0:
                continue
            deep = round(4 + depth * (1.0 - d ** 2.4) + 3 * grain(bx, by, 0, salt))
            deep = max(4, (deep // lump) * lump)
            for x in range(bx, bx + lump):
                for y in range(by, by + lump):
                    for z in range(-deep, 0):
                        if z == -1:
                            base = top
                        elif z >= -3 - (1 if grain(bx, by, 1, salt) > 0.5 else 0):
                            base = soil
                        else:
                            base = rock if grain(bx // 4, by // 4, z // 4, salt) > 0.3 else rock_deep
                        size = lump if z < -1 else lump * 2
                        k = grain((cx + x) // size, (cy + y) // size, z // 2, salt + 3) - 0.5
                        c = tuple(min(1.0, max(0.0, v * (1.0 + 0.14 * k))) for v in base)
                        m.put(cx + x, cy + y, z, c)


def tuft(m, x, y, colour=MOSS):
    m.put(x, y, 0, colour)


def tree(m, x, y, height=7, crown=BLOSSOM, pale=BLOSSOM_PALE, salt=0):
    m.box(x, y, 0, x + 1, y + 1, height - 1, BARK, block=2)
    top = height - 2
    for (r, z0, z1) in ((3, top, top + 1), (2, top + 2, top + 3), (1, top + 4, top + 4)):
        for dx in range(-r, r + 2):
            for dy in range(-r, r + 2):
                for z in range(z0, z1 + 1):
                    edge = abs(dx - 0.5) + abs(dy - 0.5)
                    if edge > r * 2 - 0.5 and grain(x + dx, y + dy, z, salt) > 0.35:
                        continue
                    c = pale if grain((x + dx) // 2, (y + dy) // 2, z // 2, salt + 9) > 0.62 else crown
                    if not m.has(x + dx, y + dy, z):
                        m.put(x + dx, y + dy, z, c)


def chest(m, x, y, z=0, open_lid=False, wood=WOOD, band=IRON_DEEP):
    """Eight wide, six deep, facing the viewer's left front."""
    m.box(x, y, z, x + 7, y + 5, z + 3, wood)
    m.box(x, y, z, x + 7, y + 5, z, WOOD_DEEP)
    # iron straps a little in from each end, round the front and over the top
    straps = (x + 1, x + 6)
    for bx in straps:
        m.box(bx, y, z, bx, y + 5, z + 3, band)
    if open_lid:
        m.clear(x + 1, y + 1, z + 1, x + 6, y + 4, z + 3)
        m.box(x + 1, y + 1, z + 1, x + 6, y + 4, z + 1, OBSIDIAN)
        # the lid thrown back, standing on its hinge along the far side
        m.box(x, y - 1, z + 4, x + 7, y, z + 8, wood)
        m.box(x, y, z + 4, x + 7, y, z + 8, PLANK)
        for bx in straps:
            m.box(bx, y - 1, z + 4, bx, y, z + 8, band)
        m.box(x, y - 1, z + 8, x + 7, y, z + 8, WOOD_DEEP)
    else:
        m.box(x, y, z + 4, x + 7, y + 5, z + 4, WOOD_DEEP)
        m.box(x, y, z + 5, x + 7, y + 5, z + 6, wood)
        for bx in straps:
            m.box(bx, y, z + 4, bx, y + 5, z + 6, band)
        # the latch, standing a cube proud of the front
        m.box(x + 3, y + 6, z + 3, x + 4, y + 6, z + 5, GOLD)
        m.put(x + 3, y + 6, z + 3, AMBER_PALE)


def lantern(m, x, y, z=0, post=4, colour=AMBER, pale=AMBER_PALE, reach=13, power=1.0):
    m.box(x, y, z, x, y, z + post - 1, IRON_DEEP)
    m.box(x - 1, y - 1, z + post, x + 1, y + 1, z + post, IRON_DEEP)
    m.box(x - 1, y - 1, z + post + 1, x + 1, y + 1, z + post + 2, colour, lit=True)
    m.put(x, y + 1, z + post + 1, pale, lit=True)
    m.put(x + 1, y, z + post + 2, pale, lit=True)
    m.box(x - 1, y - 1, z + post + 3, x + 1, y + 1, z + post + 3, IRON_DEEP)
    m.put(x, y, z + post + 4, IRON_DEEP)
    m.lamp(x, y, z + post + 2, colour, reach, power)


def banner(m, x, y, z=0, pole=11, cloth=CLOTH, deep=CLOTH_DEEP):
    m.box(x, y, z, x, y, z + pole, PLANK)
    m.put(x, y, z + pole + 1, GOLD)
    for i in range(1, 7):
        drop = 0 if i < 5 else 1
        for k in range(5 - (1 if i == 6 else 0)):
            c = deep if (i + k) % 4 == 0 or k == 0 else cloth
            m.put(x + i, y, z + pole - k - drop, c)


def path(m, cells, colour=STONE_PALE):
    for (x, y) in cells:
        m.box(x, y, -1, x + 1, y + 1, -1, colour, block=2)


def frame(m, x, y, z=0, wide=10, tall=14, thick=2, colour=OBSIDIAN, vein=OBSIDIAN_VEIN, fill=None, lit=True, along="x"):
    """A standing gate. Along x its opening faces the viewer's left front, along y the right front."""

    def at(dx, dy, dz):
        return (x + dx, y + dy, z + dz) if along == "x" else (x + dy, y + dx, z + dz)

    for dx in range(wide):
        for dz in range(tall):
            inside = thick <= dx < wide - thick and thick <= dz < tall - thick
            for dy in range(thick):
                if inside:
                    if fill is not None and dy == thick // 2:
                        swirl = grain(dx // 2, dz // 2, 0, 5)
                        c = fill[1] if swirl > 0.7 else fill[0]
                        m.put(*at(dx, dy, dz), c, lit)
                    continue
                if grain(dx // 2, dy // 2, dz // 2, 11) > 0.84:
                    m.put(*at(dx, dy, dz), vein, True)
                    continue
                k = grain(dx // 2, 0, dz // 2, 4) - 0.5
                m.put(*at(dx, dy, dz), tuple(min(1.0, max(0.0, v * (1.0 + 0.3 * k))) for v in colour))


# ---- the scenes


def nopacks():
    """Nothing shared yet: a full chest by a banner, and a way laid toward a second piece of land that is still bare."""
    m = Model()
    island(m, 13, depth=8, cx=-6, cy=2, salt=1)
    island(m, 6, depth=5, cx=17, cy=-9, salt=4)
    chest(m, -12, 1)
    banner(m, -2, -4)
    lantern(m, -13, 10, post=3)
    tree(m, -10, -8, height=6, salt=2)
    path(m, [(0, 4), (3, 2), (6, 0)])
    # the bridge that stops short
    for i, (x, y) in enumerate([(8, -2), (10, -4)]):
        m.box(x, y, -2, x + 1, y + 1, -2, PLANK)
        m.box(x, y, -1, x + 1, y + 1, -1, PLANK if i == 0 else WOOD)
    for (x, y) in ((-4, 9), (-1, 10), (-15, 5), (2, -6), (17, -8), (15, -11), (-7, 12)):
        tuft(m, x, y)
    tuft(m, 19, -10, BLOSSOM_PALE)
    return m


def nofriends():
    """No friends yet: a fire burning with a seat on either side and nobody on them."""
    m = Model()
    island(m, 15, depth=8, salt=2, squash=1.08)
    # fire ring
    for (x, y) in ((-2, -1), (-2, 0), (-2, 1), (2, -1), (2, 0), (2, 1), (-1, -2), (0, -2), (1, -2), (-1, 2), (0, 2), (1, 2)):
        m.put(x, y, 0, STONE_PALE)
    m.box(-1, -1, 0, 1, 1, 0, BARK)
    m.box(-1, 0, 1, 1, 0, 1, WOOD_DEEP)
    m.box(0, -1, 1, 0, 1, 2, EMBER, lit=True)
    m.put(0, 0, 3, AMBER, lit=True)
    m.put(0, 0, 4, AMBER_PALE, lit=True)
    m.put(-1, 0, 2, AMBER, lit=True)
    m.put(1, 0, 2, AMBER, lit=True)
    m.put(0, 1, 3, AMBER, lit=True)
    m.lamp(0, 0, 3, AMBER, 17, 1.25)
    # two logs to sit on
    m.box(-9, -3, 0, -7, 3, 1, BARK, block=2)
    m.box(-9, -3, 0, -7, -3, 1, PLANK)
    m.box(-9, 3, 0, -7, 3, 1, PLANK)
    m.box(-3, 7, 0, 3, 9, 1, BARK, block=2)
    m.box(-3, 7, 0, -3, 9, 1, PLANK)
    m.box(3, 7, 0, 3, 9, 1, PLANK)
    tree(m, 6, -11, height=8, salt=5)
    tree(m, -11, -10, height=6, crown=LEAF, pale=LEAF_PALE, salt=7)
    for (x, y) in ((8, 4), (10, 2), (-12, 6), (5, 11), (-5, -9), (11, -3), (-13, 0)):
        tuft(m, x, y)
    tuft(m, 9, 7, BLOSSOM_PALE)
    tuft(m, -4, 12, BLOSSOM_PALE)
    return m


def signedout():
    """Signed out: a gate standing dark with a lock across it, and a lamp kept burning beside it."""
    m = Model()
    island(m, 14, depth=8, salt=3)
    frame(m, -6, -3, wide=12, tall=15, thick=2)
    # the doors
    m.box(-4, -2, 2, 3, -2, 12, STONE_DEEP, block=2)
    m.box(-1, -2, 2, 0, -2, 12, OBSIDIAN)
    for z in (4, 10):
        m.box(-4, -1, z, 3, -1, z, IRON_DEEP)
    # the lock
    m.box(-2, -1, 6, 1, -1, 8, GOLD)
    m.box(-2, 0, 6, 1, 0, 8, GOLD)
    m.put(-1, 1, 7, STONE_DEEP)
    m.put(0, 1, 7, STONE_DEEP)
    m.box(-2, 0, 9, -2, 0, 10, IRON)
    m.box(1, 0, 9, 1, 0, 10, IRON)
    m.box(-2, 0, 11, 1, 0, 11, IRON)
    path(m, [(-1, 1), (-1, 4), (-1, 7), (-1, 10)])
    lantern(m, 9, 8, post=4)
    tree(m, -12, 3, height=6, salt=1)
    for (x, y) in ((5, 9), (9, -4), (-9, 9), (-12, -4), (3, 11), (11, 6)):
        tuft(m, x, y)
    return m


def offline():
    """Offline: the gate is there but nothing shows in it, and the way to it has fallen away."""
    m = Model()
    island(m, 13, depth=8, salt=5)
    frame(m, -9, -7, wide=13, tall=16, thick=3, along="y")
    # a top corner of it knocked out, and the pieces lying where they fell
    m.clear(-9, 3, 13, -7, 5, 15)
    m.clear(-9, 1, 14, -7, 2, 15)
    m.box(-4, 7, 0, -2, 8, 1, OBSIDIAN)
    m.box(-2, -8, 0, -1, -7, 0, OBSIDIAN)
    m.put(-5, 10, 0, OBSIDIAN_VEIN, True)
    path(m, [(-5, -2), (-2, -2), (1, -2), (4, -2)])
    # the bridge off the edge: a few planks out, then nothing, and one hanging by an end
    for x in (12, 14, 16):
        m.box(x, -3, -2, x + 1, 0, -2, WOOD_DEEP)
        m.box(x, -3, -1, x + 1, 0, -1, PLANK if x != 16 else WOOD)
    m.clear(16, -3, -2, 17, -2, -1)
    m.box(18, -1, -3, 19, 0, -3, WOOD)
    m.box(20, 0, -5, 20, 0, -4, WOOD_DEEP)
    # a lamp by the way that has gone out
    lantern(m, 7, 3, post=4, colour=ASH, pale=IRON_DEEP, reach=0.1, power=0)
    tree(m, 3, -11, height=6, crown=LEAF, pale=LEAF_PALE, salt=6)
    for (x, y) in ((-10, 7), (8, -8), (2, 9), (9, 7), (-3, 3), (11, -5), (-11, -3)):
        tuft(m, x, y)
    return m


def noresults():
    """Nothing found: an open chest with nothing in it, and a lamp held over it."""
    m = Model()
    island(m, 12, depth=8, salt=6)
    chest(m, -4, -1, open_lid=True)
    lantern(m, 7, -5, post=5)
    # a few stones turned over, looking
    m.box(-10, 4, 0, -9, 5, 1, STONE_PALE, block=2)
    m.box(-8, 7, 0, -7, 8, 0, STONE_PALE, block=2)
    m.box(6, 6, 0, 7, 7, 0, STONE_PALE, block=2)
    tree(m, -9, -9, height=7, salt=3)
    for (x, y) in ((-9, -2), (0, 9), (9, 2), (3, -9), (-11, 1), (8, -9)):
        tuft(m, x, y)
    tuft(m, 2, 10, BLOSSOM_PALE)
    tuft(m, -5, 9, BLOSSOM_PALE)
    return m


def emptylibrary():
    """An empty library: a cleared plot with its corners staked out, a sapling, and a bench to build at."""
    m = Model()
    island(m, 15, depth=8, salt=7, squash=1.05)
    # the plot, tilled a shade darker
    for x in range(-7, 7, 2):
        for y in range(-6, 8, 2):
            m.box(x, y, -1, x + 1, y + 1, -1, DIRT, block=2)
    for (x, y) in ((-8, -7), (7, -7), (-8, 8), (7, 8)):
        m.box(x, y, 0, x, y, 2, PLANK)
        m.put(x, y, 3, VIOLET, lit=True)
    for x in range(-7, 7):
        if x % 3 != 0:
            m.put(x, 8, 2, IRON)
    for y in range(-6, 8):
        if y % 3 != 0:
            m.put(7, y, 2, IRON)
    # sapling
    m.box(-1, 0, 0, -1, 0, 2, BARK)
    m.box(-2, -1, 3, 0, 1, 4, BLOSSOM)
    m.put(-1, 0, 5, BLOSSOM_PALE)
    m.put(-2, 0, 4, BLOSSOM_PALE)
    # the bench
    m.box(8, -1, 0, 11, 2, 3, WOOD, block=0)
    m.box(8, -1, 3, 11, 2, 3, PLANK)
    m.box(8, 2, 1, 11, 2, 2, WOOD_DEEP)
    m.put(9, 0, 4, IRON)
    m.box(10, 0, 4, 10, 1, 4, IRON_DEEP)
    tree(m, -11, -9, height=7, crown=LEAF, pale=LEAF_PALE, salt=4)
    lantern(m, -12, 6, post=3)
    for (x, y) in ((11, 6), (9, -8), (-4, 12), (3, -11), (12, -4)):
        tuft(m, x, y)
    return m


def welcome():
    """Home before there is anything to play: the gate lit, the way up to it, and other lands waiting further off."""
    m = Model()
    island(m, 21, depth=11, salt=9, squash=1.04)
    # a rise at the back for the gate to stand on, and steps up to it
    m.box(-9, -13, 0, 8, -6, 1, STONE, block=2)
    m.box(-7, -5, 0, 6, -4, 0, STONE_PALE, block=2)
    frame(m, -8, -11, z=2, wide=16, tall=19, thick=3, fill=(VIOLET, VIOLET_PALE))
    m.lamp(0, -8, 10, VIOLET, 22, 1.15)
    m.lamp(0, -6, 4, VIOLET, 12, 0.7)
    path(m, [(-1, -2), (-1, 1), (-1, 4), (-1, 7), (-1, 10), (-1, 13), (1, 16)])
    lantern(m, -6, 2, post=4)
    lantern(m, 5, 9, post=4)
    tree(m, -15, -3, height=9, salt=2)
    tree(m, 13, -8, height=8, salt=4)
    tree(m, -12, 10, height=7, crown=LEAF, pale=LEAF_PALE, salt=6)
    tree(m, 12, 6, height=6, salt=8)
    for (x, y) in ((-9, 6), (4, 14), (9, 1), (-4, 15), (15, 0), (-17, 4), (8, 12), (-7, -2), (2, 5), (-14, -9), (16, -3)):
        tuft(m, x, y)
    for (x, y) in ((-10, 13), (10, 10), (3, -3), (-16, 1)):
        tuft(m, x, y, BLOSSOM_PALE)
    return m


def faraway(kind):
    """The lands further off, each drawn on its own so it can be set small and pale in the sky."""
    m = Model()
    if kind == 0:
        island(m, 9, depth=7, salt=3)
        tree(m, -3, -3, height=7, crown=LEAF, pale=LEAF_PALE, salt=1)
        tree(m, 3, 2, height=5, salt=5)
        lantern(m, -5, 4, post=3)
    else:
        island(m, 7, depth=6, salt=5)
        tree(m, 0, -2, height=6, salt=3)
        m.box(-4, 2, 0, -3, 3, 1, STONE_PALE, block=2)
    return m


def faded(im, colour, much):
    """Pushed toward the sky's colour, the way distance does it, with its outline kept."""
    r, g, b, a = im.split()
    flat = Image.new("RGB", im.size, tuple(round(255 * c) for c in rgb(colour)))
    mixed = Image.blend(im.convert("RGB"), flat, much)
    mixed.putalpha(a)
    return mixed


def night(size, colour, salt, stars=120):
    """A flat night sky with square stars, thicker toward the top."""
    base = tuple(round(255 * c) for c in rgb(colour))
    im = Image.new("RGBA", size, base + (255,))
    px = im.load()
    for i in range(stars):
        x = int(grain(i, 3, salt) * size[0])
        y = int(grain(i, 4, salt) ** 1.5 * size[1] * 0.8)
        big = 4 if grain(i, 5, salt) > 0.86 else 2
        lift = 0.14 + 0.5 * grain(i, 6, salt)
        tone = tuple(round(c + (236 - c) * lift) for c in base)
        for dx in range(big):
            for dy in range(big):
                if 0 <= x + dx < size[0] and 0 <= y + dy < size[1]:
                    px[x + dx, y + dy] = tone + (255,)
    return im


def hero(size=(1600, 900)):
    """The one picture with a sky of its own, because Home shows it edge to edge. The land stands right of the
    middle: the words and the buttons are set over the left."""
    dark = "#150f33"
    sky = night(size, dark, 17)
    w, h = size
    # further off first, smaller and paler the further
    near = faded(render(faraway(0), size=(round(w * 0.20), round(h * 0.34)), pad=6), dark, 0.42)
    far = faded(render(faraway(1), size=(round(w * 0.11), round(h * 0.20)), pad=4), dark, 0.62)
    sky.alpha_composite(far, (round(w * 0.42), round(h * 0.19)))
    sky.alpha_composite(near, (round(w * 0.09), round(h * 0.20)))
    box = (round(w * 0.52), round(h * 0.72))
    land = render(welcome(), size=box, pad=8, most=30.0)
    sky.alpha_composite(land, (round(w * 0.70 - box[0] / 2), round(h * 0.20)))
    return sky.convert("RGB")


SCENES = {
    "nopacks": nopacks,
    "nofriends": nofriends,
    "signedout": signedout,
    "offline": offline,
    "noresults": noresults,
    "emptylibrary": emptylibrary,
}


# Where each one lives in the launcher.
PLACES = {
    "nopacks": "friends/scene-nopacks.png",
    "nofriends": "friends/scene-nofriends.png",
    "signedout": "friends/scene-signedout.png",
    "offline": "discover/scene-offline.png",
    "noresults": "discover/scene-noresults.png",
    "emptylibrary": "library/scene-empty.png",
    "welcome": "home/welcome.png",
}


def main():
    names = sys.argv[1:] or list(PLACES)
    for name in names:
        im = hero() if name == "welcome" else render(SCENES[name]())
        im.save(OUT / PLACES[name], optimize=True)
        print(name, im.size)


if __name__ == "__main__":
    main()
