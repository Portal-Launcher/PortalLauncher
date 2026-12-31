"""The pictures for places in the launcher that have nothing to show yet.

Each one is a small island built out of cubes, as you would build it in the game, and
drawn from the corner: a cube is four pixels wide, one for its top and two for its sides.
One light from the upper left, short colour ramps that go cool in the shade, no blur and
no half pixels, so the set looks the same on a dark page and a light one.

    python tools/dev/art/places.py            all of them, into launcher/qml/Portal/images/places
    python tools/dev/art/places.py chart      just that one

x goes down to the right, y down to the left, z up.
"""
import math
import sys
from pathlib import Path

from PIL import Image

OUT = Path(__file__).resolve().parents[3] / "launcher" / "qml" / "Portal" / "images" / "places"


def ramp(*colors):
    return [tuple(int(c[i:i + 2], 16) for i in (0, 2, 4)) for c in colors]


# Dark to light, seven each. The middle one is the side that faces the light.
GRASS = ramp("173a3f", "1f5148", "2f6f4a", "489149", "6cb04c", "97cb5a", "c9e57f")
DIRT = ramp("2c1a2b", "432735", "5d3840", "7a4d49", "966553", "b28063", "cfa07c")
STONE = ramp("282840", "3b3c57", "54566f", "717487", "9093a1", "b0b3ba", "d2d4d4")
SLATE = ramp("191930", "252641", "343753", "474b67", "5e637d", "7b8195", "9ca2b0")
WOOD = ramp("33192b", "4f2a34", "71403c", "955b46", "b67b54", "d29f6b", "ebc88f")
OAK = ramp("22162a", "34212f", "4a3036", "63433f", "7d5a4b", "98745b", "b69473")
IRON = ramp("33364f", "4e526c", "72788e", "9aa0b0", "bfc4cd", "dee1e4", "f8f8f4")
GOLD = ramp("5c2430", "8b4230", "bb6b2f", "e39a34", "f6c04a", "fde07a", "fff6c4")
GEM = ramp("133556", "185675", "22808f", "3aaca7", "68d2bf", "a4ebd8", "e2fdf2")
VIOLET = ramp("22144a", "38216d", "563397", "7b4fc4", "a274e6", "c7a1f7", "ead6fe")
RED = ramp("3b1230", "5e1a38", "8a283f", "b93d43", "dd5d49", "f28c62", "fcc296")
PAPER = ramp("5b4252", "806264", "a88876", "ccae8e", "e6cfa9", "f5e6c6", "fffaea")
SAND = ramp("5a3f4c", "7e5d58", "a58065", "c8a577", "e0c48f", "f0dcae", "fbf0d2")
LEAF = ramp("12333a", "184a43", "256647", "3a8449", "5aa34d", "82bf58", "b3db76")
WATER = ramp("152a5c", "1d3f80", "2a5da6", "3b80c6", "5aa5dd", "8bcaec", "c8ebf6")
SNOW = ramp("4d5480", "6d78a3", "95a3c5", "bccadf", "dae5ef", "eff5f8", "ffffff")
COAL = ramp("0d0c1a", "151426", "1f1e33", "2c2b43", "3d3d57", "52536d", "6d6f87")
PINK = ramp("4a1b4b", "702a62", "9c4079", "c75f90", "e588a6", "f5b2bf", "fddcdc")


def grain(x, y, z, seed=0):
    n = (x * 374761393 + y * 668265263 + z * 2147483647 + seed * 1274126177) & 0xFFFFFFFF
    n = ((n ^ (n >> 13)) * 1274126177) & 0xFFFFFFFF
    return ((n ^ (n >> 16)) & 0xFFFF) / 65535


