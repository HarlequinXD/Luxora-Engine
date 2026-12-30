#version 450
// The crisp ones, drawn straight into the picture: lights, sparks, drawn shapes, lightning and debris.
#pragma lx_common
#pragma lx_include fx_common.glsl
#pragma lx_include fx_in.glsl
layout(location = 0) out vec4 o_color;   // premultiplied: alpha 0 adds light

float line(float d, float w) { float f = fwidth(d) + 1e-4; return 1.0 - smoothstep(w - f, w + f, d); }
float seg(vec2 p, vec2 a, vec2 b) { vec2 pa = p - a, ba = b - a; return length(pa - ba * clamp(dot(pa, ba) / dot(ba, ba), 0.0, 1.0)); }
mat2 turn(float a) { float c = cos(a), s = sin(a); return mat2(c, s, -s, c); }

// how much of the shape covers this point (x), and how much glow surrounds it (y)
vec2 shape(int kind, vec2 q, float r, float t, float seed) {
    float a = atan(q.y, q.x), d;
    if (kind == 0) {   // star: a bright heart with four long points
        float s = max(0.0, 1.0 - r);
        vec2 aq = abs(q);
        float ray = max(0.0, 1.0 - min(aq.x, aq.y) / (0.012 + 0.055 * s * s)) * s * s * 1.3;
        return vec2(smoothstep(0.13, 0.03, r) * 1.2 + ray, s * s * s / (1.0 + 26.0 * r * r) * 0.5);
    }
    if (kind == 1) { d = abs(r - 0.82); return vec2(line(d, 0.030), exp(-d * 16.0) * 0.35 * smoothstep(1.0, 0.88, r)); }
    if (kind == 2) {   // rune circle
        float c = line(abs(r - 0.94), 0.012) + line(abs(r - 0.76), 0.008) + line(abs(r - 0.30), 0.010);
        vec2 p = turn(t * 0.35) * q;
        for (int i = 0; i < 2; i++) {   // two triangles: a six-pointed star
            vec2 s = turn(float(i) * PI / 3.0) * p;
            for (int k = 0; k < 3; k++) {
                float b = float(k) * TAU / 3.0 + PI * 0.5;
                c += line(seg(s, vec2(cos(b), sin(b)) * 0.76, vec2(cos(b + TAU / 3.0), sin(b + TAU / 3.0)) * 0.76), 0.007);
            }
        }
        // signs written around the rim: little strokes, different in every cell
        float ang = (atan(q.y, q.x) / TAU + 0.5 - t * 0.03) * 22.0, cell = floor(ang);
        vec2 g = vec2(fract(ang) - 0.5, (r - 0.85) / 0.16);
        if (abs(g.y) < 0.5) {
            float h = lx_hash12(vec2(mod(cell, 22.0), 3.0 + floor(seed * 9.0))), h2 = lx_hash12(vec2(mod(cell, 22.0), 11.0));
            c += line(abs(g.x - (h - 0.5) * 0.3) * 0.12, 0.007) * step(abs(g.y), 0.32);
            c += line(abs(g.y - (h2 - 0.5) * 0.5) * 0.12, 0.007) * step(abs(g.x), 0.26);
            c += line(abs(g.x * (h > 0.5 ? 1.0 : -1.0) + g.y) * 0.1, 0.007) * step(abs(g.x), 0.25) * step(0.35, h2);
        }
        float glow = exp(-abs(r - 0.94) * 16.0) * 0.45 + exp(-abs(r - 0.76) * 18.0) * 0.25 + (1.0 - smoothstep(0.0, 0.95, r)) * 0.10;
        return vec2(min(c, 1.4), glow * step(r, 1.0));
    }
    if (kind == 3) {   // snowflake
        a = mod(a + PI / 6.0, PI / 3.0) - PI / 6.0;
        vec2 p = vec2(cos(a), abs(sin(a))) * r;
        float c = line(seg(p, vec2(0.0), vec2(0.92, 0.0)), 0.035);
        c += line(seg(p, vec2(0.42, 0.0), vec2(0.62, 0.22)), 0.03) + line(seg(p, vec2(0.66, 0.0), vec2(0.80, 0.15)), 0.028);
        return vec2(min(c, 1.0), 0.0);
    }
    if (kind == 4) {   // leaf
        vec2 p = q * vec2(1.0, 1.0);
        float w = 0.42 * sin(clamp(p.y * 0.5 + 0.5, 0.0, 1.0) * PI) * (1.0 - 0.35 * p.y);
        float c = smoothstep(0.02, -0.03, abs(p.x) - w);
        float vein = line(abs(p.x), 0.015) * 0.35 + line(abs(fract((p.y - abs(p.x) * 0.8) * 4.0) - 0.5) * 0.2, 0.012) * 0.18;
        return vec2(c * (1.0 - vein), 0.0);
    }
    if (kind == 5) {   // heart
        vec2 p = vec2(abs(q.x), q.y * 1.05 + 0.10) * 1.25;
        float m = p.x + p.y > 1.0 ? length(p - vec2(0.25, 0.75)) - 0.3536
                                  : sqrt(min(dot(p - vec2(0.0, 1.0), p - vec2(0.0, 1.0)), dot(p - 0.5 * max(p.x + p.y, 0.0), p - 0.5 * max(p.x + p.y, 0.0)))) * sign(p.x - p.y);
        p = vec2(abs(q.x), q.y + 0.62) * 0.80;
        m = p.x + p.y > 1.0 ? length(p - vec2(0.25, 0.75)) - 0.3536
                            : sqrt(min(dot(p - vec2(0.0, 1.0), p - vec2(0.0, 1.0)), dot(p - 0.5 * max(p.x + p.y, 0.0), p - 0.5 * max(p.x + p.y, 0.0)))) * sign(p.x - p.y);
        return vec2(smoothstep(0.02, -0.02, m), exp(-max(m, 0.0) * 9.0) * 0.4 * smoothstep(1.0, 0.7, r));
    }
    if (kind == 7) { vec2 p = abs(q); d = min(max(p.x - 0.72, p.y - 0.23), max(p.y - 0.72, p.x - 0.23)); return vec2(smoothstep(0.02, -0.02, d), exp(-max(d, 0.0) * 10.0) * 0.35 * smoothstep(1.0, 0.7, r)); }
    if (kind == 8) { vec2 p = abs(q); return vec2(step(max(p.x, p.y), 0.72), 0.0); }
    if (kind == 9) {   // vortex: a turning whirlpool of light around a dark eye
        float sw = a * 2.0 + 5.5 / (r + 0.18) - t * 3.2;
        float n = fx_noise(vec3(turn(2.6 / (r + 0.25) - t * 1.6) * q * 1.6, seed * 9.0 + t * 0.1)).r;
        float arms = pow(0.5 + 0.5 * sin(sw), 2.0);
        float ring = smoothstep(0.16, 0.42, r) * smoothstep(1.0, 0.55, r);
        return vec2((arms * 0.75 + 0.25) * smoothstep(0.32, 0.68, n) * ring * 1.5, exp(-abs(r - 0.42) * 7.0) * 0.45 * smoothstep(1.0, 0.8, r));
    }
    if (kind == 10) {   // feather
        vec2 p = q;
        p.x += 0.10 * p.y * p.y - 0.03;
        float w = 0.24 * sqrt(clamp((p.y + 0.62) * 1.4, 0.0, 1.0)) * sqrt(clamp(1.0 - p.y, 0.0, 1.0));
        float barb = 0.80 + 0.20 * sin((p.y - abs(p.x) * 1.2) * 70.0);
        float c = smoothstep(0.015, -0.02, abs(p.x) - w) * barb;
        return vec2(max(c, line(abs(p.x), 0.012) * step(abs(p.y), 0.95)), 0.0);
    }
    if (kind == 11) {   // crescent: a blade of light
        float o = length(q) - 0.92, i = length(q - vec2(0.34, 0.0)) - 0.84;
        d = max(o, -i);
        return vec2(smoothstep(0.02, -0.12, d), exp(-max(d, 0.0) * 12.0) * 0.5 * smoothstep(1.0, 0.92, r));
    }
    // a soft disc
    return vec2(smoothstep(1.0, 0.85, r), 0.0);
}

