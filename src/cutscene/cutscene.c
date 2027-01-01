/* Cutscenes: a film on a timeline.
 *
 * A Cutscene is a component. It holds shots (cameras, one after the other) and tracks (objects that move,
 * characters that act, sounds, subtitles). Everything about a moment of the film is worked out from its time
 * alone - nothing is remembered from the frame before - so the editor can scrub anywhere and see exactly what
 * the game will show.
 *
 * While one plays, a camera made for it outranks every other camera in the scene. The renderer, the sound and
 * the game UI all look through "the main camera", so they follow the film without knowing about it. */
#include "../lx_internal.h"
#include <math.h>

#define FILM_PRIORITY 1000000
#define SKIP_SECONDS 0.8f
#define SUBTITLE_FADE 0.18f

/* ======================================================================
 *  the component
 * ====================================================================== */
LxCutscene *lx_get_cutscene(LxScene *s, LxEntity e) {
    LxEntityData *d = lx_entity_data(s, e);
    return d && (d->comps & LX_COMP_CUTSCENE) ? d->cutscene : NULL;
}

LxCutscene *lx_add_cutscene(LxScene *s, LxEntity e) {
    LxEntityData *d = lx_entity_data(s, e);
    if (!d) return NULL;
    if (!d->cutscene) {
        LxCutscene *c = d->cutscene = lx_calloc(1, sizeof *c);
        c->film_aspect = 2.39f;
        c->bars_time = 0.6f;
        c->skippable = c->lock_player = c->hide_hud = true;
        c->out = LX_CUT_HARD;
        c->out_time = 1.0f;
    }
    d->comps |= LX_COMP_CUTSCENE;
    return d->cutscene;
}

/* the camera under the cutscene's object, if it is a rig: the film is shot with it */
LxEntity lx_cutscene_camera(LxScene *s, LxEntity e) {
    for (LxEntity c = lx_entity_first_child(s, e); c; c = lx_entity_next_sibling(s, c))
        if (lx_get_camera(s, c)) return c;
    return 0;
}

/* Create > Cutscene: the object with the film on it, and the film's camera under it */
LxEntity lx_spawn_cutscene(LxScene *s, const char *name, LxVec3 pos) {
    LxEntity e = lx_entity_create(s, name ? name : "Cutscene");
    lx_entity_set_position(s, e, pos);
    lx_add_cutscene(s, e);
    LxEntity cam = lx_entity_create(s, "Film Camera");
    LxCamera *k = lx_add_camera(s, cam);
    LxEntity g = lx_scene_main_camera(s);
    if (g && g != cam) *k = *lx_get_camera(s, g);   /* the same draw distance and background as the game's */
    k->orthographic = false;
    k->fov_deg = lx_lens_to_fov(35);
    k->priority = LX_CUTSCENE_CAMERA_REST;
    lx_entity_set_parent(s, cam, e);
    return e;
}

static void track_free(LxCutTrack *t) {
    lx_free(t->keys);
    lx_free(t->clips);
}

void lx_cutscene_free(LxCutscene *c) {
    if (!c) return;
    for (int i = 0; i < c->track_count; i++) track_free(&c->tracks[i]);
    lx_free(c->tracks);
    lx_free(c->shots);
    lx_free(c);
}

static void *copy_array(const void *src, int count, size_t size) {
    if (count <= 0) return NULL;
    void *p = lx_alloc((size_t)count * size);
    memcpy(p, src, (size_t)count * size);
    return p;
}

void lx_cutscene_copy_component(LxEntityData *dst, const LxEntityData *src) {
    if (!src->cutscene) return;
    const LxCutscene *a = src->cutscene;
    lx_cutscene_free(dst->cutscene);
    LxCutscene *c = dst->cutscene = lx_alloc(sizeof *c);
    *c = *a;
    c->shots = copy_array(a->shots, a->shot_count, sizeof *a->shots);
    c->shot_cap = c->shot_count;
    c->tracks = copy_array(a->tracks, a->track_count, sizeof *a->tracks);
    c->track_cap = c->track_count;
    for (int i = 0; i < c->track_count; i++) {
        LxCutTrack *t = &c->tracks[i];
        t->keys = copy_array(a->tracks[i].keys, t->key_count, sizeof *t->keys);
        t->key_cap = t->key_count;
        t->clips = copy_array(a->tracks[i].clips, t->clip_count, sizeof *t->clips);
        t->clip_cap = t->clip_count;
        t->bound = 0;
        t->playing_clip = 0;
        t->kept_graph[0] = 0;
    }
    c->playing = c->started = c->fresh = false;
    c->time = c->skip_hold = 0;
    c->camera = 0;
}

/* ======================================================================
 *  editing
 * ====================================================================== */
int lx_cutscene_add_shot(LxCutscene *c, int at, const LxShotPose *pose) {
    LxShot sh;
    memset(&sh, 0, sizeof sh);
    sh.length = 3.0f;
    sh.ease = LX_EASE_IN_OUT;
    sh.orbit = 60;
    sh.cut_time = 1.0f;
    if (pose) sh.a = *pose;
    if (!(sh.a.lens_mm > 0)) sh.a.lens_mm = 35;
    sh.b = sh.a;
    sh.setup.size = 1;
    /* "Shot 4": the first number not in use */
    for (int n = c->shot_count + 1;; n++) {
        snprintf(sh.name, sizeof sh.name, "Shot %d", n);
        bool used = false;
        for (int i = 0; i < c->shot_count; i++) used |= !strcmp(c->shots[i].name, sh.name);
        if (!used) break;
    }
    LX_VEC_PUSH(c->shots, c->shot_count, c->shot_cap, sh);
    int last = c->shot_count - 1;
    if (at < 0 || at > last) at = last;
    lx_cutscene_move_shot(c, last, at);
    return at;
}

void lx_cutscene_remove_shot(LxCutscene *c, int i) {
    if (i < 0 || i >= c->shot_count) return;
    memmove(&c->shots[i], &c->shots[i + 1], sizeof *c->shots * (size_t)(c->shot_count - i - 1));
    c->shot_count--;
}

