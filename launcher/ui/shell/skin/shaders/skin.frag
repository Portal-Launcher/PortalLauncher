#version 440

// Texels stay square and hard, but their edges are resolved over one screen
// pixel instead of snapping, so nothing crawls while the model turns.
// Lighting is a soft key, a weak fill and ambient, with a thin rim. No highlights.

layout(location = 0) in vec2 v_uv;
layout(location = 1) in vec3 v_normal;
layout(location = 2) in vec3 v_eye;
layout(location = 3) in vec4 v_rect;
layout(location = 4) in vec3 v_info;

layout(location = 0) out vec4 fragColor;

layout(std140, binding = 0) uniform buf {
    mat4 u_projection;
    mat4 u_view;
    mat4 u_part[9];
    vec4 u_key;       // direction toward the light in eye space, strength in w
    vec4 u_fill;
    vec4 u_ambient;   // rgb, rim strength in w
    vec4 u_rim;
    vec4 u_sheet[2];  // real texture size, layout size
    vec4 u_fade;      // skin cross-fade, cape cross-fade, grid strength
    vec4 u_cursor[2]; // brush outline rects in texels: x0, y0, x1, y1
    vec4 u_highlight;
    vec4 u_floorTop;
    vec4 u_floorSide;
    vec4 u_floorLine;
    vec4 u_shadow;
    vec4 u_feet;
    vec4 u_planted;
    vec4 u_ground;
};

layout(binding = 1) uniform sampler2D u_from;
layout(binding = 2) uniform sampler2D u_to;

float inside(vec4 rect, vec2 p)
{
    vec2 s = step(rect.xy, p) * step(p, rect.zw);
    return s.x * s.y;
}

void main()
{
    bool cape = v_info.z > 0.5;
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
    float fade = cape ? u_fade.y : u_fade.x;
    vec4 texel = mix(texture(u_from, st), texture(u_to, st), fade);

    vec3 n = normalize(v_normal);
    if (!gl_FrontFacing)
        n = -n;
    vec3 toEye = normalize(-v_eye);

    float key = max(dot(n, u_key.xyz), 0.0) * u_key.w;
    float fill = max(dot(n, u_fill.xyz), 0.0) * u_fill.w;
    vec3 light = u_ambient.rgb * (0.9 + 0.1 * n.y) + vec3(key + fill);
    float rim = pow(1.0 - max(dot(n, toEye), 0.0), 3.0) * u_ambient.w;

    vec4 color = vec4(texel.rgb * min(light, vec3(1.06)) + u_rim.rgb * rim * texel.a, texel.a);

    if (!cape) {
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

    if (v_info.y > 0.5 && color.a < 0.02)
        discard;
    fragColor = color;
}
