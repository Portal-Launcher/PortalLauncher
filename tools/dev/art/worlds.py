"""Covers for instances that have no picture of their own: twelve small worlds.

Built from the same cubes, seen from the same corner and lit by the same sun as
the lands in dioramas.py, and cut out like them: the launcher sets each on a
ground in the colour of the instance's own icon, so two side by side differ even
when they drew the same land.

    python tools/dev/art/worlds.py           all twelve, into launcher/qml/Portal/controls/worlds
    python tools/dev/art/worlds.py taiga     just that one
    python tools/dev/art/worlds.py --sheet   and a sheet of them all beside this file, to look at
"""
import math
import sys
from pathlib import Path

from PIL import Image

import dioramas as d
from dioramas import Model, grain, island, lantern, rgb, tree, tuft

OUT = Path(__file__).resolve().parents[3] / "launcher" / "qml" / "Portal" / "controls" / "worlds"
SIZE = (1152, 648)

SNOW = rgb("#eceaf8")
ICE = rgb("#a8d3f2")
PINE = rgb("#2f6f6a")
PINE_PALE = rgb("#418a80")
SAND = rgb("#e3b97f")
SAND_DEEP = rgb("#c9955f")
CLAY = rgb("#c66a48")
CLAY_PALE = rgb("#e7a15c")
CLAY_CREAM = rgb("#f2d6a2")
CACTUS = rgb("#4f9c6c")
WATER = rgb("#4fb3dc")
WATER_DEEP = rgb("#3b8fc4")
PALM = rgb("#58a86a")
MYCEL = rgb("#9480b0")
CAP = rgb("#de5670")
CAP_TAN = rgb("#d9a66f")
STEM = rgb("#efe6d6")
BASALT = rgb("#5d5468")
BASALT_DEEP = rgb("#463f50")
LAVA = rgb("#ff8a3c")
LAVA_PALE = rgb("#ffd27a")
ENDSTONE = rgb("#e4dca6")
ENDSTONE_DEEP = rgb("#bdb47f")
GLOOM = rgb("#327c7a")
GLOOM_DEEP = rgb("#255d62")
GLOW = rgb("#7df2e2")
ROOF = rgb("#c4524b")
ROOF_DEEP = rgb("#9b3f3f")
WALL = rgb("#e9d9bd")
MURK = rgb("#73975a")
MURK_WATER = rgb("#4a7f78")
ROCK = rgb("#8a86a6")
ROCK_DEEP = rgb("#6c6889")
MEADOW = rgb("#74c27a")
OAK = rgb("#4c9a5a")
OAK_PALE = rgb("#66b36a")
FLOWER = rgb("#ffd166")
FLOWER_RED = rgb("#ff7d8a")


# ---- pieces


