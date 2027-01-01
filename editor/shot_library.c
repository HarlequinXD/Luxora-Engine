/* The shot library: every shot preset as a moving picture, filmed on a small stage with two actors. */
#include "editor.h"
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* ======================================================================
 *  the stage: a street corner with somebody standing (or walking) in it
 * ====================================================================== */
enum { HEAD, CHEST, ARM_L, ARM_R, LEG_L, LEG_R, FORE_L, FORE_R, SHIN_L, SHIN_R, JOINTS };
typedef struct Actor { LxEntity root, joint[JOINTS]; } Actor;
static LxScene *g_stage;
static Actor g_ann, g_bob;
static LxEntity g_film, g_sun;
static int g_filming = -1;
static float g_length;

static void paint(const char *ref, float r, float g, float b, float rough) {
    LxMaterial *m = lx_asset_material(ref);
    if (!m) return;
    m->albedo = lx_v4(r, g, b, 1);
    m->roughness = rough;
}
static LxEntity block(LxScene *s, LxEntity parent, LxPrimitive shape, LxVec3 at, LxVec3 size, const char *mat) {
    LxEntity e = lx_spawn_primitive(s, shape, "Part", lx_v3(0, 0, 0));
    if (parent) lx_entity_set_parent(s, e, parent);
    lx_entity_set_position(s, e, at);
    lx_entity_set_scale(s, e, size);
    LxMeshRenderer *m = lx_get_mesh(s, e);
    if (m) lx_strcpy(m->material, sizeof m->material, mat);
    return e;
}
static LxEntity joint(LxScene *s, LxEntity parent, float x, float y, float z) {
    LxEntity e = lx_entity_create(s, "Joint");
    lx_entity_set_parent(s, e, parent);
    lx_entity_set_position(s, e, lx_v3(x, y, z));
    return e;
}
/* 1.8 m tall, feet at 0, facing +Z */
static Actor actor(LxScene *s, const char *name, const char *coat, const char *legs, const char *hair) {
    const char *skin = "builtin:shot_skin", *dark = "builtin:shot_dark";
    Actor a;
    a.root = lx_entity_create(s, name);
    a.joint[CHEST] = joint(s, a.root, 0, 0.94f, 0);
    LxEntity c = a.joint[CHEST];
    block(s, c, LX_PRIM_SPHERE, lx_v3(0, 0.04f, 0), lx_v3(0.33f, 0.28f, 0.24f), legs);
    block(s, c, LX_PRIM_SPHERE, lx_v3(0, 0.26f, 0), lx_v3(0.37f, 0.56f, 0.25f), coat);
    block(s, c, LX_PRIM_SPHERE, lx_v3(0, 0.43f, 0), lx_v3(0.46f, 0.24f, 0.25f), coat);
    block(s, c, LX_PRIM_CYLINDER, lx_v3(0, 0.56f, 0.005f), lx_v3(0.105f, 0.14f, 0.105f), skin);
    a.joint[HEAD] = joint(s, c, 0, 0.60f, 0);
    LxEntity h = a.joint[HEAD];
    block(s, h, LX_PRIM_SPHERE, lx_v3(0, 0.125f, 0.012f), lx_v3(0.185f, 0.245f, 0.21f), skin);
    block(s, h, LX_PRIM_SPHERE, lx_v3(0, 0.168f, -0.018f), lx_v3(0.205f, 0.205f, 0.222f), hair);
    for (int k = -1; k <= 1; k += 2) {
        block(s, h, LX_PRIM_SPHERE, lx_v3(0.040f * (float)k, 0.130f, 0.1f), lx_v3(0.036f, 0.026f, 0.022f), "builtin:shot_white");
        block(s, h, LX_PRIM_SPHERE, lx_v3(0.039f * (float)k, 0.130f, 0.1075f), lx_v3(0.017f, 0.019f, 0.012f), dark);
        LxEntity b = block(s, h, LX_PRIM_CUBE, lx_v3(0.042f * (float)k, 0.153f, 0.106f), lx_v3(0.042f, 0.007f, 0.012f), hair);
        lx_entity_set_euler(s, b, lx_v3(0, 0, -5.0f * (float)k));
        block(s, h, LX_PRIM_SPHERE, lx_v3(0.096f * (float)k, 0.118f, 0), lx_v3(0.022f, 0.055f, 0.036f), skin);
    }
    block(s, h, LX_PRIM_SPHERE, lx_v3(0, 0.105f, 0.118f), lx_v3(0.026f, 0.05f, 0.036f), skin);
    block(s, h, LX_PRIM_SPHERE, lx_v3(0, 0.066f, 0.1f), lx_v3(0.05f, 0.011f, 0.02f), "builtin:shot_lip");
    for (int k = 0; k < 2; k++) {
        float x = k ? -1.0f : 1.0f;
        a.joint[ARM_L + k] = joint(s, c, 0.215f * x, 0.455f, 0);
        block(s, a.joint[ARM_L + k], LX_PRIM_CAPSULE, lx_v3(0.01f * x, -0.135f, 0), lx_v3(0.105f, 0.17f, 0.105f), coat);
        a.joint[FORE_L + k] = joint(s, a.joint[ARM_L + k], 0.015f * x, -0.275f, 0);
        block(s, a.joint[FORE_L + k], LX_PRIM_CAPSULE, lx_v3(0, -0.11f, 0), lx_v3(0.085f, 0.145f, 0.085f), coat);
        block(s, a.joint[FORE_L + k], LX_PRIM_SPHERE, lx_v3(0, -0.275f, 0.008f), lx_v3(0.062f, 0.13f, 0.082f), skin);
        a.joint[LEG_L + k] = joint(s, a.root, 0.095f * x, 0.93f, 0);
        block(s, a.joint[LEG_L + k], LX_PRIM_CAPSULE, lx_v3(0, -0.21f, 0), lx_v3(0.155f, 0.25f, 0.155f), legs);
        a.joint[SHIN_L + k] = joint(s, a.joint[LEG_L + k], 0, -0.44f, 0);
        block(s, a.joint[SHIN_L + k], LX_PRIM_CAPSULE, lx_v3(0, -0.2f, 0), lx_v3(0.118f, 0.235f, 0.118f), legs);
        block(s, a.joint[SHIN_L + k], LX_PRIM_SPHERE, lx_v3(0, -0.445f, 0.05f), lx_v3(0.105f, 0.09f, 0.26f), dark);
    }
    return a;
}
/* a walk, or standing and breathing */
static void act(LxScene *s, const Actor *a, float t, bool walks) {
    float p = t * 2 * LX_PI * 0.95f, w = walks ? 1.0f : 0.0f;
    for (int k = 0; k < 2; k++) {
        float swing = sinf(p + (k ? LX_PI : 0)), lift = lx_maxf(0, cosf(p + (k ? LX_PI : 0)));
        lx_entity_set_euler(s, a->joint[LEG_L + k], lx_v3(27 * swing * w, 0, 0));
        lx_entity_set_euler(s, a->joint[SHIN_L + k], lx_v3(-(6 + 44 * lift) * w, 0, 0));
        lx_entity_set_euler(s, a->joint[ARM_L + k], lx_v3(-24 * swing * w, 0, (k ? 7.0f : -7.0f)));
        lx_entity_set_euler(s, a->joint[FORE_L + k], lx_v3(12 + 12 * w, 0, 0));
    }
    lx_entity_set_position(s, a->joint[CHEST], lx_v3(0, 0.94f + 0.018f * w * cosf(2 * p) + (1 - w) * 0.003f * sinf(t * 1.7f), 0));
    lx_entity_set_euler(s, a->joint[CHEST], lx_v3(-3 * w, 4 * w * sinf(p), 0));
}

