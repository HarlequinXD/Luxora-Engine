/* Luxora Editor: Lux Forge's Build mode, for making buildings by hand.
 *
 * A Building is a plan (src/forge/forge_plan.c): this draws and edits it right in the Scene view, one storey at a time.
 * Tools: Select, Wall, Room, each kind of opening, Stairs. "Inside" opens the building up at the storey being worked
 * on, so its rooms can be reached from above; "Outside" shows all of it. Walls, points, openings and stairs are dragged
 * where they should go; a drag starts from the plan as it was and is tried afresh every frame, so a place that wouldn't
 * build is never taken: the building stays at the last one that did, and the bar at the bottom says why. */
#include "editor.h"
#include "forge/forge_internal.h"

enum { B_SELECT, B_WALL, B_ROOM, B_OPENING, B_STAIRS = B_OPENING + LX_FORGE_OPENING_COUNT, B_TOOLS };
static const struct { const char *name, *help, *how; } k_tools[B_TOOLS] = {
    {"Select", "Pick and drag walls, their ends, openings and stairs.", "Click to pick, drag to move. Delete removes"},
    {"Wall", "Draw walls, end to end. They join onto any wall they meet.", "Click where the wall starts, then where it goes. Esc stops"},
    {"Room", "Drag out four walls at once.", "Drag from corner to corner"},
    {"Doorway", "Click a wall for a doorway.", "Click a wall. Shift keeps the tool for more"},
    {"Archway", "Click a wall for a doorway with a round top.", "Click a wall. Shift keeps the tool for more"},
    {"Grand Door", "Click a wall for a doorway with pillars and a head over it.", "Click a wall. Shift keeps the tool for more"},
    {"Window", "Click a wall for a window.", "Click a wall. Shift keeps the tool for more"},
    {"Arch Window", "Click a wall for a window with a round top.", "Click a wall. Shift keeps the tool for more"},
    {"Wide Gap", "Click a wall for a wide opening between two rooms.", "Click a wall. Shift keeps the tool for more"},
    {"Stairs", "Put stairs in a room, up to the storey above.", "Click in a room. R turns them"},
};
enum { SEL_NONE, SEL_NODE, SEL_WALL, SEL_OPENING, SEL_STAIRS };
enum { GRAB_ALL, GRAB_LEFT, GRAB_RIGHT, GRAB_TOP, GRAB_BOTTOM };   /* an opening: all of it, or one side */
typedef struct Pick { int kind, index, grab; } Pick;

static bool g_on, g_inside, g_together = true;
static int g_tool, g_level, g_turn;
static LxEntity g_entity;
static Pick g_sel, g_hover;
static char g_why[160];                 /* why the last thing tried couldn't be */
static struct {
    bool on, moved;
    LxForgePlan *from;                  /* the plan as it was when the drag began */
    LxVec2 at;                          /* where on the ground it was taken hold of */
    float s, y;                         /* and on a wall */
    LxVec2 drop;                        /* a point: where it is now */
} D;
static bool g_chain;                    /* drawing walls: from here */
static LxVec2 g_from;
static bool g_rooming;
static LxVec2 g_cursor;                 /* x, z on the storey's floor, snapped */
static bool g_cursor_ok, g_cursor_joined;
static LxForgeOpening g_ghost;          /* an opening about to be put in */
static bool g_ghost_on, g_ghost_fits;

static LxForgeMesh *building(void) {
    LxForgeMesh *m = ED.scene && ED.selected && lx_entity_valid(ED.scene, ED.selected) ? lx_get_forge(ED.scene, ED.selected) : NULL;
    return m && m->plan && !m->modelled && m->shape.shape == LX_FORGE_BUILDING ? m : NULL;
}
bool ed_build_picked(void) { return building() != NULL; }
bool ed_build_editing(void) { return g_on && ED.play == ED_EDIT && building() && !ed_viewport_showing_game(); }

static void pick_none(void) { g_sel.kind = g_hover.kind = SEL_NONE; }
static void drag_end(void) { lx_forge_plan_free(D.from); memset(&D, 0, sizeof D); }
static void tool_set(int t) {
    g_tool = t;
    g_chain = g_rooming = g_ghost_on = false;
    g_why[0] = 0;
    if (t != B_SELECT) pick_none();
    ED.inspector_dirty = true;
}
static void say(const char *why) { lx_strcpy(g_why, sizeof g_why, why ? why : ""); }
static void changed(bool commit) {
    lx_forge_changed(ED.scene, ED.selected);
    ed_mark_changed();
    if (commit) { ed_commit(); ED.inspector_dirty = true; }
}

void ed_build_frame(void) {
    LxForgeMesh *m = building();
    if (ED.selected != g_entity) {
        g_entity = ED.selected;
        g_on = m != NULL;       /* a building picked is a building to work on */
        g_level = 0;
        drag_end();
        tool_set(B_SELECT);
        pick_none();
    }
    if (m) {
        const LxForgePlan *p = m->plan;
        g_level = lx_clampi(g_level, 0, p->levels - 1);
        int n = g_sel.kind == SEL_NODE ? p->node_count : g_sel.kind == SEL_WALL ? p->wall_count : g_sel.kind == SEL_OPENING ? p->opening_count : p->stair_count;
        if (g_sel.kind && g_sel.index >= n) { pick_none(); ED.inspector_dirty = true; }
    }
    lx_forge_show_inside(m ? m->uid : 0, m && g_on && g_inside && ED.play == ED_EDIT ? g_level : -1);
}

/* ================================================================ where the mouse is */
static LxMat4 world(void) { return lx_entity_world_matrix(ED.scene, ED.selected); }
static bool to_screen(LxVec3 p, LxVec2 *s) { return ed_viewport_to_screen(lx_mat4_point(world(), p), s); }
static float base(const LxForgePlan *p) { return lx_forge_level_base(p, g_level); }
static LxVec2 node_xz(const LxForgePlan *p, int n) { return lx_v2(p->nodes[n].x, p->nodes[n].z); }
static LxVec2 sub2(LxVec2 a, LxVec2 b) { return lx_v2(a.x - b.x, a.y - b.y); }
static float len2(LxVec2 a) { return sqrtf(a.x * a.x + a.y * a.y); }
static float dot2(LxVec2 a, LxVec2 b) { return a.x * b.x + a.y * b.y; }
static bool on_plane(LxRay r, float y, LxVec2 *at) {
    if (fabsf(r.dir.y) < 1e-6f) return false;
    float t = (y - r.origin.y) / r.dir.y;
    if (t <= 0) return false;
    at->x = r.origin.x + r.dir.x * t;
    at->y = r.origin.z + r.dir.z * t;
    return fabsf(at->x) < 1e4f && fabsf(at->y) < 1e4f;
}
/* a wall's own directions in (x, z): along it, and out to its left */
static void wall_axes(const LxForgePlan *p, int w, LxVec2 *a, LxVec2 *d, LxVec2 *n, float *len) {
    *a = node_xz(p, p->walls[w].a);
    LxVec2 v = sub2(node_xz(p, p->walls[w].b), *a);
    *len = lx_maxf(len2(v), 1e-6f);
    *d = lx_v2(v.x / *len, v.y / *len);
    *n = lx_v2(d->y, -d->x);
}
/* where a ray goes into a wall: how far along it, how high, and the ray's distance */
static bool ray_wall(const LxForgePlan *p, int w, LxRay r, float *t, float *s, float *y) {
    LxVec2 a, d, n;
    float len, b = lx_forge_level_base(p, lx_forge_wall_level(p, w)), H = p->heights[lx_forge_wall_level(p, w)], th = p->walls[w].thickness * 0.5f;
    wall_axes(p, w, &a, &d, &n, &len);
    LxVec2 o = sub2(lx_v2(r.origin.x, r.origin.z), a), v = lx_v2(r.dir.x, r.dir.z);
    float from[3] = {dot2(o, d), r.origin.y - b, dot2(o, n)}, go[3] = {dot2(v, d), r.dir.y, dot2(v, n)}, lo[3] = {0, 0, -th}, hi[3] = {len, H, th};
    float t0 = 0, t1 = 1e9f;
    for (int i = 0; i < 3; i++) {
        if (fabsf(go[i]) < 1e-9f) { if (from[i] < lo[i] || from[i] > hi[i]) return false; continue; }
        float x = (lo[i] - from[i]) / go[i], z = (hi[i] - from[i]) / go[i];
        t0 = lx_maxf(t0, lx_minf(x, z));
        t1 = lx_minf(t1, lx_maxf(x, z));
    }
    if (t0 > t1) return false;
    *t = t0;
    *s = from[0] + go[0] * t0;
    *y = from[1] + go[1] * t0;
    return true;
}
/* where it crosses the middle of the wall (as if that went on for ever) */
static bool ray_middle(const LxForgePlan *p, int w, LxRay r, float *s, float *y) {
    LxVec2 a, d, n;
    float len;
    wall_axes(p, w, &a, &d, &n, &len);
    LxVec2 o = sub2(lx_v2(r.origin.x, r.origin.z), a), v = lx_v2(r.dir.x, r.dir.z);
    float g = dot2(v, n);
    if (fabsf(g) < 1e-6f) return false;
    float t = -dot2(o, n) / g;
    if (t <= 0) return false;
    *s = dot2(o, d) + dot2(v, d) * t;
    *y = r.origin.y + r.dir.y * t - lx_forge_level_base(p, lx_forge_wall_level(p, w));
    return true;
}
static int wall_under(const LxForgePlan *p, LxRay r, float *s, float *y) {
    int best = -1;
    float bt = 1e30f, t, a, b;
    for (int w = 0; w < p->wall_count; w++) {
        if (g_inside && lx_forge_wall_level(p, w) != g_level) continue;
        if (ray_wall(p, w, r, &t, &a, &b) && t < bt) { bt = t; best = w; *s = a; *y = b; }
    }
    return best;
}
static float snap(float v) { return ed_snapping() ? ed_snap_grid(v) : v; }

