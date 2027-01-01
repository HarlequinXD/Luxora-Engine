/* Luxora Editor: shared state between editor modules. */
#ifndef LX_EDITOR_H
#define LX_EDITOR_H
#include "ui.h"
#include <ctype.h>

#define ED_MAX_UNDO 100
#define ED_MAX_LOG 1000
#define ED_MAX_RECENT 12

typedef enum EdMode { ED_MODE_PROJECT_MANAGER, ED_MODE_EDITOR } EdMode;
typedef enum EdPlayState { ED_EDIT, ED_PLAYING, ED_PAUSED } EdPlayState;
typedef enum EdGizmo { ED_GIZMO_SELECT, ED_GIZMO_MOVE, ED_GIZMO_ROTATE, ED_GIZMO_SCALE } EdGizmo;

typedef struct EdLogLine { LxLogLevel level; char text[300]; double time; } EdLogLine;

typedef struct Editor {
    UiCtx *ui;
    EdMode mode;
    bool quit;
    float dt, fps;
    double time;

    /* project */
    LxProject project;
    bool has_project;
    /* Opening/closing a project frees GPU resources the current frame may already
       be using, so requests made mid-frame (menu clicks) run once the frame ends. */
    bool in_frame;
    bool pending_close;
    char pending_open[LX_PATH_MAX];
    char recent[ED_MAX_RECENT][LX_PATH_MAX];
    char engine_root_pref[LX_PATH_MAX];   /* user-chosen engine folder (Build Settings), "" = automatic */
    int recent_count;

    /* scene */
    LxScene *scene;
    uint32_t scene_gen;              /* +1 whenever ED.scene is replaced: panels bound to the old one rebuild */
    char scene_ref[LX_REF_MAX];      /* relative to Assets, "" = unsaved */
    bool dirty;
    bool save_prompt_open;
    EdPlayState play;
    char *play_snapshot;             /* scene text before entering play mode */
    LxEntity selected;
    char selected_asset[LX_PATH_MAX];/* absolute path of the selected asset ("" = none) */

    /* undo */
    char *undo[ED_MAX_UNDO];
    int undo_count;
    char *redo[ED_MAX_UNDO];
    int redo_count;
    char *snapshot;                  /* state after the last committed change */
    bool change_pending;

    /* viewport & editor camera */
    LxRenderTarget *viewport_rt;
    LxVec3 cam_pos;
    float cam_yaw, cam_pitch, cam_speed;
    float cam_fov;
    EdGizmo gizmo;
    bool gizmo_local, show_grid, show_icons, snap, show_stats;
    float snap_move, snap_rotate, snap_scale;
    bool game_view;                  /* render through the scene's main camera */
    bool game_view_before_play;

    /* panels */
    UiNode *root, *menubar, *toolbar, *status;
    UiNode *hierarchy, *hierarchy_list, *hierarchy_search_box;
    UiNode *inspector_tabs, *inspector, *lighting_panel, *stats_panel;
    UiNode *bottom_tabs, *content_panel, *console_panel, *mixer_panel, *scenes_panel;
    UiNode *viewport;
    UiNode *view_tabs, *graph_panel, *animator_panel, *cutscene_panel;  /* Scene | State Graph | Animator | Cutscene */
    uint64_t hierarchy_hash;
    char hierarchy_search[64];
    LxEntity inspector_entity;
    uint32_t inspector_comps;
    const void *inspector_storage;   /* scene entity array the inspector is bound to */
    char inspector_asset[LX_PATH_MAX];
    bool inspector_dirty;
    LxEntity expanded[256];
    int expanded_count;

    /* content browser */
    char content_dir[LX_PATH_MAX];
    char content_search[64];
    bool content_dirty, content_list_view;
    float content_tile;
    UiNode *content_tree, *content_grid, *content_path;

    /* console */
    EdLogLine log[ED_MAX_LOG];
    int log_count, log_start;
    bool console_dirty, console_show[3], console_autoscroll;
    char console_filter[64];
    int errors, warnings;

    /* build */
    volatile long building;
    char build_status[160];
    float build_progress;
} Editor;

extern Editor ED;

