// Particles: what every particle shader shares. Set 1 holds the layers' settings and two small tiling noise volumes,
// set 3 the pictures the effects are built up in.
const float PI = 3.14159265;
const float TAU = 6.2831853;
const int LOOK_GLOW = 0, LOOK_SPARK = 1, LOOK_FLAME = 2, LOOK_SMOKE = 3, LOOK_LIQUID = 4, LOOK_DEBRIS = 5, LOOK_SHAPE = 6, LOOK_BOLT = 7, LOOK_HAZE = 8;
layout(set = 1, binding = 0, std430) readonly buffer FxData { vec4 d[]; } fx;   // 24 rows per layer (src/gfx/fx_gpu.h fills them)
layout(set = 1, binding = 1) uniform sampler3D u_noise;   // r soft clouds, g billows, b fine, a clouds again (all 0..1, tile every 4 units)
layout(set = 1, binding = 2) uniform sampler3D u_curl;    // air swirling without piling up anywhere (tiles every 4 units)
layout(push_constant) uniform FxPC { ivec4 a; vec4 b; } pc;   // a: first row, particles; b: 1 / picture size, pixels per metre at 1 m
#define P(k) fx.d[base + (k)]
vec4 fx_noise(vec3 p) { return textureLod(u_noise, p * 0.25, 0.0); }

// metres in front of the eye of a depth-buffer value
float fx_linear(float depth) {
    float z = depth * 2.0 - 1.0;
    if (u.proj[3][3] > 0.5) return -(z - u.proj[3][2]) / u.proj[2][2];
    return u.proj[3][2] / (z + u.proj[2][2]);
}
float fx_sun_shadow(vec3 world, float view_depth) {
    if (u.sun_dir.w < 0.5 || u.counts.y == 0 || view_depth > u.cascade_splits[u.counts.y - 1]) return 1.0;
    int cascade = u.counts.y - 1;
    for (int i = 0; i < u.counts.y; i++) if (view_depth < u.cascade_splits[i]) { cascade = i; break; }
    vec4 c = u.cascade_vp[cascade] * vec4(world, 1.0);
    vec3 ndc = c.xyz / c.w;
    vec2 uv = vec2(ndc.x * 0.5 + 0.5, 0.5 - ndc.y * 0.5);
    float depth = ndc.z * 0.5 + 0.5 - 0.0008;
    if (any(lessThan(uv, vec2(0.0))) || any(greaterThan(uv, vec2(1.0))) || depth > 1.0) return 1.0;
    return textureGrad(u_shadow, vec4(uv, float(cascade), depth), vec2(0.0), vec2(0.0));
}