static LxScene *stage(void) {
    if (g_stage) return g_stage;
    LxScene *s = g_stage = lx_scene_create("Shots");
    LxEnvironment *env = lx_scene_environment(s);
    env->sky_zenith = lx_v3(0.07f, 0.13f, 0.26f);
    env->sky_horizon = lx_v3(0.34f, 0.31f, 0.29f);
    env->ground_color = lx_v3(0.10f, 0.095f, 0.09f);
    env->ambient_intensity = 0.8f;
    env->fog_color = lx_v3(0.33f, 0.32f, 0.33f);
    env->fog_density = 0.006f;
    LxEntity sun = g_sun = lx_entity_create(s, "Sun");
    LxLight *l = lx_add_light(s, sun, LX_LIGHT_DIRECTIONAL);
    l->intensity = 2.3f;
    l->color = lx_v3(1, 0.90f, 0.76f);
    l->cast_shadows = true;
    l->contribute_gi = false;
    lx_entity_set_euler(s, sun, lx_v3(-38, 205, 0));
    paint("builtin:shot_skin", 0.62f, 0.40f, 0.29f, 0.55f);
    paint("builtin:shot_lip", 0.42f, 0.17f, 0.15f, 0.5f);
    paint("builtin:shot_white", 0.85f, 0.85f, 0.84f, 0.3f);
    paint("builtin:shot_dark", 0.025f, 0.022f, 0.022f, 0.4f);
    paint("builtin:shot_hair1", 0.10f, 0.045f, 0.025f, 0.7f);
    paint("builtin:shot_hair2", 0.05f, 0.05f, 0.06f, 0.7f);
    paint("builtin:shot_coat1", 0.55f, 0.07f, 0.05f, 0.75f);
    paint("builtin:shot_coat2", 0.06f, 0.24f, 0.34f, 0.75f);
    paint("builtin:shot_legs", 0.055f, 0.065f, 0.10f, 0.85f);
    paint("builtin:shot_floor", 0.20f, 0.19f, 0.175f, 0.9f);
    paint("builtin:shot_line", 0.30f, 0.29f, 0.27f, 0.9f);
    paint("builtin:shot_wall1", 0.45f, 0.30f, 0.21f, 0.9f);
    paint("builtin:shot_wall2", 0.42f, 0.42f, 0.44f, 0.9f);
    paint("builtin:shot_wall3", 0.28f, 0.33f, 0.36f, 0.9f);
    paint("builtin:shot_glass", 0.05f, 0.075f, 0.10f, 0.15f);
    paint("builtin:shot_leaf", 0.10f, 0.20f, 0.06f, 0.95f);
    paint("builtin:shot_bark", 0.14f, 0.09f, 0.06f, 0.95f);
    LxEntity floor = block(s, 0, LX_PRIM_PLANE, lx_v3(0, 0, 0), lx_v3(900, 1, 900), "builtin:shot_floor");
    LX_UNUSED(floor);
    for (int i = -12; i <= 12; i++) {   /* paving: shows which way the camera goes */
        block(s, 0, LX_PRIM_CUBE, lx_v3((float)i * 2, 0.001f, 6), lx_v3(0.045f, 0.004f, 72), "builtin:shot_line");
        block(s, 0, LX_PRIM_CUBE, lx_v3(0, 0.001f, (float)i * 2.9f + 6), lx_v3(48, 0.004f, 0.045f), "builtin:shot_line");
    }
    /* buildings down both sides and across the ends, trees in front of them, lamps near the actors */
    static const char *const WALL[3] = {"builtin:shot_wall1", "builtin:shot_wall2", "builtin:shot_wall3"};
    for (int i = 0; i < 14; i++) {
        float side = i & 1 ? 1.0f : -1.0f, z = (float)(i / 2) * 10.5f - 30, h = 5.2f + 0.45f * (float)((i * 37) % 11), d = 7;
        if (i / 2 == 3) continue;   /* a street crosses here, so the sides are open too */
        block(s, 0, LX_PRIM_CUBE, lx_v3(side * 15.5f, h * 0.5f, z), lx_v3(d, h, 9.6f), WALL[(i * 5 / 2) % 3]);
        for (int f = 0; f < (int)(h / 2.6f); f++)
            block(s, 0, LX_PRIM_CUBE, lx_v3(side * 11.99f, 1.6f + 2.6f * (float)f, z), lx_v3(0.06f, 1.25f, 7.4f), "builtin:shot_glass");
    }
    for (int i = 0; i < 6; i++) {
        float x = ((float)i - 2.5f) * 13, h = 10 + (float)((i * 29) % 13);
        block(s, 0, LX_PRIM_CUBE, lx_v3(x, h * 0.5f, 62), lx_v3(11, h, 9), WALL[i % 3]);
        block(s, 0, LX_PRIM_CUBE, lx_v3(x, (h - 2) * 0.5f, -56), lx_v3(11, h - 2, 9), WALL[(i + 1) % 3]);
        block(s, 0, LX_PRIM_CUBE, lx_v3(i < 3 ? -52 : 52, 6, ((float)(i % 3) - 1) * 14), lx_v3(9, 12, 12), WALL[(i + 2) % 3]);
    }
    for (int i = 0; i < 12; i++) {
        float side = i & 1 ? 1.0f : -1.0f, z = (float)(i / 2) * 8.6f - 19 + (i & 1 ? 2.0f : 0), y = 2.7f + 0.3f * (float)(i % 3);
        block(s, 0, LX_PRIM_CYLINDER, lx_v3(side * 7.2f, 1.1f, z), lx_v3(0.24f, 2.2f, 0.24f), "builtin:shot_bark");
        block(s, 0, LX_PRIM_SPHERE, lx_v3(side * 7.2f, y + 0.5f, z), lx_v3(2.5f, 2.7f, 2.5f), "builtin:shot_leaf");
        block(s, 0, LX_PRIM_SPHERE, lx_v3(side * 7.2f + 0.7f, y, z + 0.5f), lx_v3(1.7f, 1.6f, 1.7f), "builtin:shot_leaf");
    }
    for (int i = 0; i < 8; i++) {
        float side = i & 1 ? 1.0f : -1.0f, z = (float)(i / 2) * 11.0f - 14;
        block(s, 0, LX_PRIM_CYLINDER, lx_v3(side * 4.4f, 1.7f, z), lx_v3(0.09f, 3.4f, 0.09f), "builtin:shot_dark");
        block(s, 0, LX_PRIM_SPHERE, lx_v3(side * 4.4f, 3.45f, z), lx_v3(0.34f, 0.34f, 0.34f), "builtin:shot_white");
    }
    g_ann = actor(s, "Ann", "builtin:shot_coat1", "builtin:shot_legs", "builtin:shot_hair1");
    g_bob = actor(s, "Bob", "builtin:shot_coat2", "builtin:shot_legs", "builtin:shot_hair2");
    lx_entity_set_euler(s, g_bob.root, lx_v3(0, 180, 0));
    g_film = lx_entity_create(s, "Film");
    LxCutscene *c = lx_add_cutscene(s, g_film);
    c->film_aspect = 0;
    lx_cutscene_add_shot(c, -1, NULL);
    g_filming = -1;
    lx_scene_update_transforms(s);
    return s;
}

