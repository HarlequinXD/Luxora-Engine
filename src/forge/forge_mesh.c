/* Lux Forge: the Forge Mesh component. Its points and faces live in the scene file (so undo, prefabs, copies and
 * builds carry them); what it draws is made from them here.
 *
 * Faces are drawn by material slot. Slot 0 is the object's own Mesh Renderer ("forge:<uid>/0"), so its material,
 * shadows, Static flag, mesh collider and baked lightmap work like any mesh's. Every other slot in use is a part:
 * a child object the Forge Mesh makes itself (never saved, not in the Hierarchy; clicking it picks the Forge
 * Mesh), drawn with that slot's material and taking the parent's settings.
 *
 * While it's being changed (dragging points in the editor) each change is a quick rebuild; once it has stayed the
 * same for a moment it's built properly - lightmap UVs and levels of detail - and the GI hears about it. */
#include "forge_internal.h"

typedef struct Built {
    uint32_t uid;
    LxScene *scene;
    bool used, seen, built, draft;
    uint64_t hash;
    int quiet;                              /* updates since the last change */
    LxMesh *mesh[LX_FORGE_MATERIALS];
    LxEntity part[LX_FORGE_MATERIALS];      /* slot 1.. children */
} Built;
static Built *g_built;
static int g_nbuilt, g_cbuilt;
static uint32_t g_uid = 1;
static uint32_t g_version = 0x40000000u;     /* mesh versions (physics notices a rebuilt mesh by it) */
#define SETTLE_UPDATES 12

static Built *built_find(uint32_t uid) {
    for (int i = 0; i < g_nbuilt; i++)
        if (g_built[i].used && g_built[i].uid == uid) return &g_built[i];
    return NULL;
}
static Built *built_get(uint32_t uid, LxScene *s) {
    Built *b = built_find(uid);
    if (b) { b->scene = s; return b; }
    Built nb;
    memset(&nb, 0, sizeof nb);
    nb.uid = uid;
    nb.scene = s;
    nb.used = true;
    for (int i = 0; i < g_nbuilt; i++)
        if (!g_built[i].used) { g_built[i] = nb; return &g_built[i]; }
    LX_VEC_PUSH(g_built, g_nbuilt, g_cbuilt, nb);
    return &g_built[g_nbuilt - 1];
}
/* destroy_parts: its scene is still alive (the component was removed), so its part objects go too */
static void built_release(Built *b, bool destroy_parts) {
    for (int k = 0; k < LX_FORGE_MATERIALS; k++) {
        if (destroy_parts && b->part[k] && b->scene && lx_entity_valid(b->scene, b->part[k])) lx_entity_destroy(b->scene, b->part[k]);
        if (b->mesh[k]) lx_mesh_destroy(b->mesh[k]);
    }
    memset(b, 0, sizeof *b);
}

void lx_forge_shutdown(void) {
    for (int i = 0; i < g_nbuilt; i++)
        if (g_built[i].used) built_release(&g_built[i], false);
    lx_free(g_built);
    g_built = NULL;
    g_nbuilt = g_cbuilt = 0;
}

/* ================================================================ component */
LxForgeMesh *lx_forge_component_ensure(LxScene *s, LxEntity e) {
    LxEntityData *d = lx_entity_data(s, e);
    if (!d) return NULL;
    if (!d->forge) {
        d->forge = lx_calloc(1, sizeof *d->forge);
        d->forge->uid = g_uid++;
        d->forge->material_count = 1;
        lx_forge_shape_defaults(&d->forge->shape, LX_FORGE_CUBE);
    }
    d->comps |= LX_COMP_FORGE;
    return d->forge;
}

void lx_forge_component_free(LxForgeMesh *m) {
    if (!m) return;
    Built *b = built_find(m->uid);
    if (b) built_release(b, false);   /* the parts are children: they go with the object */
    lx_forge_free_data(m);
    lx_free(m);
}

void lx_forge_copy_component(LxEntityData *dst, const LxEntityData *src) {
    if (!src->forge) return;
    if (!dst->forge) {
        dst->forge = lx_calloc(1, sizeof *dst->forge);
        dst->forge->uid = g_uid++;
    }
    lx_forge_copy(dst->forge, src->forge);
}

