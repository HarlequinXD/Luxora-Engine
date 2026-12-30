#version 450
// Bends the view behind it: hot air above a fire, the wall of air of an explosion.
#pragma lx_common
#pragma lx_include fx_common.glsl
#pragma lx_include fx_in.glsl
layout(set = 3, binding = 1) uniform sampler2D u_behind;
layout(location = 0) out vec4 o_color;
void main() {
    int base = v_i.x;
    float r = length(v_q);
    if (r >= 1.0) discard;
    float a = v_color.a * fx_soft(v_m.z * 0.3);
    vec2 px = gl_FragCoord.xy * pc.b.xy, off;
    float aspect = pc.b.x / pc.b.y, screen = clamp(v_m.z / max(v_up.w, 0.1), 0.0, 0.6);
    if (int(P(13).w) == 1) {   // a ring: pushes everything outwards as it passes
        float w = smoothstep(0.55, 0.82, r) * smoothstep(1.0, 0.86, r);
        vec3 dir = v_x * v_q.x + v_y * v_q.y;
        off = (mat3(u.view) * dir).xy * vec2(1.0, -1.0) * w * a * screen * 0.35;
    } else {
        float b = 1.0 - r * r;
        vec3 p = v_world / max(v_m.z, 0.05) * 1.6;
        float t = P(0).x;
        vec2 n = vec2(fx_noise(p + vec3(0.0, -t * 1.7, t * 0.2)).b, fx_noise(p.zyx + vec3(7.0, -t * 1.9, 3.0)).b) - 0.5;
        off = n * b * b * a * screen * (0.10 + 0.25 * P(17).z);
    }
    if (dot(off, off) < 1e-9) discard;
    off.x *= aspect;
    vec2 uv = px + off;
    // never drag something nearer into the haze
    if (fx_linear(textureLod(u_depth, uv, 0.0).r) < v_up.w - v_m.z) uv = px;
    o_color = vec4(textureLod(u_behind, uv, 0.0).rgb, 1.0);
}
