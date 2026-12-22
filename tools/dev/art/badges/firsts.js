// The firsts of a life in Minecraft as things: small, thick, cut out of pixels, and lit in the same room as the badges.
// Each is drawn here in a box of 16 as shapes laid over one another, [colour, how far it stands out, what it is made
// of, x, y, x, y, ...]: a pixel belongs to the last shape its middle is in. Portal's own drawings, not the game's.
const MATT = 0, SHINE = 1, GLOW = 2;
const box = (c, d, m, x, y, w, h) => [c, d, m, x, y, x + w, y, x + w, y + h, x, y + h];
export const firsts = {
  // a young tree in a block of earth
  world: [
    box('#7a4d2d', 3, MATT, 2, 9, 12, 6), box('#935f3a', 3, MATT, 3, 12, 2, 1), box('#5f3a20', 3, MATT, 6, 13, 2, 1), box('#935f3a', 3, MATT, 10, 12, 1, 1), box('#5f3a20', 3, MATT, 11, 13, 2, 1), box('#5f3a20', 3, MATT, 4, 14, 1, 1),
    box('#4fae3a', 3.4, MATT, 2, 9, 12, 2), box('#7bd657', 3.4, MATT, 3, 9, 3, 1), box('#7bd657', 3.4, MATT, 9, 9, 2, 1), box('#4fae3a', 3.4, MATT, 4, 11, 1, 1), box('#4fae3a', 3.4, MATT, 8, 11, 2, 1), box('#4fae3a', 3.4, MATT, 13, 11, 1, 1),
    box('#8a5a36', 1.1, MATT, 7, 5, 2, 4), box('#6b4327', 1.1, MATT, 8, 5, 1, 4),
    box('#3f9c35', 2.4, MATT, 6, 0, 4, 2), box('#3f9c35', 2.8, MATT, 4, 2, 8, 3), box('#2f7f2c', 2.4, MATT, 5, 5, 6, 1),
    box('#7bd657', 2.4, MATT, 6, 0, 2, 1), box('#7bd657', 2.8, MATT, 5, 2, 2, 1), box('#7bd657', 2.8, MATT, 8, 3, 2, 1), box('#2f7f2c', 2.8, MATT, 4, 4, 2, 1), box('#2f7f2c', 2.8, MATT, 10, 4, 2, 1), box('#5cc046', 2.8, MATT, 10, 2, 1, 1),
  ],
  diamonds: [
    ['#0b4f5c', 1.4, SHINE, 4, 1, 12, 1, 16, 6, 8, 15, 0, 6], ['#33d6dc', 2.4, SHINE, 5, 2, 11, 2, 14, 6, 8, 13, 2, 6],
    ['#7deef0', 3, SHINE, 5, 2, 8, 2, 6, 6, 2, 6], ['#5fe9ea', 3.5, SHINE, 8, 2, 11, 2, 11, 6, 6, 6], ['#2cbcc8', 3, SHINE, 11, 2, 14, 6, 11, 6],
    ['#46d8de', 3, SHINE, 2, 6, 6, 6, 8, 13], ['#5fe9ea', 3.5, SHINE, 6, 6, 11, 6, 8, 13], ['#1c97a8', 3, SHINE, 11, 6, 14, 6, 8, 13], box('#ffffff', 3, SHINE, 4, 3, 1, 2), box('#ffffff', 3, SHINE, 5, 3, 1, 1),
  ],
  // fire standing on a block of the place
  nether: [
    ['#d9360b', 1.4, GLOW, 2, 8, 2, 3, 3, 3, 4, 5, 5, 4, 5, 1, 6, 0, 7, 0, 8, 3, 10, 4, 11, 1, 12, 1, 13, 4, 14, 3, 14, 8], ['#ff7a12', 2.2, GLOW, 3, 8, 3, 5, 5, 5, 6, 2, 7, 2, 8, 4, 10, 5, 11, 3, 12, 3, 13, 5, 13, 8], ['#ffc53d', 2.9, GLOW, 5, 8, 6, 5, 7, 4, 8, 6, 10, 6, 11, 5, 12, 8],
    box('#5f1a1d', 3.6, MATT, 2, 7, 12, 8), box('#74262a', 3.6, MATT, 3, 7, 3, 1), box('#74262a', 3.6, MATT, 9, 7, 3, 1), box('#74262a', 3.6, MATT, 4, 11, 2, 1), box('#74262a', 3.6, MATT, 11, 12, 2, 1), box('#4c1417', 3.6, MATT, 6, 14, 4, 1),
    box('#27080c', 2.9, MATT, 4, 9, 2, 1), box('#27080c', 2.9, MATT, 9, 9, 2, 1), box('#27080c', 2.9, MATT, 12, 10, 1, 1), box('#27080c', 2.9, MATT, 7, 11, 2, 1), box('#27080c', 2.9, MATT, 3, 13, 2, 1), box('#27080c', 2.9, MATT, 10, 13, 2, 1),
  ],
  // an eye that looks at you
  end: [
    ['#0d3b39', 1.6, SHINE, 5, 1, 11, 1, 15, 5, 15, 11, 11, 15, 5, 15, 1, 11, 1, 5], ['#1f7a68', 2.6, SHINE, 5, 2, 11, 2, 14, 5, 14, 11, 11, 14, 5, 14, 2, 11, 2, 5], ['#2f9d7c', 2.6, SHINE, 5, 2, 10, 2, 7, 4, 4, 7, 2, 9, 2, 5],
    ['#0d3b39', 3, SHINE, 5, 4, 11, 4, 13, 6, 13, 10, 11, 12, 5, 12, 3, 10, 3, 6], ['#8ff0ac', 3.4, SHINE, 5, 5, 11, 5, 12, 6, 12, 10, 11, 11, 5, 11, 4, 10, 4, 6], box('#5fd38f', 3.4, SHINE, 5, 10, 6, 1), box('#5fd38f', 3.4, SHINE, 11, 6, 1, 4),
    box('#0c1b22', 3.8, SHINE, 7, 6, 2, 4), box('#9a35ff', 3.9, GLOW, 7, 7, 2, 2), box('#dfffff', 2.7, SHINE, 5, 3, 1, 1),
  ],
  // the egg it leaves behind, and what is awake in it
  dragon: [
    ['#171026', 2, SHINE, 6, 0, 10, 0, 12, 3, 14, 8, 14, 12, 12, 15, 4, 15, 2, 12, 2, 8, 4, 3], ['#261840', 3.2, SHINE, 6, 1, 10, 1, 11, 4, 13, 8, 13, 12, 11, 14, 5, 14, 3, 12, 3, 8, 5, 4], ['#33215a', 4, SHINE, 6, 2, 9, 2, 10, 5, 11, 8, 11, 12, 6, 13, 4, 10, 4, 8, 5, 5],
    box('#4b3380', 4, SHINE, 6, 3, 1, 2), box('#4b3380', 4, SHINE, 5, 7, 1, 2), box('#1d1233', 4, SHINE, 6, 10, 1, 1), box('#1d1233', 4, SHINE, 10, 8, 1, 1), box('#33215a', 3.2, SHINE, 11, 10, 1, 2),
    ...[[8, 2], [8, 3], [8, 4], [9, 5], [8, 6], [7, 7], [8, 8], [9, 9], [9, 10], [8, 11]].map(([x, y]) => box('#c77bff', 3.8, GLOW, x, y, 1, 1)), box('#efd2ff', 3.8, GLOW, 8, 6, 1, 1), box('#efd2ff', 3.8, GLOW, 7, 7, 1, 1), box('#efd2ff', 3.8, GLOW, 8, 8, 1, 1),
    box('#8a3fe0', 3.8, GLOW, 6, 7, 1, 1), box('#8a3fe0', 3.8, GLOW, 10, 10, 1, 1), box('#8a3fe0', 3.8, GLOW, 7, 4, 1, 1),
  ],
  // two wings, folded
  elytra: [
    ['#4f4a6c', 1.6, MATT, 8, 2, 5, 0, 2, 1, 0, 5, 0, 10, 2, 14, 4, 16, 5, 16, 6, 12, 7, 7, 8, 5], ['#4f4a6c', 1.6, MATT, 8, 2, 11, 0, 14, 1, 16, 5, 16, 10, 14, 14, 12, 16, 11, 16, 10, 12, 9, 7, 8, 5],
    ['#69638c', 2, MATT, 7, 3, 5, 1, 3, 2, 1, 5, 1, 10, 3, 14, 4, 15, 5, 11, 6, 6], ['#69638c', 2, MATT, 9, 3, 11, 1, 13, 2, 15, 5, 15, 10, 13, 14, 12, 15, 11, 11, 10, 6], ['#7d779f', 2, MATT, 6, 3, 4, 2, 2, 5, 2, 9, 4, 9, 5, 5], ['#7d779f', 2, MATT, 10, 3, 12, 2, 14, 5, 14, 9, 12, 9, 11, 5],
    ['#c9c2e6', 2.7, MATT, 7, 1, 5, 0, 2, 1, 0, 5, 0, 10, 2, 14, 3, 14, 1, 10, 1, 5, 3, 2, 5, 1, 7, 2], ['#c9c2e6', 2.7, MATT, 9, 1, 11, 0, 14, 1, 16, 5, 16, 10, 14, 14, 13, 14, 15, 10, 15, 5, 13, 2, 11, 1, 9, 2],
    box('#c9c2e6', 3, MATT, 7, 1, 2, 3), box('#8a63d8', 3.2, SHINE, 7, 2, 2, 1),
  ],

  // three heads on dark bones
  wither: [
    box('#2c2835', 1.5, MATT, 2, 9, 12, 2), box('#3f3a4b', 1.5, MATT, 2, 9, 12, 1), box('#35303f', 1.3, MATT, 7, 8, 2, 8), box('#2c2835', 1.5, MATT, 5, 12, 6, 1), box('#2c2835', 1.5, MATT, 5, 14, 6, 1), box('#4b4558', 1.6, MATT, 7, 8, 1, 8),
    ...[0, 11].flatMap((x) => [box('#35303f', 2.4, MATT, x, 4, 5, 5), box('#554e63', 2.4, MATT, x, 4, 5, 1), ...[x ? 12 : 0, x ? 14 : 2].map((e) => box('#e9f4ff', 2.45, GLOW, e, 6, 1, 1)), box('#0f0d14', 2.1, MATT, x ? 12 : 0, 8, 3, 1)]),
    box('#35303f', 4, MATT, 4, 0, 8, 8), box('#5d566c', 4, MATT, 4, 0, 8, 1), box('#4b4558', 4, MATT, 5, 1, 4, 1), box('#4b4558', 4, MATT, 4, 1, 1, 2), box('#0f0d14', 3.6, MATT, 5, 3, 2, 2), box('#0f0d14', 3.6, MATT, 9, 3, 2, 2), box('#e9f4ff', 3.7, GLOW, 5, 4, 2, 1), box('#e9f4ff', 3.7, GLOW, 9, 4, 2, 1), box('#0f0d14', 3.6, MATT, 6, 6, 4, 1),
  ],
  // light in glass, on obsidian, and the beam it sends up
  beacon: [
    box('#7ff4f2', 1.2, GLOW, 7, 0, 2, 6), box('#2f6f7c', 2.8, SHINE, 2, 5, 12, 10), box('#0c2733', 2, SHINE, 3, 6, 10, 8), box('#bfeef0', 3.6, SHINE, 2, 5, 12, 1), box('#9fd9e0', 3.6, SHINE, 2, 5, 1, 10), box('#9fd9e0', 3.6, SHINE, 13, 5, 1, 10), box('#eaffff', 3.6, SHINE, 2, 5, 3, 1), box('#eaffff', 3.6, SHINE, 2, 6, 1, 1),
    box('#241640', 3.4, SHINE, 3, 13, 10, 2), box('#43287a', 3.4, SHINE, 4, 13, 2, 1), box('#43287a', 3.4, SHINE, 9, 14, 3, 1), box('#22b8c6', 3, GLOW, 5, 8, 6, 5), box('#5ff0ee', 3.2, GLOW, 6, 8, 4, 4), box('#ffffff', 3.4, GLOW, 7, 9, 2, 2),
  ],
  // a bar of dark metal
  netherite: [
    ['#1a1719', 1.7, SHINE, 0, 10, 10, 3, 16, 6, 16, 10, 6, 16, 0, 13], ['#5d5356', 2, SHINE, 1, 10, 10, 4, 15, 7, 6, 13], ['#3d3639', 2, SHINE, 6, 13, 15, 7, 15, 10, 6, 15], ['#2b2629', 2, SHINE, 1, 10, 6, 13, 6, 15, 1, 12],
    ['#74686b', 2, SHINE, 4, 10, 10, 6, 13, 7, 6, 11], ...[[1, 9], [2, 9], [3, 8], [4, 7], [5, 7], [6, 6], [7, 5], [8, 5], [9, 4]].map(([x, y]) => box('#c4b7b5', 2, SHINE, x, y, 1, 1)), box('#f0e4dd', 2, SHINE, 9, 4, 2, 1), box('#9a8c8d', 2, SHINE, 11, 5, 2, 1), box('#554c4f', 2, SHINE, 8, 12, 2, 1), box('#554c4f', 2, SHINE, 11, 10, 2, 1),
  ],

};
// Two pictures of 16 by 16 beside one another: the colours, and for each pixel how far it stands out, what it is made
// of, and on which sides (1 left, 2 right, 4 above, 8 below) the next one stands as far out or farther, so that no edge
// is rounded off there.
export function pixels(shapes) {
  const out = new Uint8Array(32 * 16 * 4);
  const inside = (p, x, y) => { let on = false; for (let i = 0, j = p.length - 2; i < p.length; j = i, i += 2) if ((p[i + 1] > y) !== (p[j + 1] > y) && x < (p[j] - p[i]) * (y - p[i + 1]) / (p[j + 1] - p[i + 1]) + p[i]) on = !on; return on; };
  for (const [c, d, m, ...p] of shapes) for (let y = 0; y < 16; y++) for (let x = 0; x < 16; x++) if (inside(p, x + .5, y + .5)) {
    const n = parseInt(c.slice(1), 16);
    out.set([n >> 16, n >> 8 & 255, n & 255, 255], (y * 32 + x) * 4);
    out.set([d * 32, m * 100, 0, 255], (y * 32 + x + 16) * 4);
  }
  const high = (x, y) => x < 0 || y < 0 || x > 15 || y > 15 ? 0 : out[(y * 32 + x + 16) * 4];
  for (let y = 0; y < 16; y++) for (let x = 0; x < 16; x++) {
    const h = high(x, y);
    if (h) out[(y * 32 + x + 16) * 4 + 2] = [[-1, 0], [1, 0], [0, -1], [0, 1]].reduce((sides, [dx, dy], i) => sides + (high(x + dx, y + dy) >= h ? 1 << i : 0), 0);
  }
  return out;
}
