/* Particle Systems in the editor: the preset picker (every effect as a moving picture) and the Inspector section. */
#include "editor.h"
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* ======================================================================
 *  photographs of presets: a small stage with a floor, one effect at a time
 * ====================================================================== */
static LxScene *g_stage;
static LxEntity g_actor;
static int g_acting = -1;
static LxEntity g_sun, g_posts;

static LxScene *stage(void) {
    if (g_stage) return g_stage;
    LxScene *s = g_stage = lx_scene_create("Effects");
    LxEnvironment *env = lx_scene_environment(s);
    env->sky_zenith = lx_v3(0.050f, 0.056f, 0.072f);
    env->sky_horizon = lx_v3(0.045f, 0.050f, 0.062f);
    env->ground_color = lx_v3(0.05f, 0.05f, 0.055f);
    env->ambient_intensity = 1;
    env->fog_density = 0;
    LxEntity sun = g_sun = lx_entity_create(s, "Sun");
    LxLight *l = lx_add_light(s, sun, LX_LIGHT_DIRECTIONAL);
    l->intensity = 0.55f;
    l->color = lx_v3(1, 0.95f, 0.88f);
    l->cast_shadows = false;
    l->contribute_gi = false;
    lx_entity_set_euler(s, sun, lx_v3(-42, 145, 0));
    LxEntity floor = lx_spawn_primitive(s, LX_PRIM_PLANE, "Floor", lx_v3(0, 0, 0));
    lx_entity_set_scale(s, floor, lx_v3(900, 1, 900));
    LxMaterial *fm = lx_asset_material("builtin:fxfloor");
    fm->albedo = lx_v4(0.085f, 0.082f, 0.080f, 1);
    fm->roughness = 0.62f;
    LxMeshRenderer *mr = lx_get_mesh(s, floor);
    if (mr) lx_strcpy(mr->material, sizeof mr->material, "builtin:fxfloor");
    g_posts = lx_entity_create(s, "Posts");   /* only behind haze: bent air needs something to bend */
    for (int i = 0; i < 9; i++) {
        LxEntity b = lx_spawn_primitive(s, LX_PRIM_CUBE, "Post", lx_v3(((float)i - 4) * 0.42f, 1.0f, 1.3f));
        lx_entity_set_scale(s, b, lx_v3(0.13f, 2, 0.13f));
        LxMeshRenderer *pm = lx_get_mesh(s, b);
        if (pm) lx_strcpy(pm->material, sizeof pm->material, i % 2 ? "builtin:red" : "builtin:white");
        lx_entity_set_parent(s, b, g_posts);
    }
    g_actor = lx_entity_create(s, "Effect");
    lx_add_particles(s, g_actor, NULL);
    g_acting = -1;
    return s;
}

/* one preset at one moment, onto a picture */
static void photograph(int preset, float at, LxRenderTarget *rt, int w, int h) {
    LxScene *s = stage();
    LxParticles *p = lx_get_particles(s, g_actor);
    LxEntityData *d = lx_entity_data(s, g_actor);
    if (!p || !d) return;
    if (g_acting != preset) { lx_particles_use_preset(p, lx_particle_preset_name(preset)); g_acting = preset; }
    /* what shines is photographed in the dark, what's lit in the light */
    const char *g = lx_particle_preset_group(preset);
    bool shines = !strcmp(g, "Fire") || !strcmp(g, "Magic") || !strcmp(g, "Explosions") || !strcmp(g, "Celebration") || !strcmp(g, "Sparks & Machines") || !strcmp(g, "Basics") || !strcmp(lx_particle_preset_name(preset), "Fireflies") || !strcmp(lx_particle_preset_name(preset), "Pollen");
    static const char *const LIT[] = {"Mushroom Cloud", "Mine Blast", "Debris Burst", "Shock Wave", "Confetti", "Puff", "Bubbles", "Drip"};
    for (size_t i = 0; i < sizeof LIT / sizeof LIT[0]; i++) if (!strcmp(lx_particle_preset_name(preset), LIT[i])) shines = false;
    lx_entity_set_active(s, g_posts, !strcmp(lx_particle_preset_name(preset), "Heat Haze"));
    LxLight *sun = lx_get_light(s, g_sun);
    if (sun) sun->intensity = shines ? 0.8f : 3.2f;
    LxEnvironment *env = lx_scene_environment(s);
    /* a studio backdrop: the floor melts into the sky, so no line crosses the picture like a title bar */
    LxVec3 back = shines ? lx_v3(0.0125f, 0.0135f, 0.0165f) : lx_v3(0.105f, 0.110f, 0.122f);
    env->sky_zenith = env->sky_horizon = back;
    env->ground_color = lx_scale3(back, 0.6f);
    env->fog_color = lx_scale3(back, 1.6f);   /* as bright as the sky is drawn */
    float across, when_unused;
    lx_particle_preset_picture(preset, &across, &when_unused);
    env->fog_density = 0.42f / lx_maxf(across, 0.05f);
    if (!rt) return;
    p->playing = p->remove_when_done = true;   /* the picture sets the time, not the clock */
    p->stop_time = -1;
    p->time = at;
    d->fx_run->ready = false;
    float m, when;
    lx_particle_preset_picture(preset, &m, &when);
    float lift = lx_particle_preset_lift(preset) * m;
    int aims = lx_particle_preset_aims(preset);
    lx_entity_set_position(s, g_actor, lx_v3(0, lift, 0));
    lx_entity_set_euler(s, g_actor, lx_v3(0, aims ? 90.0f * (float)aims : 0, 0));
    float aspect = (float)w / (float)h, fov = 34.0f * LX_DEG2RAD, dist = m * 0.5f / tanf(fov * 0.5f) * 1.04f;
    LxVec3 look = lx_v3(aims ? m * -0.40f : 0, m * 0.42f, 0);
    LxRenderView v;
    memset(&v, 0, sizeof v);
    v.eye = lx_add3(look, lx_scale3(lx_norm3(lx_v3(0.0f, 0.24f, -1)), dist));
    v.view = lx_mat4_look_at(v.eye, look, lx_v3(0, 1, 0));
    v.near_clip = dist * 0.02f;
    v.far_clip = dist * 12;
    v.proj = lx_mat4_perspective(fov, aspect, v.near_clip, v.far_clip);
    v.width = w;
    v.height = h;
    v.clear_color = lx_v4(0.1f, 0.1f, 0.12f, 1);
    lx_renderer_set_preview(true);
    lx_render_scene(s, &v, rt);
    lx_renderer_set_preview(false);
}

