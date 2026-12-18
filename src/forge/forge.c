/* Lux Forge: a Forge Mesh's points and faces, and the modelling operations on them.
 *
 * The mesh is an indexed polygon mesh: points shared between faces, each face a loop of point indices wound
 * counter-clockwise seen from outside. Edges aren't stored: an edge is two points next to each other in a face,
 * and the faces on either side of it are found by looking (each operation builds the lookup it needs once).
 * Operations only ever add points, and remove them only when deleting leaves some unused (renumbering those
 * left), so the indices of points and faces a selection holds stay good across them. */
#include "forge_internal.h"

/* ================================================================ storage */
LxForgeFace lx_forge_face_default(void) {
    LxForgeFace f;
    memset(&f, 0, sizeof f);
    f.uv_scale = lx_v2(1, 1);
    return f;
}

void lx_forge_clear(LxForgeMesh *m) {
    m->point_count = m->corner_count = m->face_count = 0;
}

int lx_forge_add_point(LxForgeMesh *m, LxVec3 p) {
    LX_VEC_PUSH(m->points, m->point_count, m->point_cap, p);
    return m->point_count - 1;
}

/* `points` may point into m->corners, which the pushes can move: copied first */
static int push_corners(LxForgeMesh *m, const int *points, int count) {
    int tmp_small[64], *tmp = count <= 64 ? tmp_small : lx_alloc(sizeof(int) * (size_t)count);
    memcpy(tmp, points, sizeof(int) * (size_t)count);
    int first = m->corner_count;
    for (int i = 0; i < count; i++) LX_VEC_PUSH(m->corners, m->corner_count, m->corner_cap, tmp[i]);
    if (tmp != tmp_small) lx_free(tmp);
    return first;
}

static int add_face_like(LxForgeMesh *m, const int *points, int count, const LxForgeFace *like) {
    if (count < 3) return -1;
    LxForgeFace f = like ? *like : lx_forge_face_default();
    f.first = push_corners(m, points, count);
    f.count = count;
    LX_VEC_PUSH(m->faces, m->face_count, m->face_cap, f);
    return m->face_count - 1;
}

int lx_forge_add_face(LxForgeMesh *m, const int *points, int count, int material) {
    for (int i = 0; i < count; i++)
        if (points[i] < 0 || points[i] >= m->point_count) return -1;
    LxForgeFace like = lx_forge_face_default();
    like.material = lx_clampi(material, 0, LX_FORGE_MATERIALS - 1);
    if (like.material >= m->material_count) m->material_count = like.material + 1;
    return add_face_like(m, points, count, &like);
}

/* a face takes new points (its old corners are left behind until the corners are tidied) */
static void face_set(LxForgeMesh *m, int f, const int *points, int count) {
    if (count == m->faces[f].count) {   /* same size: in place (points may be its own corners) */
        int *c = FC(m, f);
        if (points != c) memmove(c, points, sizeof(int) * (size_t)count);
        return;
    }
    m->faces[f].first = push_corners(m, points, count);
    m->faces[f].count = count;
}

/* the corners array again in face order, without the ones faces have left behind */
static void tidy_corners(LxForgeMesh *m) {
    int n = 0;
    for (int f = 0; f < m->face_count; f++) n += m->faces[f].count;
    if (n == m->corner_count) {
        bool in_order = true;
        for (int f = 0, at = 0; f < m->face_count && in_order; at += m->faces[f].count, f++) in_order = m->faces[f].first == at;
        if (in_order) return;
    }
    int *c = lx_alloc(sizeof(int) * (size_t)(n > 0 ? n : 1));
    int at = 0;
    for (int f = 0; f < m->face_count; f++) {
        memcpy(c + at, FC(m, f), sizeof(int) * (size_t)m->faces[f].count);
        m->faces[f].first = at;
        at += m->faces[f].count;
    }
    lx_free(m->corners);
    m->corners = c;
    m->corner_count = m->corner_cap = n;
    if (!m->corner_cap) { lx_free(m->corners); m->corners = NULL; }
}

/* drops the faces marked in `kill` (renumbering those left) */
static int remove_faces(LxForgeMesh *m, const bool *kill) {
    int n = 0, gone = 0;
    for (int f = 0; f < m->face_count; f++) {
        if (kill[f]) { gone++; continue; }
        m->faces[n++] = m->faces[f];
    }
    m->face_count = n;
    tidy_corners(m);
    return gone;
}

/* drops points no face uses, renumbering those left */
static void remove_unused_points(LxForgeMesh *m) {
    int *map = lx_alloc(sizeof(int) * (size_t)(m->point_count + 1));
    for (int i = 0; i < m->point_count; i++) map[i] = -1;
    for (int i = 0; i < m->corner_count; i++) map[m->corners[i]] = 0;
    int n = 0;
    for (int i = 0; i < m->point_count; i++) {
        if (map[i] < 0) continue;
        map[i] = n;
        m->points[n++] = m->points[i];
    }
    if (n != m->point_count)
        for (int i = 0; i < m->corner_count; i++) m->corners[i] = map[m->corners[i]];
    m->point_count = n;
    lx_free(map);
}

/* corners repeated next to each other go; faces left with under three points are removed */
static int clean_faces(LxForgeMesh *m) {
    bool *kill = lx_calloc((size_t)m->face_count + 1, 1);
    int killed = 0;
    for (int f = 0; f < m->face_count; f++) {
        int *c = FC(m, f), n = m->faces[f].count, k = 0;
        for (int i = 0; i < n; i++)
            if (!k || c[k - 1] != c[i]) c[k++] = c[i];
        while (k > 1 && c[k - 1] == c[0]) k--;
        m->faces[f].count = k;
        if (k < 3) { kill[f] = true; killed++; }
    }
    remove_faces(m, kill);
    lx_free(kill);
    return killed;
}

void lx_forge_copy(LxForgeMesh *dst, const LxForgeMesh *src) {
    uint32_t uid = dst->uid;
    lx_free(dst->points);
    lx_free(dst->corners);
    lx_free(dst->faces);
    *dst = *src;
    dst->uid = uid;
    dst->points = src->point_count ? lx_alloc(sizeof(LxVec3) * (size_t)src->point_count) : NULL;
    dst->corners = src->corner_count ? lx_alloc(sizeof(int) * (size_t)src->corner_count) : NULL;
    dst->faces = src->face_count ? lx_alloc(sizeof(LxForgeFace) * (size_t)src->face_count) : NULL;
    if (src->point_count) memcpy(dst->points, src->points, sizeof(LxVec3) * (size_t)src->point_count);
    if (src->corner_count) memcpy(dst->corners, src->corners, sizeof(int) * (size_t)src->corner_count);
    if (src->face_count) memcpy(dst->faces, src->faces, sizeof(LxForgeFace) * (size_t)src->face_count);
    dst->point_cap = src->point_count;
    dst->corner_cap = src->corner_count;
    dst->face_cap = src->face_count;
}

