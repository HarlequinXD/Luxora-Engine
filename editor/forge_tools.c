/* Luxora Editor: Lux Forge, modelling meshes right in the scene.
 *
 * A selected Forge Mesh is edited in one of four modes: Object (the whole thing, like any object), Vertex, Edge and
 * Face. In the element modes the Scene view shows the mesh's edges and points; clicking picks (Shift adds, Ctrl
 * takes away), dragging a box picks everything in it, and the usual move / rotate / scale gizmo works on what's
 * picked. Holding Shift while dragging the gizmo extrudes first (faces or open edges), like pulling new geometry
 * out of the old. The inspector's Lux Forge section has the mode bar, the tools for the mode (each one faded with
 * the reason when what's picked doesn't suit it), the last tool's settings to adjust after the fact, materials per
 * face, texture placement, and the shape the mesh was made as. Every change is one undo step. */
#include "editor.h"
#include "forge/forge_internal.h"

enum { FM_OBJECT, FM_VERTEX, FM_EDGE, FM_FACE, FM_COUNT };
static const char *k_mode_names[FM_COUNT] = {"Object", "Vertex", "Edge", "Face"};
static int g_mode = FM_OBJECT;

/* settings the tools use (and the last tool can be adjusted with afterwards) */
static float g_extrude = 1.0f, g_bevel = 0.2f, g_weld = 0.01f, g_loop_at = 0.5f;
static int g_cuts = 1;
static bool g_each_alone = false;

typedef struct IntList { int *v; int n, cap; } IntList;
typedef struct EdgeList { LxForgeEdge *v; int n, cap; } EdgeList;
static struct {
    LxEntity e;                 /* the Forge Mesh being edited */
    IntList pts, faces;
    EdgeList edges;
    /* under the mouse */
    int hover_kind;             /* 0 nothing, FM_VERTEX / FM_EDGE / FM_FACE */
    int hover;
    LxForgeEdge hover_edge;
    /* gizmo drag */
    int axis, hover_axis;
    LxVec3 centre0;
    float t0, angle0;
    LxVec2 press;
    IntList drag_pts;
    LxVec3 *drag_from;          /* their world positions when the drag began */
    /* clicking and box picking */
    bool pressing, boxing;
    LxVec2 box0;
} F = {.axis = -1, .hover_axis = -1};

/* what the last tool did, so its setting can still be changed: run again from the mesh as it was */
enum { LAST_NONE, LAST_EXTRUDE_FACES, LAST_EXTRUDE_EDGES, LAST_SUBDIVIDE_EDGES, LAST_WELD, LAST_LOOP };
static struct {
    int op;
    LxEntity e;
    LxForgeMesh before;
    IntList faces, pts;
    EdgeList edges;
} L;

/* world positions of the mesh's points this frame, and which faces look at the camera */
static LxVec3 *g_wp;
static int g_wp_cap;
static bool *g_front;
static int g_front_cap;

static void il_clear(IntList *l) { l->n = 0; }
static void il_push(IntList *l, int v) { LX_VEC_PUSH(l->v, l->n, l->cap, v); }
static bool il_has(const IntList *l, int v) { for (int i = 0; i < l->n; i++) if (l->v[i] == v) return true; return false; }
static void il_remove(IntList *l, int v) { for (int i = 0; i < l->n; i++) if (l->v[i] == v) { l->v[i] = l->v[--l->n]; return; } }
static void il_copy(IntList *d, const IntList *s) { il_clear(d); for (int i = 0; i < s->n; i++) il_push(d, s->v[i]); }
static bool edge_same(LxForgeEdge a, LxForgeEdge b) { return (a.a == b.a && a.b == b.b) || (a.a == b.b && a.b == b.a); }
static bool el_has(const EdgeList *l, LxForgeEdge e) { for (int i = 0; i < l->n; i++) if (edge_same(l->v[i], e)) return true; return false; }
static void el_push(EdgeList *l, LxForgeEdge e) { if (!el_has(l, e)) LX_VEC_PUSH(l->v, l->n, l->cap, e); }
static void el_remove(EdgeList *l, LxForgeEdge e) { for (int i = 0; i < l->n; i++) if (edge_same(l->v[i], e)) { l->v[i] = l->v[--l->n]; return; } }
static void el_copy(EdgeList *d, const EdgeList *s) { d->n = 0; for (int i = 0; i < s->n; i++) LX_VEC_PUSH(d->v, d->n, d->cap, s->v[i]); }

static LxForgeMesh *forge_of(LxEntity e) { return ED.scene && e && lx_entity_valid(ED.scene, e) ? lx_get_forge(ED.scene, e) : NULL; }
static LxForgeMesh *mesh(void) { return forge_of(ED.selected); }

bool ed_forge_editing(void) {
    return g_mode != FM_OBJECT && ED.play == ED_EDIT && mesh() != NULL && !ed_viewport_showing_game();
}
int ed_forge_mode(void) { return g_mode; }

static void clear_selection(void) {
    il_clear(&F.pts);
    il_clear(&F.faces);
    F.edges.n = 0;
}
static int selection_count(void) { return g_mode == FM_VERTEX ? F.pts.n : g_mode == FM_EDGE ? F.edges.n : g_mode == FM_FACE ? F.faces.n : 0; }

static void forget_last(void) {
    L.op = LAST_NONE;
    lx_forge_free_data(&L.before);
    memset(&L.before, 0, sizeof L.before);
}

/* the points what's picked is made of */
static void selected_points(const LxForgeMesh *m, IntList *out) {
    il_clear(out);
    bool *seen = lx_calloc((size_t)m->point_count + 1, 1);
    #define ADD(p) do { int p_ = (p); if (p_ >= 0 && p_ < m->point_count && !seen[p_]) { seen[p_] = true; il_push(out, p_); } } while (0)
    if (g_mode == FM_VERTEX) for (int i = 0; i < F.pts.n; i++) ADD(F.pts.v[i]);
    else if (g_mode == FM_EDGE) for (int i = 0; i < F.edges.n; i++) { ADD(F.edges.v[i].a); ADD(F.edges.v[i].b); }
    else if (g_mode == FM_FACE)
        for (int i = 0; i < F.faces.n; i++) {
            int f = F.faces.v[i];
            if (f < 0 || f >= m->face_count) continue;
            for (int k = 0; k < m->faces[f].count; k++) ADD(FC(m, f)[k]);
        }
    #undef ADD
    lx_free(seen);
}

/* switching modes carries the selection over: faces give their edges and points, points give the faces they close */
static void convert_selection(const LxForgeMesh *m, int from, int to) {
    if (from == to || from == FM_OBJECT || to == FM_OBJECT) { if (to == FM_OBJECT || from == FM_OBJECT) clear_selection(); return; }
    int keep = g_mode;
    g_mode = from;
    IntList pts = {0};
    selected_points(m, &pts);
    g_mode = keep;
    bool *in = lx_calloc((size_t)m->point_count + 1, 1);
    for (int i = 0; i < pts.n; i++) in[pts.v[i]] = true;
    bool *face_in = lx_calloc((size_t)m->face_count + 1, 1);
    if (from == FM_FACE) for (int i = 0; i < F.faces.n; i++) if (F.faces.v[i] < m->face_count) face_in[F.faces.v[i]] = true;
    clear_selection();
    if (to == FM_VERTEX) for (int i = 0; i < pts.n; i++) il_push(&F.pts, pts.v[i]);
    for (int f = 0; f < m->face_count; f++) {
        const int *c = FC(m, f);
        int n = m->faces[f].count;
        bool all = true;
        for (int k = 0; k < n; k++) all &= in[c[k]];
        if (to == FM_FACE && all) il_push(&F.faces, f);
        if (to == FM_EDGE)
            for (int k = 0; k < n; k++) {
                LxForgeEdge e = {c[k], c[(k + 1) % n]};
                if (from == FM_FACE ? face_in[f] : in[e.a] && in[e.b]) el_push(&F.edges, e);
            }
    }
    lx_free(in);
    lx_free(face_in);
    lx_free(pts.v);
}

void ed_forge_set_mode(int mode) {
    mode = ed_build_picked() ? FM_OBJECT : lx_clampi(mode, 0, FM_COUNT - 1);
    LxForgeMesh *m = mesh();
    if (m) convert_selection(m, g_mode, mode);
    else clear_selection();
    g_mode = mode;
    if (mode != FM_OBJECT && ED.gizmo == ED_GIZMO_SELECT) ED.gizmo = ED_GIZMO_MOVE;
    forget_last();
    F.axis = -1;
    ED.inspector_dirty = true;
}

/* the shape picker asked for from a menu (whose click closes popups): opened on the next frame */
static bool g_picker_wanted;
static LxVec2 g_picker_at;
void ed_forge_shape_picker_soon(float x, float y) { g_picker_wanted = true; g_picker_at = lx_v2(x, y); }

void ed_forge_play(void) {
    lx_forge_show_inside(0, -1);
    lx_forge_update(ED.scene);
}

/* once a frame: the Forge Meshes in the scene keep their meshes in step; the selection stays valid */
void ed_forge_frame(void) {
    if (g_picker_wanted) { g_picker_wanted = false; ed_forge_shape_picker(g_picker_at.x, g_picker_at.y); }
    if (!ED.scene) return;
    ed_build_frame();
    lx_forge_update(ED.scene);
    if (g_mode != FM_OBJECT && ed_build_picked()) g_mode = FM_OBJECT;   /* its faces are made from its plan: Build mode instead */
    if (ED.selected != F.e) {
        F.e = ED.selected;
        clear_selection();
        forget_last();
        F.axis = -1;
        if (!mesh() && g_mode != FM_OBJECT) g_mode = FM_OBJECT;
    }
    LxForgeMesh *m = mesh();
    if (!m) return;
    for (int i = F.pts.n - 1; i >= 0; i--) if (F.pts.v[i] >= m->point_count) F.pts.v[i] = F.pts.v[--F.pts.n];
    for (int i = F.faces.n - 1; i >= 0; i--) if (F.faces.v[i] >= m->face_count) F.faces.v[i] = F.faces.v[--F.faces.n];
    for (int i = F.edges.n - 1; i >= 0; i--)
        if (F.edges.v[i].a >= m->point_count || F.edges.v[i].b >= m->point_count) F.edges.v[i] = F.edges.v[--F.edges.n];
}

/* a change to the mesh: drawn now, one undo step, the inspector shows it */
static void mesh_changed(bool commit) {
    lx_forge_changed(ED.scene, ED.selected);
    ed_mark_changed();
    if (commit) ed_commit();
    ED.inspector_dirty = true;
}

/* ================================================================ the Scene view */
static LxMat4 world_of(void) { return lx_entity_world_matrix(ED.scene, ED.selected); }

static void refresh_world(const LxForgeMesh *m) {
    if (m->point_count > g_wp_cap) { g_wp_cap = m->point_count * 2; g_wp = lx_realloc(g_wp, sizeof(LxVec3) * (size_t)g_wp_cap); }
    if (m->face_count > g_front_cap) { g_front_cap = m->face_count * 2; g_front = lx_realloc(g_front, (size_t)g_front_cap); }
    LxMat4 w = world_of();
    for (int i = 0; i < m->point_count; i++) g_wp[i] = lx_mat4_point(w, m->points[i]);
    LxVec3 eye = ed_view_eye();
    for (int f = 0; f < m->face_count; f++) {
        const int *c = FC(m, f);
        int n = m->faces[f].count;
        LxVec3 nn = lx_v3(0, 0, 0), ctr = lx_v3(0, 0, 0);
        for (int i = 0; i < n; i++) {   /* the normal from the world positions (right under any scale) */
            LxVec3 p = g_wp[c[i]], q = g_wp[c[(i + 1) % n]];
            nn.x += (p.y - q.y) * (p.z + q.z);
            nn.y += (p.z - q.z) * (p.x + q.x);
            nn.z += (p.x - q.x) * (p.y + q.y);
            ctr = lx_add3(ctr, p);
        }
        ctr = lx_scale3(ctr, 1.0f / (float)lx_maxi(n, 1));
        g_front[f] = lx_dot3(nn, lx_sub3(eye, ctr)) > 0;
    }
}

/* the mesh with its bevels cut in, as it's drawn: its faces 0 .. face_count - 1 are the sharp mesh's own. While it's
 * the one being looked at, g_wp and g_front are its points and faces. */
static LxForgeMesh g_cut;
static LxVec3 *g_other_wp;
static int g_other_wp_cap, g_other_front_cap;
static bool *g_other_front;
static void swap_view(void) {
    LxVec3 *w = g_wp; g_wp = g_other_wp; g_other_wp = w;
    bool *f = g_front; g_front = g_other_front; g_other_front = f;
    int n = g_wp_cap; g_wp_cap = g_other_wp_cap; g_other_wp_cap = n;
    n = g_front_cap; g_front_cap = g_other_front_cap; g_other_front_cap = n;
}

