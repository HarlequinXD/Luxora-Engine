// Where a particle is, worked out from its number and the time alone. Nothing is remembered from frame to frame, so
// there is no particle memory, no update pass and nothing to wait for: one thousand cost what their pixels cost.
uint fx_pcg(uint v) { v = v * 747796405u + 2891336453u; uint w = ((v >> ((v >> 28u) + 4u)) ^ v) * 277803737u; return (w >> 22u) ^ w; }
vec4 fx_rnd(uint id, uint salt, float seed) {
    uint a = fx_pcg(id + fx_pcg(salt * 7919u + uint(seed)));
    uint b = fx_pcg(a), c = fx_pcg(b), e = fx_pcg(c);
    return vec4(a >> 8u, b >> 8u, c >> 8u, e >> 8u) * (1.0 / 16777216.0);
}
vec3 fx_rotate(vec4 q, vec3 v) { return v + 2.0 * cross(q.xyz, cross(q.xyz, v) + q.w * v); }

struct FxP {
    vec3 pos, vel;
    float birth, age, life, stuck;   // stuck: seconds since it hit the floor and stayed there (< 0: it didn't)
    uint id;
};
struct FxBorn { float birth, life; uint id; bool ok; };

// the newest particle in a slot by time t (back 1: the one before it)
FxBorn fx_born(int base, float slot, float t, float back) {
    vec4 p0 = P(0), p1 = P(1), p2 = P(2), p3 = P(3);
    FxBorn r;
    r.ok = false;
    float delay = p3.y, lasts = p3.x, tm = min(t, p0.z);
    if (p1.y < 0.5) {   // a stream: one every p1.z seconds
        if (lasts > 0.0) tm = min(tm, delay + lasts);
        float newest = floor((tm - delay) / p1.z);
        float m = newest - mod(newest - slot, p1.x) - back * p1.x;
        if (m < 0.0) return r;
        r.birth = delay + m * p1.z;
        r.id = uint(m);
        r.ok = true;
    } else {   // bursts of p2.z, every p2.w seconds
        float n = p2.z, b = floor(slot / n), i = slot - b * n, k = b;
        if (p2.w > 0.0) {
            float newest = floor((tm - delay) / p2.w), slots = p1.x / n;
            k = newest - mod(newest - b, slots) - back * slots;
        } else k -= back;
        if (k < 0.0) return r;
        r.id = uint(k) * uint(n) + uint(i);
        r.birth = delay + k * p2.w + lasts * fx_rnd(r.id, 9u, p0.w).x;
        r.ok = r.birth <= tm;
    }
    r.life = p2.x * (1.0 - p2.y * fx_rnd(r.id, 0u, p0.w).x);
    return r;
}

// the effect's own place at a moment in the past (it may have moved since)
void fx_emitter(int base, float t, out vec3 pos, out vec4 rot) {
    vec4 p18 = P(18);
    pos = P(19).xyz;
    rot = P(20);
    int n = int(p18.y);
    if (n < 2 || P(19).w > 0.5) return;
    int h = int(P(22).x);
    if (t >= p18.w) {   // since the last note of where it was
        float k = clamp((t - p18.w) / max(P(0).x - p18.w, 1e-4), 0.0, 1.0);
        pos = mix(fx.d[h].xyz, pos, k);
        vec4 q = fx.d[h + 1];
        rot = normalize(mix(q * sign(dot(q, rot) + 1e-6), rot, k));
        return;
    }
    float f = min((p18.w - t) / p18.z, float(n) - 1.001);
    int i = int(f);
    float k = f - float(i);
    pos = mix(fx.d[h + i * 2].xyz, fx.d[h + i * 2 + 2].xyz, k);
    vec4 a = fx.d[h + i * 2 + 1], b = fx.d[h + i * 2 + 3];
    rot = normalize(mix(a, b * sign(dot(a, b) + 1e-6), k));
}

bool p1_burst(int base) { return P(1).y > 0.5; }
struct FxStart { vec3 at, v, o; vec4 rot; bool own; };