/* ---- screenshots for checking: a sheet of presets ---- */
static LxRenderTarget *g_sheet[16];
static int g_sheet_from = -1, g_sheet_cols, g_sheet_n;
static float g_sheet_time;
static void sheet_draw(UiNode *n, UiCtx *ui) {
    int rows = (g_sheet_n + g_sheet_cols - 1) / g_sheet_cols;
    float w = n->cw / (float)g_sheet_cols, h = n->ch / (float)rows;
    for (int i = 0; i < g_sheet_n; i++) {
        float x = n->x + w * (float)(i % g_sheet_cols), y = n->y + h * (float)(i / g_sheet_cols);
        if (g_sheet[i]) ui_draw_image(ui, lx_render_target_texture(g_sheet[i]), x + 1, y + 24, w - 2, h - 26);
        ui_draw_text(ui, UI_FONT_BOLD, x + 6, y + 4, lx_particle_preset_name(g_sheet_time > 0 ? g_sheet_from : g_sheet_from + i), UI_HEX(0xffffff));
    }
}
void ed_particles_sheet(const char *spec) {   /* "<first>,<columns>,<how many>[,<seconds apart>]": with seconds, one preset over time */
    sscanf(spec, "%d,%d,%d,%f", &g_sheet_from, &g_sheet_cols, &g_sheet_n, &g_sheet_time);
    g_sheet_n = lx_clampi(g_sheet_n, 1, 16);
    g_sheet_cols = lx_clampi(g_sheet_cols, 1, 8);
    UiNode *w = ui_window(ED.ui, "Effects", 0, 0, 1590, 930);
    UiNode *c = ui_box(ED.ui, w, UI_COL);
    c->grow = 1;
    c->on_draw = sheet_draw;
}
static bool sheet_render(void) {
    if (g_sheet_from < 0) return false;
    static int next;
    for (int k = 0; k < 2 && lx_renderer_can_draw_view(); k++) {
        int i = next++ % g_sheet_n, w = 1580 / g_sheet_cols, rows = (g_sheet_n + g_sheet_cols - 1) / g_sheet_cols, h = 880 / rows - 26;
        if (!g_sheet[i]) g_sheet[i] = lx_render_target_create(w, h);
        float m, at;
        int preset = g_sheet_time > 0 ? g_sheet_from : g_sheet_from + i;
        if (preset >= lx_particle_preset_count()) continue;
        lx_particle_preset_picture(preset, &m, &at);
        photograph(preset, g_sheet_time > 0 ? g_sheet_time * (float)(i + 1) : at, g_sheet[i], w, h);
    }
    return true;
}

/* ======================================================================
 *  moving pictures for the picker and the Inspector: a pool of them, given to whatever is on screen
 * ====================================================================== */
#define PICS 30
#define PIC_W 200
#define PIC_H 126
typedef struct Pic { int preset; bool done; uint64_t used; LxRenderTarget *rt; } Pic;   /* preset + 1; 0 = free */
static Pic g_pic[PICS];
static uint64_t g_pic_clock;
static int g_lively = -1;          /* the one under the mouse plays */
static double g_lively_from;

static uint32_t pic_get(int preset) {
    Pic *old = &g_pic[0];
    for (int i = 0; i < PICS; i++) {
        if (g_pic[i].preset == preset + 1) {
            g_pic[i].used = ++g_pic_clock;
            return g_pic[i].done ? lx_render_target_texture(g_pic[i].rt) : 0;
        }
        if (g_pic[i].used < old->used) old = &g_pic[i];
    }
    old->preset = preset + 1;
    old->done = false;
    old->used = ++g_pic_clock;
    return 0;
}
static void pic_draw(Pic *k, float at) {
    if (!k->rt) k->rt = lx_render_target_create(PIC_W, PIC_H);
    photograph(k->preset - 1, at, k->rt, PIC_W, PIC_H);
    k->done = true;
}
static void pics_render(void) {
    bool drawn = false;
    if (g_lively >= 0 && lx_renderer_can_draw_view())
        for (int i = 0; i < PICS; i++)
            if (g_pic[i].preset == g_lively + 1) {
                float m, at, t = (float)(lx_time() - g_lively_from);
                lx_particle_preset_picture(g_lively, &m, &at);
                photograph(g_lively, 0, NULL, 0, 0);   /* on stage, to ask how long it plays */
                float len = lx_particles_length(lx_get_particles(stage(), g_actor));
                pic_draw(&g_pic[i], len > 0 ? fmodf(t, len + 0.4f) : at + t);
                drawn = true;
            }
    static int was = -1;   /* what stopped playing goes back to its best moment */
    if (was >= 0 && was != g_lively) for (int i = 0; i < PICS; i++) if (g_pic[i].preset == was + 1) g_pic[i].done = false;
    was = g_lively;
    g_lively = -1;         /* its tile says so again every frame */
    if (drawn || !lx_renderer_can_draw_view()) return;
    Pic *next = NULL;
    for (int i = 0; i < PICS; i++) if (g_pic[i].preset && !g_pic[i].done && (!next || g_pic[i].used > next->used)) next = &g_pic[i];
    if (!next) return;
    float m, at;
    lx_particle_preset_picture(next->preset - 1, &m, &at);
    pic_draw(next, at);
}
static void play_pic(int preset) {
    static int last = -1;
    static double seen;
    double now = lx_time();
    if (last != preset || now - seen > 0.3) g_lively_from = now;
    last = preset;
    seen = now;
    g_lively = preset;
}

