/* Scripted smoke test (--smoke): drives the editor through its windows and tools over a
 * few hundred frames, then quits. Used by CI and local testing to catch crashes and leaks. */
#include <stdlib.h>
#include <math.h>
#include <stdio.h>
#include "editor.h"
#include "graph_editor.h"
#include "anim_editor.h"

typedef void (*SmokeFn)(void);

/* a short film of the sample scene, for screenshots (LUXORA_CUTSCENE) and the smoke test */
static LxShotPose look_from(LxVec3 eye, LxVec3 at, float mm) {
    LxShotPose p = {eye, lx_quat_to_euler_deg(lx_quat_look(lx_sub3(at, eye), lx_v3(0, 1, 0))), mm};
    return p;
}
void ed_cutscene_demo(void) {
    ed_cutscene_test("new", 0);
    LxCutscene *c = ed_cutscene_film();
    if (!c) return;
    c->shots[0].a = c->shots[0].b = look_from(lx_v3(-6, 1.2f, 7), lx_v3(0, 1, 0), 24);
    lx_strcpy(c->shots[0].name, LX_NAME_MAX, "Arrival");
    c->shots[0].cut = LX_CUT_FADE;
    c->shots[0].length = 4;
    static const char *names[] = {"The sphere", "Round the cube", "Long lens", "Last look"};
    const LxShotPose poses[] = {look_from(lx_v3(-3.5f, 1.4f, 3.2f), lx_v3(-1.6f, 0.9f, 0), 50), look_from(lx_v3(2.5f, 1.8f, 3.5f), lx_v3(0, 0.6f, 0), 35),
                                look_from(lx_v3(-8, 2, 9), lx_v3(2, 1.4f, -1), 85), look_from(lx_v3(5, 5, 9), lx_v3(0, 0.5f, 0), 28)};
    for (int i = 0; i < 4; i++) {
        int k = lx_cutscene_add_shot(c, -1, &poses[i]);
        lx_strcpy(c->shots[k].name, LX_NAME_MAX, names[i]);
        c->shots[k].length = 2.5f + (float)(i % 2);
    }
    c->shots[1].move = LX_SHOT_MOVE;
    c->shots[1].b.position = lx_v3(-2.8f, 1.1f, 2.0f);
    c->shots[2].move = LX_SHOT_ORBIT;
    lx_strcpy(c->shots[2].look_at, LX_NAME_MAX, "Cube");
    c->shots[2].cut = LX_CUT_BLEND;
    c->shots[4].cut = LX_CUT_FADE;
    c->out = LX_CUT_FADE;
    int t = lx_cutscene_add_track(c, LX_TRACK_MOVE, "Cube");
    LxEntity cube = lx_entity_find(ED.scene, "Cube");
    LxCutKey k = {1, LX_EASE_IN_OUT, lx_entity_position(ED.scene, cube), {0, 0, 0}, {1, 1, 1}};
    lx_cutscene_set_key(&c->tracks[t], &k);
    k.time = 5; k.position.y += 1.2f; k.euler.y = 90;
    lx_cutscene_set_key(&c->tracks[t], &k);
    k.time = 9;
    lx_cutscene_set_key(&c->tracks[t], &k);
    t = lx_cutscene_add_track(c, LX_TRACK_SUBTITLE, "");
    LxCutClip a = {1, 2.5f, 1, 1, 0, "Nobody had been here for years."}, b = {5, 3, 1, 1, 0, "So who left the light on?"};
    lx_cutscene_add_clip(&c->tracks[t], &a);
    lx_cutscene_add_clip(&c->tracks[t], &b);
    ed_mark_changed();
    ed_commit();
    ed_cutscene_test("shot", 1);
}

int ed_smoke_failures;

/* A failed check goes to the log, and - when this is running on CI - out as a workflow command as well.
 * Reading a job's log needs admin rights on the repository; its annotations are public, so a failure
 * that only happens on CI can still say what it was. */
static void smoke_failed(const char *text) {
    LX_ERROR("[smoke] FAILED: %s", text);
    if (getenv("GITHUB_ACTIONS")) {
        printf("::error title=Smoke check failed::%s\n", text);
        fflush(stdout);
    }
}
#define SMOKE_CHECK(cond, ...)                                  \
    do {                                                        \
        if (!(cond)) {                                          \
            char smk_msg[400];                                  \
            snprintf(smk_msg, sizeof smk_msg, __VA_ARGS__);     \
            ed_smoke_failures++;                                \
            smoke_failed(smk_msg);                              \
        } else LX_INFO("[smoke] ok: " __VA_ARGS__);             \
    } while (0)

static UiNode *find_node(UiNode *n, const void *bound_float, const char *text) {
    if (!n) return NULL;
    if (bound_float && n->f == bound_float) return n;
    if (text && n->type == UI_BUTTON && !strcmp(n->text, text)) return n;
    for (UiNode *c = n->first; c; c = c->next) {
        UiNode *r = find_node(c, bound_float, text);
        if (r) return r;
    }
    return NULL;
}

/* a clickable node by its text: buttons, and picture tiles (boxes) */
static UiNode *find_clickable(UiNode *n, const char *text) {
    if (!n) return NULL;
    if (n->on_click && !strcmp(n->text, text)) return n;
    for (UiNode *c = n->first; c; c = c->next) {
        UiNode *r = find_clickable(c, text);
        if (r) return r;
    }
    return NULL;
}

static void s_game_edit(void) {
    ED.game_view = true;
    SMOKE_CHECK(ed_viewport_showing_game(), "Game view shows the main camera in edit mode");
}
static void s_game_back(void) {
    ED.game_view = false;
    SMOKE_CHECK(!ed_viewport_showing_game(), "Scene view returns to the editor camera");
}
static void s_game_play(void) {
    ed_play();
    SMOKE_CHECK(ED.game_view && ed_viewport_showing_game(), "Play switches to the Game view");
}
static void s_game_stop(void) {
    ed_stop();
    SMOKE_CHECK(!ED.game_view, "Stop restores the Scene view");
}

/* Play with Android as the target: the game view shows the touch controls */
static LxPlatform g_target_before;
static void s_android_on(void) { g_target_before = ED.project.build.target; ED.project.build.target = LX_PLATFORM_ANDROID; }
static void smoke_shot(const char *name);
static void s_android_shot(void) {
    if (lx_platform_current() != LX_PLATFORM_ANDROID)
        SMOKE_CHECK(lx_game_platform() == LX_PLATFORM_ANDROID && lx_input_touch_controls_visible(), "Play with an Android target shows the touch controls");
    smoke_shot("android_preview.ppm");
}
static void s_android_off(void) {
    ED.project.build.target = g_target_before;
    SMOKE_CHECK(lx_game_platform() == lx_platform_current(), "Stop: the editor is a PC again");
}

static char g_reopen[LX_PATH_MAX];
static void s_close_project(void) {
    lx_strcpy(g_reopen, sizeof g_reopen, ED.project.root);
    ED.dirty = false;
    /* exactly what File > Close Project does: it is clicked while a frame is being built */
    ED.in_frame = true;
    UiNode *menu_item = find_node(ui_root(ED.ui), NULL, "Close Project");
    if (menu_item && menu_item->on_click) menu_item->on_click(menu_item);
    else ed_request_close_project();
    SMOKE_CHECK(ED.has_project, "Close Project waits for the frame to finish");
    ED.in_frame = false;
}
static void s_closed(void) {
    SMOKE_CHECK(!ED.has_project && ED.mode == ED_MODE_PROJECT_MANAGER, "Close Project returns to the Project Manager");
}
static void s_reopen_project(void) {
    ED.in_frame = true;
    ed_open_project(g_reopen);
    ED.in_frame = false;
}
static void s_reopened(void) {
    SMOKE_CHECK(ED.has_project && ED.mode == ED_MODE_EDITOR && ED.scene, "Project reopens from the Project Manager");
}

/* collapse the Transform section through its header, as a click would */
static UiNode *find_section_header(UiNode *n, const char *title) {
    if (!n) return NULL;
    if (n->type == UI_LABEL && !strcmp(n->text, title) && n->parent && n->parent->user) return n->parent;
    for (UiNode *c = n->first; c; c = c->next) {
        UiNode *r = find_section_header(c, title);
        if (r) return r;
    }
    return NULL;
}
static void s_collapse(void) {
    ed_select(lx_entity_find(ED.scene, "Cube"));
}
static void s_collapse_click(void) {
    UiNode *h = find_section_header(ED.inspector, "Transform");
    SMOKE_CHECK(h != NULL, "found the Transform section header");
    if (!h) return;
    UiNode *wrap = h->parent, *body = h->next, *after = wrap->next;
    h->on_click(h);
    SMOKE_CHECK(body && body->hidden, "collapsing Transform hides its own fields");
    SMOKE_CHECK(!wrap->hidden && after && !after->hidden, "collapsing Transform leaves the components below visible");
    h->on_click(h);
    SMOKE_CHECK(body && !body->hidden, "expanding Transform shows its fields again");
}

static void s_quit_prompt(void) {
    SMOKE_CHECK(ED.menubar && ED.menubar->first && ED.menubar->first->type == UI_IMAGE, "title bar shows the app icon");
    ED.dirty = true;
    ed_request_quit();   /* what the window's close button does */
    SMOKE_CHECK(ED.save_prompt_open && ui_has_modal(ED.ui) && !ED.quit, "closing with unsaved changes asks to save");
}
static void s_prompt_shot(void) {
    const char *shot = getenv("LUXORA_SMOKE_SHOT");   /* CI: picture of the save prompt + title bar */
    if (shot && shot[0]) lx_renderer_screenshot(shot);
}
/* CI: a close, low-angle look at the sample's cobblestone path (parallax occlusion, normal, AO maps) */
static void s_parallax_view(void) {
    ED.game_view = false;
    ED.selected = 0;
    ED.cam_pos = lx_v3(1.0f, 0.75f, 5.3f);
    ED.cam_yaw = 0.0f;
    ED.cam_pitch = -20.0f;
}
static void s_parallax_shot(void) {
    const char *shot = getenv("LUXORA_SMOKE_SHOT");
    if (!shot || !shot[0]) return;
    char dir[LX_PATH_MAX], path[LX_PATH_MAX];
    lx_path_parent(dir, sizeof dir, shot);
    lx_path_join(path, sizeof path, dir[0] ? dir : ".", "parallax.ppm");
    lx_renderer_screenshot(path);
}
static void s_material_view(void) {
    char p[LX_PATH_MAX];
    lx_path_join(p, sizeof p, ED.project.assets, "Materials/Cobblestone.lxmat");
    ED.selected = 0;
    ed_select_asset(p);
}
static UiNode *find_label(UiNode *n, const char *text) {
    if (!n) return NULL;
    if (n->type == UI_LABEL && !strcmp(n->text, text)) return n;
    for (UiNode *c = n->first; c; c = c->next) {
        UiNode *r = find_label(c, text);
        if (r) return r;
    }
    return NULL;
}
static void s_material_shot(void) {
    UiNode *base = find_label(ui_root(ED.ui), "BASE COLOR"), *height = find_label(ui_root(ED.ui), "HEIGHT (PARALLAX)");
    SMOKE_CHECK(base && height && base->y < height->y, "material inspector groups, colour first");
    const char *shot = getenv("LUXORA_SMOKE_SHOT");
    if (!shot || !shot[0]) return;
    char dir[LX_PATH_MAX], path[LX_PATH_MAX];
    lx_path_parent(dir, sizeof dir, shot);
    lx_path_join(path, sizeof path, dir[0] ? dir : ".", "material_inspector.ppm");
    lx_renderer_screenshot(path);
}
/* prefabs: make one from an object, place copies, edit one and apply to all */
#define NEAR_SMOKE(a, b) (fabsf((a) - (b)) < 1e-3f)
static LxEntity g_pf_src, g_pf_a, g_pf_b;
static char g_pf_ref[LX_REF_MAX];
static void s_prefab_make(void) {
    g_pf_src = ed_create("Cube");
    lx_entity_set_name(ED.scene, g_pf_src, "Barrel");
    lx_entity_set_tag(ED.scene, g_pf_src, "Prop");
    LxEntity kid = ed_create("Sphere");
    lx_entity_set_parent(ED.scene, kid, g_pf_src);
    char dir[LX_PATH_MAX];
    lx_path_join(dir, sizeof dir, ED.project.assets, "Prefabs");
    SMOKE_CHECK(ed_prefab_create(g_pf_src, dir), "Save as Prefab");
    lx_strcpy(g_pf_ref, sizeof g_pf_ref, lx_entity_prefab(ED.scene, g_pf_src));
    char path[LX_PATH_MAX];
    lx_asset_path(path, sizeof path, g_pf_ref);
    SMOKE_CHECK(lx_file_exists(path) && !strcmp(g_pf_ref, "Prefabs/Barrel.lxprefab"), "prefab file written (%s)", g_pf_ref);
    /* the drag-and-drop targets are wired up */
    SMOKE_CHECK(ED.content_grid && ED.content_grid->accept && strstr(ED.content_grid->accept, "entity"), "Content Browser accepts objects from the Hierarchy");
    SMOKE_CHECK(ED.hierarchy_list && strstr(ED.hierarchy_list->accept, "prefab"), "Hierarchy accepts prefabs");
}
static void s_prefab_place(void) {
    g_pf_a = ed_prefab_place(g_pf_ref, lx_v3(4, 0, 0), 0);
    g_pf_b = ed_prefab_place(g_pf_ref, lx_v3(-4, 0, 0), 0);
    SMOKE_CHECK(g_pf_a && g_pf_b && lx_entity_first_child(ED.scene, g_pf_a) && lx_entity_has_tag(ED.scene, g_pf_b, "Prop"),
                "placed prefab copies keep children and tags");
    SMOKE_CHECK(NEAR_SMOKE(lx_entity_position(ED.scene, g_pf_a).x, 4), "placed where dropped");
    lx_entity_set_scale(ED.scene, g_pf_a, lx_v3(2, 3, 2));
    LxEntity extra = ed_create("Point Light");
    lx_entity_set_parent(ED.scene, extra, g_pf_a);
    ed_prefab_apply(g_pf_a);
}
static void s_prefab_applied(void) {
    int copies = 0, lights = 0;
    int n = lx_scene_entity_count(ED.scene);
    for (int i = 0; i < n; i++) {
        LxEntity x = lx_scene_entity_at(ED.scene, i);
        if (strcmp(lx_entity_prefab(ED.scene, x), g_pf_ref)) continue;
        copies++;
        for (LxEntity c = lx_entity_first_child(ED.scene, x); c; c = lx_entity_next_sibling(ED.scene, c)) lights += lx_get_light(ED.scene, c) != NULL;
    }
    SMOKE_CHECK(copies == 3 && lights == 3, "Apply updates every copy (%d copies, %d with the new light)", copies, lights);
    SMOKE_CHECK(ED.selected && ed_prefab_root(ED.selected) && !strcmp(lx_entity_prefab(ED.scene, ed_prefab_root(ED.selected)), g_pf_ref),
                "the selection is still part of a copy");
    char path[LX_PATH_MAX];
    lx_asset_path(path, sizeof path, g_pf_ref);
    ED.selected = 0;
    ed_select_asset(path);
}
static void s_prefab_shot(void) {
    const char *shot = getenv("LUXORA_SMOKE_SHOT");
    if (!shot || !shot[0]) return;
    char dir[LX_PATH_MAX], path[LX_PATH_MAX];
    lx_path_parent(dir, sizeof dir, shot);
    lx_path_join(path, sizeof path, dir[0] ? dir : ".", "prefabs.ppm");
    lx_renderer_screenshot(path);
}

/* models: import two Mixamo characters as humanoids, open the Avatar window, and play one
 * character's dance on the other (retargeting). Needs LUXORA_SMOKE_FBX_DIR (CI downloads them). */
