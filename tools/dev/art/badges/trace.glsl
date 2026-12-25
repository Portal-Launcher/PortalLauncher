#version 300 es
precision highp float; precision highp int;
out vec4 col;
uniform vec2 size; uniform float turn; uniform int pass_;    // WHICH, the badge, is written in before this is compiled
//SCENES
vec2 map(vec3 p) {
#if WHICH == 0
    return map_early(p);
#elif WHICH == 1
    grain_ = 2.; return map_staff(p);
#else
    grain_ = WHICH == 3 || WHICH == 5 ? 1.4 : WHICH == 8 ? 1.7 : WHICH == 9 ? 2. : WHICH == 6 || WHICH == 7 || WHICH == 10 ? 1. : 3.; return map_parts(p);
#endif
}

uint seed;
float rnd() { seed = seed * 747796405u + 2891336453u; uint w = ((seed >> ((seed >> 28u) + 4u)) ^ seed) * 277803737u; return float((w >> 22u) ^ w) / 4294967296.; }
vec3 ball() { float z = 1. - 2. * rnd(), a = 6.2831853 * rnd(), r = sqrt(max(0., 1. - z * z)); return vec3(r * cos(a), r * sin(a), z); }

// The room: a dark violet studio with three soft lights.
float panel(vec3 d, vec3 at, float w, float h, float soft) {
    vec3 u = normalize(cross(vec3(0, 1, .001), at)), v = cross(at, u);
    float k = dot(d, at); if (k <= 0.) return 0.;
    vec2 q = abs(vec2(dot(d, u), dot(d, v)) / k) - vec2(w, h);
    return 1. - smoothstep(0., soft, max(q.x, q.y));
}
vec3 room(vec3 d) {
    vec3 c = mix(vec3(.020, .014, .034), vec3(.085, .062, .13), smoothstep(-.6, 1., d.y));
    c += vec3(1., .95, 1.) * 9.0 * panel(d, normalize(vec3(-.75, .95, .8)), .42, .30, .10);
    c += vec3(.62, .30, 1.) * (WHICH == 10 ? 1.4 : 3.0) * panel(d, normalize(vec3(1., .12, -.25)), .20, .95, .16);
    c += vec3(1., .42, .86) * 1.1 * panel(d, normalize(vec3(-1., -.35, -.35)), .16, .7, .2);
    c += vec3(.75, .72, 1.) * 1.5 * panel(d, normalize(vec3(.35, .1, 1.)), .10, .8, .22);
    // broad and low, so a face turned to the eye is never a hole
    c += vec3(.52, .40, .86) * .42 * panel(d, normalize(vec3(-.25, .55, 1.)), .9, .5, 1.2);
    c += vec3(.80, .56, 1.) * .7 * panel(d, normalize(vec3(0., 1., -.35)), .9, .35, .5);
    return c;
}
vec3 normal(vec3 p, float e) {
    vec2 h = vec2(e, -e);
    return normalize(h.xyy * map(p + h.xyy).x + h.yyx * map(p + h.yyx).x + h.yxy * map(p + h.yxy).x + h.xxx * map(p + h.xxx).x);
}
float march(vec3 o, vec3 d, float side, out int what) {
    float b = dot(o, d), c = dot(o, o) - 1.56; float q = b * b - c;
    what = 0; if (q < 0.) return -1.;
    float t = max(.0, -b - sqrt(q)), end = -b + sqrt(q);
    for (int i = 0; i < 220 && t < end; i++) {
        vec2 m = map(o + d * t); float s = m.x * side;
        if (s < .0004) { what = int(m.y + .5); return t; }
        t += max(s * .85, .0004);
    }
    return -1.;
}
vec3 ggx(vec3 n, float r) {
    float a = r * r, u = rnd(), v = rnd(), c = sqrt((1. - u) / (1. + (a * a - 1.) * u)), s = sqrt(max(0., 1. - c * c)), f = 6.2831853 * v;
    vec3 t = normalize(abs(n.y) < .99 ? cross(n, vec3(0, 1, 0)) : cross(n, vec3(1, 0, 0)));
    return normalize(t * s * cos(f) + cross(n, t) * s * sin(f) + n * c);
}
void main() {
    seed = uint(gl_FragCoord.x) * 1973u + uint(gl_FragCoord.y) * 9277u + uint(pass_) * 26699u + 1u;
    // stirred well, or neighbours draw alike and weave a pattern into what mirrors
    seed ^= seed >> 16; seed *= 0x7feb352du; seed ^= seed >> 15; seed *= 0x846ca68bu; seed ^= seed >> 16;
    rnd(); rnd();
    vec2 j = vec2(rnd() + rnd() - 1., rnd() + rnd() - 1.) * .75 + .5;
    vec2 uv = (floor(gl_FragCoord.xy) + j) / size * 2. - 1.;
    // The camera stands still and so do the lights; the thing turns.
    vec3 ro = vec3(0., .55, 6.4), f = normalize(-ro), r = normalize(cross(f, vec3(0, 1, 0))), u = cross(r, f);
    vec3 rd = normalize(f * 5.6 + r * uv.x + u * uv.y);
    float a = turn * 6.2831853; mat3 m = mat3(cos(a), 0., -sin(a), 0., 1., 0., sin(a), 0., cos(a));
    mat3 back = transpose(m);
    ro = back * ro; rd = back * rd;
    vec3 sum = vec3(0.), thr = vec3(1.); float alpha = 0., most = 20.;
    for (int b = 0; b < 9; b++) {
        int what; float t = march(ro, rd, 1., what);
        if (t < 0.) { if (b > 0) sum += thr * min(room(m * rd), vec3(most)); break; }
        alpha = 1.;
        vec3 p = ro + rd * t, n = normal(p, .0012);
        float cosi = max(0., dot(-rd, n));
        map(p); vec4 w = at;
        if (what == PORTAL) {
            float glow_ = power;
            // behind glass, so it catches the lamps as well as making its own light
            float fr = .04 + .96 * pow(1. - cosi, 5.);
            // the vortex goes in: its eye lies far behind the glass, its rim just behind it
            map(p + rd * .004); vec3 into = at.xyz - w.xyz; vec2 lean_ = into.xy / max(abs(into.z), .001); float ll = length(lean_); lean_ /= sqrt(2.25 + 1.25 * ll * ll);    // bent as glass bends it
            vec2 q = w.xy; for (int k = 0; k < 16; k++) q = w.xy + lean_ * 16. * pow(1. - clamp(length(q) / 23., 0., 1.), 1.3);
            sum += thr * (1. - fr) * vortex(q, 3.2) * (WHICH == 0 ? 1.85 - .4 * apart() : 1.5 * glow_);
            thr *= fr; most = .15; rd = reflect(rd, n); ro = p + n * .002; continue;
        }
        if (what == SPARK) { sum += thr * (WHICH == 0 ? vec3(1., .10, .66) : ink) * 1.5; break; }
        vec3 base; float rough; vec2 lean = vec2(0.); vec3 light = vec3(0.);
        vec3 u1 = normalize(abs(n.y) < .99 ? cross(n, vec3(0, 1, 0)) : cross(n, vec3(1, 0, 0))), u2 = cross(n, u1);
        if (what == TINT || what == CRACKED || what == GOLD) {
            // the same small squares on everything, a little lighter or darker, so ten things look cut by one hand
            // the way the side looks in the part's own directions, however the part is turned
            vec3 own = ink; float rough_ = gloss; int runs = run_; float reaches = reach_;
            map(p + n * .01); vec3 an = abs(at.xyz - w.xyz); an = max(an.x, max(an.y, an.z)) > .02 ? normalize(an) : abs(n);
            ink = own; gloss = rough_; run_ = runs; reach_ = reaches;
            vec2 ip = floor((an.z > .6 ? w.xy : an.y > .6 ? w.xz : w.yz));
            float blot = hash12(floor(ip / 2.) + w.w * 13.), fleck = hash12(ip + w.w * 7.);
            base = ink * (blot < .35 ? .80 : blot < .8 ? 1. : 1.22) * (fleck > .93 ? 1.35 : fleck < .1 ? .8 : 1.);
            rough = clamp(gloss + .12 * (hash12(ip + 7.) - .5), .08, 1.);
            lean = (vec2(hash12(ip + 17.), hash12(ip + 43.)) - .5) * .06;
            if (what == CRACKED) {
                // one crack from end to end, bent every few pixels, on the sides it runs along
                int side = an.z > .6 ? 2 : an.x > .6 ? 0 : 1;
                if (side != run_) {
                    float along = floor(w[run_]), over = floor(w[3 - side - run_]) + .5, seg = along * .25 + 40.;
                    float mid = (mix(hash12(vec2(floor(seg), w.w)), hash12(vec2(floor(seg) + 1., w.w)), fract(seg)) - .5) * 7.;
                    light = crack(abs(over - mid), .34 + .62 * fract(along * .02 + w.w * .13), .85 * smoothstep(reach_, reach_ - 3., w[run_]), .3 * step(w[run_], reach_));
                }
            }
        } else if (what == OBSIDIAN) {
            // the face, in the block's own directions: along, out, depth
            vec4 a0; vec3 e = vec3(.0, .0, .0); map(p + n * .01); a0 = at;
            vec3 face = normalize(vec3(a0.x - w.x, a0.y - w.y, a0.z - w.z));
            obsidian(w, face, base, rough, lean, light);
        } else {
            vec2 ip = floor((abs(n.z) > .6 ? w.xy : w.zy) / 2.); float h = hash12(ip + 5.);
            base = vec3(.50, .46, .60) * (.94 + .12 * h); rough = .26 + .10 * hash12(ip + 11.);
            lean = (vec2(hash12(ip + 3.), hash12(ip + 23.)) - .5) * .03;
            // the crack that starts in the bow runs on down the shaft
            // As the key turns its light goes on down, and into the teeth once it shows its back.
            float y = -floor(w.y), x = floor(w.x) + .5, seg = y * .25, reach = mix(20., 74., 1. - apart());
            float bend = (mix(hash12(vec2(floor(seg), 3.)), hash12(vec2(floor(seg) + 1., 3.)), fract(seg)) - .5) * 6.;
            float d = abs(x - bend), far = y;
            for (int k = 0; k < 2; k++) {
                float row = k == 0 ? 31. : 45., end = k == 0 ? 14. : 19., sx = x * .25;
                float tooth = abs(y - row - floor((mix(hash12(vec2(floor(sx), 9. + row)), hash12(vec2(floor(sx) + 1., 9. + row)), fract(sx)) - .5) * 3.));
                if (x > bend && x < end && tooth < d) { d = tooth; far = row + x; }
            }
            if (y > 46.) d = 9.;
            if (abs(n.z) > .35 && abs(w.z) > 3.8 && y > -4.) light = crack(d, .34 + .62 * clamp(far / 66., 0., 1.), smoothstep(reach, reach - 7., far) * 1.1, 0.);
        }
        if (dot(light, vec3(1.)) > 1.) { sum += thr * light; break; }
        sum += thr * light;
        n = normalize(n + u1 * lean.x + u2 * lean.y); cosi = max(.001, dot(-rd, n));
        float fr = .05 + .95 * pow(1. - cosi, 5.), pick = max(fr, what == TINT || what == CRACKED ? .2 : .3);
        if (what == GOLD && rnd() < .62) {
            // metal: what it mirrors has its own colour
            most = 3.; thr *= mix(base * 1.25, vec3(1., .9, .75), pow(1. - cosi, 5.)); vec3 h = ggx(n, rough); rd = reflect(rd, h); if (dot(rd, n) < 0.) rd = reflect(rd, n);
        } else if (rnd() < pick) {
            // a flat face that turns past the lamp catches it, and does not flash
            most = what == OBSIDIAN ? 1.3 : 20.; thr *= fr / pick * (what == OBSIDIAN ? vec3(1., .7, 1.6) : vec3(1.)); vec3 h = ggx(n, rough); rd = reflect(rd, h); if (dot(rd, n) < 0.) rd = reflect(rd, n); }
        else { most = 20.; thr *= base * (1. - fr) / (1. - pick); rd = normalize(n + ball() * .999); }
        ro = p + n * .003;
        if (b > 3) { float k = max(thr.x, max(thr.y, thr.z)); if (rnd() > k) break; thr /= k; }
    }
    sum = min(sum, vec3(5.));    // one stray ray must not leave a dot
    col = vec4(sum * alpha, alpha);
}