void ed_particles_render(void) {   /* inside the frame, after the editor's own views */
    if (sheet_render()) return;
    pics_render();
}
void ed_particles_shutdown(void) {
    for (int i = 0; i < 16; i++) if (g_sheet[i]) { lx_render_target_destroy(g_sheet[i]); g_sheet[i] = NULL; }
    for (int i = 0; i < PICS; i++) if (g_pic[i].rt) lx_render_target_destroy(g_pic[i].rt);
    memset(g_pic, 0, sizeof g_pic);
    if (g_stage) lx_scene_destroy(g_stage);
    g_stage = NULL;
    g_acting = -1;
}

/* ======================================================================
 *  the preset picker
 * ====================================================================== */
#define GROUPS 24
static struct {
    LxEntity target;
    int sel;
    const char *group;         /* NULL = every group */
    char search[64];
    UiNode *grid, *about, *use, *status, *groups;
} K;

static int layers_of(int preset) {
    static uint8_t n[256];
    if (preset < 0 || preset >= 256) return 1;
    if (!n[preset]) {
        LxParticles *p = lx_calloc(1, sizeof *p);
        lx_particle_preset_build(preset, p);
        n[preset] = (uint8_t)p->count;
        lx_free(p);
    }
    return n[preset];
}
static int preset_index(const char *name) {
    for (int i = 0; i < lx_particle_preset_count(); i++) if (!strcmp(lx_particle_preset_name(i), name)) return i;
    return -1;
}
static bool found(int i) {
    if (K.group && strcmp(K.group, lx_particle_preset_group(i))) return false;
    if (!K.search[0]) return true;
    char a[256], b[64];
    snprintf(a, sizeof a, "%s %s %s", lx_particle_preset_name(i), lx_particle_preset_group(i), lx_particle_preset_about(i));
    lx_strcpy(b, sizeof b, K.search);
    for (char *c = a; *c; c++) if (*c >= 'A' && *c <= 'Z') *c = (char)(*c + 32);
    for (char *c = b; *c; c++) if (*c >= 'A' && *c <= 'Z') *c = (char)(*c + 32);
    return strstr(a, b) != NULL;
}
static void use_preset(LxEntity e, int i) {
    LxParticles *p = lx_get_particles(ED.scene, e);
    if (!p || i < 0) return;
    LxEntityData *d = lx_entity_data(ED.scene, e);
    const char *name = lx_particle_preset_name(i);
    if (!strcmp(d->name, p->preset) || !strcmp(d->name, "Particle System")) lx_strcpy(d->name, sizeof d->name, name);   /* it was named after the old one */
    lx_particles_use_preset(p, name);
    lx_particles_play(ED.scene, e);
    ED.inspector_dirty = true;
    ED.hierarchy_hash = 0;
    ed_mark_changed();
    ed_commit();
}
static void k_footer(void) {
    if (K.about) {
        if (K.sel >= 0) ui_set_text(K.about, "%s  ·  %s", lx_particle_preset_name(K.sel), lx_particle_preset_about(K.sel));
        else ui_set_text(K.about, "Point at an effect to see it move");
    }
    if (K.use) K.use->disabled = K.sel < 0;
}
static void k_use(UiNode *n) {
    LX_UNUSED(n);
    LxEntity e = K.target;
    int i = K.sel;
    ui_close_modal(ED.ui);
    use_preset(e, i);
}
static void k_cancel(UiNode *n) { LX_UNUSED(n); ui_close_modal(ED.ui); }
static void k_tile(UiNode *n) {
    K.sel = (int)n->tag;
    for (UiNode *c = K.grid ? K.grid->first : NULL; c; c = c->next) c->selected = c->tag == n->tag;
    k_footer();
}
static void k_tile2(UiNode *n) { k_tile(n); k_use(n); }
static void k_tile_frame(UiNode *n) {
    if (!K.grid) return;
    static bool scrolled;
    if (!scrolled && K.grid->scroll_max > 0 && getenv("LUXORA_FX_SCROLL")) { scrolled = true; K.grid->scroll_pos = (float)atof(getenv("LUXORA_FX_SCROLL")); }   /* screenshots */
    UiNode *img = n->first;
    if (n->y + n->ch < K.grid->y || n->y > K.grid->y + K.grid->ch) return;   /* scrolled out of sight: no picture needed */
    uint32_t t = pic_get((int)n->tag);
    if (t) { img->texture = t; img->tex_aspect = (float)PIC_W / PIC_H; }
    else img->texture = 0;
    if (ui_is_inside(ED.ui, n) && ui_is_inside(ED.ui, K.grid)) play_pic((int)n->tag);
}
static void k_dots(UiNode *n, UiCtx *ui) {   /* how many layers: from simple to complex */
    float s = ui_scale(ui), r = 2.2f * s, x = n->x + n->cw - 7 * s;
    for (int i = (int)n->tag - 1; i >= 0; i--, x -= 6.5f * s) ui_draw_circle(ui, x, n->y + n->ch * 0.5f, r, ui_theme(ui)->accent, 10);
}
static void k_build(void) {
    UiCtx *ui = ED.ui;
    const UiTheme *th = ui_theme(ui);
    if (!K.grid) return;
    ui_clear(ui, K.grid);
    K.grid->scroll_pos = 0;
    int shown = 0, total = lx_particle_preset_count();
    /* the groups in their order; in each, the simplest first */
    const char *groups[GROUPS];
    int gn = 0;
    for (int i = 0; i < total; i++) {
        bool have = false;
        for (int g = 0; g < gn; g++) if (!strcmp(groups[g], lx_particle_preset_group(i))) have = true;
        if (!have && gn < GROUPS) groups[gn++] = lx_particle_preset_group(i);
    }
    for (int g = 0; g < gn; g++)
        for (int layers = 1; layers <= LX_PARTICLE_LAYERS; layers++)
            for (int i = 0; i < total; i++) {
                if (strcmp(groups[g], lx_particle_preset_group(i)) || layers_of(i) != layers || !found(i)) continue;
                UiNode *t = ui_box(ui, K.grid, UI_COL);
                t->w = 166;
                t->h = 132;
                ui_pad(t, 4, 4, 4, 4);
                t->gap = 3;
                t->radius = 7;
                t->bg_hover = th->hover;
                t->tag = i;
                t->selected = i == K.sel;
                t->on_click = k_tile;
                t->on_double_click = k_tile2;
                t->on_frame = k_tile_frame;
                snprintf(t->tooltip, sizeof t->tooltip, "%s\n%d layer%s", lx_particle_preset_about(i), layers, layers == 1 ? "" : "s");
                UiNode *img = ui_image(ui, t, 0);
                img->h = 100;
                img->bg = UI_HEX(0x1a1b1e);
                UiNode *row = ui_box(ui, t, UI_ROW);
                row->h = 20;
                UiNode *nm = ui_label(ui, row, lx_particle_preset_name(i));
                nm->grow = 1;
                nm->clip = true;
                UiNode *dots = ui_box(ui, row, UI_ROW);
                dots->w = 58;
                dots->tag = layers;
                dots->on_draw = k_dots;
                shown++;
            }
    if (!shown) {
        UiNode *m = ui_label(ui, K.grid, "No effect matches your search.");
        m->fg = th->text_dim;
        m->w = 400;
        m->h = 40;
    }
    if (K.status) ui_set_text(K.status, "%d effects", shown);
}
static void k_search(UiNode *n) { LX_UNUSED(n); k_build(); }
static void k_group(UiNode *n) {
    K.group = n->tag < 0 ? NULL : lx_particle_preset_group((int)n->tag);
    for (UiNode *c = K.groups ? K.groups->first : NULL; c; c = c->next) c->selected = c == n;
    k_build();
}
static void k_group_btn(const char *name, int count, int tag, UiIcon icon) {
    UiNode *b = ui_box(ED.ui, K.groups, UI_ROW);
    b->h = 28;
    b->radius = 5;
    ui_pad(b, 10, 0, 8, 0);
    b->cross_align = UI_ALIGN_CENTER;
    b->bg_hover = ui_theme(ED.ui)->hover;
    b->on_click = k_group;
    b->tag = tag;
    b->selected = tag < 0;
    UiNode *l = ui_label(ED.ui, b, name);
    l->grow = 1;
    l->icon = icon;
    UiNode *c = ui_label(ED.ui, b, "");
    ui_set_text(c, "%d", count);
    c->font = UI_FONT_SMALL;
    c->fg = ui_theme(ED.ui)->text_dim;
    c->w = 22;
}
void ed_particles_pick(LxEntity e) {
    UiCtx *ui = ED.ui;
    const UiTheme *th = ui_theme(ui);
    LxParticles *p = lx_get_particles(ED.scene, e);
    if (!p) return;
    memset(&K, 0, sizeof K);
    K.target = e;
    K.sel = preset_index(p->preset);
    UiNode *body = ui_modal(ui, "Choose An Effect", 1090, 690);
    if (!body) return;
    UiNode *bar = ui_box(ui, body, UI_ROW);
    bar->h = 30;
    bar->gap = 8;
    bar->cross_align = UI_ALIGN_CENTER;
    UiNode *sf = ui_textfield(ui, bar, K.search, sizeof K.search);
    sf->grow = 1;
    sf->h = 28;
    sf->icon = UI_ICON_SEARCH;
    lx_strcpy(sf->hint, sizeof sf->hint, "Search: fire, blood, magic, rain...");
    sf->on_change = k_search;
    K.status = ui_label(ui, bar, "");
    K.status->fg = th->text_dim;
    K.status->font = UI_FONT_SMALL;
    K.status->w = 80;
    ui_track(&K.status);
    UiNode *mid = ui_box(ui, body, UI_ROW);
    mid->grow = 1;
    mid->gap = 8;
    K.groups = ui_box(ui, mid, UI_COL);
    K.groups->w = 172;
    K.groups->gap = 2;
    ui_track(&K.groups);
    int total = lx_particle_preset_count();
    k_group_btn("All Effects", total, -1, UI_ICON_NONE);
    for (int i = 0; i < total; i++) {
        bool first = true;
        int n = 0;
        for (int j = 0; j < total; j++)
            if (!strcmp(lx_particle_preset_group(i), lx_particle_preset_group(j))) { n++; if (j < i) first = false; }
        if (first) k_group_btn(lx_particle_preset_group(i), n, i, UI_ICON_NONE);
    }
    UiNode *frame = ui_box(ui, mid, UI_COL);
    frame->grow = 1;
    frame->bg = th->panel_alt;
    frame->radius = 6;
    frame->border = th->border;
    ui_pad(frame, 6, 6, 6, 6);
    K.grid = ui_box(ui, frame, UI_ROW);
    K.grid->grow = 1;
    K.grid->wrap = true;
    K.grid->scroll = true;
    K.grid->gap = 5;
    ui_track(&K.grid);
    UiNode *foot = ui_box(ui, body, UI_ROW);
    foot->h = 34;
    foot->gap = 8;
    foot->cross_align = UI_ALIGN_CENTER;
    K.about = ui_label(ui, foot, "");
    K.about->grow = 1;
    K.about->clip = true;
    ui_track(&K.about);
    UiNode *cb = ui_button(ui, foot, "Cancel", k_cancel);
    cb->w = 100;
    K.use = ui_button(ui, foot, "Use This Effect", k_use);
    K.use->w = 150;
    K.use->bg = th->accent;
    K.use->bg_hover = th->accent_hover;
    K.use->fg = th->accent_text;
    ui_track(&K.use);
    k_build();
    k_footer();
}