/* ================================================================ geometry */
LxVec3 lx_forge_poly_normal(const LxForgeMesh *m, const int *c, int n) {
    LxVec3 r = lx_v3(0, 0, 0);
    for (int i = 0; i < n; i++) {   /* Newell's method: right for bent and concave polygons too */
        LxVec3 p = m->points[c[i]], q = m->points[c[(i + 1) % n]];
        r.x += (p.y - q.y) * (p.z + q.z);
        r.y += (p.z - q.z) * (p.x + q.x);
        r.z += (p.x - q.x) * (p.y + q.y);
    }
    return r;
}

LxVec3 lx_forge_face_normal(const LxForgeMesh *m, int f) {
    if (f < 0 || f >= m->face_count) return lx_v3(0, 1, 0);
    LxVec3 n = lx_forge_poly_normal(m, FC(m, f), m->faces[f].count);
    float l = lx_len3(n);
    return l > 1e-12f ? lx_scale3(n, 1.0f / l) : lx_v3(0, 1, 0);
}

LxVec3 lx_forge_face_center(const LxForgeMesh *m, int f) {
    LxVec3 c = lx_v3(0, 0, 0);
    if (f < 0 || f >= m->face_count || !m->faces[f].count) return c;
    const int *k = FC(m, f);
    for (int i = 0; i < m->faces[f].count; i++) c = lx_add3(c, m->points[k[i]]);
    return lx_scale3(c, 1.0f / (float)m->faces[f].count);
}

LxAabb lx_forge_bounds(const LxForgeMesh *m) {
    LxAabb b = lx_aabb_empty();
    for (int i = 0; i < m->corner_count; i++) lx_aabb_grow(&b, m->points[m->corners[i]]);
    if (!m->corner_count) b.min = b.max = lx_v3(0, 0, 0);
    return b;
}

static float cross2(LxVec2 o, LxVec2 a, LxVec2 b) { return (a.x - o.x) * (b.y - o.y) - (a.y - o.y) * (b.x - o.x); }

/* ear clipping in the plane the face mostly lies in */
int lx_forge_triangulate(const LxForgeMesh *m, int f, int *out) {
    int n = m->faces[f].count;
    if (n < 3) return 0;
    const int *c = FC(m, f);
    if (n == 3) { out[0] = 0; out[1] = 1; out[2] = 2; return 1; }
    LxVec3 nrm = lx_forge_poly_normal(m, c, n);
    float ax = fabsf(nrm.x), ay = fabsf(nrm.y), az = fabsf(nrm.z);
    int drop = ax >= ay && ax >= az ? 0 : ay >= az ? 1 : 2;
    float sign = (drop == 0 ? nrm.x : drop == 1 ? nrm.y : nrm.z) < 0 ? -1.0f : 1.0f;
    LxVec2 sm[64], *p = n <= 64 ? sm : lx_alloc(sizeof(LxVec2) * (size_t)n);
    int si[64], *idx = n <= 64 ? si : lx_alloc(sizeof(int) * (size_t)n);
    for (int i = 0; i < n; i++) {
        LxVec3 q = m->points[c[i]];
        /* right-handed pairs: x = y * z, y = z * x, z = x * y; flipped when the face looks the other way */
        LxVec2 v = drop == 0 ? lx_v2(q.y, q.z) : drop == 1 ? lx_v2(q.z, q.x) : lx_v2(q.x, q.y);
        p[i] = sign > 0 ? v : lx_v2(v.y, v.x);
        idx[i] = i;
    }
    int tris = 0, left = n, guard = 0;
    while (left > 3 && guard++ < n * n) {
        bool clipped = false;
        for (int k = 0; k < left; k++) {
            int ia = idx[(k + left - 1) % left], ib = idx[k], ic = idx[(k + 1) % left];
            if (cross2(p[ia], p[ib], p[ic]) <= 1e-12f) continue;   /* a reflex corner (or a straight one) */
            bool inside = false;
            for (int j = 0; j < left && !inside; j++) {
                int q = idx[j];
                if (q == ia || q == ib || q == ic) continue;
                inside = cross2(p[ia], p[ib], p[q]) >= 0 && cross2(p[ib], p[ic], p[q]) >= 0 && cross2(p[ic], p[ia], p[q]) >= 0;
            }
            if (inside) continue;
            out[tris * 3] = ia; out[tris * 3 + 1] = ib; out[tris * 3 + 2] = ic;
            tris++;
            memmove(&idx[k], &idx[k + 1], sizeof(int) * (size_t)(left - k - 1));
            left--;
            clipped = true;
            break;
        }
        if (!clipped) break;   /* points on top of each other or a twisted face: fan out what's left */
    }
    for (int k = 1; k + 1 < left; k++) {
        out[tris * 3] = idx[0]; out[tris * 3 + 1] = idx[k]; out[tris * 3 + 2] = idx[k + 1];
        tris++;
    }
    if (p != sm) lx_free(p);
    if (idx != si) lx_free(idx);
    return tris;
}

int lx_forge_triangle_count(const LxForgeMesh *m) {
    int t = 0;
    for (int f = 0; f < m->face_count; f++) t += lx_maxi(m->faces[f].count - 2, 0);
    return t;
}

/* ================================================================ edge lookup */
/* every corner's edge (to the next corner), sorted by the edge's two points, so the faces on an edge sit together */
typedef struct EUse { uint64_t key; int face, corner, a, b; } EUse;
typedef struct Edges { EUse *u; int n; } Edges;
static uint64_t ekey(int a, int b) {
    uint32_t lo = (uint32_t)(a < b ? a : b), hi = (uint32_t)(a < b ? b : a);
    return ((uint64_t)lo << 32) | hi;
}
static int euse_cmp(const void *x, const void *y) {
    const EUse *a = x, *b = y;
    if (a->key != b->key) return a->key < b->key ? -1 : 1;
    if (a->face != b->face) return a->face - b->face;
    return a->corner - b->corner;
}
static Edges edges_build(const LxForgeMesh *m) {
    Edges e;
    e.n = 0;
    e.u = lx_alloc(sizeof(EUse) * (size_t)(m->corner_count + 1));
    for (int f = 0; f < m->face_count; f++) {
        const int *c = FC(m, f);
        int n = m->faces[f].count;
        for (int i = 0; i < n; i++) {
            EUse u = {ekey(c[i], c[(i + 1) % n]), f, i, c[i], c[(i + 1) % n]};
            if (u.a != u.b) e.u[e.n++] = u;
        }
    }
    qsort(e.u, (size_t)e.n, sizeof(EUse), euse_cmp);
    return e;
}
/* the first use of an edge, -1 if no face has it; uses of the same edge follow it */
static int edges_find(const Edges *e, int a, int b) {
    uint64_t k = ekey(a, b);
    int lo = 0, hi = e->n;
    while (lo < hi) {
        int mid = (lo + hi) / 2;
        if (e->u[mid].key < k) lo = mid + 1;
        else hi = mid;
    }
    return lo < e->n && e->u[lo].key == k ? lo : -1;
}
static int edges_uses(const Edges *e, int a, int b, int *first) {
    int i = edges_find(e, a, b), n = 0;
    if (first) *first = i;
    if (i < 0) return 0;
    while (i + n < e->n && e->u[i + n].key == e->u[i].key) n++;
    return n;
}

