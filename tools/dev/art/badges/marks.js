// The badges at the size of a line of text: a box of 16, drawn for that size and not made smaller from the large one.
// Each is drawn twice, for the dark look and for the light one: `onLight` is for those that would vanish on white.
const poly = (g, n, r, x = 8, y = 8) => { g.beginPath(); for (let i = 0; i < n; i++) { const a = (i / n) * Math.PI * 2; g.lineTo(x + Math.sin(a) * r, y - Math.cos(a) * r); } g.closePath(); };
const ramp = (g, stops, ...at) => { const k = at.length === 4 ? g.createLinearGradient(...at) : g.createRadialGradient(...at); stops.forEach(([s, c]) => k.addColorStop(s, c)); return k; };
const inks = (g, onLight) => ({
  pale: ramp(g, onLight ? [[0, '#6b52b0'], [1, '#33225e']] : [[0, '#ffffff'], [1, '#b9add9']], 12, 1, 4, 15),
  deep: ramp(g, onLight ? [[0, '#a78be8'], [1, '#7a5cc8']] : [[0, '#8a63e6'], [1, '#5a34b4']], 12, 1, 4, 15),
  glow: onLight ? '#c22be0' : '#f08cff',
});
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
  // The rest share three inks: pale stone, violet, and the light of the portal.
  maker(g, onLight) {
    const { pale, deep, glow } = inks(g, onLight);
    g.save(); g.translate(7.4, 7.6); g.rotate(-Math.PI / 4);
    g.fillStyle = deep; g.fillRect(-1.2, 0, 2.4, 9.4);
    g.fillStyle = pale; g.fillRect(-5.6, -5, 11.2, 5.6); g.fillStyle = deep; g.fillRect(-3.9, -5, 1.1, 5.6); g.fillRect(2.8, -5, 1.1, 5.6);
    g.fillStyle = glow; g.fillRect(3.9, -5, 1.9, 5.6); g.restore();
  },
  bugs(g, onLight) {
    const { pale, deep, glow } = inks(g, onLight);
    g.strokeStyle = pale; g.lineWidth = 1.2; g.beginPath();
    for (const s of [-1, 1]) { g.moveTo(8 + s * 1.4, 4); g.lineTo(8 + s * 3, 1); for (const [y, d] of [[7, -1.6], [10, 0], [12.6, 1.8]]) { g.moveTo(8 + s * 3, y); g.lineTo(8 + s * 7, y + d); } } g.stroke();
    g.fillStyle = pale; g.beginPath(); g.ellipse(8, 4.4, 2.7, 2.1, 0, 0, 7); g.fill();
    g.fillStyle = glow; g.beginPath(); g.ellipse(8, 10.4, 3, 4.8, 0, 0, 7); g.fill();
    g.fillStyle = deep; for (const s of [-1, 1]) { g.beginPath(); g.moveTo(8 + s * .5, 5.6); g.quadraticCurveTo(8 + s * 5.6, 6.6, 8 + s * 4.4, 14); g.quadraticCurveTo(8 + s * 2, 12, 8 + s * .5, 5.6); g.fill(); }
  },
  words(g, onLight) {
    const { pale, deep, glow } = inks(g, onLight);
    g.fillStyle = deep; g.fillRect(.5, 3, 15, 11.2);
    g.fillStyle = pale; for (const s of [-1, 1]) { g.beginPath(); g.moveTo(8 + s * .45, 3.6); g.lineTo(8 + s * 6.4, 2); g.lineTo(8 + s * 6.4, 11.6); g.lineTo(8 + s * .45, 13.2); g.closePath(); g.fill(); }
    g.strokeStyle = onLight ? '#e6b5ff' : '#8f2bff'; g.lineWidth = 1.3; g.beginPath(); g.moveTo(3, 10.4); g.lineTo(4.6, 5); g.lineTo(6.2, 10.6); g.moveTo(3.5, 8.7); g.lineTo(5.7, 8.7); g.moveTo(9.8, 6); g.lineTo(13, 5.4); g.moveTo(11.4, 4.6); g.lineTo(11.4, 6); g.moveTo(12.4, 6.2); g.lineTo(9.9, 10.6); g.moveTo(10.4, 7.2); g.lineTo(13, 10); g.stroke();
  },
  tester(g, onLight) {
    const { pale, deep, glow } = inks(g, onLight);
    g.fillStyle = pale; g.fillRect(4.9, .6, 6.2, 1.9); g.fillRect(6, 2, 4, 4);
    g.beginPath(); for (const p of [[6, 5], [10, 5], [14, 9.2], [14, 12], [11.4, 15.4], [4.6, 15.4], [2, 12], [2, 9.2]]) g.lineTo(...p); g.closePath(); g.fill();
    g.fillStyle = deep; g.beginPath(); for (const p of [[6.5, 6.4], [9.5, 6.4], [12.6, 9.6], [12.6, 11.6], [10.8, 14], [5.2, 14], [3.4, 11.6], [3.4, 9.6]]) g.lineTo(...p); g.closePath(); g.fill();
    g.fillStyle = glow; g.beginPath(); for (const p of [[3.4, 9.6], [12.6, 9.6], [12.6, 11.6], [10.8, 14], [5.2, 14], [3.4, 11.6]]) g.lineTo(...p); g.closePath(); g.fill();
  },
  // The bench from above: nine fields, and what is being made in the middle one.
  creator(g, onLight) {
    const { pale, glow } = inks(g, onLight);
    g.fillStyle = pale; g.beginPath(); g.roundRect(1, 1, 14, 14, 1); g.fill();
    for (let i = 0; i < 9; i++) { g.fillStyle = i === 4 ? glow : onLight ? '#d9c8ff' : '#5a34b4'; g.fillRect(2.5 + (i % 3) * 4, 2.5 + Math.floor(i / 3) * 4, 3, 3); }
    g.fillStyle = onLight ? '#ffe6ff' : '#ffffff'; g.fillRect(7.25, 7.25, 1.5, 1.5);
  },
  years(g, onLight) {
    const { pale, deep, glow } = inks(g, onLight);
    g.fillStyle = glow; g.beginPath(); g.moveTo(8, 0); g.lineTo(10.2, 3); g.lineTo(9.6, 5); g.lineTo(6.4, 5); g.lineTo(5.8, 3); g.closePath(); g.fill();
    g.fillStyle = pale; g.fillRect(7, 5.4, 2, 3); g.fillStyle = deep; g.fillRect(1.6, 10, 12.8, 4.4); g.fillStyle = pale; g.fillRect(1, 8, 14, 3);
    g.fillRect(2.6, 10, 2, 2.4); g.fillRect(7, 10, 2, 1.6); g.fillRect(11, 10, 2, 2.8); g.fillRect(.4, 14.2, 15.2, 1.4);
  },
  // A lantern: a small ring, a roof wider than the rest, and four panes alight.
  guide(g, onLight) {
    const { pale, glow } = inks(g, onLight);
    g.strokeStyle = pale; g.lineWidth = 1; g.strokeRect(6.5, .5, 3, 2.5);
    g.fillStyle = pale; g.fillRect(5, 2.8, 6, 1.2); g.fillRect(1.5, 4, 13, 1.8); g.fillRect(2, 13.6, 12, 2);
    g.fillStyle = ramp(g, [[0, onLight ? '#f0a0ff' : '#ffffff'], [.5, glow], [1, onLight ? '#8f2bff' : '#a94fe6']], 8, 9.8, 0, 8, 9.8, 6); g.fillRect(3.5, 5.8, 9, 7.8);
    g.fillStyle = onLight ? '#33225e' : '#24123f'; g.fillRect(7.6, 5.8, .9, 7.8); g.fillRect(3.5, 9.3, 9, .9);
  },
  // Sprung open: a closed one beside a name says that something is private.
  lock(g, onLight) {
    const { pale, deep, glow } = inks(g, onLight);
    g.strokeStyle = pale; g.lineWidth = 1.9; g.beginPath(); g.moveTo(3.4, 8); g.lineTo(3.4, 3.4); g.lineTo(5.2, 1.2); g.lineTo(8.4, 1.2); g.lineTo(10.2, 3.4); g.lineTo(10.2, 5); g.stroke();
    g.fillStyle = deep; g.beginPath(); g.roundRect(1.6, 7.4, 12.8, 8.2, 1.2); g.fill();
    g.fillStyle = onLight ? '#ffd6ff' : glow; g.fillRect(6.5, 8.9, 3, 2.7); g.fillRect(7.25, 11.2, 1.5, 3);
  },
  // Portal's chest under snow, tied up: a lid wider than the chest, the ribbon down the middle, two loops on top.
  christmas(g, onLight) {
    const pale = onLight ? '#c3b2ee' : inks(g, false).pale, red = ramp(g, onLight ? [[0, '#e0304a'], [1, '#c81e38']] : [[0, '#ff5a6e'], [1, '#e02c46']], 8, 0, 8, 16);
    g.fillStyle = ramp(g, onLight ? [[0, '#5a30b0'], [1, '#3a1a80']] : [[0, '#8a5cf0'], [1, '#6236c4']], 8, 5, 8, 16); g.fillRect(2, 9.4, 12, 6.1); g.fillRect(1, 6, 14, 2.8);
    g.fillStyle = pale; g.fillRect(1, 5, 14, 2); g.fillRect(3, 6.6, 1.6, 1.4); g.fillRect(11.6, 6.6, 1.6, 1.4);
    g.fillStyle = red; g.fillRect(6.7, 5, 2.6, 10.5);
    g.strokeStyle = red; g.lineWidth = 1.5; g.lineJoin = 'miter'; for (const s of [-1, 1]) { g.beginPath(); g.moveTo(8, 4.6); g.lineTo(8 + s * 2, 1.2); g.lineTo(8 + s * 4.6, 1.6); g.lineTo(8 + s * 4.2, 4.3); g.closePath(); g.stroke(); }
  },
};
