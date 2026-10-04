#version 440

// Flat colors for the pedestal, plus the contact shadow: a wide soft pool
// and a tighter, darker patch under each foot that fades as the foot lifts.

layout(location = 0) in vec3 v_place;
layout(location = 1) in float v_kind;

layout(location = 0) out vec4 fragColor;

layout(std140, binding = 0) uniform buf {
    mat4 u_projection;
    mat4 u_view;
    mat4 u_part[9];
    vec4 u_key;
    vec4 u_fill;
    vec4 u_ambient;
    vec4 u_rim;
    vec4 u_sheet[2];
    vec4 u_fade;
    vec4 u_cursor[2];
    vec4 u_highlight;
    vec4 u_floorTop;
    vec4 u_floorSide;
    vec4 u_floorLine;
    vec4 u_shadow;    // rgb, strength in a
    vec4 u_feet;      // right x, right z, left x, left z
    vec4 u_planted;   // right, left
    vec4 u_ground;    // radius, thickness, top height
};

float pool(vec2 p, vec2 centre, vec2 reach)
{
    vec2 q = (p - centre) / reach;
    return exp(-dot(q, q));
}

void main()
{
    vec2 p = v_place.xz;
    vec2 middle = (u_feet.xy + u_feet.zw) * 0.5;
    float shade = 0.34 * pool(p, middle, vec2(7.5, 5.0));
    shade += 0.5 * u_planted.x * pool(p, u_feet.xy, vec2(2.6, 2.9));
    shade += 0.5 * u_planted.y * pool(p, u_feet.zw, vec2(2.6, 2.9));
    shade = clamp(shade, 0.0, 1.0) * u_shadow.a;

    if (v_kind > 1.5) {
        // No pedestal: only the shadow, on nothing.
        fragColor = vec4(u_shadow.rgb * shade, shade);
        return;
    }
    if (v_kind > 0.5) {
        fragColor = vec4(u_floorSide.rgb, 1.0) * u_floorSide.a;
        return;
    }

    float r = length(p);
    float w = max(fwidth(r), 0.0001);
    float ring = 1.0 - smoothstep(0.5, 1.5, abs(r - (u_ground.x - 1.7)) / w);
    vec3 top = mix(u_floorTop.rgb, u_floorLine.rgb, ring * u_floorLine.a);
    top = mix(top, u_shadow.rgb, shade);
    fragColor = vec4(top, 1.0) * u_floorTop.a;
}
