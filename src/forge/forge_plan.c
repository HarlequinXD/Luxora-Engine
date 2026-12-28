/* Lux Forge: buildings.
 *
 * A Building is a plan, not a mesh: on each storey, points on the ground, walls between them, and what's in the walls
 * (doorways, windows), plus stairs and a few choices about trims and the roof. lx_forge_build_plan() makes the whole
 * mesh from it, afresh after every change, so nothing is ever cut into and lost.
 *
 * Where walls meet, the corner is worked out once, where their sides cross, and everything that turns the corner
 * (the walls, skirting, cornice, the roof's edge) uses that crossing at its own distance out, so it all meets. Each
 * storey's walls are one watertight solid with the openings left out of it; trims and slabs are solids of their own.
 *
 * What would come out wrong isn't allowed in: openings keep clear of corners and of each other, trims included, and
 * lx_forge_plan_problem() says why a plan can't be built (the editor then keeps the last one that could).
 *
 * Working in the plan, a point is (x, -z): seen from above, with angles counter-clockwise. */
#include "forge_internal.h"

#define GAP 0.04f             /* between the trims of two openings, and between a trim and a corner */
#define SLAB 0.25f            /* the floor between storeys */
#define FLOOR_UP 0.02f        /* the ground floor's surface over the ground */
#define MIN_ANGLE 0.42f       /* sine of the sharpest corner two walls may make (25 degrees) */
#define ARC 12
#define LANDING 0.75f         /* clear floor before and after stairs */

/* ================================================================ 2D */
static LxVec2 v2(float x, float y) { LxVec2 r = {x, y}; return r; }
static LxVec2 add(LxVec2 a, LxVec2 b) { return v2(a.x + b.x, a.y + b.y); }
static LxVec2 sub(LxVec2 a, LxVec2 b) { return v2(a.x - b.x, a.y - b.y); }
static LxVec2 mad(LxVec2 a, LxVec2 d, float t) { return v2(a.x + d.x * t, a.y + d.y * t); }
static float dot(LxVec2 a, LxVec2 b) { return a.x * b.x + a.y * b.y; }
static float cross(LxVec2 a, LxVec2 b) { return a.x * b.y - a.y * b.x; }
static float len(LxVec2 a) { return sqrtf(dot(a, a)); }
static LxVec2 norm(LxVec2 a) { float l = len(a); return l > 1e-9f ? v2(a.x / l, a.y / l) : v2(1, 0); }
static LxVec2 left_of(LxVec2 d) { return v2(-d.y, d.x); }
static LxVec3 up3(LxVec2 p, float y) { return lx_v3(p.x, y, -p.y); }
static float seg_point(LxVec2 p, LxVec2 a, LxVec2 b) {
    LxVec2 d = sub(b, a);
    float l2 = dot(d, d), t = l2 > 0 ? lx_clampf(dot(sub(p, a), d) / l2, 0, 1) : 0;
    return len(sub(p, mad(a, d, t)));
}
static bool seg_cross(LxVec2 a, LxVec2 b, LxVec2 c, LxVec2 d, float *ta, float *tc) {
    LxVec2 r = sub(b, a), s = sub(d, c);
    float den = cross(r, s);
    if (fabsf(den) < 1e-7f * len(r) * len(s) + 1e-12f) return false;
    *ta = cross(sub(c, a), s) / den;
    *tc = cross(sub(c, a), r) / den;
    return *ta >= 0 && *ta <= 1 && *tc >= 0 && *tc <= 1;
}
static float seg_seg(LxVec2 a, LxVec2 b, LxVec2 c, LxVec2 d) {
    float t, u;
    if (seg_cross(a, b, c, d, &t, &u)) return 0;
    return lx_minf(lx_minf(seg_point(a, c, d), seg_point(b, c, d)), lx_minf(seg_point(c, a, b), seg_point(d, a, b)));
}
static float poly_area(const LxVec2 *p, int n) {
    float a = 0;
    for (int i = 0; i < n; i++) a += cross(p[i], p[(i + 1) % n]);
    return a * 0.5f;
}
static bool poly_has(const LxVec2 *p, int n, LxVec2 q) {
    bool in = false;
    for (int i = 0, j = n - 1; i < n; j = i++)
        if ((p[i].y > q.y) != (p[j].y > q.y) && q.x < (p[j].x - p[i].x) * (q.y - p[i].y) / (p[j].y - p[i].y) + p[i].x) in = !in;
    return in;
}

/* ================================================================ the plan */
LxVec2 lx_forge_node_at(const LxForgePlan *p, int n) { return v2(p->nodes[n].x, -p->nodes[n].z); }
#define NODE(n) lx_forge_node_at(p, n)
int lx_forge_wall_level(const LxForgePlan *p, int w) { return p->nodes[p->walls[w].a].level; }
float lx_forge_wall_length(const LxForgePlan *p, int w) { return len(sub(NODE(p->walls[w].b), NODE(p->walls[w].a))); }
/* how high a storey's walls start; `levels` gives the top of the last one's ceiling */
float lx_forge_level_base(const LxForgePlan *p, int level) {
    float y = 0;
    for (int i = 0; i < level && i < p->levels; i++) y += p->heights[i] + SLAB;
    return y;
}

void lx_forge_plan_free(LxForgePlan *p) {
    if (!p) return;
    lx_free(p->nodes); lx_free(p->walls); lx_free(p->openings); lx_free(p->stairs);
    lx_free(p);
}
#define DUP(v, n) do { d->v = s->n ? lx_alloc(sizeof *d->v * (size_t)s->n) : NULL; if (s->n) memcpy(d->v, s->v, sizeof *d->v * (size_t)s->n); } while (0)
LxForgePlan *lx_forge_plan_copy(const LxForgePlan *s) {
    if (!s) return NULL;
    LxForgePlan *d = lx_alloc(sizeof *d);
    *d = *s;
    DUP(nodes, node_count); DUP(walls, wall_count); DUP(openings, opening_count); DUP(stairs, stair_count);
    d->node_cap = d->node_count; d->wall_cap = d->wall_count; d->opening_cap = d->opening_count; d->stair_cap = d->stair_count;
    return d;
}
LxForgePlan *lx_forge_plan_new(void) {
    LxForgePlan *p = lx_calloc(1, sizeof *p);
    p->levels = 1;
    for (int i = 0; i < LX_FORGE_LEVELS; i++) p->heights[i] = 2.8f;
    p->thickness = 0.2f;
    p->trim_width = 0.1f;
    p->skirting = 0.12f;
    p->cornice = 0.08f;
    p->plinth = 0.3f;
    p->trims = p->floors = p->bars = p->rails = true;
    p->panes = false;
    p->roof = LX_FORGE_ROOF_FLAT;
    return p;
}

static int node_near(const LxForgePlan *p, LxVec2 at, int level, float d) {
    int best = -1;
    for (int i = 0; i < p->node_count; i++) {
        float l = len(sub(NODE(i), at));
        if (p->nodes[i].level == level && l < d) { d = l; best = i; }
    }
    return best;
}
static int node_add(LxForgePlan *p, LxVec2 at, int level) {
    int n = node_near(p, at, level, 0.02f);
    if (n >= 0) return n;
    LxForgeNode k = {at.x, -at.y, level};
    LX_VEC_PUSH(p->nodes, p->node_count, p->node_cap, k);
    return p->node_count - 1;
}
/* wall w becomes a .. n, with a new wall n .. b that takes the openings past n */
static void wall_split(LxForgePlan *p, int w, int n) {
    LxForgeWall k = p->walls[w];
    if (n == k.a || n == k.b) return;
    float d = len(sub(NODE(n), NODE(k.a)));
    p->walls[w].b = n;
    k.a = n;
    LX_VEC_PUSH(p->walls, p->wall_count, p->wall_cap, k);
    for (int i = 0; i < p->opening_count; i++) {
        LxForgeOpening *o = &p->openings[i];
        if (o->wall == w && o->at > d) { o->wall = p->wall_count - 1; o->at -= d; }
    }
}
static void opening_drop(LxForgePlan *p, int i) { memmove(&p->openings[i], &p->openings[i + 1], sizeof *p->openings * (size_t)(--p->opening_count - i)); }
/* takes wall w out; its openings go to `heir` (the same place on it), or with it if that's -1 */
static void wall_drop(LxForgePlan *p, int w, int heir) {
    for (int i = p->opening_count - 1; i >= 0; i--) {
        LxForgeOpening *o = &p->openings[i];
        if (o->wall != w) continue;
        if (heir < 0) { opening_drop(p, i); continue; }
        LxVec2 a = NODE(p->walls[w].a), at = mad(a, norm(sub(NODE(p->walls[w].b), a)), o->at), h = NODE(p->walls[heir].a);
        o->at = dot(sub(at, h), norm(sub(NODE(p->walls[heir].b), h)));
        o->wall = heir;
    }
    memmove(&p->walls[w], &p->walls[w + 1], sizeof *p->walls * (size_t)(--p->wall_count - w));
    for (int i = 0; i < p->opening_count; i++) if (p->openings[i].wall > w) p->openings[i].wall--;
}
static void nodes_unused_drop(LxForgePlan *p) {
    int *map = lx_alloc(sizeof(int) * (size_t)(p->node_count + 1)), n = 0;
    for (int i = 0; i < p->node_count; i++) map[i] = -1;
    for (int w = 0; w < p->wall_count; w++) map[p->walls[w].a] = map[p->walls[w].b] = 0;
    for (int i = 0; i < p->node_count; i++) if (map[i] == 0) { map[i] = n; p->nodes[n++] = p->nodes[i]; }
    p->node_count = n;
    for (int w = 0; w < p->wall_count; w++) { p->walls[w].a = map[p->walls[w].a]; p->walls[w].b = map[p->walls[w].b]; }
    lx_free(map);
}
/* points that touch become one, walls that meet or cross are joined there, and walls on top of each other are one.
 * False when they lie so nearly on top of each other that there's no end to it. */
bool lx_forge_plan_join(LxForgePlan *p) {
    int left = 100 + p->wall_count * 20;
    for (bool again = true; again;) {
        again = false;
        if (!left--) return false;
        for (int i = 0; i < p->node_count && !again; i++)
            for (int j = i + 1; j < p->node_count && !again; j++) {
                if (p->nodes[i].level != p->nodes[j].level || len(sub(NODE(i), NODE(j))) > 0.03f) continue;
                for (int w = 0; w < p->wall_count; w++) {
                    if (p->walls[w].a == j) p->walls[w].a = i;
                    if (p->walls[w].b == j) p->walls[w].b = i;
                }
                p->nodes[j].x = 1e7f + (float)j;   /* nothing uses it now */
                p->nodes[j].level = -1 - j;
            }
        for (int w = 0; w < p->wall_count && !again; w++)
            if (p->walls[w].a == p->walls[w].b) { wall_drop(p, w, -1); again = true; }
        for (int w = 0; w < p->wall_count && !again; w++)
            for (int u = w + 1; u < p->wall_count && !again; u++)
                if ((p->walls[w].a == p->walls[u].a && p->walls[w].b == p->walls[u].b) || (p->walls[w].a == p->walls[u].b && p->walls[w].b == p->walls[u].a)) { wall_drop(p, u, w); again = true; }
        for (int w = 0; w < p->wall_count && !again; w++) {
            int level = lx_forge_wall_level(p, w);
            LxVec2 a = NODE(p->walls[w].a), b = NODE(p->walls[w].b);
            for (int n = 0; n < p->node_count && !again; n++) {
                if (p->nodes[n].level != level || n == p->walls[w].a || n == p->walls[w].b || seg_point(NODE(n), a, b) > 0.03f) continue;
                wall_split(p, w, n);
                again = true;
            }
            for (int u = w + 1; u < p->wall_count && !again; u++) {
                float t, s;
                if (lx_forge_wall_level(p, u) != level || p->walls[u].a == p->walls[w].a || p->walls[u].a == p->walls[w].b || p->walls[u].b == p->walls[w].a || p->walls[u].b == p->walls[w].b) continue;
                if (!seg_cross(a, b, NODE(p->walls[u].a), NODE(p->walls[u].b), &t, &s)) continue;
                int n = node_add(p, mad(a, sub(b, a), t), level);
                wall_split(p, w, n);
                wall_split(p, u, n);
                again = true;
            }
        }
    }
    nodes_unused_drop(p);
    return true;
}

