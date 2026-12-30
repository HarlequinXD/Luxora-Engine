#version 450
// Fire and smoke, drawn into two small pictures. Fire doesn't paint colour: every flame adds heat, and only when it is
// all added up does heat become colour (fx_soft_comp). That's what makes flames melt into each other like real fire
// instead of looking like a pile of pictures of fire.
#pragma lx_common
#pragma lx_include fx_common.glsl
#pragma lx_include fx_in.glsl
layout(location = 0) out vec4 o_smoke;   // lit colour, how much it hides
layout(location = 1) out vec4 o_heat;    // heat per colour, how much smoke in front hides of it
void main() {
    int base = v_i.x;
    float r2 = dot(v_q, v_q);
    if (r2 >= 1.0) discard;
    vec4 p17 = P(17);
    float seed = v_m.y, k = v_m.x, detail = p17.z;
    o_smoke = o_heat = vec4(0.0);
    float body = 1.0 - r2;
    if (v_i.y == LOOK_FLAME) {
        float near = fx_soft(v_m.z * 0.5);
        if (near <= 0.0) discard;
        // tongues: noise stretched upwards that climbs with the fire, the same air for every flame around here
        float cell = max(P(12).x * P(21).x, 0.02);
        vec3 p = vec3(v_world.x, v_world.y * 0.36, v_world.z) / cell;
        float t = P(0).x, rise = P(22).y / cell * 0.36;
        vec4 n0 = fx_noise(vec3(p.x, p.y - t * rise * 0.7, p.z + t * 0.35) * 0.9 + seed * 0.25);
        // the noise is itself pushed about by slower noise: that's what curls the tips over
        vec4 n1 = fx_noise(vec3(p.x + (n0.r - 0.5) * 2.2, p.y - t * rise * 1.1, p.z + (n0.a - 0.5) * 2.2) * 1.7 + seed * 0.12);
        float n = ((n0.r * 0.45 + n1.r * 0.55) - 0.5) * 2.4 + 0.5;
        float eat = detail * (0.35 + 1.0 * k);   // older flame is torn further
        float h = body * body;
        h *= smoothstep(eat - 0.22, eat + 0.34, n + body * 0.30);
        h *= v_color.a * near * 0.24;
        o_heat = vec4(v_color.rgb * h, 0.0);
        return;
    }
    float near = fx_soft(v_m.z * 0.7);
    if (near <= 0.0) discard;
    float z = sqrt(body);
    vec3 view_n = normalize(cross(v_x, v_y));
    vec3 q = vec3(v_q * 0.95 + seed * 17.0, seed * 31.0 + v_down.w * 0.10);
    float n = fx_noise(q).r * 0.6 + fx_noise(q * 2.3 + 5.0).g * 0.4;
    // the noise eats in from the rim, further with age, so puffs become wisps
    float d = body * 1.25 - (1.0 - n) * detail * (1.45 + 0.55 * k) + (1.0 - detail) * 0.15;
    d = smoothstep(0.0, 0.75, d);
    float a = d * v_color.a * near;
    if (a < 0.002 && P(17).w <= 0.0) discard;
    // round and bumpy: the bumps come from how the noise falls away towards the light
    vec3 to_sun = -u.sun_dir.xyz;
    vec3 key = dot(v_sun, vec3(1.0)) > dot(v_lamp, vec3(1.0)) ? to_sun : v_lamp_dir;
    vec2 kd = vec2(dot(key, v_x), dot(key, v_y));
    float toward = fx_noise(q + vec3(kd * 0.22, 0.0)).r;
    float bump = clamp((n - toward) * 2.2, -0.75, 1.0);
    vec3 nn = normalize(v_x * v_q.x + v_y * v_q.y + view_n * (z + 0.25));
    vec3 e = mix(v_down.rgb, v_up.rgb, nn.y * 0.5 + 0.5);
    float wrap = clamp(dot(nn, to_sun) * 0.55 + 0.45, 0.0, 1.0);
    vec3 eye = normalize(v_world - u.camera_pos.xyz);
    float through = pow(clamp(dot(eye, to_sun), 0.0, 1.0), 6.0) * (1.0 - d * 0.7) * 1.8;   // thin smoke glows around the sun
    e += v_sun * (wrap * wrap * 1.25 + through);
    float lw = clamp(dot(nn, v_lamp_dir) * 0.6 + 0.4, 0.0, 1.0);
    e += v_lamp * lw * 1.2;
    e *= 1.0 + bump * 0.75;
    e *= mix(1.0, 0.55 + 0.45 * n, 0.8);   // folds are darker
    o_smoke = vec4(max(e, vec3(0.0)) * v_color.rgb * a, a);
    float glow = p17.w;
    float heat = 0.0;
    if (glow > 0.0) {   // still burning inside: it shows where the smoke is torn open, and dies down
        float hot = clamp(1.0 - k / 0.62, 0.0, 1.0);
        float crack = fx_noise(q * 1.35 + vec3(3.0, 7.0, v_down.w * 0.35)).a;
        heat = glow * hot * hot * smoothstep(0.70 - 0.30 * hot, 0.95 - 0.22 * hot, crack + body * 0.16) * d * near * v_color.a * 0.30;
    }
    o_heat = vec4(vec3(1.0, 0.31, 0.05) * heat, a * 0.92);
}