void lx_cutscene_move_shot(LxCutscene *c, int from, int to) {
    if (from < 0 || from >= c->shot_count || to < 0 || to >= c->shot_count || from == to) return;
    LxShot sh = c->shots[from];
    if (from < to) memmove(&c->shots[from], &c->shots[from + 1], sizeof sh * (size_t)(to - from));
    else memmove(&c->shots[to + 1], &c->shots[to], sizeof sh * (size_t)(from - to));
    c->shots[to] = sh;
}

int lx_cutscene_add_track(LxCutscene *c, LxCutTrackKind kind, const char *object) {
    LxCutTrack t;
    memset(&t, 0, sizeof t);
    t.kind = kind;
    lx_strcpy(t.object, sizeof t.object, object ? object : "");
    LX_VEC_PUSH(c->tracks, c->track_count, c->track_cap, t);
    return c->track_count - 1;
}

void lx_cutscene_remove_track(LxCutscene *c, int i) {
    if (i < 0 || i >= c->track_count) return;
    track_free(&c->tracks[i]);
    memmove(&c->tracks[i], &c->tracks[i + 1], sizeof *c->tracks * (size_t)(c->track_count - i - 1));
    c->track_count--;
}

int lx_cutscene_set_key(LxCutTrack *t, const LxCutKey *key) {
    int at = 0;
    for (; at < t->key_count; at++) {
        if (fabsf(t->keys[at].time - key->time) < 0.005f) { t->keys[at] = *key; return at; }
        if (t->keys[at].time > key->time) break;
    }
    LX_VEC_PUSH(t->keys, t->key_count, t->key_cap, *key);
    memmove(&t->keys[at + 1], &t->keys[at], sizeof *t->keys * (size_t)(t->key_count - 1 - at));
    t->keys[at] = *key;
    return at;
}

void lx_cutscene_remove_key(LxCutTrack *t, int i) {
    if (i < 0 || i >= t->key_count) return;
    memmove(&t->keys[i], &t->keys[i + 1], sizeof *t->keys * (size_t)(t->key_count - i - 1));
    t->key_count--;
}

int lx_cutscene_add_clip(LxCutTrack *t, const LxCutClip *clip) {
    LxCutClip in = *clip;
    int at = 0;
    while (at < t->clip_count && t->clips[at].start <= in.start) at++;
    LX_VEC_PUSH(t->clips, t->clip_count, t->clip_cap, in);
    memmove(&t->clips[at + 1], &t->clips[at], sizeof *t->clips * (size_t)(t->clip_count - 1 - at));
    t->clips[at] = in;
    return at;
}

void lx_cutscene_remove_clip(LxCutTrack *t, int i) {
    if (i < 0 || i >= t->clip_count) return;
    memmove(&t->clips[i], &t->clips[i + 1], sizeof *t->clips * (size_t)(t->clip_count - i - 1));
    t->clip_count--;
}

/* ======================================================================
 *  saving: "cut.<field> = value" lines. A shot, track, key or clip line starts a new one; the lines after it
 *  belong to it.
 * ====================================================================== */
static void one_line(char *out, size_t cap, const char *in) {
    lx_strcpy(out, cap, in);
    for (char *p = out; *p; p++) if ((unsigned char)*p < 0x20) *p = ' ';
    size_t n = strlen(out);
    while (n && out[n - 1] == ' ') out[--n] = 0;
}
static void write_pose(LxStrBuf *sb, const char *key, const LxShotPose *p) {
    lx_sb_printf(sb, "cut.shot.%s = %.6g %.6g %.6g %.6g %.6g %.6g %.6g\n", key, p->position.x, p->position.y, p->position.z,
                 p->euler.x, p->euler.y, p->euler.z, p->lens_mm);
}

void lx_cutscene_write(LxStrBuf *sb, const LxCutscene *c) {
    char text[LX_REF_MAX];
    lx_sb_printf(sb, "cut.film = %g %g %d\n", c->film_aspect, c->bars_time, c->side_bars);
    lx_sb_printf(sb, "cut.play = %d %d %d %d\ncut.out = %d %g\n", c->play_on_start, c->skippable, c->lock_player, c->hide_hud, (int)c->out, c->out_time);
    for (int i = 0; i < c->shot_count; i++) {
        const LxShot *h = &c->shots[i];
        lx_sb_printf(sb, "cut.shot = %.6g %d %d %.6g %.6g %d %.6g\n", h->length, (int)h->move, h->ease, h->orbit, h->shake, (int)h->cut, h->cut_time);
        one_line(text, sizeof text, h->name);
        lx_sb_printf(sb, "cut.shot.name = %s\n", text);
        write_pose(sb, "a", &h->a);
        write_pose(sb, "b", &h->b);
        one_line(text, sizeof text, h->look_at);
        if (text[0]) {
            lx_sb_printf(sb, "cut.shot.look = %s\ncut.shot.look_offset = %.6g %.6g %.6g\n", text, h->look_offset.x, h->look_offset.y, h->look_offset.z);
            if (h->follow) lx_sb_printf(sb, "cut.shot.follow = %.6g %.6g %.6g\n", h->follow_from.x, h->follow_from.y, h->follow_from.z);
            if (h->look_free) lx_sb_printf(sb, "cut.shot.look_free = 1\n");
        }
        for (int r = 0; h->move == LX_SHOT_KEYS && r < LX_SHOT_ROWS; r++)
            for (int k = 0; k < h->rows[r].count; k++) {
                const LxShotKey *q = &h->rows[r].keys[k];
                lx_sb_printf(sb, "cut.shot.key = %d %.6g %.6g %.6g %.6g %d %.6g %.6g %.6g %d %.6g %.6g %.6g\n", r, q->time, q->v.x, q->v.y, q->v.z,
                             (int)q->in.kind, q->in.v.x, q->in.v.y, q->in.v.z, (int)q->out.kind, q->out.v.x, q->out.v.y, q->out.v.z);
            }
        const LxShotSetup *u = &h->setup;
        one_line(text, sizeof text, u->preset);
        if (text[0]) {
            lx_sb_printf(sb, "cut.shot.preset = %s\n", text);
            one_line(text, sizeof text, u->subject);
            if (text[0]) lx_sb_printf(sb, "cut.shot.subject = %s\n", text);
            one_line(text, sizeof text, u->partner);
            if (text[0]) lx_sb_printf(sb, "cut.shot.partner = %s\n", text);
            lx_sb_printf(sb, "cut.shot.setup = %.6g %.6g %.6g %.6g %.6g %.6g %.6g %.6g %.6g %.6g %d %d %d\n", u->at.x, u->at.y, u->at.z, u->partner_at.x,
                         u->partner_at.y, u->partner_at.z, u->height, u->front, u->size, u->turn, u->flip, u->placed, u->changed);
        }
    }
    for (int i = 0; i < c->track_count; i++) {
        const LxCutTrack *t = &c->tracks[i];
        lx_sb_printf(sb, "cut.track = %d %d\n", (int)t->kind, t->muted);
        one_line(text, sizeof text, t->object);
        if (text[0]) lx_sb_printf(sb, "cut.track.object = %s\n", text);
        for (int k = 0; k < t->key_count; k++) {
            const LxCutKey *q = &t->keys[k];
            lx_sb_printf(sb, "cut.key = %.6g %d %.6g %.6g %.6g %.6g %.6g %.6g %.6g %.6g %.6g\n", q->time, q->ease, q->position.x, q->position.y,
                         q->position.z, q->euler.x, q->euler.y, q->euler.z, q->scale.x, q->scale.y, q->scale.z);
        }
        for (int k = 0; k < t->clip_count; k++) {
            const LxCutClip *q = &t->clips[k];
            one_line(text, sizeof text, q->text);
            lx_sb_printf(sb, "cut.clip = %.6g %.6g %.6g %.6g %.6g\ncut.clip.text = %s\n", q->start, q->length, q->volume, q->speed, q->fade, text);
        }
    }
}

