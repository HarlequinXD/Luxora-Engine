/* The Cutscene workspace: the Cutscene tab, beside Scene, State Graph and Animator.
 *
 * Opening it rearranges the editor around the film: the picture in the middle, a carousel of shots under it, the
 * timeline along the bottom, and whatever is picked in the Inspector on the right. Leaving puts the panels back.
 * It has three modes over one timeline - Shots, Animate, Finish - and each shows only what that job needs.
 *
 * Nothing here changes the scene except the Cutscene component itself: the picture is made by posing the scene at
 * the playhead, drawing it, and putting every object back (lx_cutscene_preview_begin / _end). A cutscene is saved
 * and undone with its scene.
 *
 * The Inspector's fields edit copies (CS.shot, CS.clip...) which are written into the cutscene as they change: its
 * arrays move as shots are added, so no field may point into them. */
#include "editor.h"
#include <math.h>

enum { MODE_SHOTS, MODE_ANIMATE, MODE_FINISH };
enum { SEL_FILM, SEL_SHOT, SEL_TRACK, SEL_KEY, SEL_CLIP };
enum { DRAG_NONE, DRAG_SCRUB, DRAG_TRIM, DRAG_KEY, DRAG_CLIP, DRAG_CLIP_START, DRAG_CLIP_END,
       DRAG_CAM_KEY, DRAG_CAM_POINT, DRAG_CAM_SPEED, DRAG_CAM_IN, DRAG_CAM_OUT, DRAG_PAN, DRAG_TILE, DRAG_FLICK };

#define CUT_TAB 3
#define HEAD_W 176.0f
#define RULER_H 24.0f
#define FPS 30.0f

static struct {
    /* what is open: found again by name whenever the scene is replaced (undo, Stop) */
    LxEntity obj;
    char obj_name[LX_NAME_MAX];
    uint32_t gen;
    bool was_open, hid_hierarchy, hid_bottom;
    int mode, sel, track, item;    /* item: the shot, key or clip */
    float time;
    bool playing, loop, cinema, guides, focused;
    bool pose_b;                   /* editing where the shot ends */
    int screen;                    /* the screen the film is previewed on */
    /* views */
    UiNode *panel, *view, *carousel, *timeline, *lower, *empty, *body, *timecode, *play_btn, *name_btn, *add_btn, *key_btn, *auto_btn, *rec_btn;
    LxRenderTarget *rt;
    float fx, fy, fw, fh;          /* the picture, window pixels */
    LxCutsceneFrame frame;
    /* carousel */
    float car_pos;                 /* the shot in the middle (eased) */
    float car_drag0, car_to;
    int hover_shot, drop_at;
    float hover_u;
    double flicked;
    /* timeline */
    float pps, scroll;             /* pixels per second, seconds at the left edge */
    float vscroll, vmax;
    bool fitted;
    int drag, drag_track, drag_item;
    float drag_off, snap_line;
    LxVec2 press;
    bool moved;
    double last_click;
    /* preview */
    int nav;
    int axis, hover_axis;
    LxVec3 giz_pos, giz_start;
    LxQuat giz_rot;
    float giz_t0;
    /* the camera's keyframes */
    bool auto_key;                 /* moving the camera makes a keyframe */
    bool ghost;                    /* the keyframe before shows faintly over the picture */
    bool loose;                    /* the camera has been moved but not keyed: CS.work is on show */
    bool nav_keys;                 /* flying CS.work, not a pose of the shot */
    LxShotPose work;
    int cam_row, cam_item;         /* the picked keyframe of the picked shot; cam_item -1 = none */
    int row_open;                  /* the row whose curves are open, -1 = none */
    bool values;                   /* its X, Y and Z curves, rather than its speed */
    bool show_row;                 /* scroll to it */
    int only;                      /* one of those alone: 0..2, -1 = all */
    int drag_axis, drag_shot;
    float drag_time, lo, hi;
    bool rec;                      /* recording the camera as it is flown */
    int rec_shot, rec_n, rec_cap;
    float *rec_t;
    LxShotPose *rec_p;
    LxRenderTarget *ghost_rt;
    uint64_t ghost_sig;
    bool ghost_on;
    /* the Inspector's copies */
    LxShotPose now;                /* the camera at the playhead */
    LxShotKey cam_key;
    bool look_aim;
    char subject_slot[LX_REF_MAX], partner_slot[LX_REF_MAX];
    LxShot shot;
    LxCutKey key;
    LxCutClip clip;
    LxCutscene film;
    int shape;                     /* the bars drop-down */
    char look_slot[LX_REF_MAX];
    uint64_t insp_sig;
    /* thumbnails */
    uint64_t scene_sig;
    const char *seen_snapshot;
    int seen_undo;
    uint32_t seen_gen;
} CS = {.pps = 80, .snap_line = -1, .axis = -1, .hover_axis = -1, .hover_shot = -1, .drop_at = -1, .loop = false, .cam_item = -1, .row_open = -1, .only = -1, .ghost = true};

static const uint32_t KIND_COL[4] = {0x3aa99a, 0x8f74d8, 0x58a867, 0xc9973c};
static const UiIcon KIND_ICON[4] = {UI_ICON_MOVE, UI_ICON_ANIMATOR, UI_ICON_SOUND, UI_ICON_SUBTITLE};
static const char *KIND_NAME[4] = {"Move", "Animation", "Sound", "Subtitles"};
#define COL_SHOT UI_HEX(0x3f6fcf)
#define COL_BACK UI_HEX(0x141518)
#define COL_REC UI_HEX(0xe0433a)

static float K(float v) { return v * ui_scale(ED.ui); }
static bool tab_open(void) { return ED.view_tabs && ED.view_tabs->tab_index == CUT_TAB; }
static LxCutscene *film(void) { return ED.scene && CS.obj ? lx_get_cutscene(ED.scene, CS.obj) : NULL; }
static bool can_edit(void) { return ED.play == ED_EDIT; }

/* Cutscenes are undone with the scene, but a change to one doesn't touch its geometry or lights */
static void changed(void) {
    if (!can_edit()) return;
    ED.change_pending = true;
    ED.dirty = true;
}
static void changed_now(void) { changed(); ed_commit(); ED.inspector_dirty = true; }

static LxCutTrack *track_at(LxCutscene *c, int i) { return c && i >= 0 && i < c->track_count ? &c->tracks[i] : NULL; }
static LxShot *sel_shot(LxCutscene *c) { return c && CS.sel == SEL_SHOT && CS.item >= 0 && CS.item < c->shot_count ? &c->shots[CS.item] : NULL; }
static LxCutKey *sel_key(LxCutscene *c) {
    LxCutTrack *t = track_at(c, CS.track);
    return t && CS.sel == SEL_KEY && CS.item >= 0 && CS.item < t->key_count ? &t->keys[CS.item] : NULL;
}
static LxCutClip *sel_clip(LxCutscene *c) {
    LxCutTrack *t = track_at(c, CS.track);
    return t && CS.sel == SEL_CLIP && CS.item >= 0 && CS.item < t->clip_count ? &t->clips[CS.item] : NULL;
}

static void finish_recording(void);
static void stop_playing(void) {
    if (CS.rec) finish_recording();
    if (CS.playing) lx_audio_film_stop();
    CS.playing = false;
}
static void go_to(float t) {
    LxCutscene *c = film();
    if (!c) return;
    stop_playing();
    t = lx_clampf(t, 0, lx_cutscene_length(c));
    if (t != CS.time) CS.loose = false;   /* a camera that wasn't keyed goes back to its curve */
    CS.time = t;
}
static void pick(int sel, int track, int item) {
    if (CS.sel != sel || CS.track != track || CS.item != item) { ED.inspector_dirty = true; CS.pose_b = false; CS.loose = false; CS.cam_item = -1; }
    CS.sel = sel;
    CS.track = track;
    CS.item = item;
    if (ED.inspector_tabs) ED.inspector_tabs->tab_index = 0;
}
static void pick_shot(int i, bool jump) {
    LxCutscene *c = film();
    if (!c || i < 0 || i >= c->shot_count) return;
    pick(SEL_SHOT, -1, i);
    if (jump) go_to(lx_cutscene_shot_start(c, i) + 0.0005f);
}

static void toggle_play(void) {
    LxCutscene *c = film();
    if (!c) return;
    if (CS.playing) { stop_playing(); return; }
    if (lx_cutscene_length(c) <= 0) return;
    if (CS.time >= lx_cutscene_length(c) - 0.02f) CS.time = 0;
    CS.playing = true;
    CS.loose = false;
    lx_audio_preview_stop();
    lx_cutscene_sounds(c, CS.time, CS.time, true);
}

/* ======================================================================
 *  poses and the editor's camera
 * ====================================================================== */
static LxShotPose scene_view_pose(void) {
    LxQuat q = lx_quat_euler_deg_ccw(lx_v3(ED.cam_pitch, ED.cam_yaw, 0));
    LxShotPose p;
    p.position = ED.cam_pos;
    p.euler = lx_quat_to_euler_deg(lx_quat_look(lx_quat_rotate(q, lx_v3(0, 0, -1)), lx_v3(0, 1, 0)));
    p.lens_mm = 35;
    return p;
}
static LxShotPose frame_pose(void) {
    LxShotPose p = {CS.frame.position, lx_quat_to_euler_deg(CS.frame.rotation), CS.frame.lens_mm > 0 ? CS.frame.lens_mm : 35};
    return p;
}
static LxShotPose *edit_pose(LxShot *h) { return CS.pose_b && h->move == LX_SHOT_MOVE ? &h->b : &h->a; }

/* ======================================================================
 *  the camera's keyframes
 * ====================================================================== */
static int current_shot(LxCutscene *c) { return c->shot_count ? lx_cutscene_shot_at(c, CS.time) : -1; }
static float into_shot(LxCutscene *c, int i) { return lx_clampf(CS.time - lx_cutscene_shot_start(c, i), 0, c->shots[i].length); }
static LxVec3 pose_row(const LxShotPose *p, int row) { return row == 0 ? p->position : row == 1 ? p->euler : lx_v3(p->lens_mm, 0, 0); }
static bool aimed(const LxShot *h) { return h->look_at[0] && !h->look_free && lx_entity_find(ED.scene, h->look_at); }

static void touched(LxShot *h) {   /* edited by hand: the preset is only where it came from */
    if (h->setup.preset[0]) h->setup.changed = true;
    if (h->move == LX_SHOT_KEYS) h->a = lx_shot_pose(h, 0);
}
static int key_near(const LxShotRow *r, float t, float within) {
    for (int i = 0; i < r->count; i++) if (fabsf(r->keys[i].time - t) <= within) return i;
    return -1;
}
/* the moment of a keyframe under the playhead, or -1 */
static float keyed_moment(const LxShot *h, float t) {
    for (int r = 0; r < LX_SHOT_ROWS; r++) { int k = key_near(&h->rows[r], t, 0.5f / FPS); if (k >= 0) return h->rows[r].keys[k].time; }
    return -1;
}
/* keys the rows that a movement changed - and those with a key there already; `all`: every row */
static void key_pose(LxShot *h, float t, const LxShotPose *p, bool all) {
    float at = keyed_moment(h, t);
    if (at < 0) at = t;
    LxShotPose was = lx_shot_pose(h, at);
    static const float ENOUGH[LX_SHOT_ROWS] = {1e-3f, 0.02f, 0.05f};
    for (int r = 0; r < LX_SHOT_ROWS; r++) {
        if (r == LX_SHOT_ROW_ROTATION && aimed(h) && !all && fabsf(p->euler.z - was.euler.z) < 0.02f) continue;
        bool moved = lx_len3(lx_sub3(pose_row(p, r), pose_row(&was, r))) > ENOUGH[r];
        if ((all || moved || !h->rows[r].count) && lx_shot_set_key(h, r, at, pose_row(p, r)) < 0) ui_notify(ED.ui, "A shot can have %d keyframes: cut it in two to go on", LX_SHOT_MAX_KEYS);
    }
    touched(h);
}
/* K: a keyframe of the camera as it is now */
static void key_camera(void) {
    LxCutscene *c = film();
    int i = c ? current_shot(c) : -1;
    if (i < 0 || !can_edit() || CS.rec) return;
    if (CS.sel != SEL_SHOT || CS.item != i) { bool loose = CS.loose; pick(SEL_SHOT, -1, i); CS.loose = loose; }
    LxShot *h = &c->shots[i];
    lx_shot_to_keys(ED.scene, h);
    float t = into_shot(c, i);
    LxShotPose p = CS.loose ? CS.work : lx_shot_pose(h, t);
    key_pose(h, t, &p, true);
    CS.loose = false;
    CS.cam_item = key_near(&h->rows[CS.cam_row], t, 0.5f / FPS);
    changed_now();
}
static void auto_key(bool on) {
    CS.auto_key = on;
    if (on && CS.loose) key_camera();
}

/* flying the camera while the film plays. What the hand did is smoothed and turned into a few keyframes at the end */
static void start_recording(void) {
    LxCutscene *c = film();
    int i = c ? current_shot(c) : -1;
    if (i < 0 || !can_edit()) return;
    stop_playing();
    pick(SEL_SHOT, -1, i);
    LxShot *h = &c->shots[i];
    lx_shot_to_keys(ED.scene, h);
    if (h->length - into_shot(c, i) < 0.1f) CS.time = lx_cutscene_shot_start(c, i);
    CS.work = lx_shot_pose(h, into_shot(c, i));
    CS.loose = false;
    CS.rec = CS.playing = true;
    CS.rec_shot = i;
    CS.rec_n = 0;
    lx_audio_preview_stop();
    lx_cutscene_sounds(c, CS.time, CS.time, true);
}
static void record_sample(LxCutscene *c) {
    float t = into_shot(c, CS.rec_shot);
    if (CS.rec_n && t <= CS.rec_t[CS.rec_n - 1] + 1e-4f) { CS.rec_p[CS.rec_n - 1] = CS.work; return; }
    if (CS.rec_n == CS.rec_cap) {
        CS.rec_cap = CS.rec_cap ? CS.rec_cap * 2 : 512;
        CS.rec_t = lx_realloc(CS.rec_t, sizeof *CS.rec_t * (size_t)CS.rec_cap);
        CS.rec_p = lx_realloc(CS.rec_p, sizeof *CS.rec_p * (size_t)CS.rec_cap);
    }
    CS.rec_t[CS.rec_n] = t;
    CS.rec_p[CS.rec_n++] = CS.work;
}
static void finish_recording(void) {
    CS.rec = false;
    LxCutscene *c = film();
    int n = CS.rec_n;
    if (!c || n < 3 || CS.rec_shot >= c->shot_count) return;
    LxShotPose *p = lx_alloc(sizeof *p * (size_t)n);
    for (int i = 0; i < n; i++) {   /* a hand on a mouse jerks: each moment becomes the average of those around it */
        float reach = lx_minf(0.28f, lx_minf(CS.rec_t[i] - CS.rec_t[0], CS.rec_t[n - 1] - CS.rec_t[i])), all = 0;
        LxVec3 pos = lx_v3(0, 0, 0), rot = pos;
        float mm = 0;
        for (int step = -1; step <= 1; step += 2)
            for (int k = step < 0 ? i : i + 1; k >= 0 && k < n && fabsf(CS.rec_t[k] - CS.rec_t[i]) <= reach; k += step) {
                float w = reach > 0 ? 1.001f - fabsf(CS.rec_t[k] - CS.rec_t[i]) / reach : 1;
                pos = lx_madd3(pos, CS.rec_p[k].position, w);
                rot = lx_madd3(rot, CS.rec_p[k].euler, w);
                mm += CS.rec_p[k].lens_mm * w;
                all += w;
            }
        p[i].position = lx_scale3(pos, 1 / all);
        p[i].euler = lx_scale3(rot, 1 / all);
        p[i].lens_mm = mm / all;
    }
    LxShot *h = &c->shots[CS.rec_shot];
    lx_shot_fit(h, CS.rec_t, p, n, 0.035f, 0.5f);
    lx_free(p);
    touched(h);
    CS.cam_item = -1;
    changed_now();
    int most = 0;
    for (int r = 0; r < LX_SHOT_ROWS; r++) most = lx_maxi(most, h->rows[r].count);
    ui_notify(ED.ui, "Recorded: %d keyframes", most);
}

/* how the camera comes into a keyframe and leaves it */
enum { FEEL_SMOOTH, FEEL_START, FEEL_STOP, FEEL_REST, FEEL_EVEN, FEEL_SNAP, FEEL_OVER, FEEL_HOLD, FEELS };
static const char *FEEL[FEELS] = {"Smooth", "Slow Start", "Slow Stop", "Stop Here", "Constant", "Snap", "Overshoot", "Hold"};
static const char *FEEL_TIP[FEELS] = {"Glides through this keyframe", "Leaves here gently, gathering speed", "Arrives here gently, losing speed",
    "Comes to rest here, then sets off again", "The same speed all the way, here and back", "Rushes here, then settles", "Goes a little too far and comes back",
    "Stays here until the next keyframe, then jumps"};
static LxShotSide side_of(float chord) { LxShotSide q = {LX_SLOPE_CHORD, {chord, 0, 0}}; return q; }
static void give_feel(LxShotRow *r, int i, int feel) {
    if (i < 0 || i >= r->count) return;
    LxShotKey *k = &r->keys[i], *a = i > 0 ? k - 1 : NULL, *b = i + 1 < r->count ? k + 1 : NULL;
    LxShotSide smooth = {LX_SLOPE_SMOOTH, {0, 0, 0}};
    if (a && a->out.kind == LX_SLOPE_HOLD && feel != FEEL_HOLD && feel != FEEL_START) a->out = smooth;
    switch (feel) {
    case FEEL_START: k->out = side_of(0); break;
    case FEEL_STOP: k->in = side_of(0); break;
    case FEEL_REST: k->in = k->out = side_of(0); break;
    case FEEL_EVEN: k->in = k->out = side_of(1); if (a) a->out = side_of(1); if (b) b->in = side_of(1); break;
    case FEEL_SNAP: k->in = side_of(0); if (a) a->out = side_of(3); break;
    case FEEL_OVER: k->in = side_of(-1); if (a) a->out = side_of(2.5f); break;
    case FEEL_HOLD: k->out.kind = LX_SLOPE_HOLD; break;
    default: k->in = k->out = smooth; break;
    }
}
static LxShotKey *sel_cam_key(LxCutscene *c) {
    LxShot *h = sel_shot(c);
    return h && h->move == LX_SHOT_KEYS && CS.cam_item >= 0 && CS.cam_item < h->rows[CS.cam_row].count ? &h->rows[CS.cam_row].keys[CS.cam_item] : NULL;
}
/* keys of one moment go together: whatever is done to the picked one is done to the others, unless Ctrl is down */
static void feel_picked(int feel) {
    LxCutscene *c = film();
    LxShotKey *k = sel_cam_key(c);
    if (!k || !can_edit()) return;
    LxShot *h = sel_shot(c);
    float t = k->time;
    for (int r = 0; r < LX_SHOT_ROWS; r++) if (r == CS.cam_row || !lx_key_down(LX_KEY_CTRL)) give_feel(&h->rows[r], key_near(&h->rows[r], t, 0.006f), feel);
    touched(h);
    changed_now();
}
static bool delete_cam_key(bool only_this) {
    LxCutscene *c = film();
    LxShotKey *k = sel_cam_key(c);
    if (!k) return false;
    LxShot *h = sel_shot(c);
    float t = k->time;
    for (int r = 0; r < LX_SHOT_ROWS; r++) {
        if (only_this && r != CS.cam_row) continue;
        if (h->rows[r].count > 1) lx_shot_remove_key(h, r, key_near(&h->rows[r], t, 0.006f));
        else if (r == CS.cam_row && h->rows[r].count == 1 && key_near(&h->rows[r], t, 0.006f) == 0) ui_notify(ED.ui, "The last keyframe stays: it is where the camera is");
    }
    CS.cam_item = -1;
    touched(h);
    changed_now();
    return true;
}

/* ======================================================================
 *  commands
 * ====================================================================== */

/* a new shot starts from what is on screen: the picture at the playhead, or the Scene view for the first */
static void add_shot(int at, bool from_scene) {
    LxCutscene *c = film();
    if (!c || !can_edit()) return;
    LxShotPose p = from_scene || !c->shot_count ? scene_view_pose() : frame_pose();
    int i = lx_cutscene_add_shot(c, at, &p);
    changed_now();
    pick_shot(i, true);
}
static void shift_items(LxCutscene *c, float from, float by) {   /* what comes later keeps its place in the film */
    if (by == 0) return;
    for (int i = 0; i < c->track_count; i++) {
        LxCutTrack *t = &c->tracks[i];
        for (int k = 0; k < t->key_count; k++) if (t->keys[k].time >= from - 1e-4f) t->keys[k].time = lx_maxf(0, t->keys[k].time + by);
        for (int k = 0; k < t->clip_count; k++) if (t->clips[k].start >= from - 1e-4f) t->clips[k].start = lx_maxf(0, t->clips[k].start + by);
    }
}
static void set_length(LxCutscene *c, int i, float length) {
    if (i < 0 || i >= c->shot_count) return;
    length = lx_clampf(length, 0.1f, 3600);
    LxShot *h = &c->shots[i];
    if (h->setup.preset[0] && !h->setup.changed) lx_shot_stretch(h, length / h->length);   /* a preset fills its shot */
    float end = lx_cutscene_shot_start(c, i) + c->shots[i].length, by = length - c->shots[i].length;
    c->shots[i].length = length;
    shift_items(c, end, by);
}
static void delete_selected(void) {
    LxCutscene *c = film();
    if (!c || !can_edit()) return;
    LxCutTrack *t = track_at(c, CS.track);
    if (delete_cam_key(lx_key_down(LX_KEY_CTRL))) return;
    if (sel_shot(c)) {
        int i = CS.item;
        float start = lx_cutscene_shot_start(c, i), len = c->shots[i].length;
        shift_items(c, start + len, -len);
        lx_cutscene_remove_shot(c, i);
        if (c->shot_count) pick(SEL_SHOT, -1, i < c->shot_count ? i : c->shot_count - 1);
        else pick(SEL_FILM, -1, -1);
        CS.time = lx_minf(CS.time, lx_cutscene_length(c));
    } else if (sel_key(c)) { lx_cutscene_remove_key(t, CS.item); pick(SEL_TRACK, CS.track, -1); }
    else if (sel_clip(c)) { lx_cutscene_remove_clip(t, CS.item); pick(SEL_TRACK, CS.track, -1); }
    else if (CS.sel == SEL_TRACK && t) { lx_cutscene_remove_track(c, CS.track); pick(SEL_FILM, -1, -1); }
    else return;
    changed_now();
}
static void duplicate_selected(void) {
    LxCutscene *c = film();
    if (!c || !can_edit()) return;
    LxShot *h = sel_shot(c);
    LxCutTrack *t = track_at(c, CS.track);
    if (h) {
        LxShot copy = *h;
        int i = lx_cutscene_add_shot(c, CS.item + 1, &copy.a);
        char name[LX_NAME_MAX];
        lx_strcpy(name, sizeof name, c->shots[i].name);
        copy.cut = LX_CUT_HARD;
        c->shots[i] = copy;
        lx_strcpy(c->shots[i].name, sizeof name, name);
        changed_now();
        pick_shot(i, true);
    } else if (sel_clip(c)) {
        LxCutClip q = *sel_clip(c);
        q.start += q.length;
        pick(SEL_CLIP, CS.track, lx_cutscene_add_clip(t, &q));
        changed_now();
    } else if (sel_key(c)) {
        LxCutKey q = *sel_key(c);
        q.time = CS.time;
        pick(SEL_KEY, CS.track, lx_cutscene_set_key(t, &q));
        changed_now();
    }
}
static void move_shot(int from, int to) {
    LxCutscene *c = film();
    if (!c || !can_edit() || to < 0 || to >= c->shot_count) return;
    lx_cutscene_move_shot(c, from, to);
    changed_now();
    pick_shot(to, true);
}