/* the mouse on the floor, drawn to what's near: a point, a wall, in line with another point, else the grid.
 * `skip` leaves out a point being moved, and its walls */
static LxVec2 snap_point(const LxForgePlan *p, LxVec2 at, int skip, bool *joined) {
    float best = 0.3f;
    LxVec2 got = at;
    *joined = false;
    for (int i = 0; i < p->node_count; i++) {
        float d = len2(sub2(node_xz(p, i), at));
        if (i != skip && p->nodes[i].level == g_level && d < best) { best = d; got = node_xz(p, i); *joined = true; }
    }
    if (*joined) return got;
    best = 0.25f;
    for (int w = 0; w < p->wall_count; w++) {
        if (lx_forge_wall_level(p, w) != g_level || p->walls[w].a == skip || p->walls[w].b == skip) continue;
        LxVec2 a, d, n;
        float len;
        wall_axes(p, w, &a, &d, &n, &len);
        float s = dot2(sub2(at, a), d), off = fabsf(dot2(sub2(at, a), n));
        if (s < 0 || s > len || off > best) continue;
        best = off;
        s = lx_clampf(snap(s), 0, len);
        /* square across from where the wall being drawn starts */
        if (g_chain) { float q = dot2(sub2(g_from, a), d); if (fabsf(q - s) < 0.3f && q > 0 && q < len) s = q; }
        got = lx_v2(a.x + d.x * s, a.y + d.y * s);
        *joined = true;
    }
    if (*joined) return got;
    float bx = 0.15f, bz = 0.15f;
    got = lx_v2(snap(at.x), snap(at.y));
    for (int i = 0; i <= p->node_count; i++) {
        LxVec2 q = i < p->node_count ? node_xz(p, i) : g_from;
        if (i == skip || (i == p->node_count && !g_chain)) continue;
        if (fabsf(q.x - at.x) < bx) { bx = fabsf(q.x - at.x); got.x = q.x; }
        if (fabsf(q.y - at.y) < bz) { bz = fabsf(q.y - at.y); got.y = q.y; }
    }
    return got;
}

static float px(LxVec2 a) { return len2(sub2(a, lx_mouse_pos())); }
static LxVec3 on_wall(const LxForgePlan *p, int w, float s, float y, float out) {
    LxVec2 a, d, n;
    float len;
    wall_axes(p, w, &a, &d, &n, &len);
    return lx_v3(a.x + d.x * s + n.x * out, lx_forge_level_base(p, lx_forge_wall_level(p, w)) + y, a.y + d.y * s + n.y * out);
}
static LxVec3 node_top(const LxForgePlan *p, int n) {
    int l = p->nodes[n].level;
    return lx_v3(p->nodes[n].x, lx_forge_level_base(p, l) + p->heights[l], p->nodes[n].z);
}
static void stairs_corners(const LxForgePlan *p, const LxForgeStairs *s, LxVec3 *c) {
    static const float X[4] = {1, 0, -1, 0}, Z[4] = {0, -1, 0, 1};
    float dx = X[s->turn & 3], dz = Z[s->turn & 3], l = s->length * 0.5f, w = s->width * 0.5f, y0 = lx_forge_level_base(p, s->level), y1 = lx_forge_level_base(p, s->level + 1);
    for (int i = 0; i < 4; i++) {
        float a = i == 1 || i == 2 ? l : -l, b = i >= 2 ? w : -w;
        c[i] = lx_v3(s->x + dx * a + dz * b, i == 1 || i == 2 ? y1 : y0, s->z + dz * a - dx * b);
    }
}
static bool ray_tri(LxRay r, LxVec3 a, LxVec3 b, LxVec3 c, float *t) {
    LxVec3 e1 = lx_sub3(b, a), e2 = lx_sub3(c, a), q = lx_cross3(r.dir, e2), s = lx_sub3(r.origin, a), k = lx_cross3(s, e1);
    float det = lx_dot3(e1, q);
    if (fabsf(det) < 1e-9f) return false;
    float u = lx_dot3(s, q) / det, v = lx_dot3(r.dir, k) / det;
    *t = lx_dot3(e2, k) / det;
    return u >= 0 && v >= 0 && u + v <= 1 && *t > 0;
}

static Pick pick_at(const LxForgePlan *p, LxRay r) {
    Pick k = {SEL_NONE, 0, GRAB_ALL};
    LxVec2 s;
    float reach = 11 * ui_scale(ED.ui), best = reach;
    if (g_sel.kind == SEL_OPENING) {   /* the sides of the one that's picked, to make it bigger or smaller */
        const LxForgeOpening *o = &p->openings[g_sel.index];
        float lo, hi, y0, y1;
        if (lx_forge_opening_rect(p, g_sel.index, &lo, &hi, &y0, &y1)) {
            float mid = (lo + hi) * 0.5f, my = (y0 + y1) * 0.5f;
            LxVec3 h[4] = {on_wall(p, o->wall, lo, my, 0), on_wall(p, o->wall, hi, my, 0), on_wall(p, o->wall, mid, y1, 0), on_wall(p, o->wall, mid, y0, 0)};
            for (int i = 0; i < (lx_forge_opening_is_window(o->kind) ? 4 : 3); i++)
                if (to_screen(h[i], &s) && px(s) < best) { best = px(s); k = g_sel; k.grab = GRAB_LEFT + i; }
            if (k.kind) return k;
        }
    }
    for (int i = 0; i < p->node_count; i++)
        if (p->nodes[i].level == g_level && to_screen(node_top(p, i), &s) && px(s) < best) { best = px(s); k.kind = SEL_NODE; k.index = i; }
    if (k.kind) return k;
    float bt = 1e30f, t, a, y;
    for (int w = 0; w < p->wall_count; w++) {
        if (g_inside && lx_forge_wall_level(p, w) != g_level) continue;
        if (!ray_wall(p, w, r, &t, &a, &y) || t >= bt) continue;
        bt = t;
        k.kind = SEL_WALL;
        k.index = w;
        for (int i = 0; i < p->opening_count; i++) {
            float lo, hi, y0, y1, ms, my;
            if (p->openings[i].wall != w || !lx_forge_opening_rect(p, i, &lo, &hi, &y0, &y1)) continue;
            bool in = a > lo && a < hi && y > y0 && y < y1;
            if (!in && ray_middle(p, w, r, &ms, &my)) in = ms > lo && ms < hi && my > y0 && my < y1;
            if (in) { k.kind = SEL_OPENING; k.index = i; }
        }
    }
    for (int i = 0; i < p->stair_count; i++) {
        if (p->stairs[i].level != g_level && g_inside) continue;
        LxVec3 c[4];
        stairs_corners(p, &p->stairs[i], c);
        if ((ray_tri(r, c[0], c[1], c[2], &t) || ray_tri(r, c[0], c[2], c[3], &t)) && t < bt) { bt = t; k.kind = SEL_STAIRS; k.index = i; }
    }
    return k;
}

