#version 440

// A small symmetric pixel pattern drawn from a seed, for things that have no
// icon of their own. Same seed, same glyph, everywhere.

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

void main()
{
    // 5 cells across with a one cell margin, mirrored left to right
    vec2 cell = floor(qt_TexCoord0 * 7.0) - 1.0;
    float col = cell.x > 2.0 ? 4.0 - cell.x : cell.x;
    bool inside = cell.x >= 0.0 && cell.x <= 4.0 && cell.y >= 0.0 && cell.y <= 4.0;
    float on = inside && hash(seed + col * 7.0 + cell.y * 31.0) > 0.46 ? 1.0 : 0.0;

    float hue = hash(seed * 0.37 + 3.0);
    vec3 ink = hsv(hue, 0.55, dark > 0.5 ? 0.92 : 0.62);
    vec3 paper = hsv(hue, dark > 0.5 ? 0.45 : 0.18, dark > 0.5 ? 0.2 : 0.93);
    vec3 color = mix(paper, ink, on);

    vec2 p = (qt_TexCoord0 - 0.5) * size;
    vec2 q = abs(p) - size * 0.5 + radius;
    float d = min(max(q.x, q.y), 0.0) + length(max(q, 0.0)) - radius;
    float coverage = 1.0 - smoothstep(-0.7, 0.7, d);

    fragColor = vec4(color, 1.0) * coverage * qt_Opacity;
}
