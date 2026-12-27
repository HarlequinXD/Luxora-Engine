/* Lux Forge: bevels.
 *
 * A bevel isn't cut into the mesh: the mesh keeps its sharp edges, and a list of which of them are bevelled and how
 * wide. lx_forge_bevelled() makes the shape that's drawn and collided with from the two, afresh each time either
 * changes. So a bevel can be widened, narrowed or taken off at any time, the order edges were bevelled in never
 * matters, and bevelling an edge beside a bevelled one gives the corner they'd have had if done together.
 *
 * Every point with a bevelled edge is worked out as a whole. Going round it, the bevelled edges part the faces into
 * sectors, and each sector says where the point moves to there:
 *   one face between two bevels     where the two set-back edges cross, in the face
 *   one plain edge between them     along that edge
 *   several plain edges             along the first and the last (the point itself stays for those between)
 * These, in order, are the outline of the corner: two make the end of a bevel, three or more get a face across them.
 * Everything moves in proportion to the width, so the widest that fits is found by scaling: bevels that would run
 * into each other are narrowed together, instead of crossing. */
#include "forge_internal.h"

static int key_cmp(int a0, int b0, int a1, int b1) {
    int l0 = lx_mini(a0, b0), h0 = lx_maxi(a0, b0), l1 = lx_mini(a1, b1), h1 = lx_maxi(a1, b1);
    return l0 != l1 ? (l0 < l1 ? -1 : 1) : h0 != h1 ? (h0 < h1 ? -1 : 1) : 0;
}

/* ================================================================ the list */
static int bevel_find(const LxForgeMesh *m, int a, int b) {
    for (int i = 0; i < m->bevel_count; i++)
        if (!key_cmp(m->bevels[i].a, m->bevels[i].b, a, b)) return i;
    return -1;
}
void lx_forge_bevel_put(LxForgeMesh *m, int a, int b, float amount) {
    if (a == b) return;
    int i = bevel_find(m, a, b);
    if (i >= 0) { m->bevels[i].amount = amount; return; }
    LxForgeBevel n = {a, b, amount};
    LX_VEC_PUSH(m->bevels, m->bevel_count, m->bevel_cap, n);
}
float lx_forge_get_bevel(const LxForgeMesh *m, LxForgeEdge e) {
    int i = bevel_find(m, e.a, e.b);
    return i >= 0 ? m->bevels[i].amount : 0;
}

/* each half-edge (the edge from a face's corner to its next) with the one across it */
typedef struct Half { int a, b, c; } Half;
static int half_cmp(const void *x, const void *y) {
    const Half *p = x, *q = y;
    int k = key_cmp(p->a, p->b, q->a, q->b);
    return k ? k : p->c - q->c;
}
static Half *halves(const LxForgeMesh *m, int *count) {
    Half *h = lx_alloc(sizeof(Half) * (size_t)(m->corner_count + 1));
    int n = 0;
    for (int f = 0; f < m->face_count; f++)
        for (int i = 0, k = m->faces[f].count; i < k; i++) {
            Half x = {FC(m, f)[i], FC(m, f)[(i + 1) % k], m->faces[f].first + i};
            h[n++] = x;
        }
    qsort(h, (size_t)n, sizeof(Half), half_cmp);
    *count = n;
    return h;
}
static int halves_find(const Half *h, int n, int a, int b, int *uses) {
    int lo = 0, hi = n;
    while (lo < hi) {
        int mid = (lo + hi) / 2;
        if (key_cmp(h[mid].a, h[mid].b, a, b) < 0) lo = mid + 1;
        else hi = mid;
    }
    int k = 0;
    while (lo + k < n && !key_cmp(h[lo + k].a, h[lo + k].b, a, b)) k++;
    *uses = k;
    return lo;
}

/* bevels whose edge has gone from the mesh are forgotten */
void lx_forge_bevels_prune(LxForgeMesh *m) {
    if (!m->bevel_count) return;
    int n, keep = 0;
    Half *h = halves(m, &n);
    for (int i = 0; i < m->bevel_count; i++) {
        int uses;
        halves_find(h, n, m->bevels[i].a, m->bevels[i].b, &uses);
        if (uses && m->bevels[i].a != m->bevels[i].b) m->bevels[keep++] = m->bevels[i];
    }
    m->bevel_count = keep;
    lx_free(h);
}