LxForgeMesh *lx_get_forge(LxScene *s, LxEntity e) {
    LxEntityData *d = lx_entity_data(s, e);
    return d && (d->comps & LX_COMP_FORGE) ? d->forge : NULL;
}

bool lx_forge_is_building(const LxForgeMesh *m) { return m->plan && !m->modelled && m->shape.shape == LX_FORGE_BUILDING; }

/* ================================================================ saving */
void lx_forge_write(LxStrBuf *sb, const LxForgeMesh *m) {
    const LxForgeShapeDesc *d = &m->shape;
    lx_sb_printf(sb, "forge.shape = %d %.6g %.6g %.6g %d %d %.6g %.6g %.6g %.6g %d %d\n", d->shape, d->size.x, d->size.y, d->size.z,
                 d->segments, d->steps, d->thickness, d->angle, d->inner, d->inner_height, d->sides, m->modelled);
    lx_sb_printf(sb, "forge.slots = %d\n", m->material_count);
    for (int k = 1; k < m->material_count && k < LX_FORGE_MATERIALS; k++)
        if (m->materials[k][0]) lx_sb_printf(sb, "forge.material%d = %s\n", k, m->materials[k]);
    if (d->shape == LX_FORGE_BUILDING && m->plan) {
        lx_forge_plan_write(sb, m->plan);
        if (!m->modelled) return;   /* its points and faces are made from the plan again */
    }
    /* short lines: a scene line holds at most 1023 characters */
    for (int i = 0; i < m->point_count; i += 16) {
        lx_sb_printf(sb, "forge.p =");
        for (int k = i; k < i + 16 && k < m->point_count; k++) lx_sb_printf(sb, " %.6g %.6g %.6g", m->points[k].x, m->points[k].y, m->points[k].z);
        lx_sb_printf(sb, "\n");
    }
    for (int f = 0; f < m->face_count; f++) {
        const LxForgeFace *F = &m->faces[f];
        const int *c = FC(m, f);
        lx_sb_printf(sb, "forge.f = %d %d", F->material, F->smooth);
        for (int i = 0; i < F->count; i++) {
            if (i && i % 40 == 0) lx_sb_printf(sb, "\nforge.f+ =");
            lx_sb_printf(sb, " %d", c[i]);
        }
        lx_sb_printf(sb, "\n");
        if (F->uv_scale.x != 1 || F->uv_scale.y != 1 || F->uv_offset.x != 0 || F->uv_offset.y != 0 || F->uv_rotation != 0)
            lx_sb_printf(sb, "forge.uv = %.6g %.6g %.6g %.6g %.6g\n", F->uv_scale.x, F->uv_scale.y, F->uv_offset.x, F->uv_offset.y, F->uv_rotation);
    }
    for (int i = 0; i < m->bevel_count; i += 16) {
        lx_sb_printf(sb, "forge.bevel =");
        for (int k = i; k < i + 16 && k < m->bevel_count; k++) lx_sb_printf(sb, " %d %d %.6g", m->bevels[k].a, m->bevels[k].b, m->bevels[k].amount);
        lx_sb_printf(sb, "\n");
    }
}