static float sane(float v, float lo, float hi, float fallback) { return isfinite(v) ? lx_clampf(v, lo, hi) : fallback; }
static LxVec3 sane3(LxVec3 v) { return lx_v3(sane(v.x, -1e7f, 1e7f, 0), sane(v.y, -1e7f, 1e7f, 0), sane(v.z, -1e7f, 1e7f, 0)); }

static void read_pose(LxShotPose *p, const char *v) {
    sscanf(v, "%f %f %f %f %f %f %f", &p->position.x, &p->position.y, &p->position.z, &p->euler.x, &p->euler.y, &p->euler.z, &p->lens_mm);
    p->position = sane3(p->position);
    p->euler = sane3(p->euler);
    p->lens_mm = sane(p->lens_mm, 4, 800, 35);
}

void lx_cutscene_read(LxCutscene *c, const char *f, const char *v) {
    LxShot *h = c->shot_count ? &c->shots[c->shot_count - 1] : NULL;
    LxCutTrack *t = c->track_count ? &c->tracks[c->track_count - 1] : NULL;
    if (!strcmp(f, "film")) {
        int sides = 0;
        sscanf(v, "%f %f %d", &c->film_aspect, &c->bars_time, &sides);
        c->film_aspect = sane(c->film_aspect, 0, 5, 0);
        c->bars_time = sane(c->bars_time, 0, 10, 0);
        c->side_bars = sides != 0;
    } else if (!strcmp(f, "play")) {
        int a = 0, b = 1, d = 1, e = 1;
        sscanf(v, "%d %d %d %d", &a, &b, &d, &e);
        c->play_on_start = a != 0; c->skippable = b != 0; c->lock_player = d != 0; c->hide_hud = e != 0;
    } else if (!strcmp(f, "out")) {
        int o = 0;
        sscanf(v, "%d %f", &o, &c->out_time);
        c->out = o >= 0 && o <= LX_CUT_FADE ? (LxShotCut)o : LX_CUT_HARD;
        c->out_time = sane(c->out_time, 0, 30, 1);
    } else if (!strcmp(f, "shot")) {
        int i = lx_cutscene_add_shot(c, -1, NULL), move = 0, cut = 0;
        h = &c->shots[i];
        sscanf(v, "%f %d %d %f %f %d %f", &h->length, &move, &h->ease, &h->orbit, &h->shake, &cut, &h->cut_time);
        h->length = sane(h->length, 0.1f, 3600, 3);
        h->move = move >= 0 && move <= LX_SHOT_KEYS ? (LxShotMove)move : LX_SHOT_STILL;
        h->ease = h->ease >= 0 && h->ease <= LX_EASE_BOUNCE_OUT ? h->ease : LX_EASE_IN_OUT;
        h->orbit = sane(h->orbit, -3600, 3600, 60);
        h->shake = sane(h->shake, 0, 1, 0);
        h->cut = cut >= 0 && cut <= LX_CUT_FADE ? (LxShotCut)cut : LX_CUT_HARD;
        h->cut_time = sane(h->cut_time, 0, 30, 1);
    } else if (h && !strcmp(f, "shot.name")) lx_strcpy(h->name, sizeof h->name, v);
    else if (h && !strcmp(f, "shot.a")) read_pose(&h->a, v);
    else if (h && !strcmp(f, "shot.b")) read_pose(&h->b, v);
    else if (h && !strcmp(f, "shot.look")) lx_strcpy(h->look_at, sizeof h->look_at, v);
    else if (h && !strcmp(f, "shot.look_offset")) h->look_offset = sane3(lx_parse_vec3(v));
    else if (h && !strcmp(f, "shot.follow")) { h->follow = true; h->follow_from = sane3(lx_parse_vec3(v)); }
    else if (h && !strcmp(f, "shot.look_free")) h->look_free = lx_parse_bool(v);
    else if (h && !strcmp(f, "shot.key")) {
        LxShotKey k;
        memset(&k, 0, sizeof k);
        int row = -1, in = 0, out = 0;
        sscanf(v, "%d %f %f %f %f %d %f %f %f %d %f %f %f", &row, &k.time, &k.v.x, &k.v.y, &k.v.z, &in, &k.in.v.x, &k.in.v.y, &k.in.v.z, &out, &k.out.v.x,
               &k.out.v.y, &k.out.v.z);
        if (row < 0 || row >= LX_SHOT_ROWS || h->rows[row].count >= LX_SHOT_MAX_KEYS) return;
        k.time = sane(k.time, 0, 3600, 0);
        k.v = sane3(k.v);
        if (row == LX_SHOT_ROW_LENS) k.v = lx_v3(sane(k.v.x, 4, 800, 35), 0, 0);
        k.in.kind = in >= 0 && in < LX_SLOPE_HOLD ? (LxShotSlope)in : LX_SLOPE_SMOOTH;
        k.out.kind = out >= 0 && out <= LX_SLOPE_HOLD ? (LxShotSlope)out : LX_SLOPE_SMOOTH;
        k.in.v = sane3(k.in.v);
        k.out.v = sane3(k.out.v);
        LxShotRow *w = &h->rows[row];
        if (w->count && k.time <= w->keys[w->count - 1].time + 1e-4f) return;   /* saved in order */
        w->keys[w->count++] = k;
    } else if (h && !strcmp(f, "shot.preset")) lx_strcpy(h->setup.preset, LX_NAME_MAX, v);
    else if (h && !strcmp(f, "shot.subject")) lx_strcpy(h->setup.subject, LX_NAME_MAX, v);
    else if (h && !strcmp(f, "shot.partner")) lx_strcpy(h->setup.partner, LX_NAME_MAX, v);
    else if (h && !strcmp(f, "shot.setup")) {
        LxShotSetup *u = &h->setup;
        int flip = 0, placed = 0, own = 0;
        sscanf(v, "%f %f %f %f %f %f %f %f %f %f %d %d %d", &u->at.x, &u->at.y, &u->at.z, &u->partner_at.x, &u->partner_at.y, &u->partner_at.z, &u->height,
               &u->front, &u->size, &u->turn, &flip, &placed, &own);
        u->at = sane3(u->at);
        u->partner_at = sane3(u->partner_at);
        u->height = sane(u->height, 0.05f, 1000, 1.8f);
        u->front = sane(u->front, -3600, 3600, 0);
        u->size = sane(u->size, 0.1f, 10, 1);
        u->turn = sane(u->turn, -360, 360, 0);
        u->flip = flip != 0; u->placed = placed != 0; u->changed = own != 0;
    } else if (!strcmp(f, "track")) {
        int kind = 0, muted = 0;
        sscanf(v, "%d %d", &kind, &muted);
        if (kind < 0 || kind > LX_TRACK_SUBTITLE) kind = LX_TRACK_MOVE;
        int i = lx_cutscene_add_track(c, (LxCutTrackKind)kind, "");   /* first: it may move the array */
        c->tracks[i].muted = muted != 0;
    } else if (t && !strcmp(f, "track.object")) lx_strcpy(t->object, sizeof t->object, v);
    else if (t && !strcmp(f, "key")) {
        LxCutKey k;
        memset(&k, 0, sizeof k);
        k.scale = lx_v3(1, 1, 1);
        sscanf(v, "%f %d %f %f %f %f %f %f %f %f %f", &k.time, &k.ease, &k.position.x, &k.position.y, &k.position.z, &k.euler.x, &k.euler.y,
               &k.euler.z, &k.scale.x, &k.scale.y, &k.scale.z);
        k.time = sane(k.time, 0, 36000, 0);
        k.ease = k.ease >= 0 && k.ease <= LX_EASE_BOUNCE_OUT ? k.ease : LX_EASE_IN_OUT;
        k.position = sane3(k.position); k.euler = sane3(k.euler); k.scale = sane3(k.scale);
        lx_cutscene_set_key(t, &k);
    } else if (t && !strcmp(f, "clip")) {
        LxCutClip k;
        memset(&k, 0, sizeof k);
        k.length = k.volume = k.speed = 1;
        sscanf(v, "%f %f %f %f %f", &k.start, &k.length, &k.volume, &k.speed, &k.fade);
        k.start = sane(k.start, 0, 36000, 0);
        k.length = sane(k.length, 0.05f, 36000, 1);
        k.volume = sane(k.volume, 0, 4, 1);
        k.speed = sane(k.speed, 0.01f, 20, 1);
        k.fade = sane(k.fade, 0, 10, 0);
        LX_VEC_PUSH(t->clips, t->clip_count, t->clip_cap, k);   /* saved in order; its text is the next line */
    } else if (t && t->clip_count && !strcmp(f, "clip.text")) lx_strcpy(t->clips[t->clip_count - 1].text, LX_REF_MAX, v);
}