/* two faces, one running each way along it */
static bool two_sided(const Half *h, int at, int uses) {
    return uses == 2 && h[at].a != h[at].b && h[at].a == h[at + 1].b;
}
int lx_forge_set_bevel(LxForgeMesh *m, const LxForgeEdge *edges, int count, float amount) {
    int n, done = 0;
    Half *h = halves(m, &n);
    for (int i = 0; i < count; i++) {
        int a = edges[i].a, b = edges[i].b, had = bevel_find(m, a, b), uses;
        if (amount <= 0) {
            if (had < 0) continue;
            m->bevels[had] = m->bevels[--m->bevel_count];
            done++;
            continue;
        }
        int at = halves_find(h, n, a, b, &uses);
        if (!two_sided(h, at, uses)) continue;
        lx_forge_bevel_put(m, a, b, amount);
        done++;
    }
    lx_free(h);
    if (done) m->modelled = true;
    return done;
}

/* ================================================================ working it out */
typedef struct Moved { int from; LxVec3 by; } Moved;   /* a new point: `from`, moved by `by` at full width */
typedef struct Work {
    const LxForgeMesh *m;       /* its corners are in face order, with none left over */
    int *face, *next, *prev, *twin;   /* per corner; twin: the half-edge across, -1 if there's none */
    float *width;               /* per corner: its half-edge's bevel (0 none) */
    int *into, *out;            /* per corner: what its point becomes, met first (from the edge before) and last */
    bool *stays;                /* per corner: the point itself stays between those two */
    LxVec3 *normal;             /* per face */
    Moved *moved;
    int moved_count, moved_cap;
    LxForgeMesh caps;           /* the corners' faces */
    int *cap_from;              /* a corner beside each, for its material */
    int cap_count, cap_cap;
} Work;

static LxVec3 unit(LxVec3 v) {
    float l = lx_len3(v);
    return l > 1e-9f ? lx_scale3(v, 1.0f / l) : lx_v3(0, 0, 0);
}
static LxVec3 along(const Work *w, int from, int to) { return unit(lx_sub3(w->m->points[to], w->m->points[from])); }
static int moved_add(Work *w, int from, LxVec3 by) {
    if (lx_len3sq(by) < 1e-16f) return from;   /* it stays where it is */
    Moved n = {from, by};
    LX_VEC_PUSH(w->moved, w->moved_count, w->moved_cap, n);
    return w->m->point_count + w->moved_count - 1;
}
/* the sine of the angle inside the face at a corner (negative where the face turns inwards) */
static float corner_sin(const Work *w, int c, LxVec3 *to_next, LxVec3 *to_prev) {
    const int *k = w->m->corners;
    *to_next = along(w, k[c], k[w->next[c]]);
    *to_prev = along(w, k[c], k[w->prev[c]]);
    return lx_dot3(w->normal[w->face[c]], lx_cross3(*to_next, *to_prev));
}
#define FLAT_SIN 0.15f   /* nearly straight on, or a needle's point: the set-back lines cross too far away */