void lx_forge_read(LxForgeMesh *m, const char *field, const char *value) {
    int n = -1;
    if (lx_forge_plan_read(m, field, value)) return;
    if (!strcmp(field, "shape")) {
        LxForgeShapeDesc *d = &m->shape;
        int sides = 1, modelled = 0;
        sscanf(value, "%d %f %f %f %d %d %f %f %f %f %d %d", &d->shape, &d->size.x, &d->size.y, &d->size.z, &d->segments, &d->steps,
               &d->thickness, &d->angle, &d->inner, &d->inner_height, &sides, &modelled);
        d->shape = lx_clampi(d->shape, 0, LX_FORGE_SHAPE_COUNT - 1);
        d->sides = sides != 0;
        m->modelled = modelled != 0;
    } else if (!strcmp(field, "slots")) {
        m->material_count = lx_clampi(atoi(value), 1, LX_FORGE_MATERIALS);
    } else if (sscanf(field, "material%d", &n) == 1 && n > 0 && n < LX_FORGE_MATERIALS) {
        lx_strcpy(m->materials[n], LX_REF_MAX, value);
    } else if (!strcmp(field, "p")) {
        const char *p = value;
        char *end;
        for (;;) {
            float xyz[3];
            int k = 0;
            for (; k < 3; k++) {
                xyz[k] = strtof(p, &end);
                if (end == p) break;
                p = end;
            }
            if (k < 3) break;
            lx_forge_add_point(m, lx_v3(xyz[0], xyz[1], xyz[2]));
        }
    } else if (!strcmp(field, "f") || !strcmp(field, "f+")) {
        bool more = field[1] == '+';
        const char *p = value;
        char *end;
        int vals[64], nv = 0;
        long v;
        while (nv < 64 && (v = strtol(p, &end, 10), end != p)) { vals[nv++] = (int)v; p = end; }
        if (more) {   /* more corners of the face just read (its corners are the last ones) */
            if (!m->face_count) return;
            for (int i = 0; i < nv; i++) {
                if (vals[i] < 0 || vals[i] >= m->point_count) continue;
                LX_VEC_PUSH(m->corners, m->corner_count, m->corner_cap, vals[i]);
                m->faces[m->face_count - 1].count++;
            }
            return;
        }
        if (nv < 2) return;
        int f = -1;
        if (nv - 2 >= 3) f = lx_forge_add_face(m, vals + 2, nv - 2, vals[0]);
        else {   /* the rest of it comes on f+ lines */
            LxForgeFace F = lx_forge_face_default();
            F.material = lx_clampi(vals[0], 0, LX_FORGE_MATERIALS - 1);
            F.first = m->corner_count;
            for (int i = 2; i < nv; i++) LX_VEC_PUSH(m->corners, m->corner_count, m->corner_cap, vals[i]);
            F.count = nv - 2;
            LX_VEC_PUSH(m->faces, m->face_count, m->face_cap, F);
            f = m->face_count - 1;
        }
        if (f >= 0) m->faces[f].smooth = lx_maxi(vals[1], 0);
    } else if (!strcmp(field, "bevel")) {
        LxForgeBevel b;
        int used = 0;
        for (const char *p = value; sscanf(p, "%d %d %f%n", &b.a, &b.b, &b.amount, &used) == 3; p += used)
            if (b.a >= 0 && b.b >= 0 && b.a < m->point_count && b.b < m->point_count && b.amount > 0) lx_forge_bevel_put(m, b.a, b.b, b.amount);
    } else if (!strcmp(field, "uv") && m->face_count) {
        LxForgeFace *F = &m->faces[m->face_count - 1];
        sscanf(value, "%f %f %f %f %f", &F->uv_scale.x, &F->uv_scale.y, &F->uv_offset.x, &F->uv_offset.y, &F->uv_rotation);
    }
}

/* ================================================================ meshes */
static uint64_t fnv(uint64_t h, const void *p, size_t n) {
    const uint8_t *b = p;
    for (size_t i = 0; i < n; i++) { h ^= b[i]; h *= 1099511628211ull; }
    return h;
}
static uint64_t data_hash(const LxForgeMesh *m) {
    uint64_t h = 1469598103934665603ull;
    h = fnv(h, &m->point_count, sizeof(int));
    h = fnv(h, &m->face_count, sizeof(int));
    if (m->point_count) h = fnv(h, m->points, sizeof(LxVec3) * (size_t)m->point_count);
    for (int f = 0; f < m->face_count; f++) {
        const LxForgeFace *F = &m->faces[f];
        h = fnv(h, &F->count, sizeof(int));
        h = fnv(h, &F->material, sizeof(int) * 2);
        h = fnv(h, &F->uv_scale, sizeof(float) * 5);
        h = fnv(h, FC(m, f), sizeof(int) * (size_t)F->count);
    }
    if (m->bevel_count) h = fnv(h, m->bevels, sizeof(LxForgeBevel) * (size_t)m->bevel_count);
    return h;
}

/* texture coordinates: each face is projected along the axis it faces most (like a box around it), in metres, so
 * textures meet across faces that turn a corner and keep their size however the mesh is stretched */