int lx_forge_edge_faces(const LxForgeMesh *m, LxForgeEdge e, int *faces, int max) {
    int n = 0;
    for (int f = 0; f < m->face_count; f++) {
        const int *c = FC(m, f);
        int k = m->faces[f].count;
        for (int i = 0; i < k; i++) {
            int a = c[i], b = c[(i + 1) % k];
            if ((a == e.a && b == e.b) || (a == e.b && b == e.a)) {
                if (n < max && faces) faces[n] = f;
                n++;
                break;
            }
        }
    }
    return n;
}

int lx_forge_edges(const LxForgeMesh *m, LxForgeEdge *out, int max) {
    Edges e = edges_build(m);
    int n = 0;
    for (int i = 0; i < e.n; i++) {
        if (i && e.u[i].key == e.u[i - 1].key) continue;
        if (n < max && out) { out[n].a = (int)(e.u[i].key >> 32); out[n].b = (int)(e.u[i].key & 0xffffffffu); }
        n++;
    }
    lx_free(e.u);
    return n;
}

bool lx_forge_is_closed(const LxForgeMesh *m) {
    if (!m->face_count) return false;
    Edges e = edges_build(m);
    bool ok = true;
    for (int i = 0; i < e.n && ok;) {
        int j = i;
        while (j < e.n && e.u[j].key == e.u[i].key) j++;
        /* two faces, going opposite ways along it */
        ok = j - i == 2 && e.u[i].a == e.u[i + 1].b;
        i = j;
    }
    lx_free(e.u);
    return ok;
}

/* ================================================================ small helpers for the operations */
static int corner_of(const LxForgeMesh *m, int f, int point) {
    const int *c = FC(m, f);
    for (int i = 0; i < m->faces[f].count; i++)
        if (c[i] == point) return i;
    return -1;
}
/* the face (not `skip1` / `skip2`) that goes from a to b, -1 if none */
static int face_with_directed(const LxForgeMesh *m, int a, int b, int skip1, int skip2) {
    for (int f = 0; f < m->face_count; f++) {
        if (f == skip1 || f == skip2) continue;
        const int *c = FC(m, f);
        int n = m->faces[f].count;
        for (int i = 0; i < n; i++)
            if (c[i] == a && c[(i + 1) % n] == b) return f;
    }
    return -1;
}
/* puts w between a and b (in that order, next to each other) in face f */
static bool face_insert_between(LxForgeMesh *m, int f, int a, int b, int w) {
    int n = m->faces[f].count;
    const int *c = FC(m, f);
    for (int i = 0; i < n; i++) {
        if (c[i] != a || c[(i + 1) % n] != b) continue;
        int *t = lx_alloc(sizeof(int) * (size_t)(n + 1));
        for (int k = 0; k <= i; k++) t[k] = c[k];
        t[i + 1] = w;
        for (int k = i + 1; k < n; k++) t[k + 1] = c[k];
        face_set(m, f, t, n + 1);
        lx_free(t);
        return true;
    }
    return false;
}
/* puts w into the middle of edge (a, b) in every face that has the edge, so no face is left with a gap */
static int split_edge(LxForgeMesh *m, int a, int b, int w) {
    int n = 0;
    for (int f = 0; f < m->face_count; f++) {
        if (face_insert_between(m, f, a, b, w)) n++;
        else if (face_insert_between(m, f, b, a, w)) n++;
    }
    return n;
}
/* cuts face f in two along the line between two of its points (not neighbours); the new half is returned */
static int split_face(LxForgeMesh *m, int f, int p, int q) {
    int n = m->faces[f].count;
    int ip = corner_of(m, f, p), iq = corner_of(m, f, q);
    if (ip < 0 || iq < 0 || ip == iq || (ip + 1) % n == iq || (iq + 1) % n == ip) return -1;
    int *a = lx_alloc(sizeof(int) * (size_t)n * 2), *b = a + n;
    int na = 0, nb = 0;
    const int *c = FC(m, f);
    for (int i = ip;; i = (i + 1) % n) { a[na++] = c[i]; if (i == iq) break; }
    for (int i = iq;; i = (i + 1) % n) { b[nb++] = c[i]; if (i == ip) break; }
    LxForgeFace like = m->faces[f];
    face_set(m, f, a, na);
    int g = add_face_like(m, b, nb, &like);
    lx_free(a);
    return g;
}
static bool *face_mask(const LxForgeMesh *m, const int *faces, int count, int *valid) {
    bool *mask = lx_calloc((size_t)m->face_count + 1, 1);
    int v = 0;
    for (int i = 0; i < count; i++)
        if (faces[i] >= 0 && faces[i] < m->face_count && !mask[faces[i]]) { mask[faces[i]] = true; v++; }
    if (valid) *valid = v;
    return mask;
}
static bool edge_ok(const LxForgeMesh *m, LxForgeEdge e) {
    return e.a >= 0 && e.b >= 0 && e.a < m->point_count && e.b < m->point_count && e.a != e.b;
}
/* the face with edge (a, b) and which way it runs (true = a then b) */
static int face_of_edge(const LxForgeMesh *m, int a, int b, bool *forward) {
    int f = face_with_directed(m, a, b, -1, -1);
    if (f >= 0) { *forward = true; return f; }
    f = face_with_directed(m, b, a, -1, -1);
    *forward = false;
    return f;
}

/* ================================================================ operations */
void lx_forge_move_points(LxForgeMesh *m, const int *points, int count, LxVec3 delta) {
    bool *done = lx_calloc((size_t)m->point_count + 1, 1);
    for (int i = 0; i < count; i++) {
        int p = points[i];
        if (p < 0 || p >= m->point_count || done[p]) continue;
        done[p] = true;
        m->points[p] = lx_add3(m->points[p], delta);
    }
    lx_free(done);
    m->modelled = true;
}