/* the point between two bevelled edges of one face */
static int meet(Work *w, int c) {
    LxVec3 u, v;
    float s = corner_sin(w, c, &u, &v), wn = w->width[c], wp = w->width[w->prev[c]];
    LxVec3 by;
    if (fabsf(s) < FLAT_SIN && lx_dot3(u, v) < 0) {   /* one line: straight in from it */
        LxVec3 n = w->normal[w->face[c]];
        by = lx_scale3(lx_add3(lx_scale3(lx_cross3(n, u), wn), lx_scale3(lx_cross3(v, n), wp)), 0.5f);
    } else {
        if (fabsf(s) < FLAT_SIN) s = s < 0 ? -FLAT_SIN : FLAT_SIN;
        by = lx_add3(lx_scale3(u, wp / s), lx_scale3(v, wn / s));
    }
    return moved_add(w, w->m->corners[c], by);
}
/* how far along the plain edge at a corner its other, bevelled edge's set-back line crosses; false if they're in line */
static bool slide(const Work *w, int c, float width, float *d) {
    LxVec3 u, v;
    float s = corner_sin(w, c, &u, &v);
    if (fabsf(s) < FLAT_SIN) {
        if (lx_dot3(u, v) < 0) { *d = 0; return false; }
        s = s < 0 ? -FLAT_SIN : FLAT_SIN;
    }
    *d = lx_clampf(width / s, -7 * width, 7 * width);
    return true;
}
static void cap_loop(Work *w, const int *ring, int n, int corner) {
    int first = w->caps.corner_count, k = 0;
    for (int i = 0; i < n; i++) {
        if (ring[i] == ring[(i + 1) % n]) continue;
        LX_VEC_PUSH(w->caps.corners, w->caps.corner_count, w->caps.corner_cap, ring[i]);
        k++;
    }
    if (k < 3) { w->caps.corner_count = first; return; }
    LxForgeFace f = lx_forge_face_default();
    f.first = first;
    f.count = k;
    LX_VEC_PUSH(w->caps.faces, w->caps.face_count, w->caps.face_cap, f);
    LX_VEC_PUSH(w->cap_from, w->cap_count, w->cap_cap, corner);
}
/* the corner's face, or faces: where the outline comes back through the point itself, it's in parts that meet there */
static void cap_add(Work *w, int *ring, int n, int v, int corner) {
    int at = 0;
    while (at < n && ring[at] != v) at++;
    if (at == n) { cap_loop(w, ring, n, corner); return; }
    int *turned = lx_alloc(sizeof(int) * (size_t)n);
    for (int i = 0; i < n; i++) turned[i] = ring[(at + i) % n];
    for (int s = 0; s < n;) {
        int e = s + 1;
        while (e < n && turned[e] != v) e++;
        cap_loop(w, turned + s, e - s, corner);
        s = e;
    }
    lx_free(turned);
}

/* one point, and the faces going round it in order: fan[i] lies between edge i (the half-edge out of it) and edge
 * i + 1 (into it, the half-edge of the corner before). Closed fans start on a bevelled edge, which is edge n too. */