#define PACE 1.25f   /* metres a second */
static void photograph(int preset, float at, LxRenderTarget *rt, int w, int h) {
    LxScene *s = stage();
    LxCutscene *c = lx_get_cutscene(s, g_film);
    LxShot *shot = &c->shots[0];
    bool walks = lx_shot_preset_walks(preset), two = lx_shot_preset_people(preset) == 2;
    lx_entity_set_position(s, g_ann.root, lx_v3(0, 0, 0));
    lx_entity_set_position(s, g_bob.root, lx_v3(0, 0, 1.35f));
    lx_entity_set_active(s, g_bob.root, two || !strcmp(lx_shot_preset_name(preset), "Something Behind Them"));
    if (!two) { lx_entity_set_position(s, g_bob.root, lx_v3(0.27f, 0, -3.8f)); lx_entity_set_euler(s, g_bob.root, lx_v3(0, 0, 0)); }
    else lx_entity_set_euler(s, g_bob.root, lx_v3(0, 180, 0));
    lx_entity_set_euler(s, g_sun, lx_v3(-38, two ? 118 : 205, 0));   /* on the side that is filmed */
    if (g_filming != preset) {
        lx_scene_update_transforms(s);
        char name[LX_NAME_MAX];
        lx_strcpy(name, sizeof name, shot->name);
        memset(shot, 0, sizeof *shot);
        lx_strcpy(shot->name, sizeof shot->name, name);
        shot->length = g_length = lx_shot_preset_seconds(preset);
        LxShotSetup *u = &shot->setup;
        lx_strcpy(u->subject, sizeof u->subject, "Ann");
        u->height = 1.8f;
        u->size = 1;
        u->partner_at = lx_v3(0, 0, 1.35f);
        u->placed = true;
        lx_shot_use_preset(NULL, shot, preset, 0);
        if (walks) { lx_strcpy(shot->look_at, sizeof shot->look_at, "Ann"); shot->follow = shot->look_free = true; }
        g_filming = preset;
    }
    if (walks) lx_entity_set_position(s, g_ann.root, lx_v3(0, 0, (at - g_length * 0.5f) * PACE));
    act(s, &g_ann, at, walks);
    act(s, &g_bob, at + 1, false);
    lx_scene_update_transforms(s);
    LxCutsceneFrame f;
    lx_cutscene_evaluate(s, c, lx_minf(at, g_length - 1e-3f), &f);
    LxRenderView v;
    memset(&v, 0, sizeof v);
    v.eye = f.position;
    v.view = lx_mat4_look_at(v.eye, lx_add3(v.eye, lx_quat_rotate(f.rotation, lx_v3(0, 0, 1))), lx_quat_rotate(f.rotation, lx_v3(0, 1, 0)));
    v.near_clip = 0.05f;
    v.far_clip = 400;
    v.proj = lx_mat4_perspective(f.fov_deg * LX_DEG2RAD, (float)w / (float)h, v.near_clip, v.far_clip);
    v.width = w;
    v.height = h;
    v.clear_color = lx_v4(0.5f, 0.5f, 0.55f, 1);
    lx_renderer_set_preview(true);
    lx_render_scene(s, &v, rt);
    lx_renderer_set_preview(false);
}