/* main / shell */
void ed_set_mode(EdMode mode);
void ed_open_project(const char *root);
void ed_close_project(void);
void ed_request_close_project(void);   /* close and return to the Project Manager */
void ed_run_pending(void);             /* called by the main loop between frames */
void ed_build_shell(void);
void ed_update(float dt);
void ed_render(void);
bool ed_viewport_showing_game(void);
bool ed_viewport_to_screen(LxVec3 p, LxVec2 *out);
void ed_shortcuts(void);
void ed_save_prefs(void);
void ed_load_prefs(void);
void ed_add_recent(const char *root);
void ed_update_title(void);

/* scene management */
void ed_new_scene(const char *name);
bool ed_open_scene(const char *ref);
bool ed_save_scene(void);
void ed_save_scene_as_dialog(void);
void ed_new_scene_dialog(void);
void ed_set_scene(LxScene *s, const char *ref);
void ed_scene_replaced(void);         /* call after changing ED.scene */
void ed_panels_unbind_scene(void);
void ed_panels_forget(void);     /* panels.c: switch off widgets bound to scene memory */
bool ed_confirm_discard(void (*then)(void));
/* "Save changes to <scene> before <action>?" with Save / Don't Save / Cancel; then() runs after Save or Don't Save */
void ed_save_prompt(const char *action, void (*then)(void));
/* window chrome (chrome.c) */
void ed_chrome_init(void);
uint32_t ed_app_icon_texture(void);
UiNode *ed_app_icon(UiNode *parent, float size);
UiNode *ed_titlebar_begin(UiNode *parent);
void ed_titlebar_end(UiNode *bar, const char *title);
void ed_titlebar_set_title(const char *title);
void ed_chrome_forget(void);
void ed_chrome_frame_before_ui(void);
void ed_chrome_frame_after_ui(void);
void ed_request_quit(void);   /* close button, Alt+F4, File > Exit: asks to save first */

/* undo */
void ed_mark_changed(void);      /* something changed; committed when the edit gesture ends */
void ed_bake_update(void);
void ed_bake_volume_fit(LxEntity e);   /* panels.c: box a Baked Lighting Volume around the Static objects */       /* panels.c: runs a running lightmap bake a slice per frame */
void ed_commit(void);
void ed_undo(void);
void ed_redo(void);
void ed_reset_history(void);

/* selection & entity actions */
void ed_select(LxEntity e);
void ed_select_asset(const char *abs_path);
LxEntity ed_create(const char *what);  /* "Empty", "Cube", "Point Light", ... */
void ed_delete_selected(void);
void ed_duplicate_selected(void);
void ed_focus_selected(void);
void ed_rename_dialog(LxEntity e);

/* play mode */
void ed_play(void);
void ed_pause(void);
void ed_stop(void);
void ed_step(void);
void ed_forget_destroyed_selection(void);

/* panels */
UiNode *ed_hierarchy_panel(UiNode *parent);
UiNode *ed_inspector_panel(UiNode *parent);
UiNode *ed_lighting_panel(UiNode *parent);
UiNode *ed_stats_panel(UiNode *parent);
UiNode *ed_content_panel(UiNode *parent);
UiNode *ed_console_panel(UiNode *parent);
UiNode *ed_mixer_panel(UiNode *parent);
UiNode *ed_scenes_panel(UiNode *parent);
UiNode *ed_viewport_panel(UiNode *parent);
void ed_content_refresh(void);
void ed_content_open_dir(const char *abs_dir);
void ed_log_sink(LxLogLevel level, const char *msg, void *user);
UiIcon ed_icon_for_entity(LxScene *s, LxEntity e);
UiIcon ed_icon_for_file(const char *name, bool dir);
uint32_t ed_color_for_icon(UiIcon icon);

