#version 440

// A small thing of pixels drawn from a seed, for what has no icon of its own: the same left
// and right, full in the middle and ragged at its edge, with the light from the upper left.
// Same seed, same glyph, everywhere.

layout(location = 0) in vec2 qt_TexCoord0;
layout(location = 0) out vec4 fragColor;

layout(std140, binding = 0) uniform buf {
    mat4 qt_Matrix;
    float qt_Opacity;
    float seed;
    float radius;
    float dark;
    vec2 size;
};

float hash(float n)
{
    return fract(sin(n * 12.9898 + 78.233) * 43758.5453);
}

vec3 hsv(float h, float s, float v)
{
    vec3 k = abs(fract(h + vec3(0.0, 2.0 / 3.0, 1.0 / 3.0)) * 6.0 - 3.0);
    return v * mix(vec3(1.0), clamp(k - 1.0, 0.0, 1.0), s);
}

const float GRID = 10.0;

// How far a cell is from the middle, in both directions.
vec2 reach(vec2 cell)
{
    return abs(cell - 4.5) - 0.5;
}

bool solid(vec2 cell)
{
    vec2 r = reach(cell);
    if (max(r.x, r.y) > 3.5 || min(r.x, r.y) > 2.5)
        return false;
    float full = 1.18 - 0.2 * r.x - 0.17 * r.y - (r.x + r.y > 4.5 ? 0.12 : 0.0);
    return hash(seed + floor(r.x + 0.5) * 7.0 + cell.y * 31.0) < full;
}

void main()
{
    // Cells of whole pixels, what is left over goes around them.
    float side = max(1.0, floor(min(size.x, size.y) / GRID));
    vec2 cell = floor((qt_TexCoord0 - 0.5) * size / side + GRID * 0.5);

    float hue = hash(seed * 0.37 + 3.0);
    vec3 color = dark > 0.5 ? hsv(hue + 0.03, 0.5, 0.19) : hsv(hue + 0.03, 0.16, 0.94);
    if (solid(cell)) {
        vec2 r = floor(reach(cell) + 0.5);
        bool lit = !solid(cell - vec2(0.0, 1.0)) || !solid(cell - vec2(1.0, 0.0));
        bool shade = !solid(cell + vec2(0.0, 1.0)) || !solid(cell + vec2(1.0, 0.0));
        float tone = lit == shade ? 2.0 : lit ? 3.0 : 1.0;
        // Something in the middle: an eye, a gem, a hole.
        if (!lit && !shade) {
            if (hash(seed * 1.7 + r.x * 13.0 + cell.y * 5.0) > 0.72)
                tone = 4.0;
            else if (hash(seed * 2.3 + r.x * 11.0 + cell.y * 3.0) > 0.8)
                tone = 0.0;
        }
        // The shade leans one way around the circle of colours and the light the other.
        vec3 ink = tone < 0.5   ? (dark > 0.5 ? vec3(0.05, 0.72, 0.42) : vec3(0.05, 0.75, 0.4))
                   : tone < 1.5 ? (dark > 0.5 ? vec3(0.03, 0.66, 0.6) : vec3(0.03, 0.7, 0.52))
                   : tone < 2.5 ? (dark > 0.5 ? vec3(0.0, 0.58, 0.8) : vec3(0.0, 0.62, 0.7))
                   : tone < 3.5 ? (dark > 0.5 ? vec3(-0.03, 0.42, 0.95) : vec3(-0.03, 0.5, 0.85))
                                : (dark > 0.5 ? vec3(-0.05, 0.2, 1.0) : vec3(-0.05, 0.3, 0.97));
        color = hsv(hue + ink.x, ink.y, ink.z);
    }

    vec2 p = (qt_TexCoord0 - 0.5) * size;
    vec2 q = abs(p) - size * 0.5 + radius;
    float d = min(max(q.x, q.y), 0.0) + length(max(q, 0.0)) - radius;
    float coverage = 1.0 - smoothstep(-0.7, 0.7, d);

    fragColor = vec4(color, 1.0) * coverage * qt_Opacity;
}