/* ================================================================ dragging */
static bool try_plan(LxForgeMesh *m, LxForgePlan *next) {
    const char *why = g_sel.kind == SEL_STAIRS ? lx_forge_stairs_blocked(next, g_sel.index) : NULL;
    if (why) lx_forge_plan_free(next);
    else why = lx_forge_plan_try(m, next);
    say(why);
    if (!why) changed(false);
    return !why;
}
/* moves point n of q, and with "storeys together" the ones straight over and under it */
static void move_with_storeys(LxForgePlan *q, int n, LxVec2 to) {
    int others[LX_FORGE_LEVELS], k = 0;
    for (int l = 0; g_together && l < q->levels; l++) {
        int o = l == q->nodes[n].level ? -1 : lx_forge_plan_node_on(q, n, l);
        if (o >= 0) others[k++] = o;
    }
    lx_forge_plan_move_node(q, n, to.x, to.y);
    for (int i = 0; i < k; i++) lx_forge_plan_move_node(q, others[i], to.x, to.y);
}
static void drag_wall(LxForgeMesh *m, LxVec2 at) {
    const LxForgePlan *p = D.from;
    LxVec2 a, d, n, a2, d2, n2;
    float len, l2;
    int w = g_sel.index;
    wall_axes(p, w, &a, &d, &n, &len);
    float by = dot2(sub2(at, D.at), n);
    if (ed_snapping()) {   /* straight walls land on the grid; others move in steps of it */
        float line = dot2(a, n);
        by = fabsf(d.x) < 1e-4f || fabsf(d.y) < 1e-4f ? ed_snap_grid(line + by) - line : ed_snap_grid(by);
    }
    /* all of the straight run it's in goes along, so a wall that others meet stays straight */
    bool *go = lx_calloc((size_t)p->node_count + 1, 1);
    go[p->walls[w].a] = go[p->walls[w].b] = true;
    for (bool more = true; more;) {
        more = false;
        for (int u = 0; u < p->wall_count; u++) {
            if (go[p->walls[u].a] == go[p->walls[u].b]) continue;
            wall_axes(p, u, &a2, &d2, &n2, &l2);
            if (fabsf(dot2(d2, n)) < 0.01f) more = go[p->walls[u].a] = go[p->walls[u].b] = true;
        }
    }
    LxForgePlan *q = lx_forge_plan_copy(p);
    for (int i = 0; i < p->node_count; i++)
        if (go[i]) { LxVec2 to = node_xz(p, i); move_with_storeys(q, i, lx_v2(to.x + n.x * by, to.y + n.y * by)); }
    lx_free(go);
    try_plan(m, q);
}
static void drag_opening(LxForgeMesh *m, LxRay r) {
    const LxForgePlan *p = D.from;
    int i = g_sel.index;
    LxForgeOpening o = p->openings[i];
    float s = 0, y = 0, lo, hi, y0, y1;
    if (!lx_forge_opening_rect(p, i, &lo, &hi, &y0, &y1)) return;
    if (g_sel.grab == GRAB_ALL) {   /* along its wall, and round onto any other the mouse goes over */
        float os, oy;
        int over = wall_under(p, r, &os, &oy);
        bool own = ray_middle(p, o.wall, r, &s, &y) && s > -0.2f && s < lx_forge_wall_length(p, o.wall) + 0.2f && y > -0.5f && y < p->heights[lx_forge_wall_level(p, o.wall)] + 0.5f;
        if (over >= 0 && over != o.wall && !own) { o.wall = over; o.at = os; }
        else if (ray_middle(p, o.wall, r, &s, &y)) {
            o.at = snap((lo + hi) * 0.5f + s - D.s);
            if (fabsf(y - D.y) > 0.2f) o.sill = snap(y0 + y - D.y);   /* up and down only when it's meant */
        } else return;
    } else {
        if (!ray_middle(p, o.wall, r, &s, &y)) return;
        float a = lo, b = hi, c = y0, e = y1;
        if (g_sel.grab == GRAB_LEFT) a = lx_minf(snap(s), hi - 0.3f);
        if (g_sel.grab == GRAB_RIGHT) b = lx_maxf(snap(s), lo + 0.3f);
        if (g_sel.grab == GRAB_TOP) e = lx_maxf(snap(y), y0 + 0.3f);
        if (g_sel.grab == GRAB_BOTTOM) c = lx_minf(snap(y), y1 - 0.3f);
        o.at = (a + b) * 0.5f; o.width = b - a; o.sill = c; o.height = e - c;
    }
    if (!lx_forge_plan_fit(p, i, &o)) { say("There's no room for it there"); return; }
    LxForgePlan *q = lx_forge_plan_copy(p);
    q->openings[i] = o;
    try_plan(m, q);
}
static void drag_update(LxForgeMesh *m, LxRay r) {
    const LxForgePlan *p = D.from;
    LxVec2 at;
    if (!D.moved) {   /* a click that wobbles isn't a drag */
        static LxVec2 press;
        if (lx_mouse_pressed(LX_MOUSE_LEFT)) press = lx_mouse_pos();
        if (px(press) < 4 * ui_scale(ED.ui)) return;
        D.moved = true;
    }
    if (g_sel.kind == SEL_OPENING) { drag_opening(m, r); return; }
    if (!on_plane(r, base(p) + (g_sel.kind == SEL_STAIRS ? 0 : p->heights[g_level]), &at)) return;
    if (g_sel.kind == SEL_WALL) drag_wall(m, at);
    else if (g_sel.kind == SEL_NODE) {
        bool joined;
        LxVec2 to = snap_point(p, at, g_sel.index, &joined);
        LxForgePlan *q = lx_forge_plan_copy(p);
        move_with_storeys(q, g_sel.index, to);
        if (try_plan(m, q)) D.drop = to;
    } else if (g_sel.kind == SEL_STAIRS) {
        LxForgePlan *q = lx_forge_plan_copy(p);
        LxForgeStairs *s = &q->stairs[g_sel.index];
        s->x = snap(s->x + at.x - D.at.x);
        s->z = snap(s->z + at.y - D.at.y);
        try_plan(m, q);
    }
}
static void drag_begin(LxForgeMesh *m, LxRay r) {
    drag_end();
    const LxForgePlan *p = m->plan;
    D.from = lx_forge_plan_copy(p);
    if (g_sel.kind == SEL_NODE) D.drop = node_xz(p, g_sel.index);
    D.on = on_plane(r, base(p) + (g_sel.kind == SEL_STAIRS ? 0 : p->heights[g_level]), &D.at) || g_sel.kind == SEL_OPENING;
    if (g_sel.kind == SEL_OPENING) D.on = ray_middle(p, p->openings[g_sel.index].wall, r, &D.s, &D.y);
}
static void drag_drop(LxForgeMesh *m) {
    if (D.moved) {
        if (g_sel.kind == SEL_NODE) {   /* joining may have renumbered the points */
            int best = -1;
            float bd = 0.05f;
            for (int i = 0; i < m->plan->node_count; i++) {
                float d = len2(sub2(node_xz(m->plan, i), D.drop));
                if (m->plan->nodes[i].level == g_level && d < bd) { bd = d; best = i; }
            }
            g_sel.index = best;
            if (best < 0) pick_none();
        }
        changed(true);
    }
    g_sel.grab = GRAB_ALL;
    drag_end();
}

/* ================================================================ the Scene view */
static void wall_to(LxForgeMesh *m, LxVec2 to) {
    if (len2(sub2(to, g_from)) < 0.05f) { g_chain = false; return; }
    const char *why = lx_forge_add_wall(m, g_level, g_from, to);
    say(why);
    if (why) return;
    changed(true);
    g_from = to;
    g_chain = !g_cursor_joined;   /* ending on another wall finishes the run */
}
static void ghost_update(const LxForgePlan *p, LxRay r) {
    float s, y;
    int w = wall_under(p, r, &s, &y);
    g_ghost_on = w >= 0;
    if (w < 0) return;
    g_ghost = lx_forge_opening_default(g_tool - B_OPENING);
    g_ghost.wall = w;
    g_ghost.at = snap(s);
    g_ghost_fits = lx_forge_plan_fit(p, -1, &g_ghost);
    say(g_ghost_fits ? NULL : "There's no room for one on that wall");
}
static LxForgeStairs ghost_stairs(const LxForgePlan *p) {
    LxForgeStairs s = lx_forge_stairs_default(p, g_level);
    s.x = g_cursor.x; s.z = g_cursor.y; s.turn = g_turn;
    return s;
}