/* State Graph editor (graph_editor.c, graph_inspector.c) */
UiNode *ed_graph_panel(UiNode *parent);
UiNode *ed_animator_panel(UiNode *parent);
bool ed_graph_has_focus(void);
bool ed_graph_keys(void);                 /* true: the graph view took the keyboard */
void ed_graph_forget(void);
void ed_graph_edit(LxEntity e, int slot);
void ed_graph_open_asset(const char *ref);
bool ed_attach_graph_asset(LxEntity e, const char *type, const char *ref);
void ed_content_new_asset(const char *kind, const char *name);   /* the Create menu: "graph", "animator", "material" (open folder) */   /* dropped on an object: "graph" / "animator" */
void ed_animator_open_asset(const char *ref);
void ed_animator_forget(void);          /* the UI is being rebuilt: drop what it was editing */
void ed_animator_show(LxEntity e);      /* show this object's animator graph in the Animator tab */
void ed_animator_new_for(LxEntity e);   /* make one for it, and show it */
bool ed_animator_keys(void);
bool ed_animator_add_state(const char *name);
bool ed_animator_select_state(const char *name);
bool ed_animator_add_transition(const char *from, const char *to);
bool ed_animator_has_focus(void);
bool ed_graph_select_state(const char *name);
const char *ed_graph_stress(uint32_t seed);       /* stress tester: one random graph edit */
bool ed_graph_check(char *err, size_t cap);
void ed_state_graph_section(UiNode *sec, LxEntity e);
void ed_graph_asset_inspector(UiNode *body, const char *ref);
void ed_animator_asset_inspector(UiNode *body, const char *ref);

/* cutscene_editor.c: the Cutscene workspace */
UiNode *ed_cutscene_panel(UiNode *parent);
void ed_particles_section(UiNode *sec, LxEntity e);     /* the Inspector's Particle System section (particles_editor.c) */
void ed_particles_render(void);
void ed_particles_shutdown(void);
void ed_particles_pick(LxEntity e);                     /* the preset picker */
LxEntity ed_particles_create(void);
void ed_particles_open_layer(int layer);
void ed_particles_test(const char *what, const char *arg);
void ed_particles_sheet(const char *spec);             /* screenshots */
/* shot_library.c: the shot presets as moving pictures */
void ed_shots_pick(const char *current, void (*done)(int preset, bool its_length));
void ed_shots_picture(UiNode *img, int preset, bool lively);
void ed_shots_render(void);
void ed_shots_shutdown(void);
void ed_shots_sheet(const char *spec);
LxEntity ed_cutscene_create(void);           /* the rig (Create > Cutscene) */
void ed_cutscene_open(LxEntity e);
void ed_cutscene_render(void);
bool ed_cutscene_keys(void);                 /* true: the workspace took the keyboard */
bool ed_cutscene_inspector(UiNode *body);    /* fills the Inspector while the workspace is open */
bool ed_cutscene_has_inspector(void);
bool ed_cutscene_flying(void);               /* a shot's camera is being flown: one undo step when it lands */
void ed_cutscene_settings(UiNode *body);
void ed_cutscene_section(UiNode *sec, LxEntity e);
void ed_cutscene_forget(void);
void ed_cutscene_shutdown(void);             /* its pictures are of this project */
void ed_cutscene_test(const char *what, float v);
LxCutscene *ed_cutscene_film(void);
float ed_cutscene_playhead(void);
/* viewport.c: gizmos and mouse rays in another picture, until the next frame */
void ed_viewport_borrow(float x, float y, float w, float h, LxMat4 view, LxMat4 proj, LxVec3 eye);

/* windows */
void ed_project_settings(int category);  /* 0 general, 1 graphics, 2 sound, 3 input, 4 platforms, 5 physics */
#define ED_SETTINGS_TAGS 6
void ed_settings_rebuild(void);
/* tags_layers.c */
void ed_tags_learn(void);
void ed_tag_layer_row(UiNode *body, LxEntity e);
void ed_tag_layer_button(UiNode *row, UiNode *field, const char *param);
void ed_tags_layers_page(UiNode *body);
bool ed_tags_test_pick(int what, const char *text);
int ed_tags_test_add(int what, const char *text);
void ed_build_settings(void);
void ed_about(void);
void ed_shortcuts_help(void);

/* project manager */
void ed_project_manager_build(void);

/* build pipeline */
void ed_build(LxPlatform target, bool run);
void ed_build_poll(void);
const char *ed_engine_root(void);       /* engine source folder, "" when none was found */
bool ed_prebuilt_player(LxPlatform target, char *out, size_t cap);   /* ready-made player shipped with the editor */
/* how a build for `target` would be made, and what's missing (Build Settings shows this) */
typedef struct EdBuildPlan {
    bool prebuilt;                       /* no compiling needed */
    bool can_build;
    char prebuilt_path[LX_PATH_MAX];
    char engine[LX_PATH_MAX];
    int custom_count;                    /* behaviours from your scripts used by scenes/prefabs */
    char custom[4][LX_NAME_MAX];
    int scripts;                         /* .c files under Assets */
    bool cmake;
    char problem[512];                   /* why it can't build, in plain words */
} EdBuildPlan;
void ed_build_plan(LxPlatform target, EdBuildPlan *plan);