/* ======================================================================
 *  time
 * ====================================================================== */
float lx_cutscene_shot_start(const LxCutscene *c, int shot) {
    float t = 0;
    for (int i = 0; i < shot && i < c->shot_count; i++) t += c->shots[i].length;
    return t;
}

float lx_cutscene_length(const LxCutscene *c) {
    if (c->shot_count) return lx_cutscene_shot_start(c, c->shot_count);
    float end = 0;   /* no shots: the game's camera stays, and the film lasts as long as its tracks */
    for (int i = 0; i < c->track_count; i++) {
        const LxCutTrack *t = &c->tracks[i];
        if (t->key_count) end = lx_maxf(end, t->keys[t->key_count - 1].time);
        for (int k = 0; k < t->clip_count; k++) end = lx_maxf(end, t->clips[k].start + t->clips[k].length);
    }
    return end;
}

int lx_cutscene_shot_at(const LxCutscene *c, float time) {
    float t = 0;
    for (int i = 0; i < c->shot_count; i++) {
        t += c->shots[i].length;
        if (time < t) return i;
    }
    return c->shot_count - 1;
}

/* ======================================================================
 *  the camera
 * ====================================================================== */
float lx_lens_to_fov(float mm) { return 2.0f * atanf(12.0f / lx_maxf(mm, 1.0f)) * LX_RAD2DEG; }   /* a 36 x 24 mm frame */
float lx_fov_to_lens(float fov) { return 12.0f / tanf(lx_clampf(fov, 1, 170) * 0.5f * LX_DEG2RAD); }