vec4 safe(vec4 c) { return clamp(c, vec4(0.0), vec4(120.0)); }   // one bad pixel would bloom over the whole picture
void main() {
    vec2 q_in = clamp(v_q, vec2(-1.0), vec2(1.0));   // on a sliver of a quad the card may read past its edge, and squared that is a blinding dot
    int base = v_i.x, look = v_i.y;
    vec3 col = v_color.rgb;
    float a = v_color.a, r = length(q_in);
    if (look == LOOK_DEBRIS) {
        vec3 n = normalize(v_x);
        float g = fx_noise(v_world * 40.0 + v_m.y * 20.0).g;
        o_color = safe(vec4(fx_lit(n) * col * (0.65 + 0.6 * g * P(17).z + 0.35 * (1.0 - P(17).z)), 1.0));
        float fog = 1.0 - exp(-u.ground_color.w * length(u.camera_pos.xyz - v_world));
        o_color.rgb = mix(o_color.rgb, u.fog_color.rgb * u.sky_zenith.w, fog);
        o_color *= 1.0 - smoothstep(1.0 - max(P(17).y, 0.01), 1.0, v_m.x);
        return;
    }
    if (look == LOOK_GLOW) {
        if (r >= 1.0) discard;
        float b = 1.0 - r * r;
        float glare = b * b / (1.0 + 34.0 * r * r), core = smoothstep(0.30, 0.0, r);   // falls away like light in the eye does
        o_color = safe(vec4((col * (glare * 0.75 + core * 0.55) + dot(col, vec3(0.3333)) * core * core * 0.35) * a * fx_soft(v_m.z * 0.5), 0.0));
        return;
    }
    if (look == LOOK_SPARK) {
        float along = q_in.y * 0.5 + 0.5;
        float w = 1.0 - abs(q_in.x);
        float tail = smoothstep(0.0, 0.85, along) * smoothstep(1.0, 0.92, along);
        float b = w * w * tail;
        o_color = safe(vec4(col * b * a + dot(col, vec3(0.3333)) * b * b * b * a * 0.7, 0.0));
        return;
    }
    if (look == LOOK_BOLT) {
        float y = q_in.y * 0.5 + 0.5, jag = P(17).z, seed = v_m.y * 57.0 + floor(v_down.w * 24.0) * 3.7;   // it jumps, it doesn't slide
        float path = 0.0, amp = 0.62 * jag, f = 2.5;
        for (int i = 0; i < 5; i++) { path += (lx_vnoise2(vec2(y * f, seed + float(i) * 9.1)) - 0.5) * 2.0 * amp; amp *= 0.52; f *= 2.3; }
        path *= smoothstep(0.0, 0.12, y) * mix(1.0, smoothstep(1.0, 0.7, y), 0.35);
        float d = abs(q_in.x - path);
        float thin = mix(0.030, 0.008, y);
        float core = thin / (d + thin * 0.6), glow = exp(-d * 9.0) * 0.07;
        // one or two forks
        float fy = 0.3 + 0.35 * v_m.w, fork = 0.0;
        if (jag > 0.05 && y > fy) {
            float go = (y - fy) * (v_m.w > 0.5 ? 0.9 : -0.9), p2 = path + go + (lx_vnoise2(vec2(y * 16.0, seed + 70.0)) - 0.5) * 0.22 * jag;
            fork = 0.007 / (abs(q_in.x - p2) + 0.007) * smoothstep(fy + 0.38, fy, y) * 0.55;
        }
        float ends = smoothstep(0.0, 0.02, y) * smoothstep(1.0, 0.75, y) * smoothstep(1.0, 0.8, abs(q_in.x));
        float b = (core * core * 0.8 + glow + fork * fork) * ends;
        o_color = safe(vec4((col * b + dot(col, vec3(0.3333)) * min(core * core, 2.0) * 0.6 * ends) * a, 0.0));
        return;
    }
    int kind = int(P(13).w);
    if (kind != 8 && r >= 1.0) discard;
    bool flat_down = int(P(13).y) == 1;
    float near = flat_down ? 1.0 : fx_soft(min(v_m.z * 0.25, 0.12));
    float t = v_down.w;
    if (kind == 6) {   // a bubble: a thin shiny skin with colours sliding over it
        float z = sqrt(max(1.0 - r * r, 0.0));
        vec3 n = normalize(v_x * q_in.x + v_y * q_in.y + normalize(cross(v_x, v_y)) * z);
        float rim = pow(1.0 - z, 2.2);
        float film = fx_noise(n * 0.9 + vec3(0.0, t * 0.12, v_m.y * 9.0)).r * 2.2 + z * 1.5;
        vec3 irid = 0.55 + 0.45 * cos(TAU * (film + vec3(0.0, 0.33, 0.67)));
        vec3 rr = reflect(normalize(v_world - u.camera_pos.xyz), n);
        vec3 sky = lx_sky_radiance(rr);
        vec3 h = normalize(-u.sun_dir.xyz - normalize(v_world - u.camera_pos.xyz));
        float spec = pow(max(dot(n, h), 0.0), 400.0) * 12.0 + pow(max(1.0 - length(q_in - vec2(-0.38, 0.42)) * 6.5, 0.0), 2.0) * 0.8;
        vec3 c = (sky * (0.10 + 0.9 * rim) * mix(vec3(1.0), irid * 1.4, 0.75) + irid * rim * 0.25 * (v_up.rgb + v_lamp + 0.05)) * col + (u.sun_color.rgb * v_sun + 0.4 * v_up.rgb) * spec;
        o_color = safe(vec4(c * a * near, rim * 0.35 * a));
        return;
    }
    vec2 s = shape(kind, q_in, r, t, v_m.y);
    if (P(14).w <= 1.0) {   // it doesn't shine: a leaf, a petal, a snowflake, lit like anything else
        float c = clamp(s.x, 0.0, 1.0) * a * near;
        if (c < 0.004) discard;
        vec3 n = normalize(cross(v_x, v_y));
        if (dot(n, u.camera_pos.xyz - v_world) < 0.0) n = -n;
        vec3 e = fx_lit(n) + v_sun * max(-dot(n, -u.sun_dir.xyz), 0.0) * 0.45;   // some light comes through a leaf
        o_color = safe(vec4(e * col * (0.55 + 0.45 * clamp(s.x, 0.0, 1.0)) * c, c));
    } else {
        float c = s.x + s.y;
        o_color = safe(vec4((col * c * 0.62 + dot(col, vec3(0.3333)) * s.x * s.x * 0.10) * a * near, clamp(s.x, 0.0, 1.0) * a * near * 0.25));
    }
}