def patches(x, y, z, seed=0):
    """Two or three cubes of one shade next to each other, now and then one that stands out."""
    big = grain(x // 2, y // 2, z // 2, seed + 7)
    small = grain(x, y, z, seed)
    v = 0
    if big > 0.7:
        v += 0.55
    elif big < 0.28:
        v -= 0.55
    if small > 0.9:
        v += 0.6
    elif small < 0.1:
        v -= 0.6
    return v


class Scene:
    def __init__(self):
        self.v = {}

    def put(self, x, y, z, stuff, up=0.0, glow=False):
        """up: lighter or darker than the material is. glow: it gives light, and has no shade of its own."""
        self.v[x, y, z] = (stuff, up, glow)

    def cut(self, x, y, z):
        self.v.pop((x, y, z), None)

    def box(self, x, y, z, w, d, h, stuff, rough=0.0, up=0.0, glow=False, seed=0):
        for k in range(h):
            for j in range(d):
                for i in range(w):
                    n = patches(x + i, y + j, z + k, seed) * rough
                    self.put(x + i, y + j, z + k, stuff, up + n, glow)

    def clear(self, x, y, z, w, d, h):
        for k in range(h):
            for j in range(d):
                for i in range(w):
                    self.cut(x + i, y + j, z + k)

    def planks(self, x, y, z, w, d, h, stuff=WOOD, along="x", wide=3, seed=0):
        """Boards with a dark joint between them and an end here and there."""
        for k in range(h):
            for j in range(d):
                for i in range(w):
                    a, b = (i, j) if along == "x" else (j, i)
                    n = b // wide
                    up = (grain(n, 3, 1, seed) - 0.5) * 0.9
                    if b % wide == wide - 1:
                        up -= 1.1
                    elif (a + n * 5) % 11 == 0:
                        up -= 0.9
                    elif grain(a // 3, b, 5, seed) > 0.82:
                        up += 0.5
                    self.put(x + i, y + j, z + k, stuff, up)

    # ---- drawing

    def solid(self, x, y, z):
        return (x, y, z) in self.v

    def shaded(self, x, y, z):
        """Whether something stands between here and the light, which comes from the left, the front and above."""
        for n in range(1, 26):
            if (x - (n * 3) // 5, y + n // 4, z + n) in self.v:
                return not self.v[x - (n * 3) // 5, y + n // 4, z + n][2]
        return False

    def corner(self, x, y, z, face):
        """How closed in a face is by what stands around it."""
        if face == "top":
            around = [(x + a, y + b, z + 1) for a, b in ((1, 0), (-1, 0), (0, 1), (0, -1))]
        elif face == "left":
            around = [(x + 1, y + 1, z), (x - 1, y + 1, z), (x, y + 1, z - 1), (x, y + 1, z + 1)]
        else:
            around = [(x + 1, y + 1, z), (x + 1, y - 1, z), (x + 1, y, z - 1), (x + 1, y, z + 1)]
        return min(2, sum(p in self.v for p in around))

    def tone(self, p, face):
        x, y, z = p
        stuff, up, glow = self.v[p]
        if glow:
            return stuff[max(0, min(6, round(5 + up + {"top": 1, "left": 0, "right": -1}[face])))]
        value = 3 + up + {"top": 1.3, "left": 0.0, "right": -1.25}[face]
        value -= 0.5 * self.corner(x, y, z, face)
        if face == "top":
            if self.shaded(x, y, z + 1):
                value -= 1.5
            elif not self.solid(x, y + 1, z) or not self.solid(x + 1, y, z):
                value += 0.8
        elif face == "left" and self.shaded(x, y + 1, z):
            value -= 0.9
        # A light nearby warms what faces it.
        for (lx, ly, lz), reach in self.lights:
            far = math.dist((x, y, z), (lx, ly, lz))
            if far < reach:
                value += 2.2 * (1 - far / reach)
        return stuff[max(0, min(6, math.floor(value + 0.5)))]

    def image(self, margin=1):
        self.lights = [(p, r) for p, r in getattr(self, "lamps", [])]
        px = {}
        for p in sorted(self.v, key=lambda q: (q[0] + q[1] + q[2], q[2])):
            x, y, z = p
            sx, sy = 2 * (x - y), x + y - 2 * z
            if not self.solid(x, y, z + 1):
                c = self.tone(p, "top")
                for i in range(4):
                    px[sx + i - 2, sy] = c
            if not self.solid(x, y + 1, z):
                c = self.tone(p, "left")
                for i, j in ((0, 1), (1, 1), (0, 2), (1, 2)):
                    px[sx + i - 2, sy + j] = c
            if not self.solid(x + 1, y, z):
                c = self.tone(p, "right")
                for i, j in ((0, 1), (1, 1), (0, 2), (1, 2)):
                    px[sx + i, sy + j] = c
        x0, y0 = min(x for x, _ in px) - margin, min(y for _, y in px) - margin
        x1, y1 = max(x for x, _ in px) + margin, max(y for _, y in px) + margin
        im = Image.new("RGBA", (x1 - x0 + 1, y1 - y0 + 1))
        for (x, y), c in px.items():
            im.putpixel((x - x0, y - y0), c + (255,))
        return im


# ---- ground

def rounded(i, j, w, d, cut):
    a, b = min(i, w - 1 - i), min(j, d - 1 - j)
    return a + b >= cut


def island(s, w=22, d=22, top=GRASS, under=DIRT, deep=STONE, cut=3, x=0, y=0, seed=1, thick=9):
    """A piece of land with its upper side at z = 0, ragged below where it broke off."""
    for j in range(d):
        for i in range(w):
            if not rounded(i, j, w, d, cut):
                continue
            edge = min(i, j, w - 1 - i, d - 1 - j)
            hang = 3 + min(edge, 5) * 0.9 + grain((x + i) // 3, (y + j) // 3, 0, seed) * 5
            hang = min(thick, int(hang))
            skirt = 1 + (grain(i, j, 1, seed) > 0.45) + (grain(i // 2, j // 2, 2, seed) > 0.75)
            for k in range(hang):
                if k < skirt and top is not under:
                    stuff = top
                elif k < 4:
                    stuff = under
                else:
                    stuff = deep
                n = patches(x + i, y + j, -k, seed)
                if k == 0:
                    n *= 0.7
                s.put(x + i, y + j, -k, stuff, n - (0.35 if k > 4 else 0))


def tuft(s, x, y, tall=2, stuff=GRASS):
    for k in range(tall):
        s.put(x, y, 1 + k, stuff, 0.4 + k * 0.7)


def flower(s, x, y, stuff, tall=2):
    for k in range(tall):
        s.put(x, y, 1 + k, LEAF, 0.3)
    s.put(x, y, 1 + tall, stuff, 1.2)


def pebble(s, x, y, w=2, d=2, h=1, stuff=STONE):
    s.box(x, y, 1, w, d, h, stuff, 0.6)


# ---- the pictures

def chart():
    """Playtime, a column of blocks for every day."""
    s = Scene()
    island(s, 15, 31, STONE, STONE, SLATE, cut=2, seed=4, thick=8)
    days = [(4, DIRT, None), (7, STONE, None), (5, STONE, GOLD), (11, STONE, RED), (15, STONE, GEM)]
    w = 5
    for n, (tall, base, ore) in enumerate(days):
        x, y = 5, 25 - n * 6
        for k in range(tall):
            for j in range(w):
                for i in range(w):
                    s.put(x + i, y + j, 1 + k, base, patches(x + i, y + j, k, 20 + n) - (0.9 if (k + 1) % 5 == 0 else 0))
        # The top is what the day was made of.
        s.box(x, y, 1 + tall, w, w, 1, GRASS if n == 0 else ore or STONE, 0.6, up=0.2)
        if n == 0:
            for j, k in ((0, 0), (1, 0), (3, 0), (4, 0), (1, -1), (4, -1)):
                s.put(x + w - 1, y + j, tall + k, GRASS, 0)
            for i in (0, 1, 3):
                s.put(x + i, y + w - 1, tall, GRASS, 0)
        if ore:
            for b in range(tall // 5 + 1):
                z = 1 + b * 5
                turn = (b + n) % 2
                for j, k, up in ((1, 2, 2.2), (2, 2, 1.4), (2, 1, 0.8), (1, 1, 1.2), (3, 3, 1.8), (3, 2, 0.6)) if turn else ((3, 1, 2.0), (2, 1, 1.2), (3, 2, 1.6), (1, 3, 1.9), (0, 3, 1.0)):
                    if k + z <= tall:
                        s.put(x + w - 1, y + j, z + k, ore, up)
                for i, k, up in ((1, 1, 1.0), (2, 1, 0.4), (2, 2, 1.2), (3, 3, 0.6)) if turn else ((2, 2, 1.0), (3, 2, 0.2), (1, 3, 0.8), (3, 1, -0.2)):
                    if k + z <= tall:
                        s.put(x + i, y + w - 1, z + k, ore, up)
    # A flag on the best day.
    x, y, z = 7, 3, 17
    for k in range(10):
        s.put(x, y, z + k, WOOD, 0.8)
    for i in range(6):
        for k in range(5 if i < 5 else 3):
            wave = i in (2, 3)
            s.put(x + 1 + i, y, z + 9 - k - (1 if wave else 0), VIOLET, 0.5 if wave else 1.3)
    pebble(s, 11, 26, 2, 3)
    pebble(s, 12, 9, 1, 2)
    pebble(s, 2, 15, 2, 2)
    return s


def messages():
    """A mailbox with a letter that waits to be written."""
    s = Scene()
    island(s, 21, 21, seed=9)
    for j in range(21):
        for i in range(7, 12):
            if s.solid(i, j, 0) and grain(i, j, 3) > 0.12 and j > 8:
                s.put(i, j, 0, SAND, patches(i, j, 0, 5) * 0.7 - 0.3)
    s.box(8, 5, 1, 3, 3, 9, OAK, 0.8)
    s.planks(5, 2, 10, 9, 9, 1, OAK)
    # The box: rounded on top, its door is on the left.
    for k in range(8):
        inset = {6: 1, 7: 2}.get(k, 0)
        s.box(5 + inset, 2, 11 + k, 9 - inset * 2, 9, 1, RED, 0.35, up=0.1)
    for k in range(1, 6):
        for i in range(1, 8):
            s.put(5 + i, 10, 11 + k, RED, -1.0 if i in (1, 7) or k in (1, 5) else 0.5)
    s.put(9, 11, 14, GOLD, 1.2)
    # The little flag on its side, up.
    for k in range(6):
        s.put(14, 5, 14 + k, IRON, 1.6)
    s.box(14, 6, 17, 1, 3, 3, GOLD, 0, up=1.6)
    # A letter in the grass.
    for i in range(11):
        for k in range(7):
            fold = k == 6 - min(i, 10 - i) and k > 1 or k == 0
            s.put(11 + i - 1, 15, 1 + k, PAPER, -1.3 if fold else 0.9)
    s.box(14, 15, 3, 3, 1, 2, RED, 0, up=0.5)
    flower(s, 3, 13, PINK)
    flower(s, 4, 16, GOLD, 1)
    flower(s, 17, 6, PINK, 3)
    for x, y in ((2, 8), (4, 11), (16, 3), (18, 9), (14, 18), (3, 17), (6, 18)):
        tuft(s, x, y, 1 + (x + y) % 2)
    return s


def bridge():
    """Two pieces of land and a bridge that does not reach."""
    s = Scene()
    island(s, 12, 14, seed=3, x=0, y=0, cut=2, thick=9)
    island(s, 11, 13, seed=12, x=23, y=1, cut=2, thick=8)
    # The boards still up, and those on their way down.
    for i in list(range(9, 16)) + [20, 21, 22, 23, 24]:
        if i == 13:
            continue
        for j in range(5):
            s.put(i, 5 + j, 1 - (1 if i in (15, 20) else 0), WOOD, (grain(i, 0, 0) - 0.4) * 1.2 - (0.8 if j in (0, 4) else 0))
    for x, y, z in ((17, 6, -5), (18, 8, -9)):
        for j in range(4):
            s.put(x, y + j, z + j // 2, WOOD, 0.2)
    for x in (9, 24):
        for y in (4, 10):
            s.box(x, y, 1, 1, 1, 6, OAK, 0, up=0.5)
            s.put(x, y, 7, OAK, 1.6)
    # Ropes, hanging.
    for y in (4, 10):
        for i, z in ((10, 5), (11, 4), (12, 4), (13, 3), (14, 3), (15, 2), (15, 1), (15, 0), (15, -1)):
            s.put(i, y, z, PAPER, -0.6)
        for i, z in ((23, 5), (22, 4), (21, 3), (20, 2), (20, 1), (20, 0)):
            s.put(i, y, z, PAPER, -0.6)
    # A lantern on this side is lit, the one over there is out.
    s.box(3, 3, 1, 2, 2, 7, OAK, 0.4)
    s.box(2, 2, 8, 4, 4, 1, SLATE)
    s.box(2, 2, 9, 4, 4, 3, GOLD, 0, glow=True)
    s.box(2, 2, 12, 4, 4, 1, SLATE)
    s.box(3, 3, 13, 2, 2, 1, SLATE)
    s.lamps = [((3, 3, 9), 9)]
    s.box(28, 3, 1, 2, 2, 7, OAK, 0.4)
    s.box(27, 2, 8, 4, 4, 1, SLATE)
    s.box(27, 2, 9, 4, 4, 3, COAL, 0, up=0.8)
    s.box(27, 2, 12, 4, 4, 1, SLATE)
    s.box(28, 3, 13, 2, 2, 1, SLATE)
    for x, y in ((1, 9), (4, 11), (7, 2), (26, 11), (31, 8), (32, 5)):
        tuft(s, x, y, 1 + x % 2)
    flower(s, 6, 11, PINK, 1)
    return s


def star():
    """A stand for the one you like best."""
    s = Scene()
    island(s, 21, 21, STONE, STONE, SLATE, seed=6, thick=8)
    s.box(4, 4, 1, 13, 13, 1, SLATE, 0.6, up=0.4)
    s.box(6, 6, 2, 9, 9, 2, STONE, 0.6, up=0.3)
    s.box(7, 7, 4, 7, 7, 1, GOLD, 0.3, up=-0.4)
    # It looks straight at you: every step to the right goes one down on x and one up on y.
    rows = ["     #     ", "     #     ", "    ###    ", "    ###    ", "###########", " ######### ", "  #######  ", "  #######  ", " ######### ", " ###   ### ", " #       # "]
    for r, row in enumerate(rows):
        for i, c in enumerate(row):
            if c != "#":
                continue
            rim = r == 0 or rows[r - 1][i] != "#" or i == 0 or row[i - 1] != "#"
            low = r == len(rows) - 1 or rows[r + 1][i] != "#" or r > 7
            for k in range(2):
                z = 5 + (len(rows) - 1 - r) * 2 + k
                up = 0.4 if rim else -1.6 if low else -0.9
                s.put(6 + i, 15 - i, z, GOLD, up, True)
                s.put(5 + i, 15 - i, z, GOLD, up, True)
    # Amethyst grows around it.
    for x, y, h in ((2, 14, 6), (3, 15, 4), (1, 15, 2), (3, 13, 2), (16, 2, 7), (17, 3, 4), (15, 3, 3), (17, 1, 2), (16, 17, 3), (17, 16, 5), (18, 17, 2)):
        for k in range(h):
            s.put(x, y, 1 + k, VIOLET, 0.2 + k * 0.45)
    for x, y in ((4, 18), (18, 7), (12, 19)):
        s.put(x, y, 1, VIOLET, 0.6)
    return s


def chest():
    """Open, and empty."""
    s = Scene()
    island(s, 23, 21, seed=14)
    x, y, w, d = 4, 5, 15, 11
    s.planks(x, y, 1, w, d, 8, WOOD, "x", 4, 3)
    # Boards on its sides lie on top of each other.
    for k in range(8):
        for i in range(w):
            s.put(x + i, y + d - 1, 1 + k, WOOD, (-1.0 if k in (3,) else 0.1) + (0.5 if grain(i // 3, k, 2) > 0.75 else 0))
        for j in range(d):
            s.put(x + w - 1, y + j, 1 + k, WOOD, (-0.9 if k in (3,) else 0.1) + (0.5 if grain(j // 3, k, 4) > 0.75 else 0))
    for k in range(8):
        for i, j in ((0, d - 1), (w - 1, d - 1), (w - 1, 0), (0, 0)):
            s.put(x + i, y + j, 1 + k, OAK, 0.5)
    for i in range(w):
        for j in range(d):
            if i in (0, w - 1) or j in (0, d - 1):
                s.put(x + i, y + j, 8, OAK, 0.7)
                s.put(x + i, y + j, 1, OAK, 0.2)
    s.clear(x + 1, y + 1, 3, w - 2, d - 2, 6)
    for i in range(1, w - 1):
        for j in range(1, d - 1):
            s.put(x + i, y + j, 2, OAK, -1.2)
    # The lid, all the way back.
    for i in range(w):
        for k in range(10):
            for n in range(4):
                edge = i in (0, w - 1) or k in (0, 9)
                if n == 3 and not edge:
                    continue
                s.put(x + i, y - 4 + n, 9 + k, OAK if edge else WOOD, 0.5 if edge else -0.9 - (0.7 if k % 4 == 0 else 0))
    # The lock hangs on the front.
    s.box(x + 6, y + d, 5, 3, 1, 4, IRON, 0, up=0.6)
    s.put(x + 7, y + d, 6, COAL, 0)
    # What was left in there.
    s.put(x + 4, y + 7, 3, GEM, 1.6)
    # Somebody has been here.
    flower(s, 20, 17, PINK, 1)
    flower(s, 2, 18, GOLD, 2)
    for a, b in ((1, 12), (2, 15), (8, 18), (15, 18), (20, 7), (21, 12), (2, 4)):
        tuft(s, a, b, 1 + (a + b) % 2)
    pebble(s, 19, 14, 2, 2)
    return s


def book():
    """An open book on its stand, with nothing written in it yet."""
    s = Scene()
    island(s, 21, 21, STONE, STONE, SLATE, seed=21, thick=8)
    # Carpet.
    for i in range(3, 18):
        for j in range(3, 18):
            rim = i in (3, 17) or j in (3, 17)
            inner = i in (5, 15) or j in (5, 15)
            s.put(i, j, 1, GOLD if inner and not rim else VIOLET, -0.3 if rim else 0.1)
    s.planks(6, 5, 2, 9, 9, 1, OAK)
    s.planks(8, 6, 3, 5, 6, 8, WOOD, "x", 3, 2)
    # The desk leans to whoever reads.
    for j in range(12):
        z = 19 - j
        for i in range(17):
            s.box(2 + i, 3 + j, z - 3, 1, 1, 3, OAK, 0, up=0.6 if i in (0, 16) or j in (0, 11) else 0)
        if not 0 < j < 11:
            continue
        for i in range(1, 16):
            side = i - 8
            if side == 0:
                stuff, up = PAPER, -2.0
            elif i in (1, 15) or j == 10:
                stuff, up = RED, 0
            else:
                stuff, up = PAPER, 0.7 if abs(side) > 1 else -0.5
                if j in (2, 4, 6) and 2 < i < (7 if j != 6 else 5):
                    up = -1.3
            # Paper is bright whichever way it faces.
            s.put(2 + i, 3 + j, z, stuff, up - 1.2 if stuff is PAPER else up, stuff is PAPER)
    # The ribbon hangs over the edge.
    for k in range(5):
        s.put(12, 15, 7 - k + 1, RED, 1.0)
    s.put(12, 14, 9, RED, 1.0)
    # Candles to read by.
    for x, y, h in ((2, 18, 4), (18, 4, 6), (17, 17, 2)):
        s.box(x, y, 1, 2, 2, h, PAPER, 0, up=0.4)
        s.put(x, y, 1 + h, GOLD, 0.6, True)
        s.put(x, y, 2 + h, GOLD, 1.5, True)
    s.lamps = [((2, 18, 6), 6), ((18, 4, 8), 6)]
    return s


def land():
    """A world of which only a part is there."""
    s = Scene()
    full = 26
    for i in range(full):
        for j in range(full):
            # Finished on the left, not yet on the right.
            done = i * 0.8 - j * 0.35 + (grain(i // 3, j // 3, 9) - 0.5) * 7
            if done > 11 or not rounded(i, j, full, full, 2) or i > 20:
                continue
            hill = 9.5 * math.exp(-((i - 6) ** 2 + (j - 6) ** 2) / 15) + 1.6 * math.exp(-((i - 5) ** 2 + (j - 20) ** 2) / 16)
            z = int(hill + grain(i // 2, j // 2, 6) * 0.9)
            river = abs(j - 14 - 2 * math.sin(i / 3)) < 1.7
            for k in range(-6 + int(grain(i // 2, j // 2, 4) * 3), z + 1):
                if river and k == z:
                    continue
                if z > 7 and k > 6:
                    stuff = SNOW
                elif z > 3 and k > 2:
                    stuff = STONE
                else:
                    stuff = GRASS if k >= z - (grain(i, j, 1) > 0.5) else DIRT if k > -4 else STONE
                if river and k == z - 1:
                    stuff = WATER
                s.put(i, j, k, stuff, patches(i, j, k, 31) * (0.7 if k == z else 1) + (0.8 if stuff is WATER else 0))
    for i, j, z, stuff in ((17, 5, 1, GRASS), (19, 9, -1, DIRT), (18, 17, -2, DIRT), (21, 13, 2, GRASS), (22, 9, -3, STONE), (22, 18, -1, DIRT), (23, 4, 2, GRASS), (25, 14, 0, STONE)):
        far = 1 if i > 20 else 2
        s.box(i, j, z, far, far, far, stuff, 0.6, up=0.4)
    for x, y, tall in ((11, 19, 4), (4, 20, 4), (2, 12, 3), (12, 10, 3)):
        tree(s, x, y, tall)
    return s


def tree(s, x, y, tall=4, size=2, stuff=LEAF):
    ground = max((z for (a, b, z) in s.v if (a, b) == (x, y)), default=0)
    for k in range(tall):
        s.put(x, y, ground + 1 + k, OAK, 0.6)
    z = ground + tall
    for k in range(size * 2):
        r = size + 0.4 - max(0, k - 1) * 0.62
        for i in range(-size, size + 1):
            for j in range(-size, size + 1):
                if i * i + j * j <= r * r + 0.6:
                    s.put(x + i, y + j, z + k, stuff, patches(x + i, y + j, z + k, 40) + k * 0.15)


def camp():
    """A fire, and room around it."""
    s = Scene()
    island(s, 25, 25, seed=17, cut=4)
    for i in range(7, 18):
        for j in range(7, 18):
            if (i - 12) ** 2 + (j - 12) ** 2 < 27 + grain(i, j, 2) * 8:
                s.put(i, j, 0, DIRT, patches(i, j, 0, 2) + 0.4)
    # Stones in a ring.
    for a in range(12):
        x, y = 12 + round(3.6 * math.cos(a * math.pi / 6)), 12 + round(3.6 * math.sin(a * math.pi / 6))
        s.put(x, y, 1, STONE, 0.5 - (a % 3) * 0.5)
        if a % 2:
            s.put(x, y, 1, STONE, -0.4)
    for n in range(-2, 3):
        s.put(12 + n, 12, 1, OAK, 0.2)
        s.put(12, 12 + n, 2 if abs(n) < 2 else 1, OAK, 0.4)
    flame = {(0, 0): 11, (1, 0): 7, (-1, 0): 9, (0, 1): 8, (0, -1): 8, (1, 1): 5, (-1, 1): 6, (-1, -1): 6, (1, -1): 5, (2, 0): 3, (0, 2): 4, (-2, 0): 4, (0, -2): 3}
    for (i, j), h in flame.items():
        for k in range(h):
            part = k / h
            edge = abs(i) + abs(j) > 1
            s.put(12 + i, 12 + j, 2 + k, RED if part > (0.35 if edge else 0.6) else GOLD, -0.4 if edge else 0.2 if part > 0.3 else 0.9, True)
    s.put(14, 11, 13, RED, 0, True)
    s.put(11, 12, 16, GOLD, -0.6, True)
    s.lamps = [((12, 12, 3), 10)]
    # Two logs to sit on, with a place free on both.
    for x, y, w, d in ((8, 2, 10, 3), (2, 8, 3, 10)):
        for k in range(3):
            for i in range(w):
                for j in range(d):
                    a, b = (i, j) if w > d else (j, i)
                    end = a in (0, max(w, d) - 1)
                    s.put(x + i, y + j, 1 + k, WOOD if end else OAK, (0.9 if b == 1 and k == 1 else 0) if end else patches(a, b, k, 8) * 0.8)
    tree(s, 21, 5, 5, 3)
    flower(s, 5, 21, PINK, 1)
    flower(s, 20, 19, GOLD, 1)
    for a, b in ((3, 6), (6, 5), (1, 17), (8, 21), (16, 21), (21, 14), (22, 11), (19, 2), (11, 22)):
        tuft(s, a, b, 1 + (a + b) % 2)
    return s


def banner():
    """A pole with a plain cloth."""
    s = Scene()
    island(s, 19, 19, STONE, STONE, SLATE, seed=25, thick=8)
    s.box(4, 6, 1, 11, 6, 1, STONE, 0.6, up=0.2)
    s.box(8, 7, 2, 3, 3, 1, SLATE, 0.4)
    s.box(9, 8, 3, 1, 1, 25, OAK, 0, up=0.5)
    s.box(3, 8, 26, 13, 1, 1, OAK, 0, up=0.7)
    s.put(2, 8, 26, GOLD, 1)
    s.put(16, 8, 26, GOLD, 1)
    s.put(9, 8, 28, GOLD, 1.4)
    for i in range(11):
        # It hangs in folds and is torn at the end.
        low = [7, 6, 7, 8, 7, 6, 5, 6, 7, 6, 7][i]
        fold = [0.5, 0.2, -0.5, -0.2, 0.6, 0.9, 0.3, -0.5, 0, 0.6, 0.2][i]
        for z in range(low, 27):
            stuff = VIOLET
            up = fold
            if i in (1, 9) or z in (24,) and 1 <= i <= 9 or z == 9 and 1 <= i <= 9:
                stuff = GOLD
                up = fold * 0.6
            s.put(4 + i, 9, z, stuff, up)
    for x, y in ((3, 13), (15, 3), (14, 14)):
        s.box(x, y, 1, 2, 2, 1, STONE, 0.5)
    for x, y in ((2, 9), (6, 15), (12, 16), (16, 8)):
        tuft(s, x, y, 1 + x % 2)
    return s


def stand():
    """A mirror with nobody in front of it."""
    s = Scene()
    island(s, 21, 19, OAK, OAK, DIRT, seed=28, thick=6)
    for i in range(21):
        for j in range(19):
            if s.solid(i, j, 0):
                n = j // 4
                s.put(i, j, 0, WOOD, (grain(n, 1, 1) - 0.5) * 0.9 - (1.1 if j % 4 == 3 else 0) - (0.8 if (i + n * 7) % 13 == 0 else 0))
    for i in range(3, 18):
        for j in range(7, 17):
            rim = i in (3, 17) or j in (7, 16)
            s.put(i, j, 1, GOLD if rim else RED, -0.2 if rim else patches(i, j, 0, 6) * 0.4)
    # The mirror: cut corners, a gold frame, two streaks of light.
    for i in range(13):
        for k in range(23):
            a, b = min(i, 12 - i), min(k, 22 - k)
            if k > 11 and a + b < 3:
                continue
            rim = a == 0 or b == 0 or k > 11 and a + b == 3
            for n in range(2):
                if rim:
                    s.put(4 + i, 4 + n, 2 + k, GOLD, 0.9 if i < 6 or k > 16 else 0.1)
                else:
                    streak = i - k // 1 + 14 in (3, 4, 7) or i - k + 5 in (3, 4)
                    s.put(4 + i, 4 + n, 2 + k, WATER, 2.6 if streak else 0.9 - (0.7 if k < 8 else 0))
    s.box(2, 3, 1, 3, 4, 2, OAK, 0, up=0.6)
    s.box(16, 3, 1, 3, 4, 2, OAK, 0, up=0.6)
    s.put(10, 5, 25, GEM, 1.6)
    # A stool, with a hat on it.
    for i, j in ((12, 12), (16, 12), (12, 15), (16, 15)):
        s.box(i, j, 1, 1, 1, 3, OAK, 0, up=0.4)
    s.box(12, 12, 4, 5, 4, 1, WOOD, 0, up=0.7)
    s.box(12, 12, 5, 5, 4, 1, VIOLET, 0, up=0.2)
    s.box(13, 13, 6, 3, 2, 3, VIOLET, 0, up=0.7)
    s.box(13, 13, 6, 3, 2, 1, GOLD, 0, up=0.5)
    return s


def dug():
    """Somebody dug here and found nothing."""
    s = Scene()
    island(s, 23, 23, seed=33, thick=10)
    for i in range(23):
        for j in range(23):
            far = (i - 14) ** 2 / 32 + (j - 10) ** 2 / 32
            deep = 8 - int(far * 6.6 + grain(i // 2, j // 2, 3) * 1.2)
            if deep > 0 and i < 21 and j < 21:
                for k in range(deep):
                    s.cut(i, j, -k)
                for k in range(deep, deep + 3):
                    s.put(i, j, -k, DIRT if k < 5 else COAL, patches(i, j, -k, 3) * 0.6 - 0.3 - k * 0.3 + (1.6 if k > 4 else 0))
    # What came out of it.
    for i in range(10):
        for j in range(9):
            h = 5.6 - math.hypot(i - 4.5, j - 4) * 1.25 + grain(i, j, 8) * 0.9
            for k in range(int(h)):
                if s.solid(1 + i, 13 + j, 0):
                    s.put(1 + i, 13 + j, 1 + k, DIRT, patches(i, j, k, 11) + 0.3)
    # The shovel stands in the heap.
    x, y = 6, 17
    s.box(x - 1, y, 4, 4, 1, 5, IRON, 0, up=0.6)
    s.box(x, y, 9, 2, 1, 1, IRON, 0, up=1.2)
    s.box(x, y, 10, 1, 1, 12, WOOD, 0, up=0.8)
    s.box(x - 1, y, 22, 4, 1, 1, WOOD, 0, up=1.3)
    s.box(x - 1, y, 21, 1, 1, 1, WOOD, 0, up=0.6)
    s.box(x + 2, y, 21, 1, 1, 1, WOOD, 0, up=0.6)
    flower(s, 19, 20, PINK, 2)
    flower(s, 4, 4, GOLD, 1)
    for a, b in ((3, 8), (7, 2), (12, 2), (21, 5), (21, 17), (15, 20), (12, 20), (2, 6)):
        tuft(s, a, b, 1 + (a + b) % 2)
    s.box(6, 5, 1, 3, 3, 2, STONE, 0.7)
    s.put(7, 6, 3, STONE, 0.4)
    return s


def broken():
    """A furnace that gave up."""
    s = Scene()
    island(s, 21, 21, seed=37)
    x, y, w = 4, 4, 12
    for k in range(13):
        for i in range(w):
            for j in range(w):
                row = k // 3
                joint = k % 3 == 2 or (i + row * 3) % 6 == 5 and j == w - 1 or (j + row * 3) % 6 == 5 and i == w - 1
                s.put(x + i, y + j, 1 + k, STONE, -0.9 if joint else patches(i // 2, j // 2, row, 12) * 0.7 + 0.5)
    s.box(x, y, 14, w, w, 1, SLATE, 0.4, up=0.9)
    # The mouth, cold but for one coal.
    for i in range(2, 10):
        for k in range(2, 8):
            if (i in (2, 9) and k == 7):
                continue
            s.cut(x + i, y + w - 1, 1 + k)
            s.put(x + i, y + w - 2, 1 + k, COAL, -0.3)
    for i in range(2, 10):
        s.put(x + i, y + w - 1, 3, COAL, 0.6 + (i % 3) * 0.3)
    for i, k, stuff in ((4, 3, RED), (5, 3, GOLD), (6, 3, RED), (5, 4, RED)):
        s.put(x + i, y + w - 1, k, stuff, -0.4, True)
    s.box(x + 2, y + w - 1, 10, 8, 1, 1, SLATE, 0, up=0.7)
    # A crack runs down its right side.
    for j, k in ((3, 14), (3, 13), (4, 12), (4, 11), (5, 10), (4, 9), (5, 8), (6, 7), (6, 6), (5, 9), (7, 5), (3, 11), (2, 10), (7, 8), (8, 7)):
        s.put(x + w - 1, y + j, k, COAL, 0.2)
    for a, b, c in ((w - 1, 2, 14), (w - 1, 3, 14), (w - 2, 3, 14), (w - 1, 4, 14), (w - 1, 3, 13), (w - 1, 4, 13)):
        s.cut(x + a, y + b, c)
    for a, b in ((17, 8), (18, 10), (17, 12), (19, 7)):
        s.put(a, b, 1, STONE, 0.4)
    s.box(17, 9, 1, 2, 1, 2, STONE, 0.6)
    # Smoke.
    for a, b, c, r, up in ((9, 9, 17, 2, -0.6), (8, 9, 20, 2, 0.1), (9, 8, 23, 2, 0.6), (7, 8, 26, 1, 0.9), (8, 8, 28, 1, 1.2)):
        for i in range(-r, r + 1):
            for j in range(-r, r + 1):
                for k in range(-r + 1, r):
                    if i * i + j * j + k * k * 2 <= r * r + 0.5:
                        s.put(a + i, b + j, c + k, STONE, up + grain(a + i, b + j, c + k) * 0.4)
    return s


def glass():
    """An hourglass, still running."""
    s = Scene()
    island(s, 21, 21, SAND, SAND, SAND, seed=41, thick=8)
    c = 10
    def disc(z, r, stuff, up=0.0, rough=0.0):
        for i in range(-8, 9):
            for j in range(-8, 9):
                if i * i + j * j <= r * r + 0.5:
                    s.put(c + i, c + j, z, stuff, up + patches(i, j, z, 3) * rough)
    disc(1, 7, OAK, 0.2)
    disc(2, 6.4, WOOD, 0.4)
    shape = [5, 5, 5, 5, 4, 3, 2, 1, 1, 2, 3, 4, 5, 5, 5, 5]
    for n, r in enumerate(shape):
        z = 3 + n
        low = n < 3
        high = 9 <= n < 13
        for i in range(-r, r + 1):
            for j in range(-r, r + 1):
                far = i * i + j * j
                if far > r * r + 0.5:
                    continue
                if low or high or n in (7, 8):
                    s.put(c + i, c + j, z, GOLD, (0.4 if n % 2 else 0) + patches(i, j, n, 2) * 0.5)
                else:
                    s.put(c + i, c + j, z, GEM, 0.8 + (1.6 if i - j in (-3, -4) else 0))
    disc(19, 6.4, WOOD, 0.4)
    disc(20, 7, OAK, 0.6)
    for i, j in ((6, -3), (-3, 6), (6, 4)):
        for z in range(2, 20):
            s.put(c + i, c + j, z, WOOD, 0.8 if z % 6 else -0.4)
    # Cactus, for scale.
    s.box(1, 13, 1, 2, 2, 6, LEAF, 0.6, up=0.3)
    s.put(1, 15, 3, LEAF, 0.6)
    s.put(1, 15, 4, LEAF, 0.8)
    s.put(1, 13, 7, PINK, 1)
    s.box(17, 3, 1, 2, 1, 1, WOOD, 0.3)
    s.box(16, 17, 1, 3, 2, 1, STONE, 0.6)
    return s


def tidy():
    """Everything is in its place: a garden with nothing to do in it."""
    s = Scene()
    island(s, 23, 23, seed=45)
    for n in range(17):
        for i, j in ((3 + n, 3), (3, 3 + n), (3 + n, 19), (19, 3 + n)):
            if j == 19 and 9 <= i <= 12:
                continue
            if n % 4 == 0 or j == 19 and i in (8, 13):
                s.box(i, j, 1, 1, 1, 3, WOOD, 0, up=0.9)
            else:
                s.put(i, j, 2, WOOD, 0.9)
    for j in range(9, 23):
        for i in (10, 11):
            if s.solid(i, j, 0):
                s.put(i, j, 0, STONE, 0.9 if (j + i) % 3 else 0)
    tree(s, 11, 8, 8, 4)
    for i, j in ((8, 6), (13, 9), (10, 5), (12, 11), (9, 10), (14, 7)):
        for z in range(24, 5, -1):
            if s.solid(i, j, z):
                s.put(i, j, z, RED, 0.9)
                break
    spots = [(i, j) for i in (5, 7, 14, 16) for j in (13, 15, 17)]
    for i, j in ((a, b) for a in range(5, 9) for b in range(12, 18)):
        s.put(i, j, 0, DIRT, 0.2)
        s.put(i + 9, j, 0, DIRT, 0.2)
    for n, (i, j) in enumerate(spots):
        flower(s, i, j, (PINK, GOLD, VIOLET)[n % 3], 1)
    return s


ALL = {"chart": chart, "messages": messages, "bridge": bridge, "star": star, "chest": chest, "book": book, "land": land, "camp": camp, "banner": banner, "stand": stand,
       "dug": dug, "broken": broken, "glass": glass, "tidy": tidy}

if __name__ == "__main__":
    OUT.mkdir(parents=True, exist_ok=True)
    for name in sys.argv[1:] or ALL:
        ALL[name]().image().save(OUT / f"{name}.png", optimize=True)
        print(name)