/* moves a point; what's in its walls stays where it was in the world, as near as the wall still goes */
void lx_forge_plan_move_node(LxForgePlan *p, int n, float x, float z) {
    LxVec2 to = v2(x, -z);
    for (int i = 0; i < p->opening_count; i++) {
        LxForgeOpening *o = &p->openings[i];
        LxForgeWall *w = &p->walls[o->wall];
        if (w->a != n) continue;
        LxVec2 b = NODE(w->b), at = mad(NODE(n), norm(sub(b, NODE(n))), o->at);
        o->at = lx_clampf(dot(sub(at, to), norm(sub(b, to))), 0, len(sub(b, to)));
    }
    p->nodes[n].x = x;
    p->nodes[n].z = z;
}
/* the point straight above or below n on another storey (-1 none) */
int lx_forge_plan_node_on(const LxForgePlan *p, int n, int level) { return node_near(p, NODE(n), level, 0.02f); }

void lx_forge_plan_remove_wall(LxForgePlan *p, int w) {
    wall_drop(p, w, -1);
    nodes_unused_drop(p);
}
void lx_forge_plan_remove_opening(LxForgePlan *p, int i) { opening_drop(p, i); }
void lx_forge_plan_remove_stairs(LxForgePlan *p, int i) { memmove(&p->stairs[i], &p->stairs[i + 1], sizeof *p->stairs * (size_t)(--p->stair_count - i)); }

/* ================================================================ how the walls lie */
typedef struct Room { int start, count; float area; bool inside; } Room;   /* a way round: along the ends in loop[] */
typedef struct Lay {
    const LxForgePlan *p;
    int ends;                   /* two a wall: end 2w leaves its point a, 2w + 1 its point b */
    int *ccw, *cw;              /* the next wall end round the same point */
    int *loop, loops;           /* the ends each way round goes out along, way after way */
    Room *room;
    int *room_of;               /* the way round that's on the left going out along an end */
} Lay;
static int end_node(const LxForgePlan *p, int e) { return e & 1 ? p->walls[e / 2].b : p->walls[e / 2].a; }
static LxVec2 end_dir(const LxForgePlan *p, int e) { return norm(sub(NODE(end_node(p, e ^ 1)), NODE(end_node(p, e)))); }
static float half(const LxForgePlan *p, int e) { return p->walls[e / 2].thickness * 0.5f; }

/* where the left side of end e, and the right side of the end after it, cross: both moved `out` further */
static LxVec2 corner_of(const Lay *l, int e, int f, float out) {
    const LxForgePlan *p = l->p;
    LxVec2 u = end_dir(p, e), v = end_dir(p, f), at = NODE(end_node(p, e));
    float hu = half(p, e) + out, hv = half(p, f) + out, s = cross(u, v);
    if (fabsf(s) < 0.1f && dot(u, v) < 0) return mad(at, left_of(u), (hu + hv) * 0.5f);   /* straight on */
    if (fabsf(s) < 0.1f) s = s < 0 ? -0.1f : 0.1f;
    return mad(mad(at, u, hv / s), v, hu / s);
}
static LxVec2 corner(const Lay *l, int e, float out) { return corner_of(l, e, l->ccw[e], out); }
static LxVec2 left_pt(const Lay *l, int e, float out) {
    if (l->ccw[e] != e) return corner(l, e, out);
    LxVec2 d = end_dir(l->p, e);
    const LxForgePlan *p = l->p;
    return mad(mad(NODE(end_node(p, e)), left_of(d), half(p, e) + out), d, -out);
}
static LxVec2 right_pt(const Lay *l, int e, float out) {
    if (l->cw[e] != e) return corner(l, l->cw[e], out);
    LxVec2 d = end_dir(l->p, e);
    const LxForgePlan *p = l->p;
    return mad(mad(NODE(end_node(p, e)), left_of(d), -half(p, e) - out), d, -out);
}
/* a side of a wall: 0 the left going a to b, 1 the right */
static LxVec2 side_start(const Lay *l, int w, int side, float out) { return side ? right_pt(l, 2 * w, out) : left_pt(l, 2 * w, out); }
static LxVec2 side_stop(const Lay *l, int w, int side, float out) { return side ? left_pt(l, 2 * w + 1, out) : right_pt(l, 2 * w + 1, out); }

static Lay lay_make(const LxForgePlan *p) {
    Lay l;
    memset(&l, 0, sizeof l);
    l.p = p;
    l.ends = p->wall_count * 2;
    size_t n = (size_t)l.ends + 1;
    l.ccw = lx_alloc(sizeof(int) * n); l.cw = lx_alloc(sizeof(int) * n); l.loop = lx_alloc(sizeof(int) * n); l.room_of = lx_alloc(sizeof(int) * n);
    l.room = lx_calloc(n, sizeof(Room));
    for (int e = 0; e < l.ends; e++) {
        LxVec2 d = end_dir(p, e);
        float best = 1e9f;
        l.ccw[e] = e;
        for (int f = 0; f < l.ends; f++) {
            if (f == e || end_node(p, f) != end_node(p, e)) continue;
            LxVec2 q = end_dir(p, f);
            float a = atan2f(cross(d, q), dot(d, q));
            if (a <= 1e-6f) a += 2 * LX_PI;
            if (a < best) { best = a; l.ccw[e] = f; }
        }
        l.room_of[e] = -1;
    }
    for (int e = 0; e < l.ends; e++) l.cw[l.ccw[e]] = e;
    int at = 0;
    for (int e0 = 0; e0 < l.ends; e0++) {   /* round every room, keeping it on the left */
        if (l.room_of[e0] >= 0) continue;
        Room *r = &l.room[l.loops];
        r->start = at;
        for (int e = e0; l.room_of[e] < 0;) {
            l.room_of[e] = l.loops;
            l.loop[at++] = e;
            r->count++;
            r->area += cross(NODE(end_node(p, e)), NODE(end_node(p, e ^ 1))) * 0.5f;
            e = l.cw[e ^ 1];
        }
        l.loops++;
    }
    for (int i = 0; i < l.loops; i++) l.room[i].inside = l.room[i].area > 0.05f;
    return l;
}
static void lay_free(Lay *l) { lx_free(l->ccw); lx_free(l->cw); lx_free(l->loop); lx_free(l->room); lx_free(l->room_of); }
static int loop_level(const Lay *l, int i) { return lx_forge_wall_level(l->p, l->loop[l->room[i].start] / 2); }
/* the middle line of the walls round a room, without walls that only stick into it */
static int loop_middle(const Lay *l, int i, LxVec2 *out) {
    const LxForgePlan *p = l->p;
    int n = 0, *id = lx_alloc(sizeof(int) * (size_t)(l->room[i].count + 1));
    for (int k = 0; k < l->room[i].count; k++) {
        id[n++] = end_node(p, l->loop[l->room[i].start + k]);
        while (n >= 3 && id[n - 1] == id[n - 3]) n -= 2;
    }
    while (n >= 3 && (id[0] == id[n - 2] || id[1] == id[n - 1])) {   /* and where it closes */
        if (id[0] == id[n - 2]) n -= 2;
        else { memmove(id, id + 2, sizeof(int) * (size_t)(n - 2)); n -= 2; }
    }
    for (int k = 0; k < n; k++) out[k] = NODE(id[k]);
    lx_free(id);
    return n;
}
/* the outside edge of a building, `off` metres out from its walls, starting at end e0. Walls that only stick out of it
 * are passed by. `done` marks the ends gone along. */
static bool sticks_out(const Lay *l, int e) { return l->room_of[e] == l->room_of[e ^ 1]; }
static int outline(const Lay *l, int e0, float off, LxVec2 *out, bool *done) {
    int n = 0;
    for (int e = e0; n <= l->ends;) {
        int back = e ^ 1, next = l->cw[back];
        while (next != back && sticks_out(l, next)) next = l->cw[next];
        out[n++] = corner_of(l, next, back, off);
        if (done) done[e] = true;
        e = next;
        if (e == e0) break;
    }
    return n;
}
/* two outlines of the same walls run the same way all along: neither has turned over in a corner too small for it */
static bool alongside(const LxVec2 *a, const LxVec2 *b, int n) {
    for (int i = 0; i < n; i++)
        if (dot(sub(a[(i + 1) % n], a[i]), sub(b[(i + 1) % n], b[i])) <= 1e-5f) return false;
    for (int i = 0; i < n; i++)   /* nor run into itself across a narrow gap */
        for (int k = i + 2; k < n; k++) {
            float t, u;
            if (i == 0 && k == n - 1) continue;
            if (seg_cross(b[i], b[i + 1], b[k], b[(k + 1) % n], &t, &u)) return false;
        }
    return true;
}
#define LOOP_MAX(l) (sizeof(LxVec2) * (size_t)((l)->ends * 2 + 4))
/* the outside of a building (or of one standing free) on a storey, not of something inside one of its rooms */
static bool loop_outer(const Lay *l, int i) {
    const LxForgePlan *p = l->p;
    if (l->room[i].inside) return false;
    LxVec2 at = NODE(end_node(p, l->loop[l->room[i].start])), *q = lx_alloc(LOOP_MAX(l));
    bool in = false;
    for (int k = 0; k < l->loops && !in; k++) {
        if (!l->room[k].inside || loop_level(l, k) != loop_level(l, i)) continue;
        bool same = false;   /* a room of its own */
        for (int a = 0; a < l->room[k].count && !same; a++)
            for (int b = 0; b < l->room[i].count && !same; b++)
                same = end_node(p, l->loop[l->room[k].start + a]) == end_node(p, l->loop[l->room[i].start + b]);
        if (same) continue;
        int n = loop_middle(l, k, q);
        in = n >= 3 && poly_has(q, n, at);
    }
    lx_free(q);
    return !in;
}

/* ================================================================ openings */
const char *lx_forge_opening_name(int kind) {
    static const char *n[LX_FORGE_OPENING_COUNT] = {"Doorway", "Archway", "Grand Doorway", "Window", "Arched Window", "Wide Opening"};
    return (unsigned)kind < LX_FORGE_OPENING_COUNT ? n[kind] : "Opening";
}
bool lx_forge_opening_is_window(int kind) { return kind == LX_FORGE_WINDOW || kind == LX_FORGE_ARCHED_WINDOW; }
static bool arched(int kind) { return kind == LX_FORGE_ARCHWAY || kind == LX_FORGE_ARCHED_WINDOW; }
#define PILLAR 0.3f
static float pad(const LxForgePlan *p, int kind) { return kind == LX_FORGE_GRAND_DOORWAY ? PILLAR + 0.06f : p->trims ? p->trim_width : 0; }
static float pad_top(const LxForgePlan *p, int kind) { return kind == LX_FORGE_GRAND_DOORWAY ? 0.5f : p->trims ? p->trim_width : 0; }