/* tracks name their object: make sure the name means one thing */
static void unique_name(LxEntity e) {
    char base[LX_NAME_MAX], name[LX_NAME_MAX];
    lx_strcpy(base, sizeof base, lx_entity_name(ED.scene, e));
    lx_strcpy(name, sizeof name, base);
    for (int n = 2; lx_entity_find(ED.scene, name) != e && n < 1000; n++) {
        base[LX_NAME_MAX - 8] = 0;
        snprintf(name, sizeof name, "%s %d", base, n);
        if (!lx_entity_find(ED.scene, name)) {
            lx_entity_set_name(ED.scene, e, name);
            ED.hierarchy_hash = 0;
            ui_notify(ED.ui, "Renamed to %s, so the film knows which one it is", name);
        }
    }
}
static LxEntity object_from_value(const char *v) {
    if (!strncmp(v, "name:", 5)) return lx_entity_find(ED.scene, v + 5);
    unsigned id = 0;
    if (sscanf(v, "%u", &id) == 1 && lx_entity_valid(ED.scene, id)) return id;   /* dropped from the Hierarchy */
    return 0;
}
static void key_track(int ti) {
    LxCutscene *c = film();
    LxCutTrack *t = track_at(c, ti);
    if (!t || t->kind != LX_TRACK_MOVE) return;
    LxEntity e = lx_cutscene_track_object(ED.scene, t);
    if (!e) { ui_notify(ED.ui, "%s isn't in this scene", t->object); return; }
    LxCutPreview *p = lx_cutscene_preview_begin(ED.scene, c, CS.time);   /* where the film has it now */
    LxCutKey k;
    memset(&k, 0, sizeof k);
    k.time = CS.time;
    k.ease = LX_EASE_IN_OUT;
    k.position = lx_entity_position(ED.scene, e);
    k.euler = lx_entity_euler(ED.scene, e);
    k.scale = lx_entity_scale(ED.scene, e);
    lx_cutscene_preview_end(ED.scene, p);
    int i = lx_cutscene_set_key(t, &k);
    pick(SEL_KEY, ti, i);
    changed_now();
}
static void picked_object(void *user, const char *value) {
    LxCutscene *c = film();
    LxEntity e = object_from_value(value);
    int kind = (int)(intptr_t)user;
    if (!c || !e) return;
    if (e == CS.obj || lx_entity_parent(ED.scene, e) == CS.obj) { ui_notify(ED.ui, "That is the cutscene itself - its camera moves with the shots"); return; }
    if (kind == LX_TRACK_ANIMATION && !lx_find_animator(ED.scene, e)) { ui_notify(ED.ui, "%s has no Animator: pick a character", lx_entity_name(ED.scene, e)); return; }
    unique_name(e);
    int i = lx_cutscene_add_track(c, (LxCutTrackKind)kind, lx_entity_name(ED.scene, e));
    pick(SEL_TRACK, i, -1);
    if (kind == LX_TRACK_MOVE) key_track(i);   /* where it is now is where it starts */
    changed_now();
}
static void picked_clip(void *user, const char *value) {
    LxCutscene *c = film();
    int ti = (int)(intptr_t)user;
    LxCutTrack *t = track_at(c, ti);
    if (!t || !value[0]) return;
    LxCutClip q;
    memset(&q, 0, sizeof q);
    q.start = CS.time;
    q.length = 2;
    q.volume = q.speed = 1;
    q.fade = t->kind == LX_TRACK_ANIMATION ? 0.2f : 0;
    lx_strcpy(q.text, sizeof q.text, value);
    if (t->kind == LX_TRACK_SOUND) {
        LxSound *s = lx_asset_sound(value);
        if (s && s->sample_rate > 0) q.length = lx_maxf(0.1f, (float)s->frame_count / (float)s->sample_rate);
    } else if (t->kind == LX_TRACK_ANIMATION) {
        LxModel *m = lx_asset_model(value);
        const char *name = strchr(value, '#');
        for (int i = 0; m && name && i < lx_model_clip_count(m); i++)
            if (!strcmp(lx_model_clip_name(m, i), name + 1)) q.length = lx_maxf(0.1f, lx_model_clip_length(m, i));
    }
    pick(SEL_CLIP, ti, lx_cutscene_add_clip(t, &q));
    changed_now();
}
/* what a click on empty track, or a track's +, does */
static void add_item(int ti, float at) {
    LxCutscene *c = film();
    LxCutTrack *t = track_at(c, ti);
    if (!t || !can_edit()) return;
    go_to(at);
    if (t->kind == LX_TRACK_MOVE) key_track(ti);
    else if (t->kind == LX_TRACK_SUBTITLE) {
        LxCutClip q = {CS.time, 2.5f, 1, 1, 0, "New line"};
        pick(SEL_CLIP, ti, lx_cutscene_add_clip(t, &q));
        changed_now();
    } else {
        char model[LX_REF_MAX] = "";
        LxEntity e = t->kind == LX_TRACK_ANIMATION ? lx_cutscene_track_object(ED.scene, t) : 0, a = e ? lx_find_animator(ED.scene, e) : 0;
        if (a) lx_strcpy(model, sizeof model, lx_get_animator(ED.scene, a)->model);
        ed_picker_open(t->kind == LX_TRACK_SOUND ? "sound" : "animation", "", model, NULL, picked_clip, (void *)(intptr_t)ti);
    }
}
static void add_track(int kind) {
    LxCutscene *c = film();
    if (!c || !can_edit()) return;
    if (kind == LX_TRACK_MOVE || kind == LX_TRACK_ANIMATION) {
        ed_picker_open("object", "", NULL, NULL, picked_object, (void *)(intptr_t)kind);
        return;
    }
    int i = lx_cutscene_add_track(c, (LxCutTrackKind)kind, "");
    pick(SEL_TRACK, i, -1);
    changed_now();
    add_item(i, CS.time);
}

/* ---- the shot library ---- */
static void film_preset(LxCutscene *c, int i, int preset) {   /* arranges the shot round whoever its setup names, where the film has them as it begins */
    LxShot *h = &c->shots[i];
    LxShotPose from = frame_pose();
    LxCutPreview *p = lx_cutscene_preview_begin(ED.scene, c, lx_cutscene_shot_start(c, i));
    lx_shot_place(ED.scene, h, &from);
    lx_shot_use_preset(ED.scene, h, preset, c->film_aspect);
    lx_cutscene_preview_end(ED.scene, p);
    CS.loose = false;
    CS.cam_item = -1;
}
static void name_after(LxCutscene *c, LxShot *h, const char *was, const char *name) {   /* unless it has a name of its own */
    if (strncmp(h->name, "Shot ", 5) && !(was[0] && !strncmp(h->name, was, strlen(was)))) return;
    char to[LX_NAME_MAX];
    lx_strcpy(to, sizeof to, name);
    for (int n = 2; n < 1000; n++) {
        bool used = false;
        for (int i = 0; i < c->shot_count; i++) used |= &c->shots[i] != h && !strcmp(c->shots[i].name, to);
        if (!used) break;
        snprintf(to, sizeof to, "%.48s %d", name, n);
    }
    lx_strcpy(h->name, sizeof h->name, to);
}
static void chose_preset(int preset, bool its_length) {
    LxCutscene *c = film();
    LxShot *h = sel_shot(c);
    if (!h || !can_edit()) return;
    char was[LX_NAME_MAX];
    lx_strcpy(was, sizeof was, h->setup.preset);
    if (!h->setup.placed && h->look_at[0]) lx_strcpy(h->setup.subject, sizeof h->setup.subject, h->look_at);   /* it was about something already */
    film_preset(c, CS.item, preset);
    if (its_length) set_length(c, CS.item, lx_shot_preset_seconds(preset));
    name_after(c, h, was, lx_shot_preset_name(preset));
    CS.time = lx_cutscene_shot_start(c, CS.item) + 0.0005f;
    changed_now();
}
static int g_add_at;
static void chose_for_new(int preset, bool its_length) {
    add_shot(g_add_at, !film() || !film()->shot_count);
    LX_UNUSED(its_length);
    chose_preset(preset, true);
}
static void b_library(UiNode *n) {
    LX_UNUSED(n);
    LxShot *h = sel_shot(film());
    if (h && can_edit()) ed_shots_pick(h->setup.preset, chose_preset);
}
static void m_library(UiNode *n) { ui_close_popups(ED.ui); b_library(NULL); LX_UNUSED(n); }
static void m_library_new(UiNode *n) {
    LX_UNUSED(n);
    ui_close_popups(ED.ui);
    LxCutscene *c = film();
    if (!c || !can_edit()) return;
    g_add_at = current_shot(c) + 1;
    ed_shots_pick("", chose_for_new);
}

/* ======================================================================
 *  creating and opening
 * ====================================================================== */
LxEntity ed_cutscene_create(void) {
    if (!ED.scene || !can_edit()) return 0;
    char name[LX_NAME_MAX] = "Cutscene";
    for (int n = 2; lx_entity_find(ED.scene, name); n++) snprintf(name, sizeof name, "Cutscene %d", n);
    LxEntity e = lx_spawn_cutscene(ED.scene, name, lx_v3(0, 0, 0));
    LxEntity cam = lx_cutscene_camera(ED.scene, e);
    LxShotPose p = scene_view_pose();
    lx_entity_set_world_pose(ED.scene, cam, p.position, lx_quat_euler_deg(p.euler));
    return e;
}
static void open_object(LxEntity e) {
    if (CS.obj == e) return;
    stop_playing();
    CS.obj = e;
    lx_strcpy(CS.obj_name, sizeof CS.obj_name, e ? lx_entity_name(ED.scene, e) : "");
    CS.time = 0;
    CS.car_pos = 0;
    CS.fitted = false;
    CS.scroll = 0;
    LxCutscene *c = film();
    pick(c && c->shot_count ? SEL_SHOT : SEL_FILM, -1, c && c->shot_count ? 0 : -1);
}
void ed_cutscene_open(LxEntity e) {
    if (e) open_object(e);
    if (ED.view_tabs) ED.view_tabs->tab_index = CUT_TAB;
}
/* the empty workspace's button: a rig, with a first shot of what the Scene view is looking at */
static void make_first(UiNode *n) {
    LX_UNUSED(n);
    LxEntity e = ed_cutscene_create();
    if (!e) return;
    open_object(e);
    add_shot(-1, true);
    ED.hierarchy_hash = 0;
}

static void m_open(UiNode *n) { open_object((LxEntity)n->tag); }
static void name_menu(UiNode *n) {
    UiNode *p = ui_popup(ED.ui, n->x, n->y + n->ch + 2, 230);
    for (int i = 0; ED.scene && i < lx_scene_entity_count(ED.scene); i++) {
        LxEntity e = lx_scene_entity_at(ED.scene, i);
        if (!lx_get_cutscene(ED.scene, e)) continue;
        UiNode *it = ui_menu_item(ED.ui, p, lx_entity_name(ED.scene, e), e == CS.obj ? "open" : NULL, m_open);
        it->icon = UI_ICON_FILM;
        it->icon_color = ed_color_for_icon(UI_ICON_FILM);
        it->tag = (intptr_t)e;
    }
    ui_menu_separator(ED.ui, p);
    UiNode *it = ui_menu_item(ED.ui, p, "New Cutscene", NULL, make_first);
    it->icon = UI_ICON_PLUS;
}

/* ======================================================================
 *  thumbnails: small saved pictures of each shot. Drawn one at a time, and only again when what is in them changes
 * ====================================================================== */
#define THUMBS 72
#define THUMB_W 256
#define THUMB_H 144
#define THUMB_FRAMES 5
typedef struct Thumb { uint64_t key; int shot, frame; char name[LX_NAME_MAX]; LxRenderTarget *rt; bool done; uint64_t used; } Thumb;
static Thumb g_thumb[THUMBS];
static uint64_t g_thumb_clock;

static uint64_t fnv(uint64_t h, const void *p, size_t n) {
    const uint8_t *b = p;
    for (size_t i = 0; i < n; i++) h = (h ^ b[i]) * 1099511628211ull;
    return h;
}
/* the scene without its cutscenes: editing the film doesn't make every picture stale */
static void watch_scene(void) {
    if (CS.seen_snapshot == ED.snapshot && CS.seen_undo == ED.undo_count && CS.seen_gen == ED.scene_gen) return;
    CS.seen_snapshot = ED.snapshot;
    CS.seen_undo = ED.undo_count;
    CS.seen_gen = ED.scene_gen;
    uint64_t h = 1469598103934665603ull;
    for (const char *p = ED.snapshot; p && *p;) {
        const char *e = strchr(p, '\n');
        size_t n = e ? (size_t)(e - p) + 1 : strlen(p);
        if (strncmp(p, "cut.", 4)) h = fnv(h, p, n);
        p += n;
    }
    CS.scene_sig = h;
}
static uint64_t shot_key(LxCutscene *c, int i, int frame) {
    const LxShot *h = &c->shots[i];
    uint64_t k = fnv(CS.scene_sig, &frame, sizeof frame);
    k = fnv(k, &h->length, sizeof h->length);
    k = fnv(k, &h->move, sizeof h->move);
    k = fnv(k, &h->ease, sizeof h->ease);
    k = fnv(k, &h->a, sizeof h->a);
    k = fnv(k, &h->b, sizeof h->b);
    k = fnv(k, &h->orbit, sizeof h->orbit);
    k = fnv(k, h->look_at, strlen(h->look_at));
    k = fnv(k, &h->look_offset, sizeof h->look_offset);
    k = fnv(k, &h->follow, sizeof h->follow);
    k = fnv(k, &h->look_free, sizeof h->look_free);
    for (int r = 0; h->move == LX_SHOT_KEYS && r < LX_SHOT_ROWS; r++) k = fnv(k, h->rows[r].keys, sizeof h->rows[r].keys[0] * (size_t)h->rows[r].count);
    bool acts = false;   /* objects that move: when the shot happens matters, and what they do */
    for (int t = 0; t < c->track_count; t++) {
        const LxCutTrack *q = &c->tracks[t];
        if (q->muted || (q->kind != LX_TRACK_MOVE && q->kind != LX_TRACK_ANIMATION)) continue;
        if (q->key_count) k = fnv(k, q->keys, sizeof *q->keys * (size_t)q->key_count);
        for (int j = 0; j < q->clip_count; j++) k = fnv(fnv(k, &q->clips[j].start, sizeof(float) * 5), q->clips[j].text, strlen(q->clips[j].text));
        acts = true;
    }
    float start = lx_cutscene_shot_start(c, i);
    if (acts) k = fnv(k, &start, sizeof start);
    return k ? k : 1;
}
static uint32_t thumb_get(LxCutscene *c, int i, int frame) {
    uint64_t key = shot_key(c, i, frame);
    Thumb *old = NULL, *lru = &g_thumb[0];
    for (int k = 0; k < THUMBS; k++) {
        Thumb *t = &g_thumb[k];
        if (t->key == key) {
            t->used = ++g_thumb_clock;
            t->shot = i;
            if (t->done) return lx_render_target_texture(t->rt);
            old = NULL;
            goto stale;
        }
        if (t->used < lru->used) lru = t;
    }
    lru->key = key;
    lru->shot = i;
    lru->frame = frame;
    lru->done = false;
    lru->used = ++g_thumb_clock;
    lx_strcpy(lru->name, sizeof lru->name, c->shots[i].name);
stale:   /* until it is drawn: the picture this shot had before */
    for (int k = 0; k < THUMBS; k++) {
        Thumb *t = &g_thumb[k];
        if (t->done && t->rt && !strcmp(t->name, c->shots[i].name) && (!old || (t->frame == frame) > (old->frame == frame) || (t->frame == old->frame && t->used > old->used))) old = t;
    }
    return old ? lx_render_target_texture(old->rt) : 0;
}

static void film_view(LxCutscene *c, const LxCutsceneFrame *f, int w, int h, LxRenderView *rv) {
    memset(rv, 0, sizeof *rv);
    LxVec3 fwd = lx_quat_rotate(f->rotation, lx_v3(0, 0, 1)), up = lx_quat_rotate(f->rotation, lx_v3(0, 1, 0));
    LxEntity cam = lx_cutscene_camera(ED.scene, CS.obj);
    if (!cam) cam = lx_scene_main_camera(ED.scene);
    const LxCamera *k = cam ? lx_get_camera(ED.scene, cam) : NULL;
    rv->near_clip = k ? k->near_clip : 0.05f;
    rv->far_clip = k ? k->far_clip : 1000.0f;
    rv->clear_color = k ? k->clear_color : lx_v4(0.1f, 0.1f, 0.12f, 1);
    rv->eye = f->position;
    rv->view = lx_mat4_look_at(f->position, lx_add3(f->position, fwd), up);
    rv->proj = lx_mat4_perspective(f->fov_deg * LX_DEG2RAD, h > 0 ? (float)w / (float)h : 1, rv->near_clip, rv->far_clip);
    rv->width = w;
    rv->height = h;
    LX_UNUSED(c);
}

/* draws the one asked for last that has no picture yet; false = nothing to do */
static bool draw_thumb(LxCutscene *c) {
    if (CS.playing || lx_mouse_down(LX_MOUSE_LEFT) || lx_mouse_down(LX_MOUSE_RIGHT) || !lx_renderer_can_draw_view()) return false;
    Thumb *t = NULL;
    for (int k = 0; k < THUMBS; k++) if (g_thumb[k].key && !g_thumb[k].done && (!t || g_thumb[k].used > t->used)) t = &g_thumb[k];
    if (!t) return false;
    if (t->shot < 0 || t->shot >= c->shot_count || shot_key(c, t->shot, t->frame) != t->key) { t->key = 0; t->used = 0; return false; }
    if (!t->rt) t->rt = lx_render_target_create(THUMB_W, THUMB_H);
    float at = lx_cutscene_shot_start(c, t->shot) + c->shots[t->shot].length * ((float)t->frame + 0.5f) / THUMB_FRAMES;
    LxCutPreview *p = lx_cutscene_preview_begin(ED.scene, c, at);
    LxCutsceneFrame f;
    lx_cutscene_evaluate(ED.scene, c, at, &f);
    LxRenderView rv;
    film_view(c, &f, THUMB_W, THUMB_H, &rv);
    lx_render_scene(ED.scene, &rv, t->rt);
    lx_cutscene_preview_end(ED.scene, p);
    t->done = true;
    return true;
}

/* ======================================================================
 *  the picture
 * ====================================================================== */
static const char *SCREENS[] = {"TV and monitor  16:9", "Phone  19.5:9", "Ultrawide  21:9", "Tablet  4:3"};
static const float SCREEN_ASPECT[] = {16.0f / 9, 19.5f / 9, 21.0f / 9, 4.0f / 3};

/* Stopped at the very start or end of a shot, or flying its camera, you are framing it: it is shown as itself, not
 * faded to black or half way from the shot before. Playing and scrubbing show the film as it is. */
static void evaluate_shown(LxCutscene *c) {
    int i = CS.time >= 0 && c->shot_count ? lx_cutscene_shot_at(c, CS.time) : -1;
    float into = i >= 0 ? CS.time - lx_cutscene_shot_start(c, i) : 0;
    static LxShot kept;
    bool by_hand = i >= 0 && (CS.loose || CS.rec);
    if (by_hand) {   /* where the hand has the camera, not where its keyframes do */
        kept = c->shots[i];
        c->shots[i].move = LX_SHOT_STILL;
        c->shots[i].a = CS.work;
    }
    bool framing = i >= 0 && !CS.playing && CS.drag != DRAG_SCRUB && (CS.nav || CS.loose || into < 0.002f || c->shots[i].length - into < 0.002f);
    if (!framing) { lx_cutscene_evaluate(ED.scene, c, CS.time, &CS.frame); if (by_hand) c->shots[i] = kept; return; }
    LxShotCut in = c->shots[i].cut, out = c->out, next = i + 1 < c->shot_count ? c->shots[i + 1].cut : LX_CUT_HARD;
    c->shots[i].cut = c->out = LX_CUT_HARD;
    if (i + 1 < c->shot_count) c->shots[i + 1].cut = LX_CUT_HARD;
    lx_cutscene_evaluate(ED.scene, c, CS.time, &CS.frame);
    c->shots[i].cut = in;
    c->out = out;
    if (i + 1 < c->shot_count) c->shots[i + 1].cut = next;
    if (by_hand) c->shots[i] = kept;
}

/* the picture at the keyframe before the playhead, to line the next one up with. True: it was drawn in this frame */
static bool draw_ghost(LxCutscene *c) {
    CS.ghost_on = false;
    int i = current_shot(c);
    if (!CS.ghost || CS.playing || i < 0 || CS.cinema || CS.mode != MODE_SHOTS || !(CS.auto_key || CS.nav_keys || CS.loose)) return false;
    LxShot *h = &c->shots[i];
    if (h->move != LX_SHOT_KEYS) return false;
    float t = into_shot(c, i), before = -1;
    for (int r = 0; r < LX_SHOT_ROWS; r++) for (int k = 0; k < h->rows[r].count; k++) if (h->rows[r].keys[k].time < t - 0.5f / FPS) before = lx_maxf(before, h->rows[r].keys[k].time);
    if (before < 0) return false;
    CS.ghost_on = CS.ghost_rt != NULL;
    LxShotPose p = lx_shot_pose(h, before);
    uint64_t sig = fnv(fnv(fnv(CS.scene_sig, &p, sizeof p), &before, sizeof before), &CS.fw, sizeof CS.fw) ^ (uint64_t)i;
    if (sig == CS.ghost_sig || !lx_renderer_can_draw_view()) return false;
    CS.ghost_sig = sig;
    int w = lx_maxi((int)CS.fw / 2, 16), hh = lx_maxi((int)CS.fh / 2, 9);
    if (!CS.ghost_rt) CS.ghost_rt = lx_render_target_create(w, hh);
    else lx_render_target_resize(CS.ghost_rt, w, hh);
    float at = lx_cutscene_shot_start(c, i) + before;
    LxCutPreview *v = lx_cutscene_preview_begin(ED.scene, c, at);
    LxCutsceneFrame f;
    lx_cutscene_evaluate(ED.scene, c, at, &f);
    LxRenderView rv;
    film_view(c, &f, w, hh, &rv);
    lx_render_scene(ED.scene, &rv, CS.ghost_rt);
    lx_cutscene_preview_end(ED.scene, v);
    CS.ghost_on = true;
    return true;
}

void ed_cutscene_render(void) {
    LxCutscene *c = film();
    if (!c || !CS.view || !can_edit()) return;
    /* the largest picture of the chosen screen's shape that fits */
    float pad = CS.cinema ? 0 : K(14), w = CS.view->cw - pad * 2, h = CS.view->ch - pad * 2, a = SCREEN_ASPECT[CS.screen];
    if (w < 40 || h < 40) return;
    if (w / h > a) w = h * a;
    else h = w / a;
    CS.fw = floorf(w);
    CS.fh = floorf(h);
    CS.fx = floorf(CS.view->x + (CS.view->cw - CS.fw) * 0.5f);
    CS.fy = floorf(CS.view->y + (CS.view->ch - CS.fh) * 0.5f);
    watch_scene();
    bool acting = false;
    for (int i = 0; i < c->track_count; i++) acting |= c->tracks[i].kind == LX_TRACK_ANIMATION;
    /* a frame has room for one pose of a character: while its thumbnail is drawn the picture keeps the last one */
    if ((draw_ghost(c) || draw_thumb(c)) && acting && CS.rt) return;
    if (!CS.rt) CS.rt = lx_render_target_create((int)CS.fw, (int)CS.fh);
    else lx_render_target_resize(CS.rt, (int)CS.fw, (int)CS.fh);
    LxCutPreview *p = lx_cutscene_preview_begin(ED.scene, c, CS.time);
    evaluate_shown(c);
    LxRenderView rv;
    if (CS.frame.shot < 0) {   /* no shots: the game's camera, or the Scene view's */
        LxEntity g = lx_scene_main_camera(ED.scene);
        LxShotPose v = scene_view_pose();
        if (g) { v.position = lx_entity_world_position(ED.scene, g); v.euler = lx_quat_to_euler_deg(lx_entity_world_rotation(ED.scene, g)); }
        CS.frame.position = v.position;
        CS.frame.rotation = lx_quat_euler_deg(v.euler);
        CS.frame.lens_mm = 0;
        CS.frame.fov_deg = 50;
    }
    film_view(c, &CS.frame, (int)CS.fw, (int)CS.fh, &rv);
    lx_render_scene(ED.scene, &rv, CS.rt);
    lx_cutscene_preview_end(ED.scene, p);
}

/* the gizmo for the picked Move track: the object as the film has it at the playhead */
static LxEntity gizmo_object(LxCutscene *c) {
    LxCutTrack *t = track_at(c, CS.track);
    if (CS.mode != MODE_ANIMATE || CS.playing || !t || t->kind != LX_TRACK_MOVE || t->muted || (CS.sel != SEL_TRACK && CS.sel != SEL_KEY)) return 0;
    return lx_cutscene_track_object(ED.scene, t);
}
static void gizmo_edit(LxCutscene *c, LxEntity e, LxVec3 world_pos, LxQuat world_rot) {
    LxCutTrack *t = track_at(c, CS.track);
    LxEntity parent = lx_entity_parent(ED.scene, e);
    LxCutPreview *p = lx_cutscene_preview_begin(ED.scene, c, CS.time);
    LxMat4 pw = parent ? lx_entity_world_matrix(ED.scene, parent) : lx_mat4_identity();
    LxQuat pq = parent ? lx_entity_world_rotation(ED.scene, parent) : lx_quat_identity();
    LxCutKey k = {CS.time, LX_EASE_IN_OUT, lx_mat4_point(lx_mat4_inverse(pw), world_pos),
                  lx_quat_to_euler_deg(lx_quat_norm(lx_quat_mul(lx_quat_conj(pq), world_rot))), lx_entity_scale(ED.scene, e)};
    lx_cutscene_preview_end(ED.scene, p);
    for (int i = 0; i < t->key_count; i++) if (fabsf(t->keys[i].time - CS.time) < 0.02f) { k.time = t->keys[i].time; k.ease = t->keys[i].ease; }
    int i = lx_cutscene_set_key(t, &k);
    CS.sel = SEL_KEY;
    CS.item = i;
    changed();
}

/* the camera of a keyframed shot was moved by hand: a keyframe if Auto Key is on or one is being edited, else it waits for K */
static void moved_camera(LxCutscene *c, int i) {
    LxShot *h = &c->shots[i];
    float t = into_shot(c, i), on = keyed_moment(h, t);
    if (!CS.auto_key && on < 0) { CS.loose = true; return; }
    key_pose(h, t, &CS.work, false);
    CS.loose = false;
    changed();
}