/* the faces in `mask` move out together; sides join them to the faces around them */
static int extrude_group(LxForgeMesh *m, const bool *mask, float distance) {
    Edges e = edges_build(m);
    int np = m->point_count;
    int *map = lx_alloc(sizeof(int) * (size_t)np);
    LxVec3 *dir = lx_calloc((size_t)np, sizeof(LxVec3));
    for (int i = 0; i < np; i++) map[i] = -1;
    int count = 0, face_count = m->face_count;
    for (int f = 0; f < face_count; f++) {
        if (!mask[f]) continue;
        count++;
        LxVec3 n = lx_forge_face_normal(m, f);
        const int *c = FC(m, f);
        for (int i = 0; i < m->faces[f].count; i++) { dir[c[i]] = lx_add3(dir[c[i]], n); map[c[i]] = 0; }
    }
    for (int p = 0; p < np; p++) {
        if (map[p] < 0) continue;
        LxVec3 d = dir[p];
        float l = lx_len3(d);
        d = l > 1e-9f ? lx_scale3(d, 1.0f / l) : lx_v3(0, 0, 0);
        map[p] = lx_forge_add_point(m, lx_madd3(m->points[p], d, distance));
    }
    /* the sides: along every edge of the group that no other face of the group shares */
    typedef struct Side { int a, b, f; } Side;
    Side *sides = NULL;
    int ns = 0, cs = 0;
    for (int f = 0; f < face_count; f++) {
        if (!mask[f]) continue;
        const int *c = FC(m, f);
        int n = m->faces[f].count;
        for (int i = 0; i < n; i++) {
            int a = c[i], b = c[(i + 1) % n], first, inside = 0;
            int uses = edges_uses(&e, a, b, &first);
            for (int k = 0; k < uses; k++) inside += mask[e.u[first + k].face];
            if (inside <= 1) { Side s = {a, b, f}; LX_VEC_PUSH(sides, ns, cs, s); }
        }
    }
    for (int f = 0; f < face_count; f++) {
        if (!mask[f]) continue;
        int *c = FC(m, f);
        for (int i = 0; i < m->faces[f].count; i++) c[i] = map[c[i]];
    }
    for (int i = 0; i < ns; i++) {
        int q[4] = {sides[i].a, sides[i].b, map[sides[i].b], map[sides[i].a]};
        LxForgeFace like = m->faces[sides[i].f];
        like.smooth = 0;
        add_face_like(m, q, 4, &like);
    }
    lx_free(sides);
    lx_free(map);
    lx_free(dir);
    lx_free(e.u);
    return count;
}

int lx_forge_extrude_faces(LxForgeMesh *m, const int *faces, int count, float distance, bool each_alone) {
    int valid;
    bool *mask = face_mask(m, faces, count, &valid);
    int done = 0;
    if (valid) {
        if (each_alone) {
            int fc = m->face_count;
            bool *one = lx_calloc((size_t)fc + 1, 1);
            for (int f = 0; f < fc; f++) {
                if (!mask[f]) continue;
                bool *grown = lx_realloc(one, (size_t)m->face_count + 1);
                one = grown;
                memset(one, 0, (size_t)m->face_count + 1);
                one[f] = true;
                done += extrude_group(m, one, distance);
            }
            lx_free(one);
        } else done = extrude_group(m, mask, distance);
        tidy_corners(m);
        m->modelled = true;
    }
    lx_free(mask);
    return done;
}

int lx_forge_extrude_edges(LxForgeMesh *m, const LxForgeEdge *edges, int count, float distance, LxForgeEdge *out_edges) {
    /* only open edges (one face) can be pulled out into a new face */
    typedef struct Go { int u, v, f; } Go;
    Go *go = lx_alloc(sizeof(Go) * (size_t)(count + 1));
    int ng = 0, np = m->point_count;
    LxVec3 *dir = lx_calloc((size_t)np + 1, sizeof(LxVec3));
    int *map = lx_alloc(sizeof(int) * (size_t)(np + 1));
    for (int i = 0; i < np; i++) map[i] = -1;
    for (int i = 0; i < count; i++) {
        if (!edge_ok(m, edges[i]) || lx_forge_edge_faces(m, edges[i], NULL, 0) != 1) continue;
        bool fwd;
        int f = face_of_edge(m, edges[i].a, edges[i].b, &fwd);
        if (f < 0) continue;
        int u = fwd ? edges[i].a : edges[i].b, v = fwd ? edges[i].b : edges[i].a;
        LxVec3 along = lx_sub3(m->points[v], m->points[u]);
        LxVec3 out = lx_cross3(along, lx_forge_face_normal(m, f));   /* away from the face, in its plane */
        float l = lx_len3(out);
        if (l < 1e-9f) continue;
        out = lx_scale3(out, 1.0f / l);
        dir[u] = lx_add3(dir[u], out);
        dir[v] = lx_add3(dir[v], out);
        map[u] = map[v] = 0;
        go[ng].u = u; go[ng].v = v; go[ng].f = f;
        ng++;
    }
    for (int p = 0; p < np; p++) {
        if (map[p] < 0) continue;
        LxVec3 d = dir[p];
        float l = lx_len3(d);
        d = l > 1e-9f ? lx_scale3(d, 1.0f / l) : d;
        map[p] = lx_forge_add_point(m, lx_madd3(m->points[p], d, distance));
    }
    for (int i = 0; i < ng; i++) {
        int q[4] = {go[i].v, go[i].u, map[go[i].u], map[go[i].v]};
        LxForgeFace like = m->faces[go[i].f];
        like.smooth = 0;
        add_face_like(m, q, 4, &like);
        if (out_edges) { out_edges[i].a = map[go[i].u]; out_edges[i].b = map[go[i].v]; }
    }
    lx_free(go);
    lx_free(dir);
    lx_free(map);
    if (ng) m->modelled = true;
    return ng;
}

int lx_forge_delete_faces(LxForgeMesh *m, const int *faces, int count) {
    int valid;
    bool *mask = face_mask(m, faces, count, &valid);
    if (valid) {
        remove_faces(m, mask);
        remove_unused_points(m);
        m->modelled = true;
    }
    lx_free(mask);
    return valid;
}