static void solve_fan(Work *w, const int *fan, int n, bool closed) {
    int v = w->m->corners[fan[0]];
    int *ring = lx_alloc(sizeof(int) * (size_t)(n * 3 + 3)), nr = 0;
    #define EDGE_W(i) ((i) < n ? w->width[fan[i]] : w->width[w->prev[fan[n - 1]]])
    int first = 0;
    while (first <= n && EDGE_W(first) <= 0) first++;
    if (!closed && first > 0) {   /* the plain edges before the first bevel (the outside runs along edge 0) */
        LxVec3 to, back;
        float d;
        slide(w, fan[first - 1], EDGE_W(first), &d);
        corner_sin(w, fan[first - 1], &to, &back);
        int p = moved_add(w, v, lx_scale3(to, d));
        w->into[fan[first - 1]] = w->out[fan[first - 1]] = p;
        if (first >= 2) { w->into[fan[first - 2]] = p; w->stays[fan[first - 2]] = true; ring[nr++] = v; }
        ring[nr++] = p;
    }
    for (int a = first; a < n;) {   /* from the bevelled edge a to the next one, b */
        int b = a + 1;
        while (b <= n && EDGE_W(b) <= 0) b++;
        int plain = b - a - 1;
        LxVec3 to, back;
        if (b > n) {   /* the plain edges after the last bevel, to the outside */
            float d;
            slide(w, fan[a], EDGE_W(a), &d);
            corner_sin(w, fan[a], &to, &back);
            int p = moved_add(w, v, lx_scale3(back, d));
            w->into[fan[a]] = w->out[fan[a]] = p;
            ring[nr++] = p;
            if (n - a >= 2) { w->out[fan[a + 1]] = p; w->stays[fan[a + 1]] = true; ring[nr++] = v; }
            break;
        }
        if (plain == 0) {
            int p = meet(w, fan[a]);
            w->into[fan[a]] = w->out[fan[a]] = p;
            ring[nr++] = p;
        } else {
            float d0, d1;
            bool ok0 = slide(w, fan[a], EDGE_W(a), &d0), ok1 = slide(w, fan[b - 1], EDGE_W(b), &d1);
            corner_sin(w, fan[a], &to, &back);
            LxVec3 dir0 = back;                      /* along edge a + 1 */
            corner_sin(w, fan[b - 1], &to, &back);
            LxVec3 dir1 = to;                        /* along edge b - 1 */
            if (plain == 1) {
                float d = ok0 && ok1 ? (d0 + d1) * 0.5f : d0 + d1;
                int p = moved_add(w, v, lx_scale3(dir0, d));
                w->into[fan[a]] = w->out[fan[a]] = w->into[fan[b - 1]] = w->out[fan[b - 1]] = p;
                ring[nr++] = p;
            } else {
                int p0 = moved_add(w, v, lx_scale3(dir0, d0)), p1 = moved_add(w, v, lx_scale3(dir1, d1));
                w->into[fan[a]] = w->out[fan[a]] = p0;
                w->into[fan[b - 1]] = w->out[fan[b - 1]] = p1;
                w->out[fan[a + 1]] = p0;
                w->into[fan[b - 2]] = p1;
                ring[nr++] = p0;
                if (plain > 2) { w->stays[fan[a + 1]] = w->stays[fan[b - 2]] = true; ring[nr++] = v; }
                ring[nr++] = p1;
            }
        }
        a = b;
    }
    #undef EDGE_W
    cap_add(w, ring, nr, v, fan[lx_mini(first, n - 1)]);
    lx_free(ring);
}

static int root(int *g, int i) {
    while (g[i] != i) i = g[i] = g[g[i]];
    return i;
}
static LxVec3 shift_of(const Work *w, int p) { return p < w->m->point_count ? lx_v3(0, 0, 0) : w->moved[p - w->m->point_count].by; }

/* the widest each group of bevels fits at, as a share of what was asked for (1 = all of it). Bevels that share a
 * point, or reach the same edge from its two ends, are one group, so they stay the same width as each other. */
static void fit(const Work *w, int *group, float *share) {
    const LxForgeMesh *m = w->m;
    bool *moves = lx_calloc((size_t)m->point_count + 1, 1);
    for (int i = 0; i < w->moved_count; i++) moves[w->moved[i].from] = true;
    for (int p = 0; p < m->point_count; p++) { group[p] = p; share[p] = 1; }
    for (int c = 0; c < m->corner_count; c++) {
        int a = m->corners[c], b = m->corners[w->next[c]];
        if (moves[a] && moves[b]) group[root(group, a)] = root(group, b);
    }
    for (int c = 0; c < m->corner_count; c++) {
        int a = m->corners[c], b = m->corners[w->next[c]];
        if (!moves[a] && !moves[b]) continue;
        /* an edge gets shorter from both ends, and must not turn round */
        LxVec3 d = lx_sub3(m->points[b], m->points[a]);
        float len = lx_len3(d), shrink = lx_dot3(lx_sub3(shift_of(w, w->out[c]), shift_of(w, w->into[w->next[c]])), unit(d));
        int g = root(group, moves[a] ? a : b);
        if (shrink > 1e-9f) share[g] = lx_minf(share[g], 0.98f * len / shrink);
        /* where a face is straight or turns inwards, that point moves across it: not as far as the other side */
        LxVec3 un, up;
        if (!moves[a] || corner_sin(w, c, &un, &up) >= FLAT_SIN) continue;
        LxVec3 n = w->normal[w->face[c]];
        for (int side = 0; side < 2; side++) {
            LxVec3 by = shift_of(w, side ? w->into[c] : w->out[c]);
            if (lx_len3sq(by) < 1e-16f) continue;
            for (int k = w->next[w->next[c]]; k != c && w->next[k] != c; k = w->next[k]) {
                LxVec3 p = lx_sub3(m->points[m->corners[k]], m->points[a]);
                LxVec3 e = lx_sub3(m->points[m->corners[w->next[k]]], m->points[m->corners[k]]);
                float det = lx_dot3(n, lx_cross3(by, e));
                if (fabsf(det) < 1e-9f) continue;
                float t = lx_dot3(n, lx_cross3(p, e)) / det, u = lx_dot3(n, lx_cross3(p, by)) / det;
                if (t > 1e-5f && u >= 0 && u <= 1) share[g] = lx_minf(share[g], 0.49f * t);
            }
        }
    }
    lx_free(moves);
}

