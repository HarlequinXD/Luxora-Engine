#version 450
// The drops, flowed together, become a surface: it bends what's behind it, takes its colour with depth, and shines with
// the sky, the sun, the lamps and the reflections of the room.
#pragma lx_common
#pragma lx_include fx_common.glsl
#pragma lx_include reflections.glsl
layout(location = 0) in vec2 v_uv;
layout(set = 3, binding = 0) uniform sampler2D u_depth;
layout(set = 3, binding = 1) uniform sampler2D u_behind;
layout(set = 3, binding = 4) uniform sampler2D u_drops;
layout(set = 3, binding = 5) uniform sampler2D u_ink;
layout(location = 0) out vec4 o_color;
float glint(vec3 n, vec3 h) { float d = max(dot(n, h), 0.0); d *= d; float a2 = 0.012, k = d * (a2 - 1.0) + 1.0; return a2 / (PI * k * k); }
void main() {
    vec4 s = textureLod(u_drops, v_uv, 0.0);
    float cover = smoothstep(0.07, 0.20, s.z);
    if (cover <= 0.0) discard;
    vec4 c = textureLod(u_ink, v_uv, 0.0);
    float iw = 1.0 / s.z, lin = s.w * iw, thick = s.z;
    vec2 lean = s.xy * iw;
    vec3 body = c.rgb * iw;
    float murk = clamp(c.a * iw, 0.0, 1.0);
    vec4 far = u.inv_view_proj * vec4(v_uv.x * 2.0 - 1.0, 1.0 - v_uv.y * 2.0, 1.0, 1.0);
    vec3 ray = normalize(far.xyz / far.w - u.camera_pos.xyz);
    vec3 fwd = -vec3(u.view[0][2], u.view[1][2], u.view[2][2]);
    vec3 p = u.camera_pos.xyz + ray * (lin / max(dot(ray, fwd), 0.1));
    // small waves over the big shape
    vec4 rip = fx_noise(p * 9.0 + vec3(0.0, u.camera_pos.w * 0.9, 0.0)) - 0.5;
    lean += rip.rb * 0.30;
    vec3 vn = vec3(lean, sqrt(max(1.0 - dot(lean, lean), 0.03)));
    vec3 n = normalize(transpose(mat3(u.view)) * normalize(vn));
    if (dot(n, -ray) < 0.02) n = normalize(n - ray * (0.02 - dot(n, -ray)));
    float ndv = clamp(dot(n, -ray), 0.0, 1.0);
    vec2 off = -vn.xy * vec2(1.0, -1.0) * min(0.05 * min(thick, 1.5) / max(lin, 0.35), 0.06) * vec2(pc.b.x / pc.b.y, 1.0);
    vec2 uv = v_uv + off;
    if (fx_linear(textureLod(u_depth, uv, 0.0).r) < lin - 0.05) uv = v_uv;
    vec3 tint = body / max(max(body.r, max(body.g, body.b)), 1e-4);
    vec3 behind = textureLod(u_behind, uv, 0.0).rgb * exp(-(1.0 - tint) * (0.35 + murk * 3.0) * thick * 1.6);
    float solid = 1.0 - exp(-murk * thick * 3.2);
    vec3 col = mix(behind, body * mix(0.85, 0.45, clamp(thick * 0.6, 0.0, 1.0)), solid);   // deeper is darker: the shine does the rest
    float F = 0.04 + 0.96 * pow(1.0 - ndv, 4.0);
    vec3 r = reflect(ray, n);
    float lw;
    vec3 env = lx_environment_reflection(p, r, 0.06, vec2(1.0), lw);
    col = mix(col, env, F * 0.9);
    if (u.sun_color.w > 0.5) {
        vec3 h = normalize(-u.sun_dir.xyz - ray);
        float nl = max(dot(n, -u.sun_dir.xyz), 0.0);
        col += u.sun_color.rgb * min(glint(n, h), 30.0) * sqrt(nl) * 0.05 * fx_sun_shadow(p + n * 0.03, lin);
    }
    for (int i = 0; i < u.counts.x; i++) {
        vec3 to = u.lights[i].pos_range.xyz - p;
        float d2 = dot(to, to), R = u.lights[i].pos_range.w;
        if (d2 > R * R) continue;
        to *= inversesqrt(max(d2, 1e-4));
        float win = 1.0 - pow(d2 / (R * R), 2.0);
        col += u.lights[i].color_type.rgb * win * win / max(d2, 0.05) * min(glint(n, normalize(to - ray)), 30.0) * sqrt(max(dot(n, to), 0.0)) * 0.04;
    }
    o_color = vec4(col * cover, cover);
}
