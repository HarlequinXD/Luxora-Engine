/* Keyframed shots: the camera's position, rotation and lens, each on its own curve.
 *
 * Between two keys a row is a cubic (Hermite): it starts at one value and ends at the other, leaving the first and coming
 * into the second at their slopes. Most slopes are never set by hand: a key glides through by itself, and the curve
 * presets are only numbers times the straight line to the neighbour, so they stay right when keys are moved about. */
#include "../lx_internal.h"
#include <math.h>

static LxVec3 chord(const LxShotKey *a, const LxShotKey *b) { return lx_scale3(lx_sub3(b->v, a->v), 1.0f / lx_maxf(b->time - a->time, 1e-4f)); }

/* glides through, but never swings past a key that is the end of a movement */
static float glide(float before, float after) {
    if (before * after <= 0) return 0;
    float m = (before + after) * 0.5f, most = 3.0f * lx_minf(fabsf(before), fabsf(after));
    return lx_clampf(m, -most, most);
}

void lx_shot_slopes(const LxShotRow *r, int i, LxVec3 *in, LxVec3 *out) {
    LxVec3 zero = lx_v3(0, 0, 0);
    *in = *out = zero;
    if (i < 0 || i >= r->count) return;
    const LxShotKey *k = &r->keys[i];
    bool has_a = i > 0 && r->keys[i - 1].out.kind != LX_SLOPE_HOLD, has_b = i + 1 < r->count && k->out.kind != LX_SLOPE_HOLD;
    LxVec3 a = has_a ? chord(k - 1, k) : zero, b = has_b ? chord(k, k + 1) : zero;
    LxVec3 mid = has_a && has_b ? lx_v3(glide(a.x, b.x), glide(a.y, b.y), glide(a.z, b.z)) : zero;
    *in = k->in.kind == LX_SLOPE_FREE ? k->in.v : k->in.kind == LX_SLOPE_CHORD ? lx_scale3(a, k->in.v.x) : mid;
    *out = k->out.kind == LX_SLOPE_FREE ? k->out.v : k->out.kind == LX_SLOPE_CHORD ? lx_scale3(b, k->out.v.x) : mid;
}

LxVec3 lx_shot_row_at(const LxShotRow *r, float t, LxVec3 *speed) {
    if (speed) *speed = lx_v3(0, 0, 0);
    if (!r->count) return lx_v3(0, 0, 0);
    if (t < r->keys[0].time || r->count == 1) return r->keys[0].v;
    if (t > r->keys[r->count - 1].time) return r->keys[r->count - 1].v;
    int i = 0;
    while (i + 2 < r->count && r->keys[i + 1].time <= t) i++;
    const LxShotKey *a = &r->keys[i], *b = a + 1;
    if (a->out.kind == LX_SLOPE_HOLD) return a->v;
    LxVec3 in, m0, m1, out;
    lx_shot_slopes(r, i, &in, &m0);
    lx_shot_slopes(r, i + 1, &m1, &out);
    float d = lx_maxf(b->time - a->time, 1e-4f), u = (t - a->time) / d, u2 = u * u, u3 = u2 * u;
    float h00 = 2 * u3 - 3 * u2 + 1, h10 = u3 - 2 * u2 + u, h01 = 3 * u2 - 2 * u3, h11 = u3 - u2;
    if (speed) {
        *speed = lx_scale3(lx_sub3(b->v, a->v), (6 * u - 6 * u2) / d);
        *speed = lx_madd3(lx_madd3(*speed, m0, 3 * u2 - 4 * u + 1), m1, 3 * u2 - 2 * u);
    }
    LxVec3 v = lx_add3(lx_scale3(a->v, h00), lx_scale3(b->v, h01));
    return lx_madd3(lx_madd3(v, m0, h10 * d), m1, h11 * d);
}

LxShotPose lx_shot_pose(const LxShot *h, float t) {
    LxShotPose p = h->a;
    if (h->rows[0].count) p.position = lx_shot_row_at(&h->rows[0], t, NULL);
    if (h->rows[1].count) p.euler = lx_shot_row_at(&h->rows[1], t, NULL);
    if (h->rows[2].count) p.lens_mm = lx_clampf(lx_shot_row_at(&h->rows[2], t, NULL).x, 4, 800);
    return p;
}

/* the same direction, written as the numbers nearest to `near`: 350 after 10 is -10, so the camera never goes the long way round */
static LxVec3 nearest_turn(LxVec3 e, LxVec3 near) {
    e.x -= 360 * roundf((e.x - near.x) / 360);
    e.y -= 360 * roundf((e.y - near.y) / 360);
    e.z -= 360 * roundf((e.z - near.z) / 360);
    return e;
}

