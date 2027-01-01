/* Luxora Editor entry point.
 *
 * Command line (also used by CI for automated screenshots):
 *   luxora_editor                         start at the Project Manager
 *   luxora_editor <project folder>        open a project directly
 *   --new <parent> <name>                 create a sample project and open it
 *   --screenshot <file.ppm> --frames N    save a screenshot after N frames and quit
 *   --play                                enter play mode after opening
 *   --smoke                               scripted tour of every window and tool, then quit
 *   --build                               build the open project for this platform, then quit
 *   --show-graph <object>[/<state>]       select the object and open its State Graph (and a state, inside its Sub State)
 *
 * Screenshot helpers: LUXORA_SKY="<hour>[,<weather>]" turns on the Day-night sky, LUXORA_SHOW_LIGHTING=1 shows the
 * Rendering tab. For the State Graph view (environment variables, with --show-graph):
 *   LUXORA_GRAPH_TAB=0..4      inspector tab (FSM, State, Events, Variables, Action Browser)
 *   LUXORA_GRAPH_ZOOM=0.45     the view's zoom once the graph is framed
 *   LUXORA_GRAPH_QUICKADD=1    open the quick-add box
 *   LUXORA_GRAPH_FIND=text     open the Finder with a search
 */
#include "editor.h"

Editor ED;

static void prefs_path(char *out, size_t cap) {
    char dir[LX_PATH_MAX];
    lx_path_join(dir, sizeof dir, lx_home_dir(), ".luxora");
    lx_mkdir_p(dir);
    lx_path_join(out, cap, dir, "editor.prefs");
}

void ed_save_prefs(void) {
    LxStrBuf sb = {0};
    lx_sb_printf(&sb, "# Luxora editor preferences\n[editor]\ncamera_speed = %g\ngrid = %d\nsnap = %d\nicons = %d\n", ED.cam_speed, ED.show_grid,
                 ED.snap, ED.show_icons);
    lx_sb_printf(&sb, "snap_move = %g\nsnap_rotate = %g\nsnap_scale = %g\n", ED.snap_move, ED.snap_rotate, ED.snap_scale);
    for (int i = 0; i < ED.recent_count; i++) lx_sb_printf(&sb, "recent = %s\n", ED.recent[i]);
    if (ED.engine_root_pref[0]) lx_sb_printf(&sb, "engine_root = %s\n", ED.engine_root_pref);
    char path[LX_PATH_MAX];
    prefs_path(path, sizeof path);
    lx_file_write(path, sb.data, sb.len);
    lx_free(sb.data);
}

void ed_load_prefs(void) {
    char path[LX_PATH_MAX];
    prefs_path(path, sizeof path);
    char *text = lx_file_read(path, NULL);
    if (!text) return;
    const char *cur = text;
    char k[64], v[LX_PATH_MAX];
    int r;
    ED.recent_count = 0;
    while ((r = lx_kv_next(&cur, k, sizeof k, v, sizeof v))) {
        if (r != 1) continue;
        if (!strcmp(k, "recent") && ED.recent_count < ED_MAX_RECENT) lx_strcpy(ED.recent[ED.recent_count++], LX_PATH_MAX, v);
        else if (!strcmp(k, "camera_speed")) ED.cam_speed = (float)atof(v);
        else if (!strcmp(k, "grid")) ED.show_grid = lx_parse_bool(v);
        else if (!strcmp(k, "snap")) ED.snap = lx_parse_bool(v);
        else if (!strcmp(k, "icons")) ED.show_icons = lx_parse_bool(v);
        else if (!strcmp(k, "snap_move") && atof(v) > 0) ED.snap_move = (float)atof(v);
        else if (!strcmp(k, "snap_rotate") && atof(v) > 0) ED.snap_rotate = (float)atof(v);
        else if (!strcmp(k, "snap_scale") && atof(v) > 0) ED.snap_scale = (float)atof(v);
        else if (!strcmp(k, "engine_root")) lx_strcpy(ED.engine_root_pref, sizeof ED.engine_root_pref, v);
    }
    lx_free(text);
}