static bool ray_tri(LxRay r, LxVec3 a, LxVec3 b, LxVec3 c, float *t) {
    LxVec3 e1 = lx_sub3(b, a), e2 = lx_sub3(c, a), p = lx_cross3(r.dir, e2);
    float det = lx_dot3(e1, p);
    if (fabsf(det) < 1e-12f) return false;
    float inv = 1.0f / det;
    LxVec3 s = lx_sub3(r.origin, a);
    float u = lx_dot3(s, p) * inv;
    if (u < 0 || u > 1) return false;
    LxVec3 q = lx_cross3(s, e1);
    float v = lx_dot3(r.dir, q) * inv;
    if (v < 0 || u + v > 1) return false;
    *t = lx_dot3(e2, q) * inv;
    return *t > 1e-5f;
}
/* the nearest face the ray meets from in front (-1 none) */
static int ray_faces(const LxForgeMesh *m, LxRay r, float *dist) {
    int best = -1, tri[3 * 256];
    float bt = 1e30f;
    for (int f = 0; f < m->face_count; f++) {
        if (!g_front[f] || m->faces[f].count > 258) continue;
        int nt = lx_forge_triangulate(m, f, tri);
        const int *c = FC(m, f);
        for (int k = 0; k < nt; k++) {
            float t;
            if (ray_tri(r, g_wp[c[tri[k * 3]]], g_wp[c[tri[k * 3 + 1]]], g_wp[c[tri[k * 3 + 2]]], &t) && t < bt) { bt = t; best = f; }
        }
    }
    if (dist) *dist = bt;
    return best;
}
/* a point of the mesh the camera can see (nothing of the mesh in front of it) */
static bool point_visible(const LxForgeMesh *m, LxVec3 p) {
    LxVec3 eye = ed_view_eye(), d = lx_sub3(p, eye);
    float len = lx_len3(d);
    if (len < 1e-5f) return true;
    LxRay r = {eye, lx_scale3(d, 1.0f / len)};
    float t;
    return ray_faces(m, r, &t) < 0 || t >= len * 0.995f - 1e-3f;
}
static float seg_dist(LxVec2 p, LxVec2 a, LxVec2 b, float *at) {
    float dx = b.x - a.x, dy = b.y - a.y, l2 = dx * dx + dy * dy;
    float t = l2 > 0 ? lx_clampf(((p.x - a.x) * dx + (p.y - a.y) * dy) / l2, 0, 1) : 0;
    if (at) *at = t;
    float ex = a.x + dx * t - p.x, ey = a.y + dy * t - p.y;
    return sqrtf(ex * ex + ey * ey);
}

static void find_hover(const LxForgeMesh *m, LxRay ray) {
    F.hover_kind = 0;
    float k = ui_scale(ED.ui);
    LxVec2 mouse = lx_mouse_pos();
    if (g_mode == FM_FACE) {
        int f = ray_faces(m, ray, NULL);
        if (f >= 0) { F.hover_kind = FM_FACE; F.hover = f; }
    } else if (g_mode == FM_VERTEX) {
        float best = 11 * k;
        for (int f = 0; f < m->face_count; f++) {
            if (!g_front[f]) continue;
            for (int i = 0; i < m->faces[f].count; i++) {
                int p = FC(m, f)[i];
                LxVec2 s;
                if (!ed_viewport_to_screen(g_wp[p], &s)) continue;
                float d = sqrtf((s.x - mouse.x) * (s.x - mouse.x) + (s.y - mouse.y) * (s.y - mouse.y));
                if (d < best && point_visible(m, g_wp[p])) { best = d; F.hover_kind = FM_VERTEX; F.hover = p; }
            }
        }
    } else if (g_mode == FM_EDGE) {
        float best = 8 * k;
        for (int f = 0; f < m->face_count; f++) {
            if (!g_front[f]) continue;
            int n = m->faces[f].count;
            for (int i = 0; i < n; i++) {
                int a = FC(m, f)[i], b = FC(m, f)[(i + 1) % n];
                LxVec2 sa, sb;
                if (!ed_viewport_to_screen(g_wp[a], &sa) || !ed_viewport_to_screen(g_wp[b], &sb)) continue;
                float t, d = seg_dist(mouse, sa, sb, &t);
                if (d < best && point_visible(m, lx_lerp3(g_wp[a], g_wp[b], t))) {
                    best = d;
                    F.hover_kind = FM_EDGE;
                    F.hover_edge.a = a;
                    F.hover_edge.b = b;
                }
            }
        }
    }
}

static void pick(bool add, bool take) {
    if (!add && !take) clear_selection();
    if (!F.hover_kind) return;
    if (F.hover_kind == FM_VERTEX) {
        bool has = il_has(&F.pts, F.hover);
        if (take || (add && has)) il_remove(&F.pts, F.hover);
        else if (!has) il_push(&F.pts, F.hover);
    } else if (F.hover_kind == FM_EDGE) {
        bool has = el_has(&F.edges, F.hover_edge);
        if (take || (add && has)) el_remove(&F.edges, F.hover_edge);
        else el_push(&F.edges, F.hover_edge);
    } else if (F.hover_kind == FM_FACE) {
        bool has = il_has(&F.faces, F.hover);
        if (take || (add && has)) il_remove(&F.faces, F.hover);
        else if (!has) il_push(&F.faces, F.hover);
    }
}

static void box_pick(const LxForgeMesh *m, LxVec2 a, LxVec2 b, bool add, bool take) {
    float x0 = lx_minf(a.x, b.x), x1 = lx_maxf(a.x, b.x), y0 = lx_minf(a.y, b.y), y1 = lx_maxf(a.y, b.y);
    if (!add && !take) clear_selection();
    #define INSIDE(s) ((s).x >= x0 && (s).x <= x1 && (s).y >= y0 && (s).y <= y1)
    bool *vis = lx_calloc((size_t)m->point_count + 1, 1), *done = lx_calloc((size_t)m->point_count + 1, 1);
    for (int f = 0; f < m->face_count; f++) {
        if (!g_front[f]) continue;
        for (int i = 0; i < m->faces[f].count; i++) {
            int p = FC(m, f)[i];
            if (done[p]) continue;
            done[p] = true;
            LxVec2 s;
            vis[p] = ed_viewport_to_screen(g_wp[p], &s) && INSIDE(s) && point_visible(m, g_wp[p]);
        }
    }
    for (int f = 0; f < m->face_count; f++) {
        if (!g_front[f]) continue;
        const int *c = FC(m, f);
        int n = m->faces[f].count;
        if (g_mode == FM_FACE) {
            bool all = true;
            for (int i = 0; i < n; i++) all &= vis[c[i]];
            if (all) { if (take) il_remove(&F.faces, f); else if (!il_has(&F.faces, f)) il_push(&F.faces, f); }
        } else if (g_mode == FM_EDGE) {
            for (int i = 0; i < n; i++) {
                LxForgeEdge e = {c[i], c[(i + 1) % n]};
                if (vis[e.a] && vis[e.b]) { if (take) el_remove(&F.edges, e); else el_push(&F.edges, e); }
            }
        } else {
            for (int i = 0; i < n; i++)
                if (vis[c[i]]) { if (take) il_remove(&F.pts, c[i]); else if (!il_has(&F.pts, c[i])) il_push(&F.pts, c[i]); }
        }
    }
    #undef INSIDE
    lx_free(vis);
    lx_free(done);
}

/* ---- the gizmo on what's picked ---- */
static void gizmo_axes(LxVec3 axes[3]) {
    for (int a = 0; a < 3; a++) {
        LxVec3 base = a == 0 ? lx_v3(1, 0, 0) : a == 1 ? lx_v3(0, 1, 0) : lx_v3(0, 0, 1);
        axes[a] = ED.gizmo_local ? lx_norm3(lx_mat4_dir(world_of(), base)) : base;
    }
}
static bool selection_centre(const LxForgeMesh *m, LxVec3 *c) {
    IntList pts = {0};
    selected_points(m, &pts);
    LxVec3 sum = lx_v3(0, 0, 0);
    for (int i = 0; i < pts.n; i++) sum = lx_add3(sum, g_wp[pts.v[i]]);
    bool any = pts.n > 0;
    if (any) *c = lx_scale3(sum, 1.0f / (float)pts.n);
    lx_free(pts.v);
    return any;
}
static float snapf(float v, float step) { return step > 0 ? roundf(v / step) * step : v; }

/* the picked points onto the grid (world positions; the mesh may be moved, turned or scaled) */
void ed_forge_snap_selection(void) {
    LxForgeMesh *m = mesh();
    if (!m) return;
    IntList pts = {0};
    selected_points(m, &pts);
    if (!pts.n) { ui_notify(ED.ui, "Pick points, edges or faces to put on the grid"); lx_free(pts.v); return; }
    LxMat4 w = world_of(), inv = lx_mat4_inverse(w);
    for (int i = 0; i < pts.n; i++) m->points[pts.v[i]] = lx_mat4_point(inv, ed_snap_grid3(lx_mat4_point(w, m->points[pts.v[i]])));
    lx_free(pts.v);
    m->modelled = true;
    forget_last();
    mesh_changed(true);
}

static void begin_drag(LxForgeMesh *m, int axis, LxRay ray) {
    /* Shift: pull new geometry out first, then move it */
    if (lx_key_down(LX_KEY_SHIFT) && ED.gizmo == ED_GIZMO_MOVE) {
        if (g_mode == FM_FACE && F.faces.n) {
            lx_forge_extrude_faces(m, F.faces.v, F.faces.n, 0, false);
        } else if (g_mode == FM_EDGE && F.edges.n) {
            LxForgeEdge *made = lx_alloc(sizeof(LxForgeEdge) * (size_t)F.edges.n);
            int n = lx_forge_extrude_edges(m, F.edges.v, F.edges.n, 0, made);
            if (n) { F.edges.n = 0; for (int i = 0; i < n; i++) el_push(&F.edges, made[i]); }
            else ui_notify(ED.ui, "Only open edges (with a face on one side) can be pulled out");
            lx_free(made);
        }
        lx_forge_changed(ED.scene, ED.selected);
        refresh_world(m);
        forget_last();
    }
    F.axis = axis;
    selected_points(m, &F.drag_pts);
    F.drag_from = lx_realloc(F.drag_from, sizeof(LxVec3) * (size_t)lx_maxi(F.drag_pts.n, 1));
    for (int i = 0; i < F.drag_pts.n; i++) F.drag_from[i] = g_wp[F.drag_pts.v[i]];
    selection_centre(m, &F.centre0);
    LxVec3 axes[3];
    gizmo_axes(axes);
    F.press = lx_mouse_pos();
    if (axis < 3) {
        if (ED.gizmo == ED_GIZMO_ROTATE) {
            LxVec3 ax = axes[axis], u = lx_norm3(lx_cross3(ax, fabsf(ax.y) < 0.9f ? lx_v3(0, 1, 0) : lx_v3(1, 0, 0))), v = lx_cross3(ax, u), hit;
            F.angle0 = ed_ray_plane(ray, F.centre0, ax, &hit) ? atan2f(lx_dot3(lx_sub3(hit, F.centre0), v), lx_dot3(lx_sub3(hit, F.centre0), u)) : 0;
        } else F.t0 = ed_axis_param(F.centre0, axes[axis], ray);
    }
}

static void update_drag(LxForgeMesh *m, LxRay ray) {
    LxVec3 axes[3];
    gizmo_axes(axes);
    bool snap = ed_snapping();
    LxVec3 c = F.centre0, move = lx_v3(0, 0, 0);
    LxQuat rot = lx_quat_identity();
    LxVec3 scale_axis = lx_v3(0, 0, 0);
    float scale = 1;
    /* perfect snapping: each point lands on the grid on the world axis being dragged (3: on all of them) */
    int on_grid = -1;
    if (ED.gizmo == ED_GIZMO_MOVE) {
        if (F.axis < 3) {
            float t = ed_axis_param(c, axes[F.axis], ray) - F.t0;
            on_grid = snap ? ed_world_axis(axes[F.axis]) : -1;
            if (snap && on_grid < 0) t = snapf(t, ED.snap_move);   /* a turned axis: no grid line along it, so the distance snaps */
            move = lx_scale3(axes[F.axis], t);
        } else {
            LxVec3 hit;
            if (ed_ray_plane(ray, c, ed_view_forward(), &hit)) move = lx_sub3(hit, c);
            if (snap) on_grid = 3;
        }
    } else if (ED.gizmo == ED_GIZMO_ROTATE && F.axis < 3) {
        LxVec3 ax = axes[F.axis], u = lx_norm3(lx_cross3(ax, fabsf(ax.y) < 0.9f ? lx_v3(0, 1, 0) : lx_v3(1, 0, 0))), v = lx_cross3(ax, u), hit;
        if (ed_ray_plane(ray, c, ax, &hit)) {
            float deg = (atan2f(lx_dot3(lx_sub3(hit, c), v), lx_dot3(lx_sub3(hit, c), u)) - F.angle0) * LX_RAD2DEG;
            if (snap) deg = snapf(deg, ED.snap_rotate);
            rot = lx_quat_axis_angle(ax, deg * LX_DEG2RAD);
        }
    } else if (ED.gizmo == ED_GIZMO_SCALE) {
        if (F.axis < 3) {
            float t = (ed_axis_param(c, axes[F.axis], ray) - F.t0) / lx_maxf(ed_gizmo_size(c), 1e-3f);
            scale = 1.0f + t;
            if (snap) scale = snapf(scale, ED.snap_scale);
            scale_axis = axes[F.axis];
            if (snap) on_grid = ed_world_axis(scale_axis);
        } else {
            scale = 1.0f + (lx_mouse_pos().x - F.press.x) / (120.0f * ui_scale(ED.ui));
            if (snap) scale = snapf(scale, ED.snap_scale);
        }
    }
    LxMat4 inv = lx_mat4_inverse(world_of());
    for (int i = 0; i < F.drag_pts.n; i++) {
        LxVec3 d = lx_sub3(F.drag_from[i], c), w;
        if (ED.gizmo == ED_GIZMO_ROTATE) w = lx_add3(c, lx_quat_rotate(rot, d));
        else if (ED.gizmo == ED_GIZMO_SCALE) {
            if (F.axis < 3) w = lx_add3(F.drag_from[i], lx_scale3(scale_axis, lx_dot3(d, scale_axis) * (scale - 1)));
            else w = lx_add3(c, lx_scale3(d, scale));
        } else w = lx_add3(F.drag_from[i], move);
        if (on_grid == 3) w = ed_snap_grid3(w);
        else if (on_grid == 0) w.x = ed_snap_grid(w.x);
        else if (on_grid == 1) w.y = ed_snap_grid(w.y);
        else if (on_grid == 2) w.z = ed_snap_grid(w.z);
        m->points[F.drag_pts.v[i]] = lx_mat4_point(inv, w);
    }
    m->modelled = true;
    mesh_changed(false);
    ED.inspector_dirty = false;   /* bound fields read live values; the inspector rebuilds when the drag ends */
}

