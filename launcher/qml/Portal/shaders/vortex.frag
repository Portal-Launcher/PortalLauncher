#version 440

// The portal from the logo, alive: an obsidian hexagon around a slow violet
// vortex, with sparks being pulled in. Everything is worked out on a coarse
// grid of art pixels, so it reads as pixel art rather than a smooth gradient.
// One pass, no textures.

layout(location = 0) in vec2 qt_TexCoord0;
layout(location = 0) out vec4 fragColor;

layout(std140, binding = 0) uniform buf {
    mat4 qt_Matrix;
    float qt_Opacity;
    float time;      // seconds; held still under reduced motion
    float cell;      // screen pixels per art pixel
    float zoom;      // multiplies cell while the portal opens
    float open;      // radius of the opening in art pixels, 0 is closed
    float veil;      // how much violet is left inside the opening
    float cover;     // 1 paints the backdrop outside the frame, hiding what is under the item
    float glow;      // 1 on a dark backdrop: dithered halo around the frame, sparks that heat up
    float rush;      // extra turn added while the portal opens
    vec2 size;       // item size in screen pixels
    vec2 center;     // portal center in screen pixels
    vec2 pointer;    // cursor offset from the center, about -1..1
    vec4 backdrop;
    vec4 sparkColor;
    vec4 keepA;      // rectangles (x, y, width, height in item pixels) that sparks stay out of:
    vec4 keepB;      // text and controls drawn over the portal
    vec4 keepC;
    vec4 keepD;
};

const float A_OUT = 30.0;   // apothem of the frame's outer edge, in art pixels
const float A_IN = 23.0;    // apothem of the opening the vortex shows through
const float TAU = 6.2831853;

float hash12(vec2 p)
{
    vec3 p3 = fract(vec3(p.xyx) * 0.1031);
    p3 += dot(p3, p3.yzx + 33.33);
    return fract((p3.x + p3.y) * p3.z);
}

// 4x4 ordered dither threshold, 0..1. This is what turns a ramp into
// hand-placed looking steps instead of a gradient.
float bayer2(vec2 a)
{
    a = floor(a);
    return fract(a.x * 0.5 + a.y * a.y * 0.75);
}

float bayer4(vec2 a)
{
    return bayer2(a * 0.5) * 0.25 + bayer2(a);
}

vec3 ramp(float i)
{
    if (i < 0.5) return vec3(0.039, 0.016, 0.086);
    if (i < 1.5) return vec3(0.098, 0.035, 0.220);
    if (i < 2.5) return vec3(0.196, 0.075, 0.431);
    if (i < 3.5) return vec3(0.357, 0.141, 0.741);
    if (i < 4.5) return vec3(0.588, 0.290, 0.961);
    if (i < 5.5) return vec3(0.839, 0.455, 1.000);
    if (i < 6.5) return vec3(1.000, 0.640, 0.950);
    return vec3(1.000, 0.930, 1.000);
}

vec3 vortex(vec2 q, vec2 ip, float hx, float t)
{
    // the eye leans a little toward the cursor
    vec2 v = q - pointer * 2.6;
    float rv = length(v) / A_IN;
    float turn = atan(v.y, v.x) / TAU;
    float lr = log(rv + 0.035);

    float s1 = turn * 3.0 - lr * 1.25 + t * 0.10;
    float s2 = turn * 2.0 + lr * 0.70 - t * 0.045;
    float arm1 = abs(fract(s1) - 0.5) * 2.0;
    float arm2 = abs(fract(s2) - 0.5) * 2.0;

    float core = 1.0 - smoothstep(0.0, 1.0, rv);
    float b = core * 0.66 + arm1 * (0.16 + 0.26 * rv) + arm2 * 0.09;
    // the frame throws a shadow on the rim, which gives the opening depth
    b *= mix(0.5, 1.0, smoothstep(0.0, 7.0, A_IN - hx));

    float idx = clamp(floor(b * 7.2 + bayer4(ip) * 0.95 - 0.1), 0.0, 6.0);
    if (rv < 0.075)
        idx = 7.0;
    return ramp(idx);
}