static void view_frame(UiNode *n) {
    LxCutscene *c = film();
    if (!c || !tab_open() || !can_edit() || !ED.scene) return;
    UiCtx *ui = ED.ui;
    bool blocked = ui_has_modal(ui) || ui_popup_open(ui);
    LxVec2 m = lx_mouse_pos(), md = lx_mouse_delta();
    bool over = m.x >= CS.fx && m.y >= CS.fy && m.x < CS.fx + CS.fw && m.y < CS.fy + CS.fh;
    bool hot = !blocked && over && (ui_is_hot(ui, n) || ui_active(ui) == n);
    if (lx_mouse_pressed(LX_MOUSE_LEFT) || lx_mouse_pressed(LX_MOUSE_RIGHT)) { if (hot) CS.focused = true; }

    /* the object's gizmo */
    LxEntity e = gizmo_object(c);
    if (e && CS.fw > 0) {
        LxRenderView rv;
        film_view(c, &CS.frame, (int)CS.fw, (int)CS.fh, &rv);
        ed_viewport_borrow(CS.fx, CS.fy, CS.fw, CS.fh, rv.view, rv.proj, rv.eye);
        if (CS.axis < 0) {
            LxCutPreview *p = lx_cutscene_preview_begin(ED.scene, c, CS.time);
            CS.giz_pos = lx_entity_world_position(ED.scene, e);
            CS.giz_rot = lx_entity_world_rotation(ED.scene, e);
            lx_cutscene_preview_end(ED.scene, p);
        }
        static const LxVec3 axes[3] = {{1, 0, 0}, {0, 1, 0}, {0, 0, 1}};
        bool turn = ED.gizmo == ED_GIZMO_ROTATE;
        if (CS.axis >= 0) {
            if (!lx_mouse_down(LX_MOUSE_LEFT)) { CS.axis = -1; changed_now(); }
            else {
                LxRay r = ed_mouse_ray();
                LxVec3 pos = CS.giz_start, hit;
                LxQuat rot = CS.giz_rot;
                if (turn && CS.axis < 3) {
                    LxVec3 ax = axes[CS.axis], u = lx_norm3(lx_cross3(ax, fabsf(ax.y) < 0.9f ? lx_v3(0, 1, 0) : lx_v3(1, 0, 0))), v = lx_cross3(ax, u);
                    if (ed_ray_plane(r, pos, ax, &hit)) {
                        float now = atan2f(lx_dot3(lx_sub3(hit, pos), v), lx_dot3(lx_sub3(hit, pos), u)), deg = (now - CS.giz_t0) * LX_RAD2DEG;
                        if (ed_snapping() && ED.snap_rotate > 0) deg = roundf(deg / ED.snap_rotate) * ED.snap_rotate;
                        rot = lx_quat_norm(lx_quat_mul(lx_quat_axis_angle(ax, deg * LX_DEG2RAD), CS.giz_rot));
                    }
                } else if (CS.axis < 3) {
                    pos = lx_madd3(pos, axes[CS.axis], ed_axis_param(CS.giz_start, axes[CS.axis], r) - CS.giz_t0);
                    if (ed_snapping()) {
                        if (CS.axis == 0) pos.x = ed_snap_grid(pos.x);
                        else if (CS.axis == 1) pos.y = ed_snap_grid(pos.y);
                        else pos.z = ed_snap_grid(pos.z);
                    }
                } else if (ed_ray_plane(r, pos, lx_quat_rotate(CS.frame.rotation, lx_v3(0, 0, 1)), &hit)) pos = ed_snapping() ? ed_snap_grid3(hit) : hit;
                if (fabsf(m.x - CS.press.x) + fabsf(m.y - CS.press.y) > K(3)) CS.moved = true;
                if (CS.moved) { gizmo_edit(c, e, pos, rot); if (!turn) CS.giz_pos = pos; }
            }
            return;
        }
        CS.hover_axis = hot && CS.nav == 0 ? ed_gizmo_pick(CS.giz_pos, axes) : -1;
        if (CS.hover_axis >= 0 && lx_mouse_pressed(LX_MOUSE_LEFT) && ED.gizmo != ED_GIZMO_SCALE && ED.gizmo != ED_GIZMO_SELECT) {
            LxRay r = ed_mouse_ray();
            LxVec3 hit;
            CS.axis = CS.hover_axis;
            CS.press = m;
            CS.moved = false;
            CS.giz_start = CS.giz_pos;
            if (turn && CS.axis < 3) {
                LxVec3 ax = axes[CS.axis], u = lx_norm3(lx_cross3(ax, fabsf(ax.y) < 0.9f ? lx_v3(0, 1, 0) : lx_v3(1, 0, 0))), v = lx_cross3(ax, u);
                CS.giz_t0 = ed_ray_plane(r, CS.giz_start, ax, &hit) ? atan2f(lx_dot3(lx_sub3(hit, CS.giz_start), v), lx_dot3(lx_sub3(hit, CS.giz_start), u)) : 0;
            } else if (CS.axis < 3) CS.giz_t0 = ed_axis_param(CS.giz_start, axes[CS.axis], r);
            return;
        }
    } else { CS.axis = CS.hover_axis = -1; }

    /* flying the shot's camera: the same hands as the Scene view */
    if (CS.rec && !c->shot_count) stop_playing();
    if (CS.nav == 0 && hot && c->shot_count && (!CS.playing || CS.rec)) {
        if (lx_mouse_pressed(LX_MOUSE_RIGHT)) CS.nav = 1;
        else if (lx_mouse_pressed(LX_MOUSE_MIDDLE)) CS.nav = 2;
        if (CS.nav) {
            int i = current_shot(c);
            if (CS.sel != SEL_SHOT || CS.item != i) pick(SEL_SHOT, -1, i);
            LxShot *h = &c->shots[i];
            CS.nav_keys = CS.rec || CS.auto_key || h->move == LX_SHOT_KEYS;
            if (CS.nav_keys && !CS.rec) {   /* fly from where it is at this moment */
                lx_shot_to_keys(ED.scene, h);
                if (!CS.loose) CS.work = lx_shot_pose(h, into_shot(c, i));
            }
            if (CS.nav_keys) return;
            /* what is on screen is what is edited: go to the end of the move being set, or its start */
            float start = lx_cutscene_shot_start(c, i), into = CS.time - start;
            CS.pose_b = h->move == LX_SHOT_MOVE && (CS.pose_b || into > h->length * 0.5f);
            CS.time = CS.pose_b ? start + h->length - 0.0005f : start + 0.0005f;
            ED.inspector_dirty = true;
        }
    }
    LxShot *h = CS.nav ? sel_shot(c) : NULL;
    if (CS.nav && (!h || !lx_mouse_down(CS.nav == 1 ? LX_MOUSE_RIGHT : LX_MOUSE_MIDDLE))) {
        CS.nav = 0;
        if (!CS.nav_keys || (!CS.rec && !CS.loose)) changed_now();
        CS.nav_keys = false;
        if (!CS.rec) return;
    }
    float wheel = hot || CS.nav ? lx_mouse_wheel() : 0;
    if (!CS.nav) {
        if (wheel != 0 && c->shot_count && (!CS.playing || CS.rec)) {   /* the wheel is the lens */
            int i = current_shot(c);
            if (CS.sel != SEL_SHOT || CS.item != i) pick(SEL_SHOT, -1, i);
            LxShot *q = &c->shots[i];
            if (CS.rec || CS.auto_key || q->move == LX_SHOT_KEYS) {
                lx_shot_to_keys(ED.scene, q);
                if (!CS.loose && !CS.rec) CS.work = lx_shot_pose(q, into_shot(c, i));
                CS.work.lens_mm = lx_clampf(CS.work.lens_mm * powf(1.06f, wheel), 12, 300);
                if (!CS.rec) moved_camera(c, i);
                return;
            }
            touched(q);
            LxShotPose *p = edit_pose(&c->shots[i]);
            bool same = c->shots[i].b.lens_mm == c->shots[i].a.lens_mm;
            p->lens_mm = lx_clampf(p->lens_mm * powf(1.06f, wheel), 12, 300);
            if (same && !CS.pose_b) c->shots[i].b.lens_mm = p->lens_mm;
            changed();
        }
        return;
    }
    LxShotPose *p = CS.nav_keys ? &CS.work : edit_pose(h), before = *p;
    LxQuat q = lx_quat_euler_deg(p->euler);
    LxEntity target = h->look_at[0] && !h->look_free ? lx_entity_find(ED.scene, h->look_at) : 0;
    if (target) q = CS.frame.rotation;   /* aimed by its Look At */
    LxVec3 fwd = lx_quat_rotate(q, lx_v3(0, 0, 1)), right = lx_quat_rotate(q, lx_v3(-1, 0, 0)), up = lx_quat_rotate(q, lx_v3(0, 1, 0));
    if (CS.nav == 1) {
        if (target) {   /* it keeps its object in frame, so looking about circles it */
            LxVec3 at = lx_add3(lx_entity_world_position(ED.scene, target), h->look_offset), d = lx_sub3(p->position, at);
            LxQuat turn = lx_quat_mul(lx_quat_axis_angle(lx_v3(0, 1, 0), -md.x * 0.3f * LX_DEG2RAD), lx_quat_axis_angle(right, -md.y * 0.3f * LX_DEG2RAD));
            LxVec3 to = lx_quat_rotate(turn, d);
            if (lx_len3(to) > 1e-3f && fabsf(to.y) < lx_len3(to) * 0.99f) p->position = lx_add3(at, to);
        } else {
            p->euler.y += md.x * 0.18f * lx_minf(1, 40 / p->lens_mm);   /* long lenses turn finer */
            p->euler.x = lx_clampf(p->euler.x - md.y * 0.18f * lx_minf(1, 40 / p->lens_mm), -89, 89);
        }
        float speed = ED.cam_speed * (lx_key_down(LX_KEY_SHIFT) ? 3.0f : 1.0f) * ED.dt;
        LxVec3 go = lx_v3(0, 0, 0);
        if (lx_key_down(LX_KEY_W)) go = lx_add3(go, fwd);
        if (lx_key_down(LX_KEY_S)) go = lx_sub3(go, fwd);
        if (lx_key_down(LX_KEY_D)) go = lx_add3(go, right);
        if (lx_key_down(LX_KEY_A)) go = lx_sub3(go, right);
        if (lx_key_down(LX_KEY_E)) go.y += 1;
        if (lx_key_down(LX_KEY_Q)) go.y -= 1;
        p->position = lx_madd3(p->position, go, speed);
        if (wheel != 0) ED.cam_speed = lx_clampf(ED.cam_speed * (wheel > 0 ? 1.25f : 0.8f), 0.1f, 500);
    } else {
        float k = 0.004f * lx_maxf(1, ED.cam_speed);
        p->position = lx_madd3(lx_madd3(p->position, right, -md.x * k), up, md.y * k);
    }
    if (CS.nav_keys) {
        if (!CS.rec && memcmp(&before, p, sizeof before)) moved_camera(c, CS.item);
        return;
    }
    if (memcmp(&before, p, sizeof before)) touched(h);
    if (h->move != LX_SHOT_MOVE && !CS.pose_b) { float l = h->b.lens_mm; h->b = h->a; h->b.lens_mm = l; }   /* a move starts from here */
    changed();
}

static void draw_bars(UiCtx *ui, float x, float y, float w, float h, float aspect, float amount, bool sides) {
    float top, side;
    lx_cutscene_bars(h > 0 ? w / h : 1, aspect, amount, sides, &top, &side);
    ui_flat_begin(ui);
    uint32_t black = UI_RGBA(0, 0, 0, 255);
    if (top > 0) { ui_draw_rect(ui, x, y, w, ceilf(top * h), black, 0); ui_draw_rect(ui, x, y + h - ceilf(top * h), w, ceilf(top * h), black, 0); }
    if (side > 0) { ui_draw_rect(ui, x, y, ceilf(side * w), h, black, 0); ui_draw_rect(ui, x + w - ceilf(side * w), y, ceilf(side * w), h, black, 0); }
    ui_flat_end(ui);
}
static void pill(UiCtx *ui, float x, float y, const char *text, UiIcon icon, uint32_t col, bool right_aligned) {
    const UiTheme *t = ui_theme(ui);
    float w = ui_text_width(ui, UI_FONT_SMALL, text) + K(icon ? 34 : 18), h = K(22);
    if (right_aligned) x -= w;
    ui_flat_begin(ui);
    ui_draw_rect(ui, x, y, w, h, UI_RGBA(16, 17, 20, 205), h * 0.5f);
    ui_flat_end(ui);
    if (icon) ui_draw_icon(ui, icon, x + K(9), y + K(4.5f), K(13), col);
    ui_draw_text(ui, UI_FONT_SMALL, x + K(icon ? 26 : 9), y + (h - ui_line_height(ui, UI_FONT_SMALL)) * 0.5f, text, t->text);
}

static void view_draw(UiNode *n, UiCtx *ui) {
    const UiTheme *t = ui_theme(ui);
    ui_flat_begin(ui);
    ui_draw_rect(ui, n->x, n->y, n->cw, n->ch, CS.cinema ? UI_RGBA(0, 0, 0, 255) : COL_BACK, 0);
    ui_flat_end(ui);
    LxCutscene *c = film();
    if (!can_edit()) {
        const char *msg = "The game is running. Stop it to edit the film.";
        ui_draw_text(ui, UI_FONT_BODY, n->x + (n->cw - ui_text_width(ui, UI_FONT_BODY, msg)) * 0.5f, n->y + n->ch * 0.5f, msg, t->text_dim);
        return;
    }
    if (!c || !CS.rt || CS.fw < 1) return;
    float x = CS.fx, y = CS.fy, w = CS.fw, h = CS.fh;
    if (!CS.cinema) {
        for (int i = 4; i > 0; i--) ui_draw_rect(ui, x - K(2.0f * i), y - K(2.0f * i) + K(3), w + K(4.0f * i), h + K(4.0f * i), UI_RGBA(0, 0, 0, 22), K(3.0f + i));
    }
    ui_push_clip(ui, x, y, w, h);
    ui_draw_image(ui, lx_render_target_texture(CS.rt), x, y, w, h);
    if (CS.ghost_on && CS.ghost_rt) ui_draw_image_tinted(ui, lx_render_target_texture(CS.ghost_rt), x, y, w, h, UI_RGBA(150, 190, 255, 82));
    const LxCutsceneFrame *f = &CS.frame;
    ui_flat_begin(ui);
    if (f->black > 0) ui_draw_rect(ui, x, y, w, h, UI_RGBA(0, 0, 0, (int)(f->black * 255)), 0);
    ui_flat_end(ui);
    LxEntity e = gizmo_object(c);
    if (e && !CS.cinema) {
        static const LxVec3 axes[3] = {{1, 0, 0}, {0, 1, 0}, {0, 0, 1}};
        ed_gizmo_draw(ui, CS.giz_pos, axes, CS.axis >= 0 ? CS.axis : CS.hover_axis);
    }
    float bars = CS.playing ? f->bars : (c->film_aspect > 0 ? 1.0f : 0.0f);   /* framing a shot: always there, nothing hides behind them */
    draw_bars(ui, x, y, w, h, c->film_aspect, bars, c->side_bars);
    float top, side;
    lx_cutscene_bars(w / h, c->film_aspect, bars, c->side_bars, &top, &side);
    if (CS.guides && !CS.playing) {
        float gx = x + side * w, gy = y + top * h, gw = w * (1 - 2 * side), gh = h * (1 - 2 * top);
        uint32_t g = UI_RGBA(255, 255, 255, 60);
        for (int i = 1; i < 3; i++) {
            ui_draw_rect(ui, gx + gw * i / 3, gy, 1, gh, g, 0);
            ui_draw_rect(ui, gx, gy + gh * i / 3, gw, 1, g, 0);
        }
        ui_draw_border(ui, gx + gw * 0.05f, gy + gh * 0.05f, gw * 0.9f, gh * 0.9f, UI_RGBA(255, 255, 255, 46), 0, 1);   /* safe area */
    }
    if (f->subtitle && f->subtitle[0]) {
        UiFont font = h > K(300) ? UI_FONT_TITLE : UI_FONT_BOLD;
        float tw = ui_text_width(ui, font, f->subtitle), lh = ui_line_height(ui, font), bar = top * h;
        float tx = x + (w - tw) * 0.5f, ty = bar > lh + K(6) ? y + h - bar + (bar - lh) * 0.5f : y + h - bar - lh - K(12);
        uint32_t a = (uint32_t)(f->subtitle_alpha * 255);
        ui_draw_text(ui, font, tx + K(1), ty + K(1.5f), f->subtitle, UI_RGBA(0, 0, 0, a * 220 / 255));
        ui_draw_text(ui, font, tx, ty, f->subtitle, UI_RGBA(245, 245, 240, a));
    }
    ui_pop_clip(ui);
    if (CS.cinema) return;
    bool red = CS.rec || (CS.auto_key && CS.mode == MODE_SHOTS && !CS.playing);
    if (red) ui_draw_border(ui, x - K(3), y - K(3), w + K(6), h + K(6), COL_REC, 0, K(3));
    else ui_draw_border(ui, x - 1, y - 1, w + 2, h + 2, CS.nav ? t->accent : UI_HEX(0x2b2d33), 0, CS.nav ? K(2) : 1);
    if (CS.rec) pill(ui, x + w * 0.5f + K(56), y + K(10), "Recording", UI_ICON_SPHERE, COL_REC, true);
    if (f->shot >= 0 && !CS.playing && h > K(140)) {
        const LxShot *s = &c->shots[f->shot];
        char buf[LX_NAME_MAX + 48];
        snprintf(buf, sizeof buf, "%s%s", s->name, s->move == LX_SHOT_MOVE && CS.sel == SEL_SHOT ? (CS.pose_b ? "  ·  End" : "  ·  Start") : "");
        pill(ui, x + K(10), y + K(10), buf, UI_ICON_CAMERA, ed_color_for_icon(UI_ICON_CAMERA), false);
        snprintf(buf, sizeof buf, "%.0f mm", (double)f->lens_mm);
        pill(ui, x + w - K(10), y + K(10), buf, UI_ICON_NONE, 0, true);
        if (CS.loose) pill(ui, x + w * 0.5f + K(110), y + K(10), "Not kept yet   ·   K makes a keyframe", UI_ICON_KEY, t->warning, true);
        else if (red) pill(ui, x + w * 0.5f + K(48), y + K(10), "Auto Key", UI_ICON_SPHERE, COL_REC, true);
    }
    if (CS.nav == 1) pill(ui, x + K(10), y + h - K(32), CS.rec ? "WASD, Q and E to fly   ·   Space to finish" : "WASD, Q and E to fly   ·   Shift is faster", UI_ICON_NONE, 0, false);
}

/* ======================================================================
 *  the carousel
 * ====================================================================== */
static float tile_h(void) { return CS.carousel ? lx_maxf(K(40), CS.carousel->ch - K(42)) : K(80); }
/* a tile's box: the one in the middle is larger, and its neighbours give way smoothly as it changes */
static void tile_box(int i, float *x, float *y, float *w, float *h) {
    float H = tile_h(), W = H * 16 / 9, d = (float)i - CS.car_pos, near1 = lx_clampf(1 - fabsf(d), 0, 1);
    float s = 0.82f + 0.18f * near1, gap = K(12), step = W * 0.82f + gap, extra = W * 0.09f * lx_clampf(d, -1, 1);
    *w = W * s;
    *h = H * s;
    *x = CS.carousel->x + CS.carousel->cw * 0.5f + d * step + extra - *w * 0.5f;
    *y = CS.carousel->y + K(8) + (H - *h) * 0.5f;
}
static int tile_at(LxCutscene *c, LxVec2 m) {
    for (int i = 0; i <= c->shot_count; i++) {
        float x, y, w, h;
        tile_box(i, &x, &y, &w, &h);
        if (m.x >= x && m.x < x + w && m.y >= y && m.y < y + h) return i;
    }
    return -1;
}

static void m_dup(UiNode *n) { LX_UNUSED(n); duplicate_selected(); }
static void m_del(UiNode *n) { LX_UNUSED(n); delete_selected(); }
static void m_after(UiNode *n) { LX_UNUSED(n); add_shot(CS.item + 1, false); }
static void m_before(UiNode *n) { LX_UNUSED(n); add_shot(CS.item, false); }
static void m_left(UiNode *n) { LX_UNUSED(n); move_shot(CS.item, CS.item - 1); }
static void m_right(UiNode *n) { LX_UNUSED(n); move_shot(CS.item, CS.item + 1); }
static void m_from_view(UiNode *n) {
    LX_UNUSED(n);
    LxCutscene *c = film();
    LxShot *h = sel_shot(c);
    if (!h) return;
    LxShotPose p = scene_view_pose(), *to = edit_pose(h);
    if (h->move == LX_SHOT_KEYS) {
        p.lens_mm = lx_shot_pose(h, into_shot(c, CS.item)).lens_mm;
        key_pose(h, into_shot(c, CS.item), &p, true);
    } else { p.lens_mm = to->lens_mm; *to = p; touched(h); }
    CS.loose = false;
    changed_now();
}
static UiNode *mitem(UiNode *p, const char *text, const char *key, UiIcon icon, void (*cb)(UiNode *)) {
    UiNode *it = ui_menu_item(ED.ui, p, text, key, cb);
    it->icon = icon;
    return it;
}
static void shot_menu(LxCutscene *c, int i) {
    LxVec2 m = lx_mouse_pos();
    pick_shot(i, false);
    UiNode *p = ui_popup(ED.ui, m.x, m.y, 230);
    mitem(p, "Add Shot Before", NULL, UI_ICON_PLUS, m_before);
    mitem(p, "Add Shot After", NULL, UI_ICON_PLUS, m_after);
    mitem(p, "Duplicate", "Ctrl+D", UI_ICON_COPY, m_dup);
    ui_menu_separator(ED.ui, p);
    mitem(p, "Choose From the Shot Library...", NULL, UI_ICON_FILM, m_library);
    mitem(p, "Film From the Scene View", NULL, UI_ICON_VIEWPORT, m_from_view);
    mitem(p, "Move Earlier", NULL, UI_ICON_CHEVRON_LEFT, m_left)->disabled = i == 0;
    mitem(p, "Move Later", NULL, UI_ICON_CHEVRON_RIGHT, m_right)->disabled = i == c->shot_count - 1;
    ui_menu_separator(ED.ui, p);
    mitem(p, "Delete Shot", "Del", UI_ICON_TRASH, m_del);
}

static void carousel_right(UiNode *n) {
    LX_UNUSED(n);
    LxCutscene *c = film();
    int i = c && can_edit() ? tile_at(c, lx_mouse_pos()) : -1;
    if (i >= 0 && i < c->shot_count) shot_menu(c, i);
}

static void carousel_frame(UiNode *n) {
    LxCutscene *c = film();
    CS.hover_shot = -1;
    if (!c || !tab_open() || n->hidden || !can_edit()) return;
    UiCtx *ui = ED.ui;
    bool blocked = ui_has_modal(ui) || ui_popup_open(ui);
    bool hot = !blocked && ui_is_inside(ui, n) && (ui_is_hot(ui, n) || ui_active(ui) == n);
    LxVec2 m = lx_mouse_pos();
    double now = lx_time();
    int cur = current_shot(c);
    float to = (float)(cur >= 0 ? cur : 0);
    if (now - CS.flicked < 1.6 || CS.drag == DRAG_FLICK) to = CS.car_to;   /* flicking through: it waits before going back to the playhead */
    float wheel = hot ? lx_mouse_wheel() : 0;
    if (wheel != 0) {
        CS.car_to = lx_clampf(roundf((now - CS.flicked < 1.6 ? CS.car_to : CS.car_pos) - wheel), 0, (float)lx_maxi(c->shot_count - 1, 0));
        CS.flicked = now;
        to = CS.car_to;
    }
    int over = hot ? tile_at(c, m) : -1;
    if (hot && lx_mouse_pressed(LX_MOUSE_LEFT)) {
        CS.focused = true;
        CS.press = m;
        CS.moved = false;
        CS.drag_item = over;
        CS.car_drag0 = CS.car_pos;
        CS.drag = over >= 0 && over < c->shot_count ? DRAG_TILE : DRAG_FLICK;
        CS.car_to = CS.car_pos;
    }
    float x, y, w, h;
    if (CS.drag == DRAG_TILE || CS.drag == DRAG_FLICK) {
        if (fabsf(m.x - CS.press.x) > K(6)) CS.moved = true;
        CS.drop_at = -1;
        tile_box(0, &x, &y, &w, &h);
        float step = tile_h() * 16 / 9 * 0.82f + K(12);
        if (CS.drag == DRAG_FLICK && CS.moved) CS.car_pos = CS.car_to = lx_clampf(CS.car_drag0 - (m.x - CS.press.x) / step, -0.4f, (float)c->shot_count - 0.6f);
        if (CS.drag == DRAG_TILE && CS.moved) {
            CS.drop_at = 0;
            for (int i = 0; i < c->shot_count; i++) { tile_box(i, &x, &y, &w, &h); if (m.x > x + w * 0.5f) CS.drop_at = i + 1; }
            to = CS.car_drag0;
        }
        if (!lx_mouse_down(LX_MOUSE_LEFT)) {
            int d = CS.drag;
            CS.drag = DRAG_NONE;
            if (d == DRAG_FLICK) {
                if (!CS.moved && CS.drag_item == c->shot_count) add_shot(-1, false);
                else { CS.car_to = lx_clampf(roundf(CS.car_pos), 0, (float)lx_maxi(c->shot_count - 1, 0)); CS.flicked = now; }
            } else if (!CS.moved) { CS.flicked = 0; pick_shot(CS.drag_item, true); }
            else {
                int at = CS.drop_at > CS.drag_item ? CS.drop_at - 1 : CS.drop_at;
                if (at != CS.drag_item && at >= 0) move_shot(CS.drag_item, at);
            }
            CS.drop_at = -1;
            return;
        }
    } else if (over >= 0 && over < c->shot_count) {
        CS.hover_shot = over;
        tile_box(over, &x, &y, &w, &h);
        CS.hover_u = lx_clampf((m.x - x) / w, 0, 0.999f);
    }
    if (CS.drag != DRAG_FLICK) CS.car_pos += (to - CS.car_pos) * (1 - expf(-ED.dt * 14));
    if (fabsf(to - CS.car_pos) < 0.002f && CS.drag != DRAG_FLICK) CS.car_pos = to;
}

