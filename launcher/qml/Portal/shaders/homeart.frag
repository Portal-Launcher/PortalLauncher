#version 440

// Wide cover art for the Home hero. Cropped to fill, panned a little so it can
// follow the cursor, darkened toward the lower left where the name sits, with
// rounded corners. Pixel art stays crisp at any scale and does not shimmer
// while it moves. One draw call, no offscreen pass.

layout(location = 0) in vec2 qt_TexCoord0;
layout(location = 0) out vec4 fragColor;

layout(std140, binding = 0) uniform buf {
    mat4 qt_Matrix;
    float qt_Opacity;
    float zoom;
    float scrim;   // darkening at the bottom edge
    float side;    // extra darkening at the left edge
    vec2 size;
    vec2 crop;
    vec2 offset;   // pan, in texture coordinates
    vec2 texSize;
    vec4 radii;    // top-left, top-right, bottom-right, bottom-left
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
    vec2 uv = (qt_TexCoord0 - 0.5) * crop / zoom + 0.5 + offset;

    // Read each texel at its centre and blend only across the one screen pixel
    // where two texels meet. With a linear sampler this keeps big pixels sharp
    // and lets them slide smoothly instead of snapping.
    vec2 perTexel = max(vec2(1.0), size * zoom / (texSize * crop));
    vec2 texel = uv * texSize;
    vec2 dist = fract(texel) - 0.5;
    vec2 calm = 0.5 - 0.5 / perTexel;
    vec2 blend = (dist - clamp(dist, -calm, calm)) * perTexel + 0.5;
    vec4 c = texture(source, (floor(texel) + blend) / texSize);

    float down = smoothstep(0.15, 1.0, qt_TexCoord0.y);
    float left = 1.0 - smoothstep(0.0, 0.85, qt_TexCoord0.x);
    c.rgb *= (1.0 - scrim * down) * (1.0 - side * left * mix(0.35, 1.0, down));

    float d = roundedBox((qt_TexCoord0 - 0.5) * size, size * 0.5, radii);
    float coverage = 1.0 - smoothstep(-0.7, 0.7, d);

    fragColor = c * coverage * qt_Opacity;
}
