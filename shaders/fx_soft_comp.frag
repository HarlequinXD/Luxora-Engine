#version 450
// The small fire-and-smoke pictures laid over the full-size one. Edges follow the solid world (each pixel trusts the
// small pixels that lie at its own depth), and heat becomes colour here, at full size, so flames keep crisp edges.
#pragma lx_common
#pragma lx_include fx_common.glsl
layout(location = 0) in vec2 v_uv;
layout(set = 3, binding = 0) uniform sampler2D u_depth;
layout(set = 3, binding = 2) uniform sampler2D u_smoke;
layout(set = 3, binding = 3) uniform sampler2D u_heat;
layout(location = 0) out vec4 o_color;
void main() {
    vec2 size = vec2(textureSize(u_smoke, 0));
    vec4 s, h;
    if (pc.a.x == 0) { s = textureLod(u_smoke, v_uv, 0.0); h = textureLod(u_heat, v_uv, 0.0); }
    else {
        vec2 p = v_uv * size - 0.5, f = fract(p);
        vec2 b = (floor(p) + 0.5) / size, o = 1.0 / size;
        float here = fx_linear(textureLod(u_depth, v_uv, 0.0).r);
        float lo = 1e9, hi = 0.0;
        vec4 w = vec4((1.0 - f.x) * (1.0 - f.y), f.x * (1.0 - f.y), (1.0 - f.x) * f.y, f.x * f.y);
        vec4 dd;
        for (int i = 0; i < 4; i++) {
            float d = fx_linear(textureLod(u_depth, b + o * vec2(i & 1, i >> 1), 0.0).r);
            dd[i] = abs(d - here) / (here * 0.05 + 0.05);
            lo = min(lo, dd[i]); hi = max(hi, dd[i]);
        }
        if (hi < 1.0) { s = textureLod(u_smoke, v_uv, 0.0); h = textureLod(u_heat, v_uv, 0.0); }   // nearly everywhere
        else {
            w = (w + 0.02) / (1.0 + dd * dd * 4.0);
            w /= dot(w, vec4(1.0));
            s = h = vec4(0.0);
            for (int i = 0; i < 4; i++) {
                vec2 at = b + o * vec2(i & 1, i >> 1);
                s += textureLod(u_smoke, at, 0.0) * w[i];
                h += textureLod(u_heat, at, 0.0) * w[i];
            }
        }
    }
    // heat to light: little heat gives deep red, more gives orange, then yellow, then white, as each colour catches up
    vec3 x = max(h.rgb - 0.035, vec3(0.0));
    vec3 fire = x * x * 5.5 / (0.28 + x) ;
    float m = max(x.r, max(x.g, x.b));
    fire += vec3(1.0, 0.72, 0.42) * max(m - 1.3, 0.0) * 1.6 * (fire / max(max(fire.r, max(fire.g, fire.b)), 1e-3) * 0.5 + 0.5);
    float veil = 0.88 * (1.0 - exp(-m * 1.5));   // thick fire hides what is behind it: without this it would vanish in daylight
    float a = 1.0 - (1.0 - s.a) * (1.0 - veil);
    if (a < 0.001 && m <= 0.0) discard;
    o_color = vec4(s.rgb * (1.0 - veil) + fire, clamp(a, 0.0, 1.0));
}