def mound(m, cx, cy, radius, height, top, body, salt=0, lump=2, squash=1.0):
    """A hill of stepped rings on the ground, its foot at z = 0."""
    for level in range(0, height, lump):
        r = radius * (1.0 - level / (height + lump)) ** 0.8
        for bx in range(int(-r) - lump, int(r) + lump, lump):
            for by in range(int(-r) - lump, int(r) + lump, lump):
                mx, my = bx + lump / 2, by + lump / 2
                ang = math.atan2(my, mx)
                wob = 1.0 + 0.12 * math.sin(ang * 3 + salt + level)
                if math.hypot(mx, my * squash) > r * wob:
                    continue
                for x in range(bx, bx + lump):
                    for y in range(by, by + lump):
                        for z in range(level, level + lump):
                            base = top if not m.has(cx + x, cy + y, z + lump) and z == level + lump - 1 else body
                            k = grain((cx + x) // lump, (cy + y) // lump, z // lump, salt + 5) - 0.5
                            m.put(cx + x, cy + y, z, tuple(min(1.0, max(0.0, v * (1.0 + 0.14 * k))) for v in base))
    # a second pass, now that the rings are all there, to cap whatever is open to the sky
    for (x, y, z) in list(m.cubes):
        if z >= 0 and cx - radius - 2 <= x <= cx + radius + 2 and cy - radius - 2 <= y <= cy + radius + 2:
            if not m.has(x, y, z + 1) and m.cubes[(x, y, z)][1] is False:
                colour = m.cubes[(x, y, z)][0]
                if _near(colour, body):
                    k = grain(x // lump, y // lump, z // lump, salt + 5) - 0.5
                    m.put(x, y, z, tuple(min(1.0, max(0.0, v * (1.0 + 0.14 * k))) for v in top))


def _near(a, b):
    return sum(abs(a[i] - b[i]) for i in range(3)) < 0.22


def pond(m, cx, cy, radius, water=WATER, deep=WATER_DEEP, squash=1.0, salt=0):
    """Swaps the top of the ground for water inside a ragged ring."""
    for x in range(cx - radius - 1, cx + radius + 2):
        for y in range(cy - radius - 1, cy + radius + 2):
            ang = math.atan2(y - cy, x - cx)
            wob = 1.0 + 0.16 * math.sin(ang * 3 + salt)
            dist = math.hypot(x - cx, (y - cy) * squash)
            if dist <= radius * wob and m.has(x, y, -1):
                m.cut(x, y, 0)
                m.put(x, y, -1, deep if dist < radius * 0.55 else water)


def pine(m, x, y, height=11, leaf=PINE, pale=PINE_PALE, snow=None):
    m.box(x, y, 0, x, y, height - 2, d.BARK)
    z = 2
    r = 3
    while z < height:
        for dx in range(-r, r + 1):
            for dy in range(-r, r + 1):
                if abs(dx) + abs(dy) <= r and (dx or dy or z > height - 3):
                    c = pale if grain(x + dx, y + dy, z, 3) > 0.7 else leaf
                    m.put(x + dx, y + dy, z, c)
                    if snow and r > 0 and abs(dx) + abs(dy) <= r - 1 and grain(x + dx, y + dy, z, 8) > 0.35:
                        m.put(x + dx, y + dy, z + 1, snow)
        z += 2
        r = max(0, r - 1) if z % 4 == 0 or r > 2 else r
    m.put(x, y, height, snow or pale)


def cactus(m, x, y, height=6):
    m.box(x, y, 0, x + 1, y + 1, height - 1, CACTUS, block=2)
    m.box(x + 2, y, 2, x + 2, y + 1, 2, CACTUS)
    m.box(x + 3, y, 2, x + 3, y + 1, 4, CACTUS)
    m.box(x - 1, y, 3, x - 1, y + 1, 3, CACTUS)
    m.box(x - 2, y, 3, x - 2, y + 1, 5, CACTUS)


def pillar(m, x, y, wide, bands, lump=2):
    """A stack of coloured bands, each (height, colour)."""
    z = 0
    for (h, c) in bands:
        m.box(x, y, z, x + wide - 1, y + wide - 1, z + h - 1, c, block=lump)
        z += h
    return z


def mushroom(m, x, y, height=8, radius=4, cap=CAP, spot=STEM):
    m.box(x, y, 0, x + 1, y + 1, height - 1, STEM, block=2)
    for dx in range(-radius, radius + 2):
        for dy in range(-radius, radius + 2):
            edge = max(abs(dx - 0.5), abs(dy - 0.5))
            if edge > radius + 0.5 or (edge > radius - 0.5 and abs(abs(dx - 0.5) - abs(dy - 0.5)) < 1):
                continue
            c = spot if grain((x + dx) // 2, (y + dy) // 2, 0, 13) > 0.78 else cap
            m.put(x + dx, y + dy, height, c)
            if edge < radius - 1:
                m.put(x + dx, y + dy, height + 1, c)
            if edge > radius - 1.5:
                m.put(x + dx, y + dy, height - 1, cap)


def house(m, x, y, wide=7, deep=6, wall=WALL, roof=ROOF, roof_deep=ROOF_DEEP):
    m.box(x, y, 0, x + wide - 1, y + deep - 1, 3, wall, block=0)
    m.box(x, y, 0, x + wide - 1, y + deep - 1, 0, d.STONE_PALE, block=2)
    for cx in (x, x + wide - 1):
        for cy in (y, y + deep - 1):
            m.box(cx, cy, 0, cx, cy, 3, d.WOOD_DEEP)
    # a door on the left front, a lit window on the right front
    m.box(x + wide // 2, y + deep - 1, 1, x + wide // 2, y + deep - 1, 2, d.WOOD_DEEP)
    m.box(x + wide - 1, y + 2, 2, x + wide - 1, y + 3, 2, d.AMBER, lit=True)
    m.lamp(x + wide, y + 2, 2, d.AMBER, 7, 0.8)
    # a pitched roof running along x
    for step in range(0, deep // 2 + 1):
        z = 4 + step
        c = roof if step % 2 == 0 else roof_deep
        m.box(x - 1, y - 1 + step, z, x + wide, y + deep - step, z, c)
    m.box(x + 1, y + 1, 4, x + 1, y + 1, 4 + deep // 2 + 2, d.STONE_PALE)


def palm(m, x, y, height=9):
    lean = 0
    for z in range(height):
        if z in (3, 6):
            lean += 1
        m.put(x + lean, y, z, d.WOOD_DEEP if z % 2 else d.WOOD)
    tx, tz = x + lean, height
    for (dx, dy) in ((1, 0), (-1, 0), (0, 1), (0, -1)):
        for i in range(1, 5):
            m.put(tx + dx * i, y + dy * i, tz - (0 if i < 3 else i - 2), PALM)
    m.put(tx, y, tz, PALM)
    m.put(tx, y, tz - 1, d.GOLD)


def crystal(m, x, y, height, colour, reach=8, power=0.9):
    m.box(x, y, 0, x, y, height - 1, colour, lit=True)
    m.put(x + 1, y, 0, colour, lit=True)
    m.put(x, y + 1, 1, colour, lit=True)
    m.lamp(x, y, height, colour, reach, power)


def dots(m, places, colour, lit=False):
    for (x, y) in places:
        if m.has(x, y, -1) and not m.has(x, y, 0):
            m.put(x, y, 0, colour, lit)


def scatter(m, radius, count, salt, colour, lit=False):
    """Little cubes strewn on open ground, the same every run."""
    n = 0
    i = 0
    while n < count and i < 4000:
        i += 1
        x = int((grain(i, 1, salt) * 2 - 1) * radius)
        y = int((grain(i, 2, salt) * 2 - 1) * radius)
        if m.has(x, y, -1) and not m.has(x, y, 0) and m.cubes[(x, y, -1)][1] is False:
            m.put(x, y, 0, colour, lit)
            n += 1


# ---- the worlds


def meadow():
    m = Model()
    island(m, 17, depth=9, salt=11, top=MEADOW)
    mound(m, -6, -7, 7, 4, MEADOW, d.DIRT, salt=2)
    tree(m, -7, -8, height=8, crown=OAK, pale=OAK_PALE, salt=1)
    tree(m, 7, -9, height=7, crown=OAK, pale=OAK_PALE, salt=4)
    tree(m, -12, 5, height=6, crown=OAK, pale=OAK_PALE, salt=6)
    pond(m, 6, 5, 4, salt=3)
    scatter(m, 15, 12, 21, FLOWER)
    scatter(m, 15, 8, 22, FLOWER_RED)
    scatter(m, 15, 10, 23, d.MOSS)
    return m, "#1c2148"


def grove():
    m = Model()
    island(m, 17, depth=9, salt=12)
    mound(m, 5, -6, 8, 4, d.GRASS, d.DIRT, salt=5)
    tree(m, 5, -7, height=9, salt=2)
    tree(m, -8, -6, height=8, salt=3)
    tree(m, -3, 6, height=7, salt=5)
    tree(m, 11, 4, height=6, salt=7)
    lantern(m, -11, 6, post=3, colour=d.VIOLET, pale=d.VIOLET_PALE, reach=10)
    scatter(m, 15, 22, 31, d.BLOSSOM_PALE)
    scatter(m, 15, 8, 32, d.MOSS)
    return m, "#2a1a45"


def taiga():
    m = Model()
    island(m, 17, depth=9, salt=13, top=SNOW)
    mound(m, -5, -6, 9, 6, SNOW, d.STONE_PALE, salt=1)
    pine(m, -6, -7, height=12, snow=SNOW)
    pine(m, 6, -9, height=11, snow=SNOW)
    pine(m, -12, 3, height=9, snow=SNOW)
    pine(m, 11, -1, height=9, snow=SNOW)
    pine(m, 1, 9, height=8, snow=SNOW)
    pond(m, 6, 5, 4, water=ICE, deep=rgb("#8fc0e8"), salt=2)
    scatter(m, 15, 6, 41, d.STONE_PALE)
    return m, "#142a47"


def mesa():
    m = Model()
    island(m, 17, depth=9, salt=14, top=SAND, soil=SAND_DEEP, rock=CLAY, rock_deep=rgb("#a2543c"))
    bands = [(2, CLAY), (2, CLAY_PALE), (2, CLAY_CREAM), (2, CLAY), (2, rgb("#a2543c")), (2, CLAY_PALE), (2, CLAY)]
    pillar(m, -10, -10, 8, bands)
    pillar(m, -2, -12, 6, bands[:5])
    pillar(m, 6, -8, 4, bands[:3])
    pillar(m, -12, 0, 4, bands[:2])
    cactus(m, 5, 4, height=6)
    cactus(m, -4, 8, height=4)
    scatter(m, 15, 9, 51, SAND_DEEP)
    scatter(m, 15, 4, 52, CACTUS)
    return m, "#3d1f33"


def lagoon():
    m = Model()
    island(m, 17, depth=8, salt=15, top=SAND, soil=SAND_DEEP)
    pond(m, 1, 1, 9, salt=1)
    mound(m, -10, -9, 5, 2, SAND, SAND_DEEP, salt=3)
    palm(m, -10, -9, height=10)
    palm(m, 11, -6, height=8)
    palm(m, -9, 11, height=7)
    # a jetty out over the water
    m.box(8, 3, 0, 9, 4, 0, d.PLANK)
    m.box(4, 3, 0, 7, 4, 0, d.PLANK)
    m.put(4, 3, -1, d.WOOD_DEEP)
    m.put(4, 4, -1, d.WOOD_DEEP)
    scatter(m, 15, 7, 61, CLAY_CREAM)
    scatter(m, 15, 5, 62, FLOWER_RED)
    return m, "#0f2c47"


def mushrooms():
    m = Model()
    island(m, 17, depth=9, salt=16, top=MYCEL, soil=rgb("#7a6790"))
    mound(m, -5, -5, 7, 2, MYCEL, rgb("#7a6790"), salt=4)
    mushroom(m, -6, -6, height=11, radius=5)
    mushroom(m, 7, -7, height=7, radius=4, cap=CAP_TAN)
    mushroom(m, -10, 6, height=5, radius=3, cap=CAP_TAN)
    mushroom(m, 6, 6, height=6, radius=3)
    scatter(m, 15, 10, 71, CAP)
    scatter(m, 15, 10, 72, STEM)
    return m, "#2c1736"


def ember():
    m = Model()
    island(m, 17, depth=10, salt=17, top=BASALT, soil=BASALT_DEEP, rock=BASALT_DEEP, rock_deep=rgb("#2c2733"))
    mound(m, -6, -7, 8, 8, BASALT, BASALT_DEEP, salt=6)
    mound(m, 8, -8, 5, 5, BASALT, BASALT_DEEP, salt=9)
    pond(m, 4, 5, 5, water=LAVA, deep=LAVA_PALE, salt=4)
    # the pool gives its own light, and a vein of it runs down the hill
    for (x, y, z) in list(m.cubes):
        c = m.cubes[(x, y, z)][0]
        if z == -1 and (_near(c, LAVA) or _near(c, LAVA_PALE)):
            m.put(x, y, z, c, True)
    m.lamp(4, 5, 1, LAVA, 13, 1.1)
    for z in range(1, 8):
        m.put(-3, -4 + (z // 3), z, LAVA if z % 2 else LAVA_PALE, True)
    m.lamp(-3, -3, 4, LAVA, 7, 0.7)
    scatter(m, 15, 12, 81, BASALT_DEEP)
    scatter(m, 15, 5, 82, LAVA, lit=True)
    return m, "#2e1320"


def end():
    m = Model()
    island(m, 17, depth=9, salt=18, top=ENDSTONE, soil=ENDSTONE_DEEP, rock=ENDSTONE_DEEP, rock_deep=rgb("#a09866"))
    for (x, y, h) in ((-9, -9, 14), (3, -11, 10), (9, -3, 7), (-12, 2, 6)):
        m.box(x, y, 0, x + 2, y + 2, h - 1, d.OBSIDIAN, block=2)
        m.box(x + 1, y + 1, h, x + 1, y + 1, h + 1, d.VIOLET, lit=True)
        m.lamp(x + 1, y + 1, h + 1, d.VIOLET, 9, 0.9)
    crystal(m, 2, 6, 3, d.VIOLET_PALE, reach=6, power=0.6)
    scatter(m, 15, 10, 91, ENDSTONE_DEEP)
    scatter(m, 15, 5, 92, d.OBSIDIAN)
    return m, "#151027"


def gloom():
    m = Model()
    island(m, 17, depth=10, salt=19, top=GLOOM, soil=GLOOM_DEEP, rock=rgb("#2b3a4f"), rock_deep=rgb("#222e40"))
    mound(m, 5, -6, 7, 4, GLOOM, GLOOM_DEEP, salt=7)
    for (x, y, h) in ((5, -7, 12), (-8, -8, 10), (-11, 4, 8), (9, 5, 7)):
        m.box(x, y, 0, x + 1, y + 1, h - 1, rgb("#2b3a4f"), block=2)
        for dx in range(-2, 4):
            for dy in range(-2, 4):
                if abs(dx - 0.5) + abs(dy - 0.5) < 4.5:
                    m.put(x + dx, y + dy, h, GLOOM_DEEP if grain(x + dx, y + dy, h, 2) > 0.5 else GLOOM)
        m.put(x + 2, y, h - 1, GLOW, True)
        m.put(x - 1, y + 1, h - 2, GLOW, True)
        m.lamp(x + 2, y, h - 2, GLOW, 8, 0.8)
    crystal(m, -2, 5, 3, GLOW, reach=9, power=0.9)
    crystal(m, 3, 9, 2, GLOW, reach=6, power=0.6)
    scatter(m, 15, 12, 101, GLOOM_DEEP)
    scatter(m, 15, 7, 102, GLOW, lit=True)
    return m, "#0c2029"


def village():
    m = Model()
    island(m, 17, depth=9, salt=20, top=MEADOW)
    house(m, -11, -9)
    house(m, 2, -11, wide=6, deep=5, roof=rgb("#5b79c9"), roof_deep=rgb("#4560a8"))
    # the way between them, and a well
    for (x, y) in ((-8, -2), (-6, 0), (-4, 2), (-2, 4), (0, 6), (2, 4), (4, 2), (4, 0), (4, -2), (4, -4)):
        m.box(x, y, -1, x + 1, y + 1, -1, SAND, block=2)
    m.box(8, 5, 0, 10, 7, 1, d.STONE_PALE, block=2)
    m.put(9, 6, 1, WATER)
    m.box(8, 5, 2, 8, 5, 4, d.WOOD_DEEP)
    m.box(10, 7, 2, 10, 7, 4, d.WOOD_DEEP)
    m.box(8, 5, 5, 10, 7, 5, ROOF_DEEP)
    lantern(m, -3, 9, post=3)
    tree(m, 11, -4, height=7, crown=OAK, pale=OAK_PALE, salt=8)
    tree(m, -13, 4, height=6, crown=OAK, pale=OAK_PALE, salt=9)
    scatter(m, 15, 8, 111, FLOWER)
    scatter(m, 15, 8, 112, d.MOSS)
    return m, "#1f2450"


def swamp():
    m = Model()
    island(m, 17, depth=8, salt=21, top=MURK, soil=rgb("#5f5a44"))
    pond(m, 5, 4, 6, water=MURK_WATER, deep=rgb("#3e6c68"), salt=5)
    pond(m, -8, -3, 4, water=MURK_WATER, deep=rgb("#3e6c68"), salt=8)
    # a hut on stilts over the water
    for (x, y) in ((3, 2), (8, 2), (3, 6), (8, 6)):
        m.box(x, y, -1, x, y, 3, d.WOOD_DEEP)
    m.box(3, 2, 4, 8, 6, 4, d.PLANK)
    m.box(3, 2, 5, 8, 6, 7, d.WOOD, block=0)
    m.box(8, 3, 6, 8, 4, 6, d.AMBER, lit=True)
    m.lamp(9, 3, 6, d.AMBER, 8, 0.8)
    for step in range(3):
        m.box(2 + step, 1 + step, 8 + step, 9 - step, 7 - step, 8 + step, rgb("#5f7a4a") if step % 2 == 0 else rgb("#4f6840"))
    tree(m, -10, 6, height=7, crown=rgb("#557a45"), pale=rgb("#6b9355"), salt=3)
    tree(m, -4, -11, height=8, crown=rgb("#557a45"), pale=rgb("#6b9355"), salt=5)
    m.box(10, -8, 0, 10, -8, 6, d.BARK)
    m.put(11, -8, 5, d.BARK)
    m.put(9, -8, 4, d.BARK)
    scatter(m, 15, 12, 121, rgb("#8fb26b"))
    scatter(m, 15, 5, 122, CAP_TAN)
    return m, "#16291f"


def peaks():
    m = Model()
    island(m, 17, depth=10, salt=22, top=d.GRASS, rock=ROCK, rock_deep=ROCK_DEEP)
    mound(m, -3, -5, 11, 14, ROCK, ROCK_DEEP, salt=3)
    mound(m, 8, -8, 6, 8, ROCK, ROCK_DEEP, salt=6)
    for (x, y, z) in list(m.cubes):
        if z >= 9 and not m.has(x, y, z + 1):
            m.put(x, y, z, SNOW)
        elif z >= 7 and not m.has(x, y, z + 1) and grain(x // 2, y // 2, z, 4) > 0.5:
            m.put(x, y, z, SNOW)
    pine(m, 9, 5, height=9)
    pine(m, -12, 6, height=8)
    pine(m, 2, 10, height=7)
    scatter(m, 15, 8, 131, d.STONE_PALE)
    scatter(m, 15, 6, 132, d.MOSS)
    return m, "#1a2440"


WORLDS = {
    "meadow": meadow,
    "grove": grove,
    "taiga": taiga,
    "mesa": mesa,
    "lagoon": lagoon,
    "mushrooms": mushrooms,
    "ember": ember,
    "end": end,
    "gloom": gloom,
    "village": village,
    "swamp": swamp,
    "peaks": peaks,
}


def cover(name):
    """The land alone, cut out: the launcher sets it on a ground in the instance's own colour."""
    model, _ = WORLDS[name]()
    return d.render(model, size=SIZE, pad=18, most=24.0, zoom=1.24, hold="top")


def main():
    OUT.mkdir(exist_ok=True)
    asked = [a for a in sys.argv[1:] if not a.startswith("--")]
    names = asked or list(WORLDS)
    for name in names:
        # 256 colours hold these flat faces, and the file is a sixth of the size
        cover(name).quantize(colors=256, method=Image.Quantize.FASTOCTREE, dither=Image.Dither.NONE).save(OUT / (name + ".png"), optimize=True)
        print(name)
    if "--sheet" not in sys.argv:
        return
    # The sheet shows each on the night colour it was drawn against, at the size of a card.
    done = [n for n in WORLDS if (OUT / (n + ".png")).exists()]
    cols = 4
    w, h = 384, 216
    rows = (len(done) + cols - 1) // cols
    sheet = Image.new("RGB", (cols * (w + 8) + 8, rows * (h + 8) + 8), (12, 10, 18))
    for i, n in enumerate(done):
        night = tuple(round(255 * c) for c in rgb(WORLDS[n]()[1]))
        tile = Image.new("RGBA", SIZE, night + (255,))
        tile.alpha_composite(Image.open(OUT / (n + ".png")).convert("RGBA"))
        sheet.paste(tile.convert("RGB").resize((w, h), Image.LANCZOS), (8 + (i % cols) * (w + 8), 8 + (i // cols) * (h + 8)))
    sheet.save(Path(__file__).resolve().parent / "worlds-sheet.png")


if __name__ == "__main__":
    main()