/* ---- screenshots for checking: a sheet of presets, or one preset over its length ---- */
static LxRenderTarget *g_sheet[24];
static int g_sheet_from = -1, g_sheet_cols, g_sheet_n;
static bool g_sheet_one;
static void sheet_draw(UiNode *n, UiCtx *ui) {
    int rows = (g_sheet_n + g_sheet_cols - 1) / g_sheet_cols;
    float w = n->cw / (float)g_sheet_cols, h = n->ch / (float)rows;
    for (int i = 0; i < g_sheet_n; i++) {
        float x = n->x + w * (float)(i % g_sheet_cols), y = n->y + h * (float)(i / g_sheet_cols);
        if (g_sheet[i]) ui_draw_image(ui, lx_render_target_texture(g_sheet[i]), x + 1, y + 20, w - 2, h - 22);
        ui_draw_text(ui, UI_FONT_SMALL, x + 4, y + 3, lx_shot_preset_name(g_sheet_one ? g_sheet_from + i / g_sheet_cols : g_sheet_from + i), UI_HEX(0xffffff));
    }
}
void ed_shots_sheet(const char *spec) {   /* "<first>,<columns>,<how many>[,1]": with 1, a row for each preset, over its length */
    int one = 0;
    sscanf(spec, "%d,%d,%d,%d", &g_sheet_from, &g_sheet_cols, &g_sheet_n, &one);
    g_sheet_n = lx_clampi(g_sheet_n, 1, 24);
    g_sheet_cols = lx_clampi(g_sheet_cols, 1, 8);
    g_sheet_one = one != 0;
    UiNode *w = ui_window(ED.ui, "Shots", 0, 0, 1590, 930);
    UiNode *c = ui_box(ED.ui, w, UI_COL);
    c->grow = 1;
    c->on_draw = sheet_draw;
}
static bool sheet_render(void) {
    if (g_sheet_from < 0) return false;
    static int next;
    for (int k = 0; k < 2 && lx_renderer_can_draw_view(); k++) {
        int i = next++ % g_sheet_n, w = 1580 / g_sheet_cols, rows = (g_sheet_n + g_sheet_cols - 1) / g_sheet_cols, h = 890 / rows - 22;
        if (!g_sheet[i]) g_sheet[i] = lx_render_target_create(w, h);
        int preset = g_sheet_one ? g_sheet_from + i / g_sheet_cols : g_sheet_from + i;
        if (preset >= lx_shot_preset_count()) continue;
        float part = g_sheet_one ? (float)(i % g_sheet_cols) / (float)(g_sheet_cols - 1) : 0.6f;
        photograph(preset, lx_shot_preset_seconds(preset) * part, g_sheet[i], w, h);
    }
    return true;
}

