#version 440

// Texels stay square and hard, but their edges are resolved over one screen
// pixel instead of snapping, so nothing crawls while the model turns.
//
// Light is a studio set fixed to the camera: a key from the upper left that
// casts real shadows from one body part onto another, a weak fill, a rim from
// behind, and shade wherever two parts meet or the outer layer covers the body.

layout(location = 0) in vec2 v_uv;
layout(location = 1) in vec3 v_normal;
layout(location = 2) in vec3 v_world;
layout(location = 3) in vec4 v_rect;
layout(location = 4) in vec3 v_info;   // part, kind (0 body, 1 outer layer top, 2 outer layer wall, 3 cloth, 4 the inside of a cape), sheet
layout(location = 5) in vec3 v_cell;

layout(location = 0) out vec4 fragColor;

layout(std140, binding = 0) uniform buf {
    mat4 u_projection;
    mat4 u_view;
    mat4 u_part[9];
    mat4 u_partInv[6];
    mat4 u_light;
    mat4 u_lightClip;
    vec4 u_boxLo[6];    // a body part's box in its own space; w is 1 while the part is shown
    vec4 u_boxHi[6];     // w is the height of the part's joint when standing
    vec4 u_key;          // direction toward the light in eye space, strength in w
    vec4 u_fill;
    vec4 u_back;
    vec4 u_ambient;      // rgb from above, w is how much of it comes from below
    vec4 u_rim;          // rgb, strength
    vec4 u_keyWorld;     // toward the key light in the figure's space, w is how dark its shadows are
    vec4 u_sheet[2];     // real texture size, layout size
    vec4 u_fade;         // skin arriving 0..1, cape cross-fade, grid strength, role in a change of skin
    vec4 u_glow;         // the edge of a change of skin: rgb, strength
    vec4 u_cursor[2];    // brush outline rects in texels: x0, y0, x1, y1
    vec4 u_highlight;
    vec4 u_floor;
    vec4 u_floorShape;
    vec4 u_shadow;
    vec4 u_shadowMap;
    vec4 u_capeRow[9];    // the middle of each row of the cape down from the top; w is 1 while a cape is worn
    vec4 u_capeSide[9];   // and half of each row, from its middle to its +x end
};

layout(binding = 1) uniform sampler2D u_from;
layout(binding = 2) uniform sampler2D u_to;
layout(binding = 3) uniform sampler2D u_shade;

float inside(vec4 rect, vec2 p)
{
    vec2 s = step(rect.xy, p) * step(p, rect.zw);
    return s.x * s.y;
}

float hash(vec3 p)
{
    p = fract(p * 0.3183099 + vec3(0.71, 0.113, 0.419));
    p *= 17.0;
    return fract(p.x * p.y * p.z * (p.x + p.y + p.z));
}