/* ======================================================================
 *  the Inspector section
 * ====================================================================== */
static int g_open_layer = -1, g_tab = 3;
static LxEntity g_shown;

static LxParticles *subject(void) { return lx_get_particles(ED.scene, ED.inspector_entity); }
static void rebuilt(void) { ed_mark_changed(); ed_commit(); ED.inspector_dirty = true; }
static void again(void) { if (ED.play == ED_EDIT) lx_particles_play(ED.scene, ED.inspector_entity); }

static void b_pick(UiNode *n) { LX_UNUSED(n); ed_particles_pick(ED.inspector_entity); }
static void b_play(UiNode *n) { LX_UNUSED(n); lx_particles_play(ED.scene, ED.inspector_entity); }
static void b_stop(UiNode *n) { LX_UNUSED(n); lx_particles_stop(ED.scene, ED.inspector_entity, false); }
static void structural(UiNode *n) { LX_UNUSED(n); rebuilt(); }

static void picture_frame(UiNode *n) {
    LxParticles *p = subject();
    if (!p) return;
    int i = preset_index(p->preset);
    uint32_t t = i >= 0 ? pic_get(i) : 0;
    n->texture = t;
    n->tex_aspect = (float)PIC_W / PIC_H;
    if (i >= 0 && ui_is_inside(ED.ui, n->parent)) play_pic(i);
}
static UiNode *slider(UiNode *sec, const char *label, float *v, float lo, float hi, const char *tip) {
    UiNode *r = ed_prop_row(sec, label), *n = ui_slider(ED.ui, r, v, lo, hi);
    n->grow = 1;
    n->h = 22;
    n->on_change = ed_field_changed;
    lx_strcpy(n->tooltip, sizeof n->tooltip, tip);
    return n;
}
static UiNode *number(UiNode *sec, const char *label, float *v, float step, float lo, float hi, const char *tip) {
    UiNode *r = ed_prop_row(sec, label), *n = ui_number(ED.ui, r, v, step);
    n->grow = 1;
    n->h = 22;
    n->minv = lo;
    n->maxv = hi;
    n->on_change = ed_field_changed;
    lx_strcpy(n->tooltip, sizeof n->tooltip, tip);
    return n;
}
static UiNode *check(UiNode *sec, const char *label, bool *v, const char *tip) {
    UiNode *r = ed_prop_row(sec, label), *n = ui_checkbox(ED.ui, r, "", v);
    n->on_change = ed_field_changed;
    lx_strcpy(n->tooltip, sizeof n->tooltip, tip);
    return n;
}
/* the light's settings fade when there is no light */
static void light_frame(UiNode *n) { LxParticles *p = subject(); n->disabled = !p || !p->light_on; }

