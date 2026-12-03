#version 440

// Fine still grain over a flat surface, so the chrome reads as a material and
// not as a fill. Every pixel is nudged a little lighter or darker; nothing
// moves, so it costs nothing at rest.

layout(location = 0) in vec2 qt_TexCoord0;
layout(location = 0) out vec4 fragColor;

layout(std140, binding = 0) uniform buf {
    mat4 qt_Matrix;
    float qt_Opacity;
    float amount;   // the strongest nudge, as alpha
    vec2 size;
};

float hash(vec2 p)
{
    vec3 q = fract(vec3(p.xyx) * 0.1031);
    q += dot(q, q.yzx + 33.33);
    return fract((q.x + q.y) * q.z);
}

void main()
{
    vec2 px = floor(qt_TexCoord0 * size);
    float n = hash(px) - 0.5;
    float a = abs(n) * 2.0 * amount * qt_Opacity;
    // White over the surface to lift a pixel, black to sink it.
    fragColor = n > 0.0 ? vec4(a, a, a, a) : vec4(0.0, 0.0, 0.0, a);
}
