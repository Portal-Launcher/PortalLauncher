#version 440

// Flat colors for the floor, plus the contact shadow. The shadow is worked out
// from the body itself: every point of the floor asks how near each body part
// is, so it follows a lifted foot, a crouch or a figure in flight without being told.

layout(location = 0) in vec3 v_place;
layout(location = 1) in float v_kind;

layout(location = 0) out vec4 fragColor;

layout(std140, binding = 0) uniform buf {
    mat4 u_projection;
    mat4 u_view;
    mat4 u_part[9];
    mat4 u_partInv[6];
    vec4 u_boxLo[6];
    vec4 u_boxHi[6];
    vec4 u_key;
    vec4 u_fill;
    vec4 u_back;
    vec4 u_ambient;
    vec4 u_rim;
    vec4 u_keyWorld;
    vec4 u_sheet[2];
    vec4 u_fade;
    vec4 u_glow;
    vec4 u_cursor[2];
    vec4 u_highlight;
    vec4 u_floorTop;
    vec4 u_floorStep;
    vec4 u_floorSide;
    vec4 u_floorLine;
    vec4 u_shadow;    // rgb, strength in a
    vec4 u_ground;    // radius, thickness, top height, inner radius
};

void main()
{
    // Light falls from a little toward the key, so the shadow leans away from it.
    vec3 p = v_place;
    float close = 0.0;
    float wide = 0.0;
    for (int j = 0; j < 6; j++) {
        if (u_boxLo[j].w < 0.5)
            continue;
        vec3 q = (u_partInv[j] * vec4(p, 1.0)).xyz;
        float d = length(clamp(q, u_boxLo[j].xyz, u_boxHi[j].xyz) - q);
        close = max(close, 1.0 - smoothstep(0.2, 3.4, d));
        wide += 1.0 - smoothstep(1.5, 15.0, d);
    }
    float shade = clamp(0.62 * close + 0.13 * wide, 0.0, 0.9) * u_shadow.a;

    if (v_kind > 1.5) {
        // No floor: only the shadow, on nothing.
        fragColor = vec4(u_shadow.rgb * shade, shade);
        return;
    }
    if (v_kind > 0.5) {
        fragColor = vec4(u_floorSide.rgb, 1.0) * u_floorSide.a;
        return;
    }

    float r = length(p.xz);
    float w = max(fwidth(r), 0.0001);
    float ring = 1.0 - smoothstep(0.5, 1.5, abs(r - u_ground.w) / w);
    float outer = smoothstep(-0.5, 0.5, (r - u_ground.w) / w);
    vec3 top = mix(u_floorTop.rgb, u_floorStep.rgb, outer * u_floorStep.a);
    top = mix(top, u_floorLine.rgb, ring * u_floorLine.a);
    top = mix(top, u_shadow.rgb, shade);
    fragColor = vec4(top, 1.0) * u_floorTop.a;
}
