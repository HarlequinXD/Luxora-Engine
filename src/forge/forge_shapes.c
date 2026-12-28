/* Lux Forge: the shapes a Forge Mesh starts as. Each stands on its pivot (the middle of its base at y = 0), so a new
 * one sits on the ground where it's put. Faces are ordinary polygons, ready to model. */
#include "forge_internal.h"

static const char *k_names[LX_FORGE_SHAPE_COUNT] = {
    "Forge Cube", "Plane", "Stairs", "Curved Stairs", "Arch", "Door", "Pipe", "Cylinder", "Cone", "Prism", "Sphere", "Torus", "Building"};
const char *lx_forge_shape_name(LxForgeShape s) { return (unsigned)s < LX_FORGE_SHAPE_COUNT ? k_names[s] : "Forge Mesh"; }

void lx_forge_shape_defaults(LxForgeShapeDesc *d, LxForgeShape shape) {
    memset(d, 0, sizeof *d);
    d->shape = (unsigned)shape < LX_FORGE_SHAPE_COUNT ? (int)shape : LX_FORGE_CUBE;
    d->size = lx_v3(1, 1, 1);
    d->segments = 16;
    d->steps = 8;
    d->thickness = 0.25f;
    d->angle = 180;
    d->sides = true;
    switch (d->shape) {
    case LX_FORGE_PLANE: d->size = lx_v3(4, 0, 4); d->segments = 2; break;
    case LX_FORGE_STAIRS: d->size = lx_v3(2, 2, 3); d->steps = 8; break;
    case LX_FORGE_CURVED_STAIRS: d->size = lx_v3(4, 2.5f, 4); d->steps = 10; d->inner = 1; d->angle = 90; break;
    case LX_FORGE_ARCH: d->size = lx_v3(4, 3, 1); d->thickness = 0.5f; d->segments = 12; break;
    case LX_FORGE_DOOR: d->size = lx_v3(3, 3, 0.3f); d->inner = 1.2f; d->inner_height = 2.2f; break;
    case LX_FORGE_PIPE: d->size = lx_v3(2, 2, 2); d->thickness = 0.25f; break;
    case LX_FORGE_CYLINDER: case LX_FORGE_CONE: d->size = lx_v3(1, 2, 1); break;
    case LX_FORGE_TORUS: d->size = lx_v3(2, 0.5f, 2); d->thickness = 0.5f; d->steps = 8; break;
    case LX_FORGE_BUILDING: d->size = lx_v3(6, 2.8f, 4); break;
    default: break;
    }
}

int lx_forge_add_face_facing(LxForgeMesh *m, const int *points, int count, int material, LxVec3 outward) {
    int f = lx_forge_add_face(m, points, count, material);
    if (f >= 0 && lx_dot3(lx_forge_poly_normal(m, FC(m, f), count), outward) < 0) lx_forge_flip_faces(m, &f, 1);
    return f;
}

void lx_forge_add_box(LxForgeMesh *m, LxVec3 lo, LxVec3 hi) {
    int p[8];
    for (int i = 0; i < 8; i++)
        p[i] = lx_forge_add_point(m, lx_v3(i & 1 ? hi.x : lo.x, i & 2 ? hi.y : lo.y, i & 4 ? hi.z : lo.z));
    /* bit 0 = +x, bit 1 = +y, bit 2 = +z; each face counter-clockwise from outside */
    static const int F[6][4] = {{1, 3, 7, 5}, {4, 6, 2, 0}, {2, 6, 7, 3}, {1, 5, 4, 0}, {4, 5, 7, 6}, {2, 3, 1, 0}};
    for (int f = 0; f < 6; f++) {
        int q[4] = {p[F[f][0]], p[F[f][1]], p[F[f][2]], p[F[f][3]]};
        lx_forge_add_face(m, q, 4, 0);
    }
}

