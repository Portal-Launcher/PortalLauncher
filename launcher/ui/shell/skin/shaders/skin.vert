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
    mat4 u_light;        // the figure's space as the key light sees it: x and y across its picture, z the height toward it
    mat4 u_lightClip;    // and as clip space, for the pass that draws that picture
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
    vec4 u_floor;        // rgb, and how much floor there is: 0 leaves the shadow alone on nothing
    vec4 u_floorShape;   // how far the floor reaches, the height of the ground, the height of the eye
    vec4 u_shadow;       // rgb, strength
    vec4 u_shadowMap;    // the light's picture: uv per unit, which way v runs, softness per unit of distance, 1 when there is one
    vec4 u_capeRow[9];
    vec4 u_capeSide[9];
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