static void fit_text(UiCtx *ui, UiFont font, float x, float y, float w, const char *s, uint32_t col, bool centre) {
    char b[LX_REF_MAX];
    lx_strcpy(b, sizeof b, s);
    size_t n = strlen(b);
    if (ui_text_width(ui, font, b) > w) {
        while (n > 1) {
            n--;
            while (n && ((unsigned char)b[n] & 0xc0) == 0x80) n--;   /* whole letters only */
            snprintf(b + n, sizeof b - n, "...");
            if (ui_text_width(ui, font, b) <= w) break;
        }
        if (n <= 1) return;
    }
    if (centre) x += (w - ui_text_width(ui, font, b)) * 0.5f;
    ui_draw_text(ui, font, x, y, b, col);
}

static void carousel_draw(UiNode *n, UiCtx *ui) {
    LxCutscene *c = film();
    const UiTheme *t = ui_theme(ui);
    if (!c) return;
    ui_push_clip(ui, n->x, n->y, n->cw, n->ch);
    int cur = current_shot(c);
    float play_u = 0;
    if (cur >= 0) play_u = (CS.time - lx_cutscene_shot_start(c, cur)) / lx_maxf(c->shots[cur].length, 1e-3f);
    for (int i = 0; i <= c->shot_count; i++) {
        float x, y, w, h;
        tile_box(i, &x, &y, &w, &h);
        if (x > n->x + n->cw || x + w < n->x) continue;
        bool add = i == c->shot_count, dragged = CS.drag == DRAG_TILE && CS.moved && CS.drag_item == i;
        if (add) {   /* the last tile makes a new shot */
            bool hov = ui_is_inside(ui, n) && lx_mouse_pos().x >= x && lx_mouse_pos().x < x + w && lx_mouse_pos().y >= y && lx_mouse_pos().y < y + h;
            ui_flat_begin(ui);
            ui_draw_rect(ui, x, y, w, h, hov ? t->hover : UI_HEX(0x1d1e22), K(6));
            ui_flat_end(ui);
            ui_draw_border(ui, x, y, w, h, hov ? t->accent : t->border, K(6), K(1));
            ui_draw_icon(ui, UI_ICON_PLUS, x + w * 0.5f - K(10), y + h * 0.5f - K(18), K(20), hov ? t->accent_top : t->text_dim);
            fit_text(ui, UI_FONT_SMALL, x, y + h * 0.5f + K(6), w, "New shot", hov ? t->text : t->text_dim, true);
            continue;
        }
        const LxShot *s = &c->shots[i];
        bool hov = CS.hover_shot == i, sel = CS.sel == SEL_SHOT && CS.item == i;
        int fr = hov ? (int)(CS.hover_u * THUMB_FRAMES) : THUMB_FRAMES / 2;
        uint32_t tex = thumb_get(c, i, fr);
        ui_flat_begin(ui);
        ui_draw_rect(ui, x, y, w, h, UI_HEX(0x0e0f11), K(4));
        ui_flat_end(ui);
        if (tex) ui_draw_image(ui, tex, x, y, w, h);
        else ui_draw_icon(ui, UI_ICON_CAMERA, x + w * 0.5f - K(12), y + h * 0.5f - K(12), K(24), t->text_disabled);
        draw_bars(ui, x, y, w, h, c->film_aspect, 1, false);
        float away = lx_clampf(fabsf((float)i - CS.car_pos), 0, 1);
        ui_flat_begin(ui);
        if (away > 0 && !hov) ui_draw_rect(ui, x, y, w, h, UI_RGBA(20, 21, 24, (int)(away * 90)), 0);
        if (dragged) ui_draw_rect(ui, x, y, w, h, UI_RGBA(20, 21, 24, 150), 0);
        if (hov) ui_draw_rect(ui, x + w * CS.hover_u, y, K(1.5f), h, UI_RGBA(255, 255, 255, 190), 0);
        ui_flat_end(ui);
        if (i == cur) {   /* how far through it the playhead is */
            ui_draw_rect(ui, x, y + h - K(3), w, K(3), UI_RGBA(0, 0, 0, 140), 0);
            ui_draw_rect(ui, x, y + h - K(3), w * lx_clampf(play_u, 0, 1), K(3), t->accent_top, 0);
        }
        ui_draw_border(ui, x - K(1), y - K(1), w + K(2), h + K(2), sel ? t->accent_top : hov ? t->border_light : UI_HEX(0x2b2d33), K(4), K(sel ? 2 : 1));
        /* number, and how the film gets here */
        char num[16];
        snprintf(num, sizeof num, "%d", i + 1);
        float nw = lx_maxf(ui_text_width(ui, UI_FONT_SMALL, num) + K(10), K(20));
        ui_flat_begin(ui);
        ui_draw_rect(ui, x + K(5), y + K(5), nw, K(17), sel ? t->accent : UI_RGBA(12, 13, 15, 200), K(4));
        ui_flat_end(ui);
        ui_draw_text(ui, UI_FONT_SMALL, x + K(5) + (nw - ui_text_width(ui, UI_FONT_SMALL, num)) * 0.5f, y + K(5) + (K(17) - ui_line_height(ui, UI_FONT_SMALL)) * 0.5f, num, t->text);
        if (i > 0 && s->cut != LX_CUT_HARD) {
            float cx = x - K(6), cy = y + h * 0.5f, r = K(9);
            ui_draw_circle(ui, cx, cy, r, UI_HEX(0x2a2c31), 20);
            ui_draw_ring(ui, cx, cy, r, K(1), t->border_light, 20);
            if (s->cut == LX_CUT_BLEND) { ui_draw_ring(ui, cx - K(2), cy, K(3.5f), K(1.2f), t->text, 14); ui_draw_ring(ui, cx + K(2), cy, K(3.5f), K(1.2f), t->text, 14); }
            else { ui_draw_circle(ui, cx, cy, K(4.5f), t->text, 16); ui_draw_rect(ui, cx, cy - K(4.5f), K(4.8f), K(9), UI_HEX(0x2a2c31), 0); }
        }
        char info[96];
        snprintf(info, sizeof info, "%.1fs  ·  %.0f mm%s", (double)s->length, (double)s->a.lens_mm, s->move == LX_SHOT_MOVE ? "  ·  Move" : s->move == LX_SHOT_ORBIT ? "  ·  Orbit" : s->move == LX_SHOT_KEYS ? "  ·  Keyframes" : "");
        float ty = n->y + K(8) + tile_h() + K(2);
        fit_text(ui, UI_FONT_BOLD, x, ty, w, s->name, sel ? t->text : ui_lerp_color(t->text, t->text_dim, away), true);
        fit_text(ui, UI_FONT_SMALL, x, ty + K(16), w, info, t->text_dim, true);
    }
    if (CS.drop_at >= 0) {
        float x, y, w, h;
        tile_box(CS.drop_at < c->shot_count ? CS.drop_at : c->shot_count - 1, &x, &y, &w, &h);
        float lx = CS.drop_at < c->shot_count ? x - K(7) : x + w + K(5);
        ui_draw_rect(ui, lx, n->y + K(6), K(3), tile_h(), t->accent_top, K(1.5f));
    }
    /* the ends melt away */
    ui_draw_rect_gradient(ui, n->x, n->y, K(40), n->ch, t->panel, t->panel & 0x00ffffffu, 0, true);
    ui_draw_rect_gradient(ui, n->x + n->cw - K(40), n->y, K(40), n->ch, t->panel & 0x00ffffffu, t->panel, 0, true);
    ui_pop_clip(ui);
}

/* ======================================================================
 *  the timeline
 * ====================================================================== */
static float lane_x(void) { return CS.timeline->x + K(HEAD_W); }
static float tx(float time) { return lane_x() + (time - CS.scroll) * CS.pps * ui_scale(ED.ui); }
static float t_of(float x) { return CS.scroll + (x - lane_x()) / (CS.pps * ui_scale(ED.ui)); }
static bool shown(const LxCutTrack *t) {
    if (CS.mode == MODE_ANIMATE) return t->kind == LX_TRACK_MOVE || t->kind == LX_TRACK_ANIMATION;
    return CS.mode == MODE_FINISH && (t->kind == LX_TRACK_SOUND || t->kind == LX_TRACK_SUBTITLE);
}
static float shots_h(void) { return K(CS.mode == MODE_SHOTS ? 58 : 34); }
static float lane_h(void) { return K(34); }
static float lane_y(LxCutscene *c, int track) {
    float y = CS.timeline->y + K(RULER_H) + shots_h() + K(6) - CS.vscroll;
    for (int i = 0; i < track; i++) if (shown(&c->tracks[i])) y += lane_h() + K(3);
    return y;
}
static float shots_y(void) { return CS.timeline->y + K(RULER_H) + K(2); }

/* ---- the camera's rows, under the shots: position, rotation and lens, each opening into its curves ---- */
#define CURVE_H 118.0f
static const char *ROW_NAME[LX_SHOT_ROWS] = {"Position", "Rotation", "Lens"};
static const UiIcon ROW_ICON[LX_SHOT_ROWS] = {UI_ICON_MOVE, UI_ICON_ROTATE, UI_ICON_CAMERA};
static const uint32_t ROW_COL[LX_SHOT_ROWS] = {0x3aa99a, 0xcf8a45, 0x8f74d8};
static const uint32_t AXIS_COL[3] = {0xe2564c, 0x69bd4e, 0x4f8df0};
static bool any_keyed(LxCutscene *c) { for (int i = 0; i < c->shot_count; i++) if (c->shots[i].move == LX_SHOT_KEYS) return true; return false; }
static float row_h(int r) { return K(28) + (CS.row_open == r ? K(CURVE_H) : 0); }
static float row_y(int r) {
    float y = CS.timeline->y + K(RULER_H) + shots_h() + K(6) - CS.vscroll;
    for (int i = 0; i < r; i++) y += row_h(i) + K(3);
    return y;
}
/* the shot whose curves are open: the picked one, or the one on screen */
static int curve_shot(LxCutscene *c) {
    int i = CS.sel == SEL_SHOT ? CS.item : current_shot(c);
    return i >= 0 && i < c->shot_count && c->shots[i].move == LX_SHOT_KEYS ? i : -1;
}
static float axis_of(LxVec3 v, int a) { return a == 0 ? v.x : a == 1 ? v.y : v.z; }
static void set_axis(LxVec3 *v, int a, float to) { if (a == 0) v->x = to; else if (a == 1) v->y = to; else v->z = to; }
static bool axis_on(int row, int a) { return row == LX_SHOT_ROW_LENS ? a == 0 : CS.only < 0 || CS.only == a; }
static float curve_y(int r, float v) { return row_y(r) + K(28) + K(CURVE_H - 10) - (v - CS.lo) / lx_maxf(CS.hi - CS.lo, 1e-6f) * K(CURVE_H - 20); }
static void fit_curve(const LxShot *h, int r) {
    if (CS.drag >= DRAG_CAM_KEY && CS.drag <= DRAG_CAM_OUT) return;   /* it holds still under the hand */
    float lo = 1e9f, hi = -1e9f;
    for (int i = 0; i <= 120; i++) {
        LxVec3 per, v = lx_shot_row_at(&h->rows[r], h->length * (float)i / 120, &per);
        if (!CS.values) { lo = 0; hi = lx_maxf(hi, lx_len3(per)); continue; }
        for (int a = 0; a < 3; a++) if (axis_on(r, a)) { lo = lx_minf(lo, axis_of(v, a)); hi = lx_maxf(hi, axis_of(v, a)); }
    }
    static const float LEAST[LX_SHOT_ROWS] = {0.4f, 4, 4};
    if (!CS.values) hi = lx_maxf(hi * 1.18f, LEAST[r]);
    else {
        float pad = lx_maxf((hi - lo) * 0.12f, (LEAST[r] - (hi - lo)) * 0.5f);
        lo -= pad;
        hi += pad;
    }
    CS.lo = lo;
    CS.hi = hi;
}
/* a key's handle in the curves: a fixed length on screen, along the curve */
static void handle_at(const LxShot *h, int r, int key, int a, bool out, float start, float *x, float *y) {
    LxVec3 in, o;
    lx_shot_slopes(&h->rows[r], key, &in, &o);
    const LxShotKey *k = &h->rows[r].keys[key];
    float dx = CS.pps * ui_scale(ED.ui), dy = -axis_of(out ? o : in, a) / lx_maxf(CS.hi - CS.lo, 1e-6f) * K(CURVE_H - 20), len = sqrtf(dx * dx + dy * dy);
    const LxShotRow *w = &h->rows[r];
    float gap = out ? (key + 1 < w->count ? k[1].time - k->time : 1) : (key > 0 ? k->time - k[-1].time : 1);
    float s = lx_minf(K(38) / lx_maxf(len, 1e-3f), gap * 0.45f) * (out ? 1.0f : -1.0f);   /* short of the next key */
    *x = tx(start + k->time) + dx * s;
    *y = curve_y(r, axis_of(k->v, a)) + dy * s;
}
static float key_speed(const LxShotRow *w, int key) {
    LxVec3 in, out;
    lx_shot_slopes(w, key, &in, &out);
    return lx_maxf(key > 0 ? lx_len3(in) : 0, key + 1 < w->count ? lx_len3(out) : 0);
}

static void fit_timeline(void) {
    LxCutscene *c = film();
    if (!c || !CS.timeline || CS.timeline->cw < 50) return;
    float len = lx_maxf(lx_cutscene_length(c), 4), w = CS.timeline->cw / ui_scale(ED.ui) - HEAD_W - 40;
    CS.pps = lx_clampf(w / len, 2, 600);
    CS.scroll = 0;
}

#define CAM_TRACK (-3)
typedef struct TLHit { int kind; int track, item; int row, shot, axis; } TLHit;   /* kind: a DRAG_ value; track -1 = the shots, CAM_TRACK = a row of the camera's */
static bool cam_hit(LxCutscene *c, LxVec2 m, TLHit *h) {
    for (int r = 0; r < LX_SHOT_ROWS; r++) {
        float y = row_y(r);
        if (m.y < y || m.y >= y + row_h(r) + K(3) || m.y < shots_y() + shots_h()) continue;
        h->track = CAM_TRACK;
        h->row = r;
        if (m.x < lane_x()) return true;
        if (m.y < y + K(28)) {
            for (int i = 0; i < c->shot_count; i++) {
                if (c->shots[i].move != LX_SHOT_KEYS) continue;
                float start = lx_cutscene_shot_start(c, i);
                const LxShotRow *w = &c->shots[i].rows[r];
                for (int k = w->count - 1; k >= 0; k--)
                    if (w->keys[k].time <= c->shots[i].length + 1e-3f && fabsf(m.x - tx(start + w->keys[k].time)) <= K(7)) { h->kind = DRAG_CAM_KEY; h->shot = i; h->item = k; return true; }
            }
            return true;
        }
        int i = curve_shot(c);
        if (i < 0) return true;
        h->shot = i;
        const LxShot *q = &c->shots[i];
        const LxShotRow *w = &q->rows[r];
        float start = lx_cutscene_shot_start(c, i);
        if (!CS.values) {
            for (int k = w->count - 1; k >= 0; k--)
                if (fabsf(m.x - tx(start + w->keys[k].time)) <= K(8) && fabsf(m.y - curve_y(r, key_speed(w, k))) <= K(9)) { h->kind = DRAG_CAM_SPEED; h->item = k; return true; }
            return true;
        }
        if (CS.cam_row == r && CS.cam_item >= 0 && CS.cam_item < w->count && CS.sel == SEL_SHOT)
            for (int a = 0; a < 3; a++) for (int o = 0; o < 2; o++) {
                if (!axis_on(r, a) || (o ? CS.cam_item + 1 >= w->count : CS.cam_item == 0)) continue;
                float x, hy;
                handle_at(q, r, CS.cam_item, a, o == 1, start, &x, &hy);
                if (fabsf(m.x - x) <= K(7) && fabsf(m.y - hy) <= K(7)) { h->kind = o ? DRAG_CAM_OUT : DRAG_CAM_IN; h->item = CS.cam_item; h->axis = a; return true; }
            }
        for (int k = w->count - 1; k >= 0; k--) for (int a = 0; a < 3; a++)
            if (axis_on(r, a) && fabsf(m.x - tx(start + w->keys[k].time)) <= K(7) && fabsf(m.y - curve_y(r, axis_of(w->keys[k].v, a))) <= K(7)) { h->kind = DRAG_CAM_POINT; h->item = k; h->axis = a; return true; }
        return true;
    }
    return false;
}
static TLHit tl_hit(LxCutscene *c, LxVec2 m) {
    TLHit h = {DRAG_NONE, -2, -1, 0, -1, 0};
    UiNode *n = CS.timeline;
    if (m.y < n->y + K(RULER_H)) { h.kind = m.x >= lane_x() ? DRAG_SCRUB : DRAG_NONE; return h; }
    float grab = K(5);
    if (m.y >= shots_y() && m.y < shots_y() + shots_h()) {
        h.track = -1;
        if (m.x < lane_x()) return h;
        for (int i = 0; i < c->shot_count; i++) {
            float x0 = tx(lx_cutscene_shot_start(c, i)), x1 = tx(lx_cutscene_shot_start(c, i) + c->shots[i].length);
            if (fabsf(m.x - x1) <= grab && (i == c->shot_count - 1 || m.x <= x1 + 1)) { h.kind = DRAG_TRIM; h.item = i; return h; }
            if (i && m.x > x0 && m.x - x0 <= grab * 0.6f) { h.kind = DRAG_TRIM; h.item = i - 1; return h; }
            if (m.x >= x0 && m.x < x1) h.item = i;
        }
        return h;
    }
    if (CS.mode == MODE_SHOTS) { if (any_keyed(c)) cam_hit(c, m, &h); return h; }
    for (int i = 0; i < c->track_count; i++) {
        const LxCutTrack *t = &c->tracks[i];
        if (!shown(t)) continue;
        float y = lane_y(c, i);
        if (m.y < y || m.y >= y + lane_h() || m.y < shots_y() + shots_h()) continue;
        h.track = i;
        if (m.x < lane_x()) return h;
        for (int k = t->key_count - 1; k >= 0; k--) if (fabsf(m.x - tx(t->keys[k].time)) <= K(8)) { h.kind = DRAG_KEY; h.item = k; return h; }
        for (int k = t->clip_count - 1; k >= 0; k--) {
            float x0 = tx(t->clips[k].start), x1 = tx(t->clips[k].start + t->clips[k].length);
            if (m.x < x0 - 2 || m.x > x1 + 2) continue;
            h.item = k;
            h.kind = x1 - x0 > K(18) && m.x > x1 - grab ? DRAG_CLIP_END : x1 - x0 > K(18) && m.x < x0 + grab ? DRAG_CLIP_START : DRAG_CLIP;
            return h;
        }
        return h;
    }
    return h;
}

/* pulls a time onto the playhead, a cut, or a neat fraction of a second */
static float snap_time(LxCutscene *c, float t, bool playhead) {
    CS.snap_line = -1;
    if (lx_key_down(LX_KEY_ALT)) return t;
    float reach = 7 / CS.pps, best = reach, to = t;
    if (playhead && fabsf(CS.time - t) < best) { best = fabsf(CS.time - t); to = CS.time; }
    for (int i = 0; i <= c->shot_count; i++) {
        float s = lx_cutscene_shot_start(c, i);
        if (fabsf(s - t) < best) { best = fabsf(s - t); to = s; }
    }
    if (best < reach) { CS.snap_line = to; return to; }
    return roundf(t * FPS) / FPS;   /* whole frames */
}

static void m_mute(UiNode *n) { LxCutTrack *t = track_at(film(), (int)n->tag); if (t) { t->muted = !t->muted; changed_now(); } }
static void m_del_track(UiNode *n) { pick(SEL_TRACK, (int)n->tag, -1); delete_selected(); }
static void m_add_here(UiNode *n) { add_item((int)n->tag, CS.time); }
static void pick_cam_key(LxCutscene *c, int shot, int row, int item, bool jump) {
    pick(SEL_SHOT, -1, shot);
    CS.cam_row = row;
    CS.cam_item = item;
    ED.inspector_dirty = true;
    if (jump) { go_to(lx_cutscene_shot_start(c, shot) + lx_minf(c->shots[shot].rows[row].keys[item].time, c->shots[shot].length - 0.0005f)); CS.loose = false; }
}
/* a keyframe on one row that leaves the movement as it is */
static void add_cam_key(LxCutscene *c, int shot, int row, float t) {
    LxShot *h = &c->shots[shot];
    LxShotRow *w = &h->rows[row];
    LxVec3 per, v = lx_shot_row_at(w, t, &per);
    bool between = w->count && t > w->keys[0].time && t < w->keys[w->count - 1].time;
    if (key_near(w, t, 0.006f) >= 0) return;
    /* its neighbours keep the slopes they have now, or the new key would bend them */
    LxVec3 in, out, at_a = lx_v3(0, 0, 0), at_b = at_a;
    int b = 0;
    while (b < w->count && w->keys[b].time < t) b++;
    if (between) { lx_shot_slopes(w, b - 1, &in, &at_a); lx_shot_slopes(w, b, &at_b, &out); }
    bool held = between && w->keys[b - 1].out.kind == LX_SLOPE_HOLD;
    int k = lx_shot_set_key(h, row, t, v);
    if (k < 0) return;
    if (held) w->keys[k].out.kind = LX_SLOPE_HOLD;
    else if (between) {
        LxShotSide q = {LX_SLOPE_FREE, per};
        w->keys[k].in = w->keys[k].out = q;
        q.v = at_a; w->keys[k - 1].out = q;
        q.v = at_b; w->keys[k + 1].in = q;
    }
    touched(h);
    pick_cam_key(c, shot, row, k, true);
    changed_now();
}
static void m_feel(UiNode *n) { feel_picked((int)n->tag); }
static void m_del_key(UiNode *n) { delete_cam_key(n->tag == 1); }
static void m_stretch(UiNode *n) {
    LX_UNUSED(n);
    LxShot *h = sel_shot(film());
    float last = 0;
    for (int r = 0; h && r < LX_SHOT_ROWS; r++) if (h->rows[r].count) last = lx_maxf(last, h->rows[r].keys[h->rows[r].count - 1].time);
    if (!h || last < 0.05f || !can_edit()) return;
    lx_shot_stretch(h, h->length / last);
    touched(h);
    changed_now();
}
static void m_key_here(UiNode *n) { LX_UNUSED(n); key_camera(); }
static void cam_menu(LxCutscene *c, TLHit h) {
    LxVec2 m = lx_mouse_pos();
    if (h.item < 0) {
        UiNode *p = ui_popup(ED.ui, m.x, m.y, 250);
        mitem(p, "Keyframe at the Playhead", "K", UI_ICON_KEY, m_key_here);
        mitem(p, "Stretch Keyframes to Fit the Shot", NULL, UI_ICON_SCALE, m_stretch)->disabled = curve_shot(c) < 0 || !sel_shot(c);
        return;
    }
    pick_cam_key(c, h.shot, h.row, h.item, false);
    UiNode *p = ui_popup(ED.ui, m.x, m.y, 230);
    for (int i = 0; i < FEELS; i++) {
        UiNode *it = ui_menu_item(ED.ui, p, FEEL[i], NULL, m_feel);
        it->tag = i;
        lx_strcpy(it->tooltip, sizeof it->tooltip, FEEL_TIP[i]);
    }
    ui_menu_separator(ED.ui, p);
    mitem(p, "Stretch Keyframes to Fit the Shot", NULL, UI_ICON_SCALE, m_stretch);
    mitem(p, "Delete Keyframe", "Del", UI_ICON_TRASH, m_del_key);
    char only[48];
    snprintf(only, sizeof only, "Delete Only Its %s", ROW_NAME[h.row]);
    mitem(p, only, "Ctrl+Del", UI_ICON_TRASH, m_del_key)->tag = 1;
}

static void timeline_right(UiNode *n) {
    LX_UNUSED(n);
    LxCutscene *c = film();
    if (!c || !can_edit()) return;
    LxVec2 m = lx_mouse_pos();
    TLHit h = tl_hit(c, m);
    if (h.track == -1 && h.item >= 0) { shot_menu(c, h.item); return; }
    if (h.track == CAM_TRACK && m.x >= lane_x()) { cam_menu(c, h); return; }
    LxCutTrack *t = track_at(c, h.track);
    if (!t) return;
    if (h.item >= 0) pick(t->kind == LX_TRACK_MOVE ? SEL_KEY : SEL_CLIP, h.track, h.item);
    else pick(SEL_TRACK, h.track, -1);
    UiNode *p = ui_popup(ED.ui, m.x, m.y, 210);
    if (h.item >= 0) {
        mitem(p, "Duplicate", "Ctrl+D", UI_ICON_COPY, m_dup);
        mitem(p, "Delete", "Del", UI_ICON_TRASH, m_del);
        ui_menu_separator(ED.ui, p);
    }
    UiNode *it = mitem(p, t->kind == LX_TRACK_MOVE ? "Add Key at the Playhead" : "Add at the Playhead", NULL, UI_ICON_PLUS, m_add_here);
    it->tag = h.track;
    it = mitem(p, t->muted ? "Switch On" : "Switch Off", NULL, t->muted ? UI_ICON_EYE : UI_ICON_EYE_OFF, m_mute);
    it->tag = h.track;
    it = mitem(p, "Delete Track", NULL, UI_ICON_TRASH, m_del_track);
    it->tag = h.track;
}

