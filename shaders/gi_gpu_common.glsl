// Live GI on the GPU: the levels around the camera, as src/gi/gi.c builds them (distance field, empty-space
// bricks, surface cache, probes), concatenated level after level in one buffer each. These functions are gi.c's
// march / shadow / surface_light / probe_irradiance / sky_radiance, line for line.
struct Lev {
    vec4 org;    // xyz origin, w distance-field voxel size
    vec4 cell;   // x probe spacing, y 1 = on, z truncation distance
    ivec4 sres;  // voxels per axis, w: first voxel (distance field, light volume)
    ivec4 pres;  // probes per axis, w: first probe
    ivec4 bres;  // bricks per axis, w: first brick (byte)
    ivec4 surf;  // first surface, surface count, this frame's first to light, how many
};
layout(std430, set = 0, binding = 0) readonly buffer Params {
    Lev lev[3];
    vec4 sky[3];      // (zenith, ambient), (horizon, -), (ground, -)
    ivec4 counts;     // lights, 1 = bounce, jobs, -
    vec4 lights[192]; // 3 per light: (pos, kind), (dir, cos cone), (colour, range)
} P;
layout(std430, set = 0, binding = 1) readonly buffer Sdf { float sdf[]; };
layout(std430, set = 0, binding = 2) readonly buffer Bricks { uint bricks[]; };   // bytes
layout(std430, set = 0, binding = 4) readonly buffer Sh { uint sh[]; };           // 6 per probe: 12 halves (red, green, blue x L0 y z x)
layout(std430, set = 0, binding = 5) readonly buffer Cls { uint cls[]; };         // bytes: 0 buried
layout(std430, set = 0, binding = 6) readonly buffer Surf { uvec4 surf[]; };      // voxel, albedo, normal, glow

const float PI = 3.14159265;
const int NLEV = 3, LDIR = 0, LSPOT = 2;