void lx_cutscene_bars(float screen, float film, float amount, bool sides, float *top, float *side) {
    *top = *side = 0;
    if (!(film > 0.1f) || !(screen > 0.01f)) return;
    amount = lx_clampf(amount, 0, 1);
    if (film > screen) *top = (1.0f - screen / film) * 0.5f * amount;
    else if (sides) *side = (1.0f - film / screen) * 0.5f * amount;
}

/* the first object of that name that isn't one the engine made */
static LxEntity find_object(LxScene *s, const char *name) { return name[0] ? lx_entity_find(s, name) : 0; }

typedef struct Cam { LxVec3 pos; LxQuat rot; float lens; } Cam;

static Cam cam_of(const LxShotPose *p) {
    Cam c = {p->position, lx_quat_euler_deg(p->euler), p->lens_mm};
    return c;
}
static Cam cam_mix(Cam a, Cam b, float k) {
    Cam c = {lx_lerp3(a.pos, b.pos, k), lx_quat_slerp(a.rot, b.rot, k), lx_lerpf(a.lens, b.lens, k)};
    return c;
}

/* the shot's camera `t` seconds into it (past its end: where it finished, still hand-held) */
static Cam shot_cam(LxScene *s, const LxShot *h, float t) {
    float k = lx_ease((LxEase)h->ease, lx_clampf(h->length > 0 ? t / h->length : 1, 0, 1));
    LxShotPose keyed = h->move == LX_SHOT_KEYS ? lx_shot_pose(h, t) : h->a;
    Cam a = cam_of(&keyed), c = a;
    LxEntity target = find_object(s, h->look_at);
    LxVec3 at = lx_v3(0, 0, 0), shift = lx_v3(0, 0, 0);
    if (target) {
        at = lx_entity_world_position(s, target);
        if (h->follow) shift = lx_sub3(at, h->follow_from);
        at = lx_add3(at, h->look_offset);
    }
    float roll = keyed.euler.z;
    if (h->move == LX_SHOT_MOVE || h->move == LX_SHOT_ORBIT) c.lens = lx_lerpf(a.lens, h->b.lens_mm, k);
    if (h->move == LX_SHOT_MOVE) {
        c = cam_mix(a, cam_of(&h->b), k);
        roll = lx_lerpf(roll, h->b.euler.z, k);
    }
    c.pos = lx_add3(c.pos, shift);
    if (h->move == LX_SHOT_ORBIT) {
        LxVec3 centre = target ? at : lx_madd3(c.pos, lx_quat_rotate(a.rot, lx_v3(0, 0, 1)), 5.0f);
        LxQuat turn = lx_quat_axis_angle(lx_v3(0, 1, 0), -h->orbit * k * LX_DEG2RAD);   /* clockwise from above */
        c.pos = lx_add3(centre, lx_quat_rotate(turn, lx_sub3(c.pos, centre)));
        c.rot = lx_quat_norm(lx_quat_mul(turn, a.rot));
    }
    if (target && !h->look_free && lx_len3(lx_sub3(at, c.pos)) > 1e-3f) {
        c.rot = lx_quat_look(lx_sub3(at, c.pos), lx_v3(0, 1, 0));
        if (roll != 0) c.rot = lx_quat_norm(lx_quat_mul(c.rot, lx_quat_axis_angle(lx_v3(0, 0, 1), -roll * LX_DEG2RAD)));
    }
    if (h->shake > 0) {   /* handheld: slow drift with a little tremor on top, a different one for each shot */
        float p = (float)(h->name[0] + h->name[strlen(h->name) ? strlen(h->name) - 1 : 0] * 7) * 1.37f;
        float amp = h->shake * 1.4f * lx_minf(1.0f, 45.0f / lx_maxf(c.lens, 10.0f));   /* long lenses shake no wider on screen */
        float rx = sinf(t * 1.1f + p) * 0.6f + sinf(t * 2.7f + p * 2.1f) * 0.3f + sinf(t * 7.3f + p * 0.7f) * 0.1f;
        float ry = sinf(t * 0.9f + p * 1.7f) * 0.6f + sinf(t * 2.3f + p * 0.4f) * 0.3f + sinf(t * 6.1f + p * 1.3f) * 0.1f;
        float rz = sinf(t * 0.7f + p * 0.9f) * 0.5f;
        c.rot = lx_quat_norm(lx_quat_mul(c.rot, lx_quat_euler_deg(lx_v3(rx * amp, ry * amp, rz * amp * 0.6f))));
        c.pos = lx_add3(c.pos, lx_quat_rotate(c.rot, lx_v3(ry * 0.03f * h->shake, rx * 0.03f * h->shake, 0)));
    }
    return c;
}

/* turning a shot into keyframes needs its path without the shake, and without where its object has got to since */
LxShotPose lx_cutscene_bare_pose(LxScene *s, const LxShot *h, float t) {
    LxShot *plain = lx_alloc(sizeof *plain);
    *plain = *h;
    plain->shake = 0;
    plain->follow = false;
    Cam c = shot_cam(s, plain, t);
    lx_free(plain);
    LxShotPose p = {c.pos, lx_quat_to_euler_deg(c.rot), c.lens};
    return p;
}

static float smooth01(float t) { t = lx_clampf(t, 0, 1); return t * t * (3 - 2 * t); }