void ed_forge_viewport(LxRay ray, bool hot, bool inside) {
    LxForgeMesh *m = mesh();
    if (!m) return;
    refresh_world(m);
    /* a drag in progress */
    if (F.axis >= 0) {
        if (!lx_mouse_down(LX_MOUSE_LEFT)) {
            F.axis = -1;
            mesh_changed(true);
        } else update_drag(m, ray);
        return;
    }
    LxVec3 c, axes[3];
    gizmo_axes(axes);
    bool has_centre = selection_centre(m, &c);
    F.hover_axis = hot && has_centre ? ed_gizmo_pick(c, axes) : -1;
    if (hot && F.hover_axis < 0 && !F.boxing) find_hover(m, ray);
    else if (!F.boxing) F.hover_kind = 0;
    if (hot && lx_mouse_pressed(LX_MOUSE_LEFT)) {
        if (F.hover_axis >= 0) { begin_drag(m, F.hover_axis, ray); return; }
        F.pressing = true;
        F.boxing = false;
        F.box0 = lx_mouse_pos();
    }
    if (F.pressing) {
        LxVec2 p = lx_mouse_pos();
        if (!F.boxing && (fabsf(p.x - F.box0.x) > 5 || fabsf(p.y - F.box0.y) > 5)) F.boxing = true;
        if (!lx_mouse_down(LX_MOUSE_LEFT)) {
            bool add = lx_key_down(LX_KEY_SHIFT), take = lx_key_down(LX_KEY_CTRL);
            if (F.boxing) box_pick(m, F.box0, p, add, take);
            else if (inside) {
                if (F.hover_kind) pick(add, take);
                else {
                    /* nothing of this mesh there: another object, or nothing */
                    float dist;
                    LxEntity hit = lx_scene_raycast(ED.scene, ray, 5000.0f, &dist);
                    while (hit && lx_entity_generated(ED.scene, hit)) hit = lx_entity_parent(ED.scene, hit);
                    if (hit && hit != ED.selected) ed_select(hit);
                    else if (!add && !take) clear_selection();
                }
            }
            F.pressing = F.boxing = false;
            forget_last();
            ED.inspector_dirty = true;
        }
    }
}

static void line3(UiCtx *ui, LxVec3 a, LxVec3 b, float th, uint32_t col) {
    LxVec2 sa, sb;
    if (ed_viewport_to_screen(a, &sa) && ed_viewport_to_screen(b, &sb)) ui_draw_line(ui, sa.x, sa.y, sb.x, sb.y, th, col);
}
static void fill_face(UiCtx *ui, const LxForgeMesh *m, int f, uint32_t col) {
    int tri[3 * 256];
    if (m->faces[f].count > 258) return;
    int nt = lx_forge_triangulate(m, f, tri);
    const int *c = FC(m, f);
    for (int k = 0; k < nt; k++) {
        LxVec2 a, b, d;
        if (!ed_viewport_to_screen(g_wp[c[tri[k * 3]]], &a) || !ed_viewport_to_screen(g_wp[c[tri[k * 3 + 1]]], &b) ||
            !ed_viewport_to_screen(g_wp[c[tri[k * 3 + 2]]], &d)) continue;
        ui_draw_triangle(ui, a.x, a.y, b.x, b.y, d.x, d.y, col);
    }
}
static void outline_face(UiCtx *ui, const LxForgeMesh *m, int f, float th, uint32_t col) {
    const int *c = FC(m, f);
    int n = m->faces[f].count;
    for (int i = 0; i < n; i++) line3(ui, g_wp[c[i]], g_wp[c[(i + 1) % n]], th, col);
}

void ed_forge_draw(UiCtx *ui) {
    LxForgeMesh *m = mesh();
    if (!m) return;
    refresh_world(m);
    const UiTheme *t = ui_theme(ui);
    float k = ui_scale(ui);
    uint32_t pick_col = t->accent, hover_col = UI_HEX(0xffe066), wire = UI_RGBA(235, 240, 250, 120);
    /* faces and wire as they look with their bevels; the sharp edges still there underneath as thin lines, to pick */
    LxForgeMesh *sharp = m;
    if (sharp->bevel_count) {
        uint32_t ghost = ui_alpha(pick_col, 0.55f);
        for (int f = 0; f < sharp->face_count; f++) {
            int n = g_front[f] ? sharp->faces[f].count : 0;
            for (int i = 0; i < n; i++) {
                LxForgeEdge e = {FC(sharp, f)[i], FC(sharp, f)[(i + 1) % n]};
                if (lx_forge_get_bevel(sharp, e) > 0) line3(ui, g_wp[e.a], g_wp[e.b], 1.0f * k, ghost);
            }
        }
        lx_forge_bevelled(sharp, &g_cut);
        swap_view();
        refresh_world(&g_cut);
        m = &g_cut;
    }
    /* the faces picked and under the mouse */
    if (g_mode == FM_FACE) {
        for (int i = 0; i < F.faces.n; i++) if (F.faces.v[i] < m->face_count) fill_face(ui, m, F.faces.v[i], ui_alpha(pick_col, 0.38f));
        if (F.hover_kind == FM_FACE && F.hover < m->face_count) fill_face(ui, m, F.hover, UI_RGBA(255, 255, 255, 34));
    }
    /* the wire: edges of the faces looking this way */
    for (int f = 0; f < m->face_count; f++) if (g_front[f]) outline_face(ui, m, f, 1.2f * k, wire);
    if (g_mode == FM_FACE) {
        for (int i = 0; i < F.faces.n; i++) if (F.faces.v[i] < m->face_count) outline_face(ui, m, F.faces.v[i], 2.2f * k, pick_col);
        if (F.hover_kind == FM_FACE && F.hover < m->face_count) outline_face(ui, m, F.hover, 1.8f * k, hover_col);
    }
    if (m != sharp) { swap_view(); m = sharp; }
    if (g_mode == FM_EDGE) {
        for (int i = 0; i < F.edges.n; i++) line3(ui, g_wp[F.edges.v[i].a], g_wp[F.edges.v[i].b], 3.2f * k, pick_col);
        if (F.hover_kind == FM_EDGE) line3(ui, g_wp[F.hover_edge.a], g_wp[F.hover_edge.b], 3.0f * k, hover_col);
    } else if (g_mode == FM_VERTEX) {
        bool *drawn = lx_calloc((size_t)m->point_count + 1, 1);
        float r = 3.2f * k;
        for (int f = 0; f < m->face_count; f++) {
            if (!g_front[f]) continue;
            for (int i = 0; i < m->faces[f].count; i++) {
                int p = FC(m, f)[i];
                if (drawn[p]) continue;
                drawn[p] = true;
                LxVec2 s;
                if (ed_viewport_to_screen(g_wp[p], &s)) ui_draw_rect(ui, s.x - r, s.y - r, r * 2, r * 2, UI_RGBA(235, 240, 250, 200), 1);
            }
        }
        lx_free(drawn);
        for (int i = 0; i < F.pts.n; i++) {
            LxVec2 s;
            if (ed_viewport_to_screen(g_wp[F.pts.v[i]], &s)) ui_draw_rect(ui, s.x - r * 1.4f, s.y - r * 1.4f, r * 2.8f, r * 2.8f, pick_col, 2);
        }
        if (F.hover_kind == FM_VERTEX) {
            LxVec2 s;
            if (ed_viewport_to_screen(g_wp[F.hover], &s)) ui_draw_ring(ui, s.x, s.y, r * 2.2f, 2 * k, hover_col, 16);
        }
    }
    if (F.boxing) {
        LxVec2 p = lx_mouse_pos();
        float x0 = lx_minf(F.box0.x, p.x), y0 = lx_minf(F.box0.y, p.y);
        ui_draw_rect(ui, x0, y0, fabsf(p.x - F.box0.x), fabsf(p.y - F.box0.y), ui_alpha(t->accent, 0.12f), 0);
        ui_draw_border(ui, x0, y0, fabsf(p.x - F.box0.x), fabsf(p.y - F.box0.y), ui_alpha(t->accent, 0.8f), 0, 1.2f * k);
    }
    LxVec3 c, axes[3];
    gizmo_axes(axes);
    if (selection_centre(m, &c)) ed_gizmo_draw(ui, c, axes, F.axis >= 0 ? F.axis : F.hover_axis);
    /* which mode, in the corner, so it's never a surprise */
    char badge[96];
    snprintf(badge, sizeof badge, "LUX FORGE  ·  %s mode  ·  %d picked", k_mode_names[g_mode], selection_count());
    UiNode *v = ED.viewport;
    if (v) {
        float tw = ui_text_width(ui, UI_FONT_BOLD, badge) + 24 * k;
        float bx = v->x + 10 * k, by = v->y + v->ch - 34 * k;
        ui_draw_rect(ui, bx, by, tw, 24 * k, UI_RGBA(22, 13, 12, 200), 12 * k);
        ui_draw_text(ui, UI_FONT_BOLD, bx + 12 * k, by + (24 * k - ui_line_height(ui, UI_FONT_BOLD)) * 0.5f, badge, t->accent);
    }
}

/* ================================================================ the tools */
typedef enum {
    T_EXTRUDE_FACES, T_BEVEL_FACES, T_SUBDIVIDE_FACES, T_DELETE_FACES, T_DETACH, T_MERGE, T_TRIANGULATE, T_FLIP,
    T_EXTRUDE_EDGES, T_BEVEL_EDGES, T_LOOP, T_SUBDIVIDE_EDGES, T_CONNECT_EDGES, T_BRIDGE, T_FILL_HOLE,
    T_WELD, T_COLLAPSE, T_CONNECT_POINTS,
    T_CENTER_PIVOT, T_FREEZE, T_MIRROR_X, T_MIRROR_Z, T_FLIP_ALL,
    T_SNAP_GRID,
    T_COUNT
} Tool;
enum { G_EXTRUDE, G_BEVEL, G_SUBDIVIDE, G_DELETE, G_DETACH, G_MERGE, G_TRIANGULATE, G_FLIP, G_LOOP, G_CONNECT, G_BRIDGE,
       G_FILL, G_WELD, G_COLLAPSE, G_PIVOT, G_FREEZE, G_MIRROR, G_OBJECT, G_VERTEX, G_EDGE, G_FACE, G_GRID };
