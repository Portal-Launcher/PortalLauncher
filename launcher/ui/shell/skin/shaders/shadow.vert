#version 440

// The figure as the key light sees it: how high toward the light each point of it
// is, for the ground to compare itself against.

layout(location = 0) in vec3 a_position;
layout(location = 1) in vec3 a_normal;
layout(location = 2) in vec2 a_uv;
layout(location = 3) in vec4 a_rect;
layout(location = 4) in vec3 a_info;

layout(location = 0) out vec2 v_uv;
layout(location = 1) out float v_height;
layout(location = 2) out float v_cape;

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
    vec4 u_sheet[2];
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

void main()
{
    int part = int(a_info.x + 0.5);
    vec4 world = u_part[part] * vec4(a_position, 1.0);
    v_uv = a_uv;
    v_cape = a_info.z;
    v_height = (u_light * world).z;
    gl_Position = u_lightClip * world;
}