void lx_cutscene_evaluate(LxScene *s, LxCutscene *c, float time, LxCutsceneFrame *o) {
    memset(o, 0, sizeof *o);
    o->shot = -1;
    o->rotation = lx_quat_identity();
    o->subtitle = "";
    float length = lx_cutscene_length(c);
    time = lx_clampf(time, 0, length);
    /* bars slide in at the start and away at the end */
    o->bars = c->film_aspect > 0 ? 1.0f : 0.0f;
    if (o->bars > 0 && c->bars_time > 0) {
        float bt = lx_minf(c->bars_time, length * 0.5f);
        if (bt > 0) o->bars = smooth01(lx_minf(time, length - time) / bt);
    }
    if (c->shot_count) {
        int i = lx_cutscene_shot_at(c, time);
        const LxShot *h = &c->shots[i], *next = i + 1 < c->shot_count ? h + 1 : NULL;
        float t = time - lx_cutscene_shot_start(c, i);
        o->shot = i;
        o->shot_time = t;
        Cam cam = shot_cam(s, h, t);
        if (h->cut == LX_CUT_BLEND && h->cut_time > 0 && t < h->cut_time) {
            float k = smooth01(t / h->cut_time);
            if (i > 0) cam = cam_mix(shot_cam(s, h - 1, (h - 1)->length + t), cam, k);
            else if (c->has_game) cam = cam_mix(cam_of(&c->game), cam, k);
        }
        if (c->out == LX_CUT_BLEND && c->has_game && c->out_time > 0 && length - time < c->out_time)
            cam = cam_mix(cam, cam_of(&c->game), smooth01(1.0f - (length - time) / c->out_time));
        /* a fade is half in the shot before and half in this one; the first shot's is all its own */
        if (h->cut == LX_CUT_FADE && h->cut_time > 0) {
            float half = i > 0 ? h->cut_time * 0.5f : h->cut_time;
            o->black = lx_maxf(o->black, 1.0f - t / half);
        }
        if (next && next->cut == LX_CUT_FADE && next->cut_time > 0)
            o->black = lx_maxf(o->black, 1.0f - (h->length - t) / (next->cut_time * 0.5f));
        o->position = cam.pos;
        o->rotation = cam.rot;
        o->lens_mm = cam.lens;
        o->fov_deg = lx_lens_to_fov(cam.lens);
    }
    if (c->out == LX_CUT_FADE && c->out_time > 0) o->black = lx_maxf(o->black, 1.0f - (length - time) / c->out_time);
    o->black = lx_clampf(o->black, 0, 1);
    for (int i = 0; i < c->track_count; i++) {
        const LxCutTrack *t = &c->tracks[i];
        if (t->kind != LX_TRACK_SUBTITLE || t->muted) continue;
        for (int k = 0; k < t->clip_count; k++) {
            const LxCutClip *q = &t->clips[k];
            float in = time - q->start, left = q->start + q->length - time;
            if (in < 0 || left <= 0 || !q->text[0]) continue;
            o->subtitle = q->text;
            o->subtitle_alpha = lx_clampf(lx_minf(in, left) / SUBTITLE_FADE, 0, 1);
        }
    }
}

/* ======================================================================
 *  tracks
 * ====================================================================== */
LxEntity lx_cutscene_track_object(LxScene *s, LxCutTrack *t) {
    if (t->bound && lx_entity_valid(s, t->bound)) return t->bound;
    t->bound = find_object(s, t->object);
    return t->bound;
}

static int clip_at(const LxCutTrack *t, float time) {
    int found = -1;
    for (int k = 0; k < t->clip_count; k++)
        if (time >= t->clips[k].start && time < t->clips[k].start + t->clips[k].length) found = k;   /* the later one wins */
    return found;
}

static void pose_object(LxScene *s, LxEntity e, const LxCutTrack *t, float time) {
    LxEntityData *d = lx_entity_data(s, e);
    if (!d || !t->key_count) return;
    int i = 0;
    while (i < t->key_count && t->keys[i].time <= time) i++;
    const LxCutKey *b = &t->keys[i < t->key_count ? i : t->key_count - 1], *a = i > 0 ? &t->keys[i - 1] : b;
    float k = b->time > a->time ? lx_ease((LxEase)b->ease, lx_clampf((time - a->time) / (b->time - a->time), 0, 1)) : 1;
    d->position = lx_lerp3(a->position, b->position, k);
    d->rotation = lx_quat_slerp(lx_quat_euler_deg(a->euler), lx_quat_euler_deg(b->euler), k);
    d->euler = lx_quat_to_euler_deg(d->rotation);
    d->scale = lx_lerp3(a->scale, b->scale, k);
}

/* the character goes back to whatever it does by itself */
static void release_character(LxScene *s, LxCutTrack *t) {
    if (!t->playing_clip) return;
    t->playing_clip = 0;
    LxEntity e = lx_cutscene_track_object(s, t), a = e ? lx_find_animator(s, e) : 0;
    LxAnimator *an = a ? lx_get_animator(s, a) : NULL;
    if (!an) return;
    lx_strcpy(an->graph, sizeof an->graph, t->kept_graph);
    an->root_motion = t->kept_root_motion;
    if (!an->graph[0] && an->clip[0] && an->play_on_start) lx_animator_play(s, a, an->clip, 0.25f);
}

static void pose_character(LxScene *s, LxCutTrack *t, float time, bool live) {
    int k = clip_at(t, time);
    if (k < 0) { release_character(s, t); return; }
    LxEntity e = lx_cutscene_track_object(s, t), a = e ? lx_find_animator(s, e) : 0;
    LxAnimator *an = a ? lx_get_animator(s, a) : NULL;
    const LxCutClip *q = &t->clips[k];
    if (!an || !q->text[0]) return;
    if (!t->playing_clip) {   /* the film takes over from the character's own animator graph */
        lx_strcpy(t->kept_graph, sizeof t->kept_graph, an->graph);
        t->kept_root_motion = an->root_motion;
        an->graph[0] = 0;
        an->root_motion = false;   /* a Move track says where it goes */
    }
    if (t->playing_clip != k + 1) lx_animator_play(s, a, q->text, live ? q->fade : 0);
    t->playing_clip = k + 1;
    lx_animator_set_time(s, a, (time - q->start) * q->speed);
    lx_animator_update(s, a, 0);
}