static LxVec2 face_uv(const LxForgeFace *F, LxVec3 n, LxVec3 p) {
    float ax = fabsf(n.x), ay = fabsf(n.y), az = fabsf(n.z);
    LxVec2 uv;
    if (ay >= ax && ay >= az) uv = lx_v2(p.x, n.y > 0 ? -p.z : p.z);
    else if (ax >= az) uv = lx_v2(n.x > 0 ? -p.z : p.z, p.y);
    else uv = lx_v2(n.z > 0 ? p.x : -p.x, p.y);
    if (F->uv_rotation != 0) {
        float a = F->uv_rotation * LX_DEG2RAD, c = cosf(a), s = sinf(a);
        uv = lx_v2(uv.x * c - uv.y * s, uv.x * s + uv.y * c);
    }
    uv.x = uv.x * F->uv_scale.x + F->uv_offset.x;
    uv.y = uv.y * F->uv_scale.y + F->uv_offset.y;
    uv.y = -uv.y;   /* images run down from their top row */
    return uv;
}

static LxMesh *build_slot(const LxForgeMesh *m, int slot, const LxVec3 *fn, const int *pf_start, const int *pf, bool full, uint32_t uid) {
    int vc = 0, ic = 0;
    for (int f = 0; f < m->face_count; f++)
        if (m->faces[f].material == slot) { vc += m->faces[f].count; ic += lx_maxi(m->faces[f].count - 2, 0) * 3; }
    if (!vc && slot) return NULL;
    LxVertex *v = lx_calloc((size_t)lx_maxi(vc, 3), sizeof(LxVertex));
    uint32_t *idx = lx_alloc(sizeof(uint32_t) * (size_t)lx_maxi(ic, 3));
    int nv = 0, ni = 0;
    int tmp_small[3 * 62], *tri = tmp_small;
    for (int f = 0; f < m->face_count; f++) {
        const LxForgeFace *F = &m->faces[f];
        if (F->material != slot || F->count < 3) continue;
        const int *c = FC(m, f);
        int base = nv;
        for (int i = 0; i < F->count; i++) {
            LxVec3 p = m->points[c[i]], n = fn[f];
            if (F->smooth) {   /* the faces round this point in the same smoothing group share a normal */
                LxVec3 sum = lx_v3(0, 0, 0);
                for (int k = pf_start[c[i]]; k < pf_start[c[i] + 1]; k++)
                    if (m->faces[pf[k]].smooth == F->smooth) sum = lx_add3(sum, fn[pf[k]]);
                float l = lx_len3(sum);
                if (l > 1e-6f) n = lx_scale3(sum, 1.0f / l);
            }
            LxVec2 uv = face_uv(F, fn[f], p);
            LxVertex *vx = &v[nv++];
            vx->px = p.x; vx->py = p.y; vx->pz = p.z;
            vx->nx = n.x; vx->ny = n.y; vx->nz = n.z;
            vx->u = uv.x; vx->v = uv.y;
        }
        int need = (F->count - 2) * 3;
        if (need > (int)(sizeof tmp_small / sizeof tmp_small[0])) tri = lx_alloc(sizeof(int) * (size_t)need);
        int t = lx_forge_triangulate(m, f, tri);
        for (int k = 0; k < t * 3; k++) idx[ni++] = (uint32_t)(base + tri[k]);
        if (tri != tmp_small) { lx_free(tri); tri = tmp_small; }
    }
    if (!ni) {   /* every face is in another slot: a speck nothing sees, so slot 0 still has a mesh */
        memset(v, 0, sizeof(LxVertex) * 3);
        v[0].ny = v[1].ny = v[2].ny = 1;
        nv = 3;
        idx[0] = 0; idx[1] = 1; idx[2] = 2;
        ni = 3;
    }
    char ref[64];
    snprintf(ref, sizeof ref, "forge:%u/%d", uid, slot);
    LxMesh *mesh = lx_mesh_create(v, nv, idx, ni, ref);
    lx_free(v);
    lx_free(idx);
    if (full && ni > 3) lx_mesh_unwrap_lightmap(mesh);   /* lightmap UVs, and the levels of detail */
    mesh->version = ++g_version;
    return mesh;
}

/* a building being worked on inside: drawn (only drawn) without the storeys and ceiling over that one */
static uint32_t g_inside_uid;
static int g_inside_level = -1;
void lx_forge_show_inside(uint32_t uid, int level) {
    g_inside_uid = level >= 0 ? uid : 0;
    g_inside_level = level;
}
static bool drawn_open(const LxForgeMesh *m) { return g_inside_uid && m->uid == g_inside_uid && m->plan && !m->modelled && m->shape.shape == LX_FORGE_BUILDING; }

