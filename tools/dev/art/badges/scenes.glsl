// The things themselves. map(p) gives the distance to the nearest surface and what it is made of, and leaves in `at`
// where on that thing it is. Front faces +z, up is +y, everything within a ball of radius 1.25.
//
// All of them are made from Portal's own portal, not from a new one: the hexagon, the seams, the blotches, the five
// cracks and the vortex are those of shaders/vortex.frag, with its numbers, given a third dimension.

const int OBSIDIAN = 1, PORTAL = 2, QUARTZ = 3, SPARK = 4, TINT = 5, CRACKED = 6, GOLD = 7;
const float A_OUT = 30., A_IN = 22.5, TAU = 6.2831853;

vec4 at;            // along the side, out from the middle, depth, which side: in art pixels
vec3 ink;           // what a part of the later badges is coloured, and how rough it is
float gloss = .3;
int run_ = 0;       // a crack in a part of the later badges: which way it runs, and how far the light in it has come
float reach_ = 99., power = 1.;    // power: how bright the portal in a part is
float grain_ = 1.;  // art pixels to one of the picture's: 1 on the large portal, 2 on the small one in the key

float hash12(vec2 p) { vec3 q = fract(vec3(p.xyx) * .1031); q += dot(q, q.yzx + 33.33); return fract((q.x + q.y) * q.z); }
float box(vec3 p, vec3 b, float r) { vec3 q = abs(p) - b + r; return length(max(q, 0.)) + min(max(q.x, max(q.y, q.z)), 0.) - r; }
mat2 rot(float a) { float c = cos(a), s = sin(a); return mat2(c, -s, s, c); }

// One block of the frame: from the middle of a side to its corner. h out from the middle, a along from the middle of the side.
float block(float h, float a, float z, float half_) {
    const float g = .30, r = .95;
    float d1 = A_IN - h + r, d2 = h - A_OUT + r, d3 = abs(z) - half_ + r, d4 = g - a + r, d5 = a * .8660254 - h * .5 + g + r;
    float u = max(d1, d2), v = max(d4, d5);
    vec3 m = max(vec3(u, d3, v), 0.);
    return length(m) + min(max(u, max(d3, v)), 0.) - r;
}
const float THICK = 6.4;

// The frame, with one block left out when `gone` is a block's number (side * 2, + 1 for the far half).
float frame_(vec3 q, float gone, out vec4 where) {
    float ang = atan(q.y, q.x), side = floor(ang / 1.0471976 + .5), sa = side * 1.0471976;
    vec2 n = vec2(cos(sa), sin(sa));
    float h = dot(q.xy, n), along = dot(q.xy, vec2(-n.y, n.x)), a = abs(along);
    side = mod(side + 6., 6.);
    where = vec4(along, h, q.z, side);
    if (side * 2. + (along > 0. ? 1. : 0.) == gone) return max(.12, min(a, h * .5 - a * .8660254) + .3);
    return block(h, a, q.z, THICK);
}
// That one block, on its way in: straight along the side's own line, so where it belongs is never in doubt. The badge
// carries the rest of the story round the back: turned away from you it is home, and the portal is whole.
float apart() { return smoothstep(.10, .86, .5 + .5 * cos(turn * TAU)); }
float loose(vec3 q, float gone, out vec4 where) {
    float side = floor(gone * .5), s = mod(gone, 2.) * 2. - 1., sa = side * 1.0471976;
    vec2 n = vec2(cos(sa), sin(sa)), t = vec2(-n.y, n.x);
    vec3 w = q - vec3(n * 9.2 * apart(), 0.);
    float h = dot(w.xy, n), along = dot(w.xy, t);
    where = vec4(along, h, w.z, side);
    return block(h, along * s, w.z, THICK);
}
float pane(vec3 q) {
    vec2 a = abs(q.xy); float hx = max(a.x, a.x * .5 + a.y * .8660254);
    return max(hx - A_IN - .6, abs(q.z) - 1.1);
}

// A box with flat cut edges.
float cut_(vec3 p, vec3 b, float c) {
    vec3 q = abs(p) - b; const float k = .7071068;
    return max(max(max(q.x, q.y), q.z), max(max(q.x + q.y, q.y + q.z), q.x + q.z) * k + c * k);
}

// ---- Early supporter: the portal while its last block is on the way.
vec2 map_early(vec3 p) {
    const float S = .0278; p += vec3(.035, .075, 0.);
    vec3 q = vec3(p.x, -p.y, p.z) / S;
    vec4 w1, w2;
    float f = frame_(q, 11., w1), l = loose(q, 11., w2), v = pane(q), s = 1e3, o = apart();
    // light going from the block to its place, one bit after another
    if (o > .25) for (int i = 0; i < 4; i++) {
        float k = float(i); vec2 n = vec2(.5, -.8660254), t = vec2(.8660254, .5);
        vec3 c = vec3(n * (30.6 - 2.7 * k) + t * 7.2, 0.);
        vec3 e = q - c; e = vec3(dot(e.xy, n), dot(e.xy, t), e.z);
        s = min(s, box(e, vec3(mix(1.05, .5, k / 3.)) * smoothstep(.25, .6, o), .1));
    }
    vec2 m = vec2(f, OBSIDIAN); at = w1;
    if (l < m.x) { m = vec2(l, OBSIDIAN); at = w2; }
    if (v < m.x) { m = vec2(v, PORTAL); at = vec4(q, 0); }
    if (s < m.x) { m = vec2(s, SPARK); at = vec4(q, 0); }
    m.x *= S * .86; return m;
}