void lx_forge_add_prism(LxForgeMesh *m, const LxVec2 *outline, int n, LxVec3 u, LxVec3 v, LxVec3 origin, float depth) {
    if (n < 3) return;
    LxVec3 w = lx_cross3(u, v);
    float area = 0;
    for (int i = 0; i < n; i++) area += outline[i].x * outline[(i + 1) % n].y - outline[(i + 1) % n].x * outline[i].y;
    int base = m->point_count;
    for (int side = 0; side < 2; side++)   /* front (+w) then back */
        for (int k = 0; k < n; k++) {
            int i = area >= 0 ? k : n - 1 - k;   /* counter-clockwise either way */
            LxVec3 p = lx_add3(origin, lx_add3(lx_scale3(u, outline[i].x), lx_scale3(v, outline[i].y)));
            lx_forge_add_point(m, lx_madd3(p, w, side ? -depth * 0.5f : depth * 0.5f));
        }
    int *cap = lx_alloc(sizeof(int) * (size_t)n);
    for (int i = 0; i < n; i++) cap[i] = base + i;
    lx_forge_add_face(m, cap, n, 0);
    for (int i = 0; i < n; i++) cap[i] = base + n + (n - 1 - i);
    lx_forge_add_face(m, cap, n, 0);
    lx_free(cap);
    for (int i = 0; i < n; i++) {
        int j = (i + 1) % n;
        int q[4] = {base + j, base + i, base + n + i, base + n + j};
        lx_forge_add_face(m, q, 4, 0);
    }
}

static void smooth_from(LxForgeMesh *m, int first_face, int group) {
    for (int f = first_face; f < m->face_count; f++) m->faces[f].smooth = group;
}

/* rings of points around the y axis */
static void ring(LxForgeMesh *m, int *out, int seg, float rx, float rz, float y) {
    for (int i = 0; i < seg; i++) {
        float a = (float)i / (float)seg * 2.0f * LX_PI;
        out[i] = lx_forge_add_point(m, lx_v3(cosf(a) * rx, y, sinf(a) * rz));
    }
}
static void cap(LxForgeMesh *m, const int *r, int seg, float up) {
    lx_forge_add_face_facing(m, r, seg, 0, lx_v3(0, up, 0));
}
static LxVec3 radial(LxForgeMesh *m, const int *pts, int n) {
    LxVec3 c = lx_v3(0, 0, 0);
    for (int i = 0; i < n; i++) c = lx_add3(c, m->points[pts[i]]);
    c.y = 0;
    return c;
}

