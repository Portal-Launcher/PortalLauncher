#version 440

// The soft shadow of a rounded box: the box's distance field run through a
// Gaussian falloff, so the edge fades the way a blurred box does. One pass.

layout(location = 0) in vec2 qt_TexCoord0;
layout(location = 0) out vec4 fragColor;

layout(std140, binding = 0) uniform buf {
    mat4 qt_Matrix;
    float qt_Opacity;
    float corner;
    float sigma;
    vec2 size;      // of the whole item, margins included
    vec2 halfBox;   // the box that casts the shadow, spread included
    vec4 tone;
};

float roundedBox(vec2 p, vec2 halfSize, float r)
{
    vec2 q = abs(p) - halfSize + r;
    return min(max(q.x, q.y), 0.0) + length(max(q, 0.0)) - r;
}

// Abramowitz and Stegun 7.1.26, close enough for a shadow.
float erfApprox(float x)
{
    float s = sign(x);
    float a = abs(x);
    float t = 1.0 / (1.0 + 0.3275911 * a);
    float y = 1.0 - (((((1.061405429 * t - 1.453152027) * t) + 1.421413741) * t - 0.284496736) * t + 0.254829592) * t * exp(-a * a);
    return s * y;
}

void main()
{
    vec2 p = (qt_TexCoord0 - 0.5) * size;
    float d = roundedBox(p, halfBox, min(corner, min(halfBox.x, halfBox.y)));
    float a = 0.5 - 0.5 * erfApprox(d / (sigma * 1.41421356));
    fragColor = vec4(tone.rgb * tone.a, tone.a) * a * qt_Opacity;
}