// ---- Staff: the key to it. The bow is the portal, whole, held by its lowest corner; the rest is cut from the pale
// stone in Portal's mark.
vec2 map_staff(vec3 p) {
    p.xy = rot(-.70) * p.xy;
    const float S = .0172;
    vec3 k = p / S; k.y += 8.;                          // 0 is the bow's lowest corner
    vec3 q = vec3(k.x, 34.64 - k.y, k.z);
    vec4 w; float f = frame_(q, -1., w), v = pane(q);
    float stone = cut_(k - vec3(0, -3.2, 0), vec3(10.6, 6.2, 9.4), 2.);
    vec3 g = vec3(abs(k.x), k.yz) - vec3(10.4, 3.6, 0.); g.xy = rot(-.5235988) * g.xy;
    stone = min(stone, cut_(g, vec3(5.2, 5.6, 9.4), 1.2));
    stone = min(stone, cut_(k - vec3(0, -12.4, 0), vec3(8.2, 2.7, 7.8), 1.6));
    stone = min(stone, cut_(k - vec3(0, -24.4, 0), vec3(6.4, 9., 6.2), 2.));
    stone = min(stone, cut_(k - vec3(0, -42.4, 0), vec3(6.4, 8.8, 6.2), 2.));
    stone = min(stone, cut_(k - vec3(11., -45.6, 0), vec3(10.4, 4.6, 5.), 2.));
    stone = min(stone, cut_(k - vec3(8.4, -31.6, 0), vec3(8.2, 3.8, 5.), 2.));
    stone = min(stone, box(k - vec3(0, -28., 0), vec3(4.6, 20., 4.4), .3));
    vec2 m = vec2(f, OBSIDIAN); at = w;
    if (v < m.x) { m = vec2(v, PORTAL); at = vec4(q, 0); }
    if (stone < m.x) { m = vec2(stone, QUARTZ); at = vec4(k, 0); }
    m.x *= S * .8; return m;
}

// ---- The others: put together from parts. Each part says what it is made of and its colour; the nearest one wins.
// The portal is never stuck on as a sign: its light is inside the thing, and does something there as the thing turns.
vec2 M;
void put(float d, int what, vec4 w, vec3 c, float g) { if (d < M.x) { M = vec2(d, float(what)); at = w; ink = c; gloss = g; } }
// One crack from end to end of a part, along x (0), y (1) or z (2), alight up to `upto`.
void split(float d, vec4 w, vec3 c, float g, int along, float upto) { if (d < M.x) { put(d, CRACKED, w, c, g); run_ = along; reach_ = upto; } }
const vec3 PALE = vec3(.50, .46, .60), DARK = vec3(.016, .010, .040), PLUM = vec3(.042, .014, .115), VIOLET = vec3(.105, .030, .300), ROSE = vec3(1., .10, .66), WARM = vec3(1., .52, .80);
vec3 turnY(vec3 q, float a) { q.xz = rot(a) * q.xz; return q; }
vec3 turnX(vec3 q, float a) { q.yz = rot(a) * q.yz; return q; }
vec3 turnZ(vec3 q, float a) { q.xy = rot(a) * q.xy; return q; }
// Leant towards the eye, from whichever side it is seen: for what is flat and lies.
vec3 leant(vec3 q, float a) { float t = turn * TAU; mat3 m = mat3(cos(t), 0., -sin(t), 0., 1., 0., sin(t), 0., cos(t)); return transpose(m) * turnX(m * q, a); }
// Where on a box a point lies, as seen from the side it is on: so light behind glass goes in from every side.
vec4 facing(vec3 b, vec3 size_, float k) { vec3 a = abs(b) / size_; return a.x > a.z ? vec4(b.zy * k, b.x, 0.) : vec4(b.xy * k, b.z, 0.); }