/* the straight run of a wall between its corners: where its openings (with their trims) can go */
static void wall_run(const Lay *l, int w, float *u0, float *u1) {
    const LxForgePlan *p = l->p;
    LxVec2 a = NODE(p->walls[w].a), d = end_dir(p, 2 * w);
    float proj = p->trims ? 0.03f : 0;
    *u0 = lx_maxf(dot(sub(side_start(l, w, 0, 0), a), d), dot(sub(side_start(l, w, 1, 0), a), d)) + proj + GAP;
    *u1 = lx_minf(dot(sub(side_stop(l, w, 0, 0), a), d), dot(sub(side_stop(l, w, 1, 0), a), d)) - proj - GAP;
}
typedef struct Hole { int index, kind; float lo, hi, y0, y1, spring; } Hole;   /* spring: where the sides stop going up */
static int hole_cmp(const void *a, const void *b) {
    const Hole *x = a, *y = b;
    float d = (x->lo + x->hi) - (y->lo + y->hi);
    return d < 0 ? -1 : d > 0 ? 1 : x->index - y->index;
}
/* a wall's openings as they fit: moved along (and narrowed) to keep clear of the corners and each other */
static int wall_holes(const Lay *l, int w, Hole *h, int max) {
    const LxForgePlan *p = l->p;
    float u0, u1, H = p->heights[lx_forge_wall_level(p, w)];
    wall_run(l, w, &u0, &u1);
    int n = 0;
    for (int i = 0; i < p->opening_count && n < max; i++) {
        const LxForgeOpening *o = &p->openings[i];
        if (o->wall != w) continue;
        Hole k = {i, o->kind, 0, 0, 0, 0, 0};
        float room = u1 - u0 - 2 * pad(p, o->kind), wide = lx_minf(o->width, room);
        if (wide < 0.3f) continue;
        k.lo = o->at - wide * 0.5f;
        k.hi = o->at + wide * 0.5f;
        float top = H - 0.05f - pad_top(p, o->kind);
        if (lx_forge_opening_is_window(o->kind)) k.y0 = lx_clampf(o->sill, 0.1f + pad(p, o->kind), top - 0.3f);
        k.y1 = lx_clampf(k.y0 + o->height, k.y0 + 0.3f, top);
        k.spring = arched(o->kind) ? k.y1 - lx_minf(wide * 0.5f, (k.y1 - k.y0) * 0.6f) : k.y1;
        h[n++] = k;
    }
    qsort(h, (size_t)n, sizeof *h, hole_cmp);
    for (;;) {   /* left to right, then back from the right; whatever there's no room for at all is left out */
        float at = u0;
        for (int i = 0; i < n; i++) {
            float q = pad(p, h[i].kind), move = lx_maxf(0, at + q - h[i].lo);
            h[i].lo += move; h[i].hi += move;
            at = h[i].hi + q + GAP;
        }
        at = u1;
        for (int i = n - 1; i >= 0; i--) {
            float q = pad(p, h[i].kind), move = lx_maxf(0, h[i].hi + q - at);
            h[i].lo -= move; h[i].hi -= move;
            at = h[i].lo - q - GAP;
        }
        if (!n || h[0].lo - pad(p, h[0].kind) >= u0 - 1e-4f) break;
        int last = 0;
        for (int i = 1; i < n; i++) if (h[i].index > h[last].index) last = i;
        memmove(&h[last], &h[last + 1], sizeof *h * (size_t)(--n - last));
    }
    return n;
}
#define HOLES 64
bool lx_forge_opening_rect(const LxForgePlan *p, int index, float *lo, float *hi, float *y0, float *y1) {
    Lay l = lay_make(p);
    Hole h[HOLES];
    int n = wall_holes(&l, p->openings[index].wall, h, HOLES);
    bool got = false;
    for (int i = 0; i < n; i++)
        if (h[i].index == index) { *lo = h[i].lo; *hi = h[i].hi; *y0 = h[i].y0; *y1 = h[i].y1; got = true; }
    lay_free(&l);
    return got;
}
/* puts an opening as near `o` as the wall allows: in the nearest stretch between the corners and the other openings
 * that it fits, narrower if none is wide enough. False if there's no room for one at all. */
bool lx_forge_plan_fit(const LxForgePlan *p, int self, LxForgeOpening *o) {
    Lay l = lay_make(p);
    Hole h[HOLES];
    float u0, u1, q = pad(p, o->kind), H = p->heights[lx_forge_wall_level(p, o->wall)], best = 1e9f, widest = 0;
    float least = lx_forge_opening_is_window(o->kind) ? 0.3f : 0.6f;
    wall_run(&l, o->wall, &u0, &u1);
    int n = wall_holes(&l, o->wall, h, HOLES), k = 0;
    for (int i = 0; i < n; i++) if (h[i].index != self) h[k++] = h[i];
    n = k;
    lay_free(&l);
    o->width = lx_maxf(o->width, least);
    LxForgeOpening got = *o;
    for (int pass = 0; pass < 2 && best > 1e8f; pass++) {
        float width = pass ? widest : o->width;
        if (width < least - 1e-4f) break;
        for (int i = 0; i <= n; i++) {
            float lo = i ? h[i - 1].hi + pad(p, h[i - 1].kind) + GAP : u0, hi = i < n ? h[i].lo - pad(p, h[i].kind) - GAP : u1;
            lo += q; hi -= q;
            if (!pass) widest = lx_maxf(widest, hi - lo);
            if (hi - lo < width - 1e-4f) continue;
            float at = lx_clampf(o->at, lo + width * 0.5f, lx_maxf(hi - width * 0.5f, lo + width * 0.5f));
            if (fabsf(at - o->at) < best) { best = fabsf(at - o->at); got.at = at; got.width = width; }
        }
    }
    if (best > 1e8f) return false;
    float top = H - 0.05f - pad_top(p, o->kind);
    got.sill = lx_forge_opening_is_window(o->kind) ? lx_clampf(o->sill, 0.1f + q, top - 0.3f) : 0;
    got.height = lx_clampf(o->height, 0.3f, top - got.sill);
    *o = got;
    return true;
}
LxForgeOpening lx_forge_opening_default(int kind) {
    LxForgeOpening o = {0, kind, 0, 1.0f, 2.1f, 0};
    if (kind == LX_FORGE_ARCHWAY) { o.width = 1.2f; o.height = 2.3f; }
    if (kind == LX_FORGE_GRAND_DOORWAY) { o.width = 1.6f; o.height = 2.2f; }
    if (kind == LX_FORGE_WIDE_OPENING) { o.width = 2.4f; o.height = 2.3f; }
    if (kind == LX_FORGE_WINDOW) { o.width = 1.2f; o.height = 1.2f; o.sill = 0.95f; }
    if (kind == LX_FORGE_ARCHED_WINDOW) { o.width = 1.0f; o.height = 1.5f; o.sill = 0.8f; }
    return o;
}

/* ================================================================ stairs */
/* their footprint, first step first: along `turn` quarter turns from +x */
static void stairs_quad(const LxForgeStairs *s, float grow, LxVec2 *q, LxVec2 *dir) {
    static const float D[4][2] = {{1, 0}, {0, 1}, {-1, 0}, {0, -1}};
    LxVec2 d = v2(D[s->turn & 3][0], D[s->turn & 3][1]), n = left_of(d), c = v2(s->x, -s->z);
    float a = s->length * 0.5f + grow, b = s->width * 0.5f + grow;
    q[0] = mad(mad(c, d, -a), n, -b); q[1] = mad(mad(c, d, a), n, -b);
    q[2] = mad(mad(c, d, a), n, b); q[3] = mad(mad(c, d, -a), n, b);
    if (dir) *dir = d;
}
static float stairs_to_wall(const LxForgePlan *p, const LxVec2 *q, int w) {
    LxVec2 a = NODE(p->walls[w].a), b = NODE(p->walls[w].b);
    if (poly_has(q, 4, a) || poly_has(q, 4, b)) return -1;
    float d = 1e9f;
    for (int i = 0; i < 4; i++) d = lx_minf(d, seg_seg(a, b, q[i], q[(i + 1) % 4]));
    return d - p->walls[w].thickness * 0.5f;
}
static const char *stairs_problem(const Lay *l, int i) {
    const LxForgePlan *p = l->p;
    const LxForgeStairs *s = &p->stairs[i];
    LxVec2 q[4], o[4];
    if (s->level + 1 >= p->levels) return "Stairs need a storey above to go up to: add one first";
    stairs_quad(s, 0, q, NULL);
    for (int w = 0; w < p->wall_count; w++) {
        int level = lx_forge_wall_level(p, w);
        if (level != s->level && level != s->level + 1) continue;
        if (stairs_to_wall(p, q, w) < -0.002f) return level == s->level ? "The stairs would go through a wall" : "The stairs would come up through a wall on the storey above";
    }
    LxVec2 *in = lx_alloc(LOOP_MAX(l));
    bool room = false;
    for (int k = 0; k < l->loops && !room; k++) {
        if (!l->room[k].inside || loop_level(l, k) != s->level) continue;
        int n = loop_middle(l, k, in);
        room = n >= 3 && poly_has(in, n, v2(s->x, -s->z));
    }
    lx_free(in);
    if (!room) return "Stairs go inside a room";
    for (int k = 0; k < p->stair_count; k++) {
        if (k == i || abs(p->stairs[k].level - s->level) > 1) continue;
        stairs_quad(&p->stairs[k], 0, o, NULL);
        if (lx_maxf(q[0].x, q[2].x) > lx_minf(o[0].x, o[2].x) + 0.01f && lx_minf(q[0].x, q[2].x) < lx_maxf(o[0].x, o[2].x) - 0.01f &&
            lx_maxf(q[0].y, q[2].y) > lx_minf(o[0].y, o[2].y) + 0.01f && lx_minf(q[0].y, q[2].y) < lx_maxf(o[0].y, o[2].y) - 0.01f)
            return p->stairs[k].level == s->level ? "There are stairs there already" : "Those would be right over the stairs of another storey: there'd be no headroom";
    }
    return NULL;
}
/* room to get on at the bottom and off at the top. Asked when stairs are put somewhere; walls may still close them in */
const char *lx_forge_stairs_blocked(const LxForgePlan *p, int i) {
    for (int top = 0; top < 2; top++) {
        LxForgeStairs s = p->stairs[i];
        LxVec2 q[4], d;
        stairs_quad(&s, 0, q, &d);
        float by = (s.length + LANDING) * (top ? 0.5f : -0.5f);
        s.x += d.x * by;
        s.z -= d.y * by;
        s.length = LANDING;
        stairs_quad(&s, 0, q, NULL);
        for (int w = 0; w < p->wall_count; w++)
            if (lx_forge_wall_level(p, w) == s.level + top && stairs_to_wall(p, q, w) < -0.002f)
                return top ? "There's a wall at the top of the stairs: leave room to step off" : "There's a wall at the foot of the stairs: leave room to get on";
    }
    return NULL;
}
LxForgeStairs lx_forge_stairs_default(const LxForgePlan *p, int level) {
    LxForgeStairs s = {level, 0, 0, 0, 1.0f, 0};
    s.length = roundf((ceilf((p->heights[lx_clampi(level, 0, LX_FORGE_LEVELS - 1)] + SLAB) / 0.185f) - 1) * 0.25f * 10) / 10;   /* treads a foot fits on */
    return s;
}