static void apply_tracks(LxScene *s, LxCutscene *c, float time, bool live) {
    for (int i = 0; i < c->track_count; i++) {
        LxCutTrack *t = &c->tracks[i];
        if (t->muted) { if (t->kind == LX_TRACK_ANIMATION) release_character(s, t); continue; }
        if (t->kind == LX_TRACK_MOVE) pose_object(s, lx_cutscene_track_object(s, t), t, time);
        else if (t->kind == LX_TRACK_ANIMATION) pose_character(s, t, time, live);
    }
}

/* ======================================================================
 *  the editor's preview
 * ====================================================================== */
typedef struct Kept { LxEntity e; LxVec3 position, euler, scale; LxQuat rotation; } Kept;
struct LxCutPreview {
    LxCutscene *c;
    Kept *kept;
    int count, cap;
    struct { LxEntity e; LxAnimator a; } anim[64];
    int anim_count;
};

static void keep(LxScene *s, LxCutPreview *p, LxEntity e, bool below) {
    LxEntityData *d = lx_entity_data(s, e);
    if (!d) return;
    Kept k = {e, d->position, d->euler, d->scale, d->rotation};
    LX_VEC_PUSH(p->kept, p->count, p->cap, k);
    if (below) for (LxEntity c = d->first_child; c; c = lx_entity_next_sibling(s, c)) keep(s, p, c, true);
}

LxCutPreview *lx_cutscene_preview_begin(LxScene *s, LxCutscene *c, float time) {
    LxCutPreview *p = lx_calloc(1, sizeof *p);
    p->c = c;
    for (int i = 0; i < c->track_count; i++) {
        LxCutTrack *t = &c->tracks[i];
        LxEntity e = t->kind == LX_TRACK_MOVE || t->kind == LX_TRACK_ANIMATION ? lx_cutscene_track_object(s, t) : 0;
        if (!e) continue;
        keep(s, p, e, t->kind == LX_TRACK_ANIMATION);
        if (t->kind != LX_TRACK_ANIMATION) continue;
        LxEntity a = lx_find_animator(s, e);
        LxAnimator *an = a ? lx_get_animator(s, a) : NULL;
        if (an && p->anim_count < LX_ARRAY_COUNT(p->anim)) { p->anim[p->anim_count].e = a; p->anim[p->anim_count++].a = *an; }
    }
    apply_tracks(s, c, time, false);
    lx_scene_update_transforms(s);
    return p;
}

void lx_cutscene_preview_end(LxScene *s, LxCutPreview *p) {
    if (!p) return;
    /* backwards: an object on two tracks was kept as it really was the first time */
    for (int i = p->count - 1; i >= 0; i--) {
        LxEntityData *d = lx_entity_data(s, p->kept[i].e);
        if (!d) continue;
        d->position = p->kept[i].position;
        d->euler = p->kept[i].euler;
        d->scale = p->kept[i].scale;
        d->rotation = p->kept[i].rotation;
    }
    for (int i = p->anim_count - 1; i >= 0; i--) {
        LxAnimator *an = lx_get_animator(s, p->anim[i].e);
        if (an) *an = p->anim[i].a;
    }
    for (int i = 0; i < p->c->track_count; i++) p->c->tracks[i].playing_clip = 0;
    lx_scene_update_transforms(s);
    lx_free(p->kept);
    lx_free(p);
}

/* ======================================================================
 *  playing
 * ====================================================================== */
LxEntity lx_cutscene_current(LxScene *s) {
    for (int i = 1; i < s->count; i++) {
        const LxEntityData *d = &s->entities[i];
        if (d->alive && (d->comps & LX_COMP_CUTSCENE) && d->cutscene && d->cutscene->playing)
            return lx_entity_make((uint32_t)i, d->generation & 0xfffu);
    }
    return 0;
}
bool lx_cutscene_playing(LxScene *s, LxEntity e) { LxCutscene *c = lx_get_cutscene(s, e); return c && c->playing; }
float lx_cutscene_time(LxScene *s, LxEntity e) { LxCutscene *c = lx_get_cutscene(s, e); return c ? c->time : 0; }

/* where the game's own camera is now: what the film blends from and back to */
static void note_game_camera(LxScene *s, LxCutscene *c) {
    LxEntityData *film = c->camera ? lx_entity_data(s, c->camera) : NULL;
    if (film) film->active = false;
    LxEntity g = lx_scene_main_camera(s);
    if (film) film->active = true;
    c->has_game = g != 0;
    if (!g) return;
    c->game.position = lx_entity_world_position(s, g);
    c->game.euler = lx_quat_to_euler_deg(lx_entity_world_rotation(s, g));
    c->game.lens_mm = lx_fov_to_lens(lx_get_camera(s, g)->fov_deg);
}

static void finish(LxScene *s, LxCutscene *c) {
    if (!c->playing) return;
    c->playing = false;
    c->skip_hold = 0;
    for (int i = 0; i < c->track_count; i++) if (c->tracks[i].kind == LX_TRACK_ANIMATION) release_character(s, &c->tracks[i]);
    LxEntityData *cam = c->camera ? lx_entity_data(s, c->camera) : NULL;
    if (cam && cam->generated == LX_GEN_CUTSCENE) {
        lx_entity_set_active(s, c->camera, false);   /* now, even if it is only removed when the frame ends */
        lx_entity_destroy(s, c->camera);
    } else if (cam) {   /* the rig's own */
        cam->camera.priority = c->kept_priority;
        cam->active = c->kept_active;
    }
    c->camera = 0;
    lx_audio_film_stop();
    lx_game_ui_film(NULL);
    lx_input_block_actions(false);
}

void lx_cutscene_stop(LxScene *s, LxEntity e) {
    LxCutscene *c = lx_get_cutscene(s, e);
    if (c) finish(s, c);
}

void lx_cutscene_skip(LxScene *s, LxEntity e) {
    LxCutscene *c = lx_get_cutscene(s, e);
    if (!c || !c->playing) return;
    c->time = lx_cutscene_length(c);
    apply_tracks(s, c, c->time, true);
    finish(s, c);
}