static char g_md_char[LX_REF_MAX], g_md_dance[LX_REF_MAX];
static LxEntity g_md_ent;
static void smoke_shot(const char *name) {
    const char *shot = getenv("LUXORA_SMOKE_SHOT");
    if (!shot || !shot[0]) return;
    char dir[LX_PATH_MAX], path[LX_PATH_MAX];
    lx_path_parent(dir, sizeof dir, shot);
    lx_path_join(path, sizeof path, dir[0] ? dir : ".", name);
    lx_renderer_screenshot(path);
}
static bool copy_model(const char *dir, const char *name, char *ref_out) {
    char src[LX_PATH_MAX], dst_dir[LX_PATH_MAX], dst[LX_PATH_MAX];
    lx_path_join(src, sizeof src, dir, name);
    size_t n;
    char *data = lx_file_read(src, &n);
    if (!data) return false;
    lx_path_join(dst_dir, sizeof dst_dir, ED.project.assets, "Models");
    lx_mkdir_p(dst_dir);
    lx_path_join(dst, sizeof dst, dst_dir, name);
    bool ok = lx_file_write(dst, data, n);
    lx_free(data);
    snprintf(ref_out, LX_REF_MAX, "Models/%s", name);
    /* Humanoid, avatar mapped from the bone names */
    LxModel *m = lx_asset_model(ref_out);
    if (!m) return false;
    LxModelImport imp = *lx_model_settings(m);
    imp.rig = LX_RIG_HUMANOID;
    int mapped = lx_avatar_automap(m, imp.avatar);
    ok = ok && lx_model_import_save(dst, &imp);
    lx_model_reload(ref_out);
    SMOKE_CHECK(mapped >= 20 && lx_avatar_is_valid(imp.avatar, NULL, 0), "%s: avatar automapped (%d bones)", name, mapped);
    return ok;
}
static void s_model_import(void) {
    const char *dir = getenv("LUXORA_SMOKE_FBX_DIR");
    if (!dir || !dir[0]) { LX_INFO("[smoke] LUXORA_SMOKE_FBX_DIR not set - skipping models"); return; }
    if (!copy_model(dir, "mixamo.fbx", g_md_char) || !copy_model(dir, "Samba Dancing.fbx", g_md_dance)) {
        SMOKE_CHECK(false, "copy the sample models");
        return;
    }
    char path[LX_PATH_MAX];
    lx_asset_path(path, sizeof path, g_md_char);
    ED.selected = 0;
    ed_select_asset(path);
}
static void s_model_inspector_shot(void) {
    if (!g_md_char[0]) return;
    SMOKE_CHECK(find_node(ui_root(ED.ui), NULL, "Configure Avatar...") != NULL, "model inspector shows the Rig section");
    smoke_shot("model_inspector.ppm");
    ed_avatar_window(g_md_char);
}
static void s_avatar_shot(void) {
    if (!g_md_char[0]) return;
    extern UiNode *ui_modal_node(UiCtx *ui);
    SMOKE_CHECK(find_node(ui_modal_node(ED.ui), NULL, "Automap") != NULL, "Avatar window is open");
    smoke_shot("avatar.ppm");
    ui_close_modal(ED.ui);
}
static void s_model_place(void) {
    if (!g_md_char[0]) return;
    g_md_ent = ed_model_place(g_md_char, lx_v3(1.0f, 0, 4.1f), 0);
    LxAnimator *a = g_md_ent ? lx_get_animator(ED.scene, g_md_ent) : NULL;
    SMOKE_CHECK(a != NULL, "placed model has an Animator");
    if (!a) return;
    LxModel *dance = lx_asset_model(g_md_dance);
    snprintf(a->clip, sizeof a->clip, "%s#%s", g_md_dance, dance ? lx_model_clip_name(dance, 0) : "0");
    lx_animator_play(ED.scene, g_md_ent, a->clip, 0);
    lx_animator_update(ED.scene, g_md_ent, 3.4f);   /* the editor's preview: a pose part-way into the dance */
    SMOKE_CHECK(lx_animator_playing(ED.scene, g_md_ent), "another humanoid's clip plays on the character (retargeted)");
    ED.selected = 0;
    ED.cam_pos = lx_v3(1.0f, 1.0f, 6.7f);
    ED.cam_yaw = 0.0f;
    ED.cam_pitch = -6.0f;
}
static LxEntity find_named(LxEntity e, const char *part) {
    for (LxEntity c = lx_entity_first_child(ED.scene, e); c; c = lx_entity_next_sibling(ED.scene, c)) {
        if (strstr(lx_entity_name(ED.scene, c), part)) return c;
        LxEntity d = find_named(c, part);
        if (d) return d;
    }
    return 0;
}
static void s_model_anim_shot(void) {
    if (!g_md_ent) return;
    smoke_shot("animated_character.ppm");
}
static void s_model_reset(void) {
    if (!g_md_ent) return;
    LxEntity hips = find_named(g_md_ent, "Hips");
    LxQuat before = hips ? lx_entity_rotation(ED.scene, hips) : lx_quat_identity();
    lx_animator_reset_pose(ED.scene, g_md_ent);
    LxQuat after = hips ? lx_entity_rotation(ED.scene, hips) : lx_quat_identity();
    SMOKE_CHECK(!lx_animator_playing(ED.scene, g_md_ent) && (!hips || fabsf(before.w - after.w) + fabsf(before.y - after.y) > 1e-4f),
                "stopping the preview returns to the rest pose");
}
static float g_md_hips_y;
static void s_model_play(void) {
    if (!g_md_ent) return;
    ed_play();
    SMOKE_CHECK(ED.play == ED_PLAYING, "entered play mode with a character");
}
static void s_model_playing(void) {
    if (!g_md_ent) return;
    LxEntity c = lx_entity_find(ED.scene, "mixamo");
    SMOKE_CHECK(c && lx_animator_playing(ED.scene, c) && lx_animator_time(ED.scene, c) > 0.05f, "character animates in play mode (t=%.2f)",
                c ? lx_animator_time(ED.scene, c) : -1.0f);
    g_md_hips_y = 0;
}
/* Stop is clicked while the frame is being recorded: the play scene (and its animated character's
 * GPU buffers) is destroyed while that frame still uses them */
static bool g_stop_in_frame;
void ed_smoke_in_frame(void) {
    if (!g_stop_in_frame) return;
    g_stop_in_frame = false;
    ed_stop();
}
static void s_model_stop(void) {
    if (!g_md_ent) return;
    g_stop_in_frame = true;
}
static void s_model_stopped(void) {
    if (!g_md_ent) return;
    SMOKE_CHECK(ED.play == ED_EDIT && lx_entity_find(ED.scene, "mixamo"), "stopped play mode, the character is back in the edit scene");
}
/* a folder of 4K textures: the editor keeps running while thumbnails are made, and they all arrive */
static char g_big_dir[LX_PATH_MAX];
static double g_big_last, g_big_worst;
static bool g_big_skip;
static double g_frame_times[32], g_frame_prev, g_big_limit = 0.4;
static int g_frame_n;
static bool g_big_done;
static void s_big_make(void) {
    lx_path_join(g_big_dir, sizeof g_big_dir, ED.project.assets, "Textures/Big 4K Textures With Long Names");
    lx_mkdir_p(g_big_dir);
    int n = 4096;
    uint8_t *px = lx_alloc((size_t)n * n * 4);
    uint32_t r = 12345;
    for (int img = 0; img < 4; img++) {
        for (size_t i = 0; i < (size_t)n * n; i++) {
            r = r * 1664525u + 1013904223u;
            px[i * 4] = (uint8_t)((i % (size_t)n) * 255 / (size_t)n);
            px[i * 4 + 1] = (uint8_t)(r >> 24);
            px[i * 4 + 2] = (uint8_t)(img * 60);
            px[i * 4 + 3] = 255;
        }
        size_t sz;
        uint8_t *png = lx_png_encode(px, n, n, &sz);
        char path[LX_PATH_MAX], name[96];
        snprintf(name, sizeof name, "Ch47_nonPBR_MovementAnimsetPro_Texture_Albedo_%d.png", img);
        lx_path_join(path, sizeof path, g_big_dir, name);
        lx_file_write(path, png, sz);
        lx_free(png);
    }
    lx_free(px);
}
static void s_big_open(void) {
    /* a software GPU (CI's lavapipe) draws every frame slowly: allow a few normal frames' worth */
    int n = g_frame_n < 32 ? g_frame_n : 32;
    double t[32];
    memcpy(t, g_frame_times, sizeof t);
    for (int i = 0; i < n; i++)
        for (int j = i + 1; j < n; j++) if (t[j] < t[i]) { double x = t[i]; t[i] = t[j]; t[j] = x; }
    double typical = n ? t[n / 2] : 0;   /* median: the 4K files being written aren't a normal frame */
    g_big_limit = typical * 4 > 0.4 ? typical * 4 : 0.4;
    ED.content_list_view = false;   /* tiles */
    ed_content_open_dir(g_big_dir);
    g_big_last = lx_time();
    g_big_worst = 0;
}
/* runs every frame while waiting */
static double g_big_start;
static void s_big_check(void);
static void big_watch(void) {
    if (g_big_done || !g_big_last) return;
    double now = lx_time();
    if (g_big_skip) g_big_skip = false;
    else if (now - g_big_last > g_big_worst) g_big_worst = now - g_big_last;
    g_big_last = now;
    if (!g_big_start) g_big_start = now;
    /* done when every picture is in, or after 60 s */
    LxDirEntry *e;
    int n = lx_dir_list(g_big_dir, &e), ready = 0;
    for (int i = 0; i < n; i++) {
        char p[LX_PATH_MAX];
        lx_path_join(p, sizeof p, g_big_dir, e[i].name);
        ready += ed_thumb_get(p, e[i].size, 128, NULL, NULL, NULL) != 0;
    }
    lx_free(e);
    if ((n && ready == n && now - g_big_start > 0.5) || now - g_big_start > 60) {
        LX_INFO("[smoke] thumbnails ready after %.1f s", now - g_big_start);
        s_big_check();
    }
}
static void s_big_check(void) {
    g_big_done = true;
    LxDirEntry *e;
    int n = lx_dir_list(g_big_dir, &e), ready = 0;
    for (int i = 0; i < n; i++) {
        char p[LX_PATH_MAX];
        lx_path_join(p, sizeof p, g_big_dir, e[i].name);
        ready += ed_thumb_get(p, e[i].size, 128, NULL, NULL, NULL) != 0;
    }
    lx_free(e);
    SMOKE_CHECK(n == 4 && ready == n, "4K texture thumbnails made in the background (%d of %d)", ready, n);
    SMOKE_CHECK(g_big_worst < g_big_limit, "the editor kept running while they loaded (slowest frame %.0f ms, limit %.0f ms)", g_big_worst * 1000, g_big_limit * 1000);
    /* names fit their tiles */
    bool fit = true;
    for (UiNode *tl = ED.content_grid ? ED.content_grid->first : NULL; tl; tl = tl->next)
        for (UiNode *c = tl->first; c; c = c->next)
            if (c->type == UI_LABEL && c->text[0] && c->w > ED.content_tile) fit = false;
    SMOKE_CHECK(fit, "file names stay inside their tiles");
    char lib[LX_PATH_MAX];
    lx_path_join(lib, sizeof lib, ED.project.root, "Library/Thumbnails");
    LxDirEntry *t;
    int tc = lx_dir_list(lib, &t);
    lx_free(t);
    SMOKE_CHECK(tc >= 4, "thumbnails saved for next time (%d files)", tc);
    smoke_shot("content_browser_4k.ppm");
}
static void s_quit_cancel(void) {
    UiNode *cancel = find_node(ui_root(ED.ui), NULL, "Cancel");
    extern UiNode *ui_modal_node(UiCtx *ui);
    if (!cancel) cancel = find_node(ui_modal_node(ED.ui), NULL, "Cancel");
    SMOKE_CHECK(cancel != NULL, "save prompt has Cancel");
    if (cancel) cancel->on_click(cancel);
    SMOKE_CHECK(!ui_has_modal(ED.ui) && !ED.quit && ED.dirty, "Cancel keeps the editor open with the changes");
    ED.dirty = false;
}

#include "app_icon.h"
static void s_game_icon(void) {
    /* a custom game icon: written as a PNG into the project and picked in Build Settings */
    int w, h;
    uint8_t *px = lx_png_decode(lx_app_icon_64_png, sizeof lx_app_icon_64_png, &w, &h);
    uint8_t *big = lx_image_resize(px, w, h, 256, 256);
    size_t n;
    uint8_t *png = lx_png_encode(big, 256, 256, &n);
    char dir[LX_PATH_MAX], path[LX_PATH_MAX];
    lx_path_join(dir, sizeof dir, ED.project.assets, "Textures");
    lx_mkdir_p(dir);
    lx_path_join(path, sizeof path, dir, "GameIcon.png");
    SMOKE_CHECK(lx_file_write(path, png, n), "write a game icon image");
    lx_free(png); lx_free(big); lx_free(px);
    lx_strcpy(ED.project.build.icon, sizeof ED.project.build.icon, "Textures/GameIcon.png");
    lx_project_save(&ED.project);
    ed_build_settings();
    LxProject check;
    SMOKE_CHECK(lx_project_load(&check, ED.project.root) && !strcmp(check.build.icon, "Textures/GameIcon.png"), "game icon saved in the project");
}

static UiNode *g_first_widget;
static void s_mat_select(void) {
    char p[LX_PATH_MAX];
    lx_path_join(p, sizeof p, ED.project.assets, "Materials/Ground.lxmat");
    ED.selected = 0;
    ed_select_asset(p);
}
static void s_mat_capture(void) {
    g_first_widget = find_node(ED.inspector, &lx_asset_material("Materials/Ground.lxmat")->roughness, NULL);
    SMOKE_CHECK(g_first_widget != NULL, "material inspector shows a roughness slider");
}
static void s_mat_edit(void) {
    UiNode *n = find_node(ED.inspector, &lx_asset_material("Materials/Ground.lxmat")->roughness, NULL);
    SMOKE_CHECK(n == g_first_widget && n, "material inspector widgets are stable across frames (not rebuilt)");
    if (n) { *n->f = 0.123f; n->on_change(n); }
}
static void s_mat_verify(void) {
    char p[LX_PATH_MAX];
    lx_path_join(p, sizeof p, ED.project.assets, "Materials/Ground.lxmat");
    LxMaterial m;
    SMOKE_CHECK(lx_material_load(&m, p) && fabsf(m.roughness - 0.123f) < 1e-4f, "material edit saved to disk (roughness %.3f)", (double)m.roughness);
}
static void s_make_editable(void) {
    ed_select(lx_entity_find(ED.scene, "Cube"));
    ED.inspector_dirty = true;
}
static void s_make_editable_click(void) {
    UiNode *b = find_node(ED.inspector, NULL, "Make Editable Copy");
    SMOKE_CHECK(b != NULL, "built-in material offers Make Editable Copy");
    if (b) b->on_click(b);
}
static void s_make_editable_verify(void) {
    LxMeshRenderer *mr = lx_get_mesh(ED.scene, lx_entity_find(ED.scene, "Cube"));
    char p[LX_PATH_MAX];
    lx_asset_path(p, sizeof p, mr ? mr->material : "");
    SMOKE_CHECK(mr && !strncmp(mr->material, "Materials/", 10) && lx_file_exists(p), "cube now uses an editable material (%s)", mr ? mr->material : "-");
    UiNode *slider = mr ? find_node(ED.inspector, &lx_asset_material(mr->material)->metallic, NULL) : NULL;
    SMOKE_CHECK(slider != NULL, "material properties are editable inline on the Mesh Renderer");
}