/* ---- one layer's settings, straight from the engine's table ---- */
static void field_frame(UiNode *n) {   /* a setting that does nothing here fades, and says why */
    LxParticles *p = subject();
    int layer = (int)(n->tag >> 8), k = (int)(n->tag & 255);
    if (!p || layer >= p->count) return;
    const LxParticleField *f = &LX_PARTICLE_FIELDS[k];
    const char *off = lx_particle_field_off(p, layer, f);
    if (n->disabled != (off != NULL)) {
        n->disabled = off != NULL;
        snprintf(n->tooltip, sizeof n->tooltip, "%s", off ? off : f->tip);
    }
}
static void burst_changed(UiNode *n) { ed_field_changed(n); again(); }

static const char *const *options_of(const LxParticleField *f, int *count) {   /* "A|B|C" once, for good */
    static struct { const LxParticleField *f; char text[256]; const char *o[24]; int n; } C[16];
    for (int i = 0; i < 16; i++) {
        if (C[i].f == f) { *count = C[i].n; return C[i].o; }
        if (C[i].f) continue;
        C[i].f = f;
        lx_strcpy(C[i].text, sizeof C[i].text, f->options);
        for (char *t = C[i].text; t && C[i].n < 24;) {
            C[i].o[C[i].n++] = t;
            t = strchr(t, '|');
            if (t) *t++ = 0;
        }
        *count = C[i].n;
        return C[i].o;
    }
    *count = 0;
    return NULL;
}
static const char *g_layer_names[LX_PARTICLE_LAYERS];