/* the head of a row: open it, add a keyframe; and, open, what its curves show */
static void cam_head_click(LxCutscene *c, int r, LxVec2 m) {
    float y = row_y(r), x = CS.timeline->x;
    if (m.y < y + K(28)) {
        if (m.x > lane_x() - K(30)) {
            int i = curve_shot(c);
            if (i >= 0) {
                float start = lx_cutscene_shot_start(c, i);
                if (CS.time >= start - 1e-3f && CS.time <= start + c->shots[i].length + 1e-3f) add_cam_key(c, i, r, into_shot(c, i));
            }
        } else { CS.row_open = CS.row_open == r ? -1 : r; CS.only = -1; CS.show_row = true; }
        return;
    }
    float by = y + K(28) + K(8);
    if (m.y >= by && m.y < by + K(22)) CS.values = m.x >= x + K(12) + K(66);
    else if (CS.values && r != LX_SHOT_ROW_LENS)
        for (int a = 0; a < 3; a++) if (m.y >= by + K(32 + 24 * a) && m.y < by + K(54 + 24 * a)) CS.only = CS.only == a ? -1 : a;
}
static LxShotRow g_drag_rows[LX_SHOT_ROWS];   /* as they were when the drag began: each frame starts from them */
static void drag_camera(LxCutscene *c, LxVec2 m, float at) {
    if (!CS.moved || CS.drag_shot < 0 || CS.drag_shot >= c->shot_count) return;
    LxShot *h = &c->shots[CS.drag_shot];
    int r = CS.cam_row, k = CS.drag_item;
    if (h->move != LX_SHOT_KEYS || k < 0 || k >= g_drag_rows[r].count) return;
    memcpy(h->rows, g_drag_rows, sizeof g_drag_rows);
    LxShotRow *w = &h->rows[r];
    float start = lx_cutscene_shot_start(c, CS.drag_shot);
    bool ctrl = lx_key_down(LX_KEY_CTRL), alt = lx_key_down(LX_KEY_ALT), shift = lx_key_down(LX_KEY_SHIFT);
    LxVec3 in, out;
    lx_shot_slopes(w, k, &in, &out);
    float mx = fabsf(m.x - CS.press.x), my = fabsf(m.y - CS.press.y);
    bool sideways = CS.drag == DRAG_CAM_KEY || (CS.drag == DRAG_CAM_POINT && (!shift || mx > my)), upright = CS.drag == DRAG_CAM_POINT && (!shift || my >= mx);
    if (CS.drag == DRAG_CAM_SPEED) {
        float was = key_speed(w, k), to = lx_maxf(0, was - (m.y - CS.press.y) / K(CURVE_H - 20) * (CS.hi - CS.lo));
        LxVec3 dir = lx_len3(out) > 1e-4f ? out : in;
        if (lx_len3(dir) < 1e-4f) {   /* it stands still here: it will move along the line between its neighbours */
            const LxShotKey *a = &w->keys[lx_maxi(k - 1, 0)], *b = &w->keys[lx_mini(k + 1, w->count - 1)];
            dir = lx_sub3(b->v, a->v);
        }
        if (to < (CS.hi - CS.lo) * 0.03f) to = 0;   /* near enough to nothing is a stop */
        LxShotSide q = {LX_SLOPE_FREE, lx_len3(dir) > 1e-6f ? lx_scale3(lx_norm3(dir), to) : lx_v3(0, 0, 0)};
        if (to == 0) q = side_of(0);
        w->keys[k].in = w->keys[k].out = q;
    } else if (CS.drag == DRAG_CAM_IN || CS.drag == DRAG_CAM_OUT) {
        bool o = CS.drag == DRAG_CAM_OUT;
        float dx = m.x - tx(start + w->keys[k].time), dy = m.y - curve_y(r, axis_of(w->keys[k].v, CS.drag_axis));
        dx = o ? lx_maxf(dx, K(3)) : lx_minf(dx, -K(3));
        float slope = (-dy / K(CURVE_H - 20) * (CS.hi - CS.lo)) / (dx / (CS.pps * ui_scale(ED.ui)));
        LxVec3 v = o ? out : in;
        if (shift) slope = 0;
        set_axis(&v, CS.drag_axis, slope);
        LxShotSide q = {LX_SLOPE_FREE, v};
        if (o) w->keys[k].out = q; else w->keys[k].in = q;
        if (!alt) {   /* both sides turn together, so it stays smooth. Alt breaks them apart */
            LxVec3 other = o ? in : out;
            set_axis(&other, CS.drag_axis, slope);
            q.v = other;
            if (o) w->keys[k].in = q; else w->keys[k].out = q;
        }
    }
    if (upright) {
        LxVec3 v = w->keys[k].v;
        set_axis(&v, CS.drag_axis, axis_of(v, CS.drag_axis) - (m.y - CS.press.y) / K(CURVE_H - 20) * (CS.hi - CS.lo));
        if (r == LX_SHOT_ROW_LENS) v.x = lx_clampf(v.x, 8, 400);
        w->keys[k].v = v;
    }
    if (sideways) {
        float to = lx_clampf(snap_time(c, at - CS.drag_off, false) - start, 0, h->length), from = CS.drag_time;
        for (int q = 0; q < LX_SHOT_ROWS; q++) {
            if (q != r && ctrl) continue;
            int i = key_near(&h->rows[q], from, 0.006f);
            if (i < 0 || fabsf(to - from) < 1e-4f) continue;
            int there = key_near(&h->rows[q], to, 0.006f);
            if (there >= 0 && there != i) continue;   /* it may pass others, but not land on one */
            LxShotKey old = h->rows[q].keys[i];
            lx_shot_remove_key(h, q, i);
            int j = lx_shot_set_key(h, q, to, old.v);
            if (j < 0) continue;
            h->rows[q].keys[j].in = old.in;
            h->rows[q].keys[j].out = old.out;
            h->rows[q].keys[j].v = old.v;
            if (q == r) CS.cam_item = j;
        }
        CS.time = start + lx_clampf(w->keys[lx_clampi(CS.cam_item, 0, w->count - 1)].time, 0, h->length - 0.0005f);
    }
    CS.loose = false;
    touched(h);
    changed();
}

static void timeline_frame(UiNode *n) {
    LxCutscene *c = film();
    if (!c || !tab_open() || !can_edit()) { if (CS.drag >= DRAG_SCRUB && CS.drag <= DRAG_PAN) CS.drag = DRAG_NONE; return; }
    if (!CS.fitted && n->cw > 60) { CS.fitted = true; fit_timeline(); }
    UiCtx *ui = ED.ui;
    bool blocked = ui_has_modal(ui) || ui_popup_open(ui);
    bool hot = !blocked && ui_is_inside(ui, n) && (ui_is_hot(ui, n) || ui_active(ui) == n);
    LxVec2 m = lx_mouse_pos(), md = lx_mouse_delta();
    float len = lx_cutscene_length(c);
    /* lanes that don't fit scroll */
    float rows = 0;
    for (int i = 0; i < c->track_count; i++) if (shown(&c->tracks[i])) rows += lane_h() + K(3);
    if (CS.mode == MODE_SHOTS && any_keyed(c)) for (int i = 0; i < LX_SHOT_ROWS; i++) rows += row_h(i) + K(3);
    CS.vmax = lx_maxf(0, K(RULER_H) + shots_h() + K(10) + rows - n->ch);
    if (CS.show_row && CS.row_open >= 0) {   /* the row just opened comes into view, once the panel has made room */
        float low = row_y(CS.row_open) + row_h(CS.row_open) + K(6) - n->y - n->ch;
        if (low > 0) CS.vscroll += low;
        if (CS.carousel->hidden) CS.show_row = false;
    }
    CS.vscroll = lx_clampf(CS.vscroll, 0, CS.vmax);
    float wheel = hot ? lx_mouse_wheel() : 0;
    if (wheel != 0 && CS.drag == DRAG_NONE) {
        if (lx_key_down(LX_KEY_SHIFT)) CS.scroll -= wheel * 60 / CS.pps;
        else if (CS.vmax > 0 && !lx_key_down(LX_KEY_CTRL)) CS.vscroll = lx_clampf(CS.vscroll - wheel * K(30), 0, CS.vmax);
        else {
            float at = t_of(lx_maxf(m.x, lane_x()));
            CS.pps = lx_clampf(CS.pps * powf(1.15f, wheel), 2, 600);
            CS.scroll += at - t_of(lx_maxf(m.x, lane_x()));
        }
    }
    float view_s = (n->cw - K(HEAD_W)) / (CS.pps * ui_scale(ui));
    if (CS.playing && CS.time > CS.scroll + view_s * 0.95f) CS.scroll = CS.time - view_s * 0.1f;   /* turn the page */
    CS.scroll = lx_clampf(CS.scroll, 0, lx_maxf(0, len - view_s * 0.3f));

    if (hot && CS.drag == DRAG_NONE && lx_mouse_pressed(LX_MOUSE_MIDDLE)) CS.drag = DRAG_PAN;
    if (hot && CS.drag == DRAG_NONE && lx_mouse_pressed(LX_MOUSE_LEFT)) {
        CS.focused = true;
        CS.press = m;
        CS.moved = false;
        TLHit h = tl_hit(c, m);
        double now = lx_time();
        bool dbl = now - CS.last_click < 0.35;
        CS.last_click = dbl ? 0 : now;
        CS.drag = h.kind;
        CS.drag_track = h.track;
        CS.drag_item = h.item;
        LxCutTrack *t = track_at(c, h.track);
        if (h.track == CAM_TRACK) {
            if (m.x < lane_x()) { cam_head_click(c, h.row, m); CS.drag = DRAG_NONE; }
            else if (h.item >= 0) {
                pick_cam_key(c, h.shot, h.row, h.item, true);
                CS.drag = h.kind;
                CS.drag_shot = h.shot;
                CS.drag_axis = h.axis;
                CS.drag_time = c->shots[h.shot].rows[h.row].keys[h.item].time;
                CS.drag_off = t_of(m.x) - lx_cutscene_shot_start(c, h.shot) - CS.drag_time;
                memcpy(g_drag_rows, c->shots[h.shot].rows, sizeof g_drag_rows);
            } else if (dbl) {
                float when = lx_clampf(t_of(m.x), 0, len);
                int i = lx_cutscene_shot_at(c, when);
                if (i >= 0 && c->shots[i].move == LX_SHOT_KEYS) add_cam_key(c, i, h.row, roundf((when - lx_cutscene_shot_start(c, i)) * FPS) / FPS);
                CS.drag = DRAG_NONE;
            } else CS.drag = DRAG_SCRUB;
        } else if (h.track == -1) {
            if (h.item >= 0) pick_shot(h.item, false);
            else if (m.x < lane_x()) pick(SEL_FILM, -1, -1);
            if (h.kind == DRAG_NONE && m.x >= lane_x()) CS.drag = DRAG_SCRUB;
        } else if (t && m.x < lane_x()) {   /* the track's head: name, + and eye */
            float right = lane_x() - K(8);
            if (m.x > right - K(20)) { t->muted = !t->muted; changed_now(); }
            else if (m.x > right - K(44)) add_item(h.track, CS.time);
            else pick(SEL_TRACK, h.track, -1);
        } else if (t && h.item >= 0) {
            pick(t->kind == LX_TRACK_MOVE ? SEL_KEY : SEL_CLIP, h.track, h.item);
            CS.drag_off = t_of(m.x) - (t->kind == LX_TRACK_MOVE ? t->keys[h.item].time : t->clips[h.item].start);
        } else if (t && dbl) { add_item(h.track, lx_clampf(t_of(m.x), 0, len)); CS.drag = DRAG_NONE; }
        else if (t) { pick(SEL_TRACK, h.track, -1); CS.drag = DRAG_SCRUB; }
        else if (h.kind == DRAG_NONE && m.x >= lane_x()) CS.drag = DRAG_SCRUB;
    }
    if (CS.drag < DRAG_SCRUB || CS.drag > DRAG_PAN) return;
    if (!lx_mouse_down(CS.drag == DRAG_PAN ? LX_MOUSE_MIDDLE : LX_MOUSE_LEFT)) {
        if (CS.moved && CS.drag != DRAG_SCRUB && CS.drag != DRAG_PAN) changed_now();
        CS.drag = DRAG_NONE;
        CS.snap_line = -1;
        return;
    }
    if (fabsf(m.x - CS.press.x) > K(3) || (CS.drag >= DRAG_CAM_KEY && CS.drag <= DRAG_CAM_OUT && fabsf(m.y - CS.press.y) > K(3))) CS.moved = true;
    float at = t_of(m.x);
    LxCutTrack *t = track_at(c, CS.drag_track);
    switch (CS.drag) {
    case DRAG_PAN: CS.scroll = lx_maxf(0, CS.scroll - md.x / (CS.pps * ui_scale(ui))); break;
    case DRAG_SCRUB: go_to(lx_minf(at, len)); break;
    case DRAG_CAM_KEY: case DRAG_CAM_POINT: case DRAG_CAM_SPEED: case DRAG_CAM_IN: case DRAG_CAM_OUT: drag_camera(c, m, at); break;
    case DRAG_TRIM:
        if (CS.moved && CS.drag_item < c->shot_count) {
            float start = lx_cutscene_shot_start(c, CS.drag_item), end = roundf(at * FPS) / FPS;
            CS.snap_line = -1;
            if (!lx_key_down(LX_KEY_ALT) && fabsf(CS.time - at) < 7 / CS.pps && CS.time > start) CS.snap_line = end = CS.time;
            set_length(c, CS.drag_item, end - start);
            changed();
        }
        break;
    case DRAG_KEY:
        if (CS.moved && t && CS.drag_item < t->key_count) {
            LxCutKey k = t->keys[CS.drag_item];
            float to = lx_maxf(0, snap_time(c, at - CS.drag_off, true));
            if (fabsf(to - k.time) > 1e-4f) {   /* it may pass others, but not land on one */
                bool taken = false;
                for (int i = 0; i < t->key_count; i++) taken |= i != CS.drag_item && fabsf(t->keys[i].time - to) < 0.006f;
                if (!taken) {
                    lx_cutscene_remove_key(t, CS.drag_item);
                    k.time = to;
                    CS.item = CS.drag_item = lx_cutscene_set_key(t, &k);
                    changed();
                }
            }
        }
        break;
    case DRAG_CLIP: case DRAG_CLIP_START: case DRAG_CLIP_END:
        if (CS.moved && t && CS.drag_item < t->clip_count) {
            LxCutClip q = t->clips[CS.drag_item];
            float end = q.start + q.length;
            if (CS.drag == DRAG_CLIP_END) q.length = lx_maxf(0.1f, snap_time(c, at, true) - q.start);
            else if (CS.drag == DRAG_CLIP_START) { q.start = lx_clampf(snap_time(c, at, true), 0, end - 0.1f); q.length = end - q.start; }
            else q.start = lx_maxf(0, snap_time(c, at - CS.drag_off, true));
            lx_cutscene_remove_clip(t, CS.drag_item);
            CS.item = CS.drag_item = lx_cutscene_add_clip(t, &q);
            changed();
        }
        break;
    default: break;
    }
}

static void timecode(float t, char *out, size_t cap) {
    int f = (int)(t * FPS + 0.01f);
    snprintf(out, cap, "%02d:%02d:%02d", f / 1800, (f / 30) % 60, f % 30);
}

static void draw_wave(UiCtx *ui, const char *ref, float x, float y, float w, float h, float secs, uint32_t col) {
    LxSound *s = lx_asset_sound(ref);
    if (!s || !s->frame_count || w < 4) return;
    float step = K(2), x0 = lx_maxf(x, lane_x()), x1 = lx_minf(x + w, CS.timeline->x + CS.timeline->cw);
    for (float px = x0; px < x1; px += step) {
        int a = (int)((px - x) / w * secs * (float)s->sample_rate), b = (int)((px + step - x) / w * secs * (float)s->sample_rate);
        if (a >= s->frame_count) break;
        if (b > s->frame_count) b = s->frame_count;
        float peak = 0;
        int skip = lx_maxi(1, (b - a) / 48);
        for (int i = a; i < b; i += skip) peak = lx_maxf(peak, fabsf(s->samples[i]));
        float ph = lx_maxf(K(1), lx_minf(peak, 1) * h);
        ui_draw_rect(ui, px, y + (h - ph) * 0.5f, step * 0.6f, ph, col, 0);
    }
}

static void diamond(UiCtx *ui, float x, float y, float r, uint32_t col) {
    ui_draw_triangle(ui, x - r, y, x, y - r, x + r, y, col);
    ui_draw_triangle(ui, x - r, y, x + r, y, x, y + r, col);
}
static void curves_draw(LxCutscene *c, UiCtx *ui, int r, float lx0, float right) {
    const UiTheme *t = ui_theme(ui);
    float y = row_y(r) + K(28), h = K(CURVE_H), x = CS.timeline->x;
    ui_flat_begin(ui);
    ui_draw_rect(ui, lx0, y, right - lx0, h, UI_HEX(0x121316), 0);
    ui_draw_rect(ui, x, y, K(HEAD_W) - 1, h, UI_HEX(0x1c1d21), 0);
    ui_draw_rect(ui, x, y, K(3), h, UI_HEX(ROW_COL[r]), 0);
    /* Speed | Curves */
    float by = y + K(8), bx = x + K(12);
    for (int i = 0; i < 2; i++) {
        bool on = CS.values == (i == 1);
        ui_draw_rect(ui, bx + K(66) * (float)i, by, K(64), K(22), on ? t->selection : UI_HEX(0x2a2c31), K(4));
    }
    ui_flat_end(ui);
    for (int i = 0; i < 2; i++) {
        const char *s = i ? "Curves" : "Speed";
        ui_draw_text(ui, UI_FONT_SMALL, bx + K(66) * (float)i + (K(64) - ui_text_width(ui, UI_FONT_SMALL, s)) * 0.5f, by + (K(22) - ui_line_height(ui, UI_FONT_SMALL)) * 0.5f, s, t->text);
    }
    int si = curve_shot(c);
    if (CS.values && r != LX_SHOT_ROW_LENS) {
        static const char *NAMES[2][3] = {{"X", "Y   height", "Z"}, {"X   up and down", "Y   side to side", "Z   tilt"}};
        for (int a = 0; a < 3; a++) {
            float ay = by + K(32 + 24 * a);
            if (CS.only == a) { ui_flat_begin(ui); ui_draw_rect(ui, bx - K(4), ay, K(138), K(22), UI_HEX(0x2a2d35), K(4)); ui_flat_end(ui); }
            ui_draw_circle(ui, bx + K(6), ay + K(11), K(4), ui_alpha(UI_HEX(AXIS_COL[a]), axis_on(r, a) ? 1 : 0.3f), 14);
            ui_draw_text(ui, UI_FONT_SMALL, bx + K(18), ay + (K(22) - ui_line_height(ui, UI_FONT_SMALL)) * 0.5f, NAMES[r][a], axis_on(r, a) ? t->text : t->text_disabled);
        }
    } else if (!CS.values && si >= 0) {
        static const char *HINT[2] = {"Drag a point up to rush", "past it, down to stop on it"};
        for (int i = 0; i < 2; i++) ui_draw_text(ui, UI_FONT_SMALL, bx, by + K(34 + 17 * i), HINT[i], t->text_dim);
    }
    if (si < 0) {
        ui_draw_text(ui, UI_FONT_SMALL, lx0 + K(14), y + K(14), "This shot has no keyframes", t->text_dim);
        return;
    }
    const LxShot *q = &c->shots[si];
    const LxShotRow *w = &q->rows[r];
    fit_curve(q, r);
    float start = lx_cutscene_shot_start(c, si), x0 = tx(start), x1 = tx(start + q->length);
    ui_push_clip(ui, lx0, y, right - lx0, h);
    ui_flat_begin(ui);
    ui_draw_rect(ui, x0, y, x1 - x0, h, UI_RGBA(255, 255, 255, 7), 0);
    ui_flat_end(ui);
    /* a few level lines with their numbers */
    float span = CS.hi - CS.lo, step = powf(10, floorf(log10f(span / 3)));
    if (span / step > 7) step *= 2.5f;
    if (span / step > 5) step *= 2;
    static const char *UNIT[2][LX_SHOT_ROWS] = {{" m/s", "\xc2\xb0/s", " mm/s"}, {" m", "\xc2\xb0", " mm"}};
    for (int i = (int)ceilf(CS.lo / step); (float)i * step <= CS.hi && i < (int)ceilf(CS.lo / step) + 12; i++) {
        float ly = curve_y(r, (float)i * step);
        ui_draw_rect(ui, lx0, ly, right - lx0, 1, UI_RGBA(255, 255, 255, i == 0 ? 26 : 11), 0);
        char b[32];
        snprintf(b, sizeof b, "%g%s", (double)((float)i * step), UNIT[CS.values][r]);
        float bw = ui_text_width(ui, UI_FONT_SMALL, b), lh = ui_line_height(ui, UI_FONT_SMALL);   /* beside the shot if there is room, else in it */
        if (x0 - lx0 > bw + K(14)) ui_draw_text(ui, UI_FONT_SMALL, x0 - bw - K(8), ly - lh * 0.5f, b, t->text_dim);
        else ui_draw_text(ui, UI_FONT_SMALL, lx_maxf(lx0, x0) + K(5), ly - lh, b, t->text_disabled);
    }
    int from = (int)lx_maxf(x0, lx0), to = (int)lx_minf(x1, right);
    float pace = K(3);
    for (int a = 0; a < (CS.values ? 3 : 1); a++) {
        if (CS.values && !axis_on(r, a)) continue;
        uint32_t col = !CS.values || r == LX_SHOT_ROW_LENS ? UI_HEX(ROW_COL[r]) : UI_HEX(AXIS_COL[a]);
        col = ui_lerp_color(col, 0xffffffffu, 0.12f);
        float px = 0, py = 0;
        bool have = false;
        for (float sx = (float)from; sx <= (float)to + pace; sx += pace) {
            float at = lx_clampf(t_of(lx_minf(sx, (float)to)) - start, 0, q->length);
            LxVec3 per, v = lx_shot_row_at(w, at, &per);
            float cy = curve_y(r, CS.values ? axis_of(v, a) : lx_len3(per));
            if (have) ui_draw_line(ui, px, py, lx_minf(sx, (float)to), cy, K(1.8f), col);
            px = lx_minf(sx, (float)to);
            py = cy;
            have = true;
        }
        for (int k = 0; k < w->count; k++) {
            if (w->keys[k].time > q->length + 1e-3f) break;
            float kx = tx(start + w->keys[k].time), ky = curve_y(r, CS.values ? axis_of(w->keys[k].v, a) : key_speed(w, k));
            bool sel = CS.sel == SEL_SHOT && CS.item == si && CS.cam_row == r && CS.cam_item == k;
            if (sel && CS.values)
                for (int o = 0; o < 2; o++) {
                    if (o ? k + 1 >= w->count : k == 0) continue;
                    float hx, hy;
                    handle_at(q, r, k, a, o == 1, start, &hx, &hy);
                    ui_draw_line(ui, kx, ky, hx, hy, K(1.2f), UI_RGBA(255, 255, 255, 150));
                    ui_draw_circle(ui, hx, hy, K(3.5f), UI_HEX(0xffffff), 14);
                }
            ui_draw_circle(ui, kx, ky, K(sel ? 6 : 5), UI_HEX(0x121316), 18);
            ui_draw_circle(ui, kx, ky, K(sel ? 4.8f : 3.8f), sel ? UI_HEX(0xffffff) : col, 18);
        }
    }
    ui_pop_clip(ui);
}
static void camera_rows_draw(LxCutscene *c, UiCtx *ui, float lx0, float right) {
    const UiTheme *t = ui_theme(ui);
    float x = CS.timeline->x;
    for (int r = 0; r < LX_SHOT_ROWS; r++) {
        float y = row_y(r), h = K(28), cy = y + h * 0.5f;
        bool open = CS.row_open == r;
        uint32_t col = UI_HEX(ROW_COL[r]);
        ui_flat_begin(ui);
        ui_draw_rect(ui, x, y, K(HEAD_W) - 1, h, open ? UI_HEX(0x2a2d35) : UI_HEX(0x23242a), 0);
        ui_draw_rect(ui, x, y, K(3), h, col, 0);
        ui_draw_rect(ui, lx0, y, right - lx0, h, UI_RGBA(255, 255, 255, open ? 10 : 5), 0);
        ui_flat_end(ui);
        ui_draw_icon(ui, open ? UI_ICON_CHEVRON_DOWN : UI_ICON_CHEVRON_RIGHT, x + K(8), cy - K(6), K(12), t->text_dim);
        ui_draw_icon(ui, ROW_ICON[r], x + K(25), cy - K(7), K(14), col);
        ui_draw_text(ui, UI_FONT_BODY, x + K(46), y + (h - ui_line_height(ui, UI_FONT_BODY)) * 0.5f, ROW_NAME[r], t->text);
        ui_draw_icon(ui, UI_ICON_PLUS, lx0 - K(24), cy - K(6.5f), K(13), t->text_dim);
        ui_push_clip(ui, lx0, y, right - lx0, h);
        for (int i = 0; i < c->shot_count; i++) {
            const LxShot *q = &c->shots[i];
            if (q->move != LX_SHOT_KEYS) continue;
            const LxShotRow *w = &q->rows[r];
            float start = lx_cutscene_shot_start(c, i), end = tx(start + q->length);
            bool on = CS.sel == SEL_SHOT && CS.item == i;
            uint32_t fill = ui_lerp_color(col, UI_HEX(0x191a1d), on ? 0.3f : 0.6f);
            for (int k = 0; k + 1 < w->count; k++) {   /* moving: a bar. Still: a line */
                float x0 = tx(start + w->keys[k].time), x1 = lx_minf(tx(start + w->keys[k + 1].time), end);
                if (x1 <= x0) break;
                bool still = w->keys[k].out.kind == LX_SLOPE_HOLD || lx_len3(lx_sub3(w->keys[k].v, w->keys[k + 1].v)) < 1e-4f;
                ui_draw_rect(ui, x0, cy - K(still ? 0.75f : 4), x1 - x0, K(still ? 1.5f : 8), ui_alpha(fill, 0.8f), still ? 0 : K(2.5f));
            }
            for (int k = 0; k < w->count && w->keys[k].time <= q->length + 1e-3f; k++) {
                float kx = tx(start + w->keys[k].time);
                bool sel = on && CS.cam_item >= 0 && CS.cam_row == r && CS.cam_item == k;
                if (sel) diamond(ui, kx, cy, K(8.5f), t->accent_top);
                diamond(ui, kx, cy, K(6), sel ? UI_HEX(0xffffff) : ui_lerp_color(col, 0xffffffffu, on ? 0.3f : 0));
            }
        }
        ui_pop_clip(ui);
        if (open) curves_draw(c, ui, r, lx0, right);
    }
}