/* a face's points once its corners have moved, in order (room for three a corner) */
static int face_loop(const Work *w, int f, int *loop) {
    int n = 0;
    for (int i = 0; i < w->m->faces[f].count; i++) {
        int c = w->m->faces[f].first + i, v = w->m->corners[c];
        loop[n++] = w->into[c];
        if (w->stays[c] && w->into[c] != v) loop[n++] = v;
        if (w->out[c] != loop[n - 1]) loop[n++] = w->out[c];
    }
    return n;
}
static float turn2(LxVec2 a, LxVec2 b, LxVec2 c) { return (b.x - a.x) * (c.y - a.y) - (b.y - a.y) * (c.x - a.x); }
/* still a proper face at these widths: the right way up, and not crossing itself */
static bool face_sound(const Work *w, int f, int *group, const float *share, int *loop, LxVec2 *flat) {
    int n = face_loop(w, f, loop), np = w->m->point_count;
    LxVec3 up = w->normal[f];
    LxVec3 x = unit(fabsf(up.y) < 0.9f ? lx_cross3(lx_v3(0, 1, 0), up) : lx_cross3(lx_v3(1, 0, 0), up)), y = lx_cross3(up, x);
    float area = 0;
    for (int i = 0; i < n; i++) {
        LxVec3 p;
        if (loop[i] < np) p = w->m->points[loop[i]];
        else {
            Moved m = w->moved[loop[i] - np];
            p = lx_madd3(w->m->points[m.from], m.by, share[root(group, m.from)]);
        }
        flat[i] = lx_v2(lx_dot3(p, x), lx_dot3(p, y));
    }
    for (int i = 0; i < n; i++) area += flat[i].x * flat[(i + 1) % n].y - flat[(i + 1) % n].x * flat[i].y;
    if (area < 0) return false;
    for (int i = 0; i < n; i++) {
        LxVec2 a = flat[i], b = flat[(i + 1) % n];
        for (int k = i + 2; k < n; k++) {
            if (i == 0 && k == n - 1) continue;
            LxVec2 c = flat[k], d = flat[(k + 1) % n];
            if (turn2(a, b, c) * turn2(a, b, d) < 0 && turn2(c, d, a) * turn2(c, d, b) < 0) return false;
        }
    }
    return true;
}
/* every group of bevels on a face, `by` times as wide */
static void narrow(const LxForgeMesh *m, int f, int *group, float *share, float by) {
    for (int i = 0; i < m->faces[f].count; i++) {
        int g = root(group, FC(m, f)[i]);
        bool had = false;
        for (int k = 0; k < i && !had; k++) had = root(group, FC(m, f)[k]) == g;
        if (!had) share[g] *= by;
    }
}
/* the last word on the widths: bevels on a face that would fold over itself are narrowed until it doesn't */
static void settle(const Work *w, int *group, float *share) {
    const LxForgeMesh *m = w->m;
    int most = 0;
    for (int f = 0; f < m->face_count; f++) most = lx_maxi(most, m->faces[f].count);
    int *loop = lx_alloc(sizeof(int) * (size_t)(most * 3 + 1));
    LxVec2 *flat = lx_alloc(sizeof(LxVec2) * (size_t)(most * 3 + 1));
    for (int f = 0; f < m->face_count; f++) {
        bool moved = false;
        for (int i = 0; i < m->faces[f].count && !moved; i++) {
            int c = m->faces[f].first + i;
            moved = w->into[c] != m->corners[c] || w->out[c] != m->corners[c];
        }
        if (!moved) continue;
        int tries = 0;
        while (tries < 24 && !face_sound(w, f, group, share, loop, flat)) { narrow(m, f, group, share, 0.8f); tries++; }
        if (tries == 24) narrow(m, f, group, share, 1.0f / powf(0.8f, 24));   /* it was that way before any bevel */
    }
    lx_free(loop);
    lx_free(flat);
}