int lx_shot_set_key(LxShot *h, int row, float t, LxVec3 v) {
    if (row < 0 || row >= LX_SHOT_ROWS) return -1;
    LxShotRow *r = &h->rows[row];
    t = lx_maxf(t, 0);
    int at = 0;
    while (at < r->count && r->keys[at].time < t - 0.005f) at++;
    bool there = at < r->count && fabsf(r->keys[at].time - t) <= 0.005f;
    if (row == LX_SHOT_ROW_ROTATION && r->count) v = nearest_turn(v, there ? r->keys[at].v : r->keys[at > 0 ? at - 1 : 0].v);
    if (row == LX_SHOT_ROW_LENS) v = lx_v3(lx_clampf(v.x, 4, 800), 0, 0);
    if (there) { r->keys[at].v = v; return at; }
    if (r->count >= LX_SHOT_MAX_KEYS) return -1;
    memmove(&r->keys[at + 1], &r->keys[at], sizeof r->keys[0] * (size_t)(r->count - at));
    memset(&r->keys[at], 0, sizeof r->keys[0]);
    r->keys[at].time = t;
    r->keys[at].v = v;
    r->count++;
    return at;
}

void lx_shot_remove_key(LxShot *h, int row, int i) {
    if (row < 0 || row >= LX_SHOT_ROWS || i < 0 || i >= h->rows[row].count) return;
    LxShotRow *r = &h->rows[row];
    memmove(&r->keys[i], &r->keys[i + 1], sizeof r->keys[0] * (size_t)(r->count - i - 1));
    r->count--;
}

void lx_shot_stretch(LxShot *h, float by) {
    if (!(by > 1e-4f) || !isfinite(by)) return;
    for (int r = 0; r < LX_SHOT_ROWS; r++)
        for (int i = 0; i < h->rows[r].count; i++) {
            LxShotKey *k = &h->rows[r].keys[i];
            k->time *= by;
            if (k->in.kind == LX_SLOPE_FREE) k->in.v = lx_scale3(k->in.v, 1 / by);
            if (k->out.kind == LX_SLOPE_FREE) k->out.v = lx_scale3(k->out.v, 1 / by);
        }
}

/* ======================================================================
 *  the fewest keys that follow a path
 * ====================================================================== */
static LxVec3 part(const LxShotPose *p, int row) { return row == 0 ? p->position : row == 1 ? p->euler : lx_v3(p->lens_mm, 0, 0); }

static void fit_keys(LxShotRow rows[LX_SHOT_ROWS], const float *t, const LxShotPose *p, const int *at, int n, int count, bool by_hand) {
    for (int r = 0; r < LX_SHOT_ROWS; r++) {
        rows[r].count = n;
        for (int i = 0; i < n; i++) {
            int k = at[i], a = lx_maxi(k - 1, 0), b = lx_mini(k + 1, count - 1);
            LxShotKey *q = &rows[r].keys[i];
            memset(q, 0, sizeof *q);
            q->time = t[k];
            q->v = part(&p[k], r);
            if (!by_hand) continue;
            LxVec3 m = lx_scale3(lx_sub3(part(&p[b], r), part(&p[a], r)), 1.0f / lx_maxf(t[b] - t[a], 1e-4f));
            q->in.kind = q->out.kind = LX_SLOPE_FREE;
            q->in.v = q->out.v = m;
        }
    }
}
/* how far the keys stray from the path, as a multiple of what is allowed; and where */
static float stray(const LxShotRow rows[LX_SHOT_ROWS], const float *t, const LxShotPose *p, int count, const float *allowed, int *where) {
    float worst = 0;
    for (int i = 0; i < count; i++)
        for (int r = 0; r < LX_SHOT_ROWS; r++) {
            float e = lx_len3(lx_sub3(lx_shot_row_at(&rows[r], t[i], NULL), part(&p[i], r))) / allowed[r];
            if (e > worst) { worst = e; *where = i; }
        }
    return worst;
}

