#version 440

// The player model. Each vertex names the body part it belongs to and is
// placed by that part's matrix, so posing costs one uniform upload.

layout(location = 0) in vec3 a_position;
layout(location = 1) in vec3 a_normal;
layout(location = 2) in vec2 a_uv;
layout(location = 3) in vec4 a_rect;
layout(location = 4) in vec3 a_info;

layout(location = 0) out vec2 v_uv;
layout(location = 1) out vec3 v_normal;  // in the figure's space
layout(location = 2) out vec3 v_world;
layout(location = 3) out vec4 v_rect;
layout(location = 4) out vec3 v_info;
layout(location = 5) out vec3 v_cell;    // a point just under the surface, in the part's own space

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
    vec4 u_shadow;
    vec4 u_ground;
};

void main()
{
    int part = int(a_info.x + 0.5);
    vec4 world = u_part[part] * vec4(a_position, 1.0);

    v_uv = a_uv;
    v_normal = (u_part[part] * vec4(a_normal, 0.0)).xyz;
    v_world = world.xyz;
    v_rect = a_rect;
    v_info = a_info;
    v_cell = a_position - a_normal * 0.5;
    gl_Position = u_projection * (u_view * world);
}