static void field_row(UiNode *parent, LxParticles *p, int layer, int k) {
    const LxParticleField *f = &LX_PARTICLE_FIELDS[k];
    void *at = (uint8_t *)&p->layers[layer] + f->offset;
    UiNode *row, *n = NULL;
    if (f->type == LX_PF_VEC3) {
        row = ed_vec3_row(parent, f->label, at, f->step, ed_field_changed);
        for (UiNode *c = row->first ? row->first->next : NULL; c; c = c->next) {
            c->minv = f->min;
            c->maxv = f->max;
            c->tag = (intptr_t)layer << 8 | k;
            lx_strcpy(c->tooltip, sizeof c->tooltip, f->tip);
            c->on_frame = field_frame;
            field_frame(c);
        }
        return;
    }
    row = ed_prop_row(parent, f->label);
    if (f->type == LX_PF_FLOAT) {
        n = f->min == 0 && f->max == 1 ? ui_slider(ED.ui, row, at, 0, 1) : ui_number(ED.ui, row, at, f->step);
        n->minv = f->min;
        n->maxv = f->max;
        n->precision = f->step < 0.01f ? 3 : 2;
    } else if (f->type == LX_PF_INT) {
        int c;
        const char *const *o = options_of(f, &c);
        if (!strcmp(f->key, "from_layer")) {   /* the layers by name */
            for (int i = 0; i < p->count; i++) g_layer_names[i] = p->layers[i].name;
            o = g_layer_names;
            c = p->count;
        }
        n = ui_dropdown(ED.ui, row, at, o, c);
    } else if (f->type == LX_PF_BOOL) n = ui_checkbox(ED.ui, row, "", at);
    else {
        n = ui_color(ED.ui, row, at, false);
        n->maxv = 1;
    }
    if (f->type != LX_PF_BOOL) n->grow = 1;
    n->h = 22;
    n->tag = (intptr_t)layer << 8 | k;
    n->on_change = f->group == 0 ? burst_changed : ed_field_changed;
    lx_strcpy(n->tooltip, sizeof n->tooltip, f->tip);
    n->on_frame = field_frame;
    field_frame(n);
}

static void l_open(UiNode *n) { g_open_layer = g_open_layer == (int)n->tag ? -1 : (int)n->tag; ED.inspector_dirty = true; }
static void l_tab(UiNode *n) { g_tab = (int)n->tag; ED.inspector_dirty = true; }
static void l_eye(UiNode *n) {
    LxParticles *p = subject();
    if (!p || n->tag >= p->count) return;
    p->layers[n->tag].on = !p->layers[n->tag].on;
    rebuilt();
}
static void swap_layers(LxParticles *p, int a, int b) {   /* those that come from them go on coming from them */
    LxParticleLayer t = p->layers[a];
    p->layers[a] = p->layers[b];
    p->layers[b] = t;
    for (int i = 0; i < p->count; i++) {
        int *f = &p->layers[i].from_layer;
        if (*f == a) *f = b;
        else if (*f == b) *f = a;
    }
}
static int g_menu_layer;
static void m_up(UiNode *n) {
    LxParticles *p = subject();
    int i = g_menu_layer, j = i + (int)n->tag;
    if (!p || i >= p->count || j < 0 || j >= p->count) return;
    swap_layers(p, i, j);
    if (g_open_layer == i) g_open_layer = j;
    else if (g_open_layer == j) g_open_layer = i;
    rebuilt();
}
static void m_copy(UiNode *n) {
    LX_UNUSED(n);
    LxParticles *p = subject();
    if (!p || g_menu_layer >= p->count || p->count >= LX_PARTICLE_LAYERS) return;
    p->layers[p->count] = p->layers[g_menu_layer];
    LxParticleLayer *l = &p->layers[p->count];
    char nm[48];
    snprintf(nm, sizeof nm, "%.24s Copy", l->name);
    lx_strcpy(l->name, sizeof l->name, nm);
    g_open_layer = p->count++;
    rebuilt();
}
static void m_remove(UiNode *n) {
    LX_UNUSED(n);
    LxParticles *p = subject();
    if (!p || g_menu_layer >= p->count) return;
    lx_particle_remove_layer(p, g_menu_layer);
    g_open_layer = -1;
    rebuilt();
}
static void l_menu(UiNode *n) {
    LxParticles *p = subject();
    if (!p) return;
    g_menu_layer = (int)n->tag;
    UiNode *m = ui_popup(ED.ui, n->x, n->y + n->ch, 170), *i;
    i = ui_menu_item(ED.ui, m, "Move Up", NULL, m_up);
    i->tag = -1;
    i->icon = UI_ICON_CHEVRON_UP;
    i->disabled = g_menu_layer == 0;
    i = ui_menu_item(ED.ui, m, "Move Down", NULL, m_up);
    i->tag = 1;
    i->icon = UI_ICON_CHEVRON_DOWN;
    i->disabled = g_menu_layer == p->count - 1;
    i = ui_menu_item(ED.ui, m, "Duplicate", NULL, m_copy);
    i->icon = UI_ICON_COPY;
    i->disabled = p->count >= LX_PARTICLE_LAYERS;
    if (i->disabled) snprintf(i->tooltip, sizeof i->tooltip, "An effect can have up to %d layers", LX_PARTICLE_LAYERS);
    ui_menu_separator(ED.ui, m);
    i = ui_menu_item(ED.ui, m, "Delete Layer", NULL, m_remove);
    i->icon = UI_ICON_TRASH;
}
static const char *const LOOKS[] = {"Glow", "Sparks", "Flames", "Smoke", "Liquid", "Debris", "Shapes", "Lightning", "Heat Haze"};
static const char *const LOOK_TIPS[] = {"Soft points of light", "Hot streaks that can bounce", "Fire that melts together into tongues", "Smoke, dust, steam and fog, lit by the scene",
    "Water, blood or slime that flows together", "Tumbling solid pieces", "Stars, rings, runes, leaves, snowflakes...", "Bolts and beams", "Bends the view behind it"};