vec3 frame(vec2 q, vec2 ip, float hx, float ang, float r, float t)
{
    float side = floor(ang / 1.0471976 + 0.5);
    float sa = side * 1.0471976;
    vec2 n = vec2(cos(sa), sin(sa));
    float lit = dot(n, vec2(-0.447, -0.894)) * 0.5 + 0.5;   // light from the upper left
    float along = dot(q, vec2(-n.y, n.x));
    float depth = hx - A_IN;

    // blotchy obsidian: dark patches, a few bright violet flecks
    float blot = hash12(floor(ip / 3.0) + side * 13.0);
    float fleck = hash12(ip + 91.0);
    float tone = blot < 0.4 ? 0.0 : blot < 0.82 ? 1.0 : 2.0;
    if (fleck > 0.9)
        tone += 2.0;
    else if (fleck < 0.16)
        tone -= 1.0;
    tone = clamp(tone + floor(lit * 2.99) - 1.0, 0.0, 4.0);
    vec3 c = tone < 0.5 ? vec3(0.031, 0.020, 0.059)
           : tone < 1.5 ? vec3(0.067, 0.043, 0.125)
           : tone < 2.5 ? vec3(0.110, 0.071, 0.220)
           : tone < 3.5 ? vec3(0.176, 0.106, 0.384)
                        : vec3(0.310, 0.176, 0.680);

    // seams between the blocks: at each corner and halfway along each side
    float reach = hx * 0.57735;
    if (abs(along) < 0.55 || reach - abs(along) < 0.75)
        c = vec3(0.020, 0.012, 0.039);

    // one lit pixel on the outer edge of the faces the light hits,
    // one shaded pixel where the frame meets the opening
    if (depth > A_OUT - A_IN - 1.0 && lit > 0.6)
        c = mix(c, vec3(0.44, 0.30, 0.88), 0.6);
    if (depth < 1.0)
        c *= 0.5;

    // cracks: five jagged lines from the opening to the edge, with light
    // travelling outward along them
    float nearest = 9.0;
    float which = 0.0;
    for (int k = 0; k < 5; k++) {
        float fk = float(k);
        float base = fk * 1.2566371 + 0.42;
        float seg = depth * 0.5;
        float j0 = hash12(vec2(floor(seg), fk * 7.0 + 3.0));
        float j1 = hash12(vec2(floor(seg) + 1.0, fk * 7.0 + 3.0));
        float jig = (mix(j0, j1, fract(seg)) - 0.5) * 5.0;
        float da = mod(ang - base + 3.1415927, TAU) - 3.1415927;
        float d = abs(da * r - jig);
        if (d < nearest) {
            nearest = d;
            which = fk;
        }
    }
    if (nearest < 1.7) {
        float pulse = fract(depth * 0.09 - t * 0.22 + which * 0.31);
        vec3 hot = pulse < 0.34 ? vec3(1.0, 0.82, 1.0) : pulse < 0.67 ? vec3(1.0, 0.36, 0.86) : vec3(0.72, 0.28, 0.96);
        c = nearest < 0.8 ? hot : mix(c, vec3(0.46, 0.16, 0.80), 0.5);
    }
    return c;
}

// Distance in pixels from p to a rectangle; far away when the rectangle is empty.
float outside(vec2 p, vec4 r)
{
    if (r.z <= 0.0)
        return 1.0e4;
    vec2 d = max(r.xy - p, p - (r.xy + r.zw));
    return length(max(d, 0.0));
}