void ed_build_viewport(LxRay wr, bool hot, bool inside) {
    LxForgeMesh *m = building();
    if (!m) return;
    LX_UNUSED(inside);
    LxMat4 inv = lx_mat4_inverse(world());
    LxRay r = {lx_mat4_point(inv, wr.origin), lx_mat4_dir(inv, wr.dir)};
    if (D.from) {
        if (lx_mouse_down(LX_MOUSE_LEFT)) { if (D.on) drag_update(m, r); }
        else drag_drop(m);
        return;
    }
    g_hover.kind = SEL_NONE;
    g_ghost_on = false;
    LxVec2 at;
    g_cursor_ok = hot && on_plane(r, base(m->plan), &at);
    if (g_cursor_ok) g_cursor = snap_point(m->plan, at, -1, &g_cursor_joined);
    bool press = hot && lx_mouse_pressed(LX_MOUSE_LEFT);
    if (g_rooming && !lx_mouse_down(LX_MOUSE_LEFT)) {
        g_rooming = false;
        if (g_cursor_ok) { say(lx_forge_add_room(m, g_level, g_from, g_cursor)); if (!g_why[0]) changed(true); }
        return;
    }
    if (!hot) return;
    if (g_tool == B_SELECT) {
        g_hover = pick_at(m->plan, r);
        if (!press) return;
        g_sel = g_hover;
        say(NULL);
        if (g_sel.kind) {
            if (g_sel.kind == SEL_WALL) g_level = lx_forge_wall_level(m->plan, g_sel.index);
            if (g_sel.kind == SEL_OPENING) g_level = lx_forge_wall_level(m->plan, m->plan->openings[g_sel.index].wall);
            if (g_sel.kind == SEL_STAIRS) g_level = m->plan->stairs[g_sel.index].level;
            drag_begin(m, r);
            drag_update(m, r);
        } else {   /* something else in the scene there? */
            float dist;
            LxEntity hit = lx_scene_raycast(ED.scene, wr, 5000.0f, &dist);
            while (hit && lx_entity_generated(ED.scene, hit)) hit = lx_entity_parent(ED.scene, hit);
            if (hit && hit != ED.selected) ed_select(hit);
        }
        ED.inspector_dirty = true;
    } else if (g_tool == B_WALL) {
        if (!press || !g_cursor_ok) return;
        if (g_chain) wall_to(m, g_cursor);
        else { g_chain = true; g_from = g_cursor; say(NULL); }
    } else if (g_tool == B_ROOM) {
        if (press && g_cursor_ok) { g_rooming = true; g_from = g_cursor; say(NULL); }
    } else if (g_tool == B_STAIRS) {
        if (!press || !g_cursor_ok) return;
        say(lx_forge_add_stairs(m, ghost_stairs(m->plan)));
        if (g_why[0]) return;
        changed(true);
        tool_set(B_SELECT);
        g_sel.kind = SEL_STAIRS;
        g_sel.index = m->plan->stair_count - 1;
    } else {
        ghost_update(m->plan, r);
        if (!press || !g_ghost_on || !g_ghost_fits) return;
        int i = lx_forge_add_opening(m, g_ghost.wall, g_ghost.kind, g_ghost.at);
        if (i < 0) return;
        changed(true);
        if (lx_key_down(LX_KEY_SHIFT)) return;
        tool_set(B_SELECT);
        g_sel.kind = SEL_OPENING;
        g_sel.index = i;
        g_level = lx_forge_wall_level(m->plan, m->plan->openings[i].wall);
    }
}

static void line3(UiCtx *ui, LxVec3 a, LxVec3 b, float th, uint32_t c) {
    LxVec2 p, q;
    if (to_screen(a, &p) && to_screen(b, &q)) ui_draw_line(ui, p.x, p.y, q.x, q.y, th, c);
}
static void handle(UiCtx *ui, LxVec3 at, float r, uint32_t c) {
    LxVec2 s;
    if (!to_screen(at, &s)) return;
    ui_draw_circle(ui, s.x, s.y, r, UI_RGBA(20, 22, 28, 230), 14);
    ui_draw_circle(ui, s.x, s.y, r * 0.68f, c, 14);
}
static void draw_wall(UiCtx *ui, const LxForgePlan *p, int w, float th, uint32_t c) {
    float H = p->heights[lx_forge_wall_level(p, w)], L = lx_forge_wall_length(p, w), t = p->walls[w].thickness * 0.5f;
    for (int k = 0; k < 2; k++) {
        float o = k ? -t : t;
        line3(ui, on_wall(p, w, 0, H, o), on_wall(p, w, L, H, o), th, c);
        line3(ui, on_wall(p, w, 0, 0, o), on_wall(p, w, L, 0, o), th, c);
        line3(ui, on_wall(p, w, k ? 0 : L, 0, -t), on_wall(p, w, k ? 0 : L, H, -t), th, c);
        line3(ui, on_wall(p, w, k ? 0 : L, 0, t), on_wall(p, w, k ? 0 : L, H, t), th, c);
    }
}
static void draw_rect_on(UiCtx *ui, const LxForgePlan *p, int w, float lo, float hi, float y0, float y1, float th, uint32_t c) {
    float t = p->walls[w].thickness * 0.5f + 0.01f;
    for (int k = 0; k < 2; k++) {
        LxVec3 q[4] = {on_wall(p, w, lo, y0, k ? -t : t), on_wall(p, w, hi, y0, k ? -t : t), on_wall(p, w, hi, y1, k ? -t : t), on_wall(p, w, lo, y1, k ? -t : t)};
        for (int i = 0; i < 4; i++) line3(ui, q[i], q[(i + 1) % 4], th, c);
    }
}
static void draw_stairs(UiCtx *ui, const LxForgePlan *p, const LxForgeStairs *s, float th, uint32_t c) {
    LxVec3 q[4];
    stairs_corners(p, s, q);
    for (int i = 0; i < 4; i++) line3(ui, q[i], q[(i + 1) % 4], th, c);
    LxVec3 a = lx_lerp3(q[0], q[3], 0.5f), b = lx_lerp3(q[1], q[2], 0.5f);   /* which way is up */
    line3(ui, a, b, th * 0.6f, c);
    line3(ui, b, lx_lerp3(q[1], a, 0.2f), th * 0.6f, c);
    line3(ui, b, lx_lerp3(q[2], a, 0.2f), th * 0.6f, c);
}
static void measure(UiCtx *ui, LxVec3 at, float metres) {
    LxVec2 s;
    char t[24];
    if (!to_screen(at, &s)) return;
    snprintf(t, sizeof t, "%.2f m", metres);
    float k = ui_scale(ui), w = ui_text_width(ui, UI_FONT_SMALL, t) + 12 * k;
    ui_draw_rect(ui, s.x - w / 2, s.y - 26 * k, w, 18 * k, UI_RGBA(20, 22, 28, 225), 5 * k);
    ui_draw_text(ui, UI_FONT_SMALL, s.x - w / 2 + 6 * k, s.y - 24 * k, t, UI_RGBA(240, 244, 255, 255));
}
static void draw_pick(UiCtx *ui, const LxForgePlan *p, Pick k, float th, uint32_t c) {
    float lo, hi, y0, y1;
    if (k.kind == SEL_WALL) draw_wall(ui, p, k.index, th, c);
    if (k.kind == SEL_OPENING && lx_forge_opening_rect(p, k.index, &lo, &hi, &y0, &y1)) draw_rect_on(ui, p, p->openings[k.index].wall, lo, hi, y0, y1, th, c);
    if (k.kind == SEL_STAIRS) draw_stairs(ui, p, &p->stairs[k.index], th, c);
}

