#version 450
// Every kind of particle: works out where it is and what it looks like, lights it once (not once per pixel), and
// turns its quad (or little box) to face the right way. No vertex buffers: four corners share one particle.
#pragma lx_common
#pragma lx_include fx_common.glsl
#pragma lx_include gi_common.glsl
#pragma lx_include fx_motion.glsl
layout(location = 0) out vec3 v_world;
layout(location = 1) out vec2 v_q;
layout(location = 2) out vec4 v_color;
layout(location = 3) out vec4 v_m;      // life gone 0..1, its own random number, size (m), seconds stuck to the floor (< 0 flying)
layout(location = 4) out vec4 v_up;     // light from above; w metres in front of the eye
layout(location = 5) out vec4 v_down;   // from below; w how far it has fallen apart (age, s)
layout(location = 6) out vec3 v_sun;
layout(location = 7) out vec3 v_lamp;   // lamps and fires, all together
layout(location = 8) out vec3 v_lamp_dir;
layout(location = 9) flat out ivec2 v_i;   // first row, look
layout(location = 10) out vec3 v_x;     // the quad's axes in the world (debris: its face's normal in v_x)
layout(location = 11) out vec3 v_y;

void lights(vec3 p, float lin) {
    vec3 up = u.sky_zenith.rgb * u.sky_zenith.w * PI, down = u.ground_color.rgb * u.sky_zenith.w * PI;
    if (u.gi_origin.w > 0.5) {
        vec3 g = (p - u.gi_origin.xyz) / u.gi_cell.xyz, edge = min(g, u.gi_res.xyz - g);
        float cover = clamp(min(min(edge.x, edge.y), edge.z) - 0.5, 0.0, 1.0);
        if (cover > 0.0) {
            GiSH sh = gi_gather(p, vec3(0.0, 0.001, 0.0));
            up = mix(up, gi_eval(sh, vec3(0.0, 1.0, 0.0)), cover);
            down = mix(down, gi_eval(sh, vec3(0.0, -1.0, 0.0)), cover);
        }
    }
    if (u.sky_misc.z > 0.0) up += vec3(0.7, 0.75, 0.9) * u.sky_misc.z * 1.5;
    v_up.rgb = up / PI;
    v_down.rgb = down / PI;
    v_sun = u.sun_color.w > 0.5 ? u.sun_color.rgb * fx_sun_shadow(p, lin) / PI : vec3(0.0);
    vec3 sum = vec3(0.0), dir = vec3(0.0);
    for (int i = 0; i < u.counts.x; i++) {
        LxLightData L = u.lights[i];
        vec3 to = L.pos_range.xyz - p;
        float d2 = max(dot(to, to), 0.02), win = clamp(1.0 - pow(d2 / (L.pos_range.w * L.pos_range.w), 2.0), 0.0, 1.0);
        float att = win * win / (d2 + 0.25);   // a fire is a cloud of light, not a point: what's in it isn't blinded
        to *= inversesqrt(d2);
        if (mod(L.color_type.w, 10.0) > 1.5) att *= smoothstep(L.dir_cos.w, mix(L.dir_cos.w, 1.0, 0.25), dot(-to, normalize(L.dir_cos.xyz)));
        vec3 c = L.color_type.rgb * att / PI;
        sum += c;
        dir += to * dot(c, vec3(0.3333));
    }
    v_lamp = min(sum, vec3(40.0));
    float dl = length(dir);
    v_lamp_dir = dl > 1e-6 ? dir / dl : vec3(0.0, 1.0, 0.0);
}