/* ---- bevel ---- */
typedef struct Repl { int from, to; } Repl;   /* point `from` was split, `to` is one of its pieces */
static void point_family(const Repl *r, int nr, int p, int *out, int *n, int max) {
    if (*n >= max) return;
    out[(*n)++] = p;
    for (int i = 0; i < nr; i++)
        if (r[i].from == p) point_family(r, nr, r[i].to, out, n, max);
}
static LxVec3 slide(const LxForgeMesh *m, int from, int towards, float amount) {
    LxVec3 a = m->points[from], d = lx_sub3(m->points[towards], a);
    float l = lx_len3(d);
    if (l < 1e-9f) return a;
    return lx_madd3(a, d, lx_minf(amount, l * 0.45f) / l);
}
static bool bevel_one(LxForgeMesh *m, int x, int y, float amount, Repl **repl, int *nr, int *cr) {
    int f1 = face_with_directed(m, x, y, -1, -1), f2 = face_with_directed(m, y, x, -1, -1);
    if (f1 < 0 || f2 < 0 || f1 == f2) return false;
    int n1 = m->faces[f1].count, n2 = m->faces[f2].count;
    int i1x = corner_of(m, f1, x), i2x = corner_of(m, f2, x);
    int p = FC(m, f1)[(i1x + n1 - 1) % n1];        /* f1: p -> x -> y -> r */
    int r = FC(m, f1)[(i1x + 2) % n1];
    int q = FC(m, f2)[(i2x + 1) % n2];             /* f2: s -> y -> x -> q */
    int s = FC(m, f2)[(i2x + n2 - 2) % n2];
    if (p == y || q == y || r == x || s == x) return false;   /* a two-sided face */
    int a1 = lx_forge_add_point(m, slide(m, x, p, amount)), a2 = lx_forge_add_point(m, slide(m, x, q, amount));
    int b1 = lx_forge_add_point(m, slide(m, y, r, amount)), b2 = lx_forge_add_point(m, slide(m, y, s, amount));
    /* the two faces lose x and y to their pieces */
    int *c1 = FC(m, f1);
    for (int i = 0; i < n1; i++) c1[i] = c1[i] == x ? a1 : c1[i] == y ? b1 : c1[i];
    int *c2 = FC(m, f2);
    for (int i = 0; i < n2; i++) c2[i] = c2[i] == x ? a2 : c2[i] == y ? b2 : c2[i];
    /* the faces past each end */
    {
        int g1 = face_with_directed(m, x, p, f1, f2), g2 = face_with_directed(m, q, x, f1, f2);
        if (g1 >= 0) face_insert_between(m, g1, x, p, a1);
        if (g2 >= 0) face_insert_between(m, g2, q, x, a2);
        if (g1 >= 0 && g1 == g2) {
            int n = m->faces[g1].count, k = 0;
            int *t = lx_alloc(sizeof(int) * (size_t)n);
            for (int i = 0; i < n; i++) if (FC(m, g1)[i] != x) t[k++] = FC(m, g1)[i];
            face_set(m, g1, t, k);
            lx_free(t);
        } else if (g1 >= 0 && g2 >= 0) {
            int tri[3] = {x, a2, a1};
            LxForgeFace like = m->faces[g1];
            add_face_like(m, tri, 3, &like);
        }
    }
    {
        int g1 = face_with_directed(m, r, y, f1, f2), g2 = face_with_directed(m, y, s, f1, f2);
        if (g1 >= 0) face_insert_between(m, g1, r, y, b1);
        if (g2 >= 0) face_insert_between(m, g2, y, s, b2);
        if (g1 >= 0 && g1 == g2) {
            int n = m->faces[g1].count, k = 0;
            int *t = lx_alloc(sizeof(int) * (size_t)n);
            for (int i = 0; i < n; i++) if (FC(m, g1)[i] != y) t[k++] = FC(m, g1)[i];
            face_set(m, g1, t, k);
            lx_free(t);
        } else if (g1 >= 0 && g2 >= 0) {
            int tri[3] = {y, b1, b2};
            LxForgeFace like = m->faces[g1];
            add_face_like(m, tri, 3, &like);
        }
    }
    /* the new slanted face */
    int quad[4] = {b1, a1, a2, b2};
    LxForgeFace like = m->faces[f1];
    like.smooth = 0;
    add_face_like(m, quad, 4, &like);
    Repl rs[4] = {{x, a1}, {x, a2}, {y, b1}, {y, b2}};
    for (int i = 0; i < 4; i++) LX_VEC_PUSH(*repl, *nr, *cr, rs[i]);
    return true;
}
int lx_forge_bevel_edges(LxForgeMesh *m, const LxForgeEdge *edges, int count, float amount) {
    if (amount <= 0) return 0;
    Repl *repl = NULL;
    int nr = 0, cr = 0, done = 0;
    for (int i = 0; i < count; i++) {
        if (!edge_ok(m, edges[i])) continue;
        /* an edge an earlier bevel cut into: look for it among its ends' pieces */
        int fa[16], fb[16], na = 0, nb = 0;
        point_family(repl, nr, edges[i].a, fa, &na, 16);
        point_family(repl, nr, edges[i].b, fb, &nb, 16);
        bool ok = false;
        for (int u = 0; u < na && !ok; u++)
            for (int v = 0; v < nb && !ok; v++)
                if (face_with_directed(m, fa[u], fb[v], -1, -1) >= 0 && face_with_directed(m, fb[v], fa[u], -1, -1) >= 0)
                    ok = bevel_one(m, fa[u], fb[v], amount, &repl, &nr, &cr);
        done += ok;
    }
    lx_free(repl);
    if (done) {
        clean_faces(m);
        remove_unused_points(m);
        m->modelled = true;
    }
    return done;
}

/* ---- edge loops ---- */
int lx_forge_insert_edge_loop(LxForgeMesh *m, LxForgeEdge across, float t) {
    if (!edge_ok(m, across) || lx_forge_edge_faces(m, across, NULL, 0) == 0) return 0;
    t = lx_clampf(t, 0.02f, 0.98f);
    /* walk the ring of four-sided faces in both directions, keeping track of which end of each edge is "a" */
    typedef struct RE { int u, v; } RE;
    RE *ring = NULL;
    int nring = 0, cring = 0;
    int *quads = NULL, nq = 0, cq = 0;
    RE start = {across.a, across.b};
    LX_VEC_PUSH(ring, nring, cring, start);
    bool closed = false;
    for (int dir = 0; dir < 2 && !closed; dir++) {
        RE cur = start;
        int from_face = -1;
        bool first = true;
        for (int guard = 0; guard < m->face_count + 1; guard++) {
            /* the four-sided face across cur, not the one we came from */
            int f = -1;
            if (first) f = dir == 0 ? face_with_directed(m, cur.u, cur.v, -1, -1) : face_with_directed(m, cur.v, cur.u, -1, -1);
            else {
                f = face_with_directed(m, cur.u, cur.v, from_face, -1);
                if (f < 0) f = face_with_directed(m, cur.v, cur.u, from_face, -1);
            }
            first = false;
            if (f < 0 || m->faces[f].count != 4) break;
            bool dup = false;
            for (int k = 0; k < nq; k++) dup |= quads[k] == f;
            if (dup) { closed = true; break; }
            LX_VEC_PUSH(quads, nq, cq, f);
            const int *c = FC(m, f);
            int iu = corner_of(m, f, cur.u), iv = corner_of(m, f, cur.v);
            if (iu < 0 || iv < 0) break;
            /* the opposite edge; its "a" end is the one beside cur.u */
            RE next;
            if ((iu + 1) % 4 == iv) { next.u = c[(iu + 3) % 4]; next.v = c[(iv + 1) % 4]; }
            else { next.u = c[(iu + 1) % 4]; next.v = c[(iv + 3) % 4]; }
            if (ekey(next.u, next.v) == ekey(start.u, start.v)) { closed = true; break; }
            if (dir == 0) LX_VEC_PUSH(ring, nring, cring, next);
            else {   /* the other way: in front */
                LX_VEC_PUSH(ring, nring, cring, next);
                memmove(&ring[1], &ring[0], sizeof(RE) * (size_t)(nring - 1));
                ring[0] = next;
            }
            from_face = f;
            cur = next;
        }
    }
    if (!nq) { lx_free(ring); lx_free(quads); return 0; }
    /* a new point on every ring edge, put into every face along it */
    int *mid = lx_alloc(sizeof(int) * (size_t)nring);
    for (int i = 0; i < nring; i++) {
        mid[i] = lx_forge_add_point(m, lx_lerp3(m->points[ring[i].u], m->points[ring[i].v], t));
        split_edge(m, ring[i].u, ring[i].v, mid[i]);
    }
    /* each ring face is cut between the two new points on it */
    int cuts = 0;
    for (int k = 0; k < nq; k++) {
        int f = quads[k], got[2], ng = 0;
        for (int i = 0; i < nring && ng < 2; i++)
            if (corner_of(m, f, mid[i]) >= 0) got[ng++] = mid[i];
        if (ng == 2 && split_face(m, f, got[0], got[1]) >= 0) cuts++;
    }
    lx_free(mid);
    lx_free(ring);
    lx_free(quads);
    tidy_corners(m);
    m->modelled = true;
    return cuts;
}