void ed_add_recent(const char *root) {
    for (int i = 0; i < ED.recent_count; i++)
        if (!strcmp(ED.recent[i], root)) {
            memmove(ED.recent[1], ED.recent[0], (size_t)i * LX_PATH_MAX);
            lx_strcpy(ED.recent[0], LX_PATH_MAX, root);
            ed_save_prefs();
            return;
        }
    int n = ED.recent_count < ED_MAX_RECENT ? ED.recent_count : ED_MAX_RECENT - 1;
    memmove(ED.recent[1], ED.recent[0], (size_t)n * LX_PATH_MAX);
    lx_strcpy(ED.recent[0], LX_PATH_MAX, root);
    ED.recent_count = n + 1;
    ed_save_prefs();
}

void ed_set_mode(EdMode mode) {
    ED.mode = mode;
    ED.save_prompt_open = false;
    ed_chrome_forget();
    ui_close_popups(ED.ui);
    ui_close_modal(ED.ui);
    ui_close_windows(ED.ui);
    ui_clear(ED.ui, ui_root(ED.ui));
    ed_panels_forget();
    ed_graph_forget();
    ed_animator_forget();
    ed_cutscene_forget();
    ED.hierarchy = ED.inspector = ED.viewport = NULL;
    ED.view_tabs = ED.graph_panel = ED.animator_panel = ED.cutscene_panel = NULL;
    ED.hierarchy_list = ED.content_grid = ED.content_tree = NULL;
    if (mode == ED_MODE_PROJECT_MANAGER) ed_project_manager_build();
    else ed_build_shell();
    ed_update_title();
}

void ed_update_title(void) {
    char t[256];
    if (ED.mode == ED_MODE_PROJECT_MANAGER || !ED.has_project) snprintf(t, sizeof t, "Luxora Project Manager");
    else
        snprintf(t, sizeof t, "Luxora Editor - %s - %s%s%s", ED.project.name, ED.scene ? lx_scene_name(ED.scene) : "", ED.dirty ? " *" : "",
                 ED.play != ED_EDIT ? "  [PLAYING]" : "");
    lx_platform_set_title(t);
    ed_titlebar_set_title(t);
}