void lx_forge_make_shape(LxForgeMesh *m, const LxForgeShapeDesc *in) {
    LxForgeShapeDesc d = *in;
    d.size = lx_v3(lx_maxf(fabsf(d.size.x), 0.01f), lx_maxf(fabsf(d.size.y), 0.0f), lx_maxf(fabsf(d.size.z), 0.01f));
    if (d.shape != LX_FORGE_PLANE) d.size.y = lx_maxf(d.size.y, 0.01f);
    lx_forge_clear(m);
    if (m->material_count < 1) m->material_count = 1;
    float W = d.size.x, H = d.size.y, D = d.size.z;
    int seg = lx_clampi(d.segments, 3, 128);
    switch (d.shape) {
    case LX_FORGE_BUILDING:   /* from its plan, if it has one already */
        if (m->plan) lx_forge_build_plan(m);
        else lx_forge_plan_start(m);
        break;
    default:
    case LX_FORGE_CUBE:
        lx_forge_add_box(m, lx_v3(-W / 2, 0, -D / 2), lx_v3(W / 2, H, D / 2));
        break;
    case LX_FORGE_PLANE: {
        int n = lx_clampi(d.segments, 1, 64);
        int *g = lx_alloc(sizeof(int) * (size_t)(n + 1) * (size_t)(n + 1));
        for (int j = 0; j <= n; j++)
            for (int i = 0; i <= n; i++) g[j * (n + 1) + i] = lx_forge_add_point(m, lx_v3(-W / 2 + W * (float)i / (float)n, 0, -D / 2 + D * (float)j / (float)n));
        for (int j = 0; j < n; j++)
            for (int i = 0; i < n; i++) {
                int q[4] = {g[j * (n + 1) + i], g[(j + 1) * (n + 1) + i], g[(j + 1) * (n + 1) + i + 1], g[j * (n + 1) + i + 1]};
                lx_forge_add_face_facing(m, q, 4, 0, lx_v3(0, 1, 0));
            }
        lx_free(g);
        break;
    }
    case LX_FORGE_STAIRS: {
        int n = lx_clampi(d.steps, 1, 200);
        float sd = D / (float)n, sh = H / (float)n;
        if (d.sides) {
            /* the side outline (z across, y up), pushed through the stairs' width */
            LxVec2 *o = lx_alloc(sizeof(LxVec2) * (size_t)(2 * n + 2));
            int k = 0;
            o[k++] = lx_v2(-D / 2, 0);
            o[k++] = lx_v2(D / 2, 0);
            for (int s = n; s >= 1; s--) {
                o[k++] = lx_v2(-D / 2 + (float)s * sd, (float)s * sh);
                o[k++] = lx_v2(-D / 2 + (float)(s - 1) * sd, (float)s * sh);
            }
            lx_forge_add_prism(m, o, k, lx_v3(0, 0, 1), lx_v3(0, 1, 0), lx_v3(0, 0, 0), W);
            lx_free(o);
        } else {
            for (int s = 0; s < n; s++)
                lx_forge_add_box(m, lx_v3(-W / 2, (float)s * sh, -D / 2 + (float)s * sd), lx_v3(W / 2, (float)(s + 1) * sh, -D / 2 + (float)(s + 1) * sd));
        }
        break;
    }
    case LX_FORGE_CURVED_STAIRS: {
        int n = lx_clampi(d.steps, 1, 200);
        float R = W / 2, ri = lx_clampf(d.inner, 0, R * 0.95f), turn = lx_clampf(d.angle, 1, 360) * LX_DEG2RAD;
        float sh = H / (float)n;
        for (int s = 0; s < n; s++) {
            float a0 = turn * (float)s / (float)n, a1 = turn * (float)(s + 1) / (float)n;
            float y0 = d.sides ? 0 : (float)s * sh, y1 = (float)(s + 1) * sh;
            /* the step seen from above, in (z, x) so that pushing it up runs along +y */
            LxVec2 o[4];
            int k = 0;
            if (ri > 0.001f) o[k++] = lx_v2(sinf(a0) * ri, cosf(a0) * ri);
            o[k++] = lx_v2(sinf(a0) * R, cosf(a0) * R);
            o[k++] = lx_v2(sinf(a1) * R, cosf(a1) * R);
            if (ri > 0.001f) o[k++] = lx_v2(sinf(a1) * ri, cosf(a1) * ri);
            else o[k++] = lx_v2(0, 0);
            lx_forge_add_prism(m, o, k, lx_v3(0, 0, 1), lx_v3(1, 0, 0), lx_v3(0, (y0 + y1) * 0.5f, 0), y1 - y0);
        }
        break;
    }
    case LX_FORGE_ARCH: {
        float R = W / 2, t = lx_clampf(d.thickness, 0.01f, lx_minf(R, H) * 0.95f), turn = lx_clampf(d.angle, 1, 180);
        LxVec2 *o = lx_alloc(sizeof(LxVec2) * (size_t)(2 * seg + 2));
        int k = 0;
        float a0 = (90 - turn / 2) * LX_DEG2RAD, a1 = (90 + turn / 2) * LX_DEG2RAD;
        for (int i = 0; i <= seg; i++) {
            float a = a0 + (a1 - a0) * (float)i / (float)seg;
            o[k++] = lx_v2(cosf(a) * R, sinf(a) * H);
        }
        for (int i = seg; i >= 0; i--) {
            float a = a0 + (a1 - a0) * (float)i / (float)seg;
            o[k++] = lx_v2(cosf(a) * (R - t), sinf(a) * (H - t));
        }
        lx_forge_add_prism(m, o, k, lx_v3(1, 0, 0), lx_v3(0, 1, 0), lx_v3(0, 0, 0), D);
        lx_free(o);
        break;
    }
    case LX_FORGE_DOOR: {
        float iw = lx_clampf(d.inner, 0.05f, W * 0.95f), ih = lx_clampf(d.inner_height, 0.05f, H * 0.98f);
        LxVec2 o[8] = {{-W / 2, 0}, {-iw / 2, 0}, {-iw / 2, ih}, {iw / 2, ih}, {iw / 2, 0}, {W / 2, 0}, {W / 2, H}, {-W / 2, H}};
        lx_forge_add_prism(m, o, 8, lx_v3(1, 0, 0), lx_v3(0, 1, 0), lx_v3(0, 0, 0), D);
        break;
    }
    case LX_FORGE_PIPE: {
        float t = lx_clampf(d.thickness, 0.01f, lx_minf(W, D) * 0.49f);
        int *ob = lx_alloc(sizeof(int) * (size_t)seg * 4), *ot = ob + seg, *ib = ot + seg, *it = ib + seg;
        ring(m, ob, seg, W / 2, D / 2, 0);
        ring(m, ot, seg, W / 2, D / 2, H);
        ring(m, ib, seg, W / 2 - t, D / 2 - t, 0);
        ring(m, it, seg, W / 2 - t, D / 2 - t, H);
        int outer = m->face_count;
        for (int i = 0; i < seg; i++) {
            int j = (i + 1) % seg;
            int q[4] = {ob[i], ob[j], ot[j], ot[i]};
            lx_forge_add_face_facing(m, q, 4, 0, radial(m, q, 4));
        }
        smooth_from(m, outer, 1);
        int inner = m->face_count;
        for (int i = 0; i < seg; i++) {
            int j = (i + 1) % seg;
            int q[4] = {ib[i], ib[j], it[j], it[i]};
            lx_forge_add_face_facing(m, q, 4, 0, lx_scale3(radial(m, q, 4), -1));
        }
        smooth_from(m, inner, 2);
        for (int i = 0; i < seg; i++) {
            int j = (i + 1) % seg;
            int top[4] = {ot[i], ot[j], it[j], it[i]}, bot[4] = {ob[i], ob[j], ib[j], ib[i]};
            lx_forge_add_face_facing(m, top, 4, 0, lx_v3(0, 1, 0));
            lx_forge_add_face_facing(m, bot, 4, 0, lx_v3(0, -1, 0));
        }
        lx_free(ob);
        break;
    }
    case LX_FORGE_CYLINDER:
    case LX_FORGE_CONE: {
        int *b = lx_alloc(sizeof(int) * (size_t)seg * 2), *t = b + seg;
        ring(m, b, seg, W / 2, D / 2, 0);
        int sides = m->face_count;
        if (d.shape == LX_FORGE_CYLINDER) {
            ring(m, t, seg, W / 2, D / 2, H);
            for (int i = 0; i < seg; i++) {
                int j = (i + 1) % seg;
                int q[4] = {b[i], b[j], t[j], t[i]};
                lx_forge_add_face_facing(m, q, 4, 0, radial(m, q, 4));
            }
            smooth_from(m, sides, 1);
            cap(m, t, seg, 1);
        } else {
            int apex = lx_forge_add_point(m, lx_v3(0, H, 0));
            for (int i = 0; i < seg; i++) {
                int j = (i + 1) % seg;
                int q[3] = {b[i], b[j], apex};
                lx_forge_add_face_facing(m, q, 3, 0, radial(m, q, 2));
            }
            smooth_from(m, sides, 1);
        }
        cap(m, b, seg, -1);
        lx_free(b);
        break;
    }
    case LX_FORGE_PRISM: {
        LxVec2 o[3] = {{-W / 2, 0}, {W / 2, 0}, {0, H}};
        lx_forge_add_prism(m, o, 3, lx_v3(1, 0, 0), lx_v3(0, 1, 0), lx_v3(0, 0, 0), D);
        break;
    }
    case LX_FORGE_SPHERE: {
        int rings = lx_clampi(d.steps, 2, 128);
        LxVec3 c = lx_v3(0, H / 2, 0);
        int top = lx_forge_add_point(m, lx_v3(0, H, 0)), bottom;
        int *r = lx_alloc(sizeof(int) * (size_t)seg * (size_t)(rings - 1));
        for (int k = 1; k < rings; k++) {
            float phi = LX_PI * (float)k / (float)rings;
            for (int i = 0; i < seg; i++) {
                float a = 2 * LX_PI * (float)i / (float)seg;
                r[(k - 1) * seg + i] = lx_forge_add_point(m, lx_v3(sinf(phi) * cosf(a) * W / 2, H / 2 + cosf(phi) * H / 2, sinf(phi) * sinf(a) * D / 2));
            }
        }
        bottom = lx_forge_add_point(m, lx_v3(0, 0, 0));
        int first = m->face_count;
        for (int i = 0; i < seg; i++) {
            int j = (i + 1) % seg;
            int t3[3] = {top, r[i], r[j]};
            lx_forge_add_face_facing(m, t3, 3, 0, lx_sub3(lx_scale3(lx_add3(m->points[r[i]], m->points[r[j]]), 0.5f), c));
            for (int k = 0; k + 2 < rings; k++) {
                int q[4] = {r[k * seg + i], r[(k + 1) * seg + i], r[(k + 1) * seg + j], r[k * seg + j]};
                LxVec3 mid = lx_scale3(lx_add3(m->points[q[0]], m->points[q[2]]), 0.5f);
                lx_forge_add_face_facing(m, q, 4, 0, lx_sub3(mid, c));
            }
            int last = (rings - 2) * seg;
            int b3[3] = {bottom, r[last + j], r[last + i]};
            lx_forge_add_face_facing(m, b3, 3, 0, lx_sub3(lx_scale3(lx_add3(m->points[r[last + i]], m->points[r[last + j]]), 0.5f), c));
        }
        smooth_from(m, first, 1);
        lx_free(r);
        break;
    }
    case LX_FORGE_TORUS: {
        int tube = lx_clampi(d.steps, 3, 64);
        float r = lx_clampf(d.thickness * 0.5f, 0.01f, lx_minf(W, D) * 0.24f);
        float Rx = W / 2 - r, Rz = D / 2 - r;
        int *g = lx_alloc(sizeof(int) * (size_t)seg * (size_t)tube);
        for (int i = 0; i < seg; i++) {
            float a = 2 * LX_PI * (float)i / (float)seg;
            for (int k = 0; k < tube; k++) {
                float b = 2 * LX_PI * (float)k / (float)tube;
                g[i * tube + k] = lx_forge_add_point(m, lx_v3(cosf(a) * (Rx + cosf(b) * r), r + sinf(b) * r, sinf(a) * (Rz + cosf(b) * r)));
            }
        }
        int first = m->face_count;
        for (int i = 0; i < seg; i++) {
            int i2 = (i + 1) % seg;
            float a = 2 * LX_PI * ((float)i + 0.5f) / (float)seg;
            LxVec3 core = lx_v3(cosf(a) * Rx, r, sinf(a) * Rz);
            for (int k = 0; k < tube; k++) {
                int k2 = (k + 1) % tube;
                int q[4] = {g[i * tube + k], g[i2 * tube + k], g[i2 * tube + k2], g[i * tube + k2]};
                LxVec3 mid = lx_scale3(lx_add3(m->points[q[0]], m->points[q[2]]), 0.5f);
                lx_forge_add_face_facing(m, q, 4, 0, lx_sub3(mid, core));
            }
        }
        smooth_from(m, first, 1);
        lx_free(g);
        break;
    }
    }
    m->shape = d;
    m->shape.size = in->size;
    m->modelled = false;
}