/* helpers shared by panels */
UiNode *ed_panel_header(UiNode *parent, UiIcon icon, const char *title);
UiNode *ed_section(UiNode *parent, UiIcon icon, const char *title, bool *open, void (*on_menu)(UiNode *));
UiNode *ed_prop_row(UiNode *parent, const char *label);
UiNode *ed_vec3_row(UiNode *parent, const char *label, float *v, float step, void (*on_change)(UiNode *));
void ed_field_changed(UiNode *n);
void ed_relative_asset(char *out, size_t cap, const char *abs_path);
/* renames or moves a file or folder under Assets; the open scene, the startup scene and the build's scene list follow
 * it, and a renamed scene takes its new name. false (and a message) when something already has that name */
bool ed_asset_rename(const char *from_abs, const char *to_abs);
void ed_confirm(const char *title, const char *message, const char *ok_text, void (*on_ok)(void));
void ed_prompt(const char *title, const char *label, const char *initial, void (*on_ok)(const char *text));


void ed_materials_flush(bool force);
LxVec3 ed_spawn_point(void);              /* in front of the editor camera, on the ground */
extern const char *const ED_GRAIN_STYLES[3];   /* panels.c */
void ed_grain_frame(UiNode *n);
void ed_grain_picked(LxGraphicsSettings *g);
/* prefabs.c */
LxEntity ed_prefab_root(LxEntity e);
bool ed_prefab_create(LxEntity e, const char *dir);
LxEntity ed_prefab_place(const char *ref, LxVec3 pos, LxEntity parent);
void ed_prefab_apply(LxEntity e);
void ed_prefab_unlink(LxEntity e);
void ed_prefab_select_asset(LxEntity e);
/* models.c: imported models (FBX), the Animator, and the Avatar window */
LxEntity ed_model_place(const char *ref, LxVec3 pos, LxEntity parent);
void ed_model_inspector(UiNode *body, const char *ref);
void ed_animator_section(UiNode *sec, LxEntity e);
/* terrain_tools.c: the Terrain inspector and its brushes in the Scene view */
void ed_terrain_section(UiNode *sec, LxEntity e);
bool ed_terrain_tool_active(void);
void ed_terrain_viewport(LxRay ray, bool hot, bool inside);
void ed_terrain_draw(UiCtx *ui);
void ed_terrain_frame(void);
LxEntity ed_terrain_create(void);
void ed_terrain_unique_folder(const char *base, char *out, size_t cap);
/* forge_tools.c: Lux Forge - modelling Forge Meshes in the Scene view (Object, Vertex, Edge and Face modes) */
bool ed_forge_editing(void);              /* a Forge Mesh is picked and its points, edges or faces are being edited */
int ed_forge_mode(void);                  /* 0 Object, 1 Vertex, 2 Edge, 3 Face */
void ed_forge_set_mode(int mode);
void ed_forge_frame(void);
void ed_forge_play(void);
void ed_forge_viewport(LxRay ray, bool hot, bool inside);
void ed_forge_draw(UiCtx *ui);
bool ed_forge_keys(void);                 /* true: Lux Forge used the key */
void ed_forge_section(UiNode *sec, LxEntity e);
LxEntity ed_forge_create(LxForgeShape shape);
void ed_forge_shape_picker(float x, float y);
void ed_forge_shape_picker_soon(float x, float y);   /* from a menu item: opens once the menu has closed */
int ed_forge_selection_count(void);       /* smoke test helpers */
void ed_forge_test_pick_face_facing(LxVec3 normal);
bool ed_forge_test_tool(const char *name);
void ed_forge_test_adjust(float distance);
int ed_forge_test_bevel(int what, float width);
void ed_forge_demo(int stage);
/* forge_build.c: Build mode, for a picked Building */
bool ed_build_picked(void);
bool ed_build_editing(void);
void ed_build_frame(void);
void ed_build_viewport(LxRay ray, bool hot, bool inside);
void ed_build_draw(UiCtx *ui);
bool ed_build_keys(void);
void ed_build_section(UiNode *sec, LxEntity e);
bool ed_build_test_tool(const char *name);
void ed_build_test_view(int level, bool inside);
void ed_build_demo(int what);
void ed_forge_test_pick_edge_along(LxVec3 dir);
/* viewport.c: the move / rotate / scale gizmo, for tools that move things other than objects */
int ed_gizmo_pick(LxVec3 centre, const LxVec3 axes[3]);    /* -1 none, 0..2 an axis, 3 the middle */
void ed_gizmo_draw(UiCtx *ui, LxVec3 centre, const LxVec3 axes[3], int active);
float ed_gizmo_size(LxVec3 centre);
float ed_axis_param(LxVec3 origin, LxVec3 axis, LxRay r);
bool ed_ray_plane(LxRay r, LxVec3 p0, LxVec3 n, LxVec3 *hit);
LxVec3 ed_view_forward(void);
LxVec3 ed_view_eye(void);
LxRay ed_mouse_ray(void);
/* grid snapping: snapping is on (or Ctrl is held); the grid size is ED.snap_move */
bool ed_snapping(void);
int ed_world_axis(LxVec3 d);              /* 0/1/2 when d runs along world X/Y/Z, else -1 */
float ed_snap_grid(float v);
LxVec3 ed_snap_grid3(LxVec3 p);
void ed_forge_snap_selection(void);       /* a Forge Mesh's picked points onto the grid */
void ed_avatar_window(const char *ref);
void ed_avatar_refresh_dots(void);
void ed_remember_scene(void);           /* editor.c: reopen this scene next time */   /* panels.c: write edited materials */

