# SPDX-License-Identifier: GPL-3.0-only
# Draws launcher/qml/Portal/library/scene-empty.png, the picture the empty library
# shows: a wall of empty card slots with one that has a portal in it, and a lantern.
# 128x72 art pixels, flat colours from the theme and a little dithering, so it is
# cheap to draw and cheap to load. Needs only Python 3.
#
#   python tools/dev/make-library-scene.py
import math
import os
import struct
import zlib

W, H = 128, 72

SUNKEN = (7, 6, 11)
WINDOW = (11, 9, 17)
SURFACE = (19, 16, 27)
RAISED = (27, 23, 38)
HOVER = (36, 30, 51)
PRESSED = (45, 38, 64)
DIM = (74, 45, 122)
VIOLET_D = (122, 73, 184)
VIOLET = (180, 108, 255)
VIOLET_L = (217, 184, 255)
AMBER = (255, 184, 77)
AMBER_D = (178, 116, 34)
AMBER_DD = (96, 60, 20)

px = [[SUNKEN for _ in range(W)] for _ in range(H)]


def put(x, y, c):
    if 0 <= x < W and 0 <= y < H:
        px[y][x] = c


def rect(x0, y0, x1, y1, c):
    for y in range(y0, y1):
        for x in range(x0, x1):
            put(x, y, c)


def mix(a, b, t):
    return tuple(round(a[i] + (b[i] - a[i]) * t) for i in range(3))


# Back wall in three bands, with a checker where they meet so there is no hard seam.
for y in range(H):
    band = WINDOW if y < 22 else mix(WINDOW, SURFACE, 0.5) if y < 44 else SURFACE
    for x in range(W):
        put(x, y, band)
for y in (21, 22, 43, 44):
    for x in range(W):
        if (x + y) % 2 == 0:
            put(x, y, WINDOW if y < 30 else mix(WINDOW, SURFACE, 0.5))

# Bricks, very faint: every fourth row is a joint, offset on alternate courses.
for y in range(3, 56, 6):
    for x in range(W):
        put(x, y, mix(px[y][x], RAISED, 0.35))
    off = 0 if (y // 6) % 2 == 0 else 8
    for x in range(off, W, 16):
        for yy in range(y + 1, min(y + 6, 56)):
            put(x, yy, mix(px[yy][x], RAISED, 0.35))

# Floor.
rect(0, 56, W, H, SUNKEN)
for x in range(W):
    put(x, 56, HOVER)
for x in range(0, W, 12):
    for y in range(57, H):
        put(x + (y - 57) // 2, y, WINDOW)

# The shelf under the slots.
rect(16, 49, 112, 51, HOVER)
rect(16, 51, 112, 53, SUNKEN)
for x in range(16, 112):
    put(x, 49, PRESSED)


def slot(x0, y0, w, h, lit):
    """One card slot: dotted outline when empty, solid and glowing when something is in it."""
    if lit:
        rect(x0, y0, x0 + w, y0 + h, DIM)
        rect(x0 + 1, y0 + 1, x0 + w - 1, y0 + h - 1, mix(WINDOW, DIM, 0.55))
        for x in range(x0, x0 + w):
            put(x, y0, VIOLET_D)
            put(x, y0 + h - 1, VIOLET_D)
        for y in range(y0, y0 + h):
            put(x0, y, VIOLET_D)
            put(x0 + w - 1, y, VIOLET_D)
        return
    rect(x0 + 1, y0 + 1, x0 + w - 1, y0 + h - 1, SUNKEN)
    for x in range(x0, x0 + w):
        if (x - x0) % 2 == 0:
            put(x, y0, PRESSED)
            put(x, y0 + h - 1, PRESSED)
    for y in range(y0, y0 + h):
        if (y - y0) % 2 == 0:
            put(x0, y, PRESSED)
            put(x0 + w - 1, y, PRESSED)


sw, sh, gap = 26, 15, 4
left = 21
tops = (10, 30)
for row, y0 in enumerate(tops):
    for col in range(3):
        slot(left + col * (sw + gap), y0, sw, sh, row == 0 and col == 0)

# The portal in the first slot: a spiral that gets brighter toward the middle.
cx, cy = left + sw / 2 - 0.5, tops[0] + sh / 2 - 0.5
for i in range(0, 260):
    t = i / 12.0
    r = 0.33 * t
    if r > 6.2:
        break
    x = round(cx + math.cos(t) * r * 1.5)
    y = round(cy + math.sin(t) * r * 0.9)
    put(x, y, mix(VIOLET_D, VIOLET_L, min(1.0, 1.0 - r / 6.2)))
put(round(cx), round(cy), VIOLET_L)
put(round(cx) + 1, round(cy), VIOLET)

# The lantern on the shelf, with its glow dithered into the wall around it.
lx, ly = 102, 41
for dy in range(-12, 12):
    for dx in range(-14, 14):
        d = math.hypot(dx * 0.8, dy)
        x, y = lx + 2 + dx, ly + 3 + dy
        if d < 12 and (x + y) % 2 == 0 and 0 <= y < 49 and not (lx <= x < lx + 5 and ly <= y < ly + 8):
            put(x, y, mix(px[y][x], AMBER_DD, 0.8 * (1 - d / 12)))
rect(lx, ly + 1, lx + 5, ly + 8, AMBER_D)
rect(lx + 1, ly + 2, lx + 4, ly + 7, AMBER)
put(lx + 2, ly + 4, (255, 236, 190))
rect(lx + 1, ly, lx + 4, ly + 1, SUNKEN)
rect(lx + 2, ly - 2, lx + 3, ly, SUNKEN)

# Motes in the air.
for x, y in ((8, 12), (14, 40), (118, 18), (121, 36), (60, 4), (96, 6), (6, 28), (112, 56)):
    put(x, y, DIM)
for x, y in ((12, 20), (119, 28), (80, 3)):
    put(x, y, VIOLET_D)

# Corner vignette.
for y in range(H):
    for x in range(W):
        d = min(x, W - 1 - x, y, H - 1 - y)
        if d < 4 and (x + y) % 2 == 0:
            put(x, y, mix(px[y][x], SUNKEN, 0.5 * (1 - d / 4)))


def png(path):
    raw = b''.join(b'\x00' + b''.join(bytes(c) for c in row) for row in px)

    def chunk(kind, data):
        body = kind + data
        return struct.pack('>I', len(data)) + body + struct.pack('>I', zlib.crc32(body) & 0xFFFFFFFF)

    data = b'\x89PNG\r\n\x1a\n' + chunk(b'IHDR', struct.pack('>IIBBBBB', W, H, 8, 2, 0, 0, 0)) + chunk(b'IDAT', zlib.compress(raw, 9)) + chunk(b'IEND', b'')
    with open(path, 'wb') as f:
        f.write(data)


here = os.path.dirname(os.path.abspath(__file__))
out = os.path.join(here, '..', '..', 'launcher', 'qml', 'Portal', 'library', 'scene-empty.png')
png(os.path.normpath(out))
print('wrote', os.path.normpath(out))
