// The firsts of a life in Minecraft as things: small, thick, cut out of pixels, and lit in the same room as the badges.
// Each is drawn here in a box of 16 as shapes laid over one another, [colour, how far it stands out, what it is made
// of, x, y, x, y, ...]: a pixel belongs to the last shape its middle is in. Portal's own drawings, not the game's.
const MATT = 0, SHINE = 1, GLOW = 2;
const box = (c, d, m, x, y, w, h) => [c, d, m, x, y, x + w, y, x + w, y + h, x, y + h];
export const firsts = {
  // a sapling in a clod of earth
  world: [
    box('#6b4327', 3, MATT, 3, 10, 10, 5), box('#8a5a36', 3.6, MATT, 4, 10, 8, 4), box('#57341d', 3.6, MATT, 5, 12, 2, 1), box('#a2703f', 3.6, MATT, 9, 11, 2, 1),
    box('#57341d', 3.6, MATT, 8, 13, 1, 1), box('#4fae3a', 3.9, MATT, 3, 9, 10, 2), box('#7bd657', 4.2, MATT, 4, 9, 3, 1), box('#7bd657', 4.2, MATT, 9, 9, 2, 1), box('#4fae3a', 3.9, MATT, 5, 11, 1, 1), box('#4fae3a', 3.9, MATT, 11, 11, 1, 1),
    box('#7a5230', 1, MATT, 7, 5, 2, 4),
    ['#2f8f34', 1.6, MATT, 1, 3, 3, 1, 6, 1, 8, 4, 8, 7, 5, 6, 2, 5], ['#63cf4c', 2.2, MATT, 2, 3, 4, 2, 6, 3, 7, 5, 4, 5],
    ['#2f8f34', 1.6, MATT, 15, 1, 12, 0, 9, 2, 8, 6, 11, 6, 14, 4], ['#8df06a', 2.2, MATT, 14, 1, 11, 1, 9, 4, 11, 5, 13, 3],
  ],
  diamonds: [
    ['#1a8f9c', 1.2, SHINE, 4, 1, 12, 1, 16, 6, 8, 15, 0, 6], ['#33d6dc', 2.2, SHINE, 5, 2, 11, 2, 14, 6, 8, 13, 2, 6],
    ['#8ff7f2', 3, SHINE, 5, 2, 8, 2, 6, 6, 2, 6], ['#5fe9ea', 3.4, SHINE, 8, 2, 11, 2, 11, 6, 6, 6], ['#2cbcc8', 3, SHINE, 11, 2, 14, 6, 11, 6],
    ['#4fe0e4', 2.8, SHINE, 2, 6, 6, 6, 8, 13], ['#a5fff8', 3.4, SHINE, 6, 6, 11, 6, 8, 13], ['#1fa3b2', 2.6, SHINE, 11, 6, 14, 6, 8, 13], box('#ffffff', 3.8, SHINE, 5, 3, 1, 1),
  ],
  // fire standing on dark red stone
  nether: [
    box('#3d0f14', 3.4, MATT, 2, 11, 12, 4), box('#6d1c20', 3.8, MATT, 3, 11, 4, 2), box('#571519', 3.8, MATT, 9, 12, 4, 2), box('#8a2a28', 3.8, MATT, 4, 11, 2, 1), box('#ff7a1c', 3.6, GLOW, 7, 13, 2, 1), box('#ffb03a', 3.6, GLOW, 12, 11, 1, 1),
    ['#d9360b', 1.2, GLOW, 3, 11, 2, 7, 4, 4, 5, 6, 7, 0, 9, 2, 10, 5, 12, 3, 14, 7, 13, 11], ['#ff7a12', 2, GLOW, 4, 11, 4, 7, 6, 7, 7, 3, 9, 5, 10, 8, 12, 7, 12, 11], ['#ffc53d', 2.6, GLOW, 6, 11, 6, 8, 8, 6, 10, 9, 10, 11], box('#fff3b0', 2.9, GLOW, 7, 9, 2, 2),
  ],
  // an eye that looks at you
  end: [
    ['#0d3b39', 1.4, SHINE, 5, 1, 11, 1, 15, 5, 15, 11, 11, 15, 5, 15, 1, 11, 1, 5], ['#1f7a68', 2.4, SHINE, 5, 2, 11, 2, 14, 5, 14, 11, 11, 14, 5, 14, 2, 11, 2, 5], ['#38b98a', 3, SHINE, 5, 3, 9, 2, 7, 5, 4, 8, 2, 8, 3, 5],
    ['#8ff0ac', 3.4, SHINE, 1, 8, 5, 5, 11, 5, 15, 8, 11, 11, 5, 11], ['#d7ffd0', 3.6, SHINE, 3, 8, 6, 6, 10, 6, 13, 8, 10, 10, 6, 10], box('#0c1b22', 3.9, SHINE, 7, 5, 2, 6), box('#0c1b22', 3.9, SHINE, 6, 6, 4, 4), box('#c06bff', 4, GLOW, 7, 7, 1, 2), box('#ffffff', 4, SHINE, 6, 4, 1, 1),
  ],
  // the egg it leaves behind, and what is awake in it
  dragon: [
    ['#1b1230', 2, SHINE, 6, 0, 10, 0, 12, 3, 14, 8, 14, 12, 12, 15, 4, 15, 2, 12, 2, 8, 4, 3], ['#35205c', 3.2, SHINE, 6, 1, 10, 1, 11, 4, 13, 8, 13, 12, 11, 14, 5, 14, 3, 12, 3, 8, 5, 4], ['#4d2d85', 4, SHINE, 6, 2, 9, 2, 10, 6, 10, 11, 6, 12, 4, 9, 5, 5],
    box('#7d43d6', 4.3, SHINE, 6, 3, 1, 2), box('#7d43d6', 4.3, SHINE, 5, 7, 1, 1), box('#a24bff', 3.7, GLOW, 11, 6, 1, 2), box('#c77bff', 4.3, GLOW, 8, 5, 1, 1), box('#c77bff', 4.3, GLOW, 8, 6, 2, 1), box('#e4b4ff', 4.3, GLOW, 7, 9, 1, 1), box('#a24bff', 4.3, GLOW, 7, 10, 2, 1), box('#a24bff', 3.7, GLOW, 5, 12, 1, 1), box('#a24bff', 3.7, GLOW, 10, 12, 2, 1),
  ],
  // two wings, folded a little
  elytra: [
    ['#5a5478', 1.3, MATT, 8, 2, 5, 0, 1, 2, 0, 6, 0, 11, 1, 16, 3, 14, 5, 11, 7, 7], ['#5a5478', 1.3, MATT, 8, 2, 11, 0, 15, 2, 16, 6, 16, 11, 15, 16, 13, 14, 11, 11, 9, 7],
    ['#8d87b4', 2.2, MATT, 7, 3, 5, 1, 2, 3, 1, 6, 1, 12, 2, 13, 4, 10, 6, 7], ['#8d87b4', 2.2, MATT, 9, 3, 11, 1, 14, 3, 15, 6, 15, 12, 14, 13, 12, 10, 10, 7],
    ['#cdc7e8', 3, MATT, 7, 2, 5, 1, 2, 3, 2, 5, 5, 3, 7, 4], ['#cdc7e8', 3, MATT, 9, 2, 11, 1, 14, 3, 14, 5, 11, 3, 9, 4], box('#cdc7e8', 2.7, MATT, 1, 6, 1, 5), box('#cdc7e8', 2.7, MATT, 3, 6, 1, 4), box('#cdc7e8', 2.7, MATT, 5, 5, 1, 3), box('#cdc7e8', 2.7, MATT, 14, 6, 1, 5), box('#cdc7e8', 2.7, MATT, 12, 6, 1, 4), box('#cdc7e8', 2.7, MATT, 10, 5, 1, 3),
    box('#f0ecff', 3.4, MATT, 7, 2, 2, 3), box('#b98cff', 3.8, GLOW, 7, 3, 2, 1),
  ],
  // a dark skull
  wither: [
    box('#17151c', 2.6, MATT, 1, 1, 14, 10), box('#2b2833', 3.8, MATT, 2, 1, 12, 9), box('#3c3846', 4.2, MATT, 3, 1, 7, 3), box('#4d4859', 4.2, MATT, 4, 2, 3, 1), box('#1d1b23', 3.4, MATT, 3, 11, 10, 4), box('#34303d', 3.8, MATT, 4, 11, 8, 3),
    box('#0a090d', 2.6, MATT, 3, 5, 4, 3), box('#0a090d', 2.6, MATT, 9, 5, 4, 3), box('#e9f4ff', 3, GLOW, 4, 6, 2, 1), box('#e9f4ff', 3, GLOW, 10, 6, 2, 1), box('#0a090d', 2.8, MATT, 7, 8, 2, 2), box('#0a090d', 2.8, MATT, 5, 12, 1, 2), box('#0a090d', 2.8, MATT, 7, 12, 2, 2), box('#0a090d', 2.8, MATT, 10, 12, 1, 2),
  ],
  // light in a glass block, on obsidian
  beacon: [
    box('#5f9fa8', 3.2, SHINE, 1, 1, 14, 14), box('#bfeef0', 3.6, SHINE, 2, 2, 12, 11), box('#4f8c96', 2.2, SHINE, 3, 3, 10, 9), box('#eaffff', 3.9, SHINE, 2, 2, 3, 1), box('#eaffff', 3.9, SHINE, 2, 3, 1, 2), box('#1a1030', 4, SHINE, 1, 12, 14, 3), box('#382063', 4.3, SHINE, 2, 12, 4, 1), box('#382063', 4.3, SHINE, 9, 13, 4, 1),
    ['#3fd8de', 3, GLOW, 5, 5, 11, 5, 12, 8, 11, 12, 5, 12, 4, 8], box('#a8fff6', 3.4, GLOW, 5, 6, 6, 5), box('#ffffff', 3.8, GLOW, 7, 7, 2, 3),
  ],
  // a bar of dark metal with gold in it
  netherite: [
    ['#231f22', 5.2, SHINE, 3, 6, 13, 6, 16, 13, 0, 13], ['#574e51', 5.5, SHINE, 3, 7, 13, 7, 15, 12, 1, 12], ['#413a3d', 5.5, SHINE, 2, 10, 14, 10, 15, 12, 1, 12], ['#857a7c', 4.2, SHINE, 4, 4, 12, 4, 13, 7, 3, 7], ['#a99c9d', 4.4, SHINE, 4, 4, 9, 4, 8, 6, 4, 6],
    box('#ffd97a', 4.7, SHINE, 10, 5, 2, 1), box('#e0a83f', 5.8, SHINE, 4, 8, 3, 1), box('#ffd97a', 5.9, SHINE, 5, 8, 1, 1), box('#c08a2e', 5.8, SHINE, 9, 10, 2, 1), box('#e0a83f', 5.8, SHINE, 11, 9, 1, 1),
  ],
};
// Two pictures of 16 by 16 beside one another: the colours, and how far each pixel stands out and what it is made of.
export function pixels(shapes) {
  const out = new Uint8Array(32 * 16 * 4);
  const inside = (p, x, y) => { let on = false; for (let i = 0, j = p.length - 2; i < p.length; j = i, i += 2) if ((p[i + 1] > y) !== (p[j + 1] > y) && x < (p[j] - p[i]) * (y - p[i + 1]) / (p[j + 1] - p[i + 1]) + p[i]) on = !on; return on; };
  for (const [c, d, m, ...p] of shapes) for (let y = 0; y < 16; y++) for (let x = 0; x < 16; x++) if (inside(p, x + .5, y + .5)) {
    const n = parseInt(c.slice(1), 16);
    out.set([n >> 16, n >> 8 & 255, n & 255, 255], (y * 32 + x) * 4);
    out.set([d * 32, m * 100, 0, 255], (y * 32 + x + 16) * 4);
  }
  return out;
}