int lx_forge_subdivide_edges(LxForgeMesh *m, const LxForgeEdge *edges, int count, int cuts) {
    cuts = lx_clampi(cuts, 1, 64);
    int done = 0;
    for (int i = 0; i < count; i++) {
        if (!edge_ok(m, edges[i]) || !lx_forge_edge_faces(m, edges[i], NULL, 0)) continue;
        int a = edges[i].a, b = edges[i].b, prev = a;
        LxVec3 pa = m->points[a], pb = m->points[b];
        for (int k = 1; k <= cuts; k++) {
            int w = lx_forge_add_point(m, lx_lerp3(pa, pb, (float)k / (float)(cuts + 1)));
            split_edge(m, prev, b, w);
            prev = w;
        }
        done++;
    }
    if (done) { tidy_corners(m); m->modelled = true; }
    return done;
}

int lx_forge_subdivide_faces(LxForgeMesh *m, const int *faces, int count) {
    int valid;
    bool *mask = face_mask(m, faces, count, &valid);
    if (!valid) { lx_free(mask); return 0; }
    int old_points = m->point_count, fc = m->face_count;
    /* a point in the middle of every edge of the chosen faces (shared with the faces beside them) */
    Edges e = edges_build(m);
    for (int i = 0; i < e.n; i++) {
        if (i && e.u[i].key == e.u[i - 1].key) continue;
        bool chosen = false;
        for (int j = i; j < e.n && e.u[j].key == e.u[i].key; j++) chosen |= mask[e.u[j].face];
        if (!chosen) continue;
        int a = e.u[i].a, b = e.u[i].b;
        int w = lx_forge_add_point(m, lx_lerp3(m->points[a], m->points[b], 0.5f));
        split_edge(m, a, b, w);
    }
    lx_free(e.u);
    /* each chosen face becomes a four-sided face per corner, around a point in its middle */
    for (int f = 0; f < fc; f++) {
        if (!mask[f]) continue;
        int n = m->faces[f].count;
        int *c = lx_alloc(sizeof(int) * (size_t)n);
        memcpy(c, FC(m, f), sizeof(int) * (size_t)n);
        LxVec3 ctr = lx_v3(0, 0, 0);
        int orig = 0;
        for (int i = 0; i < n; i++)
            if (c[i] < old_points) { ctr = lx_add3(ctr, m->points[c[i]]); orig++; }
        if (orig < 3) { lx_free(c); continue; }
        int centre = lx_forge_add_point(m, lx_scale3(ctr, 1.0f / (float)orig));
        LxForgeFace like = m->faces[f];
        bool first = true;
        for (int i = 0; i < n; i++) {
            if (c[i] >= old_points) continue;   /* a corner of the old face */
            int prev = c[(i + n - 1) % n], next = c[(i + 1) % n];
            int q[4] = {c[i], next, centre, prev};
            if (first) { face_set(m, f, q, 4); first = false; }
            else add_face_like(m, q, 4, &like);
        }
        lx_free(c);
    }
    lx_free(mask);
    tidy_corners(m);
    m->modelled = true;
    return valid;
}

/* cuts every face holding two or more of `pts` (flags over points) between them */
static int connect_marked(LxForgeMesh *m, const bool *mark) {
    int done = 0, fc = m->face_count;
    for (int f = 0; f < fc; f++) {
        int n = m->faces[f].count, got[64], ng = 0;
        const int *c = FC(m, f);
        for (int i = 0; i < n && ng < 64; i++)
            if (mark[c[i]]) got[ng++] = c[i];
        if (ng == 2) done += split_face(m, f, got[0], got[1]) >= 0;
        else if (ng > 2) {
            /* to a point in the middle: a piece between each two chosen points that follow each other */
            LxVec3 ctr = lx_v3(0, 0, 0);
            for (int k = 0; k < ng; k++) ctr = lx_add3(ctr, m->points[got[k]]);
            int centre = lx_forge_add_point(m, lx_scale3(ctr, 1.0f / (float)ng));
            int *cc = lx_alloc(sizeof(int) * (size_t)n);
            memcpy(cc, c, sizeof(int) * (size_t)n);
            int s0 = 0;
            while (!mark[cc[s0]]) s0++;
            LxForgeFace like = m->faces[f];
            int *piece = lx_alloc(sizeof(int) * (size_t)(n + 2));
            bool first = true;
            for (int k = 0, i = s0; k < ng; k++) {
                int np = 0;
                piece[np++] = cc[i];
                int j = (i + 1) % n;
                while (!mark[cc[j]]) { piece[np++] = cc[j]; j = (j + 1) % n; }
                piece[np++] = cc[j];
                piece[np++] = centre;
                if (first) { face_set(m, f, piece, np); first = false; }
                else add_face_like(m, piece, np, &like);
                i = j;
            }
            lx_free(piece);
            lx_free(cc);
            done++;
        }
    }
    if (done) { tidy_corners(m); m->modelled = true; }
    return done;
}
int lx_forge_connect_points(LxForgeMesh *m, const int *points, int count) {
    bool *mark = lx_calloc((size_t)m->point_count + 1, 1);
    for (int i = 0; i < count; i++)
        if (points[i] >= 0 && points[i] < m->point_count) mark[points[i]] = true;
    int done = connect_marked(m, mark);
    lx_free(mark);
    return done;
}
int lx_forge_connect_edges(LxForgeMesh *m, const LxForgeEdge *edges, int count) {
    int before = m->point_count;
    for (int i = 0; i < count; i++) {
        if (!edge_ok(m, edges[i]) || !lx_forge_edge_faces(m, edges[i], NULL, 0)) continue;
        int w = lx_forge_add_point(m, lx_lerp3(m->points[edges[i].a], m->points[edges[i].b], 0.5f));
        split_edge(m, edges[i].a, edges[i].b, w);
    }
    if (m->point_count == before) return 0;
    bool *mark = lx_calloc((size_t)m->point_count + 1, 1);
    for (int i = before; i < m->point_count; i++) mark[i] = true;
    int done = connect_marked(m, mark);
    lx_free(mark);
    tidy_corners(m);
    m->modelled = true;
    return done;
}