/* why the plan can't be built as it is, or NULL */
const char *lx_forge_plan_problem(const LxForgePlan *p) {
    Lay l = lay_make(p);
    const char *why = NULL;
    for (int w = 0; w < p->wall_count && !why; w++) {
        LxVec2 a = NODE(p->walls[w].a), b = NODE(p->walls[w].b), d = end_dir(p, 2 * w);
        for (int side = 0; side < 2 && !why; side++)
            if (dot(sub(side_stop(&l, w, side, 0), side_start(&l, w, side, 0)), d) < 0.05f) why = "That wall would be too short for its corners";
        for (int k = 0; k < 2 && !why; k++) {
            int e = 2 * w + k, f = l.ccw[e];
            if (f == e) continue;
            LxVec2 u = end_dir(p, e), v = end_dir(p, f);
            if (dot(u, v) > 0 && fabsf(cross(u, v)) < MIN_ANGLE) why = "Those walls would meet at too sharp an angle";
        }
        for (int u = w + 1; u < p->wall_count && !why; u++) {
            const LxForgeWall *x = &p->walls[w], *y = &p->walls[u];
            if (lx_forge_wall_level(p, u) != lx_forge_wall_level(p, w) || x->a == y->a || x->a == y->b || x->b == y->a || x->b == y->b) continue;
            if (seg_seg(a, b, NODE(y->a), NODE(y->b)) < (x->thickness + y->thickness) * 0.5f + 0.05f) why = "Too close to another wall: join them, or leave a gap";
        }
    }
    for (int i = 0; i < p->stair_count && !why; i++) why = stairs_problem(&l, i);
    lay_free(&l);
    return why;
}

/* ================================================================ making the mesh */
typedef struct Weld { LxVec3 p; int id; } Weld;
typedef struct Gen { LxForgeMesh *m; Weld *weld; int weld_cap, weld_count; } Gen;
static uint32_t weld_hash(LxVec3 p) {
    uint32_t k[3], h = 2166136261u;
    memcpy(k, &p, sizeof k);
    for (int i = 0; i < 3; i++) { h ^= k[i]; h *= 16777619u; h ^= h >> 15; }
    return h;
}
/* the walls of a storey share points: the same place (worked out the same way) is the same point */
static int weld(Gen *g, LxVec3 p) {
    p.x += 0.0f; p.y += 0.0f; p.z += 0.0f;   /* -0 is 0 */
    if ((g->weld_count + 1) * 2 > g->weld_cap) {
        int cap = lx_maxi(g->weld_cap * 2, 256), old = g->weld_cap;
        Weld *was = g->weld;
        g->weld = lx_alloc(sizeof(Weld) * (size_t)cap);
        g->weld_cap = cap;
        for (int i = 0; i < cap; i++) g->weld[i].id = -1;
        for (int i = 0; i < old; i++) {
            if (was[i].id < 0) continue;
            uint32_t h = weld_hash(was[i].p) & (uint32_t)(cap - 1);
            while (g->weld[h].id >= 0) h = (h + 1) & (uint32_t)(cap - 1);
            g->weld[h] = was[i];
        }
        lx_free(was);
    }
    uint32_t h = weld_hash(p) & (uint32_t)(g->weld_cap - 1);
    while (g->weld[h].id >= 0) {
        if (!memcmp(&g->weld[h].p, &p, sizeof p)) return g->weld[h].id;
        h = (h + 1) & (uint32_t)(g->weld_cap - 1);
    }
    g->weld[h].p = p;
    g->weld_count++;
    return g->weld[h].id = lx_forge_add_point(g->m, p);
}
static void weld_reset(Gen *g) { for (int i = 0; i < g->weld_cap; i++) g->weld[i].id = -1; g->weld_count = 0; }

/* a face through these points, turned to look along `out` */
static void face(Gen *g, int *id, int n, LxVec3 out, int slot) {
    if (n < 3) return;
    if (lx_dot3(lx_forge_poly_normal(g->m, id, n), out) < 0)
        for (int i = 0; i < n / 2; i++) { int t = id[i]; id[i] = id[n - 1 - i]; id[n - 1 - i] = t; }
    LxForgeFace like = lx_forge_face_default();
    like.material = slot;
    lx_forge_add_face_like(g->m, id, n, &like);
}
static LxVec3 dir3(LxVec2 d) { return lx_v3(d.x, 0, -d.y); }
/* eight corners, the second four over (or in front of) the first */
static void block(Gen *g, const LxVec3 *c, int slot) {
    int p[8];
    LxVec3 mid = lx_v3(0, 0, 0);
    for (int i = 0; i < 8; i++) { p[i] = lx_forge_add_point(g->m, c[i]); mid = lx_madd3(mid, c[i], 0.125f); }
    static const int F[6][4] = {{0, 1, 2, 3}, {4, 5, 6, 7}, {0, 1, 5, 4}, {1, 2, 6, 5}, {2, 3, 7, 6}, {3, 0, 4, 7}};
    for (int f = 0; f < 6; f++) {
        int q[4] = {p[F[f][0]], p[F[f][1]], p[F[f][2]], p[F[f][3]]};
        LxVec3 at = lx_scale3(lx_add3(lx_add3(c[F[f][0]], c[F[f][1]]), lx_add3(c[F[f][2]], c[F[f][3]])), 0.25f);
        face(g, q, 4, lx_sub3(at, mid), slot);
    }
}
static void block_flat(Gen *g, const LxVec2 *q, float y0, float y1, int slot) {
    LxVec3 c[8];
    for (int i = 0; i < 4; i++) { c[i] = up3(q[i], y0); c[i + 4] = up3(q[i], y1); }
    block(g, c, slot);
}

/* a wall's own directions: s along it from a, y up, z out to its left from its middle */
typedef struct Frame { LxVec2 a, d, n; float y; } Frame;
static LxVec3 at3(const Frame *f, float s, float y, float z) { return up3(mad(mad(f->a, f->d, s), f->n, z), f->y + y); }
static void block_wall(Gen *g, const Frame *f, float s0, float s1, float y0, float y1, float z0, float z1, int slot) {
    LxVec3 c[8] = {at3(f, s0, y0, z0), at3(f, s1, y0, z0), at3(f, s1, y1, z0), at3(f, s0, y1, z0),
                   at3(f, s0, y0, z1), at3(f, s1, y0, z1), at3(f, s1, y1, z1), at3(f, s0, y1, z1)};
    block(g, c, slot);
}
/* a bar following a line on the wall, `wide` to the line's left, from z0 to z1, its corners mitred */
static void bar_along(Gen *g, const Frame *f, const LxVec2 *p, int n, bool closed, float wide, float z0, float z1, int slot) {
    int *id = lx_alloc(sizeof(int) * (size_t)n * 4);
    for (int i = 0; i < n; i++) {
        bool first = !closed && i == 0, last = !closed && i == n - 1;
        LxVec2 a = left_of(norm(sub(p[i], p[(i + n - 1) % n]))), b = left_of(norm(sub(p[(i + 1) % n], p[i])));
        if (first) a = b;
        if (last) b = a;
        LxVec2 q = mad(p[i], add(a, b), wide / lx_maxf(1 + dot(a, b), 0.2f));
        id[i * 4] = lx_forge_add_point(g->m, at3(f, p[i].x, p[i].y, z0));
        id[i * 4 + 1] = lx_forge_add_point(g->m, at3(f, q.x, q.y, z0));
        id[i * 4 + 2] = lx_forge_add_point(g->m, at3(f, q.x, q.y, z1));
        id[i * 4 + 3] = lx_forge_add_point(g->m, at3(f, p[i].x, p[i].y, z1));
    }
    for (int i = 0; i < (closed ? n : n - 1); i++) {
        int *a = &id[i * 4], *b = &id[((i + 1) % n) * 4];
        LxVec3 mid = lx_v3(0, 0, 0);
        for (int k = 0; k < 4; k++) mid = lx_madd3(lx_madd3(mid, g->m->points[a[k]], 0.125f), g->m->points[b[k]], 0.125f);
        for (int k = 0; k < 4; k++) {
            int q[4] = {a[k], a[(k + 1) % 4], b[(k + 1) % 4], b[k]};
            LxVec3 c = lx_v3(0, 0, 0);
            for (int j = 0; j < 4; j++) c = lx_madd3(c, g->m->points[q[j]], 0.25f);
            face(g, q, 4, lx_sub3(c, mid), slot);
        }
    }
    if (!closed)
        for (int k = 0; k < 2; k++) {
            int e = k ? n - 1 : 0, q[4] = {id[e * 4], id[e * 4 + 1], id[e * 4 + 2], id[e * 4 + 3]};
            face(g, q, 4, lx_sub3(g->m->points[id[e * 4]], g->m->points[id[(k ? n - 2 : 1) * 4]]), slot);
        }
    lx_free(id);
}
/* an opening's outline: up the first side, over, and down the second */
static int hole_outline(const Hole *h, LxVec2 *o) {
    int n = 0;
    o[n++] = v2(h->lo, h->y0);
    if (h->spring < h->y1 - 1e-4f) {
        float r = (h->hi - h->lo) * 0.5f, mid = (h->hi + h->lo) * 0.5f;
        o[n++] = v2(h->lo, h->spring);
        for (int i = 1; i < ARC; i++) {
            float a = LX_PI * (float)i / ARC;
            o[n++] = v2(mid - cosf(a) * r, h->spring + sinf(a) * (h->y1 - h->spring));
        }
        o[n++] = v2(h->hi, h->spring);
    } else {
        o[n++] = v2(h->lo, h->y1);
        o[n++] = v2(h->hi, h->y1);
    }
    o[n++] = v2(h->hi, h->y0);
    return n;
}
static float hole_top(const Hole *h, float s) {   /* how high it is at s */
    if (h->spring >= h->y1 - 1e-4f) return h->y1;
    float r = (h->hi - h->lo) * 0.5f, x = lx_clampf((s - (h->hi + h->lo) * 0.5f) / r, -1, 1);
    return h->spring + sqrtf(1 - x * x) * (h->y1 - h->spring);
}

/* which finish a side of a wall has: its own, else by whether a room is on that side */
static int side_slot(const Lay *l, int w, int side, const bool *outer) {
    int own = l->p->walls[w].paint[side];
    if (own > 0 && own <= LX_FORGE_MATERIALS) return own - 1;
    return outer[l->room_of[2 * w + side]] ? LX_FORGE_SLOT_EXTERIOR : LX_FORGE_SLOT_INTERIOR;
}

