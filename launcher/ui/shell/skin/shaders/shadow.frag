#version 440

// Writes how high toward the light the nearest surface is. A cape or a pair of
// wings with holes in its pixels lets the light through them.

layout(location = 0) in vec2 v_uv;
layout(location = 1) in float v_height;
layout(location = 2) in float v_cape;

layout(location = 0) out vec4 fragColor;

layout(std140, binding = 0) uniform buf {
    mat4 u_projection;
    mat4 u_view;
    mat4 u_part[9];
    mat4 u_partInv[6];
    mat4 u_light;
    mat4 u_lightClip;
    vec4 u_boxLo[6];
    vec4 u_boxHi[6];
    vec4 u_key;
    vec4 u_fill;
    vec4 u_back;
    vec4 u_ambient;
    vec4 u_rim;
    vec4 u_keyWorld;
    vec4 u_sheet[2];     // real texture size, layout size
    vec4 u_fade;
    vec4 u_glow;
    vec4 u_cursor[2];
    vec4 u_highlight;
    vec4 u_floor;
    vec4 u_floorShape;
    vec4 u_shadow;
    vec4 u_shadowMap;
    vec4 u_capeRow[9];
    vec4 u_capeSide[9];
};

layout(binding = 2) uniform sampler2D u_to;

void main()
{
    vec2 texel = (floor(v_uv * u_sheet[1].xy / u_sheet[1].zw) + 0.5) / u_sheet[1].xy;
    float a = texture(u_to, texel).a;
    if (v_cape > 0.5 && a < 0.5)
        discard;
    // Kept between 0 and 1 so a cleared picture, all 0, is lower than anything the figure has.
    fragColor = vec4((v_height + 100.0) / 200.0, 0.0, 0.0, 1.0);
}