static void timeline_draw(UiNode *n, UiCtx *ui) {
    LxCutscene *c = film();
    const UiTheme *t = ui_theme(ui);
    if (!c) return;
    float len = lx_cutscene_length(c), lx0 = lane_x(), right = n->x + n->cw, s = ui_scale(ui);
    ui_push_clip(ui, n->x, n->y, n->cw, n->ch);
    ui_flat_begin(ui);
    ui_draw_rect(ui, n->x, n->y, n->cw, n->ch, UI_HEX(0x191a1d), 0);
    ui_draw_rect(ui, n->x, n->y, K(HEAD_W), n->ch, UI_HEX(0x1f2024), 0);
    ui_draw_rect(ui, n->x, n->y, n->cw, K(RULER_H), UI_HEX(0x202125), 0);
    float end_x = tx(len);
    if (end_x < right) ui_draw_rect(ui, lx_maxf(end_x, lx0), n->y + K(RULER_H), right - lx_maxf(end_x, lx0), n->ch, UI_RGBA(0, 0, 0, 46), 0);
    ui_flat_end(ui);

    /* ruler: a label about every 80 pixels, at a round number of seconds */
    static const float steps[] = {0.1f, 0.2f, 0.5f, 1, 2, 5, 10, 15, 30, 60, 120, 300, 600};
    float step = 600;
    for (int i = 0; i < LX_ARRAY_COUNT(steps); i++) if (steps[i] * CS.pps >= 64) { step = steps[i]; break; }
    ui_push_clip(ui, lx0, n->y, right - lx0, n->ch);
    for (int i = (int)(CS.scroll / step); i < 100000; i++) {
        float at = (float)i * step, x = tx(at);
        if (x > right) break;
        ui_draw_rect(ui, x, n->y + K(14), 1, K(10), t->border_light, 0);
        ui_draw_rect(ui, x, n->y + K(RULER_H), 1, n->ch, UI_RGBA(255, 255, 255, 9), 0);
        for (int q = 1; q < 5; q++) ui_draw_rect(ui, x + step * CS.pps * s * (float)q / 5, n->y + K(19), 1, K(5), t->border, 0);
        char b[24];
        if (step < 1) snprintf(b, sizeof b, "%.1f", (double)at);
        else snprintf(b, sizeof b, "%d:%02d", (int)at / 60, (int)at % 60);
        ui_draw_text(ui, UI_FONT_SMALL, x + K(4), n->y + K(2), b, t->text_dim);
    }

    /* tracks (under the shots, which stay put when these scroll) */
    ui_push_clip(ui, n->x, shots_y() + shots_h(), n->cw, n->ch);
    ui_pop_clip(ui);
    ui_pop_clip(ui);
    ui_push_clip(ui, n->x, shots_y() + shots_h() + K(2), n->cw, n->y + n->ch - shots_y() - shots_h());
    int rows = 0;
    for (int i = 0; i < c->track_count; i++) {
        const LxCutTrack *q = &c->tracks[i];
        if (!shown(q)) continue;
        rows++;
        float y = lane_y(c, i), h = lane_h();
        uint32_t col = UI_HEX(KIND_COL[q->kind]);
        bool on = CS.track == i && CS.sel >= SEL_TRACK, gone = false;
        if (q->kind <= LX_TRACK_ANIMATION) gone = !lx_cutscene_track_object(ED.scene, &c->tracks[i]);
        ui_flat_begin(ui);
        ui_draw_rect(ui, n->x, y, K(HEAD_W) - 1, h, on ? UI_HEX(0x2a2d35) : UI_HEX(0x23242a), 0);
        ui_draw_rect(ui, n->x, y, K(3), h, q->muted ? t->text_disabled : col, 0);
        ui_draw_rect(ui, lx0, y, right - lx0, h, on ? UI_RGBA(255, 255, 255, 11) : UI_RGBA(255, 255, 255, 5), 0);
        ui_flat_end(ui);
        ui_draw_icon(ui, gone ? UI_ICON_WARNING : KIND_ICON[q->kind], n->x + K(11), y + (h - K(15)) * 0.5f, K(15), gone ? t->warning : q->muted ? t->text_disabled : col);
        fit_text(ui, UI_FONT_BODY, n->x + K(32), y + (h - ui_line_height(ui, UI_FONT_BODY)) * 0.5f, K(HEAD_W - 32 - 54), q->object[0] ? q->object : KIND_NAME[q->kind], q->muted ? t->text_disabled : t->text, false);
        ui_draw_icon(ui, UI_ICON_PLUS, lx0 - K(48), y + (h - K(13)) * 0.5f, K(13), t->text_dim);
        ui_draw_icon(ui, q->muted ? UI_ICON_EYE_OFF : UI_ICON_EYE, lx0 - K(24), y + (h - K(14)) * 0.5f, K(14), q->muted ? t->text_disabled : t->text_dim);
        ui_push_clip(ui, lx0, y, right - lx0, h);
        uint32_t fill = q->muted ? UI_HEX(0x3a3c42) : ui_lerp_color(col, UI_HEX(0x191a1d), 0.35f);
        for (int k = 0; k + 1 < q->key_count; k++) {   /* moving between keys: a bar; standing still: a line */
            float x0 = tx(q->keys[k].time), x1 = tx(q->keys[k + 1].time);
            bool still = !memcmp(&q->keys[k].position, &q->keys[k + 1].position, sizeof(LxVec3) * 3);
            if (still) ui_draw_rect(ui, x0, y + h * 0.5f - K(0.75f), x1 - x0, K(1.5f), ui_alpha(fill, 0.8f), 0);
            else ui_draw_rect(ui, x0, y + h * 0.5f - K(5), x1 - x0, K(10), ui_alpha(fill, 0.75f), K(3));
        }
        for (int k = 0; k < q->key_count; k++) {
            float x = tx(q->keys[k].time), cy = y + h * 0.5f, r = K(7);
            bool sel = on && CS.sel == SEL_KEY && CS.item == k;
            uint32_t kc = sel ? UI_HEX(0xffffff) : q->muted ? t->text_disabled : ui_lerp_color(col, 0xffffffffu, 0.25f);
            if (sel) { ui_draw_triangle(ui, x - r - K(2.5f), cy, x, cy - r - K(2.5f), x + r + K(2.5f), cy, t->accent_top); ui_draw_triangle(ui, x - r - K(2.5f), cy, x + r + K(2.5f), cy, x, cy + r + K(2.5f), t->accent_top); }
            ui_draw_triangle(ui, x - r, cy, x, cy - r, x + r, cy, kc);
            ui_draw_triangle(ui, x - r, cy, x + r, cy, x, cy + r, kc);
        }
        for (int k = 0; k < q->clip_count; k++) {
            const LxCutClip *cl = &q->clips[k];
            float x = tx(cl->start), w = cl->length * CS.pps * s;
            bool sel = on && CS.sel == SEL_CLIP && CS.item == k;
            ui_draw_rect(ui, x, y + K(3), w, h - K(6), fill, K(4));
            if (q->kind == LX_TRACK_SOUND) draw_wave(ui, cl->text, x, y + K(5), w, h - K(10), cl->length, UI_RGBA(255, 255, 255, 60));
            char label[128];
            if (q->kind == LX_TRACK_SUBTITLE) lx_strcpy(label, sizeof label, cl->text);
            else ed_slot_name(q->kind == LX_TRACK_SOUND ? "sound" : "animation", cl->text, label, sizeof label);
            float in = lx_maxf(x, lx0);
            if (x + w - in > K(20)) fit_text(ui, UI_FONT_SMALL, in + K(8), y + (h - ui_line_height(ui, UI_FONT_SMALL)) * 0.5f, x + w - in - K(14), label, UI_HEX(0xffffff), false);
            if (sel) ui_draw_border(ui, x, y + K(3), w, h - K(6), UI_HEX(0xffffff), K(4), K(1.5f));
        }
        ui_pop_clip(ui);
    }
    if (!rows && CS.mode != MODE_SHOTS) {
        const char *hint = CS.mode == MODE_ANIMATE ? "Press Add to move an object or play a character's animation" : "Press Add for sound, music or subtitles";
        ui_draw_text(ui, UI_FONT_BODY, lx0 + K(20), shots_y() + shots_h() + K(18), hint, t->text_dim);
    } else if (CS.mode == MODE_SHOTS && any_keyed(c)) camera_rows_draw(c, ui, lx0, right);
    else if (CS.mode == MODE_SHOTS) {
        const char *how = "To animate this camera: switch on Auto Key, move along the timeline, and fly to where it should be";
        ui_draw_text(ui, UI_FONT_SMALL, lx0 + K(10), shots_y() + shots_h() + K(30), how, t->text_disabled);
        const char *hint = "Drag a shot's edge to trim it   ·   Wheel to zoom   ·   Space to play   ·   Right-drag the picture to fly the camera";
        ui_draw_text(ui, UI_FONT_SMALL, lx0 + K(10), shots_y() + shots_h() + K(12), hint, t->text_disabled);
    }
    ui_pop_clip(ui);

    /* the shots */
    float sy = shots_y(), sh = shots_h();
    ui_flat_begin(ui);
    ui_draw_rect(ui, n->x, sy, K(HEAD_W) - 1, sh, CS.sel == SEL_FILM ? UI_HEX(0x2a2d35) : UI_HEX(0x23242a), 0);
    ui_draw_rect(ui, n->x, sy, K(3), sh, COL_SHOT, 0);
    ui_flat_end(ui);
    ui_draw_icon(ui, UI_ICON_FILM, n->x + K(11), sy + (sh - K(15)) * 0.5f, K(15), ed_color_for_icon(UI_ICON_CAMERA));
    fit_text(ui, UI_FONT_BOLD, n->x + K(32), sy + (sh - ui_line_height(ui, UI_FONT_BOLD)) * 0.5f, K(HEAD_W - 40), "Shots", t->text, false);
    ui_push_clip(ui, lx0, n->y, right - lx0, n->ch);
    float start = 0;
    for (int i = 0; i < c->shot_count; i++) {
        const LxShot *q = &c->shots[i];
        float x = tx(start), w = q->length * CS.pps * s;
        start += q->length;
        if (x > right || x + w < lx0) continue;
        bool sel = CS.sel == SEL_SHOT && CS.item == i;
        ui_draw_rect(ui, x + 1, sy, w - 2, sh, sel ? t->accent_hover : COL_SHOT, K(5));
        if (CS.mode == MODE_SHOTS && w > K(20)) {   /* its picture, repeated along it */
            float ih = sh - K(20), iw = ih * 16 / 9;
            ui_push_clip(ui, lx_maxf(x + K(3), lx0), sy, lx_minf(x + w - K(3), right) - lx_maxf(x + K(3), lx0), sh);
            int count = (int)ceilf((w - K(6)) / iw);
            for (int k = 0; k < count && k < 200; k++) {
                float ix = x + K(3) + iw * (float)k;
                if (ix > right || ix + iw < lx0) continue;
                int fr = count > 1 ? (int)((float)k / (float)count * THUMB_FRAMES) : THUMB_FRAMES / 2;
                uint32_t tex = thumb_get(c, i, fr);
                if (tex) ui_draw_image(ui, tex, ix, sy + K(17), iw, ih);
            }
            ui_pop_clip(ui);
        }
        if (q->cut != LX_CUT_HARD && q->cut_time > 0) {   /* the stretch where one shot gives way to the next */
            float tw = lx_minf(q->cut_time, q->length) * CS.pps * s;
            if (q->cut == LX_CUT_FADE && i > 0) { tw *= 0.5f; ui_draw_triangle(ui, x - tw, sy, x, sy, x, sy + sh, UI_RGBA(0, 0, 0, 130)); }
            ui_draw_triangle(ui, x, sy, x + tw, sy, x, sy + sh, q->cut == LX_CUT_FADE ? UI_RGBA(0, 0, 0, 130) : UI_RGBA(255, 255, 255, 46));
        }
        float in = lx_maxf(x, lx0);
        char label[LX_NAME_MAX + 24];
        snprintf(label, sizeof label, "%s   %.1fs", q->name, (double)q->length);
        float ly = CS.mode == MODE_SHOTS ? sy + K(1) : sy + (sh - ui_line_height(ui, UI_FONT_SMALL)) * 0.5f;
        if (x + w - in > K(26)) fit_text(ui, UI_FONT_SMALL, in + K(8), ly, x + w - in - K(12), label, UI_HEX(0xffffff), false);
        if (sel) ui_draw_border(ui, x + 1, sy, w - 2, sh, UI_HEX(0xffffff), K(5), K(1.5f));
    }
    /* snapping, and the playhead over everything */
    if (CS.snap_line >= 0) ui_draw_rect(ui, tx(CS.snap_line), n->y + K(RULER_H), K(1), n->ch, t->warning, 0);
    float px = tx(CS.time);
    ui_draw_rect(ui, px - K(0.75f), n->y + K(12), K(1.5f), n->ch, UI_HEX(0xffffff), 0);
    ui_draw_rect(ui, px - K(5.5f), n->y + K(3), K(11), K(10), UI_HEX(0xffffff), K(2.5f));
    ui_draw_triangle(ui, px - K(5.5f), n->y + K(12), px + K(5.5f), n->y + K(12), px, n->y + K(18), UI_HEX(0xffffff));
    ui_pop_clip(ui);
    ui_draw_rect(ui, lx0 - 1, n->y, 1, n->ch, t->border, 0);
    ui_pop_clip(ui);
}

/* ======================================================================
 *  the Inspector
 * ====================================================================== */
static const char *MOVES[] = {"Still", "Move, start to end", "Orbit", "Keyframes"};
static const char *CUTS[] = {"Cut", "Blend", "Fade through black"};
static const char *EASES[] = {"Even", "Ease in", "Ease out", "Ease in and out", "Overshoot", "Spring", "Bounce"};
static const char *SHAPES[] = {"No bars", "Widescreen  1.85", "Cinema  2.39", "Epic  2.76", "Custom"};
static const float SHAPE_V[] = {0, 1.85f, 2.39f, 2.76f, 0};

static void write_shot(UiNode *n) {
    LX_UNUSED(n);
    LxCutscene *c = film();
    LxShot *h = sel_shot(c);
    if (!h || !can_edit()) return;
    float length = CS.shot.length;
    bool same_lens = h->a.lens_mm == h->b.lens_mm;
    CS.shot.length = h->length;
    memcpy(CS.shot.rows, h->rows, sizeof h->rows);   /* those are changed on the timeline */
    bool by_hand = memcmp(&CS.shot.a, &h->a, sizeof h->a) || memcmp(&CS.shot.b, &h->b, sizeof h->b) || CS.shot.ease != h->ease || CS.shot.orbit != h->orbit;
    if (same_lens && CS.shot.b.lens_mm == h->b.lens_mm && CS.shot.a.lens_mm != h->a.lens_mm) CS.shot.b.lens_mm = CS.shot.a.lens_mm;   /* no zoom unless asked for */
    *h = CS.shot;
    if (by_hand) touched(h);
    set_length(c, CS.item, length);
    CS.shot = *h;
    changed();
}
static void write_shot_rebuild(UiNode *n) { write_shot(n); ED.inspector_dirty = true; }
static void move_changed(UiNode *n) {
    LxShot *h = sel_shot(film());
    if (!h || !can_edit()) return;
    LxShotMove to = CS.shot.move;
    if (to != LX_SHOT_MOVE) CS.pose_b = false;
    if (to == LX_SHOT_KEYS || h->move == LX_SHOT_KEYS) {   /* the camera does what it did, written another way */
        if (to == LX_SHOT_KEYS) lx_shot_to_keys(ED.scene, h);
        else lx_shot_from_keys(h);
        h->move = to;
        touched(h);
        CS.loose = false;
        CS.cam_item = -1;
        CS.shot = *h;
        changed();
        ED.inspector_dirty = true;
        return;
    }
    if (to != h->move) touched(h);
    CS.shot.setup = h->setup;
    write_shot_rebuild(n);
}
static void write_now(UiNode *n) {   /* a number typed for the camera at the playhead */
    LX_UNUSED(n);
    LxCutscene *c = film();
    LxShot *h = sel_shot(c);
    if (!h || h->move != LX_SHOT_KEYS || current_shot(c) != CS.item || !can_edit()) return;
    key_pose(h, into_shot(c, CS.item), &CS.now, false);
    CS.loose = false;
    changed();
}
static void now_lens_btn(UiNode *n) { CS.now.lens_mm = (float)n->tag; write_now(n); }
static void aim_changed(UiNode *n) { CS.shot.look_free = !CS.look_aim; write_shot_rebuild(n); }
static void write_cam_key(UiNode *n) {
    LX_UNUSED(n);
    LxCutscene *c = film();
    LxShotKey *k = sel_cam_key(c);
    if (!k || !can_edit()) return;
    LxShot *h = sel_shot(c);
    LxShotRow *w = &h->rows[CS.cam_row];
    float to = lx_clampf(CS.cam_key.time, 0, h->length), from = k->time;
    k->v = CS.cam_key.v;
    for (int r = 0; fabsf(to - from) > 1e-4f && r < LX_SHOT_ROWS; r++) {
        int i = key_near(&h->rows[r], from, 0.006f);
        if (i < 0 || key_near(&h->rows[r], to, 0.006f) >= 0) continue;
        LxShotKey q = h->rows[r].keys[i];
        lx_shot_remove_key(h, r, i);
        i = lx_shot_set_key(h, r, to, q.v);
        if (i < 0) continue;
        h->rows[r].keys[i].in = q.in;
        h->rows[r].keys[i].out = q.out;
        if (r == CS.cam_row) CS.cam_item = i;
    }
    CS.time = lx_cutscene_shot_start(c, CS.item) + lx_minf(w->keys[CS.cam_item].time, h->length - 0.0005f);
    touched(h);
    changed();
}
static void feel_btn(UiNode *n) { feel_picked((int)n->tag); }
static void del_key_btn(UiNode *n) { LX_UNUSED(n); delete_cam_key(false); }

/* ---- the preset the shot was made with ---- */
static void film_again(bool from_here) {
    LxCutscene *c = film();
    LxShot *h = sel_shot(c);
    int preset = h ? lx_shot_preset_find(CS.shot.setup.preset) : -1;
    if (!h || preset < 0 || !can_edit()) return;
    h->setup = CS.shot.setup;
    if (from_here) h->setup.placed = false;
    film_preset(c, CS.item, preset);
    CS.shot = *h;
    changed();
}
static void setup_changed(UiNode *n) { LX_UNUSED(n); film_again(false); }
static void setup_back(UiNode *n) { LX_UNUSED(n); film_again(false); ED.inspector_dirty = true; }
static void person_changed(const char *slot, char *name, size_t cap) {
    LxEntity e = object_from_value(slot);
    if (e) unique_name(e);
    lx_strcpy(name, cap, e ? lx_entity_name(ED.scene, e) : "");
    film_again(true);
    ED.inspector_dirty = true;
}
static void subject_changed(UiNode *n) { LX_UNUSED(n); person_changed(CS.subject_slot, CS.shot.setup.subject, LX_NAME_MAX); }
static void partner_changed(UiNode *n) { LX_UNUSED(n); person_changed(CS.partner_slot, CS.shot.setup.partner, LX_NAME_MAX); }
static void subject_clear(UiNode *n) { CS.subject_slot[0] = 0; subject_changed(n); }
static void partner_clear(UiNode *n) { CS.partner_slot[0] = 0; partner_changed(n); }
static void preset_picture(UiNode *n) {
    LxShot *h = sel_shot(film());
    ed_shots_picture(n, h ? lx_shot_preset_find(h->setup.preset) : -1, n->parent && ui_is_inside(ED.ui, n->parent));
}
static void look_changed(UiNode *n) {
    LX_UNUSED(n);
    LxEntity e = object_from_value(CS.look_slot);
    if (e) unique_name(e);
    lx_strcpy(CS.shot.look_at, sizeof CS.shot.look_at, e ? lx_entity_name(ED.scene, e) : "");
    if (!e) CS.shot.follow = false;
    else if (CS.shot.follow) CS.shot.follow_from = lx_entity_world_position(ED.scene, e);
    write_shot_rebuild(n);
}
static void look_clear(UiNode *n) { CS.look_slot[0] = 0; look_changed(n); }
static void follow_changed(UiNode *n) {
    LxEntity e = CS.shot.look_at[0] ? lx_entity_find(ED.scene, CS.shot.look_at) : 0;
    if (e) CS.shot.follow_from = lx_entity_world_position(ED.scene, e);
    write_shot(n);
}
static void write_key(UiNode *n) {
    LX_UNUSED(n);
    LxCutscene *c = film();
    LxCutKey *k = sel_key(c);
    if (!k || !can_edit()) return;
    LxCutTrack *t = track_at(c, CS.track);
    CS.key.time = lx_maxf(0, CS.key.time);
    if (fabsf(k->time - CS.key.time) > 1e-4f) {
        for (int i = 0; i < t->key_count; i++) if (i != CS.item && fabsf(t->keys[i].time - CS.key.time) < 0.006f) { CS.key.time = k->time; break; }
        LxCutKey q = CS.key;
        lx_cutscene_remove_key(t, CS.item);
        CS.item = lx_cutscene_set_key(t, &q);
    } else *k = CS.key;
    changed();
}
static void write_clip(UiNode *n) {
    LX_UNUSED(n);
    LxCutscene *c = film();
    if (!sel_clip(c) || !can_edit()) return;
    LxCutTrack *t = track_at(c, CS.track);
    CS.clip.start = lx_maxf(0, CS.clip.start);
    CS.clip.length = lx_maxf(0.1f, CS.clip.length);
    LxCutClip q = CS.clip;
    lx_cutscene_remove_clip(t, CS.item);
    CS.item = lx_cutscene_add_clip(t, &q);
    changed();
}
static void write_film(UiNode *n) {
    LX_UNUSED(n);
    LxCutscene *c = film(), *f = &CS.film;
    if (!c || !can_edit()) return;
    c->film_aspect = f->film_aspect; c->bars_time = f->bars_time; c->side_bars = f->side_bars;
    c->play_on_start = f->play_on_start; c->skippable = f->skippable; c->lock_player = f->lock_player; c->hide_hud = f->hide_hud;
    c->out = f->out; c->out_time = f->out_time;
    changed();
}
static void write_film_rebuild(UiNode *n) { write_film(n); ED.inspector_dirty = true; }
static void shape_changed(UiNode *n) {
    CS.film.film_aspect = CS.shape == 4 ? 2.0f : SHAPE_V[CS.shape];
    write_film_rebuild(n);
}
static void pose_btn(UiNode *n) {
    LxCutscene *c = film();
    LxShot *h = sel_shot(c);
    if (!h) return;
    CS.pose_b = n->tag == 1;
    float start = lx_cutscene_shot_start(c, CS.item);
    go_to(CS.pose_b ? start + h->length - 0.0005f : start + 0.0005f);
    ED.inspector_dirty = true;
}
static void lens_btn(UiNode *n) {
    LxShotPose *p = edit_pose(&CS.shot);
    p->lens_mm = (float)n->tag;
    write_shot(n);
}
static void b_key(UiNode *n) { LX_UNUSED(n); if (CS.mode == MODE_SHOTS) key_camera(); else key_track(CS.track); }