void ed_build_draw(UiCtx *ui) {
    LxForgeMesh *m = building();
    if (!m) return;
    const LxForgePlan *p = m->plan;
    const UiTheme *t = ui_theme(ui);
    float k = ui_scale(ui), b = base(p), H = p->heights[g_level];
    uint32_t pick = t->accent, over = UI_HEX(0xffe066), bad = t->danger;
    if (!D.moved && g_hover.kind) draw_pick(ui, p, g_hover, 1.6f * k, over);
    Pick sel = g_sel;
    if (sel.kind == SEL_WALL && sel.index >= p->wall_count) sel.kind = SEL_NONE;
    if (sel.kind == SEL_OPENING && sel.index >= p->opening_count) sel.kind = SEL_NONE;
    if (sel.kind == SEL_STAIRS && sel.index >= p->stair_count) sel.kind = SEL_NONE;
    draw_pick(ui, p, sel, 2.4f * k, pick);
    for (int i = 0; i < p->node_count; i++) {
        if (p->nodes[i].level != g_level) continue;
        bool on = sel.kind == SEL_NODE && !D.moved && sel.index == i, hov = g_hover.kind == SEL_NODE && g_hover.index == i;
        handle(ui, node_top(p, i), (on || hov ? 7.5f : 5.5f) * k, on ? pick : hov ? over : UI_RGBA(235, 240, 250, 255));
    }
    if (sel.kind == SEL_WALL) measure(ui, on_wall(p, sel.index, lx_forge_wall_length(p, sel.index) * 0.5f, H, 0), lx_forge_wall_length(p, sel.index));
    if (D.moved && g_sel.kind == SEL_NODE)
        for (int w = 0; w < p->wall_count; w++)
            for (int e = 0; e < 2; e++)
                if (lx_forge_wall_level(p, w) == g_level && len2(sub2(node_xz(p, e ? p->walls[w].b : p->walls[w].a), D.drop)) < 0.03f) measure(ui, on_wall(p, w, lx_forge_wall_length(p, w) * 0.5f, H, 0), lx_forge_wall_length(p, w));
    float lo, hi, y0, y1;
    if (sel.kind == SEL_OPENING && lx_forge_opening_rect(p, sel.index, &lo, &hi, &y0, &y1)) {
        int w = p->openings[sel.index].wall;
        LxVec3 h[4] = {on_wall(p, w, lo, (y0 + y1) * 0.5f, 0), on_wall(p, w, hi, (y0 + y1) * 0.5f, 0), on_wall(p, w, (lo + hi) * 0.5f, y1, 0), on_wall(p, w, (lo + hi) * 0.5f, y0, 0)};
        for (int i = 0; i < (lx_forge_opening_is_window(p->openings[sel.index].kind) ? 4 : 3); i++) handle(ui, h[i], 5.5f * k, g_hover.kind == SEL_OPENING && g_hover.grab == GRAB_LEFT + i ? over : pick);
        if (D.moved) {   /* how far to the corners either side */
            float L = lx_forge_wall_length(p, w);
            measure(ui, on_wall(p, w, lo * 0.5f, 0.3f, 0), lo);
            measure(ui, on_wall(p, w, (hi + L) * 0.5f, 0.3f, 0), L - hi);
        }
    }
    if (g_ghost_on && g_ghost_fits) {
        float s0 = g_ghost.at - g_ghost.width * 0.5f;
        draw_rect_on(ui, p, g_ghost.wall, s0, s0 + g_ghost.width, g_ghost.sill, g_ghost.sill + g_ghost.height, 2.2f * k, over);
    } else if (g_ghost_on) draw_wall(ui, p, g_ghost.wall, 1.8f * k, bad);
    if (g_cursor_ok && (g_tool == B_WALL || g_tool == B_ROOM)) {
        LxVec3 c = lx_v3(g_cursor.x, b, g_cursor.y), f = lx_v3(g_from.x, b, g_from.y);
        if (g_tool == B_WALL && g_chain) {
            LxVec3 up = lx_v3(0, H, 0);
            line3(ui, f, c, 2.4f * k, over);
            line3(ui, lx_add3(f, up), lx_add3(c, up), 1.6f * k, over);
            line3(ui, f, lx_add3(f, up), 1.6f * k, over);
            line3(ui, c, lx_add3(c, up), 1.6f * k, over);
            measure(ui, lx_lerp3(f, c, 0.5f), len2(sub2(g_cursor, g_from)));
        }
        if (g_rooming) {
            LxVec3 q[4] = {f, lx_v3(c.x, b, f.z), c, lx_v3(f.x, b, c.z)};
            for (int i = 0; i < 4; i++) line3(ui, q[i], q[(i + 1) % 4], 2.4f * k, over);
            measure(ui, lx_lerp3(q[0], q[1], 0.5f), fabsf(c.x - f.x));
            measure(ui, lx_lerp3(q[1], q[2], 0.5f), fabsf(c.z - f.z));
        }
        handle(ui, c, (g_cursor_joined ? 8 : 6) * k, g_cursor_joined ? t->success : over);
    }
    if (g_cursor_ok && g_tool == B_STAIRS) { LxForgeStairs s = ghost_stairs(p); draw_stairs(ui, p, &s, 2.2f * k, over); }
    UiNode *v = ED.viewport;
    if (!v) return;
    char text[320];
    snprintf(text, sizeof text, "BUILD  ·  Storey %d  ·  %s", g_level + 1, g_why[0] ? g_why : k_tools[g_tool].how);
    float w = ui_text_width(ui, UI_FONT_BOLD, text) + 24 * k, x = v->x + 10 * k, y = v->y + v->ch - 34 * k;
    ui_draw_rect(ui, x, y, w, 24 * k, UI_RGBA(22, 13, 12, 205), 12 * k);
    ui_draw_text(ui, UI_FONT_BOLD, x + 12 * k, y + (24 * k - ui_line_height(ui, UI_FONT_BOLD)) * 0.5f, text, g_why[0] ? t->warning : t->accent);
}

/* ================================================================ changes from the inspector and keys */
static void remove_picked(void) {
    LxForgeMesh *m = building();
    if (!m || !g_sel.kind) return;
    LxForgePlan *q = lx_forge_plan_copy(m->plan);
    if (g_sel.kind == SEL_OPENING) lx_forge_plan_remove_opening(q, g_sel.index);
    else if (g_sel.kind == SEL_STAIRS) lx_forge_plan_remove_stairs(q, g_sel.index);
    else if (g_sel.kind == SEL_WALL) lx_forge_plan_remove_wall(q, g_sel.index);
    else
        for (int w = q->wall_count - 1; w >= 0; w--)   /* a point: the walls that meet there */
            if (m->plan->walls[w].a == g_sel.index || m->plan->walls[w].b == g_sel.index) {
                for (int i = q->opening_count - 1; i >= 0; i--) if (q->openings[i].wall == w) lx_forge_plan_remove_opening(q, i);
                memmove(&q->walls[w], &q->walls[w + 1], sizeof *q->walls * (size_t)(--q->wall_count - w));
                for (int i = 0; i < q->opening_count; i++) if (q->openings[i].wall > w) q->openings[i].wall--;
            }
    const char *why = lx_forge_plan_try(m, q);
    say(why);
    if (why) return;
    pick_none();
    changed(true);
}
bool ed_build_keys(void) {
    if (!building()) return false;
    bool ctrl = lx_key_down(LX_KEY_CTRL);
    if (!ctrl && lx_key_pressed(LX_KEY_1)) { g_on = false; ED.inspector_dirty = true; return true; }
    if (!ctrl && lx_key_pressed(LX_KEY_2)) { g_on = true; tool_set(B_SELECT); return true; }
    if (!g_on || ctrl) return false;
    if (lx_key_pressed(LX_KEY_ESCAPE) && !ui_popup_open(ED.ui)) {
        if (g_chain) g_chain = false;
        else if (g_tool != B_SELECT) tool_set(B_SELECT);
        else if (g_sel.kind) { pick_none(); ED.inspector_dirty = true; }
        else { g_on = false; ED.inspector_dirty = true; }
        say(NULL);
        return true;
    }
    if (lx_key_pressed(LX_KEY_R) && g_tool == B_STAIRS) { g_turn = (g_turn + 1) & 3; return true; }
    if (lx_key_pressed(LX_KEY_DELETE) || lx_key_pressed(LX_KEY_BACKSPACE)) {
        if (g_sel.kind) remove_picked();
        else ui_notify(ED.ui, "Pick a wall, opening or stairs to delete, or go to Object mode (1) to delete the building");
        return true;
    }
    return false;
}

static LxForgePlan g_edit;      /* the inspector's copies */
static LxForgeOpening g_open;
static LxForgeStairs g_stair;
static float g_thick, g_height;
static int g_view, g_paint[2], g_near_side;

static void settings_changed(UiNode *n) {
    LX_UNUSED(n);
    LxForgeMesh *m = building();
    if (!m) return;
    LxForgePlan *p = m->plan;
    p->thickness = g_edit.thickness; p->trim_width = g_edit.trim_width; p->skirting = g_edit.skirting; p->cornice = g_edit.cornice; p->plinth = g_edit.plinth;
    p->roof = g_edit.roof; p->trims = g_edit.trims; p->floors = g_edit.floors; p->bars = g_edit.bars; p->panes = g_edit.panes; p->rails = g_edit.rails;
    lx_forge_build_plan(m);
    changed(false);
}
static void switch_changed(UiNode *n) { settings_changed(n); ed_commit(); ED.inspector_dirty = true; }
static void height_changed(UiNode *n) {
    LX_UNUSED(n);
    LxForgeMesh *m = building();
    if (!m) return;
    m->plan->heights[g_level] = lx_clampf(g_height, 1.5f, 20);
    lx_forge_build_plan(m);
    changed(false);
}
static void wall_changed(UiNode *n) {
    LX_UNUSED(n);
    LxForgeMesh *m = building();
    if (!m || g_sel.kind != SEL_WALL) return;
    LxForgePlan *q = lx_forge_plan_copy(m->plan);
    q->walls[g_sel.index].thickness = lx_clampf(g_thick, 0.05f, 1);
    q->walls[g_sel.index].paint[g_near_side] = g_paint[0];
    q->walls[g_sel.index].paint[!g_near_side] = g_paint[1];
    try_plan(m, q);
}
static void opening_changed(UiNode *n) {
    LX_UNUSED(n);
    LxForgeMesh *m = building();
    if (!m || g_sel.kind != SEL_OPENING) return;
    LxForgeOpening o = g_open;
    if (!lx_forge_plan_fit(m->plan, g_sel.index, &o)) { say("There's no room for that"); return; }
    say(NULL);
    m->plan->openings[g_sel.index] = o;
    lx_forge_build_plan(m);
    changed(false);
}
static void kind_changed(UiNode *n) {   /* a window that becomes a doorway takes a doorway's size, and back */
    LxForgeMesh *m = building();
    if (!m || g_sel.kind != SEL_OPENING) return;
    LxForgeOpening d = lx_forge_opening_default(g_open.kind);
    if (lx_forge_opening_is_window(m->plan->openings[g_sel.index].kind) != lx_forge_opening_is_window(g_open.kind)) { g_open.width = d.width; g_open.height = d.height; g_open.sill = d.sill; }
    opening_changed(n);
    ed_commit();
    ED.inspector_dirty = true;
}
static void stairs_changed(UiNode *n) {
    LX_UNUSED(n);
    LxForgeMesh *m = building();
    if (!m || g_sel.kind != SEL_STAIRS) return;
    LxForgePlan *q = lx_forge_plan_copy(m->plan);
    q->stairs[g_sel.index].width = lx_clampf(g_stair.width, 0.5f, 10);
    q->stairs[g_sel.index].length = lx_clampf(g_stair.length, 1, 30);
    try_plan(m, q);
}
static void stairs_turn(UiNode *n) {
    LX_UNUSED(n);
    LxForgeMesh *m = building();
    if (!m || g_sel.kind != SEL_STAIRS) return;
    for (int by = 1; by < 4; by++) {   /* the next way round that there's room for */
        LxForgePlan *q = lx_forge_plan_copy(m->plan);
        q->stairs[g_sel.index].turn = (q->stairs[g_sel.index].turn + by) & 3;
        if (try_plan(m, q)) { changed(true); return; }
    }
    ui_notify(ED.ui, "There's no room to turn them here");
}
static void picked_remove(UiNode *n) { LX_UNUSED(n); remove_picked(); }
static void mode_click(UiNode *n) { g_on = n->path[1] != 0; tool_set(B_SELECT); }
static void tool_click(UiNode *n) { g_on = true; tool_set((int)n->path[1]); }
static void storey_click(UiNode *n) { g_on = true; g_level = (int)n->tag; pick_none(); g_chain = false; ED.inspector_dirty = true; }
static void view_changed(UiNode *n) { LX_UNUSED(n); g_inside = g_view == 1; g_on = true; ED.inspector_dirty = true; }
static void storey_add(UiNode *n) {
    LX_UNUSED(n);
    LxForgeMesh *m = building();
    if (!m) return;
    const char *why = lx_forge_add_storey(m);
    if (why) { ui_notify(ED.ui, "%s", why); return; }
    g_level = m->plan->levels - 1;
    pick_none();
    changed(true);
}
static void storey_remove(UiNode *n) {
    LX_UNUSED(n);
    LxForgeMesh *m = building();
    if (!m) return;
    const char *why = lx_forge_remove_storey(m, g_level);
    if (why) { ui_notify(ED.ui, "%s", why); return; }
    pick_none();
    changed(true);
}
static void freeze_now(void) {
    LxForgeMesh *m = building();
    if (!m) return;
    m->modelled = true;
    g_on = false;
    changed(true);
}
static void freeze_click(UiNode *n) {
    LX_UNUSED(n);
    ed_confirm("Turn into a Mesh?", "Its faces, edges and points can then be modelled by hand, but its walls, openings and storeys can't be changed any more. Undo brings the building back.", "Turn into a Mesh", freeze_now);
}
static void slot_changed(UiNode *n) { LX_UNUSED(n); ed_mark_changed(); }