#define FM_ANY_PART FM_COUNT   /* a tool for Vertex, Edge and Face mode alike */
static const struct { const char *name; int mode, glyph; const char *help; } k_tools[T_COUNT] = {
    {"Extrude", FM_FACE, G_EXTRUDE, "Pulls the picked faces out, with new sides joining them on. Tip: hold Shift while dragging the arrows to extrude and move in one go."},
    {"Bevel", FM_FACE, G_BEVEL, "Softens every edge round the picked faces with a slanted face. The edges stay underneath, so its width can be changed or taken off later."},
    {"Subdivide", FM_FACE, G_SUBDIVIDE, "Splits each picked face into four-sided pieces, one per corner."},
    {"Delete", FM_FACE, G_DELETE, "Removes the picked faces, leaving a hole (Del does this too)."},
    {"Detach", FM_FACE, G_DETACH, "Moves the picked faces out into a new Forge Mesh of their own."},
    {"Merge", FM_FACE, G_MERGE, "Joins faces that sit side by side into one face."},
    {"Triangulate", FM_FACE, G_TRIANGULATE, "Splits the picked faces into triangles."},
    {"Flip", FM_FACE, G_FLIP, "Turns the picked faces round, so they face the other way."},
    {"Extrude", FM_EDGE, G_EXTRUDE, "Pulls open edges (with a face on one side only) out into new faces. Hold Shift while dragging the arrows to do it by hand."},
    {"Bevel", FM_EDGE, G_BEVEL, "Softens each picked edge with a slanted face, joined up with any bevels beside it. The edge stays underneath, so its width can be changed or taken off later."},
    {"Edge Loop", FM_EDGE, G_LOOP, "Cuts a new loop of edges right round the mesh, across the picked edge."},
    {"Subdivide", FM_EDGE, G_SUBDIVIDE, "Adds points along the picked edges."},
    {"Connect", FM_EDGE, G_CONNECT, "Splits faces with a new edge through the middles of the picked edges."},
    {"Bridge", FM_EDGE, G_BRIDGE, "Joins two open edges with a new face between them."},
    {"Fill Hole", FM_EDGE, G_FILL, "Closes the hole an open edge runs round with a new face."},
    {"Weld", FM_VERTEX, G_WELD, "Joins the picked points that are closer together than the weld distance."},
    {"Collapse", FM_VERTEX, G_COLLAPSE, "Joins all the picked points into one, at their middle."},
    {"Connect", FM_VERTEX, G_CONNECT, "Splits faces with new edges between the picked points."},
    {"Center Pivot", FM_OBJECT, G_PIVOT, "Moves the object's pivot to the middle of its base, without moving the mesh."},
    {"Freeze", FM_OBJECT, G_FREEZE, "Bakes the object's rotation and scale into the mesh, leaving them at 0 and 1."},
    {"Mirror X", FM_OBJECT, G_MIRROR, "Mirrors the mesh left to right, about its pivot."},
    {"Mirror Z", FM_OBJECT, G_MIRROR, "Mirrors the mesh front to back, about its pivot."},
    {"Flip All", FM_OBJECT, G_FLIP, "Turns every face round (inside out)."},
    {"Snap to Grid", FM_ANY_PART, G_GRID, "Puts the picked points exactly on the grid (the size set on the Scene view's bar)."},
};
static bool tool_in_mode(int t) { return k_tools[t].mode == g_mode || (k_tools[t].mode == FM_ANY_PART && g_mode != FM_OBJECT); }

static int open_edges_picked(const LxForgeMesh *m) {
    int n = 0;
    for (int i = 0; i < F.edges.n; i++) n += lx_forge_edge_faces(m, F.edges.v[i], NULL, 0) == 1;
    return n;
}
/* NULL when the tool can run on what's picked, else why it can't (the tile is faded and says so) */
static const char *tool_blocked(const LxForgeMesh *m, Tool t) {
    switch (k_tools[t].mode) {
    case FM_FACE: if (!F.faces.n) return "Pick one or more faces first"; break;
    case FM_EDGE: if (!F.edges.n) return "Pick one or more edges first"; break;
    case FM_VERTEX: if (!F.pts.n) return "Pick one or more points first"; break;
    case FM_ANY_PART: if (!selection_count()) return "Pick something first"; break;
    default: break;
    }
    switch (t) {
    case T_MERGE: return F.faces.n < 2 ? "Pick two or more faces that sit side by side" : NULL;
    case T_DETACH: return F.faces.n >= m->face_count ? "That's every face: there would be nothing left" : NULL;
    case T_EXTRUDE_EDGES: return open_edges_picked(m) ? NULL : "Needs an open edge (a face on one side only)";
    case T_BRIDGE: return F.edges.n == 2 && open_edges_picked(m) == 2 ? NULL : "Pick exactly two open edges";
    case T_FILL_HOLE: return open_edges_picked(m) ? NULL : "Pick an edge round a hole";
    case T_LOOP: return F.edges.n == 1 ? NULL : "Pick one edge for the loop to cross";
    case T_WELD: case T_COLLAPSE: return F.pts.n < 2 ? "Pick two or more points" : NULL;
    case T_CONNECT_POINTS: return F.pts.n < 2 ? "Pick two or more points on the same face" : NULL;
    case T_CONNECT_EDGES: return F.edges.n < 2 ? "Pick two or more edges of the same face" : NULL;
    case T_FREEZE: {
        LxVec3 r = lx_entity_euler(ED.scene, ED.selected), s = lx_entity_scale(ED.scene, ED.selected);
        return fabsf(r.x) + fabsf(r.y) + fabsf(r.z) < 1e-4f && fabsf(s.x - 1) + fabsf(s.y - 1) + fabsf(s.z - 1) < 1e-4f ? "It isn't rotated or scaled" : NULL;
    }
    default: return NULL;
    }
}

static void remember(int op, const LxForgeMesh *m) {
    forget_last();
    L.op = op;
    L.e = ED.selected;
    lx_forge_copy(&L.before, m);
    il_copy(&L.faces, &F.faces);
    il_copy(&L.pts, &F.pts);
    el_copy(&L.edges, &F.edges);
}
/* the adjustable tools, from the mesh as it was before them */
static int run_adjustable(LxForgeMesh *m) {
    switch (L.op) {
    case LAST_EXTRUDE_FACES: return lx_forge_extrude_faces(m, L.faces.v, L.faces.n, g_extrude, g_each_alone);
    case LAST_EXTRUDE_EDGES: {
        LxForgeEdge *made = lx_alloc(sizeof(LxForgeEdge) * (size_t)lx_maxi(L.edges.n, 1));
        int n = lx_forge_extrude_edges(m, L.edges.v, L.edges.n, g_extrude, made);
        F.edges.n = 0;
        for (int i = 0; i < n; i++) el_push(&F.edges, made[i]);
        lx_free(made);
        return n;
    }
    case LAST_SUBDIVIDE_EDGES: return lx_forge_subdivide_edges(m, L.edges.v, L.edges.n, g_cuts);
    case LAST_WELD: return lx_forge_weld_points(m, L.pts.v, L.pts.n, g_weld);
    case LAST_LOOP: return L.edges.n ? lx_forge_insert_edge_loop(m, L.edges.v[0], g_loop_at) : 0;
    default: return 0;
    }
}
/* the last tool's setting was changed: put the mesh back as it was and run it again */
static void adjust_changed(UiNode *n) {
    LX_UNUSED(n);
    LxForgeMesh *m = mesh();
    if (!m || L.op == LAST_NONE || L.e != ED.selected) return;
    lx_forge_copy(m, &L.before);
    if (L.op != LAST_EXTRUDE_EDGES) { il_copy(&F.faces, &L.faces); il_copy(&F.pts, &L.pts); el_copy(&F.edges, &L.edges); }
    run_adjustable(m);
    if (L.op == LAST_WELD) clear_selection();   /* points were renumbered */
    if (L.op == LAST_LOOP) F.edges.n = 0;
    m->modelled = true;
    lx_forge_changed(ED.scene, ED.selected);
    ed_mark_changed();
}

static void bevel_face_edges(const LxForgeMesh *m, EdgeList *out) {
    out->n = 0;
    for (int i = 0; i < F.faces.n; i++) {
        int f = F.faces.v[i];
        if (f >= m->face_count) continue;
        int n = m->faces[f].count;
        for (int k = 0; k < n; k++) { LxForgeEdge e = {FC(m, f)[k], FC(m, f)[(k + 1) % n]}; el_push(out, e); }
    }
}

static void run_tool(Tool t) {
    LxForgeMesh *m = mesh();
    if (!m || tool_blocked(m, t)) return;
    LxScene *s = ED.scene;
    LxEntity e = ED.selected;
    int done = 0;
    const char *msg = NULL;
    switch (t) {
    case T_EXTRUDE_FACES: remember(LAST_EXTRUDE_FACES, m); done = run_adjustable(m); break;
    case T_BEVEL_FACES: {   /* every edge round the picked faces */
        EdgeList el = {0};
        bevel_face_edges(m, &el);
        done = lx_forge_set_bevel(m, el.v, el.n, g_bevel);
        lx_free(el.v);
        if (!done) msg = "Nothing to bevel: an edge needs a face on both sides";
        break;
    }
    case T_SUBDIVIDE_FACES: done = lx_forge_subdivide_faces(m, F.faces.v, F.faces.n); clear_selection(); break;
    case T_DELETE_FACES: done = lx_forge_delete_faces(m, F.faces.v, F.faces.n); clear_selection(); break;
    case T_MERGE:
        done = lx_forge_merge_faces(m, F.faces.v, F.faces.n);
        if (!done) msg = "Those faces can't become one: they must sit side by side, with no hole between";
        clear_selection();
        break;
    case T_TRIANGULATE: done = lx_forge_triangulate_faces(m, F.faces.v, F.faces.n); break;
    case T_FLIP: done = lx_forge_flip_faces(m, F.faces.v, F.faces.n); break;
    case T_DETACH: {
        LxEntity ne = lx_entity_create(s, "Detached");
        LxForgeMesh *dm = lx_forge_component_ensure(s, ne);
        LxEntityData *src = lx_entity_data(s, e);
        dm->shape = src->forge->shape;
        m = lx_get_forge(s, e);
        done = lx_forge_detach_faces(m, F.faces.v, F.faces.n, dm);
        lx_entity_set_parent(s, ne, lx_entity_parent(s, e));
        LxEntityData *dd = lx_entity_data(s, ne), *sd = lx_entity_data(s, e);
        dd->position = sd->position; dd->rotation = sd->rotation; dd->euler = sd->euler; dd->scale = sd->scale;
        lx_forge_changed(s, ne);
        LxMeshRenderer *mr = lx_get_mesh(s, ne), *smr = lx_get_mesh(s, e);
        if (mr && smr) { lx_strcpy(mr->material, sizeof mr->material, smr->material); mr->static_geometry = smr->static_geometry; mr->cast_shadows = smr->cast_shadows; }
        LxCollider *sc = lx_get_collider(s, e);
        if (sc && sc->shape == LX_COLLIDER_MESH) lx_add_collider(s, ne, LX_COLLIDER_MESH);
        clear_selection();
        ED.hierarchy_hash = 0;
        msg = "The faces are now their own object, \"Detached\"";
        break;
    }
    case T_EXTRUDE_EDGES: remember(LAST_EXTRUDE_EDGES, m); done = run_adjustable(m); break;
    case T_BEVEL_EDGES:
        done = lx_forge_set_bevel(m, F.edges.v, F.edges.n, g_bevel);
        if (!done) msg = "Nothing to bevel: an edge needs a face on both sides";
        break;
    case T_LOOP:
        remember(LAST_LOOP, m);
        done = run_adjustable(m);
        F.edges.n = 0;
        if (!done) msg = "No loop there: the faces either side of that edge need four sides";
        break;
    case T_SUBDIVIDE_EDGES: remember(LAST_SUBDIVIDE_EDGES, m); done = run_adjustable(m); F.edges.n = 0; break;
    case T_CONNECT_EDGES:
        done = lx_forge_connect_edges(m, F.edges.v, F.edges.n);
        F.edges.n = 0;
        if (!done) msg = "Nothing to connect: pick edges of the same face";
        break;
    case T_BRIDGE: done = lx_forge_bridge_edges(m, F.edges.v[0], F.edges.v[1]); F.edges.n = 0; break;
    case T_FILL_HOLE: done = lx_forge_fill_hole(m, F.edges.v, F.edges.n); F.edges.n = 0; break;
    case T_WELD:
        remember(LAST_WELD, m);
        done = run_adjustable(m);
        if (!done) msg = "No two picked points are that close: raise the weld distance";
        clear_selection();
        break;
    case T_COLLAPSE: done = lx_forge_collapse_points(m, F.pts.v, F.pts.n); clear_selection(); break;
    case T_CONNECT_POINTS:
        done = lx_forge_connect_points(m, F.pts.v, F.pts.n);
        if (!done) msg = "Nothing to connect: pick points of the same face that aren't already joined";
        break;
    case T_CENTER_PIVOT: {
        LxAabb b = lx_forge_bounds(m);
        LxVec3 pivot = lx_v3((b.min.x + b.max.x) * 0.5f, b.min.y, (b.min.z + b.max.z) * 0.5f);
        lx_forge_offset(m, lx_scale3(pivot, -1));
        /* the object moves the other way, so the mesh stays put */
        LxMat4 local = lx_mat4_trs(lx_v3(0, 0, 0), lx_entity_rotation(s, e), lx_entity_scale(s, e));
        lx_entity_set_position(s, e, lx_add3(lx_entity_position(s, e), lx_mat4_point(local, pivot)));
        done = 1;
        break;
    }
    case T_FREEZE: {
        lx_forge_transform(m, lx_mat4_trs(lx_v3(0, 0, 0), lx_entity_rotation(s, e), lx_entity_scale(s, e)));
        lx_entity_set_euler(s, e, lx_v3(0, 0, 0));
        lx_entity_set_scale(s, e, lx_v3(1, 1, 1));
        done = 1;
        break;
    }
    case T_MIRROR_X: lx_forge_mirror(m, LX_FORGE_X); done = 1; break;
    case T_MIRROR_Z: lx_forge_mirror(m, LX_FORGE_Z); done = 1; break;
    case T_SNAP_GRID: ed_forge_snap_selection(); return;
    case T_FLIP_ALL: {
        int *all = lx_alloc(sizeof(int) * (size_t)lx_maxi(m->face_count, 1));
        for (int f = 0; f < m->face_count; f++) all[f] = f;
        done = lx_forge_flip_faces(m, all, m->face_count);
        lx_free(all);
        break;
    }
    default: break;
    }
    if (L.op != LAST_NONE && !done) forget_last();
    if (t != T_EXTRUDE_FACES && t != T_EXTRUDE_EDGES && t != T_LOOP &&
        t != T_SUBDIVIDE_EDGES && t != T_WELD) forget_last();
    if (msg) ui_notify(ED.ui, "%s", msg);
    if (done) mesh_changed(true);
    else ED.inspector_dirty = true;
}