static UiNode *num(UiNode *sec, const char *label, float *v, float step, float lo, float hi, void (*cb)(UiNode *), const char *tip) {
    UiNode *r = ed_prop_row(sec, label), *n = ui_number(ED.ui, r, v, step);
    n->grow = 1;
    n->h = 22;
    n->minv = lo;
    n->maxv = hi;
    n->precision = 2;
    n->on_change = cb;
    if (tip) lx_strcpy(n->tooltip, sizeof n->tooltip, tip);
    return n;
}
static UiNode *slide(UiNode *sec, const char *label, float *v, float lo, float hi, void (*cb)(UiNode *), const char *tip) {
    UiNode *r = ed_prop_row(sec, label), *n = ui_slider(ED.ui, r, v, lo, hi);
    n->grow = 1;
    n->h = 22;
    n->on_change = cb;
    if (tip) lx_strcpy(n->tooltip, sizeof n->tooltip, tip);
    return n;
}
static UiNode *drop(UiNode *sec, const char *label, int *v, const char *const *opts, int count, void (*cb)(UiNode *)) {
    UiNode *r = ed_prop_row(sec, label), *n = ui_dropdown(ED.ui, r, v, opts, count);
    n->grow = 1;
    n->h = 22;
    n->on_change = cb;
    return n;
}
static UiNode *check(UiNode *sec, const char *label, bool *v, void (*cb)(UiNode *), const char *tip) {
    UiNode *r = ed_prop_row(sec, label), *n = ui_checkbox(ED.ui, r, "", v);
    n->on_change = cb;
    if (tip) lx_strcpy(n->tooltip, sizeof n->tooltip, tip);
    return n;
}
static UiNode *btn_row(UiNode *sec) {
    UiNode *r = ui_box(ED.ui, sec, UI_ROW);
    r->h = 26;
    r->gap = 4;
    return r;
}
static UiNode *small_btn(UiNode *row, const char *text, void (*cb)(UiNode *), intptr_t tag, const char *tip) {
    UiNode *b = ui_button(ED.ui, row, text, cb);
    b->grow = 1;
    b->font = UI_FONT_SMALL;
    b->tag = tag;
    b->bg_active = ui_theme(ED.ui)->selection;
    if (tip) lx_strcpy(b->tooltip, sizeof b->tooltip, tip);
    return b;
}
static void note(UiNode *sec, const char *text) {
    UiNode *l = ui_label(ED.ui, sec, text);
    l->font = UI_FONT_SMALL;
    l->fg = ui_theme(ED.ui)->text_dim;
    l->wrap = true;
}
static UiNode *big_name(UiNode *body, UiIcon icon, uint32_t col, char *buf, int cap, void (*cb)(UiNode *)) {
    UiCtx *ui = ED.ui;
    UiNode *head = ui_box(ui, body, UI_ROW);
    head->h = 42;
    ui_pad(head, 12, 7, 10, 7);
    head->gap = 8;
    head->cross_align = UI_ALIGN_CENTER;
    UiNode *ic = ui_label(ui, head, "");
    ic->icon = icon;
    ic->icon_color = col;
    ic->icon_size = 20;
    ic->w = 24;
    if (buf) {
        UiNode *tf = ui_textfield(ui, head, buf, cap);
        tf->grow = 1;
        tf->h = 28;
        tf->font = UI_FONT_BOLD;
        tf->on_change = cb;
        return tf;
    }
    return head;
}

static bool g_o_preset = true, g_o_shot = true, g_o_cam = true, g_o_look = true, g_o_cut = true, g_o_bars = true, g_o_play = true, g_o_item = true;

static void no_preset_draw(UiNode *n, UiCtx *ui) { ui_draw_icon(ui, UI_ICON_CAMERA, n->x + (n->cw - K(26)) * 0.5f, n->y + (n->ch - K(26)) * 0.5f, K(26), ui_theme(ui)->text_disabled); }
static void preset_section(UiNode *sec, LxShot *h) {
    UiCtx *ui = ED.ui;
    const UiTheme *th = ui_theme(ui);
    LxShotSetup *u = &CS.shot.setup;
    int preset = lx_shot_preset_find(u->preset);
    UiNode *top = ui_box(ui, sec, UI_ROW);
    top->h = 72;
    top->gap = 10;
    top->radius = 6;
    top->bg = th->field;
    top->bg_hover = th->field_hover;
    top->border = th->border;
    top->cross_align = UI_ALIGN_CENTER;
    ui_pad(top, 4, 4, 8, 4);
    top->on_click = b_library;
    lx_strcpy(top->tooltip, sizeof top->tooltip, "Choose from the shot library");
    UiNode *img = ui_image(ui, top, 0);
    img->w = 112;
    img->h = 63;
    img->bg = UI_HEX(0x1a1b1e);
    if (preset >= 0) img->on_frame = preset_picture;
    else img->on_draw = no_preset_draw;
    UiNode *txt = ui_box(ui, top, UI_COL);
    txt->grow = 1;
    txt->gap = 3;
    UiNode *nm = ui_label(ui, txt, preset >= 0 ? u->preset : "Your Own Shot");
    nm->font = UI_FONT_BOLD;
    nm->h = 20;
    nm->clip = true;
    UiNode *hint = ui_label(ui, txt, "");
    if (u->changed && preset >= 0) ui_set_text(hint, "Changed by hand");
    else ui_set_text(hint, "Click for %d film shots", lx_shot_preset_count());
    hint->font = UI_FONT_SMALL;
    hint->fg = th->text_dim;
    hint->h = 16;
    hint->clip = true;
    if (preset < 0) return;
    if (u->subject[0]) snprintf(CS.subject_slot, sizeof CS.subject_slot, "name:%s", u->subject); else CS.subject_slot[0] = 0;
    if (u->partner[0]) snprintf(CS.partner_slot, sizeof CS.partner_slot, "name:%s", u->partner); else CS.partner_slot[0] = 0;
    bool two = lx_shot_preset_people(preset) == 2;
    UiNode *r = ed_prop_row(sec, "Films"), *sl = ed_slot(r, CS.subject_slot, sizeof CS.subject_slot, "object");
    sl->on_change = subject_changed;
    lx_strcpy(sl->tooltip, sizeof sl->tooltip, "Who or what the shot is of. None: the spot that was in the middle of the picture");
    UiNode *x = ui_icon_button(ui, r, UI_ICON_CLOSE, "Film what is in the middle of the picture", subject_clear);
    x->w = x->h = 22;
    x->disabled = !u->subject[0];
    UiNode *r2 = ed_prop_row(sec, "With"), *s2 = ed_slot(r2, CS.partner_slot, sizeof CS.partner_slot, "object");
    s2->on_change = partner_changed;
    UiNode *x2 = ui_icon_button(ui, r2, UI_ICON_CLOSE, "Nobody: a spot in front of the subject", partner_clear);
    x2->w = x2->h = 22;
    x2->disabled = !u->partner[0];
    if (!two) { s2->disabled = x2->disabled = true; lx_strcpy(s2->tooltip, sizeof s2->tooltip, "Only conversation shots have a second person"); }
    UiNode *d = slide(sec, "Distance", &u->size, 0.4f, 3, setup_changed, "1 is as designed. Larger takes in more around them");
    UiNode *tn = slide(sec, "Turn", &u->turn, -180, 180, setup_changed, "From further round the subject, in degrees");
    tn->precision = 0;
    UiNode *f = check(sec, "Mirror", &u->flip, setup_changed, "Left becomes right");
    if (two) { tn->disabled = true; lx_strcpy(tn->tooltip, sizeof tn->tooltip, "Where the two people stand decides this"); }
    if (u->changed) {
        UiNode *all[] = {d, tn, f};
        for (int i = 0; i < 3; i++) { all[i]->disabled = true; lx_strcpy(all[i]->tooltip, sizeof all[i]->tooltip, "You changed this shot by hand. Put the preset back to use these"); }
        UiNode *b = ui_button(ui, sec, "Put the Preset Back", setup_back);
        b->icon = UI_ICON_UNDO;
        b->h = 26;
        lx_strcpy(b->tooltip, sizeof b->tooltip, "Your own changes to this camera are lost (Undo brings them back)");
    }
    LX_UNUSED(h);
}

static void inspect_shot(UiNode *body, LxShot *h) {
    UiCtx *ui = ED.ui;
    CS.shot = *h;
    if (h->look_at[0]) snprintf(CS.look_slot, sizeof CS.look_slot, "name:%s", h->look_at);
    else CS.look_slot[0] = 0;
    big_name(body, UI_ICON_CAMERA, ed_color_for_icon(UI_ICON_CAMERA), CS.shot.name, sizeof CS.shot.name, write_shot);
    UiNode *sec = ed_section(body, UI_ICON_TILES, "Shot Preset", &g_o_preset, NULL);
    preset_section(sec, h);
    LxShotKey *ck = sel_cam_key(film());
    if (ck) {
        CS.cam_key = *ck;
        sec = ed_section(body, UI_ICON_KEY, "Keyframe", &g_o_item, NULL);
        num(sec, "Time", &CS.cam_key.time, 0.02f, 0, 3600, write_cam_key, "Seconds into the shot");
        if (CS.cam_row == LX_SHOT_ROW_LENS) num(sec, "Lens (mm)", &CS.cam_key.v.x, 0.5f, 8, 400, write_cam_key, NULL);
        else ed_vec3_row(sec, ROW_NAME[CS.cam_row], &CS.cam_key.v.x, CS.cam_row ? 0.5f : 0.05f, write_cam_key);
        for (int i = 0; i < FEELS; i += 4) {
            UiNode *fr = btn_row(sec);
            for (int k = i; k < i + 4; k++) small_btn(fr, FEEL[k], feel_btn, k, FEEL_TIP[k]);
        }
        UiNode *del = ui_button(ui, sec, "Delete Keyframe", del_key_btn);
        del->icon = UI_ICON_TRASH;
        del->h = 26;
    }
    sec = ed_section(body, UI_ICON_FILM, "Shot", &g_o_shot, NULL);
    num(sec, "Length", &CS.shot.length, 0.05f, 0.1f, 3600, write_shot, "Seconds. What comes after moves along with it");
    drop(sec, "Camera", (int *)&CS.shot.move, MOVES, 4, move_changed);
    if (h->move == LX_SHOT_MOVE || h->move == LX_SHOT_ORBIT) drop(sec, "Easing", &CS.shot.ease, EASES, 7, write_shot);
    if (h->move == LX_SHOT_ORBIT) num(sec, "Degrees", &CS.shot.orbit, 1, -3600, 3600, write_shot, "How far round it goes; negative goes the other way");
    slide(sec, "Handheld", &CS.shot.shake, 0, 1, write_shot, "A little life in the camera, as if somebody were holding it");
    UiNode *q;

    sec = ed_section(body, UI_ICON_CAMERA, "Lens and Position", &g_o_cam, NULL);
    if (h->move == LX_SHOT_MOVE) {
        q = btn_row(sec);
        small_btn(q, "Start", pose_btn, 0, "Set where the camera starts")->selected = !CS.pose_b;
        small_btn(q, "End", pose_btn, 1, "Set where the camera ends up")->selected = CS.pose_b;
    }
    bool keys = h->move == LX_SHOT_KEYS;
    if (keys) note(sec, "At the playhead. Changing a number makes a keyframe there.");
    void (*put)(UiNode *) = keys ? write_now : write_shot;
    LxShotPose *p = keys ? &CS.now : edit_pose(&CS.shot);
    UiNode *ln = slide(sec, "Lens (mm)", &p->lens_mm, 12, 200, put, "Wide lenses take in more; long ones bring things close");
    ln->precision = 0;
    q = btn_row(sec);
    static const int lenses[] = {24, 35, 50, 85, 135};
    for (int i = 0; i < 5; i++) { char b[8]; snprintf(b, sizeof b, "%d", lenses[i]); small_btn(q, b, keys ? now_lens_btn : lens_btn, lenses[i], NULL); }
    if (h->move == LX_SHOT_ORBIT) slide(sec, "Lens at End", &CS.shot.b.lens_mm, 12, 200, write_shot, NULL)->precision = 0;
    ed_vec3_row(sec, "Position", &p->position.x, 0.05f, put);
    UiNode *rr = ed_vec3_row(sec, "Rotation", &p->euler.x, 0.5f, put);
    if (h->look_at[0] && !h->look_free) {   /* safeguard: aimed by Look At, except for the tilt */
        UiNode *x = rr->first->next, *y = x ? x->next : NULL;
        if (x) { x->disabled = true; lx_strcpy(x->tooltip, sizeof x->tooltip, "Look At aims this shot. Z still tilts it"); }
        if (y) { y->disabled = true; lx_strcpy(y->tooltip, sizeof y->tooltip, "Look At aims this shot. Z still tilts it"); }
    }
    UiNode *fv = ui_button(ui, sec, "Film From the Scene View", m_from_view);
    fv->icon = UI_ICON_VIEWPORT;
    fv->h = 26;
    lx_strcpy(fv->tooltip, sizeof fv->tooltip, "Put this camera where the Scene view's is");

    sec = ed_section(body, UI_ICON_FOCUS, "Look At", &g_o_look, NULL);
    UiNode *r = ed_prop_row(sec, "Object");
    UiNode *sl = ed_slot(r, CS.look_slot, sizeof CS.look_slot, "object");
    sl->on_change = look_changed;
    UiNode *cl = ui_icon_button(ui, r, UI_ICON_CLOSE, "Look freely", look_clear);
    cl->w = cl->h = 22;
    cl->disabled = !h->look_at[0];
    UiNode *off = ed_vec3_row(sec, "Offset", &CS.shot.look_offset.x, 0.05f, write_shot);
    CS.look_aim = !h->look_free;
    UiNode *am = check(sec, "Aim At It", &CS.look_aim, aim_changed, "Keeps it in the middle of the picture. Off: the camera aims by its own rotation, and can still travel with it");
    UiNode *fo = check(sec, "Travel With It", &CS.shot.follow, follow_changed, "The camera keeps its distance as the object moves");
    if (!h->look_at[0]) {
        for (UiNode *x = off->first; x; x = x->next) x->disabled = true;
        fo->disabled = am->disabled = true;
        lx_strcpy(fo->tooltip, sizeof fo->tooltip, "Choose an object to look at first");
    } else if (!lx_entity_find(ED.scene, h->look_at)) note(sec, "That object isn't in this scene any more.");

    sec = ed_section(body, UI_ICON_LAYERS, CS.item ? "From the Shot Before" : "Opening", &g_o_cut, NULL);
    drop(sec, "Transition", (int *)&CS.shot.cut, CUTS, 3, write_shot_rebuild);
    UiNode *ct = num(sec, "Seconds", &CS.shot.cut_time, 0.05f, 0, 30, write_shot, NULL);
    if (h->cut == LX_CUT_HARD) { ct->disabled = true; lx_strcpy(ct->tooltip, sizeof ct->tooltip, "A cut takes no time"); }
    if (!CS.item && h->cut == LX_CUT_BLEND) note(sec, "In the game, the film begins by travelling from the player's camera.");
}

static void inspect_film(UiNode *body, LxCutscene *c) {
    CS.film = *c;
    CS.shape = 4;
    for (int i = 0; i < 4; i++) if (fabsf(c->film_aspect - SHAPE_V[i]) < 0.004f) CS.shape = i;
    UiNode *head = big_name(body, UI_ICON_FILM, ed_color_for_icon(UI_ICON_FILM), NULL, 0, NULL);
    UiNode *l = ui_label(ED.ui, head, lx_entity_name(ED.scene, CS.obj));
    l->font = UI_FONT_BOLD;
    l->grow = 1;
    ed_cutscene_settings(body);
}

/* the black bars and how the film plays: here, and on the object's own Inspector */
static void settings_sections(UiNode *body, LxCutscene *c) {
    UiNode *sec = ed_section(body, UI_ICON_RENDER, "Black Bars", &g_o_bars, NULL);
    drop(sec, "Picture", &CS.shape, SHAPES, 5, shape_changed);
    UiNode *a = slide(sec, "Width to Height", &CS.film.film_aspect, 1.2f, 3.5f, write_film, "Larger numbers make thicker bars");
    UiNode *b = num(sec, "Slide In", &CS.film.bars_time, 0.05f, 0, 10, write_film, "Seconds the bars take to arrive, and to leave. 0 = always there");
    UiNode *s = check(sec, "Bars at the Sides", &CS.film.side_bars, write_film, "On a screen wider than the film, put bars at the sides. Off: it fills the screen");
    if (CS.shape != 4) { a->disabled = true; lx_strcpy(a->tooltip, sizeof a->tooltip, "Choose Custom to set your own"); }
    if (c->film_aspect <= 0) b->disabled = s->disabled = true;
    sec = ed_section(body, UI_ICON_PLAY, "In the Game", &g_o_play, NULL);
    check(sec, "Play On Start", &CS.film.play_on_start, write_film, "Plays as soon as the scene begins. Otherwise use Play Cutscene in a State Graph, or lx_cutscene_play in a script");
    check(sec, "Can Be Skipped", &CS.film.skippable, write_film, "By holding Space, Enter, Esc, a gamepad button or a finger");
    check(sec, "Hold the Player", &CS.film.lock_player, write_film, "The player's controls do nothing until it ends");
    check(sec, "Hide the HUD", &CS.film.hide_hud, write_film, "The game's own UI is left out of the picture");
    drop(sec, "Ending", (int *)&CS.film.out, CUTS, 3, write_film_rebuild);
    UiNode *o = num(sec, "Seconds", &CS.film.out_time, 0.05f, 0, 30, write_film, "How long it takes to give the picture back to the game");
    if (c->out == LX_CUT_HARD) o->disabled = true;
}
void ed_cutscene_settings(UiNode *body) { LxCutscene *c = film(); if (c) settings_sections(body, c); }

static void inspect_track(UiNode *body, LxCutscene *c) {
    LxCutTrack *t = track_at(c, CS.track);
    UiNode *head = big_name(body, KIND_ICON[t->kind], UI_HEX(KIND_COL[t->kind]), NULL, 0, NULL);
    UiNode *l = ui_label(ED.ui, head, t->object[0] ? t->object : KIND_NAME[t->kind]);
    l->font = UI_FONT_BOLD;
    l->grow = 1;
    LxCutKey *k = sel_key(c);
    LxCutClip *q = sel_clip(c);
    if (k) {
        CS.key = *k;
        UiNode *sec = ed_section(body, UI_ICON_KEY, "Key", &g_o_item, NULL);
        num(sec, "Time", &CS.key.time, 0.05f, 0, 36000, write_key, "Seconds into the film");
        UiNode *e = drop(sec, "Getting Here", &CS.key.ease, EASES, 7, write_key);
        if (CS.item == 0) { e->disabled = true; lx_strcpy(e->tooltip, sizeof e->tooltip, "The first key is where it starts"); }
        ed_vec3_row(sec, "Position", &CS.key.position.x, 0.05f, write_key);
        ed_vec3_row(sec, "Rotation", &CS.key.euler.x, 0.5f, write_key);
        ed_vec3_row(sec, "Scale", &CS.key.scale.x, 0.02f, write_key);
    } else if (q) {
        CS.clip = *q;
        UiNode *sec = ed_section(body, KIND_ICON[t->kind], t->kind == LX_TRACK_SUBTITLE ? "Line" : "Clip", &g_o_item, NULL);
        if (t->kind == LX_TRACK_SUBTITLE) {
            UiNode *tf = ui_textfield(ED.ui, sec, CS.clip.text, sizeof CS.clip.text);
            tf->h = 28;
            tf->on_change = write_clip;
        } else {
            UiNode *r = ed_prop_row(sec, t->kind == LX_TRACK_SOUND ? "Sound" : "Animation");
            UiNode *sl = ed_slot(r, CS.clip.text, sizeof CS.clip.text, t->kind == LX_TRACK_SOUND ? "sound" : "animation");
            LxEntity e = t->kind == LX_TRACK_ANIMATION ? lx_cutscene_track_object(ED.scene, t) : 0, a = e ? lx_find_animator(ED.scene, e) : 0;
            if (a) ed_slot_set_context(sl, lx_get_animator(ED.scene, a)->model);
            sl->on_change = write_clip;
        }
        num(sec, "Start", &CS.clip.start, 0.05f, 0, 36000, write_clip, "Seconds into the film");
        num(sec, "Length", &CS.clip.length, 0.05f, 0.1f, 36000, write_clip, NULL);
        if (t->kind == LX_TRACK_SOUND) slide(sec, "Volume", &CS.clip.volume, 0, 2, write_clip, NULL);
        if (t->kind == LX_TRACK_ANIMATION) {
            num(sec, "Speed", &CS.clip.speed, 0.02f, 0.05f, 10, write_clip, "1 is normal");
            num(sec, "Blend In", &CS.clip.fade, 0.02f, 0, 5, write_clip, "Seconds to ease out of what the character was doing (seen in the game)");
        }
    }
    if (t->kind == LX_TRACK_MOVE) {
        LxEntity e = lx_cutscene_track_object(ED.scene, t);
        LxMeshRenderer *mr = e ? lx_get_mesh(ED.scene, e) : NULL;
        UiNode *box = ui_box(ED.ui, body, UI_COL);
        ui_pad(box, 12, 8, 10, 8);
        box->gap = 6;
        UiNode *b = ui_button(ED.ui, box, "Add Key at the Playhead", b_key);
        b->icon = UI_ICON_KEY;
        b->h = 28;
        b->disabled = !e;
        if (!e) note(box, "That object isn't in this scene any more.");
        else note(box, "Or drag the object's arrows in the picture: that makes a key by itself.");
        if (mr && mr->static_geometry) note(box, "This object is Static, so its light and shadow are baked where it stands. Turn Static off to move it.");
    }
}

/* the Inspector shows the film while its workspace is open; false = not ours to fill */
bool ed_cutscene_inspector(UiNode *body) {
    if (!tab_open()) return false;
    LxCutscene *c = film();
    if (!c || !can_edit()) return true;
    if (sel_shot(c)) inspect_shot(body, sel_shot(c));
    else if (CS.sel >= SEL_TRACK && track_at(c, CS.track)) inspect_track(body, c);
    else inspect_film(body, c);
    return true;
}
bool ed_cutscene_has_inspector(void) { return tab_open(); }
bool ed_cutscene_flying(void) { return CS.nav != 0; }

/* the Cutscene section on an object */
static void open_btn(UiNode *n) { LX_UNUSED(n); ed_cutscene_open(ED.inspector_entity); }
void ed_cutscene_section(UiNode *sec, LxEntity e) {
    LxCutscene *c = lx_get_cutscene(ED.scene, e);
    if (!c) return;
    char b[96];
    snprintf(b, sizeof b, "%d shot%s   ·   %.1f seconds", c->shot_count, c->shot_count == 1 ? "" : "s", (double)lx_cutscene_length(c));
    note(sec, b);
    UiNode *o = ui_button(ED.ui, sec, "Open in the Cutscene Editor", open_btn);
    o->icon = UI_ICON_FILM;
    o->h = 30;
    o->bg = ui_theme(ED.ui)->accent;
    o->bg_hover = ui_theme(ED.ui)->accent_hover;
    o->fg = o->icon_color = ui_theme(ED.ui)->accent_text;
    UiNode *r = ed_prop_row(sec, "Play On Start"), *k = ui_checkbox(ED.ui, r, "", &c->play_on_start);
    k->on_change = ed_field_changed;
    if (!lx_cutscene_camera(ED.scene, e)) note(sec, "It has no camera of its own, so one is made while it plays. Create > Cutscene makes one with a camera.");
}

/* fields show what dragging and flying change, as they change it */
static void refresh_copies(LxCutscene *c) {
    if (ui_wants_keyboard(ED.ui)) return;   /* somebody is typing in one */
    if (sel_shot(c)) {
        static bool was_changed;
        LxShot *h = sel_shot(c);
        CS.shot = *h;
        if (h->move == LX_SHOT_KEYS) CS.now = CS.loose || CS.rec ? CS.work : lx_shot_pose(h, lx_clampf(CS.time - lx_cutscene_shot_start(c, CS.item), 0, h->length));
        if (sel_cam_key(c)) CS.cam_key = *sel_cam_key(c);
        if (h->setup.changed != was_changed) { was_changed = h->setup.changed; ED.inspector_dirty = true; }
    }
    else if (sel_key(c)) CS.key = *sel_key(c);
    else if (sel_clip(c)) CS.clip = *sel_clip(c);
}

/* ======================================================================
 *  the panel
 * ====================================================================== */