static void walls_body(Gen *g, const Lay *l, int level, const bool *outer) {
    const LxForgePlan *p = l->p;
    float base = lx_forge_level_base(p, level), H = p->heights[level];
    weld_reset(g);
    for (int w = 0; w < p->wall_count; w++) {
        if (lx_forge_wall_level(p, w) != level) continue;
        Hole h[HOLES];
        int nh = wall_holes(l, w, h, HOLES), id[HOLES * 4 + 64];
        Frame f = {NODE(p->walls[w].a), end_dir(p, 2 * w), left_of(end_dir(p, 2 * w)), base};
        float t = p->walls[w].thickness * 0.5f;
        LxVec3 out[2] = {dir3(f.n), lx_scale3(dir3(f.n), -1)};
        for (int side = 0; side < 2; side++) {
            float z = side ? -t : t;
            int slot = side_slot(l, w, side, outer);
            LxVec2 s0 = side_start(l, w, side, 0), s1 = side_stop(l, w, side, 0);
            for (int k = 0; k <= nh; k++) {   /* the full-height pieces between openings */
                int n = 0;
                const Hole *a = k ? &h[k - 1] : NULL, *b = k < nh ? &h[k] : NULL;
                id[n++] = weld(g, a ? at3(&f, a->hi, 0, z) : up3(s0, base));
                id[n++] = weld(g, b ? at3(&f, b->lo, 0, z) : up3(s1, base));
                if (b) {
                    if (b->y0 > 0) id[n++] = weld(g, at3(&f, b->lo, b->y0, z));
                    id[n++] = weld(g, at3(&f, b->lo, b->spring, z));
                }
                id[n++] = weld(g, b ? at3(&f, b->lo, H, z) : up3(s1, base + H));
                id[n++] = weld(g, a ? at3(&f, a->hi, H, z) : up3(s0, base + H));
                if (a) {
                    id[n++] = weld(g, at3(&f, a->hi, a->spring, z));
                    if (a->y0 > 0) id[n++] = weld(g, at3(&f, a->hi, a->y0, z));
                }
                face(g, id, n, out[side], slot);
            }
            for (int k = 0; k < nh; k++) {   /* over and under each opening */
                LxVec2 o[ARC + 6];
                int no = hole_outline(&h[k], o), n = 0;
                for (int i = 1; i < no - 1; i++) id[n++] = weld(g, at3(&f, o[i].x, o[i].y, z));
                id[n++] = weld(g, at3(&f, h[k].hi, H, z));
                id[n++] = weld(g, at3(&f, h[k].lo, H, z));
                face(g, id, n, out[side], slot);
                if (h[k].y0 <= 0) continue;
                int q[4] = {weld(g, at3(&f, h[k].lo, 0, z)), weld(g, at3(&f, h[k].hi, 0, z)), weld(g, at3(&f, h[k].hi, h[k].y0, z)), weld(g, at3(&f, h[k].lo, h[k].y0, z))};
                face(g, q, 4, out[side], slot);
            }
        }
        for (int k = 0; k < nh; k++) {   /* the depth of each opening */
            LxVec2 o[ARC + 6];
            int no = hole_outline(&h[k], o);
            LxVec3 mid = at3(&f, (h[k].lo + h[k].hi) * 0.5f, (h[k].y0 + h[k].spring) * 0.5f, 0);
            for (int i = 0; i < (h[k].y0 > 0 ? no : no - 1); i++) {
                LxVec2 a = o[i], b = o[(i + 1) % no];
                int q[4] = {weld(g, at3(&f, a.x, a.y, -t)), weld(g, at3(&f, b.x, b.y, -t)), weld(g, at3(&f, b.x, b.y, t)), weld(g, at3(&f, a.x, a.y, t))};
                face(g, q, 4, lx_sub3(mid, at3(&f, (a.x + b.x) * 0.5f, (a.y + b.y) * 0.5f, 0)), LX_FORGE_SLOT_INTERIOR);
            }
        }
        /* the top in one, and the bottom in a piece between each two doorways */
        for (int top = 0; top < 2; top++) {
            float y = top ? H : 0;
            for (int k = 0; k <= nh;) {
                int e = k, n = 0;
                while (e < nh && (top || h[e].y0 > 0)) e++;
                for (int side = 0; side < 2; side++) {
                    float z = side ? -t : t;
                    LxVec3 a = k ? at3(&f, h[k - 1].hi, y, z) : up3(side_start(l, w, side, 0), base + y);
                    LxVec3 b = e < nh ? at3(&f, h[e].lo, y, z) : up3(side_stop(l, w, side, 0), base + y);
                    id[n++] = weld(g, side ? b : a);
                    for (int i = 0; i < (e - k) * 2; i++) {
                        int j = side ? (e - k) * 2 - 1 - i : i;
                        const Hole *q = &h[k + j / 2];
                        id[n++] = weld(g, at3(&f, j & 1 ? q->hi : q->lo, y, z));
                    }
                    id[n++] = weld(g, side ? a : b);
                }
                face(g, id, n, lx_v3(0, top ? 1.0f : -1.0f, 0), LX_FORGE_SLOT_EXTERIOR);
                k = e + 1;
            }
        }
        for (int k = 0; k < 2; k++) {   /* an end that meets nothing */
            int en = 2 * w + k;
            if (l->ccw[en] != en) continue;
            LxVec2 a = left_pt(l, en, 0), b = right_pt(l, en, 0);
            int q[4] = {weld(g, up3(a, base)), weld(g, up3(b, base)), weld(g, up3(b, base + H)), weld(g, up3(a, base + H))};
            face(g, q, 4, lx_scale3(dir3(end_dir(p, en)), -1), side_slot(l, w, 0, outer));
        }
    }
    /* where three or more walls meet there's a piece in the middle, seen from above and below */
    bool *done = lx_calloc((size_t)l->ends + 1, 1);
    for (int e = 0; e < l->ends; e++) {
        if (done[e] || lx_forge_wall_level(p, e / 2) != level) continue;
        int n = 0, id[2][64];
        for (int k = e; !done[k]; k = l->ccw[k]) {
            done[k] = true;
            if (n == 64) continue;
            LxVec2 c = left_pt(l, k, 0);
            id[0][n] = weld(g, up3(c, base));
            id[1][n++] = weld(g, up3(c, base + H));
        }
        if (n < 3) continue;
        face(g, id[0], n, lx_v3(0, -1, 0), LX_FORGE_SLOT_EXTERIOR);
        face(g, id[1], n, lx_v3(0, 1, 0), LX_FORGE_SLOT_EXTERIOR);
    }
    lx_free(done);
}

/* a strip along the foot (or head) of the walls, turning every corner at its own distance out from them */
static void wall_trim(Gen *g, const Lay *l, int level, const bool *outer, bool outside, float y0, float y1, float proj) {
    const LxForgePlan *p = l->p;
    float base = lx_forge_level_base(p, level);
    for (int w = 0; w < p->wall_count; w++) {
        if (lx_forge_wall_level(p, w) != level) continue;
        Hole h[HOLES];
        int nh = wall_holes(l, w, h, HOLES);
        LxVec2 a = NODE(p->walls[w].a), d = end_dir(p, 2 * w), n = left_of(d);
        float t = p->walls[w].thickness * 0.5f;
        for (int side = 0; side < 2; side++) {
            if (outer[l->room_of[2 * w + side]] != outside) continue;
            float in = side ? -t : t, out = side ? -t - proj : t + proj;
            LxVec2 i0 = side_start(l, w, side, 0), o0 = side_start(l, w, side, proj);
            for (int k = 0; k <= nh; k++) {
                const Hole *q = k < nh ? &h[k] : NULL;
                float s0 = 0, s1 = 0;
                if (q) {
                    s0 = q->lo - pad(p, q->kind);
                    s1 = q->hi + pad(p, q->kind);
                    if (q->y0 - pad(p, q->kind) >= y1 || q->y1 + pad_top(p, q->kind) <= y0) continue;   /* it passes by */
                }
                LxVec2 i1 = q ? mad(mad(a, d, s0), n, in) : side_stop(l, w, side, 0), o1 = q ? mad(mad(a, d, s0), n, out) : side_stop(l, w, side, proj);
                LxVec2 f[4] = {i0, i1, o1, o0};
                if (dot(sub(i1, i0), d) > 0.002f && dot(sub(o1, o0), d) > 0.002f) block_flat(g, f, base + y0, base + y1, LX_FORGE_SLOT_TRIM);
                if (q) { i0 = mad(mad(a, d, s1), n, in); o0 = mad(mad(a, d, s1), n, out); }
            }
        }
        for (int k = 0; k < 2; k++) {   /* round the end of a wall that meets nothing */
            int e = 2 * w + k;
            if (l->ccw[e] != e || outer[l->room_of[e]] != outside) continue;
            LxVec2 f[4] = {left_pt(l, e, 0), right_pt(l, e, 0), right_pt(l, e, proj), left_pt(l, e, proj)};
            block_flat(g, f, base + y0, base + y1, LX_FORGE_SLOT_TRIM);
        }
    }
}

static void opening_trims(Gen *g, const Lay *l, int w) {
    const LxForgePlan *p = l->p;
    Hole h[HOLES];
    int nh = wall_holes(l, w, h, HOLES);
    Frame f = {NODE(p->walls[w].a), end_dir(p, 2 * w), left_of(end_dir(p, 2 * w)), lx_forge_level_base(p, lx_forge_wall_level(p, w))};
    float t = p->walls[w].thickness * 0.5f, H = p->heights[lx_forge_wall_level(p, w)];
    for (int k = 0; k < nh; k++) {
        LxVec2 o[ARC + 6];
        const Hole *q = &h[k];
        int n = hole_outline(q, o);
        bool window = lx_forge_opening_is_window(q->kind);
        const int T = LX_FORGE_SLOT_TRIM;
        if (q->kind == LX_FORGE_GRAND_DOORWAY) {
            float top = q->y1, head = lx_minf(H - top - 0.04f, 0.42f);
            for (int side = 0; side < 2; side++) {
                #define Z(v) (side ? -(t + (v)) : t + (v))
                for (int e = 0; e < 2; e++) {
                    float a = e ? q->hi : q->lo - PILLAR, b = a + PILLAR;
                    block_wall(g, &f, a - (e ? 0 : 0.04f), b + (e ? 0.04f : 0), 0, 0.22f, Z(0), Z(0.16f), T);        /* foot */
                    block_wall(g, &f, a + 0.03f, b - 0.03f, 0.22f, top - 0.14f, Z(0), Z(0.1f), T);                   /* shaft */
                    block_wall(g, &f, a - (e ? 0 : 0.04f), b + (e ? 0.04f : 0), top - 0.14f, top, Z(0), Z(0.16f), T);   /* capital */
                }
                block_wall(g, &f, q->lo - PILLAR, q->hi + PILLAR, top, top + head * 0.7f, Z(0), Z(0.12f), T);
                block_wall(g, &f, q->lo - PILLAR - 0.05f, q->hi + PILLAR + 0.05f, top + head * 0.7f, top + head, Z(0), Z(0.2f), T);
            }
        } else if (p->trims)
            for (int side = 0; side < 2; side++) bar_along(g, &f, o, n, window, p->trim_width, Z(0), Z(0.025f), T);
        #undef Z
        if (!window || !p->bars) continue;
        /* the frame, set in the middle of the wall, and its bars */
        LxVec2 in[ARC + 6];
        for (int i = 0; i < n; i++) in[i] = o[n - 1 - i];
        const float fw = 0.05f;
        bar_along(g, &f, in, n, true, fw, -0.03f, 0.03f, T);
        int cols = lx_clampi((int)roundf((q->hi - q->lo) / 0.6f), 1, 12);
        for (int i = 1; i < cols; i++) {
            float s = lx_lerpf(q->lo, q->hi, (float)i / (float)cols);
            block_wall(g, &f, s - 0.02f, s + 0.02f, q->y0 + fw * 0.5f, hole_top(q, s) - fw * 0.5f, -0.02f, 0.02f, T);
        }
        float mid = q->spring < q->y1 - 1e-4f ? q->spring : (q->y0 + q->y1) * 0.5f;
        if (mid - q->y0 > 0.3f) block_wall(g, &f, q->lo + fw * 0.5f, q->hi - fw * 0.5f, mid - 0.02f, mid + 0.02f, -0.022f, 0.022f, T);
        if (!p->panes) continue;
        int fr[ARC + 6], bk[ARC + 6];
        for (int i = 0; i < n; i++) { fr[i] = lx_forge_add_point(g->m, at3(&f, o[i].x, o[i].y, 0.004f)); bk[i] = lx_forge_add_point(g->m, at3(&f, o[i].x, o[i].y, -0.004f)); }
        LxVec3 c = at3(&f, (q->lo + q->hi) * 0.5f, (q->y0 + q->spring) * 0.5f, 0);
        for (int i = 0; i < n; i++) {
            int j = (i + 1) % n, e[4] = {fr[i], fr[j], bk[j], bk[i]};
            face(g, e, 4, lx_sub3(lx_lerp3(g->m->points[fr[i]], g->m->points[bk[j]], 0.5f), c), LX_FORGE_SLOT_GLASS);
        }
        face(g, fr, n, dir3(f.n), LX_FORGE_SLOT_GLASS);
        face(g, bk, n, lx_scale3(dir3(f.n), -1), LX_FORGE_SLOT_GLASS);
    }
}