int lx_forge_bevelled(const LxForgeMesh *src, LxForgeMesh *dst) {
    LxForgeMesh m;
    memset(&m, 0, sizeof m);
    lx_forge_copy(&m, src);
    m.bevel_count = 0;
    lx_forge_tidy_corners(&m);
    int nc = m.corner_count, bevelled = 0;
    if (!src->bevel_count || !nc) { lx_forge_copy(dst, &m); lx_forge_free_data(&m); return 0; }
    Work w;
    memset(&w, 0, sizeof w);
    w.m = &m;
    size_t ints = sizeof(int) * (size_t)nc;
    w.face = lx_alloc(ints); w.next = lx_alloc(ints); w.prev = lx_alloc(ints); w.twin = lx_alloc(ints);
    w.into = lx_alloc(ints); w.out = lx_alloc(ints);
    w.width = lx_calloc((size_t)nc, sizeof(float));
    w.stays = lx_calloc((size_t)nc, 1);
    w.normal = lx_alloc(sizeof(LxVec3) * (size_t)m.face_count);
    for (int f = 0; f < m.face_count; f++) {
        int s = m.faces[f].first, n = m.faces[f].count;
        w.normal[f] = lx_forge_face_normal(&m, f);
        for (int i = 0; i < n; i++) {
            w.face[s + i] = f;
            w.next[s + i] = s + (i + 1) % n;
            w.prev[s + i] = s + (i + n - 1) % n;
            w.twin[s + i] = -1;
        }
    }
    /* what's across each edge. An edge more than two faces share (or two that face opposite ways) has no one other
     * side: nothing that ends on it can be bevelled */
    int nh;
    Half *h = halves(&m, &nh);
    bool *knot = lx_calloc((size_t)m.point_count + 1, 1);
    for (int i = 0; i < nh;) {
        int j = i;
        while (j < nh && !key_cmp(h[j].a, h[j].b, h[i].a, h[i].b)) j++;
        if (two_sided(h, i, j - i)) { w.twin[h[i].c] = h[i + 1].c; w.twin[h[i + 1].c] = h[i].c; }
        else if (j - i > 1 || h[i].a == h[i].b) knot[h[i].a] = knot[h[i].b] = true;
        i = j;
    }
    float *share = lx_alloc(sizeof(float) * (size_t)(m.point_count + 1));
    int *group = lx_alloc(sizeof(int) * (size_t)(m.point_count + 1)), *fan = lx_alloc(ints);
    bool *seen = lx_alloc((size_t)nc);
    for (int i = 0; i < src->bevel_count; i++) {
        const LxForgeBevel *b = &src->bevels[i];
        int uses, at = halves_find(h, nh, b->a, b->b, &uses);
        if (b->amount <= 0 || !two_sided(h, at, uses) || knot[b->a] || knot[b->b]) continue;
        if (lx_len3sq(lx_sub3(m.points[b->a], m.points[b->b])) < 1e-12f) continue;
        w.width[h[at].c] = w.width[h[at + 1].c] = b->amount;
    }
    lx_free(h);
    lx_free(knot);
    /* again without any that turn out to have no room at all */
    for (bool again = true; again;) {
        again = false;
        w.moved_count = w.cap_count = 0;
        lx_forge_clear(&w.caps);
        for (int c = 0; c < nc; c++) { w.into[c] = w.out[c] = m.corners[c]; w.stays[c] = seen[c] = false; }
        for (int c0 = 0; c0 < nc; c0++) {
            if (seen[c0]) continue;
            int start = c0, n = 0;
            bool closed = true, any = false;
            /* back to where the fan begins: an outside edge, or (all the way round) a bevelled one */
            for (int k = 0; k < nc; k++) {
                int t = w.twin[start];
                if (t < 0) { closed = false; break; }
                start = w.next[t];
                if (start == c0) break;
            }
            if (closed)
                for (int k = 0; k < nc && w.width[start] <= 0; k++) {
                    start = w.next[w.twin[start]];
                    if (start == c0) break;
                }
            for (int c = start; n < nc;) {
                fan[n++] = c;
                seen[c] = true;
                any |= w.width[c] > 0 || w.width[w.prev[c]] > 0;
                c = w.twin[w.prev[c]];
                if (c < 0 || c == start) break;
            }
            if (any) solve_fan(&w, fan, n, closed);
        }
        fit(&w, group, share);
        settle(&w, group, share);
        for (int c = 0; c < nc; c++)
            if (w.width[c] > 0 && w.width[c] * share[root(group, m.corners[c])] < 1e-5f) {
                w.width[c] = 0;
                if (w.twin[c] >= 0) w.width[w.twin[c]] = 0;
                again = true;
            }
    }
    /* the new mesh: the faces with their corners moved, a face along every bevel, then the corners' faces */
    LxForgeMesh o;
    memset(&o, 0, sizeof o);
    for (int p = 0; p < m.point_count; p++) lx_forge_add_point(&o, m.points[p]);
    for (int i = 0; i < w.moved_count; i++)
        lx_forge_add_point(&o, lx_madd3(m.points[w.moved[i].from], w.moved[i].by, share[root(group, w.moved[i].from)]));
    int *loop = lx_alloc(ints * 3);
    for (int f = 0; f < m.face_count; f++) {
        int n = face_loop(&w, f, loop);
        lx_forge_add_face_like(&o, loop, n, &m.faces[f]);
    }
    for (int c = 0; c < nc; c++) {
        int t = w.twin[c];
        if (w.width[c] <= 0 || t < c) continue;
        int q[4] = {w.into[w.next[c]], w.out[c], w.into[w.next[t]], w.out[t]};
        LxForgeFace like = m.faces[w.face[c]];
        like.smooth = 0;
        lx_forge_add_face_like(&o, q, 4, &like);
        bevelled++;
    }
    for (int i = 0; i < w.cap_count; i++) {
        LxForgeFace like = m.faces[w.face[w.cap_from[i]]];
        like.smooth = 0;
        lx_forge_add_face_like(&o, FC(&w.caps, i), w.caps.faces[i].count, &like);
    }
    lx_free(loop);
    lx_forge_clean(&o);
    /* everything else about it as it was */
    lx_free(m.points); lx_free(m.corners); lx_free(m.faces);
    m.points = o.points; m.point_count = o.point_count; m.point_cap = o.point_cap;
    m.corners = o.corners; m.corner_count = o.corner_count; m.corner_cap = o.corner_cap;
    m.faces = o.faces; m.face_count = o.face_count; m.face_cap = o.face_cap;
    lx_forge_copy(dst, &m);
    lx_forge_free_data(&m);
    lx_forge_free_data(&w.caps);
    lx_free(w.cap_from); lx_free(w.moved); lx_free(w.normal); lx_free(w.stays); lx_free(w.width);
    lx_free(w.into); lx_free(w.out); lx_free(w.twin); lx_free(w.prev); lx_free(w.next); lx_free(w.face);
    lx_free(share); lx_free(group); lx_free(fan); lx_free(seen);
    return bevelled;
}

int lx_forge_apply_bevels(LxForgeMesh *m) {
    if (!m->bevel_count) return 0;
    int n = lx_forge_bevelled(m, m);
    m->modelled = true;
    return n;
}
int lx_forge_bevel_edges(LxForgeMesh *m, const LxForgeEdge *edges, int count, float amount) {
    if (amount <= 0) return 0;
    int n = lx_forge_set_bevel(m, edges, count, amount);
    if (n) lx_forge_apply_bevels(m);
    return n;
}