/* keys while a Forge Mesh is picked: true when Lux Forge used the key */
bool ed_forge_keys(void) {
    if (ED.play != ED_EDIT || !mesh() || ui_wants_keyboard(ED.ui) || ui_has_modal(ED.ui)) return false;
    if (lx_mouse_down(LX_MOUSE_RIGHT)) return false;   /* flying the camera */
    if (ed_build_picked()) return ed_build_keys();
    bool ctrl = lx_key_down(LX_KEY_CTRL);
    if (!ctrl)
        for (int k = 0; k < FM_COUNT; k++)
            if (lx_key_pressed((LxKey)(LX_KEY_1 + k))) { ed_forge_set_mode(k); return true; }
    if (g_mode == FM_OBJECT) return false;
    if (lx_key_pressed(LX_KEY_ESCAPE) && !ui_popup_open(ED.ui)) { ed_forge_set_mode(FM_OBJECT); return true; }
    if (ctrl && lx_key_pressed(LX_KEY_A)) {   /* pick everything */
        LxForgeMesh *m = mesh();
        clear_selection();
        if (g_mode == FM_FACE) for (int f = 0; f < m->face_count; f++) il_push(&F.faces, f);
        else if (g_mode == FM_VERTEX) for (int p = 0; p < m->point_count; p++) il_push(&F.pts, p);
        else {
            int n = lx_forge_edges(m, NULL, 0);
            F.edges.v = lx_realloc(F.edges.v, sizeof(LxForgeEdge) * (size_t)lx_maxi(n, 1));
            F.edges.cap = lx_maxi(n, 1);
            F.edges.n = lx_forge_edges(m, F.edges.v, n);
        }
        ED.inspector_dirty = true;
        return true;
    }
    if (lx_key_pressed(LX_KEY_DELETE) || lx_key_pressed(LX_KEY_BACKSPACE)) {
        /* never the whole object by accident while picking parts of it */
        if (g_mode == FM_FACE && F.faces.n) run_tool(T_DELETE_FACES);
        else if (g_mode != FM_FACE) ui_notify(ED.ui, "Delete removes faces: switch to Face mode (4), or Object mode (1) to delete the object");
        return true;
    }
    return false;
}

/* ================================================================ making them */
LxEntity ed_forge_create(LxForgeShape shape) {
    if (!ED.scene) return 0;
    LxVec3 at = ed_spawn_point();
    LxEntity e = lx_spawn_forge(ED.scene, shape, NULL, lx_v3(at.x, 0, at.z));
    ed_select(e);
    ed_mark_changed();
    ed_commit();
    ED.hierarchy_hash = 0;
    return e;
}

/* ================================================================ the inspector */
static void pline(UiCtx *ui, const float *pts, int n, float x, float y, float s, float th, uint32_t c) {
    for (int i = 0; i + 1 < n; i++) ui_draw_line(ui, x + pts[i * 2] * s, y + pts[i * 2 + 1] * s, x + pts[i * 2 + 2] * s, y + pts[i * 2 + 3] * s, th, c);
}
/* a small box drawn at an angle: points 0..3 the top, 4..7 the bottom */
static void boxpts(float out[16]) {
    static const float P[16] = {0.5f, 0.12f, 0.88f, 0.3f, 0.5f, 0.48f, 0.12f, 0.3f, 0.5f, 0.52f, 0.88f, 0.7f, 0.5f, 0.88f, 0.12f, 0.7f};
    memcpy(out, P, sizeof P);
}
static void box_glyph(UiCtx *ui, float x, float y, float s, float th, uint32_t c) {
    float b[16];
    boxpts(b);
    float top[10] = {b[0], b[1], b[2], b[3], b[4], b[5], b[6], b[7], b[0], b[1]};
    pline(ui, top, 5, x, y, s, th, c);
    float l[6] = {b[6], b[7], b[14], b[15], b[12], b[13]}, r[6] = {b[2], b[3], b[10], b[11], b[12], b[13]};
    pline(ui, l, 3, x, y, s, th, c);
    pline(ui, r, 3, x, y, s, th, c);
    float mid[4] = {b[4], b[5], b[12], b[13]};
    pline(ui, mid, 2, x, y, s, th, c);
}
static void glyph(UiCtx *ui, int g, float x, float y, float s, uint32_t c, uint32_t dim) {
    float th = lx_maxf(1.4f, s * 0.065f);
    float b[16];
    boxpts(b);
    switch (g) {
    case G_OBJECT: box_glyph(ui, x, y, s, th, c); break;
    case G_VERTEX:
        box_glyph(ui, x, y, s, th * 0.7f, dim);
        for (int i = 0; i < 8; i++) if (i != 6) ui_draw_rect(ui, x + b[i * 2] * s - th * 1.4f, y + b[i * 2 + 1] * s - th * 1.4f, th * 2.8f, th * 2.8f, c, 1);
        break;
    case G_EDGE: {
        box_glyph(ui, x, y, s, th * 0.7f, dim);
        float e[4] = {b[2], b[3], b[10], b[11]};
        pline(ui, e, 2, x, y, s, th * 2.2f, c);
        break;
    }
    case G_FACE:
        ui_draw_triangle(ui, x + b[0] * s, y + b[1] * s, x + b[2] * s, y + b[3] * s, x + b[4] * s, y + b[5] * s, ui_alpha(c, 0.55f));
        ui_draw_triangle(ui, x + b[0] * s, y + b[1] * s, x + b[4] * s, y + b[5] * s, x + b[6] * s, y + b[7] * s, ui_alpha(c, 0.55f));
        box_glyph(ui, x, y, s, th * 0.7f, dim);
        break;
    case G_EXTRUDE: {
        float box[10] = {0.3f, 0.82f, 0.3f, 0.42f, 0.7f, 0.42f, 0.7f, 0.82f, 0.3f, 0.82f};
        pline(ui, box, 5, x, y, s, th, dim);
        ui_draw_line(ui, x + 0.5f * s, y + 0.38f * s, x + 0.5f * s, y + 0.1f * s, th, c);
        ui_draw_triangle(ui, x + 0.38f * s, y + 0.2f * s, x + 0.62f * s, y + 0.2f * s, x + 0.5f * s, y + 0.05f * s, c);
        ui_draw_line(ui, x + 0.3f * s, y + 0.42f * s, x + 0.7f * s, y + 0.42f * s, th * 1.8f, c);
        break;
    }
    case G_BEVEL: {
        float p[12] = {0.15f, 0.85f, 0.15f, 0.4f, 0.4f, 0.15f, 0.85f, 0.15f, 0.85f, 0.85f, 0.15f, 0.85f};
        pline(ui, p, 6, x, y, s, th, dim);
        ui_draw_line(ui, x + 0.15f * s, y + 0.4f * s, x + 0.4f * s, y + 0.15f * s, th * 2, c);
        break;
    }
    case G_SUBDIVIDE: {
        float sq[10] = {0.15f, 0.15f, 0.85f, 0.15f, 0.85f, 0.85f, 0.15f, 0.85f, 0.15f, 0.15f};
        pline(ui, sq, 5, x, y, s, th, dim);
        ui_draw_line(ui, x + 0.5f * s, y + 0.15f * s, x + 0.5f * s, y + 0.85f * s, th, c);
        ui_draw_line(ui, x + 0.15f * s, y + 0.5f * s, x + 0.85f * s, y + 0.5f * s, th, c);
        break;
    }
    case G_DELETE: {
        float sq[10] = {0.2f, 0.2f, 0.8f, 0.2f, 0.8f, 0.8f, 0.2f, 0.8f, 0.2f, 0.2f};
        pline(ui, sq, 5, x, y, s, th, dim);
        ui_draw_line(ui, x + 0.32f * s, y + 0.32f * s, x + 0.68f * s, y + 0.68f * s, th * 1.5f, c);
        ui_draw_line(ui, x + 0.68f * s, y + 0.32f * s, x + 0.32f * s, y + 0.68f * s, th * 1.5f, c);
        break;
    }
    case G_DETACH: {
        float a[10] = {0.1f, 0.4f, 0.5f, 0.4f, 0.5f, 0.9f, 0.1f, 0.9f, 0.1f, 0.4f}, d[10] = {0.55f, 0.1f, 0.9f, 0.1f, 0.9f, 0.45f, 0.55f, 0.45f, 0.55f, 0.1f};
        pline(ui, a, 5, x, y, s, th, dim);
        pline(ui, d, 5, x, y, s, th, c);
        break;
    }
    case G_MERGE: {
        float sq[10] = {0.15f, 0.25f, 0.85f, 0.25f, 0.85f, 0.75f, 0.15f, 0.75f, 0.15f, 0.25f};
        pline(ui, sq, 5, x, y, s, th, c);
        for (int i = 0; i < 4; i++) ui_draw_line(ui, x + 0.5f * s, y + (0.28f + i * 0.13f) * s, x + 0.5f * s, y + (0.34f + i * 0.13f) * s, th, dim);
        break;
    }
    case G_TRIANGULATE: {
        float sq[10] = {0.15f, 0.15f, 0.85f, 0.15f, 0.85f, 0.85f, 0.15f, 0.85f, 0.15f, 0.15f};
        pline(ui, sq, 5, x, y, s, th, dim);
        ui_draw_line(ui, x + 0.15f * s, y + 0.85f * s, x + 0.85f * s, y + 0.15f * s, th, c);
        break;
    }
    case G_FLIP: {
        ui_draw_line(ui, x + 0.15f * s, y + 0.5f * s, x + 0.85f * s, y + 0.5f * s, th, dim);
        ui_draw_line(ui, x + 0.35f * s, y + 0.5f * s, x + 0.35f * s, y + 0.15f * s, th, c);
        ui_draw_triangle(ui, x + 0.25f * s, y + 0.25f * s, x + 0.45f * s, y + 0.25f * s, x + 0.35f * s, y + 0.1f * s, c);
        ui_draw_line(ui, x + 0.65f * s, y + 0.5f * s, x + 0.65f * s, y + 0.85f * s, th, c);
        ui_draw_triangle(ui, x + 0.55f * s, y + 0.75f * s, x + 0.75f * s, y + 0.75f * s, x + 0.65f * s, y + 0.9f * s, c);
        break;
    }
    case G_LOOP: {
        box_glyph(ui, x, y, s, th * 0.7f, dim);
        float l[8] = {b[6] + 0.0f, (b[7] + b[15]) * 0.5f, b[4], (b[5] + b[13]) * 0.5f, b[2], (b[3] + b[11]) * 0.5f, b[2], (b[3] + b[11]) * 0.5f};
        pline(ui, l, 3, x, y, s, th * 1.8f, c);
        break;
    }
    case G_CONNECT: {
        float sq[10] = {0.15f, 0.15f, 0.85f, 0.15f, 0.85f, 0.85f, 0.15f, 0.85f, 0.15f, 0.15f};
        pline(ui, sq, 5, x, y, s, th, dim);
        ui_draw_line(ui, x + 0.15f * s, y + 0.5f * s, x + 0.85f * s, y + 0.5f * s, th * 1.6f, c);
        ui_draw_circle(ui, x + 0.15f * s, y + 0.5f * s, th * 1.6f, c, 10);
        ui_draw_circle(ui, x + 0.85f * s, y + 0.5f * s, th * 1.6f, c, 10);
        break;
    }
    case G_BRIDGE: {
        ui_draw_line(ui, x + 0.15f * s, y + 0.2f * s, x + 0.15f * s, y + 0.8f * s, th * 1.6f, dim);
        ui_draw_line(ui, x + 0.85f * s, y + 0.2f * s, x + 0.85f * s, y + 0.8f * s, th * 1.6f, dim);
        ui_draw_triangle(ui, x + 0.2f * s, y + 0.2f * s, x + 0.8f * s, y + 0.2f * s, x + 0.8f * s, y + 0.8f * s, ui_alpha(c, 0.5f));
        ui_draw_triangle(ui, x + 0.2f * s, y + 0.2f * s, x + 0.8f * s, y + 0.8f * s, x + 0.2f * s, y + 0.8f * s, ui_alpha(c, 0.5f));
        break;
    }
    case G_FILL: {
        float ring_[12] = {0.5f, 0.12f, 0.88f, 0.4f, 0.75f, 0.85f, 0.25f, 0.85f, 0.12f, 0.4f, 0.5f, 0.12f};
        ui_draw_triangle(ui, x + 0.5f * s, y + 0.12f * s, x + 0.88f * s, y + 0.4f * s, x + 0.25f * s, y + 0.85f * s, ui_alpha(c, 0.5f));
        ui_draw_triangle(ui, x + 0.88f * s, y + 0.4f * s, x + 0.75f * s, y + 0.85f * s, x + 0.25f * s, y + 0.85f * s, ui_alpha(c, 0.5f));
        ui_draw_triangle(ui, x + 0.5f * s, y + 0.12f * s, x + 0.25f * s, y + 0.85f * s, x + 0.12f * s, y + 0.4f * s, ui_alpha(c, 0.5f));
        pline(ui, ring_, 6, x, y, s, th, c);
        break;
    }
    case G_WELD:
        ui_draw_circle(ui, x + 0.3f * s, y + 0.5f * s, th * 2, dim, 12);
        ui_draw_circle(ui, x + 0.7f * s, y + 0.5f * s, th * 2, dim, 12);
        ui_draw_line(ui, x + 0.38f * s, y + 0.5f * s, x + 0.47f * s, y + 0.5f * s, th, c);
        ui_draw_line(ui, x + 0.62f * s, y + 0.5f * s, x + 0.53f * s, y + 0.5f * s, th, c);
        ui_draw_circle(ui, x + 0.5f * s, y + 0.5f * s, th * 1.4f, c, 10);
        break;
    case G_COLLAPSE:
        for (int i = 0; i < 4; i++) {
            float a = (float)i * LX_PI * 0.5f + LX_PI * 0.25f;
            float ox = 0.5f + cosf(a) * 0.36f, oy = 0.5f + sinf(a) * 0.36f;
            ui_draw_circle(ui, x + ox * s, y + oy * s, th * 1.5f, dim, 10);
            ui_draw_line(ui, x + ox * s, y + oy * s, x + (0.5f + cosf(a) * 0.12f) * s, y + (0.5f + sinf(a) * 0.12f) * s, th, c);
        }
        ui_draw_circle(ui, x + 0.5f * s, y + 0.5f * s, th * 2, c, 12);
        break;
    case G_PIVOT:
        box_glyph(ui, x, y, s, th * 0.7f, dim);
        ui_draw_ring(ui, x + 0.5f * s, y + 0.88f * s, s * 0.09f, th, c, 14);
        break;
    case G_FREEZE:
        box_glyph(ui, x, y, s, th * 0.7f, dim);
        for (int i = 0; i < 3; i++) {
            float a = (float)i * LX_PI / 3;
            ui_draw_line(ui, x + (0.5f - cosf(a) * 0.2f) * s, y + (0.5f - sinf(a) * 0.2f) * s, x + (0.5f + cosf(a) * 0.2f) * s, y + (0.5f + sinf(a) * 0.2f) * s, th, c);
        }
        break;
    case G_GRID:
        for (int i = 0; i < 4; i++) {
            float o = 0.12f + i * 0.253f;
            ui_draw_line(ui, x + o * s, y + 0.1f * s, x + o * s, y + 0.9f * s, th * 0.7f, dim);
            ui_draw_line(ui, x + 0.1f * s, y + o * s, x + 0.9f * s, y + o * s, th * 0.7f, dim);
        }
        ui_draw_circle(ui, x + 0.373f * s, y + 0.626f * s, th * 2.2f, c, 12);
        ui_draw_line(ui, x + 0.6f * s, y + 0.4f * s, x + 0.42f * s, y + 0.58f * s, th, c);
        break;
    case G_MIRROR: {
        float l[8] = {0.42f, 0.2f, 0.12f, 0.5f, 0.42f, 0.8f, 0.42f, 0.2f}, r[8] = {0.58f, 0.2f, 0.88f, 0.5f, 0.58f, 0.8f, 0.58f, 0.2f};
        pline(ui, l, 4, x, y, s, th, dim);
        pline(ui, r, 4, x, y, s, th, c);
        for (int i = 0; i < 5; i++) ui_draw_line(ui, x + 0.5f * s, y + (0.1f + i * 0.17f) * s, x + 0.5f * s, y + (0.18f + i * 0.17f) * s, th * 0.8f, dim);
        break;
    }
    default: break;
    }
}