static void build(const LxForgeMesh *m, Built *b, bool full) {
    if (drawn_open(m)) {
        LxForgeMesh open;
        memset(&open, 0, sizeof open);
        lx_forge_build_plan_view(&open, m->plan, LX_FORGE_SHOW_INSIDE, g_inside_level);
        open.uid = m->uid;
        build(&open, b, full);
        lx_forge_free_data(&open);
        return;
    }
    if (m->bevel_count) {   /* what's drawn has its bevels cut in */
        LxForgeMesh cut;
        memset(&cut, 0, sizeof cut);
        lx_forge_bevelled(m, &cut);
        cut.uid = m->uid;
        build(&cut, b, full);
        lx_forge_free_data(&cut);
        return;
    }
    LxVec3 *fn = lx_alloc(sizeof(LxVec3) * (size_t)(m->face_count + 1));
    for (int f = 0; f < m->face_count; f++) fn[f] = lx_forge_face_normal(m, f);
    /* the faces round each point, for smoothing groups */
    int *pf_start = lx_calloc((size_t)m->point_count + 2, sizeof(int));
    for (int i = 0; i < m->corner_count; i++)
        if (m->corners[i] >= 0 && m->corners[i] < m->point_count) pf_start[m->corners[i] + 1]++;
    for (int p = 0; p < m->point_count; p++) pf_start[p + 1] += pf_start[p];
    int *fill = lx_alloc(sizeof(int) * (size_t)(m->point_count + 1)), *pf = lx_alloc(sizeof(int) * (size_t)(m->corner_count + 1));
    memcpy(fill, pf_start, sizeof(int) * (size_t)(m->point_count + 1));
    for (int f = 0; f < m->face_count; f++)
        for (int i = 0; i < m->faces[f].count; i++) {
            int p = FC(m, f)[i];
            if (p >= 0 && p < m->point_count) pf[fill[p]++] = f;
        }
    for (int k = 0; k < LX_FORGE_MATERIALS; k++) {
        LxMesh *old = b->mesh[k];
        b->mesh[k] = build_slot(m, k, fn, pf_start, pf, full, m->uid);
        if (old) lx_mesh_destroy(old);
    }
    lx_free(fn);
    lx_free(pf_start);
    lx_free(fill);
    lx_free(pf);
    b->built = true;
}

static void sync_parts(LxScene *s, LxEntity e, Built *b) {
    for (int k = 1; k < LX_FORGE_MATERIALS; k++) {
        if (!b->mesh[k]) {
            if (b->part[k] && lx_entity_valid(s, b->part[k])) lx_entity_destroy(s, b->part[k]);
            b->part[k] = 0;
            continue;
        }
        if (!b->part[k] || !lx_entity_valid(s, b->part[k])) {
            char name[32];
            snprintf(name, sizeof name, "Forge Part %d", k);
            b->part[k] = lx_entity_create(s, name);
            lx_entity_set_parent(s, b->part[k], e);
            lx_entity_data(s, b->part[k])->generated = LX_GEN_FORGE_PART;
        }
        LxEntityData *d = lx_entity_data(s, e), *p = lx_entity_data(s, b->part[k]);
        const LxForgeMesh *m = d->forge;
        p->position = lx_v3(0, 0, 0);
        p->scale = lx_v3(1, 1, 1);
        p->rotation = lx_quat_identity();
        p->euler = lx_v3(0, 0, 0);
        p->layer = d->layer;
        lx_strcpy(p->tag, sizeof p->tag, d->tag);
        p->comps |= LX_COMP_MESH;
        if (strcmp(p->mesh.mesh, b->mesh[k]->ref) || p->mesh.static_geometry != d->mesh.static_geometry) s->static_version++;
        lx_strcpy(p->mesh.mesh, sizeof p->mesh.mesh, b->mesh[k]->ref);
        lx_strcpy(p->mesh.material, sizeof p->mesh.material, m->materials[k][0] ? m->materials[k] : "builtin:default");
        p->mesh.cast_shadows = d->mesh.cast_shadows;
        p->mesh.static_geometry = d->mesh.static_geometry;
        /* it collides when its object has a mesh collider */
        bool wants = (d->comps & LX_COMP_COLLIDER) && (d->collider.shape == LX_COLLIDER_MESH || lx_forge_is_building(m));
        if (wants) {
            LxCollider c = d->collider;
            c.center = lx_v3(0, 0, 0);
            c.shape = LX_COLLIDER_MESH;
            p->collider = c;
            p->comps |= LX_COMP_COLLIDER;
        } else p->comps &= ~(uint32_t)LX_COMP_COLLIDER;
    }
}