FxStart fx_start(int base, uint id, float birth, bool own, vec3 origin) {
    vec4 p0 = P(0), p4 = P(4), p5 = P(5), p6 = P(6), p7 = P(7), p8 = P(8);
    vec4 r = fx_rnd(id, 1u, p0.w), q = fx_rnd(id, 2u, p0.w);
    if (int(P(13).z) == LOOK_LIQUID) {   // liquid flies in strands: a dozen drops share a way out but not a speed, so they draw a thread that snaps
        uint strand = p1_burst(base) ? id / 12u : id / 9u;
        vec4 rs = fx_rnd(strand, 11u, p0.w), qs = fx_rnd(strand, 12u, p0.w);
        float loose = 0.10 + 0.25 * qs.w;
        r = int(p4.x) == 0 ? rs : fract(rs + (r - 0.5) * 0.45);
        q = vec4(clamp(mix(qs.x, q.x, loose), 0.0, 1.0), fract(qs.y + (q.y - 0.5) * loose * 0.35), p1_burst(base) ? (float(id % 12u) + 0.6 * q.z) / 12.0 : mix(qs.z, q.z, 0.65), q.w);
    }
    FxStart s;
    s.own = own;
    s.o = origin;
    s.rot = vec4(0.0, 0.0, 0.0, 1.0);
    if (own) fx_emitter(base, birth, s.o, s.rot);
    vec3 p = vec3(0.0);
    int area = int(p4.x);
    bool shell = p5.w > 0.5;
    float a = r.x * TAU;
    if (area == 1) p = vec3(cos(a), 0.0, sin(a)) * (shell ? 1.0 : sqrt(r.y)) * p4.yzw;
    else if (area == 4) p = vec3(cos(a), 0.0, sin(a)) * p4.yzw;
    else if (area == 2) {
        float z = r.y * 2.0 - 1.0, c = sqrt(max(1.0 - z * z, 0.0));
        p = vec3(cos(a) * c, z, sin(a) * c) * (shell ? 1.0 : pow(r.z, 0.3333)) * p4.yzw;
    } else if (area == 3) {
        p = (r.xyz * 2.0 - 1.0);
        if (shell) { vec3 m = abs(p); p /= max(max(m.x, max(m.y, m.z)), 1e-3); }
        p *= p4.yzw;
    }
    vec3 around = p;
    int path = int(p6.x);
    if (path > 0) {   // the source itself travels
        float arms = max(p7.x, 1.0), turn = birth * p6.z * TAU + mod(float(id), arms) / arms * TAU, R = p6.y;
        if (path == 1) p += vec3(cos(turn), 0.0, sin(turn)) * R;
        else if (path == 2) {
            float up = fract(birth * abs(p6.z) / 3.0);
            p += vec3(cos(turn) * R, up * p6.w, sin(turn) * R);
        } else if (path == 3) p += vec3(sin(turn), 0.35 * sin(turn * 2.0 + 0.6), sin(turn) * cos(turn)) * R;
        else p += vec3(sin(turn) + 0.6 * sin(turn * 2.3 + 1.0), 0.7 * sin(turn * 1.7 + 2.0), cos(turn * 0.9) + 0.6 * sin(turn * 1.9 + 4.0)) * R * 0.65;
    }
    vec3 dir = dot(p8.xyz, p8.xyz) > 1e-6 ? normalize(p8.xyz) : vec3(0.0, 1.0, 0.0);
    if (p7.w > 0.0) {   // somewhere in a cone around it
        float c = mix(1.0, cos(p7.w), q.x), sn = sqrt(max(1.0 - c * c, 0.0)), b = q.y * TAU;
        vec3 x = normalize(cross(abs(dir.y) < 0.9 ? vec3(0.0, 1.0, 0.0) : vec3(1.0, 0.0, 0.0), dir)), y = cross(dir, x);
        dir = dir * c + (x * cos(b) + y * sin(b)) * sn;
    }
    if (p8.w > 0.0 && dot(around, around) > 1e-8) dir = normalize(mix(dir, normalize(around), p8.w) + 1e-5);
    s.at = p + p5.xyz;
    s.v = dir * p7.y * (1.0 - p7.z * q.z);
    return s;
}

