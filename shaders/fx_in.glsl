layout(location = 0) in vec3 v_world;
layout(location = 1) in vec2 v_q;
layout(location = 2) in vec4 v_color;
layout(location = 3) in vec4 v_m;
layout(location = 4) in vec4 v_up;
layout(location = 5) in vec4 v_down;
layout(location = 6) in vec3 v_sun;
layout(location = 7) in vec3 v_lamp;
layout(location = 8) in vec3 v_lamp_dir;
layout(location = 9) flat in ivec2 v_i;
layout(location = 10) in vec3 v_x;
layout(location = 11) in vec3 v_y;
layout(set = 3, binding = 0) uniform sampler2D u_depth;
// how much of it shows in front of the solid world: 0 behind, easing in over `soft` metres so nothing cuts a hard line
float fx_soft(float soft) {
    vec2 uv = gl_FragCoord.xy * pc.b.xy;
    return clamp((fx_linear(textureLod(u_depth, uv, 0.0).r) - v_up.w) / max(soft, 1e-3), 0.0, 1.0);
}
vec3 fx_lit(vec3 n) {
    vec3 e = mix(v_down.rgb, v_up.rgb, n.y * 0.5 + 0.5);
    e += v_sun * max(dot(n, -u.sun_dir.xyz), 0.0);
    return e + v_lamp * max(dot(n, v_lamp_dir) * 0.6 + 0.4, 0.0);
}