// Contributor: a hammer. The face that strikes is alight, and the crack carries that light on through its whole head.
void map_maker(vec3 q) {
    // turned a little, so that the face that strikes is seen from the front as well
    vec3 k = turnZ(turnY(q, .5), .62) + vec3(0., 3., 0.); float far = 1. - apart();
    put(cut_(k - vec3(0, -7, 0), vec3(3.2, 18., 3.2), 1.2), TINT, vec4(k, 1.), VIOLET, .4);
    for (int i = 0; i < 3; i++) put(cut_(k - vec3(0, -23. + 4.4 * float(i), 0), vec3(4.2, 1.5, 4.2), .8), TINT, vec4(k, 2.), PALE, .3);
    vec3 h = k - vec3(0, 16., 0); float upto = mix(1., 24., far);
    split(cut_(h, vec3(12.5, 7.8, 7.4), 1.6), vec4(-h.x, h.yz, 3.), PALE, .26, 0, upto);
    vec3 e = vec3(abs(h.x) - 13.4, h.yz);
    split(cut_(e, vec3(3.8, 9.6, 9.2), 2.), vec4(-h.x, h.yz, 3.), DARK, .18, 0, upto);
    if (h.x > 0.) {
        put(max(cut_(e - vec3(4.4, 0, 0), vec3(1.8, 7.8, 7.4), 1.4), -box(e - vec3(6., 0, 0), vec3(3., 5.4, 5.), .1)), TINT, vec4(h, 5.), PALE, .22);
        power = 1. + .6 * far; put(cut_(e - vec3(3.8, 0, 0), vec3(.9, 5.6, 5.2), .2), PORTAL, vec4(h.zy * 3.1, h.x, 0.), PALE, 0.);
    } else put(cut_(e - vec3(4.4, 0, 0), vec3(1.6, 7.6, 7.2), 1.4), TINT, vec4(h, 5.), PALE, .22);
}
// Bug hunter: a beetle. Its wing cases stand open towards you and close behind.
void map_bugs(vec3 q) {
    vec3 k = turnZ(q + vec3(0., 3., 0.), -.35) * 1.05; float o = apart();
    vec3 b = k - vec3(0, -4., 0);
    power = .8 + .7 * o; put(cut_(b, vec3(7.6, 14., 4.2), 3.4), PORTAL, vec4(b * vec3(1.5, 1.35, 1.), 0.), PALE, 0.);
    vec3 s = vec3(abs(k.x), k.yz) - vec3(1., 9.4, 2.6); s = turnZ(s, .10 + .42 * o); s = turnY(s, -.20 * o);
    split(cut_(s - vec3(6., -13.6, 1.2), vec3(5.9, 13.6, 3.4), 3.2), vec4(s - vec3(6.6, -13.6, 1.2), 11.), DARK, .10, 1, 99.);
    vec3 t = k - vec3(0, 12.4, .6);
    put(cut_(t, vec3(8.6, 3.6, 4.6), 2.2), TINT, vec4(t, 12.), PLUM, .16);
    vec3 h = k - vec3(0, 18., .6);
    put(cut_(h, vec3(5.2, 3.4, 3.8), 1.8), TINT, vec4(h, 13.), DARK, .14);
    vec3 m = vec3(abs(h.x), h.yz);
    put(cut_(m - vec3(3.9, 1.6, 2.6), vec3(1.2, 1.2, 1.4), .3), SPARK, vec4(m, 0.), WARM, 0.);
    vec3 a = turnZ(m - vec3(3., 2.6, 0), -.55);
    put(cut_(a - vec3(0, 3.6, 0), vec3(1.2, 4.6, 1.2), .3), TINT, vec4(a, 14.), PALE, .3);
    a = turnZ(a - vec3(0, 7.4, 0), .75);
    put(cut_(a - vec3(0, 2., 0), vec3(1.2, 3.2, 1.2), .3), TINT, vec4(a, 14.), PALE, .3);
    // Small legs along the edge of the body, out of the shell's stone. Each has three pieces, thinner and turned further
    // back one after another, so they stay close and leave the light free.
    for (int i = 0; i < 3; i++) {
        float way = 1. - float(i);
        vec3 l = vec3(abs(k.x), k.yz) - vec3(6.6, -1.2 + 6.2 * way, -1.8); l = turnZ(l, .20 + .22 * way);
        put(cut_(l - vec3(1.9, 0, 0), vec3(3.2, 2., 1.8), .8), TINT, vec4(l, 15.), PLUM, .16);
        l = turnZ(l - vec3(3.8, 0, 0), -.80);
        put(cut_(l - vec3(1.5, 0, 0), vec3(2.4, 1.55, 1.5), .6), TINT, vec4(l, 15.), DARK, .14);
        l = turnZ(l - vec3(3., 0, 0), -.80);
        put(cut_(l - vec3(1., 0, 0), vec3(1.6, 1.05, 1.1), .4), TINT, vec4(l, 15.), VIOLET, .2);
    }
}
// Translator: an open book. The A and the sign for "writing" are cut through the page, and the light comes up through them.
float glyph(vec2 c, int one) {
    ivec2 i = ivec2(floor(c)); if (i.x < 0 || i.x > 4 || i.y < 0 || i.y > 6) return 0.;
    int row = one == 0 ? int[7](4, 10, 17, 17, 31, 17, 17)[i.y] : int[7](4, 31, 10, 10, 4, 10, 17)[i.y];
    return float(row >> (4 - i.x) & 1);
}
void map_words(vec3 q) {
    float o = apart(); vec3 k = turnZ(q, .06) / .9; float right = step(0., k.x);
    vec3 s = vec3(abs(k.x), k.yz + vec2(0., 1.)); s = turnY(s, mix(.86, .38, o));
    vec3 c0 = s - vec3(12.4, 0, -2.6);
    split(cut_(c0, vec3(12.8, 17.6, 1.4), .8), vec4(vec3(c0.x, c0.y, c0.z), 21. + right), VIOLET, .30, 1, 99.);
    vec3 c = vec3(abs(s.x - 12.4), abs(s.y), s.z) - vec3(10.8, 15.6, -2.6);
    put(cut_(c, vec3(2.8, 2.8, 2.1), .8), TINT, vec4(c, 22.), PALE, .22);
    float leaf = floor(s.z) * .5;
    vec2 g = (vec2(right > .5 ? s.x : 22.8 - s.x, 9.6 - s.y) - vec2(4.4, 0.)) / 2.8;
    float on_ = s.z > 1. ? glyph(g, int(right)) : 0.;
    // a letter lies one unit deep in the page
    vec2 in_ = (.5 - abs(fract(g) - .5)) * 2.8;
    float page = cut_(s - vec3(11.4, 0, .6), vec3(11.2, 15.8, 2.2), .7);
    if (on_ > .5 && s.z < 3.) page = min(max(page, s.z - 1.8), min(in_.x, in_.y) + .12);
    put(page, on_ > .5 ? SPARK : TINT, vec4(s.xy, s.z, 23.), on_ > .5 ? mix(vec3(.13, .010, .70), vec3(.28, .024, .72), clamp(g.y / 7., 0., 1.)) * (.6 + .4 * o) : PALE * (abs(s.y) > 15.2 || s.x > 22. ? (fract(leaf) < .4 ? .62 : 1.) : 1.) * .95, .55);
    put(cut_(vec3(k.x, k.y, k.z + 4.4), vec3(2.6, 17.8, 1.6), .8), TINT, vec4(k, 24.), DARK, .2);
    M.x *= .9;
}
// Tester: a flask of the vortex, still bubbling.
void map_tester(vec3 q) {
    vec3 k = turnZ(q, -.22) + vec3(0., 4.6, 0.); float o = apart();
    vec3 b = k - vec3(0, -6., 0);
    // the panes at its sides light up as they come round
    if (abs(b.x) / 13. > abs(b.z) / 10.4) power = .35 + .65 * (1. - abs(cos(turn * TAU)));
    put(cut_(b, vec3(15., 13., 10.4), 6.), PORTAL, facing(b, vec3(13., 13., 10.4), 1.45), PALE, 0.);
    put(cut_(b - vec3(0, -12.6, 0), vec3(10.6, 2.6, 8.4), 1.2), TINT, vec4(b, 31.), DARK, .14);
    put(cut_(k - vec3(0, 8.4, 0), vec3(8.4, 2.4, 7.4), 1.6), TINT, vec4(k, 32.), DARK, .14);
    put(cut_(k - vec3(0, 13., 0), vec3(5.4, 4., 5.), 1.4), TINT, vec4(k, 33.), PALE, .22);
    put(cut_(k - vec3(0, 17.6, 0), vec3(7.4, 1.9, 6.6), 1.2), TINT, vec4(k, 34.), PALE, .22);
    for (int i = 0; i < 3; i++) {
        float f = float(i); vec3 c = k - vec3(vec3(-2.4, 2.8, -1.2)[i], 21.8 + f * 3.9 * o, vec3(1., -1., .4)[i]);
        put(box(c, vec3(vec3(2., 1.6, 1.1)[i] * (.25 + .75 * o)), .2), SPARK, vec4(c, 0.), i == 1 ? WARM : ROSE, 0.);
    }
}
// Creator: a workbench. The nine fields on it light up, and a new block rises out of them.
void map_creator(vec3 q) {
    vec3 k = turnY(leant(q, .36), .62) + vec3(0., 6., 0.); float o = apart();
    vec3 b = k - vec3(0, -4.6, 0);
    put(cut_(b, vec3(13.4, 8.6, 13.4), .8), TINT, vec4(b, 41.), PLUM, .30);
    vec3 e = vec3(abs(b.x) - 13., b.y, abs(b.z) - 13.);
    put(cut_(e, vec3(2.6, 9.4, 2.6), .8), TINT, vec4(b, 42.), PALE, .24);
    // a drawer with a handle on each side
    vec3 f = abs(b.x) > abs(b.z) ? vec3(b.z, b.y, abs(b.x)) : vec3(b.x, b.y, abs(b.z));
    put(cut_(f - vec3(0, 1.4, 13.4), vec3(8.6, 4., 1.), .6), TINT, vec4(f, 43.), VIOLET, .3);
    put(cut_(f - vec3(0, 1.4, 14.6), vec3(3., 1., 1.), .4), TINT, vec4(f, 44.), PALE, .2);
    // the top: light between dark and pale, seen through a grid of three by three
    vec3 t = k - vec3(0, 6.4, 0);
    put(cut_(t, vec3(16.2, 2.8, 16.2), 1.), TINT, vec4(t, 45.), DARK, .16);
    power = .6 + .7 * o; put(cut_(t - vec3(0, 2.5, 0), vec3(12.4, .8, 12.4), .2), PORTAL, vec4(t.xz * .9, t.y, 0.), PALE, 0.);
    vec2 c = abs(t.xz); float bar = min(abs(c.x - 4.2), abs(c.y - 4.2)) - .9;
    put(max(max(bar, max(c.x, c.y) - 12.6), abs(t.y - 3.) - 1.1), TINT, vec4(t, 46.), PALE, .24);
    put(max(cut_(t - vec3(0, 2.6, 0), vec3(16.4, 1.6, 16.4), .8), 12.2 - max(c.x, c.y)), TINT, vec4(t, 47.), PALE, .24);
    vec3 n = turnY(k - vec3(0, 9.6 + 11.6 * o, 0), .5 * o); float grow = mix(.55, 1., o);
    split(cut_(n, vec3(6.4 * grow), .9), vec4(n, 48.), VIOLET * 1.5, .14, 1, 99.);
}
// Years here: a cake with one candle lit.
void map_years(vec3 q) {
    vec3 k = turnY(q, .55) + vec3(0., 9.4, 0.); float t = turn * TAU;
    put(cut_(k - vec3(0, -9.4, 0), vec3(19., 1.4, 19.), .8), TINT, vec4(k, 51.), DARK, .12);
    put(cut_(k - vec3(0, -2.6, 0), vec3(15.4, 6., 15.4), 1.), TINT, vec4(k, 52.), VIOLET, .55);
    // its filling is the light itself
    power = 1.25; put(cut_(k - vec3(0, -3., 0), vec3(15.7, 1.5, 15.7), .2), PORTAL, facing(vec3(k.x, k.y + 3., k.z), vec3(1.), 1.), PALE, 0.);
    // the icing, running down by whole pixels
    float side = abs(k.x) > abs(k.z) ? k.z : k.x, drip = floor(hash12(vec2(floor((side + 40.) / 3.9), 3.)) * 4.) * 1.5;
    put(max(cut_(k - vec3(0, 1.2, 0), vec3(16.4, 5., 16.4), 1.2), 2.4 - drip - k.y) * .7, TINT, vec4(k, 53.), PALE * 1.2, .34);
    vec3 r = vec3(abs(k.x) - 10.4, k.y - 7.2, abs(k.z) - 10.4);
    put(cut_(r, vec3(2.4, 1.9, 2.4), .7), TINT, vec4(r, 54.), ROSE * .6, .2);
    vec3 c = k - vec3(0, 11., 0);
    put(cut_(c, vec3(2.5, 6., 2.5), .5), TINT, vec4(c, 55.), fract((c.y + c.x) / 6.) < .5 ? VIOLET * 1.6 : PALE * 1.2, .3);
    put(box(k - vec3(0, 17.6, 0), vec3(.6, 1.2, .6), .1), TINT, vec4(k, 56.), DARK, .5);
    // the flame, a drop built up in steps, leaning a little as it goes round
    vec3 f = k - vec3(0, 18.6, 0); float l = floor(f.y / 1.6), up = 1.6 * l + .8;
    f.x -= .9 * sin(t * 3.) * smoothstep(2., 12., up); f.z -= .6 * cos(t * 3.) * smoothstep(2., 12., up);
    float flame = 1e3, core = 1e3;
    for (int i = 0; i < 8; i++) {
        float w = float[8](1.7, 2.9, 3.5, 3.4, 2.7, 1.9, 1.2, .6)[i];
        flame = min(flame, box(f - vec3(0, 1.6 * float(i) + .8, 0), vec3(w, .82, w), .1));
    }
    put(flame * .8, SPARK, vec4(f, 0.), f.y < 1.6 ? vec3(.42, .06, .95) : f.y < 7.4 && abs(cos(t) * q.x + sin(t) * q.z) < 1.9 ? vec3(1., .58, .84) : ROSE * .8, 0.);
}
// Guide: a lantern held out for somebody who is stuck. It is brightest when it looks at you.
void map_guide(vec3 q) {
    vec3 k = turnY(q, .50) + vec3(0., 4., 0.); float o = apart();
    vec3 b = k - vec3(0, -3., 0);
    power = .42 + 1.25 * o; put(cut_(b, vec3(8.8, 11., 8.8), 1.), PORTAL, facing(b, vec3(1.), 1.75), PALE, 0.);
    vec3 e = vec3(abs(b.x) - 9.4, b.y, abs(b.z) - 9.4);
    put(cut_(e, vec3(1.8, 11.4, 1.8), .5), TINT, vec4(b, 61.), DARK, .15);
    // a cross in every window
    put(cut_(b, vec3(10.2, 1., 10.2), .3), TINT, vec4(b, 61.), DARK, .15);
    put(min(cut_(b, vec3(1., 11.4, 10.2), .3), cut_(b, vec3(10.2, 11.4, 1.), .3)), TINT, vec4(b, 61.), DARK, .15);
    put(cut_(b - vec3(0, -13.2, 0), vec3(12.8, 2.4, 12.8), 1.2), TINT, vec4(b, 62.), PALE, .24);
    put(cut_(b - vec3(0, -16.6, 0), vec3(9.6, 1.8, 9.6), 1.), TINT, vec4(b, 63.), DARK, .15);
    put(cut_(b - vec3(0, 13., 0), vec3(14.4, 2.2, 14.4), 1.2), TINT, vec4(b, 64.), PALE, .24);
    put(cut_(b - vec3(0, 17., 0), vec3(9.8, 2.4, 9.8), 1.6), TINT, vec4(b, 65.), DARK, .15);
    put(cut_(b - vec3(0, 20.4, 0), vec3(5., 1.8, 5.), 1.), TINT, vec4(b, 66.), DARK, .15);
    vec3 r = turnY(k, -.50) - vec3(0, 23.4, 0);
    put(max(max(cut_(vec3(r.xy, 0.), vec3(6.6, 5.6, 9.), 1.8), abs(r.z) - 1.5), -cut_(r, vec3(3.9, 2.9, 9.), 1.2)), TINT, vec4(r, 67.), VIOLET, .2);
}
// Locksmith: a padlock of obsidian. Light in the keyhole; turned round, it has sprung open.
void map_lock(vec3 q) {
    vec3 k = q + vec3(0., 6.6, 0.); float open_ = 1. - apart();
    vec3 b = k - vec3(0, -4., 0); vec2 h = vec2(abs(b.x), b.y - 1.6);
    // the keyhole: a round of whole pixels and a foot that widens
    float foot = h.y < -8. ? 3. : h.y < -6. ? 2.2 : 1.4;
    float hole = min(min(box(vec3(h, 0.), vec3(2.6, 4.4, 1.), .1), box(vec3(h, 0.), vec3(4.4, 2.6, 1.), .1)), box(vec3(h.x, h.y + 6.2, 0.), vec3(foot, 4.4, 1.), .1));
    float body = max(cut_(b, vec3(16.4, 13., 7.4), 2.4), -max(hole - .2, 4.6 - abs(b.z)));
    // the crack climbs from the keyhole and reaches the shackle as that springs open
    if (b.y > 6. && abs(b.z) > 6.8) split(body, vec4(b, 91.), DARK * 1.3, .13, 1, mix(9., 18., open_)); else put(body, TINT, vec4(b, 91.), DARK * 1.3, .13);
    power = .9 + .7 * open_; put(cut_(b, vec3(6., 10., 4.9), .3), PORTAL, vec4((b.xy - vec2(0., -.6)) * 2.1, b.z, 0.), PALE, 0.);
    // a thin pale rim round the hole, and pale feet at the corners
    put(max(max(hole - .7, -(hole - .2)), abs(b.z) - 8.), TINT, vec4(b, 92.), PALE, .22);
    vec3 e = vec3(abs(b.x) - 14.4, abs(b.y) - 11., b.z);
    put(cut_(e, vec3(2.9, 2.9, 8.2), 1.), TINT, vec4(e, 93.), PALE, .24);
    float up = smoothstep(0., .55, open_), sw = smoothstep(.55, 1., open_);    // it lifts out first, then swings
    vec3 s = k - vec3(-9.2, 9. + 7. * up, 0.); s = turnY(s, .75 * sw); s.x -= 9.2;
    float bow = max(max(cut_(vec3(s.x, s.y - 3.4, 0.), vec3(12., 13., 9.), 5.), abs(s.z) - 3.2), -cut_(s - vec3(0, 1., 0), vec3(6.4, 9.8, 9.), 3.));
    bow = max(bow, s.x > 0. ? -6.8 + 4. * up - s.y : -99.);
    put(bow * .9, TINT, vec4(s, 94.), VIOLET * 1.3, .2);
}
// Christmas: a chest of obsidian and violet with snow on its lid, tied up as a present. Only the ribbon is red. From the
// front a line of light under its lid; turned round, the lid has come off, and what was in there rises.
float fir(vec2 c) {
    ivec2 i = ivec2(floor(c)); if (i.x < 0 || i.x > 4 || i.y < 0 || i.y > 6) return 0.;
    return float(int[7](4, 4, 14, 14, 31, 31, 4)[i.y] >> (4 - i.x) & 1);
}
void map_christmas(vec3 q) {
    const vec3 RED = vec3(.620, .012, .026), WINE = vec3(.250, .006, .020);
    float open_ = 1. - apart(), up = smoothstep(0., .8, open_);
    vec3 k = turnY(leant(q, .44), .66) * 1.08 + vec3(0., mix(1.6, 6.4, up), 0.);    // shut it is lower than open, and stands in the middle both times
    // the chest: a darker frame, and firs on each side of the ribbon
    vec3 b = k - vec3(0, -7.4, 0); vec2 f = abs(b.x) > abs(b.z) ? b.zy : b.xy;
    bool edge = abs(f.x) > 12.6 || abs(f.y) > 7.4;
    float hollow = -box(k - vec3(0, 3., 0), vec3(12.2, 4.4, 12.2), .1);    // its walls stand above what fills it
    put(max(cut_(b, vec3(14.6, 9.4, 14.6), 1.), hollow), TINT, vec4(b, 101.), edge ? DARK * 1.4 : mix(PLUM * 1.5, PALE * .72, fir(vec2(2.5 + (abs(f.x) - 7.8) / 1.6, (5.6 - f.y) / 1.6))), .18);
    // feet of pale stone
    vec3 e = vec3(abs(b.x) - 13., b.y + 7.4, abs(b.z) - 13.);
    put(max(cut_(e, vec3(2.6, 2.6, 2.6), .9), hollow), TINT, vec4(e, 110.), PALE, .24);
    put(max(min(cut_(b, vec3(3., 9.7, 15.3), .5), cut_(b, vec3(15.3, 9.7, 3.), .5)), hollow), TINT, vec4(b, 102.), abs(f.x) > 1.9 ? WINE : RED, .36);
    // it is full of light; while it is shut the light stands in the gap under the lid, even all round
    power = 1.35; put(cut_(k - vec3(0, -.9, 0), vec3(12.4, 1.4, 12.4), .1), PORTAL, vec4(k.xz * 1.35, k.y, 0.), PALE, 0.);
    float full = 1. - smoothstep(.0, .35, up);
    if (full > .02) put(max(box(k - vec3(0, 1. + 3.4 * full, 0), vec3(12.9, 3.4 * full, 12.9), .1), 11.7 - max(abs(k.x), abs(k.z))), SPARK, vec4(k, 0.), mix(vec3(.30, .05, .95), vec3(.95, .42, 1.), smoothstep(12.5, 0., 1.6 * floor(min(abs(k.x), abs(k.z)) / 1.6) + .8)), 0.);
    // the lid
    vec3 l = k - vec3(0, mix(12., 17.2, up), 0); l = turnY(turnZ(l, .20 * up), .34 * up); vec2 g = abs(l.x) > abs(l.z) ? l.zy : l.xy;
    bool top = l.y > 4.5; vec2 a = abs(l.xz);
    put(cut_(l, vec3(15.6, 4.9, 15.6), 1.2), TINT, vec4(l, 103.), l.y < -3.2 ? DARK * 1.4 : VIOLET * 1.25, .20);
    // snow on it, which hangs over its edges
    float drip = floor(hash12(vec2(floor((g.x + 40.) / 3.1), 7.)) * 4.) * 1.7;
    put(max(cut_(l - vec3(0, 2.6, 0), vec3(16.4, 4.2, 16.4), 1.4), 3.6 - drip - l.y) * .7, TINT, vec4(l, 111.), PALE * 1.3, .36);
    float band = top ? min(a.x, a.y) : abs(g.x);
    vec3 o = l - vec3(0, 1.2, 0);
    put(min(cut_(o, vec3(3., 6.4, 17.1), .5), cut_(o, vec3(17.1, 6.4, 3.), .5)), TINT, vec4(l, 104.), band > 1.9 ? WINE : RED, .36);
    // its clasp hangs over the edge
    vec3 c = l - vec3(0, -4.6, 17.7);
    put(cut_(c, vec3(3.1, 4.2, 1.3), .8), abs(c.x) < 1.1 && abs(c.y + .4) < 1.7 ? SPARK : TINT, vec4(c, 105.), abs(c.x) < 1.1 && abs(c.y + .4) < 1.7 ? ROSE * .7 : PALE, .24);
    // the bow, broadside to the corner that looks at you
    vec3 w = turnY(l - vec3(0, 8.4, 0), -.66), s = vec3(abs(w.x), w.yz);
    e = turnZ(s - vec3(1.6, 1., 0), .52) - vec3(5.6, 0, 0);
    put(max(cut_(e, vec3(5.8, 3.7, 2.7), 1.9), -cut_(e - vec3(.3, 0, 0), vec3(3.7, 2., 9.), .9)), TINT, vec4(e, 106.), abs(e.z) > 1.7 ? WINE : RED, .42);
    e = turnZ(turnY(s - vec3(2., -.4, 1.6), -.55), -.12) - vec3(4.6, 0, 0);
    put(cut_(e, vec3(5., .8, 1.9), .3), TINT, vec4(e, 107.), WINE * 1.3, .42);
    // a smaller pair across it, so that it is a bow from the side as well
    s = vec3(abs(w.z), w.y, w.x); e = turnZ(s - vec3(1.6, .6, 0), .30) - vec3(4.4, 0, 0);
    put(max(cut_(e, vec3(4.4, 2.9, 2.2), 1.5), -cut_(e - vec3(.3, 0, 0), vec3(2.5, 1.1, 9.), .7)), TINT, vec4(e, 109.), abs(e.z) > 1.4 ? WINE : RED, .42);
    put(cut_(w - vec3(0, 1.4, 0), vec3(2.6, 2.5, 3.2), 1.), TINT, vec4(w, 108.), RED, .4);
    // snow out of the light: through the gap, round the lid and up, once round with the badge
    for (int i = 0; i < 5; i++) {
        float n = float(i), h = fract(turn * 2. + n * .2 + .1), out_ = smoothstep(0., .4, h), a = (n < 4. ? n : 1.5) * 1.5707963 + .12;
        vec3 d = k - vec3(sin(a) * mix(9., 21.5, out_), 5.5 + 3. * out_ + 15. * smoothstep(.25, 1., h), cos(a) * mix(9., 21.5, out_));
        float s = (1.25 + .6 * hash12(vec2(n, 4.))) * sin(3.1415927 * h) * smoothstep(.35, .75, open_);
        vec3 c = turnY(d, .5 * n + turn * TAU), l_ = abs(c); float side = l_.y > max(l_.x, l_.z) ? 1.25 : l_.x > l_.z ? .55 : .85;    // lit from above, like the rest
        if (s > .05) put(box(c, vec3(s), .15), SPARK, vec4(d, 0.), (i % 2 == 0 ? vec3(.42, .24, .92) : vec3(.90, .40, .74)) * side, 0.);
    }
    M.x *= .85;
}
vec2 map_parts(vec3 p) {
    float S = .0355; vec3 q = p / S; M = vec2(1e3, 0.);
#if WHICH == 2
    map_maker(q);
#elif WHICH == 3
    map_bugs(q);
#elif WHICH == 4
    map_words(q);
#elif WHICH == 5
    map_tester(q);
#elif WHICH == 6
    map_creator(q);
#elif WHICH == 7
    map_years(q);
#elif WHICH == 8
    map_guide(q);
#elif WHICH == 9
    map_lock(q);
#elif WHICH == 10
    map_christmas(q);
#endif
    return vec2(M.x * S * .8, M.y);
}

