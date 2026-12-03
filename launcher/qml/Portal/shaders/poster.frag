#version 440

// The land an instance with no picture gets: three ridges of square blocks, the
// nearest with a lit top row. Every instance has its own, worked out from a
// number the way a world comes from a seed. It is drawn in two parts so that
// type can stand between them: the far ridge goes behind the game version, the
// two near ones in front of it. The sky is left clear in both.
//
// Flat tones only: each ridge is one step of the ink over the ground.

layout(location = 0) in vec2 qt_TexCoord0;
layout(location = 0) out vec4 fragColor;

layout(std140, binding = 0) uniform buf {
    mat4 qt_Matrix;
    float qt_Opacity;
    float seed;
    float block;    // side of one block, in pixels
    float drift;    // pixels the nearest ridge has slid; the far ones follow less
    float horizon;  // how high the land reaches, as a share of the height
    float strength; // 1 for a cover that stands alone, less where text is set on the land
    float part;     // 0 draws the far ridge, 1 the two near ones
    vec2 size;
    vec4 radii;     // top-left, top-right, bottom-right, bottom-left
    vec4 ground;
    vec4 ink;
};

float roundedBox(vec2 p, vec2 halfSize, vec4 r)
{
    float rad = p.x < 0.0 ? (p.y < 0.0 ? r.x : r.w) : (p.y < 0.0 ? r.y : r.z);
    vec2 q = abs(p) - halfSize + rad;
    return min(max(q.x, q.y), 0.0) + length(max(q, 0.0)) - rad;
}

float hash(float n)
{
    return fract(sin(n * 127.1 + seed * 311.7) * 43758.5453123);
}

// Smooth hills along one axis, 0 to 1.
float hills(float x)
{
    float i = floor(x);
    float f = fract(x);
    f = f * f * (3.0 - 2.0 * f);
    return mix(hash(i), hash(i + 1.0), f);
}

// The height of a ridge at a column, in whole blocks.
float ridge(float column, float layer, float base, float swing)
{
    float wide = hills(column * 0.045 + layer * 37.0);
    float fine = hills(column * 0.17 + layer * 91.0);
    return floor(base + swing * (wide * 0.72 + fine * 0.28));
}

void main()
{
    vec2 px = qt_TexCoord0 * size;
    float rows = size.y / block;
    float row = floor((size.y - px.y) / block);
    float top = rows * horizon;

    vec3 colour = vec3(0.0);
    float alpha = 0.0;

    if (part < 0.5) {
        float far = ridge(floor((px.x + drift * 0.25) / block), 1.0, top * 0.56, top * 0.44);
        if (row < far) {
            colour = mix(ground.rgb, ink.rgb, 0.12 * strength);
            alpha = 1.0;
        }
    } else {
        float mid = ridge(floor((px.x + drift * 0.55) / block), 2.0, top * 0.3, top * 0.42);
        if (row < mid) {
            colour = mix(ground.rgb, ink.rgb, 0.2 * strength);
            alpha = 1.0;
        }
        float near = ridge(floor((px.x + drift) / block), 3.0, top * 0.1, top * 0.34);
        if (row < near) {
            colour = mix(ground.rgb, ink.rgb, (row == near - 1.0 ? 0.62 : 0.3) * strength);
            alpha = 1.0;
        }
    }

    float d = roundedBox((qt_TexCoord0 - 0.5) * size, size * 0.5, radii);
    float coverage = 1.0 - smoothstep(-0.7, 0.7, d);

    fragColor = vec4(colour, 1.0) * alpha * coverage * qt_Opacity;
}