/* a picture tile: drawing on top, name below (path[0]: chosen, path[1]: what it is) */
static void tile_draw(UiNode *n, UiCtx *ui) {
    const UiTheme *th = ui_theme(ui);
    float sc = ui_scale(ui);
    bool on = n->path[0] != 0;
    uint32_t c = on ? th->accent : n->disabled ? th->text_disabled : th->text;
    if (on) ui_draw_border(ui, n->x, n->y, n->cw, n->ch, th->accent, 6 * sc, lx_maxf(1.5f, 1.5f * sc));
    float s = lx_minf(n->cw * 0.5f, n->ch - 22 * sc);
    glyph(ui, (int)n->tag, n->x + (n->cw - s) * 0.5f, n->y + 6 * sc, s, c, ui_alpha(c, n->disabled ? 0.3f : 0.45f));
    float tw = ui_text_width(ui, UI_FONT_SMALL, n->text);
    ui_draw_text(ui, UI_FONT_SMALL, n->x + (n->cw - tw) * 0.5f, n->y + n->ch - 17 * sc, n->text, c);
}
static UiNode *tile(UiNode *parent, const char *name, int glyph_id, bool chosen, float w, float h, void (*click)(UiNode *)) {
    const UiTheme *th = ui_theme(ED.ui);
    UiNode *b = ui_box(ED.ui, parent, UI_COL);
    lx_strcpy(b->text, sizeof b->text, name);
    b->tag = glyph_id;
    b->w = w;
    b->h = h;
    b->bg = chosen ? ui_alpha(th->accent, 0.16f) : th->field;
    b->bg_hover = chosen ? ui_alpha(th->accent, 0.22f) : th->field_hover;
    b->radius = 6;
    b->on_click = click;
    b->on_draw = tile_draw;
    b->path[0] = (char)chosen;
    return b;
}
static void small_hint(UiNode *parent, const char *text) {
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
    if (title) ui_label(ED.ui, c, title)->font = UI_FONT_BOLD;
    return c;
}
static UiNode *num_row(UiNode *parent, const char *label, float *v, float step, float minv, float maxv, void (*changed)(UiNode *)) {
    UiNode *row = ed_prop_row(parent, label);
    UiNode *n = ui_number(ED.ui, row, v, step);
    n->grow = 1;
    n->h = 22;
    n->minv = minv;
    n->maxv = maxv;
    n->on_change = changed;
    return n;
}
static UiNode *int_row(UiNode *parent, const char *label, int *v, int minv, int maxv, void (*changed)(UiNode *)) {
    UiNode *row = ed_prop_row(parent, label);
    UiNode *n = ui_int(ED.ui, row, v, minv, maxv);
    n->grow = 1;
    n->h = 22;
    n->on_change = changed;
    return n;
}

static void mode_click(UiNode *n) { ed_forge_set_mode((int)n->path[1]); }
static void tool_click(UiNode *n) { run_tool((Tool)n->path[1]); }

/* ---- the shape it was made as ---- */
static LxForgeShapeDesc g_shape_edit;   /* the inspector's copy of the shape settings */
static void remake_now(void) {
    LxForgeMesh *m = mesh();
    if (!m) return;
    lx_forge_make_shape(m, &g_shape_edit);
    clear_selection();
    forget_last();
    mesh_changed(true);
}
static void shape_changed(UiNode *n) {
    LX_UNUSED(n);
    LxForgeMesh *m = mesh();
    if (!m) return;
    if (m->modelled) { m->shape = g_shape_edit; ed_mark_changed(); return; }   /* kept for Remake */
    lx_forge_make_shape(m, &g_shape_edit);   /* not modelled yet: the shape follows the settings live */
    lx_forge_changed(ED.scene, ED.selected);
    ed_mark_changed();
}
static void shape_kind_changed(UiNode *n) {
    int kind = g_shape_edit.shape;
    LxVec3 size = g_shape_edit.size;
    lx_forge_shape_defaults(&g_shape_edit, (LxForgeShape)kind);
    if (kind != LX_FORGE_PLANE && size.y > 0) g_shape_edit.size = size;   /* keep the size it had */
    if (kind == LX_FORGE_BUILDING && !lx_get_collider(ED.scene, ED.selected)) lx_add_collider(ED.scene, ED.selected, LX_COLLIDER_MESH);
    shape_changed(n);
    ED.inspector_dirty = true;
}
static void remake_click(UiNode *n) {
    LX_UNUSED(n);
    LxForgeMesh *m = mesh();
    if (!m) return;
    if (!m->modelled) { remake_now(); return; }
    ed_confirm("Remake the Shape?", "This replaces your modelling with a fresh shape from these settings. Undo brings your work back.", "Remake", remake_now);
}
static void shape_card(UiNode *sec, LxForgeMesh *m) {
    g_shape_edit = m->shape;
    UiNode *c = card(sec, "Shape");
    static const char *names[LX_FORGE_SHAPE_COUNT];
    for (int i = 0; i < LX_FORGE_SHAPE_COUNT; i++) names[i] = lx_forge_shape_name((LxForgeShape)i);
    UiNode *row = ed_prop_row(c, "Made as");
    UiNode *dd = ui_dropdown(ED.ui, row, &g_shape_edit.shape, names, LX_FORGE_SHAPE_COUNT);
    dd->grow = 1;
    dd->h = 22;
    dd->on_change = shape_kind_changed;
    int k = g_shape_edit.shape;
    ed_vec3_row(c, k == LX_FORGE_PLANE ? "Size (y unused)" : "Size (m)", &g_shape_edit.size.x, 0.05f, shape_changed);
    bool round = k == LX_FORGE_PIPE || k == LX_FORGE_CYLINDER || k == LX_FORGE_CONE || k == LX_FORGE_SPHERE || k == LX_FORGE_TORUS || k == LX_FORGE_ARCH;
    if (round) int_row(c, "Sides", &g_shape_edit.segments, 3, 128, shape_changed);
    if (k == LX_FORGE_PLANE) int_row(c, "Cuts", &g_shape_edit.segments, 1, 64, shape_changed);
    if (k == LX_FORGE_STAIRS || k == LX_FORGE_CURVED_STAIRS) int_row(c, "Steps", &g_shape_edit.steps, 1, 200, shape_changed);
    if (k == LX_FORGE_SPHERE) int_row(c, "Rings", &g_shape_edit.steps, 2, 128, shape_changed);
    if (k == LX_FORGE_TORUS) int_row(c, "Tube sides", &g_shape_edit.steps, 3, 64, shape_changed);
    if (k == LX_FORGE_ARCH || k == LX_FORGE_PIPE || k == LX_FORGE_TORUS)
        num_row(c, k == LX_FORGE_TORUS ? "Tube width (m)" : "Thickness (m)", &g_shape_edit.thickness, 0.01f, 0.01f, 1000, shape_changed);
    if (k == LX_FORGE_ARCH || k == LX_FORGE_CURVED_STAIRS) num_row(c, "Turn (degrees)", &g_shape_edit.angle, 1, 1, k == LX_FORGE_ARCH ? 180 : 360, shape_changed);
    if (k == LX_FORGE_CURVED_STAIRS) num_row(c, "Inner radius (m)", &g_shape_edit.inner, 0.05f, 0, 1000, shape_changed);
    if (k == LX_FORGE_DOOR) {
        num_row(c, "Opening width (m)", &g_shape_edit.inner, 0.05f, 0.05f, 1000, shape_changed);
        num_row(c, "Opening height (m)", &g_shape_edit.inner_height, 0.05f, 0.05f, 1000, shape_changed);
    }
    if (k == LX_FORGE_STAIRS || k == LX_FORGE_CURVED_STAIRS) {
        UiNode *cb = ui_checkbox(ED.ui, c, "Solid underneath", &g_shape_edit.sides);
        cb->on_change = shape_changed;
    }
    if (m->modelled) {
        small_hint(c, "You've modelled this mesh, so changing these doesn't touch it. Remake Shape builds the shape afresh from them.");
        UiNode *b = ui_button(ED.ui, c, "Remake Shape", remake_click);
        b->icon = UI_ICON_REFRESH;
        b->h = 26;
    } else small_hint(c, "Change these and the shape follows. Once you model it (extrude, bevel...), they stay as they were.");
}