// ---- What they are made of, from shaders/vortex.frag

float bayer2(vec2 a) { a = floor(a); return fract(a.x * .5 + a.y * a.y * .75); }
float bayer4(vec2 a) { return bayer2(a * .5) * .25 + bayer2(a); }
vec3 ramp(float i) {
    if (i < .5) return vec3(.039, .016, .086);
    if (i < 1.5) return vec3(.098, .035, .220);
    if (i < 2.5) return vec3(.196, .075, .431);
    if (i < 3.5) return vec3(.357, .141, .741);
    if (i < 4.5) return vec3(.588, .290, .961);
    if (i < 5.5) return vec3(.839, .455, 1.);
    if (i < 6.5) return vec3(1., .640, .950);
    return vec3(1., .930, 1.);
}
vec3 vortex(vec2 q, float t) {
    vec2 ip = floor(q / grain_); vec2 v = (ip + .5) * grain_, a = abs(v);
    float hx = max(a.x, a.x * .5 + a.y * .8660254), rv = length(v) / 23., turn_ = atan(v.y, v.x) / TAU, lr = log(rv + .035);
    float s1 = turn_ * 3. - lr * 1.25 + t * .10 + turn, s2 = turn_ * 2. + lr * .70 - t * .045 - turn;    // it swirls on as the thing turns, whole steps a round
    float arm1 = abs(fract(s1) - .5) * 2., arm2 = abs(fract(s2) - .5) * 2., core = 1. - smoothstep(0., 1., rv);
    float b = core * .66 + arm1 * (.16 + .26 * rv) + arm2 * .09;
    b *= mix(.16, 1., smoothstep(0., 7.5, 23. - hx));    // darker at the rim than on the flat one, so the frame stands off it
    float idx = clamp(floor(b * 7.2 + bayer4(ip) * .95 - .1), 0., 6.);
    if (rv < .075) idx = 7.;
    return pow(ramp(idx), vec3(2.2));
}
// The light in a crack: white hot, pink, violet, as in the mark.
vec3 crack(float d, float pulse, float wide, float spill) {
    pulse = fract(pulse);
    vec3 hot = pulse < .34 ? vec3(1., .65, 1.) : pulse < .67 ? vec3(1., .105, .72) : vec3(.485, .06, .914);
    return d < .8 * wide ? hot * 1.35 : d < 1.7 * wide ? vec3(.18, .018, .61) * (.40 + spill) : vec3(.13, .02, .55) * .30 * spill * smoothstep(7., 1.5, d);
}
// Obsidian by the art pixel: its colour, how rough it is, which way the pixel leans, and the light in its cracks.
void obsidian(vec4 w, vec3 face, out vec3 base, out float rough, out vec2 lean, out vec3 light) {
    // which face of the block: its front, its rim, or a side cut
    vec2 ip = abs(face.z) > .6 ? w.xy : abs(face.y) > .6 ? w.xz : w.yz;
    ip = floor(ip / grain_);
    float blot = hash12(floor(ip / 3.) + w.w * 13.), fleck = hash12(ip + 91. + w.w);
    float tone = blot < .4 ? 0. : blot < .82 ? 1. : 2.;
    if (fleck > .95) tone += 2.; else if (fleck < .16) tone -= 1.;
    tone = clamp(tone + 1., 0., 4.);
    vec3 c = tone < .5 ? vec3(.031, .020, .059) : tone < 1.5 ? vec3(.067, .043, .125) : tone < 2.5 ? vec3(.110, .071, .220)
           : tone < 3.5 ? vec3(.176, .106, .384) : vec3(.310, .176, .680);
    base = pow(c, vec3(1.7)); rough = mix(.12, .34, hash12(ip + 7.));
    lean = (vec2(hash12(ip + 17.), hash12(ip + 43.)) - .5) * .10;
    light = vec3(0.);
    if (abs(face.x) > .6) {
        // the two faces the last block will meet, lit by what is coming
        bool meets = WHICH == 0 && ((w.w == 5. && w.x < 0. && w.x > -2.) || (w.w == 0. && w.x < 0. && w.y * .57735 + w.x < 2.2));
        if (meets) light = vec3(1., .105, .72) * (.10 + .75 * step(.55, hash12(ip + 3.))) * apart();
        return;
    }
    float sa = w.w * 1.0471976; vec2 n = vec2(cos(sa), sin(sa)), q = n * w.y + vec2(-n.y, n.x) * w.x;
    q = floor(q) + .5;
    // how far along the crack: across the front, and on over the edges
    float depth = floor(w.y - A_IN + (THICK - w.z)), r = length(q), ang = atan(q.y, q.x), nearest = 9., one = 0.;
    for (int k = 0; k < 5; k++) {
        float fk = float(k), seg = depth * .5;
        float j0 = hash12(vec2(floor(seg), fk * 7. + 3.)), j1 = hash12(vec2(floor(seg) + 1., fk * 7. + 3.));
        float da = mod(ang - (fk * 1.2566371 + .42) + 3.1415927, TAU) - 3.1415927;
        float d = abs(da * r - (mix(j0, j1, fract(seg)) - .5) * 5.);
        if (d < nearest) { nearest = d; one = fk; }
    }
    light = crack(nearest, depth * .09 + one * .31, WHICH == 0 ? 1. : .72, WHICH == 0 ? 1. - apart() : .2) * (WHICH == 0 ? 1.5 - .95 * apart() : 1.);
}