static void a_add(UiNode *n) {
    LxParticles *p = subject();
    if (!p) return;
    int i = lx_particle_add_layer(p, (LxParticleLook)n->tag);
    if (i < 0) return;
    g_open_layer = i;
    g_tab = 3;
    rebuilt();
    again();
}
static void b_add(UiNode *n) {
    UiNode *m = ui_popup(ED.ui, n->x, n->y + n->ch, n->cw / ui_scale(ED.ui));
    for (int i = 0; i < LX_LOOK_COUNT; i++) {
        UiNode *it = ui_menu_item(ED.ui, m, LOOKS[i], NULL, a_add);
        it->tag = i;
        lx_strcpy(it->tooltip, sizeof it->tooltip, LOOK_TIPS[i]);
    }
}
static void swatch_draw(UiNode *n, UiCtx *ui) {   /* its colours from birth to death */
    LxParticles *p = subject();
    if (!p || n->tag >= p->count) return;
    const LxParticleLayer *l = &p->layers[n->tag];
    uint32_t c[3];
    const LxVec3 *v[3] = {&l->color, &l->color_mid, &l->color_end};
    for (int i = 0; i < 3; i++) c[i] = UI_RGBA((uint32_t)(255 * sqrtf(lx_clampf(v[i]->x, 0, 1))), (uint32_t)(255 * sqrtf(lx_clampf(v[i]->y, 0, 1))), (uint32_t)(255 * sqrtf(lx_clampf(v[i]->z, 0, 1))), 255);
    float h = n->ch * 0.62f, y = n->y + (n->ch - h) * 0.5f, w = n->cw * 0.5f;
    if (l->look == LX_LOOK_HAZE) { ui_draw_border(ui, n->x, y, n->cw, h, ui_theme(ui)->text_dim, 3, 1); return; }
    ui_draw_rect_gradient(ui, n->x, y, w, h, c[0], c[1], 0, true);
    ui_draw_rect_gradient(ui, n->x + w, y, w, h, c[1], c[2], 0, true);
}

