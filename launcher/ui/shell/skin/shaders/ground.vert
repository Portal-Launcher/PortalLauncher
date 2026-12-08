#version 440

// The ground under the figure. One square, as wide as the floor reaches.

layout(location = 0) in vec4 a_position;  // xyz, w unused

layout(location = 0) out vec3 v_place;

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
    vec4 u_floorShape;   // how far the floor reaches, the height of the ground, the height of the eye
    vec4 u_shadow;
    vec4 u_shadowMap;
    vec4 u_capeRow[9];
    vec4 u_capeSide[9];
};

void main()
{
    vec3 place = vec3(a_position.x * u_floorShape.x, u_floorShape.y, a_position.z * u_floorShape.x);
    v_place = place;
    gl_Position = u_projection * (u_view * vec4(place, 1.0));
}
