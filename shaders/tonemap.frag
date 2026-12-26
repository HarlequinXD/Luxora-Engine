#version 450
// The final picture: sun shafts and bloom over the scene, exposure, lens (colour fringes, vignette), the ACES
// tone curve, then colour grading (white balance, contrast, saturation) and film grain.
#pragma lx_common
#pragma lx_include post_common.glsl
layout(location = 0) out vec4 o_color;
// u_in0 the scene (HDR), u_in1 bloom, u_in2 sun shafts
// pc.a: x exposure, y bloom mix (0 = off), z 1 = sun shafts, w time
// pc.b: x vignette, y film grain, z colour fringes, w width / height
// pc.c: x contrast, y saturation, z temperature, w grain style (0 black and white, 1 coloured, 2 horror)
// pc.d: x grain size (pixels)

vec3 aces(vec3 x) {
    const float a = 2.51, b = 0.03, c = 2.43, d = 0.59, e = 0.14;
    return clamp((x * (a * x + b)) / (x * (c * x + d) + e), 0.0, 1.0);
}
vec3 to_srgb(vec3 c) {
    return mix(c * 12.92, 1.055 * pow(c, vec3(1.0 / 2.4)) - 0.055, step(vec3(0.0031308), c));
}
float hash(vec2 p) { return fract(sin(dot(p, vec2(12.9898, 78.233))) * 43758.5453); }
// three independent random numbers for a cell and a frame (pcg3d: even, and the same on every GPU)
vec3 random3(ivec2 cell, uint frame) {
    uvec3 v = uvec3(uvec2(cell), frame) * 1664525u + 1013904223u;
    v.x += v.y * v.z; v.y += v.z * v.x; v.z += v.x * v.y;
    v ^= v >> 16u;
    v.x += v.y * v.z; v.y += v.z * v.x; v.z += v.x * v.y;
    return vec3(v >> 8u) * (1.0 / 16777216.0);
}
// grain of a given size, -1..1 per channel: single pixels when it's fine, soft clumps when it's coarse
vec3 grain(vec2 px, float size, uint frame) {
    if (size <= 1.01) return random3(ivec2(px), frame) + random3(ivec2(px), frame + 7919u) - 1.0;
    vec2 p = px / size, f = fract(p);
    ivec2 c = ivec2(floor(p));
    f = f * f * (3.0 - 2.0 * f);
    vec3 a = mix(random3(c, frame), random3(c + ivec2(1, 0), frame), f.x);
    vec3 b = mix(random3(c + ivec2(0, 1), frame), random3(c + ivec2(1, 1), frame), f.x);
    return (mix(a, b, f.y) * 2.0 - 1.0) * 1.35;
}
// soft organic clumps: two layers turned against each other, so no squares or rows show
vec3 clumped(vec2 px, float size, uint frame) {
    vec2 a = mat2(0.819, 0.574, -0.574, 0.819) * px, b = mat2(0.423, -0.906, 0.906, 0.423) * px;
    return (grain(a + 911.0, size * 1.7, frame) + grain(b + 2411.0, size * 2.6, frame + 53u)) * 0.75;
}
void main() {
    vec2 uv = v_uv;
    vec2 centre = uv - 0.5;
    vec3 hdr;
    if (pc.b.z > 0.0) {   // the lens bends colours apart a little towards the edges
        vec2 o = centre * dot(centre, centre) * pc.b.z * 0.05;
        hdr = vec3(texture(u_in0, uv + o).r, texture(u_in0, uv).g, texture(u_in0, uv - o).b);
    } else hdr = texture(u_in0, uv).rgb;
    if (pc.a.z > 0.5) hdr += texture(u_in2, uv).rgb;
    if (pc.a.y > 0.0) hdr = mix(hdr, texture(u_in1, uv).rgb, pc.a.y);
    hdr *= pc.a.x;
    float t = pc.c.z;   // white balance: warmer or cooler light
    hdr *= vec3(1.0 + 0.12 * t, 1.0 + 0.02 * t, 1.0 - 0.14 * t);
    if (pc.b.x > 0.0) {   // natural lens falloff towards the corners
        vec2 v = centre * vec2(pc.b.w, 1.0) / max(pc.b.w, 1.0);
        float r2 = dot(v, v) * 2.0;
        hdr *= mix(1.0, 1.0 / ((1.0 + r2) * (1.0 + r2)), pc.b.x);
    }
    vec3 c = aces(max(hdr, vec3(0.0)));
    if (pc.c.x != 1.0) c = clamp(0.18 * pow(c / 0.18, vec3(pc.c.x)), 0.0, 1.0);   // contrast around mid grey
    float lum = dot(c, vec3(0.2126, 0.7152, 0.0722));
    c = clamp(mix(vec3(lum), c, pc.c.y), 0.0, 1.0);
    vec3 s = to_srgb(c);
    if (pc.b.y > 0.0) {   // film grain, stronger in the shadows
        if (pc.c.w < 0.5) {
            float g = hash(floor(gl_FragCoord.xy / pc.d.x) + fract(pc.a.w * 7.13) * 917.0) - 0.5;
            s += g * pc.b.y * 0.12 * (1.0 - 0.6 * lum);
        } else {
            uint frame = uint(pc.a.w * 24.0);   // it changes at film speed, not with every frame of a fast screen
            vec3 fine = grain(gl_FragCoord.xy, pc.d.x, frame);
            vec3 clumps = clumped(gl_FragCoord.xy, pc.d.x, frame + 101u);
            float dark = 1.0 - lum;
            if (pc.c.w < 1.5) {   // coloured: every channel has its own speckle, as pushed film stock does
                vec3 n = fine * 0.75 + clumps * 0.45;
                n = mix(vec3(dot(n, vec3(0.3333))), n, 1.35);
                s += n * pc.b.y * 0.2 * (0.35 + 0.65 * dark);
            } else {   // horror: dirty red-heavy clumps that crawl in the shadows, with a cold speckle against them
                vec3 n = fine * 0.65 + clumps * 0.75;
                n.r = max(n.r, -0.35);   // less red taken away than added, or the dark turns green
                vec3 tint = vec3(1.3, 0.5, 0.7);
                float blotch = smoothstep(0.3, 1.0, clumps.r * 0.75 + fine.r * 0.45);
                float weight = pc.b.y * (0.18 + 0.82 * dark * dark);
                s += n * tint * weight * 0.24;
                s += vec3(0.27, 0.012, 0.025) * blotch * weight;
            }
            s = clamp(s, 0.0, 1.0);
        }
    }
    o_color = vec4(s, 1.0);
}