static void b_play(UiNode *n) { LX_UNUSED(n); toggle_play(); }
static void b_step(UiNode *n) {
    LxCutscene *c = film();
    if (!c || !c->shot_count) return;
    int i = current_shot(c);
    if (n->tag < 0 && CS.time - lx_cutscene_shot_start(c, i) > 0.3f) pick_shot(i, true);   /* back: first to its own start */
    else pick_shot(lx_maxi(0, i + (int)n->tag < c->shot_count ? i + (int)n->tag : c->shot_count - 1), true);
}
static void b_loop(UiNode *n) { LX_UNUSED(n); CS.loop = !CS.loop; }
static void b_guides(UiNode *n) { LX_UNUSED(n); CS.guides = !CS.guides; }
static void b_cinema(UiNode *n) { LX_UNUSED(n); CS.cinema = !CS.cinema; }
static void b_fit(UiNode *n) { LX_UNUSED(n); fit_timeline(); }
static void b_film(UiNode *n) { LX_UNUSED(n); pick(SEL_FILM, -1, -1); }
static void b_mode(UiNode *n) {
    CS.mode = (int)n->tag;
    CS.vscroll = 0;
    LxCutscene *c = film();
    LxCutTrack *t = track_at(c, CS.track);
    if (CS.sel >= SEL_TRACK && t && !shown(t)) { int i = c->shot_count ? current_shot(c) : -1; if (i >= 0) pick(SEL_SHOT, -1, i); else pick(SEL_FILM, -1, -1); }
    if (CS.mode == MODE_ANIMATE && ED.gizmo != ED_GIZMO_ROTATE) ED.gizmo = ED_GIZMO_MOVE;
}
static void b_auto(UiNode *n) { LX_UNUSED(n); auto_key(!CS.auto_key); }
static void b_rec(UiNode *n) { LX_UNUSED(n); if (CS.rec) stop_playing(); else start_recording(); }
static void b_ghost(UiNode *n) { LX_UNUSED(n); CS.ghost = !CS.ghost; }
static void m_kind(UiNode *n) { add_track((int)n->tag); }
static void m_shot(UiNode *n) { add_shot(n->tag ? -1 : current_shot(film()) + 1, n->tag == 1); }
static void b_add(UiNode *n) {
    LxCutscene *c = film();
    if (!c || !can_edit()) return;
    UiNode *p = ui_popup(ED.ui, n->x, n->y + n->ch + 2, 250), *it;
    if (CS.mode == MODE_SHOTS) {
        it = mitem(p, "Shot From This Picture", "N", UI_ICON_CAMERA, m_shot);
        it->disabled = !c->shot_count;
        it = mitem(p, "Shot From the Scene View", NULL, UI_ICON_VIEWPORT, m_shot);
        it->tag = 1;
        ui_menu_separator(ED.ui, p);
        mitem(p, "Shot From the Library...", NULL, UI_ICON_FILM, m_library_new);
        return;
    }
    static const char *names[4] = {"Move an Object...", "Character Animation...", "Sound or Music...", "Subtitles"};
    int first = CS.mode == MODE_ANIMATE ? 0 : 2;
    for (int k = first; k < first + 2; k++) {
        it = mitem(p, names[k], NULL, KIND_ICON[k], m_kind);
        it->icon_color = UI_HEX(KIND_COL[k]);
        it->tag = k;
    }
}

/* renaming an object renames it in the films that use it */
static void follow_renames(void) {
    for (int i = 0; i < lx_scene_entity_count(ED.scene); i++) {
        LxCutscene *c = lx_get_cutscene(ED.scene, lx_scene_entity_at(ED.scene, i));
        if (!c) continue;
        for (int k = 0; k < c->track_count; k++) {
            LxCutTrack *t = &c->tracks[k];
            if (t->kind > LX_TRACK_ANIMATION) continue;
            LxEntity e = lx_cutscene_track_object(ED.scene, t);
            const char *now = e ? lx_entity_name(ED.scene, e) : "";
            if (!now[0] || !strcmp(now, t->object)) continue;
            for (int s = 0; s < c->shot_count; s++) if (!strcmp(c->shots[s].look_at, t->object)) lx_strcpy(c->shots[s].look_at, LX_NAME_MAX, now);
            lx_strcpy(t->object, sizeof t->object, now);
        }
    }
}

static void find_film(void) {
    if (CS.gen != ED.scene_gen) {   /* undo, Stop, another scene: the objects are new ones */
        CS.gen = ED.scene_gen;
        LxEntity e = CS.obj_name[0] ? lx_entity_find(ED.scene, CS.obj_name) : 0;
        CS.obj = e && lx_get_cutscene(ED.scene, e) ? e : 0;
        CS.axis = -1;
        CS.nav = 0;
        if (CS.drag != DRAG_SCRUB && CS.drag != DRAG_PAN) CS.drag = DRAG_NONE;
        if (CS.rec) { CS.rec = false; stop_playing(); }
        CS.loose = CS.nav_keys = false;
        ED.inspector_dirty = true;
    }
    if (CS.obj && !film()) { CS.obj = 0; ED.inspector_dirty = true; }
    if (CS.obj) lx_strcpy(CS.obj_name, sizeof CS.obj_name, lx_entity_name(ED.scene, CS.obj));
    if (!CS.obj) {
        LxEntity e = 0;
        if (ED.selected && lx_get_cutscene(ED.scene, ED.selected)) e = ED.selected;
        for (int i = 0; !e && i < lx_scene_entity_count(ED.scene); i++) if (lx_get_cutscene(ED.scene, lx_scene_entity_at(ED.scene, i))) e = lx_scene_entity_at(ED.scene, i);
        if (e) open_object(e);
    }
    LxCutscene *c = film();
    if (!c) return;
    if (CS.cam_item >= 0 && !sel_cam_key(c)) { CS.cam_item = -1; ED.inspector_dirty = true; }
    /* what was picked may have gone with an undo */
    if (CS.sel == SEL_SHOT && !sel_shot(c)) pick(c->shot_count ? SEL_SHOT : SEL_FILM, -1, c->shot_count - 1);
    if (CS.sel >= SEL_TRACK && !track_at(c, CS.track)) pick(SEL_FILM, -1, -1);
    if ((CS.sel == SEL_KEY && !sel_key(c)) || (CS.sel == SEL_CLIP && !sel_clip(c))) pick(SEL_TRACK, CS.track, -1);
    CS.time = lx_clampf(CS.time, 0, lx_cutscene_length(c));
}

/* the rest of the editor makes room */
static void arrange(void) {
    bool open = tab_open();
    if (open != CS.was_open) {
        CS.was_open = open;
        ED.inspector_dirty = true;
        if (!open) { stop_playing(); CS.cinema = false; CS.focused = false; }
        else CS.focused = true;
    }
    bool cinema = open && CS.cinema;
    if (ED.hierarchy) ED.hierarchy->hidden = open;
    if (ED.bottom_tabs) ED.bottom_tabs->hidden = open;
    if (ED.inspector_tabs) ED.inspector_tabs->hidden = cinema;
    if (ED.toolbar) ED.toolbar->hidden = cinema;
    if (ED.status) ED.status->hidden = cinema;
}

static void panel_frame(UiNode *n) {
    LX_UNUSED(n);
    arrange();
    if (!ED.scene) return;
    if (ED.play == ED_EDIT) follow_renames();
    if (!tab_open()) return;
    find_film();
    LxCutscene *c = film();
    CS.empty->hidden = c != NULL;
    CS.body->hidden = c == NULL;
    CS.lower->hidden = c == NULL || CS.cinema;
    if (!c) return;
    if (!can_edit()) stop_playing();
    if (CS.playing) {
        float before = CS.time, len = lx_cutscene_length(c);
        if (CS.rec) {
            record_sample(c);
            float end = lx_cutscene_shot_start(c, CS.rec_shot) + c->shots[CS.rec_shot].length;
            if (CS.time + ED.dt >= end) {   /* the shot is over, and so is the take */
                CS.time = end - 0.0005f;
                record_sample(c);
                stop_playing();
                len = 1e9f;
            }
        }
        if (CS.playing) CS.time += ED.dt;
        if (!CS.playing) {}
        else if (CS.time >= len) {
            if (CS.loop) { lx_audio_film_stop(); CS.time = 0; lx_cutscene_sounds(c, 0, 0, true); }
            else { CS.time = len; stop_playing(); }
        } else lx_cutscene_sounds(c, before, CS.time, false);
        int i = current_shot(c);
        if (CS.sel == SEL_SHOT && CS.item != i && i >= 0) pick(SEL_SHOT, -1, i);
    }
    refresh_copies(c);
    char a[24], b[24];
    timecode(CS.time, a, sizeof a);
    timecode(lx_cutscene_length(c), b, sizeof b);
    ui_set_text(CS.timecode, "%s  /  %s", a, b);
    CS.play_btn->icon = CS.playing ? UI_ICON_PAUSE : UI_ICON_PLAY;
    ui_set_text(CS.name_btn, "%s", CS.obj_name);
    LxCutTrack *t = track_at(c, CS.track);
    bool shots = CS.mode == MODE_SHOTS;
    CS.carousel->hidden = shots && CS.row_open >= 0 && any_keyed(c);   /* open curves take its place: the shots are on the timeline as well */
    CS.key_btn->hidden = CS.mode == MODE_FINISH;
    CS.key_btn->disabled = shots ? !c->shot_count || CS.rec : !t || t->kind != LX_TRACK_MOVE;
    CS.auto_btn->hidden = CS.rec_btn->hidden = !shots;
    CS.auto_btn->disabled = CS.rec_btn->disabled = !c->shot_count;
    CS.auto_btn->selected = CS.auto_key;
    CS.auto_btn->icon_color = CS.auto_key ? COL_REC : ui_theme(ED.ui)->text_dim;
    CS.rec_btn->selected = CS.rec;
    ui_set_text(CS.rec_btn, "%s", CS.rec ? "Finish" : "Record");
    CS.rec_btn->icon = CS.rec ? UI_ICON_STOP : UI_ICON_SPHERE;
}
static void toggles_frame(UiNode *row) {   /* buttons that stay down */
    for (UiNode *b = row->first; b; b = b->next) {
        if (b->on_click == b_mode) b->selected = (int)b->tag == CS.mode;
        else if (b->on_click == b_loop) b->selected = CS.loop;
        else if (b->on_click == b_guides) b->selected = CS.guides;
        else if (b->on_click == b_ghost) b->selected = CS.ghost;
        else if (b->on_click == b_film) b->selected = CS.sel == SEL_FILM;
    }
}

bool ed_cutscene_keys(void) {
    if (!tab_open() || ED.play != ED_EDIT) return false;
    LxCutscene *c = film();
    bool ctrl = lx_key_down(LX_KEY_CTRL);
    if (!c) return false;
    if (ctrl) {
        if (lx_key_pressed(LX_KEY_D)) { duplicate_selected(); return true; }
        return false;   /* save, undo, play: the editor's */
    }
    if (CS.rec && (lx_key_pressed(LX_KEY_SPACE) || lx_key_pressed(LX_KEY_ESCAPE))) { stop_playing(); return true; }
    if (CS.nav || lx_mouse_down(LX_MOUSE_RIGHT)) return true;   /* flying: W, A, S, D are the camera's */
    if (lx_key_pressed(LX_KEY_ESCAPE) && CS.cinema) CS.cinema = false;
    if (lx_key_pressed(LX_KEY_F11)) CS.cinema = !CS.cinema;
    if (lx_key_pressed(LX_KEY_SPACE)) toggle_play();
    if (lx_key_pressed(LX_KEY_LEFT)) go_to(CS.time - 1 / FPS);
    if (lx_key_pressed(LX_KEY_RIGHT)) go_to(CS.time + 1 / FPS);
    if (lx_key_pressed(LX_KEY_HOME)) go_to(0);
    if (lx_key_pressed(LX_KEY_END)) go_to(lx_cutscene_length(c));
    int i = current_shot(c);
    if (lx_key_pressed(LX_KEY_UP) && i > 0) pick_shot(i - 1, true);
    if (lx_key_pressed(LX_KEY_DOWN) && i + 1 < c->shot_count) pick_shot(i + 1, true);
    if (lx_key_pressed(LX_KEY_N) && CS.mode == MODE_SHOTS) add_shot(i + 1, false);
    if (lx_key_pressed(LX_KEY_K) && CS.mode == MODE_ANIMATE) key_track(CS.track);
    if (lx_key_pressed(LX_KEY_K) && CS.mode == MODE_SHOTS) key_camera();
    if (lx_key_pressed(LX_KEY_A) && CS.mode == MODE_SHOTS) auto_key(!CS.auto_key);
    if (lx_key_pressed(LX_KEY_R) && CS.mode == MODE_SHOTS) b_rec(NULL);
    if (lx_key_pressed(LX_KEY_F)) fit_timeline();
    if (lx_key_pressed(LX_KEY_G)) CS.guides = !CS.guides;
    if (lx_key_pressed(LX_KEY_W)) ED.gizmo = ED_GIZMO_MOVE;
    if (lx_key_pressed(LX_KEY_E)) ED.gizmo = ED_GIZMO_ROTATE;
    if (lx_key_pressed(LX_KEY_DELETE)) delete_selected();
    if (lx_key_pressed(LX_KEY_F1)) ed_shortcuts_help();
    return true;
}

static UiNode *tbtn(UiNode *p, UiIcon icon, const char *tip, void (*cb)(UiNode *), intptr_t tag) {
    UiNode *b = ui_icon_button(ED.ui, p, icon, tip, cb);
    b->w = 30;
    b->h = 26;
    b->icon_size = 15;
    b->tag = tag;
    b->bg_active = ui_theme(ED.ui)->selection;
    return b;
}

UiNode *ed_cutscene_panel(UiNode *parent) {
    UiCtx *ui = ED.ui;
    const UiTheme *t = ui_theme(ui);
    UiNode *p = ui_box(ui, parent, UI_COL);
    lx_strcpy(p->text, sizeof p->text, "Cutscene");
    p->icon = UI_ICON_FILM;
    p->bg = t->panel;
    p->on_frame = panel_frame;
    CS.panel = p;

    /* nothing yet: one thing to do */
    UiNode *em = ui_box(ui, p, UI_COL);
    em->grow = 1;
    em->align = UI_ALIGN_CENTER;
    em->cross_align = UI_ALIGN_CENTER;
    em->gap = 12;
    UiNode *ic = ui_label(ui, em, "");
    ic->icon = UI_ICON_FILM;
    ic->icon_size = 54;
    ic->icon_color = t->text_disabled;
    ic->center_text = true;
    ic->h = 64;
    UiNode *l = ui_label(ui, em, "No cutscene in this scene yet");
    l->font = UI_FONT_TITLE;
    l->center_text = true;
    l = ui_label(ui, em, "Start with a shot of what the Scene view is looking at.");
    l->fg = t->text_dim;
    l->center_text = true;
    UiNode *mk = ui_button(ui, em, "Create a Cutscene", make_first);
    mk->icon = UI_ICON_PLUS;
    mk->w = 220;
    mk->h = 38;
    mk->bg = t->accent;
    mk->bg_hover = t->accent_hover;
    mk->fg = mk->icon_color = t->accent_text;
    CS.empty = em;

    UiNode *body = ui_box(ui, p, UI_COL);
    body->grow = 1;
    body->hidden = true;
    CS.body = body;
    /* the film, the job, the picture's options */
    UiNode *tb = ui_box(ui, body, UI_ROW);
    tb->h = 38;
    tb->bg = t->header;
    ui_pad(tb, 8, 5, 8, 5);
    tb->gap = 4;
    tb->cross_align = UI_ALIGN_CENTER;
    tb->on_frame = toggles_frame;
    CS.name_btn = ui_button(ui, tb, "Cutscene", name_menu);
    CS.name_btn->icon = UI_ICON_FILM;
    CS.name_btn->icon_color = ed_color_for_icon(UI_ICON_FILM);
    CS.name_btn->w = 170;
    CS.name_btn->h = 28;
    lx_strcpy(CS.name_btn->tooltip, sizeof CS.name_btn->tooltip, "The cutscenes in this scene");
    tbtn(tb, UI_ICON_GEAR, "Black bars, and how it plays in the game", b_film, 0);
    ui_spacer(ui, tb);
    UiNode *seg = ui_box(ui, tb, UI_ROW);
    seg->h = 28;
    seg->bg = t->field;
    seg->radius = 6;
    ui_pad(seg, 2, 2, 2, 2);
    seg->gap = 2;
    seg->on_frame = toggles_frame;
    static const char *modes[] = {"Shots", "Animate", "Finish"};
    static const char *tips[] = {"Cameras: rough out the film", "Move objects and play animations", "Sound, music and subtitles"};
    static const UiIcon icons[] = {UI_ICON_CAMERA, UI_ICON_KEY, UI_ICON_SOUND};
    for (int i = 0; i < 3; i++) {
        UiNode *b = ui_button(ui, seg, modes[i], b_mode);
        b->icon = icons[i];
        b->icon_size = 14;
        b->tag = i;
        b->w = 104;
        b->h = 24;
        b->bg = 0;
        b->bg_active = t->selection;
        lx_strcpy(b->tooltip, sizeof b->tooltip, tips[i]);
    }
    ui_spacer(ui, tb);
    UiNode *sc = ui_dropdown(ui, tb, &CS.screen, SCREENS, 4);
    sc->w = 170;
    sc->h = 26;
    lx_strcpy(sc->tooltip, sizeof sc->tooltip, "See the film, and its black bars, on this kind of screen");
    tbtn(tb, UI_ICON_GRID, "Framing guides (G)", b_guides, 0);
    tbtn(tb, UI_ICON_LAYERS, "While you set a keyframe, show the one before it faintly", b_ghost, 0);
    tbtn(tb, UI_ICON_WIN_MAX, "Full-size picture (F11)", b_cinema, 0);

    UiNode *sp = ui_split(ui, body, UI_COL, 0.55f);
    sp->grow = 1;
    sp->split_min = 160;
    UiNode *v = ui_new(ui, sp, UI_CUSTOM);
    v->on_frame = view_frame;
    v->on_draw = view_draw;
    CS.view = v;
    UiNode *low = ui_box(ui, sp, UI_COL);
    low->bg = t->panel;
    CS.lower = low;
    /* transport */
    UiNode *tr = ui_box(ui, low, UI_ROW);
    tr->h = 36;
    ui_pad(tr, 8, 4, 8, 4);
    tr->gap = 4;
    tr->cross_align = UI_ALIGN_CENTER;
    tr->on_frame = toggles_frame;
    UiNode *lft = ui_box(ui, tr, UI_ROW);   /* the two sides are equal, so Play sits in the middle */
    lft->grow = 1;
    lft->h = 28;
    lft->gap = 6;
    lft->cross_align = UI_ALIGN_CENTER;
    CS.add_btn = ui_button(ui, lft, "Add", b_add);
    CS.add_btn->icon = UI_ICON_PLUS;
    CS.add_btn->w = 82;
    CS.add_btn->h = 26;
    CS.key_btn = ui_button(ui, lft, "Key", b_key);
    CS.key_btn->icon = UI_ICON_KEY;
    CS.key_btn->w = 74;
    CS.key_btn->h = 26;
    lx_strcpy(CS.key_btn->tooltip, sizeof CS.key_btn->tooltip, "A keyframe here, as it is now (K)");
    CS.auto_btn = ui_button(ui, lft, "Auto Key", b_auto);
    CS.auto_btn->icon = UI_ICON_SPHERE;
    CS.auto_btn->w = 98;
    CS.auto_btn->h = 26;
    CS.auto_btn->bg_active = UI_HEX(0x4a2422);
    lx_strcpy(CS.auto_btn->tooltip, sizeof CS.auto_btn->tooltip, "Moving the camera in the picture makes a keyframe at the playhead by itself (A)");
    CS.rec_btn = ui_button(ui, lft, "Record", b_rec);
    CS.rec_btn->icon = UI_ICON_SPHERE;
    CS.rec_btn->icon_color = COL_REC;
    CS.rec_btn->w = 92;
    CS.rec_btn->h = 26;
    CS.rec_btn->bg_active = UI_HEX(0x4a2422);
    lx_strcpy(CS.rec_btn->tooltip, sizeof CS.rec_btn->tooltip, "Fly the camera while the shot plays. What you do becomes a few smooth keyframes (R)");
    ui_spacer(ui, lft);
    tbtn(tr, UI_ICON_CHEVRON_LEFT, "Shot before (Up)", b_step, -1);
    UiNode *pl = tbtn(tr, UI_ICON_PLAY, "Play (Space)", b_play, 0);
    pl->w = 44;
    pl->h = 28;
    pl->radius = 14;
    pl->icon_size = 17;
    pl->bg = t->accent;
    pl->bg_hover = t->accent_hover;
    pl->icon_color = t->accent_text;
    CS.play_btn = pl;
    tbtn(tr, UI_ICON_CHEVRON_RIGHT, "Next shot (Down)", b_step, 1);
    UiNode *rgt = ui_box(ui, tr, UI_ROW);
    rgt->grow = 1;
    rgt->h = 28;
    rgt->gap = 4;
    rgt->cross_align = UI_ALIGN_CENTER;
    rgt->on_frame = toggles_frame;
    tbtn(rgt, UI_ICON_REFRESH, "Play it round and round", b_loop, 0);
    ui_spacer(ui, rgt);
    CS.timecode = ui_label(ui, rgt, "");
    CS.timecode->font = UI_FONT_MONO;
    CS.timecode->fg = t->text;
    CS.timecode->w = 176;
    tbtn(rgt, UI_ICON_FOCUS, "Fit the whole film (F)", b_fit, 0);

    UiNode *cr = ui_new(ui, low, UI_CUSTOM);
    cr->h = 136;
    cr->on_frame = carousel_frame;
    cr->on_draw = carousel_draw;
    cr->on_right_click = carousel_right;
    CS.carousel = cr;
    UiNode *tl = ui_new(ui, low, UI_CUSTOM);
    tl->grow = 1;
    tl->on_frame = timeline_frame;
    tl->on_draw = timeline_draw;
    tl->on_right_click = timeline_right;
    CS.timeline = tl;
    UiNode **slots[] = {&CS.panel, &CS.view, &CS.carousel, &CS.timeline, &CS.lower, &CS.empty, &CS.body, &CS.timecode, &CS.play_btn, &CS.name_btn, &CS.add_btn, &CS.key_btn, &CS.auto_btn, &CS.rec_btn};
    static bool tracked;
    if (!tracked) { tracked = true; for (size_t i = 0; i < sizeof slots / sizeof slots[0]; i++) ui_track(slots[i]); }
    CS.was_open = false;
    return p;
}

void ed_cutscene_forget(void) {   /* the UI is being rebuilt, or the project closed */
    stop_playing();
    CS.obj = 0;
    CS.obj_name[0] = 0;
    CS.sel = SEL_FILM;
    CS.track = CS.item = -1;
    CS.drag = DRAG_NONE;
    CS.nav = 0;
    CS.loose = CS.nav_keys = false;
    CS.cam_item = -1;
    CS.axis = -1;
    CS.cinema = CS.was_open = false;
}
void ed_cutscene_shutdown(void) {
    for (int i = 0; i < THUMBS; i++) {
        if (g_thumb[i].rt) lx_render_target_destroy(g_thumb[i].rt);
        memset(&g_thumb[i], 0, sizeof g_thumb[i]);
    }
    if (CS.rt) lx_render_target_destroy(CS.rt);
    CS.rt = NULL;
    if (CS.ghost_rt) lx_render_target_destroy(CS.ghost_rt);
    CS.ghost_rt = NULL;
    CS.ghost_sig = 0;
    lx_free(CS.rec_t);
    lx_free(CS.rec_p);
    CS.rec_t = NULL;
    CS.rec_p = NULL;
    CS.rec_n = CS.rec_cap = 0;
}

/* screenshots and the smoke test */
void ed_cutscene_test(const char *what, float v) {
    LxCutscene *c = film();
    if (!strcmp(what, "new")) make_first(NULL);
    else if (!strcmp(what, "mode")) { UiNode n = {.tag = (intptr_t)v}; b_mode(&n); }
    else if (!strcmp(what, "time")) go_to(v);
    else if (!strcmp(what, "shot")) pick_shot((int)v, true);
    else if (!strcmp(what, "add")) add_shot(-1, false);
    else if (!strcmp(what, "delete")) delete_selected();
    else if (!strcmp(what, "duplicate")) duplicate_selected();
    else if (!strcmp(what, "play")) toggle_play();
    else if (!strcmp(what, "preset")) chose_preset((int)v, true);
    else if (!strcmp(what, "library")) b_library(NULL);
    else if (!strcmp(what, "auto")) auto_key(v > 0);
    else if (!strcmp(what, "camera key")) key_camera();
    else if (!strcmp(what, "record")) b_rec(NULL);
    else if (!strcmp(what, "push") && c && c->shot_count) {   /* the camera flown forward by v metres */
        int i = current_shot(c);
        pick(SEL_SHOT, -1, i);
        lx_shot_to_keys(ED.scene, &c->shots[i]);
        if (!CS.loose && !CS.rec) CS.work = lx_shot_pose(&c->shots[i], into_shot(c, i));
        CS.work.position = lx_madd3(CS.work.position, lx_quat_rotate(lx_quat_euler_deg(CS.work.euler), lx_v3(0, 0, 1)), v);
        CS.work.euler.y += v * 4;
        if (!CS.rec) { moved_camera(c, i); if (!CS.loose) changed_now(); }
    } else if (!strcmp(what, "curves")) { CS.show_row = true; CS.row_open = (int)v % 10; CS.values = v >= 10; }
    else if (!strcmp(what, "pick key") && sel_shot(c)) pick_cam_key(c, CS.item, lx_maxi(CS.row_open, 0), (int)v, true);
    else if (!strcmp(what, "feel")) feel_picked((int)v);
    else if (!strcmp(what, "delete key")) delete_cam_key(false);
    else if (!strcmp(what, "ghost")) CS.ghost = v > 0;
    else if (!strcmp(what, "film")) pick(SEL_FILM, -1, -1);
    else if (!strcmp(what, "key")) key_track((int)v);
    else if (!strcmp(what, "length") && c) { set_length(c, CS.item, v); changed_now(); }
    else if (!strcmp(what, "screen")) CS.screen = (int)v;
    else if (!strcmp(what, "guides")) CS.guides = v > 0;
    else if (!strcmp(what, "cinema")) CS.cinema = v > 0;
    else if (!strcmp(what, "clip") && c) pick(SEL_CLIP, (int)v, 0);
}
LxCutscene *ed_cutscene_film(void) { return film(); }
float ed_cutscene_playhead(void) { return CS.time; }