/* a flat slab over `outline`, with a way through for each stairs of `holes` (storey `holes`; -1 none) */
static void slab(Gen *g, const LxForgePlan *p, const LxVec2 *outline, int n, int holes, float y0, float y1, int top, int under, int rim) {
    if (n < 3) return;
    int cap = n + (p->stair_count + 1) * 8;
    LxVec2 *q = lx_alloc(sizeof(LxVec2) * (size_t)cap);
    int *lo = lx_alloc(sizeof(int) * (size_t)cap * 2), *hi = lo + cap, *loop = lx_alloc(sizeof(int) * (size_t)cap), k = 0, np = 0;
    #define PUT(v) (q[np] = (v), lo[np] = lx_forge_add_point(g->m, up3(q[np], y0)), hi[np] = lx_forge_add_point(g->m, up3(q[np], y1)), np++)
    #define RIM(i, j, way) do { int e_[4] = {lo[i], lo[j], hi[j], hi[i]}; LxVec2 d_ = sub(q[j], q[i]); face(g, e_, 4, dir3(v2((way) * d_.y, -(way) * d_.x)), rim); } while (0)
    float way = poly_area(outline, n) > 0 ? 1.0f : -1.0f;
    for (int i = 0; i < n; i++) PUT(outline[i]);
    for (int i = 0; i < n; i++) { RIM(i, (i + 1) % n, way); loop[k++] = i; }
    for (int s = 0; s < p->stair_count && holes >= 0; s++) {
        if (p->stairs[s].level != holes) continue;
        LxVec2 r[4];
        stairs_quad(&p->stairs[s], 0, r, NULL);
        if (!poly_has(outline, n, r[0]) || !poly_has(outline, n, r[1]) || !poly_has(outline, n, r[2]) || !poly_has(outline, n, r[3])) continue;
        if (way < 0) { LxVec2 t = r[1]; r[1] = r[3]; r[3] = t; }
        int h0 = np;
        for (int i = 0; i < 4; i++) PUT(r[i]);
        for (int i = 0; i < 4; i++) RIM(h0 + i, h0 + (i + 1) % 4, -way);
        /* join it to the outline where nothing's between, and go round it the other way */
        int bi = -1, bj = 0;
        float best = 1e9f;
        for (int i = 0; i < k; i++)
            for (int j = 0; j < 4; j++) {
                LxVec2 a = q[loop[i]], b = q[h0 + j];
                float d = len(sub(b, a));
                bool clear = d < best;
                for (int e = 0; e < k && clear; e++) {
                    LxVec2 c = q[loop[e]], f = q[loop[(e + 1) % k]];
                    float x, y;
                    if (len(sub(c, a)) < 1e-6f || len(sub(f, a)) < 1e-6f) continue;
                    clear = !seg_cross(a, b, c, f, &x, &y);
                }
                for (int e = 0; e < 4 && clear; e++) {
                    float x, y;
                    if (e == j || (e + 1) % 4 == j) continue;
                    clear = !seg_cross(a, b, r[e], r[(e + 1) % 4], &x, &y);
                }
                if (clear) { best = d; bi = i; bj = j; }
            }
        if (bi < 0) continue;
        memmove(&loop[bi + 7], &loop[bi + 1], sizeof(int) * (size_t)(k - bi - 1));
        for (int i = 0; i < 5; i++) loop[bi + 1 + i] = h0 + (bj + 4 - i) % 4;
        loop[bi + 6] = loop[bi];
        k += 6;
    }
    int *id = lx_alloc(sizeof(int) * (size_t)k);
    for (int i = 0; i < k; i++) id[i] = hi[loop[i]];
    face(g, id, k, lx_v3(0, 1, 0), top);
    for (int i = 0; i < k; i++) id[i] = lo[loop[i]];
    face(g, id, k, lx_v3(0, -1, 0), under);
    #undef PUT
    #undef RIM
    lx_free(id); lx_free(q); lx_free(lo); lx_free(loop);
}

static void stairs_make(Gen *g, const Lay *l, int i, bool above) {
    const LxForgePlan *p = l->p;
    const LxForgeStairs *s = &p->stairs[i];
    LxVec2 q[4], d;
    stairs_quad(s, 0, q, &d);
    float base = lx_forge_level_base(p, s->level) + (s->level ? 0 : FLOOR_UP), top = lx_forge_level_base(p, s->level + 1), rise = top - base;
    int steps = lx_clampi((int)ceilf(rise / 0.185f), 2, 200);
    /* the side of them, pushed through their width; the last step up is onto the floor above */
    int n = 0, *side[2] = {lx_alloc(sizeof(int) * (size_t)(steps * 2 + 2)), lx_alloc(sizeof(int) * (size_t)(steps * 2 + 2))};
    LxVec2 nrm = left_of(d);
    for (int k = -1; k < steps * 2 - 1; k++) {
        float run = s->length * (float)((k + 1) / 2) / (float)(steps - 1), y = rise * (float)(k / 2 + 1) / (float)steps;
        if (k < 0) { run = 0; y = 0; }
        if (k == steps * 2 - 2) y = 0;   /* and down the back */
        run = lx_minf(run, s->length);
        for (int e = 0; e < 2; e++) side[e][n] = lx_forge_add_point(g->m, up3(mad(e ? q[3] : q[0], d, run), base + y));
        n++;
    }
    for (int k = 0; k < n; k++) {
        int j = (k + 1) % n, f[4] = {side[0][k], side[0][j], side[1][j], side[1][k]};
        LxVec3 a = g->m->points[f[0]], b = g->m->points[f[1]], out = k == n - 1 ? lx_v3(0, -1, 0) : k == n - 2 ? dir3(d) : fabsf(a.y - b.y) > 1e-5f ? lx_scale3(dir3(d), -1) : lx_v3(0, 1, 0);
        face(g, f, 4, out, LX_FORGE_SLOT_TRIM);
    }
    face(g, side[0], n, lx_scale3(dir3(nrm), -1), LX_FORGE_SLOT_TRIM);
    face(g, side[1], n, dir3(nrm), LX_FORGE_SLOT_TRIM);
    lx_free(side[0]); lx_free(side[1]);
    if (!p->rails || !above) return;
    /* a rail round the way through the floor above, but where you step off and where a wall already guards it */
    const float r = 0.06f;
    LxVec2 o[4];
    stairs_quad(s, r * 0.5f + 0.01f, o, NULL);
    bool on[4];
    static const int E[4][2] = {{0, 1}, {1, 2}, {2, 3}, {3, 0}};
    for (int k = 0; k < 4; k++) {
        on[k] = k != 1;
        for (int w = 0; w < p->wall_count && on[k]; w++) {
            if (lx_forge_wall_level(p, w) != s->level + 1) continue;
            LxVec2 m = lx_v2((q[E[k][0]].x + q[E[k][1]].x) * 0.5f, (q[E[k][0]].y + q[E[k][1]].y) * 0.5f);
            on[k] = seg_point(m, NODE(p->walls[w].a), NODE(p->walls[w].b)) - p->walls[w].thickness * 0.5f > 0.25f;
        }
    }
    bool post[4];
    for (int k = 0; k < 4; k++) post[k] = on[k] || on[(k + 3) % 4];
    for (int k = 0; k < 4; k++) {
        if (post[k]) {
            LxVec2 b[4] = {mad(mad(o[k], d, -r / 2), nrm, -r / 2), mad(mad(o[k], d, r / 2), nrm, -r / 2), mad(mad(o[k], d, r / 2), nrm, r / 2), mad(mad(o[k], d, -r / 2), nrm, r / 2)};
            block_flat(g, b, top, top + 1.02f, LX_FORGE_SLOT_TRIM);
        }
        if (!on[k]) continue;
        LxVec2 a = o[E[k][0]], b = o[E[k][1]], along = norm(sub(b, a)), across = left_of(along);
        float span = len(sub(b, a));
        LxVec2 bar[4] = {mad(mad(a, along, r / 2), across, -0.02f), mad(mad(b, along, -r / 2), across, -0.02f), mad(mad(b, along, -r / 2), across, 0.02f), mad(mad(a, along, r / 2), across, 0.02f)};
        block_flat(g, bar, top + 0.92f, top + 0.98f, LX_FORGE_SLOT_TRIM);
        int n_ = lx_maxi((int)(span / 0.13f), 1);
        for (int j = 1; j < n_; j++) {
            LxVec2 c = mad(a, along, span * (float)j / (float)n_);
            LxVec2 bal[4] = {mad(mad(c, along, -0.012f), across, -0.012f), mad(mad(c, along, 0.012f), across, -0.012f), mad(mad(c, along, 0.012f), across, 0.012f), mad(mad(c, along, -0.012f), across, 0.012f)};
            block_flat(g, bal, top, top + 0.92f, LX_FORGE_SLOT_TRIM);
        }
    }
}

