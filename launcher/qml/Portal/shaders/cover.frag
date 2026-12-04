#version 440

// Draws an image cropped to cover the item, with rounded corners, an optional
// zoom and a darkening toward the bottom. One draw call, no offscreen pass.

layout(location = 0) in vec2 qt_TexCoord0;
layout(location = 0) out vec4 fragColor;

layout(std140, binding = 0) uniform buf {
    mat4 qt_Matrix;
    float qt_Opacity;
    float zoom;
    float scrim;
    float dim;
    float scrimFrom;
    float scrimTo;
    vec2 size;
    vec2 crop;
    vec4 radii; // top-left, top-right, bottom-right, bottom-left
    vec4 scrimTone;
};

layout(binding = 1) uniform sampler2D source;

float roundedBox(vec2 p, vec2 halfSize, vec4 r)
{
    float rad = p.x < 0.0 ? (p.y < 0.0 ? r.x : r.w) : (p.y < 0.0 ? r.y : r.z);
    vec2 q = abs(p) - halfSize + rad;
    return min(max(q.x, q.y), 0.0) + length(max(q, 0.0)) - rad;
}

void main()
{
    vec2 uv = (qt_TexCoord0 - 0.5) * crop / zoom + 0.5;
    vec4 c = texture(source, uv);

    float shade = scrim * smoothstep(scrimFrom, scrimTo, qt_TexCoord0.y);
    // Toward black by default. A banner gives the colour of the page under it, so the picture ends in the page.
    c.rgb = mix(c.rgb * (1.0 - dim), scrimTone.rgb, shade);

    float d = roundedBox((qt_TexCoord0 - 0.5) * size, size * 0.5, radii);
    float coverage = 1.0 - smoothstep(-0.7, 0.7, d);

    fragColor = c * coverage * qt_Opacity;
}