/* thumbs.c: image thumbnails made in the background, cached in Library/Thumbnails */
uint32_t ed_thumb_get(const char *path, uint64_t size, int dim, float *aspect, int *src_w, int *src_h);   /* 0 = not ready yet */
void ed_thumbs_mark_visible(void);
bool ed_thumbs_poll(void);
void ed_thumbs_cancel_queued(void);
void ed_thumbs_shutdown(void);

/* previews.c: rendered thumbnails of models, meshes, materials, animation clips and prefabs */
bool ed_preview_supported(const char *kind);
uint32_t ed_preview_get(const char *kind, const char *ref);   /* 0 = not drawn yet (it's queued) */
bool ed_preview_failed(const char *kind, const char *ref);
void ed_previews_forget(const char *ref);                     /* NULL = all */
void ed_previews_render(void);                                /* in the frame, after the editor's views */
void ed_previews_shutdown(void);

/* picker.c: the asset picker window and the slots that open it.
 * Kinds: texture, material, mesh, model, animation, prefab, sound, scene, graph, object */
typedef void (*EdPickDone)(void *user, const char *value);
void ed_picker_open(const char *kind, const char *current, const char *context_model, UiNode *target, EdPickDone done, void *user);
UiNode *ed_slot(UiNode *parent, char *buf, int cap, const char *kind);   /* set on_change / user on the result */
void ed_slot_set_context(UiNode *slot, const char *model_ref);          /* animation slots: this character's clips first */
void ed_slot_name(const char *kind, const char *value, char *out, size_t cap);
bool ed_picker_open_now(void);
bool ed_picker_kind_known(const char *kind);   /* false = the picker cannot list it, so the browser would be empty */
int ed_picker_item_count(void);           /* smoke test helpers */
int ed_picker_tile_count(void);
bool ed_picker_choose(const char *value);
void ed_picker_search(const char *text);

/* scripts.c: compiling Assets/Scripts with the built-in compiler */
bool ed_scripts_compile(const char *out_path, bool *had_scripts);
bool ed_scripts_compile_dir(const char *assets, const char *sdk_dir, const char *out_path, bool *had_scripts);
bool ed_scripts_refresh(bool force);
void ed_scripts_poll(void);
void ed_scripts_close(void);
int ed_script_errors(void);
bool ed_scripts_supported(void);
void ed_script_sdk_dir(char *out, size_t cap);
#endif