/* four corners, all turning the same way: the shape a gable roof can sit on */
static int four_corners(const LxVec2 *q, int n, LxVec2 *r) {
    int k = 0;
    for (int i = 0; i < n; i++) {
        LxVec2 a = norm(sub(q[i], q[(i + n - 1) % n])), b = norm(sub(q[(i + 1) % n], q[i]));
        float c = cross(a, b);
        if (fabsf(c) < 0.02f) continue;
        if (c > 0 || k == 4 || fabsf(dot(a, b)) > 0.05f) return 0;
        r[k++] = q[i];
    }
    return k == 4 ? 4 : 0;
}
static void roof(Gen *g, const Lay *l, int e0, float y) {
    const LxForgePlan *p = l->p;
    LxVec2 *q = lx_alloc(LOOP_MAX(l)), *in = lx_alloc(LOOP_MAX(l)), r[4];
    bool parapet = p->roof == LX_FORGE_ROOF_PARAPET;
    int n = outline(l, e0, 0, in, NULL);
    outline(l, e0, parapet ? -0.22f : 0.3f, q, NULL);
    bool fits = alongside(in, q, n);
    if (parapet && !fits) parapet = false;
    outline(l, e0, fits && !parapet && p->roof != LX_FORGE_ROOF_PARAPET ? 0.3f : 0, q, NULL);
    if (p->roof == LX_FORGE_ROOF_GABLE && fits && four_corners(q, n, r)) {
        bool turned = len(sub(r[1], r[0])) < len(sub(r[2], r[1])) - 0.001f;   /* the same way for the roof and the gable under it */
        if (turned) { LxVec2 t = r[0]; r[0] = r[1]; r[1] = r[2]; r[2] = r[3]; r[3] = t; }
        /* r[0] -> r[1] is a long side; the ridge runs along it, half way across. Two slopes of an even thickness over a
         * solid gable, so the ends are closed */
        LxVec2 a = v2((r[0].x + r[3].x) / 2, (r[0].y + r[3].y) / 2), b = v2((r[1].x + r[2].x) / 2, (r[1].y + r[2].y) / 2);
        float rise = len(sub(r[3], r[0])) * 0.32f;
        const float T = 0.14f;
        int id[12];
        LxVec2 f[6] = {r[0], a, r[3], r[1], b, r[2]};
        for (int k = 0; k < 6; k++) {
            float h = k % 3 == 1 ? rise : 0;
            id[k] = lx_forge_add_point(g->m, up3(f[k], y + h));
            id[k + 6] = lx_forge_add_point(g->m, up3(f[k], y + h + T));
        }
        LxVec3 along = dir3(sub(b, a)), across = dir3(sub(r[3], r[0]));
        #define Q(a_, b_, c_, d_, o_, s_) do { int e_[4] = {id[a_], id[b_], id[c_], id[d_]}; face(g, e_, 4, o_, s_); } while (0)
        Q(6, 7, 10, 9, lx_v3(0, 1, 0), LX_FORGE_SLOT_ROOF);
        Q(7, 8, 11, 10, lx_v3(0, 1, 0), LX_FORGE_SLOT_ROOF);
        Q(0, 3, 9, 6, lx_scale3(across, -1), LX_FORGE_SLOT_TRIM);
        Q(2, 5, 11, 8, across, LX_FORGE_SLOT_TRIM);
        Q(0, 1, 4, 3, lx_v3(0, -1, 0), LX_FORGE_SLOT_TRIM);
        Q(1, 2, 5, 4, lx_v3(0, -1, 0), LX_FORGE_SLOT_TRIM);
        for (int e = 0; e < 2; e++) {
            LxVec3 o = e ? along : lx_scale3(along, -1);
            int s = e * 3;
            Q(s, s + 1, s + 7, s + 6, o, LX_FORGE_SLOT_TRIM);
            Q(s + 1, s + 2, s + 8, s + 7, o, LX_FORGE_SLOT_TRIM);
        }
        #undef Q
        /* the gable under it, flush with the walls */
        n = outline(l, e0, 0, in, NULL);
        LxVec2 s4[4];
        if (four_corners(in, n, s4)) {
            if (turned) { LxVec2 t = s4[0]; s4[0] = s4[1]; s4[1] = s4[2]; s4[2] = s4[3]; s4[3] = t; }
            float w0 = len(sub(r[3], r[0])), slope = rise / (w0 * 0.5f), ov = 0.3f;
            LxVec2 g0 = v2((s4[0].x + s4[3].x) / 2, (s4[0].y + s4[3].y) / 2), g1 = v2((s4[1].x + s4[2].x) / 2, (s4[1].y + s4[2].y) / 2);
            float eave = slope * ov + 0.01f;   /* just up into the slope, so there's no crack of light */
            LxVec2 fp[6] = {s4[0], g0, s4[3], s4[1], g1, s4[2]};
            int lo[6], hi[6];
            for (int k = 0; k < 6; k++) {
                lo[k] = lx_forge_add_point(g->m, up3(fp[k], y));
                hi[k] = lx_forge_add_point(g->m, up3(fp[k], y + (k % 3 == 1 ? rise + 0.01f : eave)));
            }
            #define Q(a_, b_, c_, d_, o_, s_) do { int e_[4] = {a_, b_, c_, d_}; face(g, e_, 4, o_, s_); } while (0)
            Q(hi[0], hi[1], hi[4], hi[3], lx_v3(0, 1, 0), LX_FORGE_SLOT_EXTERIOR);
            Q(hi[1], hi[2], hi[5], hi[4], lx_v3(0, 1, 0), LX_FORGE_SLOT_EXTERIOR);
            Q(lo[0], lo[3], hi[3], hi[0], lx_scale3(across, -1), LX_FORGE_SLOT_EXTERIOR);
            Q(lo[2], lo[5], hi[5], hi[2], across, LX_FORGE_SLOT_EXTERIOR);
            for (int e = 0; e < 2; e++) {
                int s = e * 3, f5[6] = {lo[s], lo[s + 1], lo[s + 2], hi[s + 2], hi[s + 1], hi[s]};
                face(g, f5, 6, e ? along : lx_scale3(along, -1), LX_FORGE_SLOT_EXTERIOR);
            }
            int f6[6] = {lo[0], lo[1], lo[2], lo[5], lo[4], lo[3]};
            face(g, f6, 6, lx_v3(0, -1, 0), LX_FORGE_SLOT_CEILING);
            #undef Q
        }
    } else {
        slab(g, p, q, n, -1, y, y + 0.2f, LX_FORGE_SLOT_ROOF, LX_FORGE_SLOT_CEILING, parapet ? LX_FORGE_SLOT_EXTERIOR : LX_FORGE_SLOT_TRIM);
        if (parapet) {   /* a low wall round the edge, and its coping */
            outline(l, e0, -0.18f, in, NULL);
            for (int k = 0; k < n; k++) {
                int j = (k + 1) % n;
                LxVec2 f[4] = {q[k], q[j], in[j], in[k]};
                block_flat(g, f, y + 0.2f, y + 0.9f, LX_FORGE_SLOT_EXTERIOR);
            }
            outline(l, e0, 0.04f, q, NULL);
            outline(l, e0, -0.22f, in, NULL);
            for (int k = 0; k < n; k++) {
                int j = (k + 1) % n;
                LxVec2 f[4] = {q[k], q[j], in[j], in[k]};
                block_flat(g, f, y + 0.9f, y + 0.98f, LX_FORGE_SLOT_TRIM);
            }
        }
    }
    lx_free(q); lx_free(in);
}

/* the mesh of a plan. `show`: LX_FORGE_SHOW_ALL, or only up to a storey, open from above, to work inside it */
void lx_forge_build_plan_view(LxForgeMesh *m, const LxForgePlan *p, int show, int top_level) {
    lx_forge_clear(m);
    m->material_count = LX_FORGE_SLOT_COUNT;
    Gen g = {m, NULL, 0, 0};
    Lay l = lay_make(p);
    LxVec2 *q = lx_alloc(LOOP_MAX(&l)), *in = lx_alloc(LOOP_MAX(&l));
    bool *outer = lx_calloc((size_t)l.loops + 1, 1), *done = lx_calloc((size_t)l.ends + 1, 1);
    for (int i = 0; i < l.loops; i++) outer[i] = loop_outer(&l, i);
    int last = show == LX_FORGE_SHOW_ALL ? p->levels - 1 : lx_clampi(top_level, 0, p->levels - 1);
    for (int k = 0; k <= last; k++) {
        float H = p->heights[k], base = lx_forge_level_base(p, k);
        walls_body(&g, &l, k, outer);
        if (p->trims && p->skirting > 0) wall_trim(&g, &l, k, outer, false, k ? 0 : FLOOR_UP * (p->floors ? 0.5f : 0), lx_minf(p->skirting, H * 0.4f), 0.02f);
        if (p->trims && p->cornice > 0) wall_trim(&g, &l, k, outer, false, H - lx_minf(p->cornice, H * 0.2f), H, 0.05f);
        if (p->trims && p->plinth > 0 && k == 0) wall_trim(&g, &l, k, outer, true, 0, lx_minf(p->plinth, H * 0.4f), 0.03f);
        for (int w = 0; w < p->wall_count; w++) if (lx_forge_wall_level(p, w) == k) opening_trims(&g, &l, w);
        for (int i = 0; i < p->stair_count; i++) if (p->stairs[i].level == k && k + 1 < p->levels) stairs_make(&g, &l, i, k < last);
        for (int i = 0; i < l.loops; i++) {
            if (loop_level(&l, i) != k) continue;
            if (l.room[i].inside && p->floors) {
                int n = loop_middle(&l, i, q);
                if (k == 0) slab(&g, p, q, n, -1, 0, FLOOR_UP, LX_FORGE_SLOT_FLOOR, LX_FORGE_SLOT_FLOOR, LX_FORGE_SLOT_FLOOR);
                else {   /* a room that hangs out past the storey below brings its own floor */
                    bool out = false;
                    for (int c = 0; c < n && !out; c++) {
                        bool held = false;
                        memset(done, 0, (size_t)l.ends + 1);
                        for (int e = 0; e < l.ends && !held; e++) {
                            if (done[e] || sticks_out(&l, e) || !outer[l.room_of[e]] || lx_forge_wall_level(p, e / 2) != k - 1) continue;
                            held = poly_has(in, outline(&l, e, 0.01f, in, done), q[c]);
                        }
                        out = !held;
                    }
                    if (out) slab(&g, p, q, n, k - 1, base - SLAB + 0.01f, base + 0.004f, LX_FORGE_SLOT_FLOOR, LX_FORGE_SLOT_CEILING, LX_FORGE_SLOT_EXTERIOR);
                }
            }
        }
        memset(done, 0, (size_t)l.ends + 1);
        for (int e = 0; e < l.ends; e++) {
            if (done[e] || sticks_out(&l, e) || !outer[l.room_of[e]] || lx_forge_wall_level(p, e / 2) != k) continue;
            int n = outline(&l, e, 0, q, done);
            if (k < p->levels - 1) {   /* the floor between this storey and the next */
                if (k < last) slab(&g, p, q, n, k, base + H, base + H + SLAB, LX_FORGE_SLOT_FLOOR, LX_FORGE_SLOT_CEILING, LX_FORGE_SLOT_EXTERIOR);
            } else if (show == LX_FORGE_SHOW_ALL && p->roof != LX_FORGE_ROOF_NONE) roof(&g, &l, e, base + H);
        }
    }
    lx_free(outer); lx_free(done); lx_free(q); lx_free(in); lx_free(g.weld);
    lay_free(&l);
}

void lx_forge_build_plan(LxForgeMesh *m) {
    if (!m->plan) m->plan = lx_forge_plan_new();
    lx_forge_build_plan_view(m, m->plan, LX_FORGE_SHOW_ALL, 0);
    static const char *names[LX_FORGE_SLOT_COUNT] = {NULL, "builtin:plaster", "builtin:white", "builtin:wood", "builtin:plaster", "builtin:slate", "builtin:glass"};
    for (int i = 1; i < LX_FORGE_SLOT_COUNT; i++) if (!m->materials[i][0]) lx_strcpy(m->materials[i], LX_REF_MAX, names[i]);
    m->modelled = false;
}
const char *lx_forge_slot_name(int slot) {
    static const char *n[LX_FORGE_MATERIALS] = {"Outside walls", "Inside walls", "Trims", "Floors", "Ceilings", "Roof", "Glass", "Extra"};
    return n[lx_clampi(slot, 0, LX_FORGE_MATERIALS - 1)];
}

/* ================================================================ doing things to it: each NULL, or why it couldn't */
static const char *settle(LxForgeMesh *m, LxForgePlan *next, bool join) {
    const char *why = join && !lx_forge_plan_join(next) ? "Too close to another wall: join them, or leave a gap" : lx_forge_plan_problem(next);
    if (why) { lx_forge_plan_free(next); return why; }
    lx_forge_plan_free(m->plan);
    m->plan = next;
    lx_forge_build_plan(m);
    return NULL;
}
const char *lx_forge_plan_try(LxForgeMesh *m, LxForgePlan *next) { return settle(m, next, true); }