static void s_create_all(void) {
    static const char *what[] = {"Empty", "Cube", "Sphere", "Plane", "Cylinder", "Capsule", "Camera", "Directional Light",
                                 "Point Light", "Spot Light", "Reflection Probe", "Audio Source", "Crowd"};
    for (int i = 0; i < 13; i++) ed_create(what[i]);
}
static void s_undo(void) { for (int i = 0; i < 4; i++) ed_undo(); }
static void s_redo(void) { for (int i = 0; i < 2; i++) ed_redo(); }
static void s_select_cube(void) { ed_select(lx_entity_find(ED.scene, "Cube")); ED.gizmo = ED_GIZMO_ROTATE; }
static void s_duplicate(void) { ed_duplicate_selected(); ED.gizmo = ED_GIZMO_SCALE; }
static void s_focus(void) { ed_focus_selected(); }
static void s_delete(void) { ed_delete_selected(); }
static void s_settings(int c) { ui_close_modal(ED.ui); ed_project_settings(c); }
static void s_set0(void) { s_settings(0); }
static void s_set1(void) { s_settings(1); }
static void s_set2(void) { s_settings(2); }
static void s_set3(void) { s_settings(3); }
static void s_set4(void) { s_settings(4); }
static void s_set5(void) { s_settings(5); }
static LxEntity g_phys_cube, g_player;
static float g_cube_y0;
static void s_physics_objects(void) {
    g_phys_cube = ed_create("Physics Cube");
    g_player = ed_create("Character");
    g_cube_y0 = lx_entity_world_position(ED.scene, g_phys_cube).y;
    SMOKE_CHECK(lx_get_rigidbody(ED.scene, g_phys_cube) && lx_get_collider(ED.scene, g_phys_cube), "Physics Cube has a collider and a rigidbody");
    SMOKE_CHECK(lx_get_character(ED.scene, g_player) != NULL, "Character has a character controller");
    ed_select(g_phys_cube);   /* inspector shows the physics sections, viewport the wireframe */
}
/* terrain: create, sculpt (one undo step), undo/redo, grow by a chunk, saved with the scene */
static float g_terrain_h;
static void s_terrain_create(void) {
    LxEntity e = ed_create("Terrain");
    ed_select(e);
    SMOKE_CHECK(e && lx_get_terrain(ED.scene, e) && lx_terrain_chunk_count(ED.scene, e) == 1, "Create > Terrain makes a terrain with one chunk");
}
static void s_terrain_sculpt(void) {
    LxEntity e = lx_entity_find(ED.scene, "Terrain");
    SMOKE_CHECK(find_clickable(ED.inspector, "Raise") && find_clickable(ED.inspector, "Paint") && find_clickable(ED.inspector, "Expand"),
                "the Terrain inspector shows its modes and tools");
    UiNode *paint = find_clickable(ED.inspector, "Paint");
    if (paint) paint->on_click(paint);   /* to the Paint mode: rebuilt next frame */
    LxTerrainBrush b = {LX_TERRAIN_RAISE, 10, 1, 0.5f, 0, 4, 0};
    lx_terrain_begin_stroke(ED.scene, e);
    for (int i = 0; i < 10; i++) lx_terrain_brush(ED.scene, e, lx_v3(0, 0, 0), &b, 0.1f);
    lx_terrain_end_stroke(ED.scene, e);
    ed_mark_changed();
    ed_commit();
    g_terrain_h = 0;
    lx_terrain_height(ED.scene, 0, 0, &g_terrain_h);
    SMOKE_CHECK(g_terrain_h > 0.2f, "a Raise stroke lifts the ground (%.2f m)", (double)g_terrain_h);
    ed_undo();
}
static void s_terrain_undo(void) {
    SMOKE_CHECK(find_clickable(ED.inspector, "Add Texture") != NULL, "Paint shows the ground textures");
    UiNode *shape = find_clickable(ED.inspector, "Shape");
    if (shape) shape->on_click(shape);
    float h = -1;
    lx_terrain_height(ED.scene, 0, 0, &h);
    SMOKE_CHECK(fabsf(h) < 0.01f, "Undo flattens it again (%.2f m)", (double)h);
    ed_redo();
}
static void s_terrain_grow(void) {
    float h = -1;
    lx_terrain_height(ED.scene, 0, 0, &h);
    SMOKE_CHECK(fabsf(h - g_terrain_h) < 0.01f, "Redo brings the hill back");
    LxEntity e = lx_entity_find(ED.scene, "Terrain");
    SMOKE_CHECK(lx_terrain_add_chunk(ED.scene, e, 1, 0) && lx_terrain_chunk_count(ED.scene, e) == 2, "Add Chunk grows the terrain");
    ed_mark_changed();
    ed_commit();
}
static void s_terrain_saved(void) {
    LxTerrainComponent *t = lx_get_terrain(ED.scene, lx_entity_find(ED.scene, "Terrain"));
    char ref[LX_REF_MAX], p[LX_PATH_MAX];
    snprintf(ref, sizeof ref, "%s/c_1_0.lxchunk", t ? t->folder : "?");
    lx_asset_path(p, sizeof p, ref);
    SMOKE_CHECK(t && lx_file_exists(p) && !lx_terrain_unsaved(ED.scene), "saving the scene writes the terrain's chunks (%s)", ref);
}
/* the new project's sample script (Assets/Scripts/game.c) is compiled by the built-in compiler */
static LxEntity g_spinner;
static float g_spin0;
static void s_script_compiled(void) {
    SMOKE_CHECK(!ed_scripts_supported() || lx_behaviour_find("Spinner") != NULL, "the sample script compiled and registered Spinner");
    SMOKE_CHECK(ed_script_errors() == 0, "no script errors");
}
static void s_script_attach(void) {
    if (!lx_behaviour_find("Spinner")) return;
    g_spinner = ed_create("Cube");
    lx_add_behaviour(ED.scene, g_spinner, "Spinner");
    g_spin0 = lx_entity_euler(ED.scene, g_spinner).y;
}
static void s_script_ran(void) {
    if (!g_spinner) return;
    float y = lx_entity_euler(ED.scene, g_spinner).y;
    SMOKE_CHECK(fabsf(y - g_spin0) > 0.5f, "the script behaviour runs in play mode (%.1f -> %.1f)", g_spin0, y);
}
static void s_physics_fell(void) {
    float y = lx_entity_world_position(ED.scene, g_phys_cube).y;
    SMOKE_CHECK(y < g_cube_y0 - 0.01f, "the physics cube falls in play mode (%.2f -> %.2f)", g_cube_y0, y);
}
static void s_build_settings(void) { ui_close_modal(ED.ui); ed_build_settings(); }
static void s_about(void) { ui_close_modal(ED.ui); ed_about(); }
static void s_shortcuts(void) { ui_close_modal(ED.ui); ed_shortcuts_help(); }
static void s_close(void) { ui_close_modal(ED.ui); ui_close_popups(ED.ui); }
static void s_tabs(void) {
    static int t;
    if (ED.bottom_tabs) ED.bottom_tabs->tab_index = t % 4;
    if (ED.inspector_tabs) ED.inspector_tabs->tab_index = t % 3;
    t++;
}
static void s_play(void) { ed_play(); }
static void s_pause(void) { ed_pause(); }
static void s_step(void) { ed_step(); }
static void s_stop(void) { ed_stop(); }
static void s_material(void) {
    char p[LX_PATH_MAX];
    lx_path_join(p, sizeof p, ED.project.assets, "Materials/Ground.lxmat");
    ed_select_asset(p);
}
static void s_asset_none(void) { ed_select_asset(""); ed_select(lx_entity_find(ED.scene, "Directional Light")); }
static void s_content_folder(void) {
    char p[LX_PATH_MAX];
    lx_path_join(p, sizeof p, ED.project.assets, "Scenes");
    ed_content_open_dir(p);
    ED.content_list_view = !ED.content_list_view;
}
static void s_content_root(void) { ed_content_open_dir(ED.project.assets); }
static void s_save(void) { ed_save_scene(); }
static void s_new_scene(void) { ED.dirty = false; ed_new_scene("Smoke Scene"); }
static void s_reopen(void) { ED.dirty = false; ed_open_scene(ED.project.startup_scene); }
static void s_layout(void) { ed_set_mode(ED_MODE_EDITOR); }
static void s_menu(void) {
    extern void ed_create_menu_at(float x, float y);
    ed_create_menu_at(100, 100);
}
static void s_game_view(void) { ED.game_view = !ED.game_view; ED.show_stats = !ED.show_stats; }
/* renaming the open scene in the Content Browser: saving goes to the new file, nothing comes back under the old name */
static void s_rename_scene(void) {
    char ref0[LX_REF_MAX], from[LX_PATH_MAX], to[LX_PATH_MAX];
    lx_strcpy(ref0, sizeof ref0, ED.scene_ref);
    SMOKE_CHECK(ref0[0] != 0, "the scene has been saved to a file");
    if (!ref0[0]) return;
    bool was_startup = !strcmp(ED.project.startup_scene, ref0);
    lx_asset_path(from, sizeof from, ref0);
    lx_asset_path(to, sizeof to, "Scenes/Renamed Smoke.lxscene");
    SMOKE_CHECK(ed_asset_rename(from, to), "rename the open scene");
    SMOKE_CHECK(!strcmp(ED.scene_ref, "Scenes/Renamed Smoke.lxscene"), "the open scene follows its file");
    SMOKE_CHECK(!strcmp(lx_scene_name(ED.scene), "Renamed Smoke"), "the scene takes its new name");
    if (was_startup) SMOKE_CHECK(!strcmp(ED.project.startup_scene, ED.scene_ref), "the startup scene follows it");
    ED.dirty = true;
    ed_save_scene();
    SMOKE_CHECK(!lx_file_exists(from), "saving doesn't bring the old file back");
    char *text = lx_file_read(to, NULL);
    SMOKE_CHECK(text && strstr(text, "name = Renamed Smoke"), "the renamed file has the scene in it");
    lx_free(text);
    /* back to how it was, for the steps after this */
    SMOKE_CHECK(ed_asset_rename(to, from), "rename it back");
    SMOKE_CHECK(!strcmp(ED.scene_ref, ref0), "the open scene follows it back");
}
static void s_rename_dialog(void) { ed_rename_dialog(lx_entity_find(ED.scene, "Cube")); }

/* the State Graph editor on the sample's Patroller */
static void sg_shot(const char *name) {
    const char *shot = getenv("LUXORA_SMOKE_SHOT");
    if (!shot || !shot[0]) return;
    char dir[LX_PATH_MAX], path[LX_PATH_MAX];
    lx_path_parent(dir, sizeof dir, shot);
    lx_path_join(path, sizeof path, dir[0] ? dir : ".", name);
    lx_renderer_screenshot(path);
    g_big_skip = true;   /* a slow screenshot (read back at the end of the frame) isn't a slow editor frame */
}
static UiNode *find_hint(UiNode *n, const char *hint) {
    if (!n) return NULL;
    if (n->type == UI_TEXTFIELD && strstr(n->hint, hint)) return n;
    for (UiNode *c = n->first; c; c = c->next) { UiNode *r = find_hint(c, hint); if (r) return r; }
    return NULL;
}
static int g_sg_actions;
static int sg_action_count(void) {
    LxGraph *g = lx_asset_graph("Graphs/Patroller.lxgraph");
    LxGraphState *st = g ? lx_graph_find_state(g, "Go to B") : NULL;
    return st ? st->action_count : -1;
}
static void s_sg_open(void) {
    LxEntity e = lx_entity_find(ED.scene, "Patroller");
    SMOKE_CHECK(e && lx_get_state_graph(ED.scene, e), "the sample has a Patroller with a State Graph");
    if (!e) return;
    ed_graph_edit(e, 0);
    SMOKE_CHECK(ED.view_tabs && ED.view_tabs->tab_index == 1 && ge_graph() && ge_graph()->state_count == 5, "State Graph editor shows its graph");
    SMOKE_CHECK(ed_graph_select_state("Go to B"), "select a state");
    g_sg_actions = sg_action_count();
}
static void s_sg_browser(void) {
    UiNode *b = find_node(ui_root(ED.ui), NULL, "Action Browser");
    SMOKE_CHECK(b != NULL, "Action Browser button in the bottom bar");
    if (b) ui_test_click(ED.ui, b, false);
    UiNode *w[8];
    SMOKE_CHECK(ui_window_nodes(ED.ui, w, 8) == 1 && GE.ab_win, "the Action Browser opens as a window");
}
static void s_sg_search(void) {
    UiNode *w[8];
    int n = ui_window_nodes(ED.ui, w, 8);
    UiNode *f = n ? find_hint(w[0], "Search actions") : NULL;
    SMOKE_CHECK(f != NULL, "Action Browser search field");
    if (f) ui_test_type(ED.ui, f, "rotate");
}
static void s_sg_clear(void) {
    SMOKE_CHECK(!strcmp(GE.ab_sel, "Rotate"), "searching picks the first match (%s)", GE.ab_sel);
    UiNode *w[8];
    int n = ui_window_nodes(ED.ui, w, 8);
    UiNode *f = n ? find_hint(w[0], "Search actions") : NULL;
    if (f) ui_test_type(ED.ui, f, "");   /* leaving the field must not add anything */
    SMOKE_CHECK(sg_action_count() == g_sg_actions, "clearing the search adds nothing");
}
static void s_sg_shot(void) { sg_shot("state_graph.ppm"); }
static void s_sg_pick(void) {
    UiNode *w[8];
    int n = ui_window_nodes(ED.ui, w, 8);
    UiNode *it = n ? find_node(w[0], NULL, "Translate") : NULL;
    SMOKE_CHECK(it != NULL, "Translate is listed");
    if (it) ui_test_click(ED.ui, it, false);
    SMOKE_CHECK(!strcmp(GE.ab_sel, "Translate") && sg_action_count() == g_sg_actions, "clicking an action selects it (%s), nothing added", GE.ab_sel);
}
static void s_sg_picked(void) {
    UiNode *w[8];
    int n = ui_window_nodes(ED.ui, w, 8);
    UiNode *it = n ? find_node(w[0], NULL, "Translate") : NULL;
    SMOKE_CHECK(it && it->bg == UI_HEX(0x2b4a86) && it->bg_hover != 0, "the clicked action is highlighted, also under the mouse");
}
/* a long description (Character Move) mustn't push the Add button out of the details panel */
static void s_sg_long(void) {
    UiNode *w[8];
    int n = ui_window_nodes(ED.ui, w, 8);
    UiNode *it = n ? find_node(w[0], NULL, "Character Move") : NULL;
    if (it) ui_test_click(ED.ui, it, false);
}
static void s_sg_long_check(void) {
    UiNode *w[8];
    int n = ui_window_nodes(ED.ui, w, 8);
    UiNode *b = n ? find_node(w[0], NULL, "Add Action To State") : NULL, *win = n ? w[0] : NULL;
    SMOKE_CHECK(!strcmp(GE.ab_sel, "Character Move") && b && win && b->h > 0 && b->y + b->h <= win->y + win->h - 2,
                "the Add button stays in view under a long description (button bottom %.0f, window bottom %.0f)", b ? b->y + b->h : -1, win ? win->y + win->h : -1);
    UiNode *it = n ? find_node(w[0], NULL, "Translate") : NULL;   /* back to Translate for the next steps */
    if (it) ui_test_click(ED.ui, it, false);
}
static void s_sg_add(void) {
    UiNode *w[8];
    int n = ui_window_nodes(ED.ui, w, 8);
    UiNode *b = n ? find_node(w[0], NULL, "Add Action To State") : NULL;
    SMOKE_CHECK(b && !b->disabled, "Add Action To State is enabled");
    if (b) ui_test_click(ED.ui, b, false);
    SMOKE_CHECK(sg_action_count() == g_sg_actions + 1, "the action was added (%d)", sg_action_count());
}
/* every asset parameter of every built-in action must name a kind the picker can list */
static void s_action_asset_kinds(void) {
    int checked = 0, bad = 0;
    char first[160] = "";
    for (int i = 0; i < lx_fsm_action_count(); i++) {
        const LxFsmActionDesc *d = lx_fsm_action_at(i);
        for (int k = 0; d && k < LX_FSM_MAX_PARAMS && d->params[k].name; k++) {
            if (d->params[k].type != LX_FSM_ASSET) continue;
            checked++;
            if (ed_picker_kind_known(d->params[k].options)) continue;
            bad++;
            if (!first[0])
                snprintf(first, sizeof first, "%s / %s wants \"%s\"", d->name, d->params[k].name,
                         d->params[k].options ? d->params[k].options : "(none)");
        }
    }
    SMOKE_CHECK(bad == 0, "all %d asset parameters name a kind the picker can list (%d bad%s%s)", checked, bad,
                first[0] ? ": " : "", first);
}
static void s_sg_saved(void) {
    char path[LX_PATH_MAX];
    lx_asset_path(path, sizeof path, "Graphs/Patroller.lxgraph");
    char *t = lx_file_read(path, NULL);
    SMOKE_CHECK(t && strstr(t, "type = Translate"), "the clicked action was added and saved");
    lx_free(t);
    ge_undo();
    SMOKE_CHECK(sg_action_count() == g_sg_actions, "graph undo removes it again");
    ge_action_browser_toggle();
    UiNode *w[8];
    SMOKE_CHECK(ui_window_nodes(ED.ui, w, 8) == 0, "the Action Browser closes");
}
static void s_sg_play(void) { ed_play(); }
static void s_sg_playing(void) {
    LxEntity e = lx_entity_find(ED.scene, "Patroller");
    const char *st = e ? lx_fsm_current_state(ED.scene, e, 0) : "";
    SMOKE_CHECK(st[0] != 0, "the graph runs in play mode (%s)", st);
    SMOKE_CHECK(ge_run() != NULL, "the editor shows the running graph");
    sg_shot("state_graph_play.ppm");
}
static uint32_t g_sg_gen;
static void s_sg_load(void) { g_sg_gen = ED.scene_gen; lx_load_scene("Scenes/Main.lxscene"); }   /* what the Load Scene action does */
static void s_sg_loaded(void) {
    SMOKE_CHECK(ED.play != ED_EDIT && ED.scene_gen != g_sg_gen && lx_entity_find(ED.scene, "Patroller"), "Load Scene works in Play mode");
}
static void s_sg_stop(void) { ed_stop(); }
static void s_sg_stopped(void) {
    char err[200] = "";
    SMOKE_CHECK(ED.play == ED_EDIT && ed_graph_check(err, sizeof err), "edit mode again, graph still fine %s", err);
    if (ED.view_tabs) ED.view_tabs->tab_index = 0;
}