void main()
{
    int part = int(v_info.x + 0.5);
    float kind = v_info.y;
    bool cape = v_info.z > 0.5;

    // A new skin arrives from the feet up, a texel at a time. The one it replaces
    // is drawn with the same rule turned around, so every texel belongs to exactly one of them.
    float glow = 0.0;
    if (u_fade.w != 0.0 && !cape) {
        float joint = part < 6 ? u_boxHi[part].w : 24.0;
        vec3 cell = floor(v_cell);
        float order = (joint + cell.y + 0.5) / 34.0 + (hash(cell + vec3(float(part) * 7.0)) - 0.5) * 0.24;
        float front = u_fade.x * 1.34 - 0.17;
        bool arrived = order < front;
        if (arrived != (u_fade.w > 0.0))
            discard;
        if (arrived)
            glow = 1.0 - smoothstep(0.0, 0.085, front - order);
    }

    vec4 sheet = cape ? u_sheet[1] : u_sheet[0];
    vec2 scale = sheet.xy / sheet.zw;

    // Distance to the nearest texel edge, in texels and in screen pixels.
    vec2 uv = v_uv * scale;
    vec2 grow = max(fwidth(uv), vec2(0.00001));
    vec2 edge = floor(uv + 0.5);
    vec2 away = uv - edge;
    vec2 snapped = edge + clamp(away / grow, -0.5, 0.5);
    snapped = clamp(snapped, v_rect.xy * scale + 0.5, v_rect.zw * scale - 0.5);

    vec2 st = snapped / sheet.xy;
    vec4 texel = cape ? mix(texture(u_from, st), texture(u_to, st), u_fade.y) : texture(u_to, st);

    vec3 nw = normalize(v_normal);
    if (!gl_FrontFacing)
        nw = -nw;

    // What the other body parts do to this point: how closely they crowd it, and whether one stands between it and the key light.
    float crowd = 0.0;
    float lit = 1.0;
    for (int j = 0; j < 6; j++) {
        if (j == part || u_boxLo[j].w < 0.5)
            continue;
        mat3 turn = mat3(u_partInv[j]);
        vec3 q = (u_partInv[j] * vec4(v_world, 1.0)).xyz;
        vec3 nl = turn * nw;
        vec3 lo = u_boxLo[j].xyz;
        vec3 hi = u_boxHi[j].xyz;

        vec3 gap = clamp(q, lo, hi) - q;
        float d = length(gap);
        if (d < 3.2) {
            float facing = d > 0.001 ? dot(nl, gap / d) : 1.0;
            crowd += (1.0 - d / 3.2) * clamp(facing * 0.8 + 0.2, 0.0, 1.0);
        }

        vec3 dir = turn * u_keyWorld.xyz;
        dir = mix(dir, vec3(0.00001), lessThan(abs(dir), vec3(0.00001)));
        vec3 from = q + nl * 0.07;
        vec3 t0 = (lo - from) / dir;
        vec3 t1 = (hi - from) / dir;
        vec3 near3 = min(t0, t1);
        vec3 far3 = max(t0, t1);
        float tn = max(max(near3.x, near3.y), near3.z);
        float tf = min(min(far3.x, far3.y), far3.z);
        // A soft light: grazing the edge of a part it is dimmed, and through the middle of it kept off. The further away
        // that part is, the wider its edge.
        float start = max(tn, 0.0);
        lit = min(lit, 1.0 - smoothstep(0.0, 0.5 + 0.45 * start, tf - start));
    }
    // The cape lying on the body: the body darkens where the cape comes close, so the two read as touching, and the
    // cape keeps the key light off whatever it hangs in front of. Each panel is taken as the flat block it is.
    if (!cape && u_capeRow[0].w > 0.5) {
        for (int k = 0; k < 8; k++) {
            vec3 a = u_capeRow[k].xyz;
            vec3 across = (u_capeSide[k].xyz + u_capeSide[k + 1].xyz) * 0.5;
            vec3 down = u_capeRow[k + 1].xyz - a;
            vec3 rel = v_world - a;
            float s = clamp(dot(rel, across) / dot(across, across), -1.0, 1.0);
            float t = clamp(dot(rel, down) / dot(down, down), 0.0, 1.0);
            vec3 gap = a + across * s + down * t - v_world;
            float d = length(gap);
            float facing = d > 0.001 ? dot(nw, gap / d) : 1.0;
            crowd += (1.0 - smoothstep(0.0, 1.6, d)) * clamp(facing * 0.8 + 0.2, 0.0, 1.0) * 0.9;

            vec3 n = cross(across, down);
            float toward = dot(u_keyWorld.xyz, n);
            if (abs(toward) > 0.0001) {
                float reach = dot(a - v_world, n) / toward;
                vec3 hit = v_world + u_keyWorld.xyz * reach - a;
                if (reach > 0.05 && abs(dot(hit, across) / dot(across, across)) <= 1.0) {
                    float along = dot(hit, down) / dot(down, down);
                    if (along >= 0.0 && along <= 1.0)
                        lit = 0.0;
                }
            }
        }
    }
    crowd = clamp(crowd, 0.0, 1.0);
    // Cloth and wings lie against the body by nature. Their outside barely feels it; their inside faces the body and is
    // in its shade, a lit surface still, only a dimmer one: seen from below or behind it has to read as cloth, not a hole.
    if (cape) {
        bool inside = kind > 3.5;
        crowd *= inside ? 0.8 : 0.3;
        lit = mix(1.0, lit, inside ? 0.8 : 0.45);
    }

    // The body under the edge of a hat or a sleeve.
    float under = 0.0;
    if (kind < 0.5 && !cape)
        under = texture(u_shade, st).r;

    vec3 n = normalize(mat3(u_view) * nw);
    vec3 toEye = normalize(-(u_view * vec4(v_world, 1.0)).xyz);

    float key = max(dot(n, u_key.xyz), 0.0) * u_key.w * mix(1.0, lit, u_keyWorld.w) * (1.0 - 0.4 * under);
    float fill = max(dot(n, u_fill.xyz), 0.0) * u_fill.w;
    vec3 ambient = u_ambient.rgb * mix(u_ambient.w, 1.0, nw.y * 0.5 + 0.5);
    float open = (1.0 - 0.6 * crowd) * (1.0 - 0.55 * under);
    vec3 light = (ambient + vec3(fill)) * open + vec3(key);

    float graze = pow(1.0 - max(dot(n, toEye), 0.0), 3.0);
    float rim = graze * (0.3 + 0.7 * max(dot(n, u_back.xyz), 0.0)) * u_rim.a * open;

    vec4 color = vec4(texel.rgb * min(light, vec3(1.12)) + u_rim.rgb * rim * texel.a, texel.a);
    color.rgb += u_glow.rgb * (glow * u_glow.a * texel.a);

    if (!cape && kind < 1.5) {
        float size = 1.0 / max(grow.x, grow.y);
        float grid = u_fade.z * smoothstep(7.0, 14.0, size);
        if (grid > 0.0) {
            vec2 px = abs(away) / grow;
            float line = 1.0 - clamp(min(px.x, px.y), 0.0, 1.0);
            float luma = dot(color.rgb, vec3(0.299, 0.587, 0.114));
            vec3 ink = luma > 0.45 * color.a ? vec3(0.0) : vec3(color.a);
            color.rgb = mix(color.rgb, ink, line * grid * 0.3);
        }

        if (u_highlight.z > u_highlight.x)
            color.rgb = mix(color.rgb, vec3(color.a), 0.16 * inside(u_highlight, v_uv));

        vec2 thin = max(fwidth(v_uv), vec2(0.00001));
        for (int i = 0; i < 2; i++) {
            vec4 rect = u_cursor[i];
            if (rect.z <= rect.x || inside(rect, v_uv) < 0.5)
                continue;
            vec2 in0 = (v_uv - rect.xy) / thin;
            vec2 in1 = (rect.zw - v_uv) / thin;
            float d = min(min(in0.x, in0.y), min(in1.x, in1.y));
            float white = 1.0 - smoothstep(1.2, 2.2, d);
            float black = (1.0 - smoothstep(2.2, 3.4, d)) * (1.0 - white);
            float strength = i == 0 ? 1.0 : 0.55;
            color = mix(color, vec4(0.0, 0.0, 0.0, 1.0), black * 0.6 * strength);
            color = mix(color, vec4(1.0), white * strength);
        }
    }

    if (kind > 0.5 && color.a < 0.02)
        discard;
    fragColor = color;
}