/* ================================================================ the inspector */
static void small(UiNode *parent, const char *text) {
    UiNode *h = ui_label(ED.ui, parent, text);
    h->font = UI_FONT_SMALL;
    h->fg = ui_theme(ED.ui)->text_dim;
    h->wrap = true;
}
static UiNode *card(UiNode *parent, const char *title) {
    const UiTheme *th = ui_theme(ED.ui);
    UiNode *c = ui_box(ED.ui, parent, UI_COL);
    c->bg = th->panel_alt;
    c->border = th->border;
    c->radius = 8;
    c->gap = 4;
    ui_pad(c, 10, 8, 10, 10);
    ui_label(ED.ui, c, title)->font = UI_FONT_BOLD;
    return c;
}
static UiNode *num(UiNode *c, const char *label, float *v, float step, float lo, float hi, void (*fn)(UiNode *)) {
    UiNode *n = ui_number(ED.ui, ed_prop_row(c, label), v, step);
    n->grow = 1; n->h = 22; n->minv = lo; n->maxv = hi; n->on_change = fn;
    return n;
}
static UiNode *drop(UiNode *c, const char *label, int *v, const char *const *names, int count, void (*fn)(UiNode *)) {
    UiNode *n = ui_dropdown(ED.ui, ed_prop_row(c, label), v, names, count);
    n->grow = 1; n->h = 22; n->on_change = fn;
    return n;
}
static UiNode *check(UiNode *c, const char *label, bool *v, void (*fn)(UiNode *)) {
    UiNode *n = ui_checkbox(ED.ui, c, label, v);
    n->on_change = fn;
    return n;
}
static UiNode *button(UiNode *row, const char *text, int icon, void (*fn)(UiNode *)) {
    UiNode *b = ui_button(ED.ui, row, text, fn);
    b->icon = icon; b->h = 26; b->grow = 1;
    return b;
}

static void pl(UiCtx *ui, const float *p, int n, float x, float y, float s, float th, uint32_t c) {
    for (int i = 0; i + 1 < n; i++) ui_draw_line(ui, x + p[i * 2] * s, y + p[i * 2 + 1] * s, x + p[i * 2 + 2] * s, y + p[i * 2 + 3] * s, th, c);
}
static void arch(UiCtx *ui, float x, float y, float s, float x0, float x1, float top, float bottom, float th, uint32_t c, bool sill) {
    float p[32], r = (x1 - x0) * 0.5f;
    int n = 0;
    p[n++] = x0; p[n++] = bottom;
    for (int i = 0; i <= 8; i++) { float a = LX_PI * (float)i / 8; p[n++] = (x0 + x1) * 0.5f - cosf(a) * r; p[n++] = top + r - sinf(a) * r; }
    p[n++] = x1; p[n++] = bottom;
    if (sill) { p[n++] = x0; p[n++] = bottom; }
    pl(ui, p, n / 2, x, y, s, th, c);
}
static void tile_draw(UiNode *n, UiCtx *ui) {
    const UiTheme *t = ui_theme(ui);
    float sc = ui_scale(ui), s = lx_minf(n->cw * 0.5f, n->ch - 22 * sc), x = n->x + (n->cw - s) * 0.5f, y = n->y + 5 * sc, th = lx_maxf(1.4f, s * 0.06f);
    bool on = n->path[0] != 0;
    uint32_t c = on ? t->accent : n->disabled ? t->text_disabled : t->text, dim = ui_alpha(c, 0.45f);
    if (on) ui_draw_border(ui, n->x, n->y, n->cw, n->ch, t->accent, 6 * sc, lx_maxf(1.5f, 1.5f * sc));
    static const float wall[] = {0.05f, 0.95f, 0.05f, 0.05f, 0.95f, 0.05f, 0.95f, 0.95f};
    switch ((int)n->tag) {
    case -2: { float p[] = {0.1f, 0.35f, 0.5f, 0.1f, 0.9f, 0.35f, 0.9f, 0.9f, 0.1f, 0.9f, 0.1f, 0.35f}; pl(ui, p, 6, x, y, s, th, c); break; }
    case -1: { float p[] = {0.1f, 0.9f, 0.1f, 0.4f, 0.5f, 0.1f, 0.9f, 0.4f, 0.9f, 0.9f, 0.1f, 0.9f}, d[] = {0.4f, 0.9f, 0.4f, 0.6f, 0.6f, 0.6f, 0.6f, 0.9f}; pl(ui, p, 6, x, y, s, th, c); pl(ui, d, 4, x, y, s, th, c); break; }
    case B_SELECT: { float p[] = {0.25f, 0.1f, 0.25f, 0.8f, 0.43f, 0.63f, 0.58f, 0.92f, 0.7f, 0.86f, 0.55f, 0.58f, 0.8f, 0.55f, 0.25f, 0.1f}; pl(ui, p, 8, x, y, s, th, c); break; }
    case B_WALL: { float p[] = {0.05f, 0.85f, 0.05f, 0.4f, 0.95f, 0.2f, 0.95f, 0.65f, 0.05f, 0.85f}; pl(ui, p, 5, x, y, s, th, c); ui_draw_circle(ui, x + 0.05f * s, y + 0.4f * s, th * 1.7f, c, 10); ui_draw_circle(ui, x + 0.95f * s, y + 0.2f * s, th * 1.7f, c, 10); break; }
    case B_ROOM: { float p[] = {0.1f, 0.15f, 0.9f, 0.15f, 0.9f, 0.85f, 0.1f, 0.85f, 0.1f, 0.15f}, q[] = {0.22f, 0.27f, 0.78f, 0.27f, 0.78f, 0.73f, 0.22f, 0.73f, 0.22f, 0.27f}; pl(ui, p, 5, x, y, s, th, c); pl(ui, q, 5, x, y, s, th, dim); break; }
    case B_OPENING + LX_FORGE_DOORWAY: { float p[] = {0.34f, 0.95f, 0.34f, 0.35f, 0.66f, 0.35f, 0.66f, 0.95f}; pl(ui, wall, 4, x, y, s, th, dim); pl(ui, p, 4, x, y, s, th, c); break; }
    case B_OPENING + LX_FORGE_ARCHWAY: pl(ui, wall, 4, x, y, s, th, dim); arch(ui, x, y, s, 0.32f, 0.68f, 0.28f, 0.95f, th, c, false); break;
    case B_OPENING + LX_FORGE_GRAND_DOORWAY: {
        float p[] = {0.36f, 0.95f, 0.36f, 0.4f, 0.64f, 0.4f, 0.64f, 0.95f}, a[] = {0.2f, 0.95f, 0.2f, 0.4f}, b[] = {0.8f, 0.95f, 0.8f, 0.4f}, h[] = {0.08f, 0.34f, 0.92f, 0.34f, 0.92f, 0.2f, 0.08f, 0.2f, 0.08f, 0.34f};
        pl(ui, p, 4, x, y, s, th, c); pl(ui, a, 2, x, y, s, th * 2, c); pl(ui, b, 2, x, y, s, th * 2, c); pl(ui, h, 5, x, y, s, th, c); break; }
    case B_OPENING + LX_FORGE_WINDOW: { float p[] = {0.25f, 0.7f, 0.25f, 0.25f, 0.75f, 0.25f, 0.75f, 0.7f, 0.25f, 0.7f}, a[] = {0.5f, 0.25f, 0.5f, 0.7f}, b[] = {0.25f, 0.475f, 0.75f, 0.475f}; pl(ui, wall, 4, x, y, s, th, dim); pl(ui, p, 5, x, y, s, th, c); pl(ui, a, 2, x, y, s, th * 0.7f, c); pl(ui, b, 2, x, y, s, th * 0.7f, c); break; }
    case B_OPENING + LX_FORGE_ARCHED_WINDOW: { float a[] = {0.5f, 0.2f, 0.5f, 0.74f}; pl(ui, wall, 4, x, y, s, th, dim); arch(ui, x, y, s, 0.29f, 0.71f, 0.2f, 0.74f, th, c, true); pl(ui, a, 2, x, y, s, th * 0.7f, c); break; }
    case B_OPENING + LX_FORGE_WIDE_OPENING: { float p[] = {0.18f, 0.95f, 0.18f, 0.32f, 0.82f, 0.32f, 0.82f, 0.95f}; pl(ui, wall, 4, x, y, s, th, dim); pl(ui, p, 4, x, y, s, th, c); break; }
    case B_STAIRS: { float p[] = {0.08f, 0.92f, 0.08f, 0.72f, 0.3f, 0.72f, 0.3f, 0.52f, 0.52f, 0.52f, 0.52f, 0.32f, 0.74f, 0.32f, 0.74f, 0.12f, 0.94f, 0.12f, 0.94f, 0.92f, 0.08f, 0.92f}; pl(ui, p, 11, x, y, s, th, c); break; }
    default: break;
    }
    float tw = ui_text_width(ui, UI_FONT_SMALL, n->text);
    ui_draw_text(ui, UI_FONT_SMALL, n->x + (n->cw - tw) * 0.5f, n->y + n->ch - 17 * sc, n->text, c);
}
static UiNode *tile(UiNode *parent, const char *name, int glyph, bool chosen, float w, float h, void (*click)(UiNode *), int arg) {
    const UiTheme *th = ui_theme(ED.ui);
    UiNode *b = ui_box(ED.ui, parent, UI_COL);
    lx_strcpy(b->text, sizeof b->text, name);
    b->tag = glyph;
    b->w = w; b->h = h;
    b->bg = chosen ? ui_alpha(th->accent, 0.16f) : th->field;
    b->bg_hover = chosen ? ui_alpha(th->accent, 0.22f) : th->field_hover;
    b->radius = 6;
    b->on_click = click;
    b->on_draw = tile_draw;
    b->path[0] = (char)chosen;
    b->path[1] = (char)arg;
    return b;
}