int lx_forge_merge_faces(LxForgeMesh *m, const int *faces, int count) {
    int valid;
    bool *mask = face_mask(m, faces, count, &valid);
    if (valid < 2) { lx_free(mask); return 0; }
    /* the outline of the group: edges only one of its faces has, in that face's direction */
    Edges e = edges_build(m);
    int *next = lx_alloc(sizeof(int) * (size_t)m->point_count);
    for (int i = 0; i < m->point_count; i++) next[i] = -1;
    int outline = 0, start = -1, keep = -1;
    bool bad = false;
    for (int i = 0; i < e.n; i++) {
        int first, uses = edges_uses(&e, e.u[i].a, e.u[i].b, &first), inside = 0;
        for (int k = 0; k < uses; k++) inside += mask[e.u[first + k].face];
        if (!mask[e.u[i].face]) continue;
        if (keep < 0) keep = e.u[i].face;
        if (inside != 1) continue;
        if (next[e.u[i].a] >= 0) bad = true;   /* the outline touches itself */
        next[e.u[i].a] = e.u[i].b;
        outline++;
        start = e.u[i].a;
    }
    lx_free(e.u);
    int *loop = NULL, nl = 0;
    if (!bad && start >= 0) {
        loop = lx_alloc(sizeof(int) * (size_t)(outline + 1));
        for (int p = start; nl <= outline;) {
            loop[nl++] = p;
            p = next[p];
            if (p < 0) { bad = true; break; }
            if (p == start) break;
        }
        if (nl != outline) bad = true;   /* more than one outline: a hole in the middle, or apart */
    }
    int merged = 0;
    if (!bad && nl >= 3) {
        LxForgeFace like = m->faces[keep];
        remove_faces(m, mask);
        add_face_like(m, loop, nl, &like);
        remove_unused_points(m);
        m->modelled = true;
        merged = valid;
    }
    lx_free(loop);
    lx_free(next);
    lx_free(mask);
    return merged;
}

int lx_forge_triangulate_faces(LxForgeMesh *m, const int *faces, int count) {
    int valid;
    bool *mask = face_mask(m, faces, count, &valid);
    int fc = m->face_count, done = 0;
    for (int f = 0; f < fc; f++) {
        if (!mask[f] || m->faces[f].count <= 3) continue;
        int n = m->faces[f].count;
        int *tri = lx_alloc(sizeof(int) * (size_t)(n - 2) * 3), *c = lx_alloc(sizeof(int) * (size_t)n);
        memcpy(c, FC(m, f), sizeof(int) * (size_t)n);
        int t = lx_forge_triangulate(m, f, tri);
        LxForgeFace like = m->faces[f];
        for (int k = 0; k < t; k++) {
            int q[3] = {c[tri[k * 3]], c[tri[k * 3 + 1]], c[tri[k * 3 + 2]]};
            if (k == 0) face_set(m, f, q, 3);
            else add_face_like(m, q, 3, &like);
        }
        lx_free(tri);
        lx_free(c);
        done++;
    }
    lx_free(mask);
    if (done) { tidy_corners(m); m->modelled = true; }
    return done;
}

int lx_forge_flip_faces(LxForgeMesh *m, const int *faces, int count) {
    int valid;
    bool *mask = face_mask(m, faces, count, &valid);
    for (int f = 0; f < m->face_count; f++) {
        if (!mask[f]) continue;
        int *c = FC(m, f), n = m->faces[f].count;
        for (int i = 0; i < n / 2; i++) { int t = c[i]; c[i] = c[n - 1 - i]; c[n - 1 - i] = t; }
    }
    lx_free(mask);
    if (valid) m->modelled = true;
    return valid;
}

/* every point in a group becomes the group's first, put at the group's middle */
static int merge_points(LxForgeMesh *m, int *group_of /* point -> representative or -1 */) {
    int np = m->point_count, merged = 0;
    LxVec3 *sum = lx_calloc((size_t)np + 1, sizeof(LxVec3));
    int *n = lx_calloc((size_t)np + 1, sizeof(int));
    for (int p = 0; p < np; p++)
        if (group_of[p] >= 0) { sum[group_of[p]] = lx_add3(sum[group_of[p]], m->points[p]); n[group_of[p]]++; }
    for (int p = 0; p < np; p++)
        if (n[p] > 1) { m->points[p] = lx_scale3(sum[p], 1.0f / (float)n[p]); merged += n[p] - 1; }
    for (int i = 0; i < m->corner_count; i++)
        if (group_of[m->corners[i]] >= 0) m->corners[i] = group_of[m->corners[i]];
    lx_free(sum);
    lx_free(n);
    if (merged) {
        clean_faces(m);
        remove_unused_points(m);
        m->modelled = true;
    }
    return merged;
}
int lx_forge_collapse_points(LxForgeMesh *m, const int *points, int count) {
    int *g = lx_alloc(sizeof(int) * (size_t)(m->point_count + 1)), rep = -1;
    for (int i = 0; i < m->point_count; i++) g[i] = -1;
    for (int i = 0; i < count; i++) {
        int p = points[i];
        if (p < 0 || p >= m->point_count) continue;
        if (rep < 0) rep = p;
        g[p] = rep;
    }
    int r = merge_points(m, g);
    lx_free(g);
    return r;
}
int lx_forge_weld_points(LxForgeMesh *m, const int *points, int count, float distance) {
    int *g = lx_alloc(sizeof(int) * (size_t)(m->point_count + 1));
    for (int i = 0; i < m->point_count; i++) g[i] = -1;
    float d2 = distance * distance;
    for (int i = 0; i < count; i++) {
        int p = points[i];
        if (p < 0 || p >= m->point_count || g[p] >= 0) continue;
        g[p] = p;
        for (int j = i + 1; j < count; j++) {
            int q = points[j];
            if (q < 0 || q >= m->point_count || g[q] >= 0) continue;
            if (lx_len3sq(lx_sub3(m->points[p], m->points[q])) <= d2) g[q] = p;
        }
    }
    int r = merge_points(m, g);
    lx_free(g);
    return r;
}