/* ======================================================================
 *  the moving pictures: a pool of them, given to whatever is on screen
 * ====================================================================== */
#define PICS 40
#define PIC_W 224
#define PIC_H 126
typedef struct Pic { int preset; bool done; uint64_t used; LxRenderTarget *rt; } Pic;   /* preset + 1; 0 = free */
static Pic g_pic[PICS];
static uint64_t g_clock;
static LxRenderTarget *g_big;
static int g_lively = -1, g_was = -1, g_big_wants = -1;
static double g_lively_from, g_lively_seen;

static uint32_t pic_get(int preset) {
    Pic *old = &g_pic[0];
    for (int i = 0; i < PICS; i++) {
        if (g_pic[i].preset == preset + 1) {
            g_pic[i].used = ++g_clock;
            return g_pic[i].done ? lx_render_target_texture(g_pic[i].rt) : 0;
        }
        if (g_pic[i].used < old->used) old = &g_pic[i];
    }
    old->preset = preset + 1;
    old->done = false;
    old->used = ++g_clock;
    return 0;
}
static void play(int preset) {   /* said again every frame it is under the mouse */
    double now = lx_time();
    static int last = -1;
    if (last != preset || now - g_lively_seen > 0.3) g_lively_from = now;
    last = preset;
    g_lively_seen = now;
    g_lively = preset;
}
/* plays through, rests on its last picture, and starts again */
static float playing_at(int preset, double from) {
    float len = lx_shot_preset_seconds(preset), t = (float)fmod(lx_time() - from, (double)len + 0.6);
    return lx_minf(t, len);
}
void ed_shots_render(void) {   /* inside the frame, after the editor's own views */
    if (sheet_render()) return;
    static double big_from;
    static int big_was = -1;
    if (g_big_wants >= 0 && lx_renderer_can_draw_view()) {
        if (big_was != g_big_wants) { big_was = g_big_wants; big_from = lx_time(); }
        if (!g_big) g_big = lx_render_target_create(544, 306);
        photograph(g_big_wants, playing_at(g_big_wants, big_from), g_big, 544, 306);
    } else if (g_big_wants < 0) big_was = -1;
    g_big_wants = -1;
    bool drawn = false;
    if (g_was >= 0 && g_was != g_lively) for (int i = 0; i < PICS; i++) if (g_pic[i].preset == g_was + 1) g_pic[i].done = false;   /* back to its best moment */
    for (int i = 0; g_lively >= 0 && i < PICS; i++)
        if (g_pic[i].preset == g_lively + 1 && lx_renderer_can_draw_view()) {
            if (!g_pic[i].rt) g_pic[i].rt = lx_render_target_create(PIC_W, PIC_H);
            photograph(g_lively, playing_at(g_lively, g_lively_from), g_pic[i].rt, PIC_W, PIC_H);
            g_pic[i].done = drawn = true;
        }
    g_was = g_lively;
    g_lively = -1;
    if (drawn || !lx_renderer_can_draw_view()) return;
    Pic *next = NULL;
    for (int i = 0; i < PICS; i++) if (g_pic[i].preset && !g_pic[i].done && (!next || g_pic[i].used > next->used)) next = &g_pic[i];
    if (!next) return;
    if (!next->rt) next->rt = lx_render_target_create(PIC_W, PIC_H);
    photograph(next->preset - 1, lx_shot_preset_seconds(next->preset - 1) * 0.6f, next->rt, PIC_W, PIC_H);
    next->done = true;
}
void ed_shots_shutdown(void) {
    for (int i = 0; i < 24; i++) if (g_sheet[i]) { lx_render_target_destroy(g_sheet[i]); g_sheet[i] = NULL; }
    for (int i = 0; i < PICS; i++) if (g_pic[i].rt) lx_render_target_destroy(g_pic[i].rt);
    memset(g_pic, 0, sizeof g_pic);
    if (g_big) lx_render_target_destroy(g_big);
    g_big = NULL;
    if (g_stage) lx_scene_destroy(g_stage);
    g_stage = NULL;
    g_filming = -1;
}