static void process(LxScene *s, LxEntity e) {
    LxEntityData *d = lx_entity_data(s, e);
    if (!d || !d->forge) return;
    LxForgeMesh *m = d->forge;
    if (!m->uid) m->uid = g_uid++;
    if (m->material_count < 1) m->material_count = 1;
    if (m->shape.shape == LX_FORGE_BUILDING && m->plan && !m->modelled && !m->face_count) lx_forge_build_plan(m);   /* just loaded */
    Built *b = built_get(m->uid, s);
    b->seen = true;
    uint64_t h = data_hash(m);
    if (drawn_open(m)) h = fnv(h, &g_inside_level, sizeof g_inside_level);
    bool rebuild = false, full = false;
    if (!b->built) rebuild = full = true;
    else if (h != b->hash) rebuild = true;   /* quick, while it's being changed */
    else if (b->draft && ++b->quiet >= SETTLE_UPDATES) rebuild = full = true;
    if (rebuild) {
        build(m, b, full);
        b->hash = h;
        b->draft = !full;
        b->quiet = 0;
        if (full) lx_scene_mark_static_dirty(s);
    }
    /* slot 0 is the object's own Mesh Renderer: its material is slot 0's */
    d = lx_entity_data(s, e);
    if (!(d->comps & LX_COMP_MESH)) {
        lx_add_mesh(s, e, b->mesh[0]->ref, "builtin:default");
        d = lx_entity_data(s, e);
    }
    if (strcmp(d->mesh.mesh, b->mesh[0]->ref)) {
        lx_strcpy(d->mesh.mesh, sizeof d->mesh.mesh, b->mesh[0]->ref);
        s->static_version++;
    }
    lx_strcpy(m->materials[0], LX_REF_MAX, d->mesh.material);
    sync_parts(s, e, b);
}

void lx_forge_update(LxScene *s) {
    if (!s) return;
    for (int i = 0; i < g_nbuilt; i++)
        if (g_built[i].used && g_built[i].scene == s) g_built[i].seen = false;
    for (int i = 1; i < s->count; i++) {
        LxEntityData *d = &s->entities[i];
        if (!d->alive || d->generated || !(d->comps & LX_COMP_FORGE) || !d->forge) continue;
        process(s, lx_entity_make((uint32_t)i, d->generation & ((1u << (32 - LX_INDEX_BITS)) - 1u)));
    }
    for (int i = 0; i < g_nbuilt; i++)
        if (g_built[i].used && g_built[i].scene == s && !g_built[i].seen) built_release(&g_built[i], true);
}

void lx_forge_changed(LxScene *s, LxEntity e) {
    if (!s) return;
    if (!e) { lx_forge_update(s); return; }
    process(s, e);
}

LxMesh *lx_forge_mesh_ref(const char *ref) {
    unsigned uid = 0;
    int slot = 0;
    if (sscanf(ref, "forge:%u/%d", &uid, &slot) != 2 || slot < 0 || slot >= LX_FORGE_MATERIALS) return NULL;
    Built *b = built_find(uid);
    return b ? b->mesh[slot] : NULL;
}

/* ================================================================ making one */
LxForgeMesh *lx_add_forge(LxScene *s, LxEntity e, LxForgeShape shape) {
    LxForgeMesh *m = lx_forge_component_ensure(s, e);
    if (!m) return NULL;
    LxForgeShapeDesc d;
    lx_forge_shape_defaults(&d, shape);
    lx_forge_make_shape(m, &d);
    process(s, e);
    return lx_get_forge(s, e);
}

LxEntity lx_spawn_forge(LxScene *s, LxForgeShape shape, const char *name, LxVec3 pos) {
    LxEntity e = lx_entity_create(s, name && name[0] ? name : lx_forge_shape_name(shape));
    lx_entity_set_position(s, e, pos);
    lx_add_forge(s, e, shape);
    lx_add_collider(s, e, LX_COLLIDER_MESH);
    if (shape == LX_FORGE_BUILDING) lx_strcpy(lx_get_mesh(s, e)->material, LX_REF_MAX, "builtin:concrete");   /* its outside walls */
    return e;
}