/* the game templates: the New Project dialog, then each template made, played and pictured */
static char g_tpl_dir[LX_PATH_MAX];
static void s_tpl_close(void) {
    char parent[LX_PATH_MAX];   /* the template projects go next to the smoke project */
    lx_path_parent(parent, sizeof parent, ED.project.root);
    lx_path_join(g_tpl_dir, sizeof g_tpl_dir, parent, "luxora_smoke_templates");
    lx_path_remove(g_tpl_dir);
    lx_mkdir_p(g_tpl_dir);
    ED.dirty = false;
    ED.in_frame = true;
    ed_request_close_project();
    ED.in_frame = false;
}
static void s_tpl_dialog(void) {
    UiNode *b = find_node(ui_root(ED.ui), NULL, "New Project");
    SMOKE_CHECK(ED.mode != ED_MODE_EDITOR && b && b->on_click, "the Project Manager has New Project");
    if (b && b->on_click) b->on_click(b);
}
static void s_tpl_pick(void) {
    UiNode *dlg = ui_modal_node(ED.ui);   /* the dialog floats over the root */
    UiNode *fps = find_label(dlg, "First Person Shooter"), *tps = find_label(dlg, "Third Person Action");
    SMOKE_CHECK(fps && tps, "the dialog offers the game templates");
    UiNode *card = fps ? fps->parent->parent : NULL;   /* label > top row > card */
    if (card && card->on_click) card->on_click(card);
    SMOKE_CHECK(card && card->selected, "the FPS card is selected");
}
static void s_tpl_dialog_shot(void) { sg_shot("new_project.ppm"); }
static void tpl_open(LxProjectTemplate tpl, const char *name) {
    ui_close_modal(ED.ui);
    LxProject p;
    bool ok = lx_project_create(&p, g_tpl_dir, name, tpl);
    SMOKE_CHECK(ok, "%s project created", name);
    if (!ok) return;
    ED.in_frame = true;
    ed_open_project(p.root);
    ED.in_frame = false;
}
static void s_tpl_fps(void) { tpl_open(LX_TEMPLATE_FPS, "Shooter"); }
static void s_tpl_tps(void) { tpl_open(LX_TEMPLATE_THIRD_PERSON, "Adventure"); }
static void s_tpl_play(void) {
    SMOKE_CHECK(ED.has_project && ED.scene && lx_entity_find(ED.scene, "Player"), "the template scene opens");
    ed_play();
}
static void tpl_playing(const char *shot, const char *player_script) {
    LxEntity p = lx_entity_find(ED.scene, "Player");
    LxBehaviourRef *b = p ? lx_get_behaviour(ED.scene, p) : NULL;
    SMOKE_CHECK(b && !strcmp(b->name, player_script) && lx_behaviour_find(player_script), "the template's scripts compiled and run (%s)", b ? b->name : "none");
    SMOKE_CHECK(lx_fsm_global_float("Game Phase") == 0 && lx_fsm_global_float("Health") > 0 && lx_fsm_global_float("Max Health") == 100, "the game is playing (phase %g, health %g / %g)", lx_fsm_global_float("Game Phase"), lx_fsm_global_float("Health"), lx_fsm_global_float("Max Health"));
    SMOKE_CHECK(lx_mouse_lock_wanted(), "the game asks for the mouse");
    sg_shot(shot);
}
static void s_tpl_fps_playing(void) { tpl_playing("fps_template.ppm", "FPS Player"); }
static void s_tpl_tps_playing(void) { tpl_playing("tps_template.ppm", "TPS Player"); }
static void s_tpl_stop(void) {
    ED.in_frame = true;
    ed_stop();
    ED.in_frame = false;
}
static void s_tpl_stopped(void) {
    SMOKE_CHECK(ED.play == ED_EDIT && !lx_mouse_locked() && lx_mouse_shown(), "stopping gives the mouse back");
}

/* point light shadows on the real renderer: a light between two walls, pictured with its shadows off and on;
 * the floor behind each wall must go dark (two different cube faces), open floor must not change */
static LxEntity g_ls_light;
static bool g_ls_gi, g_ls_ssr;
static float g_ls_ambient;
static LxEntity g_ls_suns[8];
static int g_ls_nsun;
static const LxVec3 LS_O = {1000, 0, 0};
/* the picture checks compare brightness at points: lens effects (glow, darker corners, AO) stay out of them */
static LxGraphicsSettings g_plain_keep;
static void pictures_plain(bool on) {
    LxGraphicsSettings *g = lx_graphics_settings();
    if (on) {
        g_plain_keep = *g;
        g->ao_enabled = g->bloom_enabled = g->godrays_enabled = false;
        g->vignette = g->film_grain = g->chromatic_aberration = 0;
    } else {
        g->ao_enabled = g_plain_keep.ao_enabled; g->bloom_enabled = g_plain_keep.bloom_enabled; g->godrays_enabled = g_plain_keep.godrays_enabled;
        g->vignette = g_plain_keep.vignette; g->film_grain = g_plain_keep.film_grain; g->chromatic_aberration = g_plain_keep.chromatic_aberration;
    }
}
static void s_ls_setup(void) {
    LxScene *s = ED.scene;
    pictures_plain(true);
    ED.game_view = false;
    ED.selected = 0;
    LxGraphicsSettings *g = lx_graphics_settings();
    g_ls_gi = g->gi_enabled; g_ls_ssr = g->ssr_enabled;
    g->gi_enabled = false;   /* nothing that keeps changing between the two pictures */
    g->ssr_enabled = false;
    /* only the test lamp lights the test floor: the sun and the sky go dark for the two pictures */
    g_ls_nsun = 0;
    for (int i = 0; i < lx_scene_entity_count(s) && g_ls_nsun < 8; i++) {
        LxEntity e = lx_scene_entity_at(s, i);
        LxLight *sl = e ? lx_get_light(s, e) : NULL;
        if (sl && sl->type == LX_LIGHT_DIRECTIONAL && lx_entity_active(s, e)) { lx_entity_set_active(s, e, false); g_ls_suns[g_ls_nsun++] = e; }
    }
    g_ls_ambient = lx_scene_environment(s)->ambient_intensity;
    lx_scene_environment(s)->ambient_intensity = 0.02f;
    LxEntity floor = lx_spawn_primitive(s, LX_PRIM_PLANE, "LS Floor", LS_O);
    lx_entity_set_scale(s, floor, lx_v3(4, 1, 4));
    LxEntity w1 = lx_spawn_primitive(s, LX_PRIM_CUBE, "LS Wall X", lx_add3(LS_O, lx_v3(3, 1, 0)));
    lx_entity_set_scale(s, w1, lx_v3(0.4f, 2, 3));
    LxEntity w2 = lx_spawn_primitive(s, LX_PRIM_CUBE, "LS Wall Z", lx_add3(LS_O, lx_v3(0, 1, -3)));
    lx_entity_set_scale(s, w2, lx_v3(3, 2, 0.4f));
    g_ls_light = lx_entity_create(s, "LS Lamp");
    lx_entity_set_position(s, g_ls_light, lx_add3(LS_O, lx_v3(0, 1.5f, 0)));
    LxLight *l = lx_add_light(s, g_ls_light, LX_LIGHT_POINT);
    l->color = lx_v3(1, 1, 1);
    l->intensity = 40;
    l->range = 25;
    l->cast_shadows = false;
    ED.cam_pos = lx_add3(LS_O, lx_v3(0, 20, 0.01f));
    ED.cam_yaw = 0;
    ED.cam_pitch = -89.5f;
}
static void s_ls_shot_off(void) { sg_shot("light_shadows_off.ppm"); }
static void s_ls_on(void) { lx_get_light(ED.scene, g_ls_light)->cast_shadows = true; }
static void s_ls_shot_on(void) { sg_shot("light_shadows_on.ppm"); }
static unsigned char *ls_ppm(const char *name, int *w, int *h) {
    const char *shot = getenv("LUXORA_SMOKE_SHOT");
    char dir[LX_PATH_MAX], path[LX_PATH_MAX];
    lx_path_parent(dir, sizeof dir, shot);
    lx_path_join(path, sizeof path, dir[0] ? dir : ".", name);
    size_t n = 0;
    unsigned char *t = (unsigned char *)lx_file_read(path, &n);
    if (!t) return NULL;
    int maxv = 0, off = 0;
    if (sscanf((char *)t, "P6 %d %d %d%n", w, h, &maxv, &off) != 3 || (size_t)off + 1 + (size_t)*w * (size_t)*h * 3 > n) { lx_free(t); return NULL; }
    memmove(t, t + off + 1, (size_t)*w * (size_t)*h * 3);
    return t;
}
static float ls_lum(const unsigned char *px, int w, int h, float x, float y) {
    float sum = 0;
    int cnt = 0;
    for (int dy = -3; dy <= 3; dy++)
        for (int dx = -3; dx <= 3; dx++) {
            int X = (int)x + dx, Y = (int)y + dy;
            if (X < 0 || Y < 0 || X >= w || Y >= h) continue;
            const unsigned char *p = px + ((size_t)Y * (size_t)w + (size_t)X) * 3;
            sum += 0.2126f * p[0] + 0.7152f * p[1] + 0.0722f * p[2];
            cnt++;
        }
    return cnt ? sum / (float)cnt : 0;
}
static void s_ls_check(void) {
    LxGraphicsSettings *g = lx_graphics_settings();
    g->gi_enabled = g_ls_gi; g->ssr_enabled = g_ls_ssr;
    for (int i = 0; i < g_ls_nsun; i++) lx_entity_set_active(ED.scene, g_ls_suns[i], true);
    lx_scene_environment(ED.scene)->ambient_intensity = g_ls_ambient;
    const char *shot = getenv("LUXORA_SMOKE_SHOT");
    if (!shot || !shot[0]) { LX_INFO("[smoke] no screenshots on this build - light shadow pictures skipped"); return; }
    int w0, h0, w1, h1;
    unsigned char *off = ls_ppm("light_shadows_off.ppm", &w0, &h0), *on = ls_ppm("light_shadows_on.ppm", &w1, &h1);
    SMOKE_CHECK(off && on && w0 == w1 && h0 == h1, "both light shadow pictures were taken");
    if (off && on && w0 == w1 && h0 == h1) {
        int ww, wh;
        lx_window_size(&ww, &wh);
        float k = ww > 0 ? (float)w0 / (float)ww : 1.0f;   /* UI coordinates to picture pixels */
        static const struct { float x, z; bool behind_wall; const char *what; } P[] = {
            {6.5f, 0, true, "behind the wall on +X"}, {0, -6.5f, true, "behind the wall on -Z"},
            {-5, 0, false, "open floor on -X"}, {0, 5, false, "open floor on +Z"}};
        for (int i = 0; i < 4; i++) {
            LxVec2 sp;
            bool vis = ed_viewport_to_screen(lx_add3(LS_O, lx_v3(P[i].x, 0, P[i].z)), &sp);
            float a = vis ? ls_lum(off, w0, h0, sp.x * k, sp.y * k) : -1, b = vis ? ls_lum(on, w0, h0, sp.x * k, sp.y * k) : -1;
            if (P[i].behind_wall)
                SMOKE_CHECK(vis && a > 20 && b < a * 0.5f, "point light shadow %s (lit %.0f, shadowed %.0f)", P[i].what, a, b);
            else
                SMOKE_CHECK(vis && a > 20 && fabsf(b - a) < a * 0.12f + 3, "no shadow on the %s (%.0f vs %.0f)", P[i].what, a, b);
        }
    }
    lx_free(off);
    lx_free(on);
}

/* Live GI in the template level: three nested levels around the camera, all lit */
static void s_gi_live(void) {
    const LxGiVolume *v = lx_gi_volume();
    SMOKE_CHECK(v->valid && v->casc[0].on && v->casc[1].on, "Live GI is on, with its camera levels");
    double tot[3] = {0, 0, 0};
    int lit = 0;
    for (int l = 0; l < 3 && v->valid; l++) {
        const float *sh = l < 2 ? v->casc[l].sh : v->sh;
        int n = l < 2 ? v->casc[l].res * v->casc[l].res * v->casc[l].res : v->res[0] * v->res[1] * v->res[2];
        double sum = 0;
        for (int i = 0; i < n; i++) sum += sh[i * 12] + sh[i * 12 + 4] + sh[i * 12 + 8];
        tot[l] = sum / n;
        if (sum > 0) lit++;
    }
    SMOKE_CHECK(lit == 3, "every level has light (%.3g %.3g %.3g on average)", tot[0], tot[1], tot[2]);
}

/* ======================================================================
 *  the Animator tab: an animator graph built through the editor
 *
 *  These run before frame 340, where the template phase closes the project and rebuilds the UI, and
 *  each one rebuilds the inspector itself rather than waiting a frame for the panel to do it - so
 *  several can share a frame, and none of them depends on how fast the editor is drawing.
 * ====================================================================== */
/* These steps write the asset to disk on the frame they run, which is not what the editor does on a
 * normal frame, so they are not held to the frame budget - the same reason a screenshot isn't. */
static void an_step_begin(void) { g_big_skip = true; }