int lx_forge_fill_hole(LxForgeMesh *m, const LxForgeEdge *edges, int count) {
    /* open edges run one way in their face; the hole runs back the other way */
    Edges e = edges_build(m);
    int *hole_next = lx_alloc(sizeof(int) * (size_t)(m->point_count + 1));
    for (int i = 0; i < m->point_count; i++) hole_next[i] = -1;
    for (int i = 0; i < e.n; i++)
        if (edges_uses(&e, e.u[i].a, e.u[i].b, NULL) == 1) hole_next[e.u[i].b] = e.u[i].a;
    lx_free(e.u);
    bool *used = lx_calloc((size_t)m->point_count + 1, 1);
    int filled = 0;
    int *loop = lx_alloc(sizeof(int) * (size_t)(m->point_count + 1));
    for (int i = 0; i < count; i++) {
        if (!edge_ok(m, edges[i])) continue;
        int s = hole_next[edges[i].a] == edges[i].b ? edges[i].a : hole_next[edges[i].b] == edges[i].a ? edges[i].b : -1;
        if (s < 0 || used[s]) continue;
        int nl = 0, p = s;
        bool ok = true;
        do {
            if (used[p] || nl > m->point_count) { ok = false; break; }
            loop[nl++] = p;
            used[p] = true;
            p = hole_next[p];
        } while (p >= 0 && p != s);
        if (ok && p == s && nl >= 3) {
            add_face_like(m, loop, nl, NULL);
            filled++;
        }
    }
    lx_free(loop);
    lx_free(used);
    lx_free(hole_next);
    if (filled) m->modelled = true;
    return filled;
}

int lx_forge_bridge_edges(LxForgeMesh *m, LxForgeEdge a, LxForgeEdge b) {
    if (!edge_ok(m, a) || !edge_ok(m, b)) return 0;
    if (lx_forge_edge_faces(m, a, NULL, 0) != 1 || lx_forge_edge_faces(m, b, NULL, 0) != 1) return 0;
    bool fa, fb;
    if (face_of_edge(m, a.a, a.b, &fa) < 0 || face_of_edge(m, b.a, b.b, &fb) < 0) return 0;
    int u1 = fa ? a.a : a.b, v1 = fa ? a.b : a.a, u2 = fb ? b.a : b.b, v2 = fb ? b.b : b.a;
    /* the new face runs back along both edges */
    int q[4], n = 0;
    int pts[4] = {v1, u1, v2, u2};
    for (int i = 0; i < 4; i++) {
        bool dup = false;
        for (int k = 0; k < n; k++) dup |= q[k] == pts[i];
        if (!dup) q[n++] = pts[i];
    }
    if (n < 3) return 0;
    add_face_like(m, q, n, &m->faces[face_of_edge(m, a.a, a.b, &fa)]);
    m->modelled = true;
    return 1;
}

int lx_forge_detach_faces(LxForgeMesh *m, const int *faces, int count, LxForgeMesh *into) {
    int valid;
    bool *mask = face_mask(m, faces, count, &valid);
    if (!valid) { lx_free(mask); return 0; }
    if (into) {
        int *map = lx_alloc(sizeof(int) * (size_t)(m->point_count + 1));
        for (int i = 0; i < m->point_count; i++) map[i] = -1;
        for (int f = 0; f < m->face_count; f++) {
            if (!mask[f]) continue;
            int n = m->faces[f].count, *t = lx_alloc(sizeof(int) * (size_t)n);
            for (int i = 0; i < n; i++) {
                int p = FC(m, f)[i];
                if (map[p] < 0) map[p] = lx_forge_add_point(into, m->points[p]);
                t[i] = map[p];
            }
            add_face_like(into, t, n, &m->faces[f]);
            if (m->faces[f].material >= into->material_count) into->material_count = m->faces[f].material + 1;
            lx_free(t);
        }
        for (int s = 0; s < LX_FORGE_MATERIALS; s++) lx_strcpy(into->materials[s], LX_REF_MAX, m->materials[s]);
        if (into->material_count < 1) into->material_count = 1;
        into->modelled = true;
        lx_free(map);
    }
    remove_faces(m, mask);
    remove_unused_points(m);
    m->modelled = true;
    lx_free(mask);
    return valid;
}

void lx_forge_mirror(LxForgeMesh *m, LxForgeAxis axis) {
    for (int i = 0; i < m->point_count; i++) {
        if (axis == LX_FORGE_X) m->points[i].x = -m->points[i].x;
        else if (axis == LX_FORGE_Y) m->points[i].y = -m->points[i].y;
        else m->points[i].z = -m->points[i].z;
    }
    for (int f = 0; f < m->face_count; f++) {   /* mirrored faces would face inwards */
        int *c = FC(m, f), n = m->faces[f].count;
        for (int i = 0; i < n / 2; i++) { int t = c[i]; c[i] = c[n - 1 - i]; c[n - 1 - i] = t; }
    }
    m->modelled = true;
}

void lx_forge_offset(LxForgeMesh *m, LxVec3 delta) {
    for (int i = 0; i < m->point_count; i++) m->points[i] = lx_add3(m->points[i], delta);
}

void lx_forge_transform(LxForgeMesh *m, LxMat4 t) {
    for (int i = 0; i < m->point_count; i++) m->points[i] = lx_mat4_point(t, m->points[i]);
    /* a mirroring transform turns faces inside out: turn them back */
    LxVec3 x = lx_v3(t.m[0], t.m[1], t.m[2]), y = lx_v3(t.m[4], t.m[5], t.m[6]), z = lx_v3(t.m[8], t.m[9], t.m[10]);
    if (lx_dot3(lx_cross3(x, y), z) < 0)
        for (int f = 0; f < m->face_count; f++) {
            int *c = FC(m, f), n = m->faces[f].count;
            for (int i = 0; i < n / 2; i++) { int tt = c[i]; c[i] = c[n - 1 - i]; c[n - 1 - i] = tt; }
        }
    m->modelled = true;
}

int lx_forge_set_material(LxForgeMesh *m, const int *faces, int count, int slot) {
    slot = lx_clampi(slot, 0, LX_FORGE_MATERIALS - 1);
    int n = 0;
    for (int i = 0; i < count; i++)
        if (faces[i] >= 0 && faces[i] < m->face_count) { m->faces[faces[i]].material = slot; n++; }
    if (n && slot >= m->material_count) m->material_count = slot + 1;
    return n;
}
int lx_forge_set_smoothing(LxForgeMesh *m, const int *faces, int count, int group) {
    int n = 0;
    for (int i = 0; i < count; i++)
        if (faces[i] >= 0 && faces[i] < m->face_count) { m->faces[faces[i]].smooth = lx_maxi(group, 0); n++; }
    return n;
}
int lx_forge_set_uv(LxForgeMesh *m, const int *faces, int count, LxVec2 scale, LxVec2 offset, float rotation_deg) {
    int n = 0;
    for (int i = 0; i < count; i++) {
        if (faces[i] < 0 || faces[i] >= m->face_count) continue;
        LxForgeFace *f = &m->faces[faces[i]];
        f->uv_scale = scale;
        f->uv_offset = offset;
        f->uv_rotation = rotation_deg;
        n++;
    }
    return n;
}