void ed_particles_section(UiNode *sec, LxEntity e) {
    UiCtx *ui = ED.ui;
    const UiTheme *th = ui_theme(ui);
    LxParticles *p = lx_get_particles(ED.scene, e);
    if (!p) return;
    if (g_shown != e) { g_shown = e; g_open_layer = -1; }
    if (g_open_layer >= p->count) g_open_layer = -1;

    /* the preset: a moving picture and its name, click to choose another */
    UiNode *top = ui_box(ui, sec, UI_ROW);
    top->h = 72;
    top->gap = 10;
    top->radius = 6;
    top->bg = th->field;
    top->bg_hover = th->field_hover;
    top->border = th->border;
    top->cross_align = UI_ALIGN_CENTER;
    ui_pad(top, 4, 4, 8, 4);
    top->on_click = b_pick;
    lx_strcpy(top->tooltip, sizeof top->tooltip, "Choose from all the ready-made effects");
    UiNode *img = ui_image(ui, top, 0);
    img->w = 100;
    img->h = 63;
    img->on_frame = picture_frame;
    UiNode *txt = ui_box(ui, top, UI_COL);
    txt->grow = 1;
    txt->gap = 3;
    UiNode *nm = ui_label(ui, txt, p->preset[0] ? p->preset : "Your Own Effect");
    nm->font = UI_FONT_BOLD;
    nm->h = 20;
    UiNode *hint = ui_label(ui, txt, "");
    ui_set_text(hint, "Click to choose from %d effects", lx_particle_preset_count());
    hint->font = UI_FONT_SMALL;
    hint->fg = th->text_dim;
    hint->h = 16;

    UiNode *row = ui_box(ui, sec, UI_ROW);
    row->h = 28;
    row->gap = 6;
    UiNode *b = ui_button(ui, row, "Play Again", b_play);
    b->icon = UI_ICON_PLAY;
    b->grow = 1;
    b = ui_button(ui, row, "Stop", b_stop);
    b->icon = UI_ICON_STOP;
    b->grow = 1;
    lx_strcpy(b->tooltip, sizeof b->tooltip, "No new particles appear and the rest live out their lives, as when a script stops it");

    /* the big simple ones, over every layer */
    slider(sec, "Size", &p->size, 0.1f, 5, "Everything about it, bigger or smaller");
    slider(sec, "Amount", &p->amount, 0, 3, "More or fewer particles. Fewer is faster");
    slider(sec, "Speed", &p->speed, 0, 3, "Slow motion or fast forward");
    slider(sec, "Brightness", &p->brightness, 0, 4, "How strongly it shines, its light too");
    UiNode *tr = ed_prop_row(sec, "Tint"), *tc = ui_color(ui, tr, &p->tint.x, false);
    tc->grow = 1;
    tc->h = 22;
    tc->maxv = 1;
    tc->on_change = ed_field_changed;
    lx_strcpy(tc->tooltip, sizeof tc->tooltip, "Colours the whole effect: white leaves it as it is");
    check(sec, "Play On Start", &p->play_on_start, "Off: it waits for a script or a State Graph to play it");
    number(sec, "Repeat Every (s)", &p->repeat, 0.1f, 0, 3600, "The whole effect starts again every so many seconds. 0 = it plays through once (an endless one just runs on)");

    static bool open_light = false;
    UiNode *ls = ed_section(sec, UI_ICON_BULB, "Light It Throws", &open_light, NULL);
    check(ls, "On", &p->light_on, "It lights up the world around it. Up to 16 lights shine at once");
    UiNode *lr = ed_prop_row(ls, "Color"), *lc = ui_color(ui, lr, &p->light_color.x, false);
    lc->grow = 1;
    lc->h = 22;
    lc->maxv = 1;
    lc->on_change = ed_field_changed;
    lc->on_frame = light_frame;
    number(ls, "Intensity", &p->light_intensity, 0.1f, 0, 100000, "How bright")->on_frame = light_frame;
    number(ls, "Range", &p->light_range, 0.1f, 0.01f, 1000, "How far it reaches, metres")->on_frame = light_frame;
    slider(ls, "Flicker", &p->light_flicker, 0, 1, "Steady to restless, like fire")->on_frame = light_frame;
    number(ls, "Height", &p->light_height, 0.02f, -100, 100, "How far above the object it shines from, metres")->on_frame = light_frame;
    number(ls, "Flash Lasts (s)", &p->light_life, 0.05f, 0, 600, "A flash that dies away in so many seconds. 0 = it shines as long as the effect plays")->on_frame = light_frame;
    check(ls, "Shadows", &p->light_shadows, "It throws moving shadows. Lovely for a campfire; costs more, so keep it for the important ones")->on_frame = light_frame;

    /* the layers */
    UiNode *lh = ui_label(ui, sec, "");
    ui_set_text(lh, "Layers  %d / %d", p->count, LX_PARTICLE_LAYERS);
    lh->font = UI_FONT_BOLD;
    lh->h = 24;
    for (int i = 0; i < p->count; i++) {
        LxParticleLayer *l = &p->layers[i];
        bool open = i == g_open_layer;
        UiNode *card = ui_box(ui, sec, UI_COL);
        card->bg = th->panel_alt;
        card->border = open ? th->accent : th->border;
        card->radius = 6;
        card->gap = 3;
        ui_pad(card, 4, 3, 4, open ? 8 : 3);
        UiNode *h = ui_box(ui, card, UI_ROW);
        h->h = 28;
        h->gap = 6;
        h->radius = 5;
        h->bg_hover = th->hover;
        h->cross_align = UI_ALIGN_CENTER;
        h->on_click = l_open;
        h->tag = i;
        lx_strcpy(h->tooltip, sizeof h->tooltip, open ? "Close" : "Open its settings");
        UiNode *eye = ui_icon_button(ui, h, l->on ? UI_ICON_EYE : UI_ICON_EYE_OFF, l->on ? "Hide this layer" : "Show this layer", l_eye);
        eye->w = eye->h = 24;
        eye->tag = i;
        UiNode *sw = ui_box(ui, h, UI_ROW);
        sw->w = 30;
        sw->h = 24;
        sw->tag = i;
        sw->on_draw = swatch_draw;
        UiNode *ln = ui_label(ui, h, l->name);
        ln->grow = 1;
        ln->clip = true;
        if (!l->on) ln->fg = th->text_disabled;
        UiNode *kind = ui_label(ui, h, LOOKS[lx_clampi(l->look, 0, LX_LOOK_COUNT - 1)]);
        kind->font = UI_FONT_SMALL;
        kind->fg = th->text_dim;
        kind->w = 62;
        UiNode *mb = ui_icon_button(ui, h, UI_ICON_DOTS, "Move, duplicate or delete", l_menu);
        mb->w = mb->h = 24;
        mb->tag = i;
        if (!open) continue;
        UiNode *nr = ed_prop_row(card, "Name"), *nf = ui_textfield(ui, nr, l->name, sizeof l->name);
        nf->grow = 1;
        nf->h = 22;
        nf->on_change = structural;
        UiNode *kr = ed_prop_row(card, "Looks Like"), *kd = ui_dropdown(ui, kr, &l->look, LOOKS, LX_LOOK_COUNT);
        kd->grow = 1;
        kd->h = 22;
        kd->on_change = structural;
        lx_strcpy(kd->tooltip, sizeof kd->tooltip, LOOK_TIPS[lx_clampi(l->look, 0, LX_LOOK_COUNT - 1)]);
        static const char *const TABS[] = {"When", "Where", "Moves", "Looks"};
        UiNode *tabs = ui_box(ui, card, UI_ROW);
        tabs->h = 26;
        tabs->gap = 3;
        for (int t = 0; t < 4; t++) {
            UiNode *tb = ui_button(ui, tabs, TABS[t], l_tab);
            tb->grow = 1;
            tb->h = 24;
            tb->tag = t;
            if (t == g_tab) { tb->bg = th->accent; tb->bg_hover = th->accent_hover; tb->fg = th->accent_text; }
        }
        for (int k = 0; k < LX_PARTICLE_FIELD_COUNT; k++) if (LX_PARTICLE_FIELDS[k].group == g_tab) field_row(card, p, i, k);
    }
    UiNode *add = ui_button(ui, sec, "Add A Layer", b_add);
    add->icon = UI_ICON_PLUS;
    add->h = 28;
    if (p->count >= LX_PARTICLE_LAYERS) {
        add->disabled = true;
        snprintf(add->tooltip, sizeof add->tooltip, "An effect can have up to %d layers", LX_PARTICLE_LAYERS);
    }
}

LxEntity ed_particles_create(void) {
    LxEntity e = lx_entity_create(ED.scene, "Campfire");
    lx_add_particles(ED.scene, e, "Campfire");
    LxVec3 at = ed_spawn_point();
    lx_entity_set_position(ED.scene, e, lx_v3(at.x, 0, at.z));
    return e;
}
void ed_particles_open_layer(int layer) { g_shown = ED.selected; g_open_layer = layer; ED.inspector_dirty = true; }

void ed_particles_test(const char *what, const char *arg) {   /* the smoke test presses the buttons */
    if (!strcmp(what, "search")) { lx_strcpy(K.search, sizeof K.search, arg); k_build(); }
    else if (!strcmp(what, "use")) { K.sel = preset_index(arg); k_use(NULL); }
    else if (!strcmp(what, "remove")) { g_menu_layer = arg[0] - '0'; m_remove(NULL); }
    else if (!strcmp(what, "add")) { UiNode n; memset(&n, 0, sizeof n); n.tag = arg[0] - '0'; a_add(&n); }
    else if (!strcmp(what, "up")) { UiNode n; memset(&n, 0, sizeof n); n.tag = -1; g_menu_layer = g_open_layer; m_up(&n); }
}