/* the content browser's Create menu makes both kinds of graph and opens them; dropping one on an object attaches it */
static void s_create_graphs(void) {
    an_step_begin();
    ed_content_open_dir(ED.project.assets);
    char gp[LX_PATH_MAX], ap[LX_PATH_MAX];
    lx_path_join(gp, sizeof gp, ED.project.assets, "Smoke Made.lxgraph");
    lx_path_join(ap, sizeof ap, ED.project.assets, "Smoke Made.lxanim");
    ed_content_new_asset("graph", "Smoke Made");
    SMOKE_CHECK(lx_file_exists(gp), "Create > State Graph writes a .lxgraph in the open folder");
    SMOKE_CHECK(ED.view_tabs && ED.view_tabs->tab_index == 1 && ge_graph() != NULL, "...and opens it in the State Graph tab");
    ed_content_new_asset("animator", "Smoke Made");
    SMOKE_CHECK(lx_file_exists(ap), "Create > Animator Graph writes a .lxanim");
    SMOKE_CHECK(ED.view_tabs && ED.view_tabs->tab_index == 2 && ae_graph() != NULL, "...and opens it in the Animator tab");
    LxEntity e = lx_spawn_primitive(ED.scene, LX_PRIM_CUBE, "Graph Drop", lx_v3(0, 0.5f, 0));
    SMOKE_CHECK(ed_attach_graph_asset(e, "graph", "Smoke Made.lxgraph"), "a State Graph dropped on an object attaches");
    LxStateGraph *sg = lx_get_state_graph(ED.scene, e);
    SMOKE_CHECK(sg && sg->count == 1 && !strcmp(sg->slots[0].graph, "Smoke Made.lxgraph"), "the object runs it");
    SMOKE_CHECK(!ed_attach_graph_asset(e, "animator", "Smoke Made.lxanim"), "an Animator Graph needs an Animator to drive");
    lx_entity_destroy(ED.scene, e);
    ED.selected = 0;
    ED.view_tabs->tab_index = 0;
    lx_path_remove(gp);
    lx_path_remove(ap);
    ED.content_dirty = true;
}
static void s_an_open(void) {
    an_step_begin();
    char path[LX_PATH_MAX];
    lx_asset_path(path, sizeof path, "Animators/Smoke.lxanim");
    LxAnimGraph *g = lx_anim_graph_new("Smoke");
    SMOKE_CHECK(lx_anim_graph_save(g, path), "an animator graph asset is written");
    lx_anim_graph_replace("Animators/Smoke.lxanim", g);
    ed_animator_open_asset("Animators/Smoke.lxanim");
    SMOKE_CHECK(ED.view_tabs && ED.view_tabs->tab_index == 2, "the Animator tab is shown");
    SMOKE_CHECK(ae_graph() != NULL && ae_layer() != NULL, "it shows the graph and its base layer");
    /* the panel itself, and the inspector inside it: everything below needs these and nothing above
       would notice they were missing */
    SMOKE_CHECK(ED.animator_panel && AE.panel && AE.canvas, "the Animator panel is built (ED %d, panel %d, canvas %d)",
                ED.animator_panel != NULL, AE.panel != NULL, AE.canvas != NULL);
    SMOKE_CHECK(AE.insp_tabs && AE.insp_params && AE.insp_state && AE.insp_trans && AE.insp_layers,
                "its inspector is built (tabs %d, params %d, state %d, transition %d, layers %d)",
                AE.insp_tabs != NULL, AE.insp_params != NULL, AE.insp_state != NULL, AE.insp_trans != NULL,
                AE.insp_layers != NULL);
}
static void s_an_states(void) {
    an_step_begin();
    SMOKE_CHECK(ed_animator_add_state("Run"), "a state is added");
    SMOKE_CHECK(ed_animator_add_state("Jump"), "and another");
    LxAnimLayer *l = ae_layer();
    SMOKE_CHECK(l && l->state_count == 3, "the layer has three states (%d)", l ? l->state_count : -1);
    SMOKE_CHECK(ed_animator_add_transition("Run", "Jump"), "a transition joins two of them");
    SMOKE_CHECK(ae_sel_transition() != NULL, "and it is selected, so the Transition tab has something to show");
}
static void s_an_param(void) {
    an_step_begin();
    /* force the rebuild rather than waiting a frame for the panel's own, which only runs while it shows */
    AE.insp_dirty = true;
    ae_inspector_frame();
    UiNode *b = find_node(ui_root(ED.ui), NULL, "Add Parameter");
    SMOKE_CHECK(b != NULL, "Add Parameter button in the Parameters tab (tabs %d, params %d, graph %d, ref \"%s\")",
                AE.insp_tabs != NULL, AE.insp_params != NULL, ae_graph() != NULL, AE.ref);
    if (b) ui_test_click(ED.ui, b, false);
    LxAnimGraph *g = ae_graph();
    SMOKE_CHECK(g && g->param_count == 1, "a parameter is added (%d)", g ? g->param_count : -1);
}
static void s_an_condition(void) {
    an_step_begin();
    if (AE.insp_tabs) AE.insp_tabs->tab_index = 2;
    AE.insp_dirty = true;
    ae_inspector_frame();
    UiNode *b = find_node(ui_root(ED.ui), NULL, "Add Condition");
    SMOKE_CHECK(b != NULL, "Add Condition button in the Transition tab");
    if (b) ui_test_click(ED.ui, b, false);
    LxAnimTransition *t = ae_sel_transition();
    SMOKE_CHECK(t && t->cond_count == 1, "a condition is added to the transition (%d)", t ? t->cond_count : -1);
    SMOKE_CHECK(t && t->cond[0].param[0], "and it is on the parameter that exists (%s)", t ? t->cond[0].param : "");
}
static void s_an_layer(void) {
    an_step_begin();
    if (AE.insp_tabs) AE.insp_tabs->tab_index = 3;
    AE.insp_dirty = true;
    ae_inspector_frame();
    UiNode *b = find_node(ui_root(ED.ui), NULL, "Add Layer");
    SMOKE_CHECK(b != NULL, "Add Layer button in the Layers tab");
    if (b) ui_test_click(ED.ui, b, false);
    LxAnimGraph *g = ae_graph();
    SMOKE_CHECK(g && g->layer_count == 2, "a second layer is added (%d)", g ? g->layer_count : -1);
    ae_frame_all();
}
static void s_an_saved(void) {
    an_step_begin();
    char path[LX_PATH_MAX];
    lx_asset_path(path, sizeof path, "Animators/Smoke.lxanim");
    char *t = lx_file_read(path, NULL);
    SMOKE_CHECK(t && strstr(t, "name = Run") && strstr(t, "condition =") && strstr(t, "[layer]"),
                "every edit was saved to the asset");
    lx_free(t);
    ae_undo();
    LxAnimGraph *g = ae_graph();
    SMOKE_CHECK(g && g->layer_count == 1, "undo takes the layer away again (%d)", g ? g->layer_count : -1);
    ae_redo();
    g = ae_graph();
    SMOKE_CHECK(g && g->layer_count == 2, "redo puts it back (%d)", g ? g->layer_count : -1);
}
static void s_an_problems(void) {
    an_step_begin();
    LxAnimGraph *g = ae_graph();
    int n = g ? lx_anim_graph_problems(g, NULL, 0) : -1;
    /* three states with no clips, a layer with no states: all of it should be reported */
    SMOKE_CHECK(n >= 3, "the graph's problems are reported (%d)", n);
    if (ED.view_tabs) ED.view_tabs->tab_index = 0;
}
#define NEAR_EPS(a, b, e) (fabsf((a) - (b)) <= (e))
/* Lux Forge: make a Forge Cube, model it in Face and Edge mode, adjust a tool afterwards, undo, save and load */
static LxForgeMesh *smoke_forge(void) { return ED.selected ? lx_get_forge(ED.scene, ED.selected) : NULL; }
static float smoke_forge_top(void) {
    LxForgeMesh *m = smoke_forge();
    float y = -1e9f;
    for (int i = 0; m && i < m->point_count; i++) y = lx_maxf(y, m->points[i].y);
    return y;
}
static void s_forge_make(void) {
    LxEntity e = ed_create("Forge Cube");
    LxForgeMesh *m = lx_get_forge(ED.scene, e);
    SMOKE_CHECK(m && ED.selected == e && m->face_count == 6, "Create > Forge Cube makes a Forge Mesh and picks it");
    SMOKE_CHECK(lx_get_mesh(ED.scene, e) && lx_get_collider(ED.scene, e) && lx_get_collider(ED.scene, e)->shape == LX_COLLIDER_MESH,
                "it draws and collides like any mesh");
    LxVec3 p = lx_entity_position(ED.scene, e);
    ED.game_view = false;
    ED.cam_pos = lx_v3(p.x + 2.6f, p.y + 2.4f, p.z + 3.2f);
    ED.cam_yaw = 39;
    ED.cam_pitch = -30;
    if (ED.inspector_tabs) ED.inspector_tabs->tab_index = 0;
    ED.inspector_dirty = true;
}
static void s_forge_face(void) {
    ed_forge_set_mode(3);
    ed_forge_test_pick_face_facing(lx_v3(0, 1, 0));
    SMOKE_CHECK(ed_forge_editing() && ed_forge_selection_count() == 1, "Face mode, the top face picked");
}
static void s_forge_bevel(void) {
    LxForgeMesh *m = smoke_forge(), cut;
    memset(&cut, 0, sizeof cut);
    ed_forge_set_mode(3);
    ed_forge_test_pick_face_facing(lx_v3(0, 1, 0));
    SMOKE_CHECK(ed_forge_test_tool("Bevel") && m->bevel_count == 4 && m->face_count == 6, "bevel the top face: four bevels, the cube still sharp underneath");
    SMOKE_CHECK(ed_forge_selection_count() == 1, "the face is still picked");
    SMOKE_CHECK(ed_forge_test_bevel(0, 0.1f) == 4 && NEAR_EPS(m->bevels[0].amount, 0.1f, 1e-5f), "its width can be changed");
    ed_forge_set_mode(2);
    ed_forge_test_pick_edge_along(lx_v3(0, 1, 0));
    SMOKE_CHECK(ed_forge_test_tool("Bevel") && m->bevel_count == 5, "then bevel an upright edge that meets it");
    SMOKE_CHECK(lx_forge_bevelled(m, &cut) == 5 && lx_forge_is_closed(&cut), "they join up without a gap");
    SMOKE_CHECK(ed_forge_test_bevel(1, 0) == 4, "take that one off again");
    ed_undo();
    SMOKE_CHECK(smoke_forge()->bevel_count == 5, "undo puts it back");
    ed_forge_set_mode(3);
    SMOKE_CHECK(ed_forge_test_bevel(2, 0) == 0 && smoke_forge()->face_count == cut.face_count, "Apply All makes them faces");
    for (int i = 0; i < 4; i++) ed_undo();
    SMOKE_CHECK(smoke_forge()->bevel_count == 0 && smoke_forge()->face_count == 6, "and undo goes all the way back to the plain cube");
    lx_free(cut.points); lx_free(cut.corners); lx_free(cut.faces);
    ed_forge_set_mode(0);
}
static void s_forge_extrude(void) {
    SMOKE_CHECK(ed_forge_test_tool("Extrude"), "the Extrude tool runs");
    LxForgeMesh *m = smoke_forge();
    SMOKE_CHECK(m && m->face_count == 10 && lx_forge_is_closed(m) && NEAR_EPS(smoke_forge_top(), 2, 1e-3f), "the top is pulled up a metre, the cube still whole");
    SMOKE_CHECK(ed_forge_selection_count() == 1, "the moved face is still picked");
}
static void s_forge_adjust(void) {
    ed_forge_test_adjust(2.0f);
    LxForgeMesh *m = smoke_forge();
    SMOKE_CHECK(m && m->face_count == 10 && NEAR_EPS(smoke_forge_top(), 3, 1e-3f), "changing the distance afterwards redoes it (no second extrude)");
}
/* a picture shows the frame before its step: the inspector is scrolled to Lux Forge a step ahead */
static UiNode *find_text(UiNode *n, const char *text) {
    if (!n) return NULL;
    if (!strcmp(n->text, text)) return n;
    for (UiNode *c = n->first; c; c = c->next) { UiNode *r = find_text(c, text); if (r) return r; }
    return NULL;
}
static void s_forge_scroll(void) {   /* the Lux Forge section at the top of the inspector */
    for (UiNode *n = ED.inspector ? ED.inspector->first : NULL; n; n = n->next) {
        if (!n->scroll) continue;
        UiNode *head = find_text(n, "Lux Forge");
        if (head) n->scroll_pos = lx_maxf(0, head->y - n->y + n->scroll_pos - 4);
    }
}
static void s_forge_shot(void) { sg_shot("forge.ppm"); }
static void s_forge_undo(void) {
    ed_undo();
    SMOKE_CHECK(smoke_forge() && smoke_forge()->face_count == 10 && NEAR_EPS(smoke_forge_top(), 2, 1e-3f), "undo takes back the adjustment");
    ed_undo();
    SMOKE_CHECK(smoke_forge() && smoke_forge()->face_count == 6 && NEAR_EPS(smoke_forge_top(), 1, 1e-3f), "and then the extrude");
    ed_redo();
    SMOKE_CHECK(smoke_forge() && smoke_forge()->face_count == 10, "redo brings it back");
}
static void s_forge_loop(void) {
    ed_forge_set_mode(2);
    ed_forge_test_pick_edge_along(lx_v3(0, 1, 0));
    SMOKE_CHECK(ed_forge_selection_count() == 1 && ed_forge_test_tool("Edge Loop"), "Edge mode: cut an edge loop");
    LxForgeMesh *m = smoke_forge();
    SMOKE_CHECK(m && m->face_count == 14 && lx_forge_is_closed(m), "a loop round the sides (%d faces)", m ? m->face_count : -1);
}
static void s_forge_blocked(void) {
    ed_forge_set_mode(3);
    SMOKE_CHECK(!ed_forge_test_tool("Merge"), "a tool that doesn't suit what's picked won't run");
    ed_forge_test_pick_face_facing(lx_v3(0, 1, 0));
    SMOKE_CHECK(ed_forge_test_tool("Delete") && smoke_forge()->face_count == 13 && !lx_forge_is_closed(smoke_forge()), "delete the top face");
}
static void s_forge_save(void) {
    int faces = smoke_forge() ? smoke_forge()->face_count : -1;
    ED.dirty = true;
    SMOKE_CHECK(ed_save_scene(), "save the scene with a Forge Mesh");
    ED.dirty = false;
    SMOKE_CHECK(ed_open_scene(ED.scene_ref), "open it again");
    LxEntity e = lx_entity_find(ED.scene, "Forge Cube");
    LxForgeMesh *m = e ? lx_get_forge(ED.scene, e) : NULL;
    SMOKE_CHECK(m && m->face_count == faces && m->modelled, "the modelled mesh comes back (%d faces)", m ? m->face_count : -1);
    ed_select(e);
}
static void s_forge_picker(void) {
    ed_forge_set_mode(0);
    ed_forge_shape_picker(200, 120);
    SMOKE_CHECK(ui_popup_open(ED.ui), "the shape picker opens");
}
static void s_forge_picker_shot(void) { sg_shot("forge_shapes.ppm"); }