/* ======================================================================
 *  the library
 * ====================================================================== */
static struct {
    int sel, over;
    const char *group;         /* NULL = every group */
    char search[64];
    bool own_length;
    void (*done)(int preset, bool its_length);
    UiNode *grid, *big, *name, *about, *facts, *use, *status, *groups;
} K = {.sel = -1, .over = -1, .own_length = true};

static bool found(int i) {
    if (K.group && strcmp(K.group, lx_shot_preset_group(i))) return false;
    if (!K.search[0]) return true;
    char a[256], b[64];
    snprintf(a, sizeof a, "%s %s %s", lx_shot_preset_name(i), lx_shot_preset_group(i), lx_shot_preset_about(i));
    lx_strcpy(b, sizeof b, K.search);
    for (char *c = a; *c; c++) if (*c >= 'A' && *c <= 'Z') *c = (char)(*c + 32);
    for (char *c = b; *c; c++) if (*c >= 'A' && *c <= 'Z') *c = (char)(*c + 32);
    return strstr(a, b) != NULL;
}
static void k_use(UiNode *n) {
    LX_UNUSED(n);
    int i = K.sel;
    bool own = K.own_length;
    void (*done)(int, bool) = K.done;
    ui_close_modal(ED.ui);
    if (i >= 0 && done) done(i, own);
}
static void k_cancel(UiNode *n) { LX_UNUSED(n); ui_close_modal(ED.ui); }
static void k_tile(UiNode *n) {
    K.sel = (int)n->tag;
    for (UiNode *c = K.grid ? K.grid->first : NULL; c; c = c->next) c->selected = c->tag == n->tag && c->on_click;
}
static void k_tile2(UiNode *n) { k_tile(n); k_use(n); }
static void k_tile_frame(UiNode *n) {
    if (!K.grid) return;
    static bool scrolled;
    if (!scrolled && K.grid->scroll_max > 0 && getenv("LUXORA_SHOTS_SCROLL")) { scrolled = true; K.grid->scroll_pos = (float)atof(getenv("LUXORA_SHOTS_SCROLL")); }   /* screenshots */
    UiNode *img = n->first;
    if (n->y + n->ch < K.grid->y || n->y > K.grid->y + K.grid->ch) return;   /* scrolled out of sight: no picture needed */
    uint32_t t = pic_get((int)n->tag);
    if (t) { img->texture = t; img->tex_aspect = (float)PIC_W / PIC_H; }
    else img->texture = 0;
    if (ui_is_inside(ED.ui, n) && ui_is_inside(ED.ui, K.grid)) { play((int)n->tag); K.over = (int)n->tag; }
}
static void k_side_frame(UiNode *n) {   /* the one pointed at, or else the one picked */
    LX_UNUSED(n);
    int i = K.over >= 0 ? K.over : K.sel;
    K.over = -1;
    if (!K.big || !K.name || !K.about || !K.facts || !K.use) return;
    K.use->disabled = K.sel < 0;
    if (i < 0) { ui_set_text(K.about, "Point at a shot to see it move."); return; }
    g_big_wants = i;
    if (g_big) { K.big->texture = lx_render_target_texture(g_big); K.big->tex_aspect = 16.0f / 9; }
    ui_set_text(K.name, "%s", lx_shot_preset_name(i));
    ui_set_text(K.about, "%s.", lx_shot_preset_about(i));
    ui_set_text(K.facts, "%s   ·   %.1f seconds%s", lx_shot_preset_group(i), (double)lx_shot_preset_seconds(i), lx_shot_preset_people(i) == 2 ? "   ·   Two people" : lx_shot_preset_walks(i) ? "   ·   Moves with them" : "");
}
static void k_build(void) {
    UiCtx *ui = ED.ui;
    const UiTheme *th = ui_theme(ui);
    if (!K.grid) return;
    ui_clear(ui, K.grid);
    K.grid->scroll_pos = 0;
    int shown = 0;
    for (int i = 0; i < lx_shot_preset_count(); i++) {
        if (!found(i)) continue;
        UiNode *t = ui_box(ui, K.grid, UI_COL);
        t->w = 166;
        t->h = 122;
        ui_pad(t, 4, 4, 4, 4);
        t->gap = 3;
        t->radius = 7;
        t->bg_hover = th->hover;
        t->tag = i;
        t->selected = i == K.sel;
        t->on_click = k_tile;
        t->on_double_click = k_tile2;
        t->on_frame = k_tile_frame;
        UiNode *img = ui_image(ui, t, 0);
        img->h = 89;
        img->bg = UI_HEX(0x1a1b1e);
        UiNode *nm = ui_label(ui, t, lx_shot_preset_name(i));
        nm->h = 20;
        nm->clip = true;
        nm->center_text = true;
        shown++;
    }
    if (!shown) {
        UiNode *m = ui_label(ui, K.grid, "No shot matches your search.");
        m->fg = th->text_dim;
        m->w = 400;
        m->h = 40;
    }
    if (K.status) ui_set_text(K.status, "%d shots", shown);
}
static void k_search(UiNode *n) { LX_UNUSED(n); k_build(); }
static void k_group(UiNode *n) {
    K.group = n->tag < 0 ? NULL : lx_shot_preset_group((int)n->tag);
    for (UiNode *c = K.groups ? K.groups->first : NULL; c; c = c->next) c->selected = c == n;
    k_build();
}
static void k_group_btn(const char *name, int count, int tag) {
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
    UiNode *c = ui_label(ED.ui, b, "");
    ui_set_text(c, "%d", count);
    c->font = UI_FONT_SMALL;
    c->fg = ui_theme(ED.ui)->text_dim;
    c->w = 26;
}
void ed_shots_pick(const char *current, void (*done)(int preset, bool its_length)) {
    UiCtx *ui = ED.ui;
    const UiTheme *th = ui_theme(ui);
    bool own = K.own_length;
    memset(&K, 0, sizeof K);
    K.own_length = own;
    K.sel = lx_shot_preset_find(current);
    K.over = -1;
    K.done = done;
    UiNode *body = ui_modal(ui, "Shot Library", 1250, 730);
    if (!body) return;
    UiNode *bar = ui_box(ui, body, UI_ROW);
    bar->h = 30;
    bar->gap = 8;
    bar->cross_align = UI_ALIGN_CENTER;
    UiNode *sf = ui_textfield(ui, bar, K.search, sizeof K.search);
    sf->grow = 1;
    sf->h = 28;
    sf->icon = UI_ICON_SEARCH;
    lx_strcpy(sf->hint, sizeof sf->hint, "Search: close, drone, shoulder, scare...");
    sf->on_change = k_search;
    K.status = ui_label(ui, bar, "");
    K.status->fg = th->text_dim;
    K.status->font = UI_FONT_SMALL;
    K.status->w = 70;
    UiNode *mid = ui_box(ui, body, UI_ROW);
    mid->grow = 1;
    mid->gap = 8;
    K.groups = ui_box(ui, mid, UI_COL);
    K.groups->w = 196;
    K.groups->gap = 2;
    int total = lx_shot_preset_count();
    k_group_btn("All Shots", total, -1);
    for (int i = 0; i < total; i++) {
        if (i && !strcmp(lx_shot_preset_group(i), lx_shot_preset_group(i - 1))) continue;
        int n = 0;
        for (int j = i; j < total; j++) n += !strcmp(lx_shot_preset_group(i), lx_shot_preset_group(j));
        k_group_btn(lx_shot_preset_group(i), n, i);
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
    UiNode *side = ui_box(ui, mid, UI_COL);
    side->w = 286;
    side->gap = 8;
    side->on_frame = k_side_frame;
    K.big = ui_image(ui, side, 0);
    K.big->h = 161;
    K.big->bg = UI_HEX(0x1a1b1e);
    K.name = ui_label(ui, side, "");
    K.name->font = UI_FONT_TITLE;
    K.name->h = 28;
    K.about = ui_label(ui, side, "");
    K.about->wrap = true;
    K.facts = ui_label(ui, side, "");
    K.facts->font = UI_FONT_SMALL;
    K.facts->fg = th->text_dim;
    K.facts->h = 20;
    UiNode *foot = ui_box(ui, body, UI_ROW);
    foot->h = 34;
    foot->gap = 8;
    foot->cross_align = UI_ALIGN_CENTER;
    UiNode *ck = ui_checkbox(ui, foot, "Make the shot as long as the preset", &K.own_length);
    ck->grow = 1;
    lx_strcpy(ck->tooltip, sizeof ck->tooltip, "Off: the camera move is stretched to fit the shot you already have");
    UiNode *cb = ui_button(ui, foot, "Cancel", k_cancel);
    cb->w = 100;
    K.use = ui_button(ui, foot, "Use This Shot", k_use);
    K.use->w = 150;
    K.use->bg = th->accent;
    K.use->bg_hover = th->accent_hover;
    K.use->fg = th->accent_text;
    static bool tracked;
    UiNode **slots[] = {&K.grid, &K.big, &K.name, &K.about, &K.facts, &K.use, &K.status, &K.groups};
    if (!tracked) { tracked = true; for (size_t i = 0; i < sizeof slots / sizeof slots[0]; i++) ui_track(slots[i]); }
    k_build();
}

/* a preset's picture for the Inspector: it plays while pointed at */
void ed_shots_picture(UiNode *img, int preset, bool lively) {
    uint32_t t = preset >= 0 ? pic_get(preset) : 0;
    img->texture = t;
    img->tex_aspect = (float)PIC_W / PIC_H;
    if (t && lively) play(preset);
}