static void picked_card(UiNode *sec, const LxForgePlan *p) {
    static const char *kinds[LX_FORGE_OPENING_COUNT], *finish[LX_FORGE_MATERIALS + 1];
    char title[80];
    if (g_sel.kind == SEL_WALL) {
        const LxForgeWall *w = &p->walls[g_sel.index];
        snprintf(title, sizeof title, "Wall  ·  %.2f m long", lx_forge_wall_length(p, g_sel.index));
        UiNode *c = card(sec, title);
        g_thick = w->thickness;
        num(c, "Thickness (m)", &g_thick, 0.01f, 0.05f, 1, wall_changed);
        /* its two sides, by which one is facing the camera */
        LxVec2 a, d, n;
        float len;
        wall_axes(p, g_sel.index, &a, &d, &n, &len);
        LxVec3 eye = lx_mat4_point(lx_mat4_inverse(world()), ed_view_eye());
        g_near_side = dot2(sub2(lx_v2(eye.x, eye.z), a), n) < 0;
        g_paint[0] = w->paint[g_near_side];
        g_paint[1] = w->paint[!g_near_side];
        finish[0] = "By itself";
        for (int i = 0; i < LX_FORGE_MATERIALS; i++) finish[i + 1] = lx_forge_slot_name(i);
        drop(c, "Side facing you", &g_paint[0], finish, LX_FORGE_MATERIALS + 1, wall_changed);
        drop(c, "Far side", &g_paint[1], finish, LX_FORGE_MATERIALS + 1, wall_changed);
        small(c, "Drag the wall to move it, or the round handles at its ends to make it longer. Give one side the Extra finish for a feature wall.");
        button(c, "Remove Wall", UI_ICON_TRASH, picked_remove);
    } else if (g_sel.kind == SEL_OPENING) {
        g_open = p->openings[g_sel.index];
        float lo, hi, y0, y1;
        if (lx_forge_opening_rect(p, g_sel.index, &lo, &hi, &y0, &y1)) { g_open.at = (lo + hi) * 0.5f; g_open.width = hi - lo; g_open.height = y1 - y0; g_open.sill = y0; }
        UiNode *c = card(sec, lx_forge_opening_name(g_open.kind));
        for (int i = 0; i < LX_FORGE_OPENING_COUNT; i++) kinds[i] = lx_forge_opening_name(i);
        drop(c, "Kind", &g_open.kind, kinds, LX_FORGE_OPENING_COUNT, kind_changed);
        num(c, "Width (m)", &g_open.width, 0.05f, 0.3f, 50, opening_changed);
        num(c, "Height (m)", &g_open.height, 0.05f, 0.3f, 20, opening_changed);
        UiNode *n = num(c, "Off the floor (m)", &g_open.sill, 0.05f, 0, 20, opening_changed);
        n->disabled = !lx_forge_opening_is_window(g_open.kind);
        if (n->disabled) lx_strcpy(n->tooltip, sizeof n->tooltip, "Doorways stand on the floor");
        num(c, "Along the wall (m)", &g_open.at, 0.05f, 0, 1000, opening_changed);
        small(c, "It keeps clear of corners and other openings, with its trim. Drag it round a corner to put it in the next wall.");
        button(c, "Remove", UI_ICON_TRASH, picked_remove);
    } else if (g_sel.kind == SEL_STAIRS) {
        g_stair = p->stairs[g_sel.index];
        UiNode *c = card(sec, "Stairs");
        const char *shut = lx_forge_stairs_blocked(p, g_sel.index);
        if (shut) small(c, shut);
        num(c, "Width (m)", &g_stair.width, 0.05f, 0.5f, 10, stairs_changed);
        num(c, "Length (m)", &g_stair.length, 0.05f, 1, 30, stairs_changed);
        UiNode *row = ui_box(ED.ui, c, UI_ROW);
        row->gap = 6;
        button(row, "Turn", UI_ICON_ROTATE, stairs_turn);
        button(row, "Remove", UI_ICON_TRASH, picked_remove);
    } else if (g_sel.kind == SEL_NODE) {
        UiNode *c = card(sec, "Where Walls Meet");
        small(c, "Drag it to move the ends of its walls together. Drop it on another point or wall to join them.");
        button(c, "Remove Its Walls", UI_ICON_TRASH, picked_remove);
    }
}