// t: the effect's time then
vec3 fx_place(int base, FxStart s, float birth, float age, float life, float radius, out float stuck) {
    vec4 p9 = P(9), p10 = P(10), p11 = P(11);
    float scale = P(21).x, k = p9.y;
    stuck = -1.0;
    // the floor first: the up-and-down flight is solved bounce by bounce
    float slide = age, floor_y = -1.0;
    vec3 v0 = fx_rotate(s.rot, s.v) * scale, at0 = s.o + fx_rotate(s.rot, s.at * scale);
    bool floored = p10.w > 0.5 && p11.w > -1e8 && p9.x > 0.01;
    if (floored) {
        float g = p9.x * scale, h = max(at0.y - p11.w - radius, 0.0), vy = v0.y, a = age, grip = 1.0, y = 0.0;
        slide = 0.0;
        for (int i = 0; i < 5; i++) {
            float hit = (vy + sqrt(max(vy * vy + 2.0 * g * h, 0.0))) / g;
            if (a <= hit) { y = h + vy * a - 0.5 * g * a * a; slide += a * grip; break; }
            if (p10.w > 1.5) { stuck = a - hit; slide += hit; break; }
            slide += hit * grip;
            a -= hit;
            vy = (g * hit - vy) * P(18).x;
            h = 0.0;
            grip *= 0.35 + 0.55 * P(18).x;
            if (vy < 0.15) break;
        }
        floor_y = p11.w + radius + y;
    }
    float e = k > 1e-3 ? (1.0 - exp(-k * slide)) / k : slide;
    float fall = k > 1e-3 ? (slide - e) / k : 0.5 * slide * slide;
    vec3 lp = s.at + s.v * e;
    float uu = clamp(age / life, 0.0, 1.0);
    float pull = mix(1.0, p10.z, uu * uu * (3.0 - 2.0 * uu));
    lp.xz *= pull;
    int area = int(P(4).x);
    if (area == 2 || area == 3) lp.y = mix(P(5).y, lp.y, pull);
    if (p10.y != 0.0) { float a = p10.y * TAU * age, c = cos(a), n = sin(a); lp.xz = vec2(c * lp.x - n * lp.z, n * lp.x + c * lp.z); }
    vec3 w = s.o + fx_rotate(s.rot, lp * scale);
    w.y -= p9.x * fall * scale;
    float kw = max(k, 0.6);
    w += p11.xyz * (slide - (1.0 - exp(-kw * slide)) / kw);
    if (p9.z > 0.0) {   // carried by swirling air: every particle near a place is pushed the same way there
        float amp = p9.z * scale * slide / sqrt(1.0 + slide);
        vec3 c = w / (p9.w * scale) - vec3(0.0, 0.7 * p10.x * (birth + age), 0.0);
        w += textureLod(u_curl, c * 0.25, 0.0).xyz * amp;
    }
    if (floored) w.y = max(floor_y, p11.w + radius);
    return w;
}

void fx_finish(int base, FxStart s, float want_vel, inout FxP p) {
    float r = min(P(12).x, 0.2) * P(21).x * 0.4;
    p.pos = fx_place(base, s, p.birth, p.age, p.life, r, p.stuck);
    p.vel = vec3(0.0);
    if (want_vel > 0.0) {
        float st, h = 0.012;
        p.vel = (p.pos - fx_place(base, s, p.birth, max(p.age - h, 0.0), p.life, r, st)) / h;
    }
}

// Layers can come out of each other's particles (a rocket, the stars it bursts into, the trails they leave): the
// partner's particle is worked out the same way, at the moment this one left it.
#define FX_LEVEL(NAME, PARTNER)                                                                                             \
bool NAME(int base, float slot, float t, bool ended, float want_vel, out FxP p) {                                           \
    vec4 p2 = P(2), p3 = P(3);                                                                                              \
    float seed = P(0).w;                                                                                                    \
    int pb = int(p3.z);                                                                                                     \
    vec3 origin = vec3(0.0);                                                                                                \
    FxP q;                                                                                                                  \
    if (pb >= 0 && p3.w > 1.5) {                                                                                            \
        float ps = floor(slot / p2.z), i = slot - ps * p2.z;                                                                \
        if (!PARTNER(pb, ps, t, true, 0.0, q)) return false;                                                                \
        p.id = q.id * 1031u + uint(i);                                                                                      \
        vec4 r = fx_rnd(p.id, 0u, seed);                                                                                    \
        p.birth = q.birth + q.life + p3.x * r.y;                                                                            \
        p.life = p2.x * (1.0 - p2.y * r.x);                                                                                 \
        origin = q.pos;                                                                                                     \
    } else {                                                                                                                \
        FxBorn b = fx_born(base, slot, t, 0.0);                                                                             \
        if (ended && b.ok && b.birth + b.life > t) b = fx_born(base, slot, t, 1.0);                                         \
        if (!b.ok) return false;                                                                                            \
        p.id = b.id; p.birth = b.birth; p.life = b.life;                                                                    \
        if (pb >= 0) {                                                                                                      \
            float ps = floor(fx_rnd(p.id, 5u, seed).x * fx.d[pb + 1].x);                                                    \
            if (!PARTNER(pb, ps, b.birth, false, 0.0, q)) return false;                                                     \
            origin = q.pos;                                                                                                 \
        }                                                                                                                   \
    }                                                                                                                       \
    p.age = ended ? p.life : t - p.birth;                                                                                   \
    if (p.age < 0.0 || p.age > p.life) return false;                                                                        \
    if (ended && p.birth + p.life > t) return false;                                                                        \
    fx_finish(base, fx_start(base, p.id, p.birth, pb < 0, origin), want_vel, p);                                            \
    return true;                                                                                                            \
}
bool fx_none(int base, float slot, float t, bool ended, float want_vel, out FxP p) { return false; }
FX_LEVEL(fx_first, fx_none)
FX_LEVEL(fx_second, fx_first)
FX_LEVEL(fx_at, fx_second)