int main(int argc, char **argv) {
    const char *open_dir = NULL, *new_parent = NULL, *new_name = NULL, *shot = NULL, *show_graph = NULL;
    int shot_frames = 60;
    bool auto_play = false, smoke = false, build_game = false;
    int stress_frames = 0;
    extern bool ed_stress;
    for (int i = 1; i < argc; i++) {
        if (!strcmp(argv[i], "--new") && i + 2 < argc) { new_parent = argv[++i]; new_name = argv[++i]; }
        else if (!strcmp(argv[i], "--screenshot") && i + 1 < argc) shot = argv[++i];
        else if (!strcmp(argv[i], "--frames") && i + 1 < argc) shot_frames = atoi(argv[++i]);
        else if (!strcmp(argv[i], "--play")) auto_play = true;
        else if (!strcmp(argv[i], "--smoke")) smoke = true;
        else if (!strcmp(argv[i], "--stress") && i + 1 < argc) { stress_frames = atoi(argv[++i]); ed_stress = true; }
        else if (!strcmp(argv[i], "--build")) build_game = true;
        else if (!strcmp(argv[i], "--show-graph") && i + 1 < argc) show_graph = argv[++i];
        else if (argv[i][0] != '-') open_dir = argv[i];
    }
    memset(&ED, 0, sizeof ED);
    ED.cam_speed = 6.0f;
    ED.show_grid = true;
    ED.show_icons = true;
    ED.cam_fov = 60.0f;
    ED.gizmo = ED_GIZMO_MOVE;
    ED.snap_move = 0.5f;
    ED.snap_rotate = 15.0f;
    ED.snap_scale = 0.1f;
    ED.content_tile = 84;
    ED.console_show[0] = ED.console_show[1] = ED.console_show[2] = true;
    ED.console_autoscroll = true;
    lx_log_add_sink(ed_log_sink, NULL);
    LX_INFO("Luxora Editor %s", LX_VERSION_STRING);
    lx_jobs_init(0);
    lx_register_builtin_behaviours();
    extern void lx_game_register_scripts(void);
    lx_game_register_scripts();
    ed_load_prefs();

    LxWindowDesc wd = {"Luxora Editor", 1600, 940, true, true, false, true};   /* borderless: Luxora draws its own title bar */
    if (!lx_platform_init(&wd)) return 1;
    if (!lx_renderer_init()) {
        lx_platform_shutdown();
        fprintf(stderr, "Luxora Editor needs a GPU with Vulkan 1.3 (or 1.2 + dynamic rendering).\n");
        return 2;
    }
    lx_audio_init();
    ED.ui = ui_create();
    {   /* the editor's remembered panel pointers clear themselves when their nodes are freed */
        UiNode **slots[] = {&ED.root, &ED.menubar, &ED.toolbar, &ED.status, &ED.hierarchy, &ED.hierarchy_list, &ED.hierarchy_search_box,
                            &ED.inspector_tabs, &ED.inspector, &ED.lighting_panel, &ED.stats_panel, &ED.bottom_tabs, &ED.content_panel,
                            &ED.console_panel, &ED.mixer_panel, &ED.scenes_panel, &ED.viewport, &ED.content_tree, &ED.content_grid, &ED.content_path};
        for (size_t i = 0; i < sizeof slots / sizeof slots[0]; i++) ui_track(slots[i]);
    }
    ed_chrome_init();

    static char new_root[LX_PATH_MAX];
    if (new_parent && new_name) {
        LxProject p;
        lx_mkdir_p(new_parent);
        /* if it already exists we simply open it */
        if (lx_project_create(&p, new_parent, new_name, LX_TEMPLATE_SAMPLE_3D)) lx_strcpy(new_root, sizeof new_root, p.root);
        else lx_path_join(new_root, sizeof new_root, new_parent, new_name);
        open_dir = new_root;
    }
    if (open_dir) ed_open_project(open_dir);
    if (!ED.has_project) ed_set_mode(ED_MODE_PROJECT_MANAGER);
    if (show_graph && ED.has_project && ED.scene) {   /* open the State Graph editor on an object */
        char obj[LX_NAME_MAX];
        lx_strcpy(obj, sizeof obj, show_graph);
        char *state = strchr(obj, '/');
        if (state) *state++ = 0;
        LxEntity e = lx_entity_find(ED.scene, obj);
        if (e) { ed_select(e); ed_graph_edit(e, 0); if (state) ed_graph_select_state(state); }
        const char *tab = getenv("LUXORA_GRAPH_TAB");   /* screenshots: 0 FSM, 1 State, 2 Events, 3 Variables, 4 Action Browser */
        extern void ed_graph_show_tab(int tab);
        if (tab) ed_graph_show_tab(atoi(tab));
        const char *zoom = getenv("LUXORA_GRAPH_ZOOM");   /* screenshots: the graph view's zoom (frames the graph first) */
        extern void ed_graph_set_zoom(float z);
        if (zoom) ed_graph_set_zoom((float)atof(zoom));
        extern void ed_graph_quick_add_on_open(void);
        if (getenv("LUXORA_GRAPH_QUICKADD")) ed_graph_quick_add_on_open();   /* screenshots: the quick-add box */
        extern void ge_finder_open(const char *query);
        if (getenv("LUXORA_GRAPH_FIND")) ge_finder_open(getenv("LUXORA_GRAPH_FIND"));   /* screenshots: the Finder */
    }
    if (ED.has_project && ED.scene && getenv("LUXORA_SKY")) {   /* screenshots: "<hour>[,<weather 0..5>]" turns on the Day-night sky */
        LxEnvironment *e = lx_scene_environment(ED.scene);
        e->sky_mode = LX_SKY_DAY_NIGHT;
        const char *v = getenv("LUXORA_SKY");
        lx_sky_set_time(ED.scene, (float)atof(v));
        const char *w = strchr(v, ',');
        if (w) lx_sky_set_weather(ED.scene, (LxWeather)atoi(w + 1), 0);
    }
    if (ED.has_project && getenv("LUXORA_GRAIN")) {   /* screenshots: "<style 0..2>,<strength>[,<size>]" */
        LxGraphicsSettings *g = lx_graphics_settings();
        g->grain_size = 1;
        sscanf(getenv("LUXORA_GRAIN"), "%d,%f,%f", &g->grain_style, &g->film_grain, &g->grain_size);
        ED.project.graphics = *g;
    }
    if (ED.has_project && getenv("LUXORA_SHOW_LIGHTING") && ED.inspector_tabs) ED.inspector_tabs->tab_index = 1;   /* screenshots */
    if (ED.has_project && ED.scene && getenv("LUXORA_FORGE_BUILDING")) ed_build_demo(atoi(getenv("LUXORA_FORGE_BUILDING")));   /* screenshots */
    if (ED.has_project && ED.scene && getenv("LUXORA_SETTINGS")) ed_project_settings(atoi(getenv("LUXORA_SETTINGS")));   /* screenshots */
    if (ED.has_project && ED.scene && getenv("LUXORA_FX")) {   /* screenshots: "<preset>[,pick]" */
        char fx[64];
        lx_strcpy(fx, sizeof fx, getenv("LUXORA_FX"));
        char *pick = strchr(fx, ',');
        if (pick) *pick++ = 0;
        LxEntity e = ed_create("Particle System");
        lx_particles_use_preset(lx_get_particles(ED.scene, e), fx);
        if (getenv("LUXORA_FX_AT")) { LxVec3 at = {0, 0, 0}; sscanf(getenv("LUXORA_FX_AT"), "%f,%f,%f", &at.x, &at.y, &at.z); lx_entity_set_position(ED.scene, e, at); }
        if (getenv("LUXORA_FX_CAM")) sscanf(getenv("LUXORA_FX_CAM"), "%f,%f,%f,%f,%f", &ED.cam_pos.x, &ED.cam_pos.y, &ED.cam_pos.z, &ED.cam_yaw, &ED.cam_pitch);
        if (pick && !strcmp(pick, "pick")) ed_particles_pick(e);
        if (pick && !strcmp(pick, "open")) ed_particles_open_layer(0);
    }
    if (ED.has_project && ED.scene && getenv("LUXORA_SHOT_SHEET")) ed_shots_sheet(getenv("LUXORA_SHOT_SHEET"));   /* screenshots */
    if (ED.has_project && ED.scene && getenv("LUXORA_FX_SHEET")) ed_particles_sheet(getenv("LUXORA_FX_SHEET"));   /* screenshots */
    if (ED.has_project && ED.scene && getenv("LUXORA_FORGE_BEVEL")) ed_forge_demo(atoi(getenv("LUXORA_FORGE_BEVEL")));   /* screenshots */
    if (ED.has_project && ED.scene && getenv("LUXORA_CUTSCENE")) {   /* screenshots: a sample film in the Cutscene workspace; "<mode 0..2>[,<seconds>]" */
        extern void ed_cutscene_demo(void);
        ed_cutscene_open(0);
        if (strcmp(getenv("LUXORA_CUTSCENE"), "empty")) {
            ed_cutscene_demo();
            ed_cutscene_test("mode", (float)atoi(getenv("LUXORA_CUTSCENE")));
            const char *at = strchr(getenv("LUXORA_CUTSCENE"), ',');
            if (at) ed_cutscene_test("time", (float)atof(at + 1));
            char todo[512];   /* LUXORA_CUTSCENE_DO="shot=1;preset=27;curves=0": ed_cutscene_test's, one after another */
            lx_strcpy(todo, sizeof todo, getenv("LUXORA_CUTSCENE_DO") ? getenv("LUXORA_CUTSCENE_DO") : "");
            for (char *w = strtok(todo, ";"); w; w = strtok(NULL, ";")) {
                char *eq = strchr(w, '=');
                if (eq) *eq = 0;
                ed_cutscene_test(w, eq ? (float)atof(eq + 1) : 0);
            }
        }
    }
    if (auto_play && ED.has_project) ed_play();

    double last = lx_time();
    int frame = 0, build_exit = 0;
    float fps_acc = 0;
    int fps_frames = 0;
    /* An editor answers the hand: whatever is dragged (a state, a panel edge, a gizmo) should sit under the mouse.
     * The newest picture replaces a waiting one instead of queueing behind it, and the mouse is read only once the
     * last frame is done, so it is at most a frame behind rather than three. */
    lx_renderer_set_low_latency(true);
    while (!ED.quit) {
        lx_renderer_wait_last_frame();
        if (!lx_platform_pump()) {
            if (ED.mode == ED_MODE_EDITOR && ED.dirty && ED.play == ED_EDIT) {
                /* the window close button: save prompts would block automation; autosave a recovery copy */
                char path[LX_PATH_MAX];
                lx_path_join(path, sizeof path, ED.project.root, "Library/recovery.lxscene");
                lx_scene_save(ED.scene, path);
                LX_WARN("Unsaved scene written to %s", path);
            }
            break;
        }
        double now = lx_time();
        if ((smoke || stress_frames) && now - last > 0.5) LX_WARN("[smoke] slow frame: %.0f ms", (now - last) * 1000);
        ED.dt = (float)(now - last);
        if (ED.dt > 0.1f) ED.dt = 0.1f;
        last = now;
        ED.time += ED.dt;
        fps_acc += ED.dt;
        if (++fps_frames >= 20) { ED.fps = (float)fps_frames / fps_acc; fps_acc = 0; fps_frames = 0; }
        lx_input_update(ED.dt);
        if (lx_platform_take_close_request()) ed_request_quit();   /* window close button / Alt+F4 */
        if (ED.mode == ED_MODE_EDITOR) ed_update(ED.dt);
        if (lx_renderer_begin_frame()) {
            ED.in_frame = true;
            if (ED.mode == ED_MODE_EDITOR) ed_render();
            ed_particles_render();
            ed_shots_render();
            ed_previews_render();   /* asset thumbnails, after the real views */
            ed_chrome_frame_before_ui();
            ui_frame(ED.ui, ED.dt, lx_v4(0.1f, 0.1f, 0.11f, 1));
            if (smoke) { extern void ed_smoke_in_frame(void); ed_smoke_in_frame(); }
            if (stress_frames) { extern void ed_stress_in_frame(void); ed_stress_in_frame(); }   /* like a button clicked mid-frame */
            ed_chrome_frame_after_ui();
            if (shot && frame == shot_frames) lx_renderer_screenshot(shot);
            lx_renderer_end_frame();
            ED.in_frame = false;
            frame++;
            if (shot && frame > shot_frames && !smoke) ED.quit = true;
        } else {
            /* minimised or the swapchain is being rebuilt: UI events still ran, nothing is in flight */
            ED.in_frame = false;
            lx_sleep_ms(16);
        }
        ed_run_pending();
        if (build_game && ED.has_project) {
            extern int ed_last_build_result;
            static bool started;
            if (!started && frame > 2) { started = true; ed_build(lx_platform_current(), false); }
            if (started && ed_last_build_result) { ED.quit = true; build_exit = ed_last_build_result == 1 ? 0 : 4; }
        }
        if (stress_frames) {
            extern bool ed_stress_step(int frame, int frames);
            static int stress_frame;
            if (!ed_stress_step(stress_frame++, stress_frames)) ED.quit = true;
        }
        if (smoke) {
            extern bool ed_smoke_step(int frame);
            static int smoke_frame;
            if (!ed_smoke_step(smoke_frame++)) ED.quit = true;
        }
        /* the newest-picture-wins mode doesn't wait for the screen: keep an easy frame (a graph, a menu) from running
         * the GPU flat out at thousands of frames a second - 240 a second is past any screen */
        if (!smoke && !stress_frames && !shot) {
            double spent = lx_time() - now;
            if (spent < 1.0 / 240.0) lx_sleep_ms((int)((1.0 / 240.0 - spent) * 1000.0 + 0.5));
        }
    }
    lx_renderer_wait_idle();
    int errors = lx_renderer_validation_errors();
    if (ED.has_project) ed_close_project();
    ui_destroy(ED.ui);
    lx_audio_shutdown();
    lx_renderer_shutdown();
    lx_platform_shutdown();
    lx_jobs_shutdown();
    if (errors) fprintf(stderr, "Vulkan validation reported %d errors\n", errors);
    extern int ed_smoke_failures;
    if (ed_smoke_failures) fprintf(stderr, "%d smoke checks failed\n", ed_smoke_failures);
    extern int ed_stress_failures;
    if (ed_stress_failures) fprintf(stderr, "%d stress rules broken\n", ed_stress_failures);
    return errors ? 3 : ed_smoke_failures ? 5 : ed_stress_failures ? 6 : build_exit;
}