void ed_build_section(UiNode *sec, LxEntity e) {
    LX_UNUSED(e);
    LxForgeMesh *m = building();
    if (!m) return;
    const LxForgePlan *p = m->plan;
    const UiTheme *th = ui_theme(ED.ui);
    sec->gap = lx_maxf(sec->gap, 8);
    UiNode *bar = ui_box(ED.ui, sec, UI_ROW);
    bar->gap = 4; bar->bg = th->field; bar->radius = 8;
    ui_pad(bar, 4, 4, 4, 4);
    UiNode *b = tile(bar, "Object  1", -2, !g_on, 0, 54, mode_click, 0);
    b->grow = 1;
    lx_strcpy(b->tooltip, sizeof b->tooltip, "Move, turn and scale the whole building (1)");
    b = tile(bar, "Build  2", -1, g_on, 0, 54, mode_click, 1);
    b->grow = 1;
    lx_strcpy(b->tooltip, sizeof b->tooltip, "Work on its walls, openings and stairs (2)");
    UiNode *grid = ui_box(ED.ui, sec, UI_ROW);
    grid->wrap = true;
    grid->gap = 6;
    for (int i = 0; i < B_TOOLS; i++) {
        b = tile(grid, k_tools[i].name, i, g_on && g_tool == i, 84, 62, tool_click, i);
        const char *no = i == B_STAIRS && g_level + 1 >= p->levels ? "Stairs go up to a storey above: add one first" : i >= B_OPENING && !p->wall_count ? "Draw some walls first" : NULL;
        b->disabled = no != NULL;
        lx_strcpy(b->tooltip, sizeof b->tooltip, no ? no : k_tools[i].help);
    }
    picked_card(sec, p);
    /* storeys */
    static const char *views[] = {"Outside (all of it)", "Inside this storey"};
    UiNode *c = card(sec, "Storeys");
    g_view = g_inside;
    UiNode *v = drop(c, "Show", &g_view, views, 2, view_changed);
    lx_strcpy(v->tooltip, sizeof v->tooltip, "Inside takes off the ceiling and everything over this storey, only while you work: the game always has all of it");
    UiNode *rows = ui_box(ED.ui, c, UI_ROW);
    rows->wrap = true;
    rows->gap = 4;
    for (int i = 0; i < p->levels; i++) {
        char t[16];
        snprintf(t, sizeof t, "%d", i + 1);
        b = ui_button(ED.ui, rows, t, storey_click);
        b->tag = i; b->w = 34; b->h = 26;
        if (i == g_level) { b->bg = th->accent; b->bg_hover = th->accent; }
        snprintf(b->tooltip, sizeof b->tooltip, "Work on storey %d", i + 1);
    }
    g_height = p->heights[g_level];
    num(c, "Wall height (m)", &g_height, 0.05f, 1.5f, 20, height_changed);
    b = check(c, "Move the walls of all storeys together", &g_together, NULL);
    lx_strcpy(b->tooltip, sizeof b->tooltip, "Walls straight above and below the one you drag go with it");
    UiNode *row = ui_box(ED.ui, c, UI_ROW);
    row->gap = 6;
    b = button(row, "Add Storey", UI_ICON_PLUS, storey_add);
    b->disabled = !p->wall_count || p->levels >= LX_FORGE_LEVELS;
    lx_strcpy(b->tooltip, sizeof b->tooltip, "Puts one on top, with the same outside walls and windows");
    b = button(row, "Remove", UI_ICON_TRASH, storey_remove);
    b->disabled = p->levels < 2;
    lx_strcpy(b->tooltip, sizeof b->tooltip, p->levels < 2 ? "A building needs one storey" : "Takes this storey out; the ones over it come down");
    /* trims and roof */
    static const char *roofs[LX_FORGE_ROOF_COUNT] = {"None", "Flat", "Flat, with a low wall", "Gable"};
    g_edit = *p;
    c = card(sec, "Trims and Roof");
    drop(c, "Roof", &g_edit.roof, roofs, LX_FORGE_ROOF_COUNT, switch_changed);
    if (g_edit.roof == LX_FORGE_ROOF_GABLE) small(c, "A gable needs a building with four square corners; any other shape gets a flat roof.");
    check(c, "Trims", &g_edit.trims, switch_changed);
    const char *off = p->trims ? NULL : "Turn on Trims to use this";
    struct { const char *label; float *v; float hi; const char *tip; } t[] = {
        {"Round openings (m)", &g_edit.trim_width, 0.4f, "How wide the trim round doorways and windows is"},
        {"Skirting (m)", &g_edit.skirting, 1, "The trim at the foot of the walls inside. 0 = none"},
        {"Cornice (m)", &g_edit.cornice, 0.6f, "The trim at the top of the walls inside. 0 = none"},
        {"Outside base (m)", &g_edit.plinth, 1.2f, "The band round the foot of the building. 0 = none"}};
    for (int i = 0; i < 4; i++) {
        UiNode *n = num(c, t[i].label, t[i].v, 0.01f, i ? 0 : 0.02f, t[i].hi, settings_changed);
        n->disabled = off != NULL;
        lx_strcpy(n->tooltip, sizeof n->tooltip, off ? off : t[i].tip);
    }
    check(c, "Floors", &g_edit.floors, switch_changed);
    check(c, "Window frames", &g_edit.bars, switch_changed);
    UiNode *gl = check(c, "Glass in the windows", &g_edit.panes, switch_changed);
    gl->disabled = !p->bars;
    if (gl->disabled) lx_strcpy(gl->tooltip, sizeof gl->tooltip, "Glass needs Window frames to sit in");
    check(c, "Rails round stairs", &g_edit.rails, switch_changed);
    num(c, "New walls (m thick)", &g_edit.thickness, 0.01f, 0.05f, 1, settings_changed);
    /* finishes */
    c = card(sec, "Finishes");
    LxMeshRenderer *mr = lx_get_mesh(ED.scene, ED.selected);
    if (m->material_count < LX_FORGE_MATERIALS) m->material_count = LX_FORGE_MATERIALS;
    for (int i = 0; i < LX_FORGE_MATERIALS; i++) {
        if (!m->materials[i][0]) lx_strcpy(m->materials[i], LX_REF_MAX, "builtin:default");
        UiNode *s = ed_slot(ed_prop_row(c, lx_forge_slot_name(i)), i == 0 && mr ? mr->material : m->materials[i], LX_REF_MAX, "material");
        s->grow = 1;
        s->on_change = slot_changed;
    }
    button(sec, "Turn into a Mesh...", UI_ICON_MESH, freeze_click);
    small(sec, "Everything here stays editable: nothing is cut into the walls. Snapping uses the grid on the Scene view's bar; Ctrl turns it on for a moment.");
}

/* ---- smoke tests and screenshots ---- */
bool ed_build_test_tool(const char *name) {
    for (int i = 0; i < B_TOOLS; i++) if (!strcmp(k_tools[i].name, name)) { g_on = true; tool_set(i); return true; }
    return false;
}
void ed_build_test_view(int level, bool in) { g_on = true; g_level = level; g_inside = in; ED.inspector_dirty = true; }
/* screenshots: a house with two storeys. 1 from outside, 2 inside the ground floor, 3 inside upstairs, 4 a gable */
void ed_build_demo(int what) {
    LxEntity e = ed_forge_create(LX_FORGE_BUILDING);
    lx_entity_set_position(ED.scene, e, lx_v3(0, 0, -7));
    LxForgeMesh *m = lx_get_forge(ED.scene, e);
    LxForgePlan *p = lx_forge_plan_new();
    p->panes = true;
    p->roof = what == 4 ? LX_FORGE_ROOF_GABLE : LX_FORGE_ROOF_PARAPET;
    lx_forge_plan_try(m, p);
    if (what == 5) lx_forge_plan_start(m);   /* a new one, looked at from above */
    else {
    lx_forge_add_room(m, 0, lx_v2(-5, -4), lx_v2(5, 4));
    lx_forge_add_wall(m, 0, lx_v2(1, -4), lx_v2(1, 4));
    lx_forge_add_wall(m, 0, lx_v2(1, 0.5f), lx_v2(5, 0.5f));
    struct { float x, z; int kind; } o[] = {{-2, 4, LX_FORGE_GRAND_DOORWAY}, {-4.1f, 4, LX_FORGE_ARCHED_WINDOW}, {3, 4, LX_FORGE_WINDOW}, {5, 2.3f, LX_FORGE_WINDOW}, {5, -2, LX_FORGE_WINDOW}, {-5, 0, LX_FORGE_WINDOW},
                                            {-2, -4, LX_FORGE_WINDOW}, {1, 2.5f, LX_FORGE_WIDE_OPENING}, {1, -2, LX_FORGE_ARCHWAY}, {3, 0.5f, LX_FORGE_DOORWAY}};
    for (int i = 0; i < 10; i++)
        for (int w = 0; w < m->plan->wall_count; w++) {
            LxVec2 a, d, n;
            float len;
            wall_axes(m->plan, w, &a, &d, &n, &len);
            LxVec2 q = sub2(lx_v2(o[i].x, o[i].z), a);
            if (fabsf(dot2(q, n)) < 0.01f && dot2(q, d) > 0 && dot2(q, d) < len) { lx_forge_add_opening(m, w, o[i].kind, dot2(q, d)); break; }
        }
    lx_forge_add_storey(m);
    LxForgeStairs s = lx_forge_stairs_default(m->plan, 0);
    s.x = -2.1f; s.z = -3.4f;
    lx_forge_add_stairs(m, s);
    }
    g_entity = e;
    ed_build_test_view(what == 3 ? 1 : 0, what == 2 || what == 3 || what == 5);
    lx_forge_changed(ED.scene, e);
    ed_focus_selected();
    if (getenv("LUXORA_CAM")) sscanf(getenv("LUXORA_CAM"), "%f,%f,%f,%f,%f", &ED.cam_pos.x, &ED.cam_pos.y, &ED.cam_pos.z, &ED.cam_yaw, &ED.cam_pitch);
}
