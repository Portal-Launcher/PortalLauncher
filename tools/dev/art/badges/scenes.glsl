// The things themselves. map(p) gives the distance to the nearest surface and what it is made of, and leaves in `at`
// where on that thing it is. Front faces +z, up is +y, everything within a ball of radius 1.25.
//
// Both badges are made from Portal's own portal, not from a new one: the hexagon, the seams, the blotches, the five
// cracks and the vortex are those of shaders/vortex.frag, with its numbers, given a third dimension.

const int OBSIDIAN = 1, PORTAL = 2, QUARTZ = 3, SPARK = 4, PIXEL = 5;
const float A_OUT = 30., A_IN = 22.5, TAU = 6.2831853;

vec4 at;            // along the side, out from the middle, depth, which side: in art pixels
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

// ---- A first: a small picture whose pixels stand out by as much as each says (firsts.js).
uniform sampler2D drawing;
float stands(vec2 c) { if (c.x < 0. || c.y < 0. || c.x > 15. || c.y > 15.) return 0.; vec4 is = texelFetch(drawing, ivec2(c) + ivec2(16, 0), 0); return is.a < .5 ? 0. : is.r * 255. / 32.; }
// One solid thing, not tiles: a pixel is only rounded off where the next one stands lower or is not there. The pixel
// straight ahead is asked first, so that where two lie level each keeps its own colour.
vec2 map_pixels(vec3 p) {
    const float S = .125; vec3 q = vec3(p.x, -p.y, p.z) / S + vec3(8., 8., 0.);
    vec2 cell = floor(q.xy); float d = 1.; at = vec4(0.);
    for (int i = 0; i < 9; i++) {
        int k = (i + 4) % 9; vec2 c = cell + vec2(k % 3 - 1, k / 3 - 1); float high = stands(c); if (high == 0.) continue;
        vec2 lo = c, hi = c + 1.;
        if (stands(c - vec2(1., 0.)) >= high) lo.x -= .15; if (stands(c + vec2(1., 0.)) >= high) hi.x += .15;
        if (stands(c - vec2(0., 1.)) >= high) lo.y -= .15; if (stands(c + vec2(0., 1.)) >= high) hi.y += .15;
        float b = box(q - vec3((lo + hi) * .5, 0.), vec3((hi - lo) * .5, high), .14);
        if (b < d - 1e-4) { d = b; at = vec4(c, 0., 0.); }
    }
    return vec2(max(d, length(max(abs(q - vec3(8., 8., 0.)) - vec3(9., 9., 6.), 0.))) * S * .9, PIXEL);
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
        bool meets = which == 0 && ((w.w == 5. && w.x < 0. && w.x > -2.) || (w.w == 0. && w.x < 0. && w.y * .57735 + w.x < 2.2));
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
    light = crack(nearest, depth * .09 + one * .31, which == 0 ? 1. : .72, which == 0 ? 1. - apart() : .2) * (which == 0 ? 1.5 - .95 * apart() : 1.);
}
