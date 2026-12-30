#version 450
// A drop of liquid: adds its roundness, thickness and colour to the liquid pictures, where neighbouring drops flow
// together. fx_liquid_comp turns the sum into one wet surface.
#pragma lx_common
#pragma lx_include fx_common.glsl
#pragma lx_include fx_in.glsl
layout(location = 0) out vec4 o_a;   // which way it leans (view x, y), thickness, thickness x metres from the eye
layout(location = 1) out vec4 o_b;   // its own lit colour, how murky (both x thickness)
void main() {
    int base = v_i.x;
    vec2 q = v_q;
    bool flat_down = v_m.w >= 0.0;
    if (!flat_down) {   // no drop is a perfect ball: it wobbles
        vec4 wob = fx_noise(vec3(q * 0.55 + v_m.y * 13.0, v_m.y * 31.0 + v_down.w * 1.6)) - 0.5;
        q *= 1.0 + (wob.r + wob.a) * 0.85;
    }
    float r2 = dot(q, q);
    if (r2 >= 1.0) discard;
    if (flat_down) {   // a splat has an uneven rim
        float n = fx_noise(vec3(normalize(q + 1e-4) * 0.9 + v_m.y * 9.0, v_m.y * 23.0)).r;
        r2 = dot(q, q) / mix(1.0, 0.35 + 1.0 * n, 0.8);
        if (r2 >= 1.0) discard;
    }
    float bias = flat_down ? 0.05 + v_up.w * 0.004 : 0.0;
    float scene = fx_linear(textureLod(u_depth, gl_FragCoord.xy * pc.b.xy, 0.0).r);
    if (scene + bias < v_up.w) discard;
    float body = 1.0 - r2, w = body * body * (flat_down ? 0.9 : 1.6);
    vec3 n;
    if (flat_down) {
        vec2 s = q * smoothstep(0.35, 1.0, r2) * 0.75;
        n = normalize(vec3(0.0, 1.0, 0.0) + v_x * s.x + v_y * s.y);
    } else n = normalize(v_x * q.x + v_y * q.y + normalize(u.camera_pos.xyz - v_world) * sqrt(body));
    w *= clamp(1.0 - smoothstep(0.7, 1.0, v_m.x), 0.0, 1.0) * 0.85 + 0.15;
    vec3 lit = (mix(v_down.rgb, v_up.rgb, n.y * 0.5 + 0.5) + v_sun * (max(dot(n, -u.sun_dir.xyz), 0.0) * 0.8 + 0.2) +
                v_lamp * (max(dot(n, v_lamp_dir), 0.0) * 0.8 + 0.2)) * v_color.rgb * (flat_down ? 0.62 : 1.0);
    vec3 vn = mat3(u.view) * n;
    float fade = 1.0 - smoothstep(1.0 - max(P(17).y, 0.01), 1.0, v_m.x);
    w *= flat_down ? fade : 1.0;
    o_a = vec4(vn.xy * w, w, w * v_up.w);
    o_b = vec4(lit * w, P(15).w * w);
}
