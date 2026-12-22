// The badges at the size of a line of text: a box of 16, drawn for that size and not made smaller from the large one.
// Each is drawn twice, for the dark look and for the light one: `onLight` is for those that would vanish on white.
const poly = (g, n, r, x = 8, y = 8) => { g.beginPath(); for (let i = 0; i < n; i++) { const a = (i / n) * Math.PI * 2; g.lineTo(x + Math.sin(a) * r, y - Math.cos(a) * r); } g.closePath(); };
const ramp = (g, stops, ...at) => { const k = at.length === 4 ? g.createLinearGradient(...at) : g.createRadialGradient(...at); stops.forEach(([s, c]) => k.addColorStop(s, c)); return k; };
export const marks = {
  // The portal, and its last block just outside.
  early(g, onLight) {
    const X = 7, Y = 9.1, R = 6.8, r = 4.6;
    const at = (deg, d) => { const a = deg * Math.PI / 180, m = ((deg % 60) + 60) % 60 - 30, k = d * .866 / Math.cos(m * Math.PI / 180); return [X + Math.sin(a) * k, Y - Math.cos(a) * k]; };
    const turns = [60, 120, 180, 240, 300, 360, 390];
    poly(g, 6, r + .3, X, Y); g.fillStyle = '#150a28'; g.fill();
    poly(g, 6, 3.5, X, Y); g.fillStyle = ramp(g, [[0, '#fff2ff'], [.35, '#ee9bff'], [1, '#9a35ff']], X, Y, 0, X, Y, 3.5); g.fill();
    g.beginPath(); for (const d of turns) g.lineTo(...at(d, R)); for (const d of [...turns].reverse()) g.lineTo(...at(d, r)); g.closePath();
    g.fillStyle = ramp(g, [[0, '#d6c8ff'], [.45, '#8a6ed2'], [1, '#54399a']], 2, 2, 12, 15); g.fill();
    g.save(); g.translate(12.5, 3.4); g.rotate(Math.PI / 6); g.fillStyle = onLight ? '#7a5cc8' : '#e2d6ff'; g.fillRect(-1.75, -1.4, 3.5, 2.8); g.restore();
  },
  // The key: a bow, a shaft three wide, two teeth. Its corners lie on whole pixels as it is seen, at a slant.
  staff(g, onLight) {
    const shape = (...p) => { for (let i = 0; i < p.length; i += 2) i ? g.lineTo(p[i], p[i + 1]) : g.moveTo(p[i], p[i + 1]); g.closePath(); };
    g.fillStyle = ramp(g, onLight ? [[0, '#6b52b0'], [1, '#33225e']] : [[0, '#ffffff'], [1, '#b9add9']], 12, 1, 4, 15);
    // one outline, so that nothing shows between the parts
    g.beginPath(); shape(8, 6, 11, 9, 9.5, 9.5, 11, 11, 9, 13, 7, 11, 6, 12, 8, 14, 6, 16, 2, 12); g.fill();
    g.save(); g.translate(11, 5); g.rotate(Math.PI / 4); poly(g, 6, 4.7, 0, 0); g.fill(); poly(g, 6, 2.6, 0, 0); g.fillStyle = onLight ? '#e6b5ff' : '#8f2bff'; g.fill(); g.restore();
  },
};