/* grid snapping: new things land on the grid, Snap to Grid puts picked points exactly on it */
static bool on_grid(float v, float g) { return fabsf(v / g - roundf(v / g)) < 1e-4f; }
static void s_snap_grid(void) {
    bool was = ED.snap;
    float size = ED.snap_move;
    ED.snap = true;
    ED.snap_move = 0.25f;
    ED.cam_pos = lx_v3(0.37f, 6.3f, 9.11f);
    LxEntity e = ed_create("Forge Cube");
    LxVec3 p = lx_entity_position(ED.scene, e);
    SMOKE_CHECK(on_grid(p.x, 0.25f) && on_grid(p.z, 0.25f), "a new Forge Cube lands on the grid (%g, %g)", p.x, p.z);
    LxForgeMesh *m = lx_get_forge(ED.scene, e);
    for (int i = 0; m && i < m->point_count; i++) m->points[i].y += 0.137f;   /* knocked off the grid */
    lx_forge_changed(ED.scene, e);
    ed_forge_set_mode(3);
    ed_forge_test_pick_face_facing(lx_v3(0, 1, 0));
    SMOKE_CHECK(ed_forge_test_tool("Snap to Grid"), "Snap to Grid runs in Face mode");
    bool ok = m != NULL;
    for (int i = 0; m && i < m->point_count; i++)
        if (m->points[i].y > 0.5f) ok &= on_grid(m->points[i].y + p.y, 0.25f) && on_grid(m->points[i].x + p.x, 0.25f);
    SMOKE_CHECK(ok, "the top face's points are exactly on the grid");
    SMOKE_CHECK(on_grid(ed_snap_grid(1.13f), 0.25f) && NEAR_EPS(ed_snap_grid(1.13f), 1.25f, 1e-6f), "snapping rounds to the nearest grid line");
    ed_forge_set_mode(0);
    lx_entity_destroy(ED.scene, e);
    ED.selected = 0;
    ed_mark_changed();
    ed_commit();
    ED.snap = was;
    ED.snap_move = size;
}
static void s_building(void) {
    LxEntity e = ed_forge_create(LX_FORGE_BUILDING);
    LxForgeMesh *m = lx_get_forge(ED.scene, e);
    SMOKE_CHECK(m && m->plan && lx_forge_is_closed(m), "Create > Forge Shape makes a Building");
    SMOKE_CHECK(!lx_forge_add_storey(m) && m->plan->levels == 2, "it takes another storey");
    lx_forge_changed(ED.scene, e);
    ed_mark_changed();
    ed_commit();
}
static int g_building_faces;
static void s_building_mode(void) {
    LxForgeMesh *m = lx_get_forge(ED.scene, ED.selected);
    SMOKE_CHECK(ed_build_editing() && ed_forge_mode() == 0, "a picked Building is in Build mode");
    ed_forge_set_mode(3);
    SMOKE_CHECK(ed_forge_mode() == 0, "its faces aren't edited by hand");
    SMOKE_CHECK(ed_build_test_tool("Window") && ed_build_test_tool("Select"), "the Build tools");
    g_building_faces = m ? m->face_count : -1;
    ed_build_test_view(0, true);
}
static int building_triangles(void) {
    LxMeshRenderer *mr = ED.selected ? lx_get_mesh(ED.scene, ED.selected) : NULL;
    return mr ? lx_mesh_triangle_count(lx_asset_mesh(mr->mesh)) : -1;
}
static void s_building_play(void) {   /* Play while looking inside: the game has the whole building */
    int open = building_triangles();
    LxEntity e = ED.selected;
    ed_play();
    int all = lx_get_mesh(ED.scene, e) ? lx_mesh_triangle_count(lx_asset_mesh(lx_get_mesh(ED.scene, e)->mesh)) : -1;
    SMOKE_CHECK(open > 0 && all > open, "Play puts back the storeys taken off to look inside (%d, then %d triangles)", open, all);
    ed_stop();
    ed_select(lx_entity_find(ED.scene, "Building"));
    lx_forge_update(ED.scene);
}
static void s_building_inside(void) {
    LxForgeMesh *m = lx_get_forge(ED.scene, ED.selected);
    SMOKE_CHECK(m && m->face_count == g_building_faces, "looking inside takes nothing off the building itself");
    ED.dirty = true;
    SMOKE_CHECK(ed_save_scene() && ed_open_scene(ED.scene_ref), "save and open it");
    ED.dirty = false;
    LxEntity e = lx_entity_find(ED.scene, "Building");
    lx_forge_update(ED.scene);
    m = e ? lx_get_forge(ED.scene, e) : NULL;
    SMOKE_CHECK(m && m->plan && m->plan->levels == 2 && m->face_count == g_building_faces, "the same building comes back (%d of %d faces)", m ? m->face_count : -1, g_building_faces);
    if (e) { lx_entity_destroy(ED.scene, e); ed_select(0); ed_mark_changed(); ed_commit(); }
}
static void s_tags_add(void) {
    SMOKE_CHECK(ed_tags_test_add(0, " Ghost, ") >= 0 && ed_tags_test_add(1, "Doors") > 0, "add a tag and a layer to the project's lists");
    SMOKE_CHECK(ed_tags_test_add(0, "Ghost") == ed_tags_test_add(0, "Ghost"), "the same name twice is one tag");
    LxEntity e = ed_create("Cube");
    lx_entity_set_name(ED.scene, e, "Tagged Cube");
    ed_select(e);
    ED.inspector_dirty = true;
}
static void s_tags_pick(void) {
    LxEntity e = lx_entity_find(ED.scene, "Tagged Cube");
    SMOKE_CHECK(ed_tags_test_pick(0, "Ghost") && !strcmp(lx_entity_tag(ED.scene, e), "Ghost"), "pick the tag in the Inspector");
    SMOKE_CHECK(ed_tags_test_pick(1, "Doors") && lx_entity_layer(ED.scene, e) == lx_layer_find("Doors"), "and the layer, the same way");
    SMOKE_CHECK(ed_tags_test_pick(0, "Untagged") && !lx_entity_tag(ED.scene, e)[0], "and back to Untagged");
    LxProject p;
    SMOKE_CHECK(lx_project_load(&p, ED.project.root) && !strcmp(p.layers.name[lx_layer_find("Doors")], "Doors"), "saved with the project");
    bool ghost = false;
    for (int i = 0; i < LX_TAGS_MAX; i++) ghost |= !strcmp(p.tags.name[i], "Ghost");
    SMOKE_CHECK(ghost, "the tag too");
    lx_entity_set_tag(ED.scene, e, "FromElsewhere");
    ed_tags_learn();
    ghost = false;
    for (int i = 0; i < LX_TAGS_MAX; i++) ghost |= !strcmp(ED.project.tags.name[i], "FromElsewhere");
    SMOKE_CHECK(ghost, "a tag a scene brings along joins the list");
    /* the pick button beside a graph's fields */
    static char one[64], many[64];
    one[0] = 0;
    lx_strcpy(many, sizeof many, "Doors");
    UiNode *box = ui_box(ED.ui, ui_root(ED.ui), UI_ROW), *f1 = ui_textfield(ED.ui, box, one, sizeof one), *f2 = ui_textfield(ED.ui, box, many, sizeof many), *f3 = ui_textfield(ED.ui, box, one, sizeof one);
    ed_tag_layer_button(box, f3, "Message");
    SMOKE_CHECK(box->last == f3, "fields that take neither have no button");
    ed_tag_layer_button(box, f1, "Tag Filter");
    UiNode *b1 = box->last;
    ed_tag_layer_button(box, f2, "Layers");
    UiNode *b2 = box->last;
    b1->on_click(b1);
    UiNode *it = find_clickable(ui_top_popup(ED.ui), "Ghost");
    if (it && it->on_click) it->on_click(it);
    SMOKE_CHECK(!strcmp(one, "Ghost"), "a graph's tag is picked from the list (%s)", one);
    ui_close_popups(ED.ui);
    b2->on_click(b2);
    it = find_clickable(ui_top_popup(ED.ui), "Default");
    if (it && it->on_click) it->on_click(it);
    SMOKE_CHECK(!strcmp(many, "Default, Doors"), "and its layers, several at once (%s)", many);
    ui_close_popups(ED.ui);
    ui_remove(ED.ui, box);
    ui_close_modal(ED.ui);
    ed_project_settings(ED_SETTINGS_TAGS);
}
static void s_tags_done(void) {
    ui_close_modal(ED.ui);
    LxEntity e = lx_entity_find(ED.scene, "Tagged Cube");
    if (e) { lx_entity_destroy(ED.scene, e); ed_select(0); ed_mark_changed(); ed_commit(); }
}
static void s_forge_stairs(void) {
    ui_close_popups(ED.ui);
    LxEntity e = ed_create("Forge Stairs");
    LxForgeMesh *m = lx_get_forge(ED.scene, e);
    SMOKE_CHECK(m && m->shape.shape == LX_FORGE_STAIRS && lx_forge_is_closed(m), "Create > Forge Shape makes stairs");
    lx_entity_destroy(ED.scene, e);
    LxEntity c = lx_entity_find(ED.scene, "Forge Cube");
    if (c) lx_entity_destroy(ED.scene, c);
    ED.selected = 0;
    ed_mark_changed();
    ed_commit();
    ed_save_scene();
}


static const struct { int frame; SmokeFn fn; const char *what; } STEPS[] = {
    {2, s_mat_select, "select a material asset"},
    {3, s_mat_capture, "find material widgets"},
    {6, s_mat_edit, "edit roughness through the slider"},
    {9, s_mat_verify, "verify the material file"},
    {10, s_make_editable, "select the cube"},
    {12, s_make_editable_click, "make its built-in material editable"},
    {15, s_make_editable_verify, "verify the new material"},
    {16, s_asset_none, "back to entities"},
    {17, s_create_all, "create every object type"},
    {10, s_undo, "undo"},
    {14, s_redo, "redo"},
    {18, s_select_cube, "select"},
    {22, s_duplicate, "duplicate"},
    {26, s_focus, "focus"},
    {30, s_delete, "delete"},
    {34, s_set0, "project settings: general"},
    {40, s_set1, "project settings: graphics"},
    {46, s_set2, "project settings: sound"},
    {52, s_set3, "project settings: input"},
    {60, s_set4, "project settings: platforms"},
    {63, s_set5, "project settings: physics"},
    {66, s_build_settings, "build settings"},
    {72, s_about, "about"},
    {78, s_shortcuts, "shortcuts"},
    {84, s_close, "close dialogs"},
    {88, s_tabs, "tabs"},
    {92, s_tabs, "tabs"},
    {96, s_tabs, "tabs"},
    {100, s_tabs, "tabs"},
    {104, s_material, "material inspector"},
    {110, s_asset_none, "light inspector"},
    {114, s_content_folder, "content browser navigation"},
    {120, s_content_root, "content browser root"},
    {124, s_menu, "create menu"},
    {128, s_close, "close menus"},
    {129, s_script_compiled, "scripts compiled"},
    {130, s_physics_objects, "create physics objects"},
    {131, s_script_attach, "attach the sample script behaviour"},
    {132, s_play, "play"},
    {149, s_physics_fell, "physics runs in play mode"},
    {149, s_script_ran, "the script runs in play mode"},
    {150, s_pause, "pause"},
    {154, s_step, "step"},
    {158, s_game_view, "game view"},
    {170, s_stop, "stop"},
    {171, s_terrain_create, "create a terrain"},
    {172, s_terrain_sculpt, "sculpt the terrain"},
    {173, s_terrain_undo, "undo a terrain stroke"},
    {174, s_terrain_grow, "redo and add a chunk"},
    {175, s_save, "save scene"},
    {177, s_terrain_saved, "terrain chunks saved"},
    {178, s_rename_scene, "rename the open scene in the content browser, then save"},
    {180, s_rename_dialog, "rename dialog"},
    {186, s_close, "close"},
    {190, s_new_scene, "new scene"},
    {196, s_reopen, "reopen startup scene"},
    {202, s_layout, "rebuild layout"},
    {204, s_game_icon, "set a custom game icon"},
    {205, s_close, "close build settings"},
    {206, s_game_edit, "game view in edit mode"},
    {209, s_game_back, "scene view"},
    {210, s_android_on, "target Android"},
    {211, s_game_play, "play switches to game view"},
    {213, s_android_shot, "android touch controls"},
    {214, s_game_stop, "stop restores scene view"},
    {214, s_android_off, "target back"},
    {214, s_collapse, "select the cube"},
    {215, s_collapse_click, "collapse and expand a component"},
    {216, s_close_project, "close project"},
    {219, s_closed, "back at the project manager"},
    {222, s_reopen_project, "reopen the project"},
    {226, s_reopened, "project is open again"},
    {228, s_quit_prompt, "close the window with unsaved changes"},
    {229, s_prompt_shot, "screenshot of the save prompt"},
    {231, s_quit_cancel, "cancel the save prompt"},
    {233, s_parallax_view, "look at the cobblestone path"},
    {238, s_parallax_shot, "screenshot of parallax mapping"},
    {239, s_material_view, "inspect the cobblestone material"},
    {243, s_material_shot, "screenshot of the material inspector"},
    {245, s_prefab_make, "save an object as a prefab"},
    {248, s_prefab_place, "place prefab copies, edit one and apply"},
    {251, s_prefab_applied, "every copy updated"},
    {255, s_prefab_shot, "screenshot of prefabs"},
    {256, s_model_import, "import two Mixamo characters as humanoids"},
    {260, s_model_inspector_shot, "screenshot of the model inspector, open the Avatar window"},
    {264, s_avatar_shot, "screenshot of the Avatar window"},
    {266, s_model_place, "place a character and preview another model's dance on it"},
    {270, s_model_anim_shot, "screenshot of the retargeted dance"},
    {272, s_model_reset, "stop the preview: back to the rest pose"},
    {273, s_model_play, "play mode with an animated character"},
    {283, s_model_playing, "the character animates in play mode"},
    {285, s_model_stop, "press Stop (mid-frame, like the toolbar button)"},
    {290, s_model_stopped, "edit mode again after Stop"},
    {292, s_big_make, "make a folder of 4K textures"},
    {294, s_big_open, "open it in the Content Browser"},
    {295, s_an_open, "the Animator tab opens an animator graph"},
    {296, s_an_states, "states and a transition"},
    {297, s_an_param, "a parameter"},
    {297, s_an_condition, "a condition on the transition"},
    {298, s_an_layer, "a second layer"},
    {298, s_an_saved, "saved, and undo / redo work"},
    {299, s_an_problems, "the graph reports what is wrong with it"},
    {300, s_sg_open, "open the State Graph editor"},
    {303, s_sg_browser, "open the Action Browser"},
    {305, s_sg_search, "search for an action"},
    {307, s_sg_clear, "clear the search"},
    {309, s_sg_shot, "screenshot of the State Graph editor"},
    {310, s_sg_pick, "click an action in the list"},
    {311, s_sg_picked, "it's highlighted"},
    {311, s_sg_long, "pick an action with a long description"},
    {312, s_sg_long_check, "the Add button is still in view"},
    {313, s_sg_add, "add the action to the selected state"},
    {314, s_sg_saved, "saved; undo; close the browser"},
    {315, s_action_asset_kinds, "every action's asset parameters name a kind the picker can list"},
    {315, s_sg_play, "play"},
    {330, s_sg_playing, "the State Graph runs"},
    {331, s_sg_load, "the game loads a scene"},
    {333, s_sg_loaded, "the new scene plays"},
    {335, s_sg_stop, "stop"},
    {337, s_sg_stopped, "back in edit mode"},
    {339, s_create_graphs, "the content browser creates State and Animator Graphs"},
    {341, s_forge_make, "Lux Forge: create a Forge Cube"},
    {342, s_forge_bevel, "Lux Forge: bevels"},
    {343, s_forge_face, "Lux Forge: Face mode, pick the top"},
    {345, s_forge_extrude, "Lux Forge: extrude"},
    {346, s_forge_adjust, "Lux Forge: adjust the extrude afterwards"},
    {347, s_forge_scroll, "Lux Forge: scroll the inspector to it"},
    {349, s_forge_shot, "Lux Forge: screenshot"},
    {350, s_forge_undo, "Lux Forge: undo and redo"},
    {352, s_forge_loop, "Lux Forge: edge loop"},
    {354, s_forge_blocked, "Lux Forge: tools that don't fit, and delete"},
    {356, s_forge_save, "Lux Forge: save and load"},
    {358, s_forge_picker, "Lux Forge: the shape picker"},
    {359, s_forge_picker_shot, "Lux Forge: screenshot of the shape picker"},
    {361, s_forge_stairs, "Lux Forge: stairs from the picker"},
    {362, s_building, "Lux Forge: a Building"},
    {364, s_building_mode, "Lux Forge: Build mode"},
    {365, s_building_play, "Lux Forge: Play from inside a Building"},
    {366, s_building_inside, "Lux Forge: inside a Building, save and load"},
    {367, s_tags_add, "tags and layers: add"},
    {369, s_tags_pick, "tags and layers: pick"},
    {371, s_tags_done, "tags and layers: the settings page"},
    {372, s_snap_grid, "grid snapping: new objects and Snap to Grid"},
};


/* the template steps start once everything above is finished (the 4K thumbnails can take a while) */
/* GI doesn't leak through walls on the real renderer: two rooms in a new scene, a wall much thinner than a GI cell
 * between them, a shadowed lamp in one, no sun or sky. Next to the wall the dark room's floor must stay black. */
static void s_leak_setup(void) {
    ED.dirty = false;
    ed_new_scene("Leak Test");
    LxScene *s = ED.scene;
    for (int i = lx_scene_entity_count(s) - 1; i >= 0; i--) {   /* only the camera stays */
        LxEntity e = lx_scene_entity_at(s, i);
        if (e && !lx_get_camera(s, e)) lx_entity_destroy(s, e);
    }
    s->env.ambient_intensity = 0;
    LxEntity floor = lx_spawn_primitive(s, LX_PRIM_CUBE, "Floor", lx_v3(0, -0.5f, 0));
    lx_entity_set_scale(s, floor, lx_v3(16, 1, 8));
    static const float walls_xz[4][4] = {{-8.05f, 0, 0.1f, 8}, {8.05f, 0, 0.1f, 8}, {0, -4.05f, 16, 0.1f}, {0, 4.05f, 16, 0.1f}};
    for (int i = 0; i < 4; i++) {
        LxEntity w = lx_spawn_primitive(s, LX_PRIM_CUBE, "Outer Wall", lx_v3(walls_xz[i][0], 1.5f, walls_xz[i][1]));
        lx_entity_set_scale(s, w, lx_v3(walls_xz[i][2], 3, walls_xz[i][3]));
    }
    LxEntity mid = lx_spawn_primitive(s, LX_PRIM_CUBE, "Thin Wall", lx_v3(0.13f, 1.5f, 0));
    lx_entity_set_scale(s, mid, lx_v3(0.08f, 3, 8));
    LxEntity lamp = lx_entity_create(s, "Lamp");
    lx_entity_set_position(s, lamp, lx_v3(-4, 2, 0));
    LxLight *l = lx_add_light(s, lamp, LX_LIGHT_POINT);
    l->intensity = 60;
    l->range = 30;
    l->cast_shadows = true;
    ED.game_view = false;
    ED.selected = 0;
    ED.cam_pos = lx_v3(0, 16, 0.01f);
    ED.cam_yaw = 0;
    ED.cam_pitch = -89.5f;
}
static void s_leak_shot(void) { sg_shot("gi_leak.ppm"); }
static void s_leak_check(void) {
    const char *shot = getenv("LUXORA_SMOKE_SHOT");
    if (!shot || !shot[0]) { LX_INFO("[smoke] no screenshots on this build - GI leak picture skipped"); return; }
    int w, h;
    unsigned char *px = ls_ppm("gi_leak.ppm", &w, &h);
    SMOKE_CHECK(px != NULL, "GI leak picture taken");
    if (!px) return;
    int ww, wh;
    lx_window_size(&ww, &wh);
    float k = ww > 0 ? (float)w / (float)ww : 1.0f;
    float lit = 0, dark = 0;
    for (int i = 0; i < 5; i++) {
        LxVec2 a, b;
        float z = -2.0f + i;
        if (ed_viewport_to_screen(lx_v3(-0.6f, 0, z), &a)) lit += ls_lum(px, w, h, a.x * k, a.y * k);
        if (ed_viewport_to_screen(lx_v3(0.7f, 0, z), &b)) dark += ls_lum(px, w, h, b.x * k, b.y * k);
    }
    lit /= 5; dark /= 5;
    /* compared as light (linear), not as screen values: the sRGB curve lifts near-black, so 9/255 is 0.3 % of the light */
    float lin_lit = powf((lit / 255.0f + 0.055f) / 1.055f, 2.4f), lin_dark = powf((dark / 255.0f + 0.055f) / 1.055f, 2.4f);
    SMOKE_CHECK(lit > 20 && lin_dark < lin_lit * 0.02f, "no light through a thin wall on the GPU (lit side %.0f, other side %.0f: %.2f %% of the light)",
                lit, dark, lin_lit > 0 ? 100.0f * lin_dark / lin_lit : 100.0f);
    lx_free(px);
}