/* ---- materials per face ---- */
static void slot_apply(UiNode *n) {
    LxForgeMesh *m = mesh();
    if (!m || !F.faces.n) return;
    lx_forge_set_material(m, F.faces.v, F.faces.n, (int)n->tag);
    mesh_changed(true);
}
static void slot_add(UiNode *n) {
    LX_UNUSED(n);
    LxForgeMesh *m = mesh();
    if (!m || m->material_count >= LX_FORGE_MATERIALS) return;
    lx_strcpy(m->materials[m->material_count], LX_REF_MAX, "builtin:default");
    m->material_count++;
    ed_mark_changed();
    ed_commit();
    ED.inspector_dirty = true;
}
static void slot_changed(UiNode *n) { LX_UNUSED(n); ed_mark_changed(); }
static void materials_card(UiNode *sec, LxForgeMesh *m) {
    UiNode *c = card(sec, "Materials");
    LxMeshRenderer *mr = lx_get_mesh(ED.scene, ED.selected);
    int count[LX_FORGE_MATERIALS] = {0};
    for (int f = 0; f < m->face_count; f++) count[lx_clampi(m->faces[f].material, 0, LX_FORGE_MATERIALS - 1)]++;
    bool faces_mode = g_mode == FM_FACE;
    for (int k = 0; k < m->material_count; k++) {
        char label[32];
        snprintf(label, sizeof label, "Slot %d (%d)", k, count[k]);
        UiNode *row = ed_prop_row(c, label);
        UiNode *sl = ed_slot(row, k == 0 && mr ? mr->material : m->materials[k], LX_REF_MAX, "material");
        sl->grow = 1;
        sl->on_change = slot_changed;
        if (k == 0) lx_strcpy(sl->tooltip, sizeof sl->tooltip, "Slot 0 is the Mesh Renderer's material");
        UiNode *ap = ui_icon_button(ED.ui, row, UI_ICON_CHECK, "", slot_apply);
        ap->tag = k;
        ap->disabled = !faces_mode || !F.faces.n;
        lx_strcpy(ap->tooltip, sizeof ap->tooltip, !faces_mode ? "Use this material on faces: pick them in Face mode (4)"
                                                   : !F.faces.n ? "Pick faces to use this material on" : "Use this material on the picked faces");
    }
    UiNode *add = ui_button(ED.ui, c, "Add a Material Slot", slot_add);
    add->icon = UI_ICON_PLUS;
    add->h = 26;
    add->disabled = m->material_count >= LX_FORGE_MATERIALS;
    if (add->disabled) lx_strcpy(add->tooltip, sizeof add->tooltip, "A Forge Mesh has at most 8 material slots");
    small_hint(c, "The number by each slot is how many faces use it. Pick faces in Face mode, then click a slot's tick.");
}

/* ---- textures on the picked faces ---- */
static LxForgeFace g_uv;
static void uv_changed(UiNode *n) {
    LX_UNUSED(n);
    LxForgeMesh *m = mesh();
    if (!m || !F.faces.n) return;
    lx_forge_set_uv(m, F.faces.v, F.faces.n, g_uv.uv_scale, g_uv.uv_offset, g_uv.uv_rotation);
    lx_forge_set_smoothing(m, F.faces.v, F.faces.n, g_uv.smooth);
    lx_forge_changed(ED.scene, ED.selected);
    ed_mark_changed();
}
static void uv_card(UiNode *sec, LxForgeMesh *m) {
    if (g_mode != FM_FACE || !F.faces.n || F.faces.v[0] >= m->face_count) return;
    g_uv = m->faces[F.faces.v[0]];
    UiNode *c = card(sec, "Texture on the Picked Faces");
    UiNode *row = ed_prop_row(c, "Repeats a metre");
    for (int k = 0; k < 2; k++) {
        UiNode *n = ui_number(ED.ui, row, k ? &g_uv.uv_scale.y : &g_uv.uv_scale.x, 0.05f);
        n->grow = 1; n->h = 22; n->on_change = uv_changed;
    }
    row = ed_prop_row(c, "Offset");
    for (int k = 0; k < 2; k++) {
        UiNode *n = ui_number(ED.ui, row, k ? &g_uv.uv_offset.y : &g_uv.uv_offset.x, 0.05f);
        n->grow = 1; n->h = 22; n->on_change = uv_changed;
    }
    num_row(c, "Turn (degrees)", &g_uv.uv_rotation, 1, -360, 360, uv_changed);
    int_row(c, "Smoothing", &g_uv.smooth, 0, 32, uv_changed);
    small_hint(c, "Faces in the same smoothing group (not 0) look rounded where they meet; 0 keeps edges sharp.");
}

/* ---- bevels: still there to change, whenever they were made ---- */
static float g_bevel_edit;
/* the bevelled edges among what's picked (in Object mode, all of them) */
static void picked_bevels(const LxForgeMesh *m, EdgeList *out) {
    out->n = 0;
    EdgeList el = {0};
    if (g_mode == FM_FACE) bevel_face_edges(m, &el);
    else if (g_mode == FM_EDGE) el_copy(&el, &F.edges);
    else
        for (int i = 0; i < m->bevel_count; i++) {
            LxForgeEdge e = {m->bevels[i].a, m->bevels[i].b};
            if (g_mode == FM_OBJECT || (il_has(&F.pts, e.a) && il_has(&F.pts, e.b))) LX_VEC_PUSH(el.v, el.n, el.cap, e);
        }
    for (int i = 0; i < el.n; i++)
        if (lx_forge_get_bevel(m, el.v[i]) > 0) LX_VEC_PUSH(out->v, out->n, out->cap, el.v[i]);
    lx_free(el.v);
}
static void bevel_edited(UiNode *n) {
    LX_UNUSED(n);
    LxForgeMesh *m = mesh();
    if (!m) return;
    EdgeList el = {0};
    picked_bevels(m, &el);
    g_bevel_edit = lx_maxf(g_bevel_edit, 0.001f);
    if (lx_forge_set_bevel(m, el.v, el.n, g_bevel_edit)) {
        g_bevel = g_bevel_edit;   /* and the next one starts from it */
        lx_forge_changed(ED.scene, ED.selected);
        ed_mark_changed();
    }
    lx_free(el.v);
}
static void bevel_remove(UiNode *n) {
    LX_UNUSED(n);
    LxForgeMesh *m = mesh();
    if (!m) return;
    EdgeList el = {0};
    picked_bevels(m, &el);
    forget_last();
    if (lx_forge_set_bevel(m, el.v, el.n, 0)) mesh_changed(true);
    lx_free(el.v);
}
static void bevel_apply(UiNode *n) {
    LX_UNUSED(n);
    LxForgeMesh *m = mesh();
    if (!m || !m->bevel_count) return;
    lx_forge_apply_bevels(m);
    clear_selection();   /* points were renumbered */
    forget_last();
    mesh_changed(true);
}
static void bevel_card(UiNode *sec, const LxForgeMesh *m) {
    EdgeList el = {0};
    picked_bevels(m, &el);
    int n = el.n;
    g_bevel_edit = n ? lx_forge_get_bevel(m, el.v[0]) : g_bevel;
    lx_free(el.v);
    const char *why = !m->bevel_count ? "Nothing is bevelled yet: use Bevel in Edge or Face mode" : !n ? "None of what's picked is bevelled" : NULL;
    char title[64];
    if (g_mode == FM_OBJECT || !m->bevel_count) snprintf(title, sizeof title, "Bevels  ·  %d", m->bevel_count);
    else snprintf(title, sizeof title, "Bevels  ·  %d of %d picked", n, m->bevel_count);
    UiNode *c = card(sec, title);
    UiNode *w = num_row(c, g_mode == FM_OBJECT ? "Width of all (m)" : "Width (m)", &g_bevel_edit, 0.01f, 0.001f, 100, bevel_edited);
    w->disabled = why != NULL;
    if (why) lx_strcpy(w->tooltip, sizeof w->tooltip, why);
    UiNode *row = ui_box(ED.ui, c, UI_ROW);
    row->gap = 6;
    UiNode *b = ui_button(ED.ui, row, g_mode == FM_OBJECT ? "Remove All" : "Remove", bevel_remove);
    b->grow = 1;
    b->h = 26;
    b->disabled = why != NULL;
    lx_strcpy(b->tooltip, sizeof b->tooltip, why ? why : "Takes the bevel off, leaving the sharp edge as it was");
    b = ui_button(ED.ui, row, "Apply All", bevel_apply);
    b->grow = 1;
    b->h = 26;
    b->disabled = !m->bevel_count;
    lx_strcpy(b->tooltip, sizeof b->tooltip, !m->bevel_count ? why : "Turns every bevel into faces you can pick and model. Their width can't be changed after that.");
    small_hint(c, "Bevels stay editable, and join up where they meet. One that's too wide for its face stops where there's no more room.");
}

/* ---- the last tool, still adjustable ---- */
static void last_card(UiNode *sec) {
    if (L.op == LAST_NONE || L.e != ED.selected) return;
    static const char *titles[] = {"", "Extrude Faces", "Extrude Edges", "Subdivide Edges", "Weld", "Edge Loop"};
    char title[64];
    snprintf(title, sizeof title, "%s  ·  adjust", titles[L.op]);
    UiNode *c = card(sec, title);
    switch (L.op) {
    case LAST_EXTRUDE_FACES:
        num_row(c, "Distance (m)", &g_extrude, 0.05f, -1000, 1000, adjust_changed);
        { UiNode *cb = ui_checkbox(ED.ui, c, "Each face on its own", &g_each_alone); cb->on_change = adjust_changed; }
        break;
    case LAST_EXTRUDE_EDGES: num_row(c, "Distance (m)", &g_extrude, 0.05f, -1000, 1000, adjust_changed); break;
    case LAST_SUBDIVIDE_EDGES: int_row(c, "Points added", &g_cuts, 1, 64, adjust_changed); break;
    case LAST_WELD: num_row(c, "Weld within (m)", &g_weld, 0.001f, 0.0001f, 100, adjust_changed); break;
    case LAST_LOOP: { UiNode *s = ed_prop_row(c, "Along the edge"); UiNode *sl = ui_slider(ED.ui, s, &g_loop_at, 0.02f, 0.98f); sl->grow = 1; sl->h = 22; sl->on_change = adjust_changed; break; }
    default: break;
    }
    small_hint(c, "Change this and the tool runs again from how the mesh was.");
}

void ed_forge_section(UiNode *sec, LxEntity e) {
    UiCtx *ui = ED.ui;
    const UiTheme *th = ui_theme(ui);
    LxForgeMesh *m = forge_of(e);
    if (!m) return;
    if (ed_build_picked()) { ed_build_section(sec, e); return; }
    sec->gap = lx_maxf(sec->gap, 8);
    /* the mode bar */
    UiNode *bar = ui_box(ui, sec, UI_ROW);
    bar->gap = 4;
    bar->bg = th->field;
    bar->radius = 8;
    ui_pad(bar, 4, 4, 4, 4);
    static const int mode_glyph[FM_COUNT] = {G_OBJECT, G_VERTEX, G_EDGE, G_FACE};
    for (int k = 0; k < FM_COUNT; k++) {
        char label[24];
        snprintf(label, sizeof label, "%s  %d", k_mode_names[k], k + 1);
        UiNode *b = tile(bar, label, mode_glyph[k], g_mode == k, 0, 54, mode_click);
        b->grow = 1;
        b->bg = g_mode == k ? th->panel : 0;
        b->bg_hover = th->field_hover;
        b->path[1] = (char)k;
        static const char *tips[FM_COUNT] = {"Move, turn and scale the whole object (1)", "Pick and move points (2)", "Pick and move edges (3)",
                                             "Pick and move faces (4)"};
        lx_strcpy(b->tooltip, sizeof b->tooltip, tips[k]);
    }
    /* what's there and what's picked */
    LxForgeMesh cut;
    memset(&cut, 0, sizeof cut);
    lx_forge_bevelled(m, &cut);
    int triangles = lx_forge_triangle_count(&cut);
    lx_forge_free_data(&cut);
    UiNode *info = ui_label(ui, sec, "");
    if (g_mode == FM_OBJECT) ui_set_text(info, "%d faces  ·  %d points  ·  %d triangles", m->face_count, m->point_count, triangles);
    else ui_set_text(info, "%d %s picked  ·  %d faces, %d points in all", selection_count(),
                     g_mode == FM_VERTEX ? (F.pts.n == 1 ? "point" : "points") : g_mode == FM_EDGE ? (F.edges.n == 1 ? "edge" : "edges") : (F.faces.n == 1 ? "face" : "faces"),
                     m->face_count, m->point_count);
    info->font = UI_FONT_SMALL;
    info->fg = th->text_dim;
    /* the tools for the mode */
    UiNode *grid = ui_box(ui, sec, UI_ROW);
    grid->wrap = true;
    grid->gap = 6;
    for (int t = 0; t < T_COUNT; t++) {
        if (!tool_in_mode(t)) continue;
        const char *why = tool_blocked(m, (Tool)t);
        UiNode *b = tile(grid, k_tools[t].name, k_tools[t].glyph, false, 72, 62, tool_click);
        b->path[1] = (char)t;
        b->disabled = why != NULL;   /* safeguard: still there, faded, and saying why */
        if (why) snprintf(b->tooltip, sizeof b->tooltip, "%s - %s", k_tools[t].help, why);
        else lx_strcpy(b->tooltip, sizeof b->tooltip, k_tools[t].help);
    }
    /* right after a tool: its setting, to adjust; otherwise the settings the tools will use */
    if (L.op != LAST_NONE && L.e == ED.selected) last_card(sec);
    else if (g_mode == FM_FACE || g_mode == FM_EDGE) {
        UiNode *c = card(sec, "Tool Settings");
        num_row(c, "Extrude (m)", &g_extrude, 0.05f, -1000, 1000, NULL);
        num_row(c, "Bevel (m)", &g_bevel, 0.01f, 0.001f, 100, NULL);
        if (g_mode == FM_FACE) ui_checkbox(ui, c, "Extrude each face on its own", &g_each_alone);
        else int_row(c, "Points to add", &g_cuts, 1, 64, NULL);
    } else if (g_mode == FM_VERTEX) {
        UiNode *c = card(sec, "Tool Settings");
        num_row(c, "Weld within (m)", &g_weld, 0.001f, 0.0001f, 100, NULL);
    }
    bevel_card(sec, m);
    uv_card(sec, m);
    if (g_mode == FM_OBJECT) shape_card(sec, m);
    materials_card(sec, m);
    if (g_mode == FM_OBJECT)
        small_hint(sec, "Press 2, 3 or 4 (or pick a mode above) to work on its points, edges or faces in the Scene view.");
    else
        small_hint(sec, "Click to pick, Shift-click to add, Ctrl-click to take away, drag a box to pick many, Ctrl+A for all. "
                        "Drag the arrows to move (W), rings to turn (E), boxes to scale (R). Shift-drag the arrows to extrude. "
                        "Esc goes back to Object mode.");
}