const char *lx_forge_add_wall(LxForgeMesh *m, int level, LxVec2 from, LxVec2 to) {
    LxForgePlan *p = m->plan ? lx_forge_plan_copy(m->plan) : lx_forge_plan_new();
    level = lx_clampi(level, 0, p->levels - 1);
    LxVec2 a = v2(from.x, -from.y), b = v2(to.x, -to.y);
    if (len(sub(b, a)) < 0.1f) { lx_forge_plan_free(p); return "That wall is too short"; }
    int na = node_add(p, a, level), nb = node_add(p, b, level);
    LxForgeWall w = {na, nb, p->thickness, {0, 0}};
    LX_VEC_PUSH(p->walls, p->wall_count, p->wall_cap, w);
    return settle(m, p, true);
}
const char *lx_forge_add_room(LxForgeMesh *m, int level, LxVec2 from, LxVec2 to) {
    LxForgePlan *p = m->plan ? lx_forge_plan_copy(m->plan) : lx_forge_plan_new();
    level = lx_clampi(level, 0, p->levels - 1);
    if (fabsf(from.x - to.x) < 0.5f || fabsf(from.y - to.y) < 0.5f) { lx_forge_plan_free(p); return "That room is too small"; }
    LxVec2 c[4] = {v2(from.x, -from.y), v2(to.x, -from.y), v2(to.x, -to.y), v2(from.x, -to.y)};
    int id[4];
    for (int i = 0; i < 4; i++) id[i] = node_add(p, c[i], level);
    for (int i = 0; i < 4; i++) {
        LxForgeWall w = {id[i], id[(i + 1) % 4], p->thickness, {0, 0}};
        LX_VEC_PUSH(p->walls, p->wall_count, p->wall_cap, w);
    }
    return settle(m, p, true);
}
int lx_forge_add_opening(LxForgeMesh *m, int wall, int kind, float at) {
    if (!m->plan || wall < 0 || wall >= m->plan->wall_count) return -1;
    LxForgeOpening o = lx_forge_opening_default(kind);
    o.wall = wall;
    o.at = at;
    if (!lx_forge_plan_fit(m->plan, -1, &o)) return -1;
    LX_VEC_PUSH(m->plan->openings, m->plan->opening_count, m->plan->opening_cap, o);
    lx_forge_build_plan(m);
    return m->plan->opening_count - 1;
}
/* a storey on top, with the outside walls of the one below; its doorways become windows */
const char *lx_forge_add_storey(LxForgeMesh *m) {
    if (!m->plan || !m->plan->wall_count) return "Draw some walls first";
    if (m->plan->levels >= LX_FORGE_LEVELS) return "That's as many storeys as a building can have";
    LxForgePlan *p = lx_forge_plan_copy(m->plan);
    int below = p->levels - 1, level = p->levels++;
    p->heights[level] = p->heights[below];
    Lay l = lay_make(m->plan);
    int walls = p->wall_count, openings = p->opening_count;
    int *map = lx_alloc(sizeof(int) * (size_t)walls);
    for (int w = 0; w < walls; w++) {
        map[w] = -1;
        if (lx_forge_wall_level(p, w) != below) continue;
        int rl = l.room_of[2 * w], rr = l.room_of[2 * w + 1];
        if (rl == rr || !(loop_outer(&l, rl) || loop_outer(&l, rr))) continue;
        LxForgeWall k = p->walls[w];
        k.a = node_add(p, NODE(k.a), level);
        k.b = node_add(p, NODE(k.b), level);
        map[w] = p->wall_count;
        LX_VEC_PUSH(p->walls, p->wall_count, p->wall_cap, k);
    }
    lay_free(&l);
    for (int i = 0; i < openings; i++) {
        LxForgeOpening o = p->openings[i];
        if (map[o.wall] < 0) continue;
        if (!lx_forge_opening_is_window(o.kind)) { float at = o.at; int kind = o.kind == LX_FORGE_ARCHWAY ? LX_FORGE_ARCHED_WINDOW : LX_FORGE_WINDOW; o = lx_forge_opening_default(kind); o.at = at; o.wall = p->openings[i].wall; }
        o.wall = map[o.wall];
        LX_VEC_PUSH(p->openings, p->opening_count, p->opening_cap, o);
    }
    lx_free(map);
    return settle(m, p, false);
}
const char *lx_forge_remove_storey(LxForgeMesh *m, int level) {
    if (!m->plan || m->plan->levels < 2) return "A building needs one storey";
    LxForgePlan *p = lx_forge_plan_copy(m->plan);
    for (int w = p->wall_count - 1; w >= 0; w--) if (lx_forge_wall_level(p, w) == level) wall_drop(p, w, -1);
    nodes_unused_drop(p);
    for (int i = 0; i < p->node_count; i++) if (p->nodes[i].level > level) p->nodes[i].level--;
    for (int i = p->stair_count - 1; i >= 0; i--) {
        if (p->stairs[i].level == level) { lx_forge_plan_remove_stairs(p, i); continue; }
        if (p->stairs[i].level > level) p->stairs[i].level--;
        if (p->stairs[i].level + 1 >= p->levels - 1) lx_forge_plan_remove_stairs(p, i);
    }
    memmove(&p->heights[level], &p->heights[level + 1], sizeof(float) * (size_t)(LX_FORGE_LEVELS - 1 - level));
    p->levels--;
    /* stairs whose rooms have changed round them go too, rather than leave a building that can't be made */
    while (p->stair_count && lx_forge_plan_problem(p)) p->stair_count--;
    return settle(m, p, false);
}
const char *lx_forge_add_stairs(LxForgeMesh *m, LxForgeStairs s) {
    if (!m->plan) return "Draw some walls first";
    LxForgePlan *p = lx_forge_plan_copy(m->plan);
    LX_VEC_PUSH(p->stairs, p->stair_count, p->stair_cap, s);
    const char *why = lx_forge_stairs_blocked(p, p->stair_count - 1);
    if (why) { lx_forge_plan_free(p); return why; }
    return settle(m, p, false);
}

/* what a new Building starts as */
void lx_forge_plan_start(LxForgeMesh *m) {
    lx_forge_plan_free(m->plan);
    m->plan = NULL;
    lx_forge_add_room(m, 0, v2(-3, -2), v2(3, 2));
    lx_forge_add_opening(m, 2, LX_FORGE_DOORWAY, 3);
    lx_forge_add_opening(m, 0, LX_FORGE_WINDOW, 3);
}

/* ================================================================ saving */
void lx_forge_plan_write(LxStrBuf *sb, const LxForgePlan *p) {
    lx_sb_printf(sb, "forge.plan = %d %.6g %.6g %.6g %.6g %.6g %d %d %d %d %d %d\n", p->levels, p->thickness, p->trim_width, p->skirting, p->cornice, p->plinth,
                 p->roof, p->trims, p->floors, p->bars, p->panes, p->rails);
    lx_sb_printf(sb, "forge.storeys =");
    for (int i = 0; i < p->levels; i++) lx_sb_printf(sb, " %.6g", p->heights[i]);
    lx_sb_printf(sb, "\n");
    for (int i = 0; i < p->node_count; i++) lx_sb_printf(sb, "forge.node = %.7g %.7g %d\n", p->nodes[i].x, p->nodes[i].z, p->nodes[i].level);
    for (int i = 0; i < p->wall_count; i++) lx_sb_printf(sb, "forge.wall = %d %d %.6g %d %d\n", p->walls[i].a, p->walls[i].b, p->walls[i].thickness, p->walls[i].paint[0], p->walls[i].paint[1]);
    for (int i = 0; i < p->opening_count; i++) {
        const LxForgeOpening *o = &p->openings[i];
        lx_sb_printf(sb, "forge.opening = %d %d %.7g %.6g %.6g %.6g\n", o->wall, o->kind, o->at, o->width, o->height, o->sill);
    }
    for (int i = 0; i < p->stair_count; i++) {
        const LxForgeStairs *s = &p->stairs[i];
        lx_sb_printf(sb, "forge.stairs = %d %.7g %.7g %d %.6g %.6g\n", s->level, s->x, s->z, s->turn, s->width, s->length);
    }
}
bool lx_forge_plan_read(LxForgeMesh *m, const char *field, const char *value) {
    if (!strcmp(field, "plan")) {
        lx_forge_plan_free(m->plan);
        LxForgePlan *p = m->plan = lx_forge_plan_new();
        int b[5] = {1, 1, 1, 0, 1};
        sscanf(value, "%d %f %f %f %f %f %d %d %d %d %d %d", &p->levels, &p->thickness, &p->trim_width, &p->skirting, &p->cornice, &p->plinth, &p->roof, &b[0], &b[1], &b[2], &b[3], &b[4]);
        p->levels = lx_clampi(p->levels, 1, LX_FORGE_LEVELS);
        p->roof = lx_clampi(p->roof, 0, LX_FORGE_ROOF_COUNT - 1);
        p->thickness = lx_clampf(p->thickness, 0.05f, 2);
        p->trims = b[0]; p->floors = b[1]; p->bars = b[2]; p->panes = b[3]; p->rails = b[4];
        return true;
    }
    LxForgePlan *p = m->plan;
    if (!p) return false;
    if (!strcmp(field, "storeys")) {
        const char *s = value;
        char *end;
        for (int i = 0; i < p->levels; i++, s = end) {
            float h = strtof(s, &end);
            if (end == s) break;
            p->heights[i] = lx_clampf(h, 1, 100);
        }
    } else if (!strcmp(field, "node")) {
        LxForgeNode n = {0, 0, 0};
        if (sscanf(value, "%f %f %d", &n.x, &n.z, &n.level) < 2) return true;
        n.level = lx_clampi(n.level, 0, p->levels - 1);
        LX_VEC_PUSH(p->nodes, p->node_count, p->node_cap, n);
    } else if (!strcmp(field, "wall")) {
        LxForgeWall w = {-1, -1, p->thickness, {0, 0}};
        sscanf(value, "%d %d %f %d %d", &w.a, &w.b, &w.thickness, &w.paint[0], &w.paint[1]);
        if (w.a < 0 || w.b < 0 || w.a >= p->node_count || w.b >= p->node_count || w.a == w.b || p->nodes[w.a].level != p->nodes[w.b].level) return true;
        w.thickness = lx_clampf(w.thickness, 0.05f, 2);
        LX_VEC_PUSH(p->walls, p->wall_count, p->wall_cap, w);
    } else if (!strcmp(field, "opening")) {
        LxForgeOpening o = {-1, 0, 0, 1, 1, 0};
        sscanf(value, "%d %d %f %f %f %f", &o.wall, &o.kind, &o.at, &o.width, &o.height, &o.sill);
        if (o.wall < 0 || o.wall >= p->wall_count || o.kind < 0 || o.kind >= LX_FORGE_OPENING_COUNT) return true;
        LX_VEC_PUSH(p->openings, p->opening_count, p->opening_cap, o);
    } else if (!strcmp(field, "stairs")) {
        LxForgeStairs s = {0, 0, 0, 0, 1, 3};
        if (sscanf(value, "%d %f %f %d %f %f", &s.level, &s.x, &s.z, &s.turn, &s.width, &s.length) == 6 && s.level >= 0 && s.level < p->levels - 1) LX_VEC_PUSH(p->stairs, p->stair_count, p->stair_cap, s);
    } else return false;
    return true;
}