/* the camera grids carry the same light as the scene grid around the camera: both summed over 4x4x4 blocks of the
 * camera grid, as light x cell volume (cells hold the light passing through them per volume), over the region both
 * grids cover, must match in total and in where it falls */
static void s_gi_view(void) {
    ED.game_view = false;
    ED.cam_pos = lx_v3(0, 8, 12);
    ED.cam_yaw = 0;
    ED.cam_pitch = -30;
}

/* safeguards are shown, faded and off, never hidden: an enemy's body (moved by a Character Controller) */
static void s_static_select(void) {
    LxEntity enemy = lx_entity_find(ED.scene, "Enemy 1");
    LxEntity body = enemy ? lx_entity_find_child(ED.scene, enemy, "Body") : 0;
    SMOKE_CHECK(body != 0, "the template's enemy has a body");
    if (body) ed_select(body);
}
static UiNode *find_checkbox_after(UiNode *n, const char *label, bool *seen) {
    if (!n) return NULL;
    if (n->type == UI_LABEL && !strcmp(n->text, label)) *seen = true;
    else if (*seen && n->type == UI_CHECKBOX) return n;
    for (UiNode *c = n->first; c; c = c->next) {
        UiNode *r = find_checkbox_after(c, label, seen);
        if (r) return r;
    }
    return NULL;
}
static void s_static_check(void) {
    bool seen = false;
    UiNode *cb = find_checkbox_after(ui_root(ED.ui), "Static (GI + Sound)", &seen);
    SMOKE_CHECK(cb && cb->disabled && cb->b && !*cb->b && strstr(cb->tooltip, "Character Controller"),
                "a moving object's Static switch is shown faded, off, with the reason (%s)", cb ? cb->tooltip : "missing");
    ED.selected = 0;
}

/* ---- baked lighting: the GPU baker agrees with the CPU one, and a bake shows up on screen ---- */
static LxVec3 g_bake_sun;
static void s_bake_setup(void) {
    ED.dirty = false;
    ed_new_scene("Bake Test");
    LxScene *s = ED.scene;
    for (int i = lx_scene_entity_count(s) - 1; i >= 0; i--) {   /* only the camera stays */
        LxEntity e = lx_scene_entity_at(s, i);
        if (e && !lx_get_camera(s, e)) lx_entity_destroy(s, e);
    }
    s->env.ambient_intensity = 0.3f;
    LxEntity floor = lx_spawn_primitive(s, LX_PRIM_CUBE, "Floor", lx_v3(0, -0.5f, 0));
    lx_entity_set_scale(s, floor, lx_v3(16, 1, 16));
    LxEntity box = lx_spawn_primitive(s, LX_PRIM_CUBE, "Box", lx_v3(0, 1, 0));
    lx_entity_set_scale(s, box, lx_v3(2, 2, 2));
    LxEntity sun = lx_entity_create(s, "Sun");
    LxLight *l = lx_add_light(s, sun, LX_LIGHT_DIRECTIONAL);
    l->intensity = 3;
    l->mode = LX_LIGHT_BAKED;
    l->shadow_radius = 0.5f;
    lx_entity_set_euler(s, sun, lx_v3(-40, -210, 0));
    lx_scene_update_transforms(s);
    g_bake_sun = lx_norm3(lx_mat4_dir(lx_entity_world_matrix(s, sun), lx_v3(0, 0, 1)));
    /* a Baked Lighting Volume, and two moving balls in it: one in the box's baked shadow, one in the open */
    LxEntity vol = lx_entity_create(s, "Volume");
    lx_add_bake_volume(s, vol);
    ed_bake_volume_fit(vol);
    lx_get_bake_volume(s, vol)->density = 2;
    LxVec3 hd = lx_norm3(lx_v3(g_bake_sun.x, 0, g_bake_sun.z));
    for (int k = 0; k < 2; k++) {
        LxEntity ball = lx_spawn_primitive(s, LX_PRIM_SPHERE, k ? "Ball Open" : "Ball Shade", lx_add3(lx_scale3(hd, k ? -2.2f : 2.2f), lx_v3(0, 0.3f, 0)));
        lx_entity_set_scale(s, ball, lx_v3(0.5f, 0.5f, 0.5f));
        lx_get_mesh(s, ball)->static_geometry = false;   /* moves: lit by the volume, not lightmapped */
    }
    LxBakeSettings *bk = lx_scene_bake_settings(s);
    bk->texels_per_unit = 4;
    bk->samples = 24;
    bk->bounces = 1;
    lx_graphics_settings()->gi_enabled = false;
    ED.game_view = false;
    ED.selected = 0;
    ED.cam_pos = lx_v3(0, 18, 0.01f);
    ED.cam_yaw = 0;
    ED.cam_pitch = -89.5f;
}
static void s_bake_compare(void) {
    LxScene *s = ED.scene;
    LxLightmapBake *g = lx_lightmap_prepare(s);
    SMOKE_CHECK(g != NULL, "a bake can be prepared");
    if (!g) return;
    if (!lx_renderer_lightmap_begin(g)) {
        LX_INFO("[smoke] no GPU here - GPU bake comparison skipped");
        lx_lightmap_bake_free(g);
        return;
    }
    double t0 = lx_time();
    for (int k = 0; k < g->set.samples; k++) {   /* texels, then the volume's voxels (one kind per dispatch) */
        lx_renderer_lightmap_trace(g, 0, g->texel_count, (uint32_t)k);
        if (g->voxel_count) lx_renderer_lightmap_trace(g, g->texel_count, g->voxel_count, (uint32_t)k);
    }
    SMOKE_CHECK(lx_renderer_lightmap_end(g, true), "the GPU bake reads back");
    double gpu_ms = (lx_time() - t0) * 1000.0;
    LxLightmapBake *c = lx_lightmap_prepare(s);
    t0 = lx_time();
    for (int k = 0; k < c->set.samples; k++) lx_lightmap_trace_cpu(c, 0, c->texel_count + c->voxel_count, (uint32_t)k);
    double cpu_ms = (lx_time() - t0) * 1000.0;
    /* the same light in total, in the same places (4x4 texel blocks) */
    int A = g->atlas_size, bw = (A + 3) / 4, nb = bw * bw * g->atlas_count;
    double *gb = lx_calloc((size_t)nb, sizeof(double)), *cb = lx_calloc((size_t)nb, sizeof(double)), gt = 0, ct = 0, gs = 0, cs = 0;
    for (int i = 0; i < g->texel_count; i++) {
        int a = i / (A * A), y = (i / A) % A, x = i % A, blk = (a * bw + y / 4) * bw + x / 4;
        double ge = g->accum[(size_t)i * LX_LM_ACC + 1], ce = c->accum[(size_t)i * LX_LM_ACC + 1];
        gb[blk] += ge; cb[blk] += ce; gt += ge; ct += ce;
        gs += g->accum[(size_t)i * LX_LM_ACC + 3]; cs += c->accum[(size_t)i * LX_LM_ACC + 3];
    }
    double sg = 0, sc = 0, sgg = 0, scc = 0, sgc = 0;
    for (int b = 0; b < nb; b++) { sg += gb[b]; sc += cb[b]; sgg += gb[b] * gb[b]; scc += cb[b] * cb[b]; sgc += gb[b] * cb[b]; }
    double cov = sgc - sg * sc / nb, vg = sgg - sg * sg / nb, vc = scc - sc * sc / nb;
    double corr = (vg > 0 && vc > 0) ? cov / sqrt(vg * vc) : 0;
    LX_INFO("[smoke] bake: %d texels x %d samples, GPU %.0f ms, CPU %.0f ms", g->texel_count, g->set.samples, gpu_ms, cpu_ms);
    SMOKE_CHECK(gs == cs && gs > 0, "both traced every texel the same number of times (%.0f vs %.0f)", gs, cs);
    SMOKE_CHECK(ct > 0 && fabs(gt - ct) < ct * 0.03, "the GPU bake carries the same light as the CPU's (%.5g vs %.5g)", gt, ct);
    SMOKE_CHECK(corr > 0.97, "and puts it in the same places (correlation %.4f over %d blocks)", corr, nb);
    /* the volume: same light (SH L0 green) and same shadowmask-free samples */
    double gv = 0, cv = 0, gvs = 0, cvs = 0;
    for (int i = 0; i < g->voxel_count; i++) {
        gv += g->vox_acc[(size_t)i * 20 + 4]; cv += c->vox_acc[(size_t)i * 20 + 4];
        gvs += g->vox_acc[(size_t)i * 20 + 12]; cvs += c->vox_acc[(size_t)i * 20 + 12];
    }
    SMOKE_CHECK(g->voxel_count > 0 && gvs == cvs && gvs > 0, "the volume's voxels were traced on both (%d voxels)", g->voxel_count);
    SMOKE_CHECK(cv > 0 && fabs(gv - cv) < cv * 0.03, "the GPU volume carries the same light as the CPU's (%.5g vs %.5g)", gv, cv);
    lx_free(gb);
    lx_free(cb);
    lx_lightmap_bake_free(g);
    lx_lightmap_bake_free(c);
}
static void s_bake_apply(void) {
    LxScene *s = ED.scene;
    SMOKE_CHECK(lx_lightmap_bake_now(s), "bake the scene (%s)", lx_lightmap_bake_status());
    SMOKE_CHECK(lx_scene_lightmap_count(s) > 0, "it has lightmaps");
    char path[LX_PATH_MAX], rel[LX_REF_MAX + 16];
    snprintf(rel, sizeof rel, "%s/lm0.lxlm", s->lightmap_ref);
    lx_asset_path(path, sizeof path, rel);
    SMOKE_CHECK(lx_file_exists(path), "the lightmap file is saved (%s)", path);
    LxEntityData *d = lx_entity_data(s, lx_entity_find(s, "Floor"));
    SMOKE_CHECK(d && d->lm_index == 0, "the floor knows its lightmap tile");
    LxEntityData *vd = lx_entity_data(s, lx_entity_find(s, "Volume"));
    snprintf(rel, sizeof rel, "%s/vol0.lxlv", s->lightmap_ref);
    lx_asset_path(path, sizeof path, rel);
    SMOKE_CHECK(vd && vd->vol_index == 0 && s->volume_count == 1 && lx_file_exists(path), "the volume is baked and saved (%s)", path);
}
static void s_bake_shot(void) { sg_shot("baked.ppm"); }
static void s_bake_check(void) {
    const char *shot = getenv("LUXORA_SMOKE_SHOT");
    if (!shot || !shot[0]) { LX_INFO("[smoke] no screenshots on this build - baked lighting picture skipped"); return; }
    int w, h;
    unsigned char *px = ls_ppm("baked.ppm", &w, &h);
    SMOKE_CHECK(px != NULL, "baked lighting picture taken");
    if (!px) return;
    int ww, wh;
    lx_window_size(&ww, &wh);
    float k = ww > 0 ? (float)w / (float)ww : 1.0f;
    /* the sun is Baked: its light and the box's shadow on the floor come from the lightmap alone */
    LxVec3 d = g_bake_sun;
    float t = 1.5f / -d.y;
    LxVec3 in_shadow = lx_v3(d.x * t, 0, d.z * t), open = lx_v3(-d.x * t, 0, -d.z * t);
    LxVec2 a, b;
    float lit = 0, dark = 0;
    if (ed_viewport_to_screen(open, &a)) lit = ls_lum(px, w, h, a.x * k, a.y * k);
    if (ed_viewport_to_screen(in_shadow, &b)) dark = ls_lum(px, w, h, b.x * k, b.y * k);
    SMOKE_CHECK(lit > 30 && dark < lit * 0.6f, "the baked shadow shows on the floor (open %.0f, in the shadow %.0f)", lit, dark);
    /* the moving balls: lit only by the volume (the sun is Baked), so the one in the box's shadow is darker */
    float ball[2] = {0, 0};
    for (int j = 0; j < 2; j++) {
        LxEntity e = lx_entity_find(ED.scene, j ? "Ball Open" : "Ball Shade");
        LxVec2 sp;
        if (e && ed_viewport_to_screen(lx_add3(lx_entity_world_position(ED.scene, e), lx_v3(0, 0.25f, 0)), &sp)) ball[j] = ls_lum(px, w, h, sp.x * k, sp.y * k);
    }
    SMOKE_CHECK(ball[1] > 30 && ball[0] < ball[1] * 0.7f, "a moving ball in the volume gets the box's baked shadow (open %.0f, in the shadow %.0f)", ball[1],
                ball[0]);
    lx_free(px);
    lx_graphics_settings()->gi_enabled = true;
}
static void s_bake_done(void) { pictures_plain(false); }

/* ---- the asset picker: slots open it, tiles show what fits, Apply fills the slot ---- */
static UiNode *find_slot(UiNode *n, const char *buf) {
    if (!n) return NULL;
    if (n->s == buf && n->on_click && n->hint[0]) return n;
    for (UiNode *c = n->first; c; c = c->next) {
        UiNode *r = find_slot(c, buf);
        if (r) return r;
    }
    return NULL;
}
static LxEntity g_pick_ent;
static void s_pick_setup(void) {
    LxScene *s = ED.scene;
    g_pick_ent = lx_spawn_primitive(s, LX_PRIM_CUBE, "Picker Cube", lx_v3(0, 0.5f, 0));
    ed_select(g_pick_ent);
    ED.inspector_dirty = true;
}
static void s_pick_open(void) {
    LxMeshRenderer *mr = lx_get_mesh(ED.scene, g_pick_ent);
    UiNode *slot = mr ? find_slot(ui_root(ED.ui), mr->material) : NULL;
    SMOKE_CHECK(slot != NULL, "the Material field is a slot");
    if (!slot) return;
    slot->on_click(slot);
    SMOKE_CHECK(ed_picker_open_now(), "clicking it opens the picker");
    SMOKE_CHECK(ed_picker_tile_count() >= 9, "the picker shows the materials as tiles (%d)", ed_picker_tile_count());
}
static void s_pick_shot(void) { sg_shot("picker_materials.ppm"); }
static void s_pick_apply(void) {
    ed_picker_search("met");
    SMOKE_CHECK(ed_picker_tile_count() >= 1, "search narrows the tiles (%d)", ed_picker_tile_count());
    SMOKE_CHECK(ed_picker_choose("builtin:metal"), "a tile can be chosen and applied");
    LxMeshRenderer *mr = lx_get_mesh(ED.scene, g_pick_ent);
    SMOKE_CHECK(mr && !strcmp(mr->material, "builtin:metal") && !ed_picker_open_now(), "Apply fills the slot and closes the picker (%s)", mr ? mr->material : "-");
}
static void s_pick_mesh(void) {
    LxMeshRenderer *mr = lx_get_mesh(ED.scene, g_pick_ent);
    UiNode *slot = mr ? find_slot(ui_root(ED.ui), mr->mesh) : NULL;
    SMOKE_CHECK(slot != NULL, "the Mesh field is a slot");
    if (!slot) return;
    slot->on_click(slot);
    SMOKE_CHECK(ed_picker_tile_count() >= 5, "the mesh picker has the built-in meshes (%d)", ed_picker_tile_count());
}
static void s_pick_mesh_shot(void) { sg_shot("picker_meshes.ppm"); }
static void s_pick_cancel(void) {
    UiNode *c = find_node(ui_modal_node(ED.ui), NULL, "Cancel");
    SMOKE_CHECK(c != NULL, "the picker has Cancel");
    if (c) c->on_click(c);
    LxMeshRenderer *mr = lx_get_mesh(ED.scene, g_pick_ent);
    SMOKE_CHECK(!ed_picker_open_now() && mr && !strcmp(mr->mesh, "builtin:cube"), "Cancel leaves the slot alone");
    lx_entity_destroy(ED.scene, g_pick_ent);
    ed_select(0);
}