/* ---- the shapes, for the Create menu ---- */
/* the tile is a menu entry: the toolkit closes the picker (freeing the tile) once this returns */
static void shape_pick(UiNode *n) { ed_forge_create((LxForgeShape)n->tag); }
static void ellipse(UiCtx *ui, float cx, float cy, float rx, float ry, float th, uint32_t c, float a0, float a1) {
    float px = cx + cosf(a0) * rx, py = cy + sinf(a0) * ry;
    for (int i = 1; i <= 20; i++) {
        float a = a0 + (a1 - a0) * (float)i / 20, qx = cx + cosf(a) * rx, qy = cy + sinf(a) * ry;
        ui_draw_line(ui, px, py, qx, qy, th, c);
        px = qx; py = qy;
    }
}
static void shape_tile_draw(UiNode *n, UiCtx *ui) {
    const UiTheme *th = ui_theme(ui);
    float sc = ui_scale(ui), s = lx_minf(n->cw * 0.55f, n->ch - 24 * sc), x = n->x + (n->cw - s) * 0.5f, y = n->y + 6 * sc;
    uint32_t c = n->hover ? th->accent : th->text, dim = ui_alpha(c, 0.5f);
    float th_ = lx_maxf(1.4f, s * 0.06f);
    switch ((int)n->tag) {   /* a small drawing of each shape */
    case LX_FORGE_PLANE: { float p[10] = {0.05f, 0.65f, 0.45f, 0.4f, 0.95f, 0.45f, 0.55f, 0.75f, 0.05f, 0.65f}; pline(ui, p, 5, x, y, s, th_, c); break; }
    case LX_FORGE_STAIRS: { float p[14] = {0.1f, 0.9f, 0.1f, 0.7f, 0.35f, 0.7f, 0.35f, 0.45f, 0.6f, 0.45f, 0.6f, 0.2f, 0.9f, 0.2f}; pline(ui, p, 7, x, y, s, th_, c);
        ui_draw_line(ui, x + 0.9f * s, y + 0.2f * s, x + 0.9f * s, y + 0.9f * s, th_, c); ui_draw_line(ui, x + 0.1f * s, y + 0.9f * s, x + 0.9f * s, y + 0.9f * s, th_, c); break; }
    case LX_FORGE_CURVED_STAIRS: for (int i = 0; i < 5; i++) { float a0 = LX_PI * (0.9f - i * 0.17f); ui_draw_line(ui, x + (0.5f + cosf(a0) * 0.15f) * s, y + (0.75f - sinf(a0) * 0.15f - i * 0.1f) * s, x + (0.5f + cosf(a0) * 0.42f) * s, y + (0.75f - sinf(a0) * 0.42f - i * 0.1f + 0.1f) * s, th_, c); } break;
    case LX_FORGE_ARCH: { float p[26]; int k = 0; for (int i = 0; i <= 6; i++) { float a = LX_PI * (float)i / 6; p[k++] = 0.5f + cosf(a) * 0.42f; p[k++] = 0.85f - sinf(a) * 0.7f; } pline(ui, p, 7, x, y, s, th_, c);
        k = 0; for (int i = 0; i <= 6; i++) { float a = LX_PI * (float)i / 6; p[k++] = 0.5f + cosf(a) * 0.22f; p[k++] = 0.85f - sinf(a) * 0.48f; } pline(ui, p, 7, x, y, s, th_, dim); break; }
    case LX_FORGE_DOOR: { float p[18] = {0.1f, 0.9f, 0.1f, 0.1f, 0.9f, 0.1f, 0.9f, 0.9f, 0.65f, 0.9f, 0.65f, 0.35f, 0.35f, 0.35f, 0.35f, 0.9f, 0.1f, 0.9f}; pline(ui, p, 9, x, y, s, th_, c); break; }
    case LX_FORGE_PIPE: ui_draw_ring(ui, x + 0.5f * s, y + 0.5f * s, 0.42f * s, th_, c, 24); ui_draw_ring(ui, x + 0.5f * s, y + 0.5f * s, 0.24f * s, th_, dim, 20); break;
    case LX_FORGE_CYLINDER:
        ellipse(ui, x + 0.5f * s, y + 0.2f * s, 0.3f * s, 0.1f * s, th_, c, 0, 2 * LX_PI);
        ellipse(ui, x + 0.5f * s, y + 0.8f * s, 0.3f * s, 0.1f * s, th_, c, 0, LX_PI);
        ui_draw_line(ui, x + 0.2f * s, y + 0.2f * s, x + 0.2f * s, y + 0.8f * s, th_, c);
        ui_draw_line(ui, x + 0.8f * s, y + 0.2f * s, x + 0.8f * s, y + 0.8f * s, th_, c);
        break;
    case LX_FORGE_CONE:
        ellipse(ui, x + 0.5f * s, y + 0.8f * s, 0.34f * s, 0.11f * s, th_, c, 0, 2 * LX_PI);
        ui_draw_line(ui, x + 0.5f * s, y + 0.1f * s, x + 0.16f * s, y + 0.8f * s, th_, c);
        ui_draw_line(ui, x + 0.5f * s, y + 0.1f * s, x + 0.84f * s, y + 0.8f * s, th_, c);
        break;
    case LX_FORGE_PRISM: {   /* a wedge, seen at an angle */
        float f[8] = {0.08f, 0.85f, 0.32f, 0.25f, 0.56f, 0.85f, 0.08f, 0.85f}, b[6] = {0.32f, 0.25f, 0.76f, 0.12f, 0.92f, 0.65f};
        pline(ui, f, 4, x, y, s, th_, c);
        pline(ui, b, 3, x, y, s, th_, c);
        ui_draw_line(ui, x + 0.56f * s, y + 0.85f * s, x + 0.92f * s, y + 0.65f * s, th_, c);
        break;
    }
    case LX_FORGE_SPHERE:
        ui_draw_ring(ui, x + 0.5f * s, y + 0.5f * s, 0.4f * s, th_, c, 24);
        ellipse(ui, x + 0.5f * s, y + 0.5f * s, 0.4f * s, 0.12f * s, th_ * 0.7f, dim, 0, LX_PI);
        break;
    case LX_FORGE_TORUS:
        ellipse(ui, x + 0.5f * s, y + 0.5f * s, 0.44f * s, 0.26f * s, th_, c, 0, 2 * LX_PI);
        ellipse(ui, x + 0.5f * s, y + 0.47f * s, 0.18f * s, 0.08f * s, th_, c, 0, 2 * LX_PI);
        break;
    case LX_FORGE_BUILDING: {
        float p[12] = {0.12f, 0.9f, 0.12f, 0.42f, 0.5f, 0.12f, 0.88f, 0.42f, 0.88f, 0.9f, 0.12f, 0.9f}, d[8] = {0.42f, 0.9f, 0.42f, 0.6f, 0.6f, 0.6f, 0.6f, 0.9f};
        pline(ui, p, 6, x, y, s, th_, c);
        pline(ui, d, 4, x, y, s, th_, c);
        break;
    }
    default: box_glyph(ui, x, y, s, th_, c); break;
    }
    const char *name = lx_forge_shape_name((LxForgeShape)n->tag);
    float tw = ui_text_width(ui, UI_FONT_SMALL, name);
    ui_draw_text(ui, UI_FONT_SMALL, n->x + (n->cw - tw) * 0.5f, n->y + n->ch - 17 * sc, name, c);
}
void ed_forge_shape_picker(float x, float y) {
    UiNode *p = ui_popup(ED.ui, x, y, 340);
    UiNode *title = ui_label(ED.ui, p, "Lux Forge: New Shape");
    title->font = UI_FONT_BOLD;
    ui_pad(title, 8, 4, 8, 2);
    UiNode *grid = ui_box(ED.ui, p, UI_ROW);
    grid->wrap = true;
    grid->gap = 6;
    grid->w = 4 * 74 + 3 * 6 + 12;   /* four across */
    ui_pad(grid, 6, 4, 6, 6);
    const UiTheme *th = ui_theme(ED.ui);
    for (int k = 0; k < LX_FORGE_SHAPE_COUNT; k++) {
        UiNode *b = ui_box(ED.ui, grid, UI_COL);
        b->w = 74;
        b->h = 72;
        b->tag = k;
        b->radius = 6;
        b->bg = k == LX_FORGE_CUBE ? ui_alpha(th->accent, 0.16f) : th->field;
        b->bg_hover = th->field_hover;
        b->on_click = shape_pick;
        b->on_draw = shape_tile_draw;
        b->menu_item = true;
        lx_strcpy(b->tooltip, sizeof b->tooltip, k == LX_FORGE_CUBE ? "The Forge Cube: the place most models start" : k == LX_FORGE_BUILDING ? "Walls, doorways, windows, storeys and a roof, all still editable" : "Made where you're looking, standing on the ground");
    }
    UiNode *hint = ui_label(ED.ui, p, "Shapes stand on the ground where they're made. Pick one, then model it in the Lux Forge section of the Inspector.");
    hint->font = UI_FONT_SMALL;
    hint->fg = ui_theme(ED.ui)->text_dim;
    hint->wrap = true;
    hint->w = grid->w;
    ui_pad(hint, 8, 0, 8, 6);
}

/* smoke tests */
int ed_forge_selection_count(void) { return selection_count(); }
void ed_forge_test_pick_face_facing(LxVec3 normal) {
    LxForgeMesh *m = mesh();
    if (!m) return;
    clear_selection();
    LxMat4 w = world_of();
    for (int f = 0; f < m->face_count; f++) {
        LxVec3 n = lx_norm3(lx_mat4_dir(w, lx_forge_face_normal(m, f)));
        if (lx_dot3(n, normal) > 0.99f) il_push(&F.faces, f);
    }
    ED.inspector_dirty = true;
}
bool ed_forge_test_tool(const char *name) {
    LxForgeMesh *m = mesh();
    if (!m) return false;
    for (int t = 0; t < T_COUNT; t++)
        if (tool_in_mode(t) && !strcmp(k_tools[t].name, name)) {
            if (tool_blocked(m, (Tool)t)) return false;
            run_tool((Tool)t);
            return true;
        }
    return false;
}
void ed_forge_test_pick_edge_along(LxVec3 dir) {
    LxForgeMesh *m = mesh();
    if (!m) return;
    clear_selection();
    for (int f = 0; f < m->face_count; f++)
        for (int i = 0; i < m->faces[f].count; i++) {
            LxForgeEdge e = {FC(m, f)[i], FC(m, f)[(i + 1) % m->faces[f].count]};
            LxVec3 d = lx_norm3(lx_sub3(m->points[e.b], m->points[e.a]));
            if (fabsf(lx_dot3(d, dir)) > 0.99f) { el_push(&F.edges, e); ED.inspector_dirty = true; return; }
        }
}
void ed_forge_test_adjust(float distance) {
    g_extrude = distance;
    adjust_changed(NULL);
}
int ed_forge_test_bevel(int what, float width) {   /* 0: change the width, 1: Remove, 2: Apply All; returns how many there are after */
    LxForgeMesh *m = mesh();
    if (!m) return -1;
    g_bevel_edit = width;
    if (what == 0) { bevel_edited(NULL); ed_commit(); }
    else if (what == 1) bevel_remove(NULL);
    else bevel_apply(NULL);
    return m->bevel_count;
}
/* screenshots: a cube with its top bevelled (1), then two upright edges as well (2), then every edge (3) */
void ed_forge_demo(int stage) {   /* 0: a plain one */
    LxEntity e = lx_spawn_forge(ED.scene, LX_FORGE_CUBE, "Forge Cube", lx_v3(0, 0, 0));
    lx_entity_set_scale(ED.scene, e, lx_v3(2, 2, 2));
    ed_select(e);
    F.e = e;
    ed_forge_set_mode(stage <= 1 ? FM_FACE : FM_EDGE);
    if (!stage) { ed_focus_selected(); return; }
    LxForgeMesh *m = mesh();
    int up = 0;
    for (int f = 0; f < m->face_count; f++) if (lx_forge_face_normal(m, f).y > 0.9f) il_push(&F.faces, f);
    EdgeList el = {0};
    bevel_face_edges(m, &el);
    lx_forge_set_bevel(m, el.v, el.n, 0.12f);
    if (stage > 1) il_clear(&F.faces);
    LxForgeEdge all[12];
    int n = lx_forge_edges(m, all, 12);
    for (int i = 0; i < n && stage > 1; i++)
        if (stage == 3 || (fabsf(m->points[all[i].a].y - m->points[all[i].b].y) > 0.5f && up++ < 3)) { lx_forge_set_bevel(m, &all[i], 1, 0.12f); el_push(&F.edges, all[i]); }
    lx_free(el.v);
    mesh_changed(true);
    ed_focus_selected();
}