uint byte_at(uint i, bool brick) {
    uint w = brick ? bricks[i >> 2] : cls[i >> 2];
    return (w >> ((i & 3u) * 8u)) & 255u;
}
int vidx(int l, ivec3 v) { ivec3 r = P.lev[l].sres.xyz; return (v.z * r.y + v.y) * r.x + v.x; }
int pidx(int l, ivec3 v) { ivec3 r = P.lev[l].pres.xyz; return (v.z * r.y + v.y) * r.x + v.x; }
bool level_has(int l, vec3 p) {
    Lev L = P.lev[l];
    float m = L.org.w * 1.5;
    return L.cell.y > 0.5 && all(greaterThan(p, L.org.xyz + m)) && all(lessThan(p, L.org.xyz + vec3(L.sres.xyz) * L.org.w - m));
}
float sdf_at(int l, vec3 p) {
    Lev L = P.lev[l];
    vec3 g = (p - L.org.xyz) / L.org.w - 0.5;
    ivec3 b = ivec3(floor(g));
    vec3 f = g - vec3(b);
    if (any(lessThan(b, ivec3(0))) || any(greaterThanEqual(b, L.sres.xyz - 1))) return L.cell.z;
    int base = L.sres.w + vidx(l, b), sy = L.sres.x, sz = L.sres.x * L.sres.y;
    float c00 = mix(sdf[base], sdf[base + 1], f.x), c10 = mix(sdf[base + sy], sdf[base + sy + 1], f.x);
    float c01 = mix(sdf[base + sz], sdf[base + sz + 1], f.x), c11 = mix(sdf[base + sz + sy], sdf[base + sz + sy + 1], f.x);
    return mix(mix(c00, c10, f.y), mix(c01, c11, f.y), f.z);
}
float empty_step(int l, vec3 p) {
    Lev L = P.lev[l];
    ivec3 b = ivec3((p - L.org.xyz) / (L.org.w * 4.0));
    if (any(lessThan(b, ivec3(0))) || any(greaterThanEqual(b, L.bres.xyz))) return 0.0;
    uint d = byte_at(uint(L.bres.w + (b.z * L.bres.y + b.y) * L.bres.x + b.x), true);
    return d > 1u ? float(d - 1u) * L.org.w * 4.0 : 0.0;
}
vec3 sky_radiance(vec3 d) {
    vec3 c = d.y >= 0.0 ? mix(P.sky[1].rgb, P.sky[0].rgb, sqrt(d.y)) : mix(P.sky[1].rgb, P.sky[2].rgb, sqrt(-d.y));
    return c * P.sky[0].w;
}
bool march(vec3 o, vec3 d, float tmax, int lev, out int hit_lev, out vec3 hit) {
    float t = 0.0, prev = 1e30;
    hit_lev = 0;
    hit = o;
    for (int it = 0; it < 160 && t < tmax; it++) {
        vec3 p = o + d * t;
        while (lev < NLEV && !level_has(lev, p)) { lev++; prev = 1e30; }
        if (lev >= NLEV) return false;
        float sc = P.lev[lev].org.w;
        float s = sdf_at(lev, p);
        if (s < sc * 0.35 && s < prev && it > 0) { hit_lev = lev; hit = p; return true; }
        prev = s;
        t += max(max(s, empty_step(lev, p)), max(sc * 0.5, t * 0.015));
    }
    return false;
}
float shadow(vec3 p, vec3 d, float dist, int lev) {
    float t = 0.0, vis = 1.0;
    for (int it = 0; it < 96 && t < dist; it++) {
        vec3 q = p + d * t;
        while (lev < NLEV && !level_has(lev, q)) lev++;
        if (lev >= NLEV) return vis;
        float sc = P.lev[lev].org.w;
        float s = sdf_at(lev, q);
        if (s < sc * 0.25) return 0.0;
        if (t > sc) vis = min(vis, 6.0 * (s - sc * 0.25) / t);
        t += max(max(s, empty_step(lev, q)), sc * 0.5);
    }
    return clamp(vis, 0.0, 1.0);
}
float eval_l1(vec4 c, vec3 n) {   // c: L0, y, z, x (gi.c lx_gi_eval_l1)
    float a = PI * 0.282095 * c.x;
    if (a <= 0.0) return 0.0;
    vec3 b = vec3(c.w, c.y, c.z) * ((2.0 * PI / 3.0) * 0.488603);
    float lb = length(b);
    if (lb < 1e-6 * a) return a;
    float rho = min(lb / (2.0 * a), 1.0);
    float q = 0.5 * (1.0 + dot(b / lb, n));
    float pp = 1.0 + 2.0 * rho;
    float k = (1.0 - rho) / (1.0 + rho);
    return a * (k + (1.0 - k) * (pp + 1.0) * pow(max(q, 0.0), pp));
}
vec3 probe_irradiance(int l, vec3 p, vec3 n) {
    Lev L = P.lev[l];
    vec3 g = (p - L.org.xyz) / L.cell.x - 0.5;
    ivec3 b = ivec3(floor(g));
    vec3 f = g - vec3(b);
    vec4 cr = vec4(0.0), cg = vec4(0.0), cb = vec4(0.0);
    float sum = 0.0;
    for (int k = 0; k < 8; k++) {
        ivec3 v = b + ivec3(k & 1, (k >> 1) & 1, k >> 2);
        if (any(lessThan(v, ivec3(0))) || any(greaterThanEqual(v, L.pres.xyz))) continue;
        int i = L.pres.w + pidx(l, v);
        if (byte_at(uint(i), false) == 0u) continue;   // buried
        float w = ((k & 1) != 0 ? f.x : 1.0 - f.x) * (((k >> 1) & 1) != 0 ? f.y : 1.0 - f.y) * ((k >> 2) != 0 ? f.z : 1.0 - f.z);
        if (w <= 0.0) continue;
        sum += w;
        int o = i * 6;
        cr += vec4(unpackHalf2x16(sh[o]), unpackHalf2x16(sh[o + 1])) * w;
        cg += vec4(unpackHalf2x16(sh[o + 2]), unpackHalf2x16(sh[o + 3])) * w;
        cb += vec4(unpackHalf2x16(sh[o + 4]), unpackHalf2x16(sh[o + 5])) * w;
    }
    if (sum < 1e-4) return vec3(0.0);
    return vec3(eval_l1(cr / sum, n), eval_l1(cg / sum, n), eval_l1(cb / sum, n));
}