void main() {
    int base = pc.a.x;
    vec4 p0 = P(0), p1 = P(1), p12 = P(12), p13 = P(13), p14 = P(14), p15 = P(15), p16 = P(16), p17 = P(17), p21 = P(21);
    int look = int(p13.z);
    int per = look == LOOK_DEBRIS ? 24 : 4;
    int j = gl_VertexIndex / per, corner = gl_VertexIndex & 3, face = (gl_VertexIndex % per) >> 2;
    v_world = vec3(0.0); v_q = vec2(0.0); v_color = vec4(0.0); v_m = vec4(0.0); v_up = vec4(0.0); v_down = vec4(0.0);
    v_sun = v_lamp = vec3(0.0); v_lamp_dir = v_x = v_y = vec3(0.0, 1.0, 0.0);
    v_i = ivec2(base, look);
    gl_Position = vec4(0.0, 0.0, 2.0, 1.0);   // nothing to see, unless it turns out there is
    float slot = float(j);
    if (p1.y < 0.5) slot = mod(floor((min(p0.x, p0.z) - P(3).y) / p1.z) + 1.0 + slot, p1.x);   // oldest first: the order never jumps
    FxP p;
    bool moving = p12.w > 0.0 || look == LOOK_SPARK || look == LOOK_LIQUID;
    if (!fx_at(base, slot, p0.x, false, moving ? 1.0 : 0.0, p)) return;
    vec4 r = fx_rnd(p.id, 3u, p0.w), r2 = fx_rnd(p.id, 4u, p0.w);
    if (r2.w > p21.y) return;   // far away: fewer, a little bigger
    if (int(P(10).w) == 3 && p.stuck >= 0.0) return;
    float k = clamp(p.age / p.life, 0.0, 1.0);
    float grow = look == LOOK_SMOKE || look == LOOK_HAZE || look == LOOK_SHAPE ? 1.0 - (1.0 - k) * (1.0 - k) : k;
    float some = look == LOOK_LIQUID ? mix(1.0, 0.22 + 1.15 * r.x * r.x * r.x, p12.z) : 1.0 - p12.z * r.x;   // liquid: many tiny drops, a few big ones
    float size = mix(p12.x, p12.y, grow) * some * p21.x * p21.z;
    vec3 col = k < 0.5 ? mix(p14.rgb, p15.rgb, k * 2.0) : mix(p15.rgb, p16.rgb, k * 2.0 - 1.0);
    float a = p15.w;
    if (p17.x > 0.0) a *= smoothstep(0.0, p17.x, k);
    if (p17.y > 0.0) a *= 1.0 - smoothstep(1.0 - p17.y, 1.0, k);
    if (p16.w > 0.0) {
        float tw = sin(p.age * (9.0 + 14.0 * r.y) + r.z * 40.0) * sin(p.age * (5.0 + 9.0 * r.w) + r.x * 40.0);
        a *= mix(1.0, clamp(tw * tw * 2.2, 0.0, 1.0), p16.w);
    }
    if (size <= 0.0 || a <= 0.002) return;
    vec3 fwd = -vec3(u.view[0][2], u.view[1][2], u.view[2][2]);
    vec3 right = vec3(u.view[0][0], u.view[1][0], u.view[2][0]), up = vec3(u.view[0][1], u.view[1][1], u.view[2][1]);
    float lin = dot(p.pos - u.camera_pos.xyz, fwd);
    bool persp = u.proj[3][3] < 0.5;
    if (persp && lin < 0.02) return;
    float px = size * pc.b.z / (persp ? lin : 1.0);   // its half size in pixels
    // never thinner than a pixel: it would sparkle in and out. It dims instead.
    float least = look == LOOK_LIQUID ? 1.1 : 0.8;
    if (px < least && look != LOOK_BOLT) { a *= look == LOOK_SPARK ? px / least : (px * px) / (least * least); size *= least / max(px, 1e-4); if (a < 0.002) return; }
    if (persp && (look == LOOK_SMOKE || look == LOOK_FLAME || look == LOOK_HAZE)) {   // don't fill the screen with one puff
        a *= smoothstep(0.25, 1.3, lin / size);
        if (a <= 0.002) return;
    }
    vec2 c = vec2(corner == 1 || corner == 2 ? 1.0 : -1.0, corner >= 2 ? 1.0 : -1.0);
    vec3 X = right, Y = up, world;
    float speed = length(p.vel);
    float ang = r.w * TAU + p13.x * TAU * p.age * (r.y < 0.5 ? -1.0 : 1.0);
    int facing = int(p13.y);
    if (look == LOOK_DEBRIS) {
        // a small uneven box, tumbling; it lies still once it has come to rest
        float tum = p13.x * TAU * min(p.age, 1.2) * (0.5 + r.y);
        vec3 ax = normalize(r2.xyz * 2.0 - 1.0 + 1e-3);
        vec4 q = normalize(vec4(ax * sin(tum * 0.5 + r.w * 3.0), cos(tum * 0.5 + r.w * 3.0)));
        vec3 half_size = size * 0.5 * vec3(0.55 + 0.45 * r.z, 0.35 + 0.65 * r.y, 0.5 + 0.5 * r.w);
        vec3 n = face == 0 ? vec3(1, 0, 0) : face == 1 ? vec3(-1, 0, 0) : face == 2 ? vec3(0, 1, 0) : face == 3 ? vec3(0, -1, 0) : face == 4 ? vec3(0, 0, 1) : vec3(0, 0, -1);
        vec3 t = abs(n.y) > 0.5 ? vec3(1, 0, 0) : vec3(0, 1, 0), b = cross(n, t);
        // corners pushed in unevenly: a chip of stone, not a dice
        vec3 cp = n + t * c.x + b * c.y;
        cp *= 0.72 + 0.28 * fract(sin(dot(cp, vec3(12.9, 78.2, 37.7)) + r.x * 50.0) * 437.5);
        world = p.pos + fx_rotate(q, cp * half_size);
        X = fx_rotate(q, n);
        if (dot(X, u.camera_pos.xyz - p.pos) < 0.0 && dot(X, u.camera_pos.xyz - world) < 0.0) return;
        Y = fx_rotate(q, t);
        v_q = c;
    } else if (look == LOOK_BOLT) {   // from its place, out along its direction
        vec3 d = fx_rotate(P(20), normalize(P(8).xyz + 1e-5));
        vec4 h = fx_rnd(p.id, 6u, p0.w);
        float cs = mix(1.0, cos(P(7).w), h.x), sn = sqrt(max(1.0 - cs * cs, 0.0)), b = h.y * TAU;
        vec3 x = normalize(cross(abs(d.y) < 0.9 ? vec3(0, 1, 0) : vec3(1, 0, 0), d)), y = cross(d, x);
        d = d * cs + (x * cos(b) + y * sin(b)) * sn;
        float len = p12.w * p21.x * (1.0 - p12.z * h.z);
        vec3 mid = p.pos + d * len * 0.5;
        vec3 side = cross(d, u.camera_pos.xyz - mid);
        side = dot(side, side) > 1e-8 ? normalize(side) : right;
        X = side; Y = d;
        world = p.pos + d * len * (c.y * 0.5 + 0.5) + side * size * c.x;
        v_q = vec2(c.x, c.y);
        size = len;
    } else if (look == LOOK_LIQUID && p.stuck >= 0.0) {   // it hit the floor: a splat, spreading
        float s = size * (1.15 + 1.35 * (1.0 - exp(-p.stuck * 9.0)));
        float cs = cos(ang), sn = sin(ang);
        X = vec3(cs, 0.0, sn); Y = vec3(-sn, 0.0, cs);
        float flatness = 0.7 + 0.6 * r.z;
        world = vec3(p.pos.x, P(11).w + 0.006 + 0.004 * r.x, p.pos.z) + X * c.x * s * flatness + Y * c.y * s / flatness;
        v_q = c;
        size = s;
    } else if ((look == LOOK_SPARK || look == LOOK_LIQUID || look == LOOK_FLAME || look == LOOK_GLOW) && speed * p12.w > size * 0.15) {
        vec3 d = p.vel / max(speed, 1e-5), to = normalize(u.camera_pos.xyz - p.pos);
        vec3 side = cross(d, to);
        side = dot(side, side) > 1e-7 ? normalize(side) : right;
        vec3 along = cross(to, side);
        along *= sign(dot(along, d) + 1e-6);
        float len = size + min(speed * p12.w, size * 40.0) * abs(dot(along, d)) * 0.5;
        if (look == LOOK_LIQUID && p1.y > 0.5) {   // while a strand is being pulled apart its drops are threads; then they snap and round up
            float gap = P(7).y * P(7).z / 12.0 * p.age * p21.x * abs(dot(along, d)), whole = 1.0 - smoothstep(0.10, 0.42, p.age + r.y * 0.18);
            float pulled = min(gap * 0.75, size * 9.0) * whole;
            len += pulled;
            size *= inversesqrt(1.0 + pulled / size * 0.8);
        }
        X = side; Y = along;
        world = p.pos + side * c.x * size + along * (c.y * len - (len - size) * 0.8);
        v_q = c;
    } else {
        float cs = cos(ang), sn = sin(ang);
        bool turns = look != LOOK_FLAME && look != LOOK_LIQUID && !(look == LOOK_SHAPE && p13.x == 0.0 && facing != 3 && int(p13.w) != 4);
        if (facing == 1) { X = vec3(1, 0, 0); Y = vec3(0, 0, -1); X = fx_rotate(P(20), X); Y = fx_rotate(P(20), Y); }
        else if (facing == 2) { Y = vec3(0, 1, 0); vec3 s = cross(Y, u.camera_pos.xyz - p.pos); X = dot(s, s) > 1e-8 ? normalize(s) : right; }
        else if (facing == 3) {
            vec3 ax = normalize(r2.xyz * 2.0 - 1.0 + 1e-3);
            float t2 = p.age * TAU * (0.25 + abs(p13.x)) * (0.6 + 0.8 * r.y) + r.z * 9.0;
            vec4 q = vec4(ax * sin(t2 * 0.5), cos(t2 * 0.5));
            X = fx_rotate(q, vec3(1, 0, 0)); Y = fx_rotate(q, vec3(0, 1, 0));
        }
        if (turns) { vec3 x = X * cs + Y * sn; Y = Y * cs - X * sn; X = x; }
        world = p.pos + (X * c.x + Y * c.y) * size;
        v_q = c;
    }
    v_world = world;
    v_x = X;
    v_y = Y;
    v_color = vec4(col * p14.w, a);
    if (look == LOOK_SMOKE || look == LOOK_LIQUID || look == LOOK_DEBRIS || (look == LOOK_SHAPE && p14.w <= 1.0)) {
        lights(p.pos, lin);
        v_color.rgb = col;
    }
    v_m = vec4(k, r.y, size, look == LOOK_LIQUID ? p.stuck : r2.x);
    v_up.w = dot(world - u.camera_pos.xyz, fwd);
    v_down.w = p.age;
    gl_Position = lx_to_vulkan(u.view_proj * vec4(world, 1.0));
}
