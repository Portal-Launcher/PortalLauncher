#version 440

// The ground the figure stands on, and its shadow.
//
// The floor is lit by the figure's own key light and fades into the dark of the
// stage the further it is from the figure, so there is no edge to it. The shadow
// is the figure's real one: the key light's picture of the figure, cape and wings
// and all, read back here. It is sharp where something nearly touches the ground
// and spreads the higher above it the thing that casts it is, the way a soft light
// does it.

layout(location = 0) in vec3 v_place;

layout(location = 0) out vec4 fragColor;

layout(std140, binding = 0) uniform buf {
    mat4 u_projection;
    mat4 u_view;
    mat4 u_part[9];
    mat4 u_partInv[6];
    mat4 u_light;        // the figure's space as the key light sees it: x and y across its picture, z the height toward it
    mat4 u_lightClip;
    vec4 u_boxLo[6];     // a body part's box in its own space; w is 1 while the part is shown
    vec4 u_boxHi[6];
    vec4 u_key;
    vec4 u_fill;
    vec4 u_back;
    vec4 u_ambient;
    vec4 u_rim;
    vec4 u_keyWorld;     // toward the key light, in the figure's space; w is how dark its shadows are
    vec4 u_sheet[2];
    vec4 u_fade;
    vec4 u_glow;
    vec4 u_cursor[2];
    vec4 u_highlight;
    vec4 u_floor;        // rgb, and how much floor there is: 0 leaves the shadow alone on nothing
    vec4 u_floorShape;   // how far the floor reaches, the height of the ground, the height of the eye, one texel of the light's picture in uv
    vec4 u_shadow;       // rgb, strength
    vec4 u_shadowMap;    // uv per unit, which way v runs, softness per unit of distance, 1 when there is a picture
    vec4 u_capeRow[9];
    vec4 u_capeSide[9];
};

layout(binding = 1) uniform sampler2D u_map;

const float Bias = 0.14;

// Points spread evenly over a disc, turned a different way at each pixel so a wide soft edge comes out as a fine
// grain instead of steps. The turn belongs to the pixel, so nothing about it moves while the figure stands still.
vec2 spread(int i, int n, float turn)
{
    float r = sqrt((float(i) + 0.5) / float(n));
    float a = float(i) * 2.3999632 + turn;
    return r * vec2(cos(a), sin(a));
}

// How much of the key light the figure keeps off this point of the ground, 0 to 1. Every pixel takes the
// same samples whatever it finds, so nothing here branches around a texture read.
float blocked(vec3 p)
{
    vec4 seen = u_light * vec4(p, 1.0);
    vec2 uv = vec2(seen.x * 0.5 + 0.5, 0.5 - 0.5 * seen.y * u_shadowMap.y);
    float inside = step(0.0, uv.x) * step(0.0, uv.y) * step(uv.x, 1.0) * step(uv.y, 1.0);
    float here = seen.z;
    float turn = 6.2831853 * fract(52.9829189 * fract(dot(gl_FragCoord.xy, vec2(0.06711056, 0.00583715))));

    // How far above the ground whatever blocks the light is: that sets how soft the edge is.
    float search = 5.0 * u_shadowMap.x;
    float sum = 0.0;
    float found = 0.0;
    for (int i = 0; i < 8; i++) {
        float h = texture(u_map, uv + spread(i, 8, turn) * search).r * 200.0 - 100.0;
        float hit = step(here + Bias, h);
        sum += h * hit;
        found += hit;
    }
    float above = sum / max(found, 1.0) - here;
    float blur = max(above * u_shadowMap.z * u_shadowMap.x, 1.5 * u_floorShape.w);

    float hit = 0.0;
    for (int i = 0; i < 16; i++) {
        float h = texture(u_map, uv + spread(i, 16, turn) * blur).r * 200.0 - 100.0;
        hit += step(here + Bias, h);
    }
    return inside * step(0.5, found) * hit / 16.0;
}
void main()
{
    // Seen from under the ground there is nothing to see.
    if (u_floorShape.z < u_floorShape.y + 0.05)
        discard;

    vec3 p = v_place;
    float reach = u_floorShape.x;
    float r = length(p.xz);

    // Where a foot or a knee nearly touches the ground, the ground under it goes dark.
    float close = 0.0;
    for (int j = 0; j < 6; j++) {
        if (u_boxLo[j].w < 0.5)
            continue;
        vec3 q = (u_partInv[j] * vec4(p, 1.0)).xyz;
        float d = length(clamp(q, u_boxLo[j].xyz, u_boxHi[j].xyz) - q);
        close = max(close, 1.0 - smoothstep(0.05, 2.0, d));
    }

    float shade = u_shadowMap.w > 0.5 ? blocked(p) : 0.0;
    shade = max(shade, close * 0.55);
    // On a floor the shadow runs out where the floor does. With no floor under it, on a card or beside the editor, it
    // stays close to the feet and is gone well before the edge of the picture.
    float fade = u_floor.a > 0.0 ? 1.0 - smoothstep(reach * 0.6, reach, r) : 1.0 - smoothstep(reach * 0.25, reach * 0.6, r);
    float s = shade * u_shadow.a * fade;

    // The floor: its tone lit by the key and the light all round, falling away into the stage's dark.
    float key = max(u_keyWorld.y, 0.0) * u_key.w;
    float light = (u_ambient.r + key) / (0.57 + 0.42);
    vec3 floorTone = u_floor.rgb * light;
    float there = u_floor.a * (1.0 - smoothstep(reach * 0.3, reach, r));
    // A hair of noise so the long fall into the dark does not band.
    float grain = fract(52.9829189 * fract(dot(gl_FragCoord.xy, vec2(0.06711056, 0.00583715)))) - 0.5;
    there = clamp(there + grain / 255.0, 0.0, 1.0);

    // The shadow laid over the floor, each with its own coverage.
    vec3 color = u_shadow.rgb * s + floorTone * there * (1.0 - s);
    float alpha = s + there * (1.0 - s);
    fragColor = vec4(color, alpha);
}