void lx_cutscene_play(LxScene *s, LxEntity e) {
    LxCutscene *c = lx_get_cutscene(s, e);
    if (!c) return;
    LxEntity now = lx_cutscene_current(s);
    if (now) lx_cutscene_stop(s, now);
    c->started = c->playing = c->fresh = true;
    c->time = c->skip_hold = 0;
    c->camera = 0;
    for (int i = 0; i < c->track_count; i++) { c->tracks[i].bound = 0; c->tracks[i].playing_clip = 0; }
    LxEntity rig = lx_cutscene_camera(s, e);
    c->camera = rig;   /* the game's camera is any but the film's */
    if (rig) c->kept_active = lx_entity_active(s, rig);
    note_game_camera(s, c);
    if (rig) lx_entity_set_active(s, rig, c->kept_active);
    c->camera = 0;
    if (c->shot_count && rig) {
        LxCamera *k = lx_get_camera(s, rig);
        c->kept_priority = k->priority;
        k->priority = FILM_PRIORITY;
        lx_entity_set_active(s, rig, true);
        c->camera = rig;
    } else if (c->shot_count) {
        LxEntity g = lx_scene_main_camera(s);
        LxCamera like;
        memset(&like, 0, sizeof like);
        bool have = g != 0;
        if (have) like = *lx_get_camera(s, g);
        LxEntity cam = lx_entity_create(s, "Cutscene Camera");
        lx_entity_data(s, cam)->generated = LX_GEN_CUTSCENE;
        LxCamera *k = lx_add_camera(s, cam);
        if (have) *k = like;
        k->orthographic = false;
        k->priority = FILM_PRIORITY;
        c->camera = cam;
    }
    if (c->lock_player) lx_input_block_actions(true);
}

/* a skip has to be asked for on purpose: holding, so a stray tap doesn't lose the film */
static bool skip_held(void) {
    static const LxKey keys[] = {LX_KEY_SPACE, LX_KEY_ENTER, LX_KEY_ESCAPE};
    for (int i = 0; i < LX_ARRAY_COUNT(keys); i++) if (lx_key_down(keys[i])) return true;
    for (int i = 0; i < LX_MAX_PADS; i++)
        if (g_lx_pads[i].connected && (g_lx_pads[i].buttons[LX_PAD_A] || g_lx_pads[i].buttons[LX_PAD_START])) return true;
    return lx_touch_count() > 0;
}

/* Sounds that begin between two moments of the film. `join`: those already under way at `from` too, from where
 * they would be by now (the editor starts playing anywhere). */
void lx_cutscene_sounds(const LxCutscene *c, float from, float to, bool join) {
    for (int i = 0; i < c->track_count; i++) {
        const LxCutTrack *t = &c->tracks[i];
        if (t->kind != LX_TRACK_SOUND || t->muted) continue;
        for (int k = 0; k < t->clip_count; k++) {
            const LxCutClip *q = &t->clips[k];
            float end = q->start + q->length;
            if (!q->text[0]) continue;
            if (q->start >= from && q->start < to) lx_audio_film_play(q->text, q->volume, 0, end);
            else if (join && q->start < from && end > from) lx_audio_film_play(q->text, q->volume, from - q->start, end);
        }
    }
    lx_audio_film_update(to);
}

void lx_cutscene_update(LxScene *s, float dt, float real_dt) {
    for (int i = 1; i < s->count; i++) {   /* Play On Start */
        LxEntityData *d = &s->entities[i];
        if (!d->alive || !d->active || !(d->comps & LX_COMP_CUTSCENE) || !d->cutscene || d->cutscene->started) continue;
        d->cutscene->started = true;
        if (d->cutscene->play_on_start) lx_cutscene_play(s, lx_entity_make((uint32_t)i, d->generation & 0xfffu));
    }
    LxEntity e = lx_cutscene_current(s);
    if (!e) return;
    LxCutscene *c = lx_get_cutscene(s, e);
    float before = c->time, length = lx_cutscene_length(c);
    if (!c->fresh) c->time += dt;   /* its first picture is its first frame */
    bool first = c->fresh;
    c->fresh = false;
    if (c->skippable && skip_held()) c->skip_hold += real_dt;
    else c->skip_hold = 0;
    if (c->skip_hold >= SKIP_SECONDS) { lx_cutscene_skip(s, e); return; }
    if (c->time >= length) {
        c->time = length;
        apply_tracks(s, c, length, true);
        finish(s, c);
        return;
    }
    note_game_camera(s, c);
    lx_cutscene_sounds(c, first ? 0 : before, first ? 1e-4f : c->time, false);
    apply_tracks(s, c, c->time, true);
    lx_scene_update_transforms(s);
    LxCutsceneFrame f;
    lx_cutscene_evaluate(s, c, c->time, &f);
    if (c->camera && lx_entity_valid(s, c->camera)) {
        lx_entity_set_world_pose(s, c->camera, f.position, f.rotation);
        lx_get_camera(s, c->camera)->fov_deg = f.fov_deg;
    }
    LxFilmOverlay o;
    memset(&o, 0, sizeof o);
    o.film_aspect = c->film_aspect;
    o.bars = f.bars;
    o.side_bars = c->side_bars;
    o.black = f.black;
    o.hide_hud = c->hide_hud;
    o.lock = c->lock_player;
    lx_strcpy(o.subtitle, sizeof o.subtitle, f.subtitle);
    o.subtitle_alpha = f.subtitle_alpha;
    o.skip = c->skip_hold > 0.12f ? c->skip_hold / SKIP_SECONDS : 0;
    lx_game_ui_film(&o);
}

void lx_cutscene_scene_stop(LxScene *s) {
    LxEntity e = lx_cutscene_current(s);
    if (e) lx_cutscene_stop(s, e);
    for (int i = 1; i < s->count; i++)
        if (s->entities[i].alive && s->entities[i].cutscene) s->entities[i].cutscene->started = false;
}
