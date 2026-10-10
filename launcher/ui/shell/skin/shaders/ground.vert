#version 440

// The floor under the figure and the shadow on it. Vertices are a unit
// disc, a unit ring wall and a unit quad; the uniforms give them their size.

layout(location = 0) in vec4 a_position;  // xyz, kind in w

layout(location = 0) out vec3 v_place;
layout(location = 1) out float v_kind;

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
    vec4 u_ground;    // radius, thickness, top height, inner radius
};

void main()
{
    vec3 place = vec3(a_position.x * u_ground.x, u_ground.z + a_position.y * u_ground.y, a_position.z * u_ground.x);
    v_place = place;
    v_kind = a_position.w;
    gl_Position = u_projection * (u_view * vec4(place, 1.0));
}