// One art pixel per spark. Each lane splits the circle into slots; a slot
// owns one spark that falls from far out to the eye, curling as it nears.
vec4 sparks(vec2 ip, float r, float ang, float t)
{
    vec4 acc = vec4(0.0);
    if (r < 6.0 || r > 150.0)
        return acc;
    for (int lane = 0; lane < 3; lane++) {
        float fl = float(lane);
        float count = 22.0 + fl * 7.0;
        float drift = t * (0.010 + 0.005 * fl);
        float turn = fract(ang / TAU + drift + 0.35 * exp(-r * 0.03));
        float slot = floor(turn * count);
        vec2 key = vec2(slot, fl * 17.0 + 5.0);
        float h1 = hash12(key);
        float h2 = hash12(key + 31.7);
        float h3 = hash12(key + 71.3);
        float u = fract(h1 + t * (0.022 + 0.030 * h2));
        float life = smoothstep(0.0, 0.08, u) * (1.0 - smoothstep(0.90, 1.0, u));
        float blink = fract(h3 * 9.0 + t * (0.5 + h2)) < 0.22 ? 0.45 : 1.0;
        float angle0 = (slot + 0.5 + (h3 - 0.5) * 0.5) / count - drift;

        for (int tail = 0; tail < 2; tail++) {
            float ut = u - float(tail) * 0.012;
            float rs = mix(135.0, 7.0, ut * ut);
            float as = (angle0 - 0.35 * exp(-rs * 0.03)) * TAU;
            vec2 sp = floor(rs * vec2(cos(as), sin(as)));
            if (sp == ip) {
                float a = life * blink * (0.4 + 0.6 * u) * (tail == 0 ? 1.0 : 0.4);
                // on a dark backdrop sparks heat up toward white as they near the eye
                vec3 c = mix(sparkColor.rgb, vec3(1.0, 0.80, 0.98), u * u * glow);
                acc = max(acc, vec4(c * a, a));
            }
        }
    }
    return acc;
}

void main()
{
    float px = cell * zoom;
    vec2 ip = floor((qt_TexCoord0 * size - center) / px);
    vec2 q = ip + 0.5;

    float r = length(q);
    float ang = atan(q.y, q.x);
    vec2 a = abs(q);
    float hx = max(a.x, a.x * 0.5 + a.y * 0.8660254);   // hexagon metric, pointy top

    // animation runs on twelves, like a sprite sheet, so pixels change together
    float t = floor(time * 12.0) / 12.0 + rush;

    vec4 col = vec4(0.0);
    bool onFrame = false;
    if (hx <= A_IN) {
        col = vec4(vortex(q, ip, hx, t), 1.0);
    } else if (hx <= A_OUT) {
        col = vec4(frame(q, ip, hx, ang, r, t), 1.0);
        onFrame = true;
    } else if (hx <= A_OUT + 1.0) {
        col = vec4(0.016, 0.010, 0.031, 1.0);
        onFrame = true;
    } else {
        col = vec4(backdrop.rgb, 1.0) * cover;
        float g = 1.0 - (hx - A_OUT - 1.0) / 15.0;
        if (glow > 0.0 && g > 0.0 && bayer4(ip) < g * g * 0.85) {
            float ga = glow * (0.10 + 0.22 * g);
            col = col * (1.0 - ga) + vec4(0.40, 0.14, 0.78, 1.0) * ga;
        }
    }

    if (!onFrame) {
        vec4 s = sparks(ip, r, ang, time + rush * 6.0);
        if (s.a > 0.0) {
            vec2 px = qt_TexCoord0 * size;
            float gap = min(min(outside(px, keepA), outside(px, keepB)), min(outside(px, keepC), outside(px, keepD)));
            s *= smoothstep(4.0, 30.0, gap);
        }
        col = col * (1.0 - s.a) + s;
    }

    if (open > 0.0) {
        // a ragged, blocky lip that eats outward from the eye
        float ragged = r + (bayer4(ip) - 0.5) * 2.0 + (hash12(floor(ip * 0.5)) - 0.5) * 3.0;
        if (ragged < open) {
            float va = veil * 0.45;
            col = vec4(vec3(0.33, 0.12, 0.72) * va, va);
        } else if (ragged < open + 1.5) {
            col = vec4(1.0, 0.93, 1.0, 1.0);
        } else if (ragged < open + 3.5) {
            col = mix(col, vec4(0.90, 0.40, 1.0, 1.0), 0.75);
        }
    }

    fragColor = col * qt_Opacity;
}