void lx_shot_fit(LxShot *h, const float *times, const LxShotPose *poses, int count, float metres, float degrees) {
    if (count <= 0) return;
    LxShotPose *p = lx_alloc(sizeof *p * (size_t)count);
    LxShotRow *rows = lx_alloc(sizeof *rows * LX_SHOT_ROWS), *eased = lx_alloc(sizeof *eased * LX_SHOT_ROWS);
    memcpy(p, poses, sizeof *p * (size_t)count);
    for (int i = 1; i < count; i++) p[i].euler = nearest_turn(p[i].euler, p[i - 1].euler);
    float allowed[LX_SHOT_ROWS] = {lx_maxf(metres, 1e-4f), lx_maxf(degrees, 1e-3f), lx_maxf(degrees, 0.1f)};
    /* keys already there outside the recorded stretch stay, and there must be room for both */
    float from = times[0] - 0.006f, to = times[count - 1] + 0.006f;
    int kept = 0;
    for (int r = 0; r < LX_SHOT_ROWS; r++) {
        int n = 0;
        for (int i = 0; i < h->rows[r].count; i++) n += h->rows[r].keys[i].time < from || h->rows[r].keys[i].time > to;
        kept = lx_maxi(kept, n);
    }
    int at[LX_SHOT_MAX_KEYS], n = 0, most = lx_clampi(LX_SHOT_MAX_KEYS - kept, 0, LX_SHOT_MAX_KEYS), where = 0;
    if (most < 2) goto done;
    at[n++] = 0;
    if (count > 1 && times[count - 1] - times[0] > 0.01f) at[n++] = count - 1;
    for (;;) {   /* a key goes in where the curve is furthest from the path, until it is near enough everywhere */
        fit_keys(rows, times, p, at, n, count, true);
        if (n >= most || stray(rows, times, p, count, allowed, &where) <= 1) break;
        int i = 0;
        while (i < n && at[i] < where) i++;
        if ((i < n && at[i] == where) || (i > 0 && times[where] - times[at[i - 1]] < 0.02f) || (i < n && times[at[i]] - times[where] < 0.02f)) break;
        memmove(&at[i + 1], &at[i], sizeof at[0] * (size_t)(n - i));
        at[i] = where;
        n++;
    }
    /* keys that glide by themselves are easier to edit: use those if they follow it as well */
    fit_keys(eased, times, p, at, n, count, false);
    bool glides = stray(eased, times, p, count, allowed, &where) <= 1.5f;
    for (int r = 0; r < LX_SHOT_ROWS; r++) {
        LxShotRow *src = glides ? &eased[r] : &rows[r], *dst = &h->rows[r];
        bool still = true;
        for (int i = 0; i < count; i++) still &= lx_len3(lx_sub3(part(&p[i], r), part(&p[0], r))) < allowed[r] * 0.5f;
        for (int i = dst->count - 1; i >= 0; i--) if (dst->keys[i].time >= from && dst->keys[i].time <= to) lx_shot_remove_key(h, r, i);
        if (still) { src->count = dst->count ? src->count : 1; for (int i = 0; i < src->count; i++) { src->keys[i].v = part(&p[0], r); src->keys[i].in.kind = src->keys[i].out.kind = LX_SLOPE_SMOOTH; } }
        for (int i = 0; i < src->count; i++) {
            LxShotKey q = src->keys[i];
            if (q.in.kind == LX_SLOPE_FREE && lx_len3(q.in.v) < allowed[r]) { q.in.kind = LX_SLOPE_CHORD; q.in.v = lx_v3(0, 0, 0); }
            if (q.out.kind == LX_SLOPE_FREE && lx_len3(q.out.v) < allowed[r]) { q.out.kind = LX_SLOPE_CHORD; q.out.v = lx_v3(0, 0, 0); }
            int k = lx_shot_set_key(h, r, q.time, q.v);
            if (k >= 0) { dst->keys[k].in = q.in; dst->keys[k].out = q.out; }
        }
    }
done:
    lx_free(p);
    lx_free(rows);
    lx_free(eased);
}

void lx_shot_to_keys(LxScene *s, LxShot *h) {
    if (h->move == LX_SHOT_KEYS) return;
    enum { N = 161 };
    float t[N];
    LxShotPose *p = lx_alloc(sizeof *p * N);
    int n = h->move == LX_SHOT_STILL ? 1 : N;
    for (int i = 0; i < n; i++) {
        t[i] = h->length * (float)i / (N - 1);
        p[i] = lx_cutscene_bare_pose(s, h, t[i]);
    }
    for (int r = 0; r < LX_SHOT_ROWS; r++) h->rows[r].count = 0;
    if (n == 1) { lx_shot_set_key(h, 0, 0, p[0].position); lx_shot_set_key(h, 1, 0, p[0].euler); lx_shot_set_key(h, 2, 0, lx_v3(p[0].lens_mm, 0, 0)); }
    else lx_shot_fit(h, t, p, n, lx_maxf(0.004f, lx_len3(lx_sub3(h->b.position, h->a.position)) * 0.002f), 0.15f);
    h->a = p[0];
    h->b = p[n - 1];
    h->move = LX_SHOT_KEYS;
    lx_free(p);
}

void lx_shot_from_keys(LxShot *h) {
    if (h->move != LX_SHOT_KEYS) return;
    h->a = lx_shot_pose(h, 0);
    h->b = lx_shot_pose(h, h->length);
    for (int r = 0; r < LX_SHOT_ROWS; r++) h->rows[r].count = 0;
}