static UiNode *find_drop(UiNode *n, const int *v) {
    if (!n) return NULL;
    if (n->type == UI_DROPDOWN && n->i == v) return n;
    for (UiNode *c = n->first; c; c = c->next) { UiNode *r = find_drop(c, v); if (r) return r; }
    return NULL;
}
static void s_grain_off(void) { if (ED.inspector_tabs) ED.inspector_tabs->tab_index = 1; lx_graphics_settings()->film_grain = ED.project.graphics.film_grain = 0; }
static void s_grain_on(void) {
    LxGraphicsSettings *g = lx_graphics_settings();
    UiNode *d = find_drop(ED.lighting_panel, &g->grain_style);
    SMOKE_CHECK(d && !d->disabled && d->on_change, "the grain style can be chosen with no grain yet");
    if (!d) return;
    *d->i = LX_GRAIN_HORROR;
    d->on_change(d);
    SMOKE_CHECK(g->film_grain > 0 && ED.project.graphics.film_grain > 0 && ED.project.graphics.grain_style == LX_GRAIN_HORROR, "...and choosing one turns some on");
}
static void s_grain_check(void) {
    UiNode *d = find_drop(ED.lighting_panel, &lx_graphics_settings()->grain_style);
    SMOKE_CHECK(d && !d->disabled, "the grain style stays usable");
    smoke_shot("grain_horror.ppm");
    lx_graphics_settings()->film_grain = ED.project.graphics.film_grain = 0;
    lx_graphics_settings()->grain_style = LX_GRAIN_MONO;
    if (ED.inspector_tabs) ED.inspector_tabs->tab_index = 0;
}

/* particles: make one, choose a preset, add and remove layers, undo, play */
static LxEntity g_fx;
static void s_fx_make(void) {
    g_fx = ed_create("Particle System");
    SMOKE_CHECK(g_fx && lx_get_particles(ED.scene, g_fx) && lx_get_particles(ED.scene, g_fx)->count > 1, "Create > Particle System");
    ed_particles_pick(g_fx);
}
static void s_fx_picker(void) {
    SMOKE_CHECK(ui_has_modal(ED.ui), "the preset picker is open");
    smoke_shot("particles_picker.ppm");
    ed_particles_test("search", "explosion");
    ed_particles_test("use", "Big Explosion");
}
static void s_fx_chosen(void) {
    LxParticles *p = lx_get_particles(ED.scene, g_fx);
    SMOKE_CHECK(p && !strcmp(p->preset, "Big Explosion") && !strcmp(lx_entity_name(ED.scene, g_fx), "Big Explosion"), "the preset is on the object, and names it");
    SMOKE_CHECK(!ui_has_modal(ED.ui), "...and the picker is gone");
    ed_particles_open_layer(2);
}
static void s_fx_layers(void) {
    smoke_shot("particles.ppm");
    LxParticles *p = lx_get_particles(ED.scene, g_fx);
    int n = p ? p->count : 0;
    ed_particles_test("remove", "2");
    p = lx_get_particles(ED.scene, g_fx);
    SMOKE_CHECK(p && p->count == n - 1, "delete a layer");
    ed_particles_test("add", "4");
    p = lx_get_particles(ED.scene, g_fx);
    SMOKE_CHECK(p && p->count == n && p->layers[n - 1].look == LX_LOOK_LIQUID, "add a layer of liquid");
    ed_particles_test("up", "");
    p = lx_get_particles(ED.scene, g_fx);
    SMOKE_CHECK(p && p->layers[n - 2].look == LX_LOOK_LIQUID, "move it up");
    ed_undo();
    ed_undo();
}
static void s_fx_undone(void) {
    LxEntity e = lx_entity_find(ED.scene, "Big Explosion");
    LxParticles *p = lx_get_particles(ED.scene, e);
    SMOKE_CHECK(p && p->count == 7, "undo takes the new layer away again");
    ed_play();
}
static void s_fx_playing(void) {
    LxEntity e = lx_entity_find(ED.scene, "Big Explosion");
    SMOKE_CHECK(e && lx_particles_playing(ED.scene, e), "it plays in the game");
    lx_spawn_effect(ED.scene, "Blood Hit", lx_v3(0, 1, 0), 1);
    lx_spawn_effect(ED.scene, "Splash", lx_v3(1, 0, 0), 1);
}
static void s_fx_stop(void) { smoke_shot("particles_play.ppm"); ed_stop(); }
static void s_fx_gone(void) {
    LxEntity e = lx_entity_find(ED.scene, "Big Explosion");
    SMOKE_CHECK(!lx_entity_find(ED.scene, "Blood Hit"), "Stop: what the game spawned is gone");
    if (e) lx_entity_destroy(ED.scene, e);
    ED.selected = 0;
    ED.inspector_dirty = true;
    ed_mark_changed();
    ed_commit();
}

/* the Cutscene workspace: make a film, edit it, undo, play it in the game */
static void s_cut_open(void) {
    if (!lx_entity_find(ED.scene, "Cube")) lx_spawn_primitive(ED.scene, LX_PRIM_CUBE, "Cube", lx_v3(0, 0.5f, 0));
    ed_cutscene_open(0);
}
static void s_cut_demo(void) {
    if (!ed_cutscene_film()) ed_cutscene_demo();
    LxCutscene *c = ed_cutscene_film();
    SMOKE_CHECK(c && c->shot_count == 5, "a cutscene with five shots");
    LxEntity rig = lx_entity_find(ED.scene, "Cutscene");
    SMOKE_CHECK(rig && lx_get_cutscene(ED.scene, rig) && lx_cutscene_camera(ED.scene, rig), "the rig is an object with a cutscene and its own camera");
    SMOKE_CHECK(ED.hierarchy->hidden && ED.bottom_tabs->hidden, "the editor makes room for the film");
}
static void s_cut_edit(void) {
    LxCutscene *c = ed_cutscene_film();
    if (!c) return;
    float len = lx_cutscene_length(c), key = c->tracks[0].keys[1].time;
    ed_cutscene_test("shot", 0);
    ed_cutscene_test("length", c->shots[0].length + 2);
    SMOKE_CHECK(fabsf(lx_cutscene_length(c) - len - 2) < 1e-3f && fabsf(c->tracks[0].keys[1].time - key - 2) < 1e-3f, "a longer shot moves what comes after it");
    ed_undo();
}
static void s_cut_undone(void) {
    LxCutscene *c = ed_cutscene_film();
    SMOKE_CHECK(c && fabsf(c->shots[0].length - 4) < 1e-3f, "undo puts the length back, and the film is still open");
    ed_cutscene_test("shot", 1);
    ed_cutscene_test("duplicate", 0);
    SMOKE_CHECK(c && c->shot_count == 6, "duplicate a shot");
    ed_cutscene_test("delete", 0);
    SMOKE_CHECK(c && c->shot_count == 5, "...and delete it");
    ed_cutscene_test("preset", (float)lx_shot_preset_find("Slow Push In"));
    ed_cutscene_test("mode", 1);
    ed_cutscene_test("time", 3);
    ed_cutscene_test("key", 0);
    SMOKE_CHECK(c && c->tracks[0].key_count == 4, "key an object at the playhead");
}
/* the camera's keyframes, Auto Key, recording and the shot library */
static void s_cut_keys(void) {
    LxCutscene *c = ed_cutscene_film();
    if (!c) return;
    SMOKE_CHECK(c->shots[2].move == LX_SHOT_KEYS && !strcmp(c->shots[2].setup.preset, "Slow Push In") && !c->shots[2].setup.changed, "a shot from the library");
    ed_cutscene_test("mode", 0);
    ed_cutscene_test("shot", 3);
    float at = lx_cutscene_shot_start(c, 3);
    ed_cutscene_test("time", at + 1);
    ed_cutscene_test("push", 1);
    SMOKE_CHECK(c->shots[3].rows[0].count == 1, "without Auto Key, moving the camera keeps nothing...");
    ed_cutscene_test("camera key", 0);
    SMOKE_CHECK(c->shots[3].move == LX_SHOT_KEYS && c->shots[3].rows[0].count == 2, "...until K");
    ed_cutscene_test("auto", 1);
    ed_cutscene_test("time", at + 2);
    ed_cutscene_test("push", -2);
    SMOKE_CHECK(c->shots[3].rows[0].count == 3 && c->shots[3].rows[1].count == 3 && c->shots[3].rows[2].count == 2, "Auto Key keys what moved, and only that");
    ed_cutscene_test("auto", 0);
    ed_cutscene_test("curves", 10);
    ed_cutscene_test("pick key", 1);
    ed_cutscene_test("feel", 5);
    SMOKE_CHECK(c->shots[3].rows[0].keys[1].in.kind == LX_SLOPE_CHORD && c->shots[3].rows[1].keys[0].out.v.x == 3, "a curve preset shapes every row of its moment");
    ed_cutscene_test("delete key", 0);
    SMOKE_CHECK(c->shots[3].rows[0].count == 2 && c->shots[3].rows[1].count == 2, "delete a keyframe");
    ed_undo();
}
static void s_cut_record(void) {
    LxCutscene *c = ed_cutscene_film();
    SMOKE_CHECK(c && c->shots[3].rows[0].count == 3, "undo brings it back");
    if (!c) return;
    ed_cutscene_test("shot", 4);
    ed_cutscene_test("record", 0);
}
static void s_cut_fly(void) { ed_cutscene_test("push", 0.3f); }
static void s_cut_recorded(void) {
    ed_cutscene_test("record", 0);
    LxCutscene *c = ed_cutscene_film();
    SMOKE_CHECK(c && c->shots[4].move == LX_SHOT_KEYS && c->shots[4].rows[0].count >= 1 && c->shots[4].rows[0].count < 12, "a recording becomes a few keyframes");
    ed_cutscene_test("library", 0);
    SMOKE_CHECK(ui_has_modal(ED.ui), "the shot library opens");
}
static void s_cut_library(void) {
    UiNode *use = find_node(ui_modal_node(ED.ui), NULL, "Use This Shot");
    SMOKE_CHECK(use && use->disabled, "nothing chosen yet");
    ui_close_modal(ED.ui);
    ed_cutscene_test("shot", 0);
}
static void s_cut_finish(void) { ed_cutscene_test("mode", 2); ed_cutscene_test("clip", 1); }
static void s_cut_shot(void) { smoke_shot("cutscene.ppm"); ed_cutscene_test("film", 0); ed_cutscene_test("screen", 1); ed_cutscene_test("cinema", 1); }
static void s_cut_play(void) {
    ed_cutscene_test("cinema", 0);
    LxCutscene *c = ed_cutscene_film();
    if (c) c->play_on_start = true;
    ed_play();
    SMOKE_CHECK(ED.view_tabs->tab_index == 0, "Play watches the film in the game");
}
static void s_cut_playing(void) {
    LxEntity e = lx_cutscene_current(ED.scene);
    SMOKE_CHECK(e && lx_scene_main_camera(ED.scene) == lx_cutscene_camera(ED.scene, e), "the game is filmed by the cutscene's camera");
    smoke_shot("cutscene_game.ppm");
}
static void s_cut_stop(void) { ed_stop(); }
static void s_cut_done(void) {
    LxEntity cam = lx_scene_main_camera(ED.scene);
    SMOKE_CHECK(!lx_cutscene_current(ED.scene) && cam && lx_get_camera(ED.scene, cam)->priority > LX_CUTSCENE_CAMERA_REST, "Stop: the game's own camera again");
    SMOKE_CHECK(!ED.hierarchy->hidden && !ED.bottom_tabs->hidden, "...and the panels are back");
}

static const struct { int frame; SmokeFn fn; const char *what; } TPL_STEPS[] = {
    {0, s_tpl_close, "close the project"},
    {4, s_tpl_dialog, "New Project"},
    {8, s_tpl_pick, "pick the First Person Shooter template"},
    {12, s_tpl_dialog_shot, "screenshot of the New Project dialog"},
    {14, s_tpl_fps, "create and open the FPS template"},
    {20, s_tpl_play, "play the FPS template"},
    {84, s_tpl_fps_playing, "the FPS template runs"},
    {86, s_tpl_stop, "stop"},
    {90, s_tpl_stopped, "edit mode, mouse free"},
    {92, s_tpl_tps, "create and open the Third Person template"},
    {98, s_tpl_play, "play the Third Person template"},
    {164, s_tpl_tps_playing, "the Third Person template runs"},
    {166, s_tpl_stop, "stop"},
    {170, s_tpl_stopped, "edit mode, mouse free"},
    {171, s_static_select, "select an enemy's body"},
    {173, s_static_check, "its Static switch is faded and off"},
    {174, s_gi_view, "look over the arena and let the GI settle"},
    {240, s_gi_live, "Live GI lights its levels"},
    {242, s_ls_setup, "a point light between two walls"},
    {252, s_ls_shot_off, "picture with its shadows off"},
    {256, s_ls_on, "turn its shadows on"},
    {266, s_ls_shot_on, "picture with its shadows on"},
    {270, s_ls_check, "the floor behind each wall is in shadow"},
    {292, s_leak_setup, "two rooms, a thin wall, a lamp in one"},
    {352, s_leak_shot, "picture of the two rooms"},
    {356, s_leak_check, "the dark room stays dark"},
    {358, s_bake_setup, "a box on a floor under a Baked sun"},
    {362, s_bake_compare, "the GPU lightmapper matches the CPU one"},
    {364, s_bake_apply, "bake it"},
    {376, s_bake_shot, "picture of the baked scene"},
    {380, s_bake_check, "the baked shadow shows"},
    {381, s_bake_done, "lens effects back on"},
    {382, s_pick_setup, "a cube to fill slots on"},
    {386, s_pick_open, "click its Material slot"},
    {400, s_pick_shot, "picture of the material picker"},
    {402, s_pick_apply, "search, choose Metal, Apply"},
    {406, s_pick_mesh, "click its Mesh slot"},
    {420, s_pick_mesh_shot, "picture of the mesh picker"},
    {422, s_pick_cancel, "Cancel"},
    {426, s_cut_open, "open the Cutscene workspace"},
    {429, s_cut_demo, "make a film"},
    {434, s_cut_edit, "trim a shot, undo"},
    {437, s_cut_undone, "shots and keys"},
    {439, s_cut_keys, "camera keyframes"},
    {440, s_cut_record, "record the camera"},
    {444, s_cut_fly, "fly"},
    {447, s_cut_fly, "fly"},
    {450, s_cut_recorded, "finish recording"},
    {453, s_cut_library, "the shot library"},
    {455, s_cut_finish, "the Finish mode, a subtitle picked"},
    {460, s_cut_shot, "picture of the workspace"},
    {464, s_cut_play, "play the game"},
    {482, s_cut_playing, "the film plays in the game"},
    {484, s_cut_stop, "stop"},
    {488, s_cut_done, "back to normal"},
    {490, s_grain_off, "the Rendering tab, no film grain"},
    {493, s_grain_on, "choose the horror grain"},
    {497, s_grain_check, "picture of the horror grain"},
    {501, s_fx_make, "make a Particle System"},
    {515, s_fx_picker, "the preset picker"},
    {519, s_fx_chosen, "the chosen effect"},
    {529, s_fx_layers, "delete, add and move layers, undo"},
    {533, s_fx_undone, "undone; play"},
    {539, s_fx_playing, "the effect plays in the game"},
    {547, s_fx_stop, "stop"},
    {551, s_fx_gone, "back to normal"},
};
static int g_tpl_base = -1;

bool ed_smoke_step(int frame) {
    double now = lx_time();
    if (g_frame_prev > 0 && frame > 5) g_frame_times[g_frame_n++ % 32] = now - g_frame_prev;
    g_frame_prev = now;
    big_watch();
    for (size_t i = 0; i < sizeof STEPS / sizeof STEPS[0]; i++)
        if (STEPS[i].frame == frame) {
            LX_INFO("[smoke] %s", STEPS[i].what);
            if (ED.mode == ED_MODE_EDITOR || frame >= 216) STEPS[i].fn(); /* the last steps run in the Project Manager */
        }
    int last = 0;   /* the template steps start after the last step above */
    for (size_t i = 0; i < sizeof STEPS / sizeof STEPS[0]; i++) last = lx_maxi(last, STEPS[i].frame);
    if (frame <= last || (g_big_last && !g_big_done)) return true;
    if (g_tpl_base < 0) g_tpl_base = frame + 1;
    for (size_t i = 0; i < sizeof TPL_STEPS / sizeof TPL_STEPS[0]; i++)
        if (TPL_STEPS[i].frame == frame - g_tpl_base) {
            LX_INFO("[smoke] %s", TPL_STEPS[i].what);
            TPL_STEPS[i].fn();
        }
    return frame - g_tpl_base < 556;
}
