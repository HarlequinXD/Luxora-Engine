/* Internal engine declarations shared across modules (not part of the public API). */
#ifndef LX_INTERNAL_H
#define LX_INTERNAL_H

#include "luxora/luxora.h"
#include <string.h>
#include <stdio.h>
#include <stdlib.h>

#if defined(_WIN32)
#define LX_OS_WINDOWS 1
#elif defined(__ANDROID__)
#define LX_OS_ANDROID 1
#else
#define LX_OS_LINUX 1
#endif

#define LX_ARRAY_COUNT(a) ((int)(sizeof(a) / sizeof((a)[0])))
#define LX_UNUSED(x) (void)(x)

/* ---------- dynamic array helpers ---------- */
#define LX_VEC_PUSH(arr, count, cap, value)                                   \
    do {                                                                      \
        if ((count) >= (cap)) {                                               \
            (cap) = (cap) ? (cap) * 2 : 16;                                   \
            (arr) = lx_realloc((arr), (size_t)(cap) * sizeof(*(arr)));        \
        }                                                                     \
        (arr)[(count)++] = (value);                                           \
    } while (0)

/* ---------- atomics ---------- */
#if defined(_MSC_VER)
#include <intrin.h>
static __inline long lx_atomic_add(volatile long *p, long v) { return _InterlockedExchangeAdd(p, v) + v; }
static __inline long lx_atomic_load(volatile long *p) { return _InterlockedOr(p, 0); }
static __inline void lx_atomic_store(volatile long *p, long v) { _InterlockedExchange(p, v); }
#else
static inline long lx_atomic_add(volatile long *p, long v) { return __atomic_add_fetch(p, v, __ATOMIC_SEQ_CST); }
static inline long lx_atomic_load(volatile long *p) { return __atomic_load_n(p, __ATOMIC_SEQ_CST); }
static inline void lx_atomic_store(volatile long *p, long v) { __atomic_store_n(p, v, __ATOMIC_SEQ_CST); }
#endif

/* ---------- threads (platform) ---------- */
typedef struct LxThread LxThread;
typedef struct LxMutex LxMutex;
typedef struct LxSemaphore LxSemaphore;
LxThread *lx_thread_create(int (*fn)(void *), void *arg);
void lx_thread_join(LxThread *t);
LxMutex *lx_mutex_create(void);
void lx_mutex_destroy(LxMutex *m);
void lx_mutex_lock(LxMutex *m);
void lx_mutex_unlock(LxMutex *m);
LxSemaphore *lx_sem_create(int initial);
void lx_sem_destroy(LxSemaphore *s);
void lx_sem_post(LxSemaphore *s, int count);
void lx_sem_wait(LxSemaphore *s);
int lx_cpu_count(void);

/* ---------- platform window ---------- */
typedef struct LxWindowDesc {
    const char *title;
    int width, height;
    bool vsync;
    bool maximized;
    bool fullscreen;
    bool borderless;   /* no system frame: the app draws its own title bar (the editor) */
} LxWindowDesc;

bool lx_platform_init(const LxWindowDesc *desc);
void lx_platform_shutdown(void);
bool lx_platform_pump(void);       /* processes events, false when quit requested */
/* Vulkan surface support: instance extensions the window system needs, and surface creation.
 * `instance` is a VkInstance, `out_surface` a VkSurfaceKHR*; typed as void* to keep vulkan.h out of here. */
int lx_platform_vk_extensions(const char **out_names, int max);
bool lx_platform_vk_create_surface(void *instance, void *out_surface);
void *lx_platform_vk_loader(void);  /* vkGetInstanceProcAddr */
uint32_t lx_platform_surface_generation(void); /* changes when the native window is recreated (Android) */
void lx_platform_set_title(const char *title);
void lx_platform_set_cursor(int cursor); /* 0 arrow, 1 text, 2 resize-h, 3 resize-v, 4 hand, 5 resize NW-SE, 6 resize NE-SW */
/* Window chrome, for apps that draw their own title bar. */
enum { LX_EDGE_LEFT = 1, LX_EDGE_RIGHT = 2, LX_EDGE_TOP = 4, LX_EDGE_BOTTOM = 8 };
void lx_platform_set_intercept_close(bool on); /* close button / Alt+F4 become a request (see below) instead of quitting */
bool lx_platform_take_close_request(void);
bool lx_platform_cursor_image(const uint8_t *rgba, int w, int h, int hot_x, int hot_y);   /* the system shows this pointer (true), or the engine draws it */
void lx_platform_set_icon(const uint8_t *rgba, int w, int h);  /* taskbar/window icon (Windows uses the .exe's) */
void lx_platform_window_minimize(void);
void lx_platform_window_toggle_maximize(void);
bool lx_platform_window_maximized(void);
void lx_platform_window_begin_move(void);         /* call on mouse-down in the title bar: the OS moves (and snaps) it */
void lx_platform_window_begin_resize(int edges);  /* LX_EDGE_* mask, call on mouse-down at a window edge */
const char *lx_platform_clipboard_get(void);
void lx_platform_clipboard_set(const char *text);
/* Runs a shell command, streaming each output line to cb. Returns exit code. */
int lx_platform_run_process(const char *cmdline, const char *workdir, void (*cb)(const char *line, void *u), void *u);
void lx_platform_open_folder(const char *path);
/* Windows only (false elsewhere): replace the icon / version details of an existing .exe */
bool lx_exe_set_icon(const char *exe_path, const char *ico_path);
bool lx_exe_set_version(const char *exe_path, const char *product, const char *company, const char *version);

void lx_mouse_lock_block(bool blocked);   /* the editor: only while the game view is being played */
void lx_mouse_lock_center(float x, float y);   /* the editor: hold a locked pointer over the game view (window pixels; < 0 = centre) */
void lx_mouse_reset(void);                /* play stops: normal pointer again */
bool lx_mouse_lock_point(int *x, int *y);  /* platforms: where to hold a locked pointer */
/* input state written by the platform layer */
typedef struct LxInputState {
    bool keys[LX_KEY_COUNT], prev_keys[LX_KEY_COUNT];
    bool mouse[LX_MOUSE_COUNT], prev_mouse[LX_MOUSE_COUNT];
    LxVec2 mouse_pos, prev_mouse_pos, mouse_delta_accum;
    bool mouse_lock_want, mouse_lock_blocked, mouse_locked;   /* lx_mouse_lock: the platform hides the cursor and keeps it centred */
    bool mouse_hide_want, mouse_hidden;                       /* lx_mouse_show(false), or a custom pointer image is drawn */
    float lock_cx, lock_cy;                                   /* where a locked pointer is held (< 0: window centre) */
    char mouse_image[LX_REF_MAX];
    float mouse_hot_x, mouse_hot_y, mouse_size;
    bool mouse_native;                                        /* the image above is the system's pointer now (no lag); else drawn by the game UI */
    bool focused;
    float wheel;
    uint32_t text[64];
    int text_count;
    int touch_count, prev_touch_count;
    LxVec2 touches[10], prev_touches[10];
    int width, height;
    float dpi_scale;
} LxInputState;
extern LxInputState g_lx_input;
void lx_input_set_platform_preview(int platform);          /* the editor: -1 = off */
void lx_input_set_touch_area(float x, float y, float w, float h);   /* the game view, window pixels */
void lx_input_emit_touch_controls(void);
void lx_gamekit_scene_gone(LxScene *s);   /* gamekit.c, from lx_scene_destroy: drop pointers into it */
void lx_gamekit_frame(LxScene *s, float dt, float real_dt);   /* gamekit.c, at the start of each simulated frame */                   /* into the game UI, from lx_game_ui_geometry */

/* gamepad state written by platform layers (Android) or polled by the input module */
#define LX_MAX_PADS 4
typedef struct LxPadState {
    bool connected;
    char name[64];
    bool buttons[LX_PAD_BUTTON_COUNT], prev_buttons[LX_PAD_BUTTON_COUNT];
    float axes[LX_PAD_AXIS_COUNT];
} LxPadState;
extern LxPadState g_lx_pads[LX_MAX_PADS];
extern bool g_lx_pad_polling_disabled; /* tests inject pad state directly */
void lx_input_begin_frame(void); /* copy current->prev, clear per-frame data */
void lx_input_push_char(uint32_t cp);

/* ---------- renderer frame API (Vulkan) ----------
 * Each frame: begin_frame -> any number of lx_render_scene -> optional UI -> end_frame. */
bool lx_renderer_begin_frame(void);  /* false = window minimised, skip frame */
void lx_renderer_end_frame(void);
void lx_renderer_wait_idle(void);
void lx_renderer_set_vsync(bool on);
void lx_renderer_set_low_latency(bool on);   /* editor: mailbox / fewest swap images, so dragging keeps up with the mouse */
bool lx_renderer_low_latency_mode(void);
void lx_renderer_wait_last_frame(void);      /* the previous frame done on the GPU (call before reading input) */

typedef struct LxUiVertex { float x, y, u, v; uint32_t color; } LxUiVertex;
/* the baked UI font atlas (src/gfx/font_atlas.h), shared by the editor and the game UI */
typedef struct LxBakedGlyph { uint32_t cp; uint16_t font, x, y, w, h; int16_t xoff, yoff; float advance; } LxBakedGlyph;
typedef struct LxBakedFont { float ascent, descent, line_height; } LxBakedFont;
typedef struct LxFontAtlas {
    const unsigned char *png; size_t png_size;
    const LxBakedGlyph *glyphs; int glyph_count;
    const LxBakedFont *fonts;    /* LX_FONT_COUNT: body, bold, small, title, mono */
    float scale;                 /* 1 or 2: atlas pixels per logical pixel */
} LxFontAtlas;
void lx_font_atlas_get(bool hi_dpi, LxFontAtlas *out);



typedef struct LxUiCmd {
    uint32_t texture;           /* 0 = font atlas, else id from lx_ui_texture_* */
    uint32_t index_offset, index_count;
    float clip[4];              /* x, y, w, h in pixels */
} LxUiCmd;
typedef struct LxUiDrawList {
    const LxUiVertex *vertices; int vertex_count;
    const uint32_t *indices; int index_count;
    const LxUiCmd *cmds; int cmd_count;
    LxVec4 clear_color;
} LxUiDrawList;

/* game UI host side (src/gameui): the player draws it over the window, the editor inside the viewport */
void lx_game_ui_use_atlas(bool hi_dpi);         /* which baked atlas is loaded as UI texture 0 */
void lx_game_ui_begin_frame(float vx, float vy, float vw, float vh, bool clear); /* viewport in window pixels */
typedef struct LxGameUiGeometry {
    const LxUiVertex *vertices; int vertex_count;
    const uint32_t *indices; int index_count;
    const LxUiCmd *cmds; int cmd_count;
} LxGameUiGeometry;
void lx_game_ui_geometry(LxGameUiGeometry *out); /* this frame's drawing, in window pixels */
void lx_game_ui_render(void);                    /* player: draw it on the swapchain */
void lx_game_ui_shutdown(void);
void lx_renderer_set_font_atlas(const uint8_t *alpha, int w, int h);
uint32_t lx_ui_texture_from_rgba(const uint8_t *rgba, int w, int h); /* thumbnails/icons */
void lx_ui_texture_free(uint32_t id);
uint32_t lx_ui_white_texture(void);              /* 1x1 white, for solid shapes */
void lx_renderer_draw_ui(const LxUiDrawList *list); /* draws onto the swapchain image */
/* Reads back the last presented swapchain image as RGBA8 (for screenshots/tests). */
bool lx_renderer_screenshot(const char *ppm_path);
int lx_renderer_validation_errors(void);

/* ---------- mesh internals ---------- */
typedef struct LxVertex {
    float px, py, pz;
    float nx, ny, nz;
    float u, v;
    float tx, ty, tz, tw;
    float u2, v2;   /* lightmap UVs (src/gfx/lightmap_uv.c) */
} LxVertex;

#define LX_MAX_LODS 4
typedef struct LxMeshLod {
    LxVertex *vertices;
    uint32_t *indices;
    int vertex_count, index_count;
    int solid_index_count;   /* collision uses only the first this many indices (0 = all): a terrain's skirts aren't solid */
    float screen_size;  /* use this LOD while projected size >= screen_size */
} LxMeshLod;

/* skinning data for an imported mesh part (src/model) */
typedef struct LxMeshSkin {
    int bone_count;
    char (*bones)[64];        /* bone names, looked up under the model's root */
    LxMat4 *inverse_bind;     /* mesh-local -> bone space at bind time */
    uint16_t (*joints)[4];    /* per vertex of lods[0] */
    float (*weights)[4];
} LxMeshSkin;

struct LxMesh {
    LxMeshSkin *skin;           /* skinned: deformed per object (lods[0] holds the bind pose) */
    bool dynamic;               /* vertices change every frame: the renderer streams them */
    uint32_t version;           /* bumped when dynamic vertices change */
    char ref[LX_REF_MAX];
    LxMeshLod lods[LX_MAX_LODS]; /* lods[0] = full detail */
    int lod_count;
    LxAabb bounds;
    void *gpu;                  /* renderer-owned buffers */
    /* lightmap UVs (u2, v2) */
    bool has_uv2;               /* every triangle has its own place in u2, v2 */
    bool uv2_generated;         /* made by the automatic unwrap (else the model's own) */
    int lm_charts, lm_pack_res; /* unwrap: charts, and the square (texels) its padding was measured in */
    float lm_world_size;        /* metres the 0..1 lightmap square spans at scale 1 (texel density) */
};
#define LX_MESH_VERTS(m) ((m)->lods[0].vertices)
#define LX_MESH_IDX(m) ((m)->lods[0].indices)
#define LX_MESH_VCOUNT(m) ((m)->lods[0].vertex_count)
#define LX_MESH_ICOUNT(m) ((m)->lods[0].index_count)

LxMesh *lx_mesh_create(const LxVertex *v, int vc, const uint32_t *idx, int ic, const char *ref);
LxMesh *lx_mesh_build_primitive(LxPrimitive p);
LxMesh *lx_mesh_load_obj(const char *path);
void lx_mesh_destroy(LxMesh *m);
void lx_renderer_mesh_release(LxMesh *m);
void lx_mesh_generate_lods(LxMesh *m);
/* lightmap UVs: automatic unwrap (replaces lods[0] with chart-split vertices and rebuilds the LODs; false for
 * skinned/dynamic meshes), and measuring UVs that came with the model */
bool lx_mesh_unwrap_lightmap(LxMesh *m);
void lx_mesh_lightmap_measure(LxMesh *m);
/* a static object scaled unevenly is lightmapped with its own unwrap of the mesh in its real proportions (cached;
 * the mesh itself when the scale is about even) */
LxMesh *lx_mesh_lightmap_variant(LxMesh *base, LxVec3 world_scale);
void lx_mesh_lightmap_variants_release(const LxMesh *base);
LxVec3 lx_mat4_scale_of(const LxMat4 *m);   /* lengths of the basis columns */

struct LxTexture {
    char ref[LX_REF_MAX];
    int width, height;
    uint8_t *pixels; /* RGBA8 */
    void *gpu;
};
uint8_t *lx_image_load(const char *path, int *w, int *h); /* RGBA8; PNG, JPEG, TGA, BMP */
uint8_t *lx_jpeg_decode(const uint8_t *data, size_t size, int *w, int *h);
uint8_t *lx_png_decode(const uint8_t *data, size_t size, int *w, int *h);
uint8_t *lx_png_encode(const uint8_t *rgba, int w, int h, size_t *out_size);
uint8_t *lx_zlib_inflate(const uint8_t *data, size_t size, size_t *out_len);   /* zlib stream (2-byte header) */
uint8_t *lx_image_resize(const uint8_t *rgba, int sw, int sh, int dw, int dh);   /* area-averaged */
uint8_t *lx_image_square(const uint8_t *rgba, int w, int h, int size);           /* centre-crop + resize */
int lx_image_alpha_kind(const uint8_t *rgba, int w, int h);   /* 0 opaque, 1 cut-out mask, 2 see-through */
bool lx_ico_write(const char *path, const uint8_t *rgba, int w, int h);            /* multi-size Windows icon */
void lx_renderer_texture_release(LxTexture *t);

struct LxSound {
    char ref[LX_REF_MAX];
    float *samples; /* mono float */
    int frame_count;
    int sample_rate;
};
LxSound *lx_sound_load_wav(const char *path);

/* ---------- scene internals ---------- */
typedef struct LxBehaviourInstance {
    void *state;
    bool started;
    const LxBehaviourDesc *desc;
} LxBehaviourInstance;

/* runtime-only physics bookkeeping per entity */
typedef struct LxPhysState {
    LxVec3 force, torque;       /* accumulated until the next step */
    LxVec3 last_pos;            /* pose written by the last step (detects scripts teleporting bodies) */
    LxQuat last_rot;
    float sleep_timer;
    bool asleep, has_last;
} LxPhysState;

typedef struct LxEntityData {
    uint32_t generation;
    bool alive, active;
    char name[LX_NAME_MAX];
    LxEntity parent, first_child, next_sibling, prev_sibling;
    LxVec3 position, euler, scale;
    LxQuat rotation;
    LxMat4 world;
    uint32_t comps;
    LxCamera camera;
    LxLight light;
    LxMeshRenderer mesh;
    LxAudioSource audio;
    LxBehaviourRef behaviour;
    LxCrowdComponent crowd;
    LxReflectionProbe probe;
    LxBakeVolume bvol;
    LxCollider collider;
    LxRigidbody body;
    LxCharacterController character;
    LxAnimator animator;
    struct LxAnimState *anim;     /* runtime: clip playback (src/model/anim.c) */
    struct LxSkinState *skin;     /* runtime: this object's deformed copy of a skinned mesh */
    LxStateGraph *sgraph;         /* State Graph component (heap: several slots with overrides) */
    struct LxFsmInstance *fsm;    /* runtime: running graphs */
    LxPhysState phys;
    LxBehaviourInstance binst;
    LxCrowd *crowd_sim;
    int audio_voice;  /* runtime voice index or -1 */
    uint32_t order;   /* creation order key */
    char tag[LX_TAG_MAX];
    int8_t layer;             /* 0..31: the collision matrix and every query see this */
    char prefab[LX_REF_MAX];  /* the prefab this object was made from ("" = none) */
    bool pending_destroy;     /* destroyed during the frame: removed when the frame ends */
    int16_t lm_index;         /* baked lighting: lightmap atlas, -1 = none */
    float lm_st[3];           /* its tile in the atlas: size, x, y (0..1) */
    int16_t vol_index;        /* Baked Lighting Volume: its baked probes (vol<i>.lxlv), -1 = not baked */
    LxTerrainComponent *terrain;   /* Terrain component (heap) */
    LxForgeMesh *forge;            /* Forge Mesh component (heap, with its arrays) */
    LxCutscene *cutscene;          /* Cutscene component (heap, with its arrays) */
    LxParticles *fx;               /* Particle System component (heap) */
    struct LxParticlesRun *fx_run;
    uint8_t generated;        /* made by the engine at run time, never saved or shown in the hierarchy: LX_GEN_* */
} LxEntityData;
#define LX_GEN_TERRAIN_CHUNK 1
#define LX_GEN_GRASS 2
#define LX_GEN_SCATTER 3
#define LX_GEN_FORGE_PART 4   /* a Forge Mesh's faces in material slots 1.. */
#define LX_GEN_CUTSCENE 5     /* a playing cutscene's camera */

/* ---------- particles (src/fx) ---------- */
struct LxStrBuf;
#define LX_PFX_HIST 32      /* where a moving effect has been: enough to place particles that were left behind */
typedef struct LxParticlesRun {   /* worked out while it plays; never saved */
    LxVec3 pos[LX_PFX_HIST];     /* newest first, one every hist_dt seconds */
    LxQuat rot[LX_PFX_HIST];
    float hist_dt, hist_t;       /* the time of pos[0] */
    bool ready, moved, was_active;
    float floor_y;
    double floor_checked;
    LxVec3 floor_at;
    double edit_clock;
} LxParticlesRun;
void lx_particles_update(LxScene *s, float dt);        /* a simulated frame */
void lx_particles_prepare(LxScene *s);                 /* before drawing: histories, floors, and time while editing */
void lx_particles_free(LxEntityData *d);
void lx_particles_copy_component(LxEntityData *dst, const LxEntityData *src);
void lx_particles_scene_start(LxScene *s, bool playing);
void lx_particles_write(struct LxStrBuf *sb, const LxParticles *p);
void lx_particles_read(LxParticles *p, const char *field, const char *value);
float lx_particle_layer_radius(const LxParticles *p, int layer);   /* metres from the object its particles can reach */
float lx_particles_light(const LxParticles *p);        /* how bright its light is now, 0..1+ */
/* a layer's settings as a table: saving, loading and the Inspector all go through it */
typedef enum { LX_PF_FLOAT, LX_PF_INT, LX_PF_BOOL, LX_PF_VEC3, LX_PF_COLOR } LxPfType;
typedef struct LxParticleField {
    const char *key, *label, *tip;
    LxPfType type;
    size_t offset;
    float min, max, step;
    int group;                  /* 0 when, 1 where, 2 moving, 3 look */
    const char *options;        /* ints: "A|B|C" */
} LxParticleField;
extern const LxParticleField LX_PARTICLE_FIELDS[];
extern const int LX_PARTICLE_FIELD_COUNT;
/* NULL = the setting matters; else why it does nothing here */
const char *lx_particle_field_off(const LxParticles *p, int layer, const LxParticleField *f);
bool lx_particle_preset_build(int index, LxParticles *p);
void lx_particle_preset_picture(int index, float *metres, float *seconds);   /* how to photograph it: how much to show, and when */
float lx_particle_preset_lift(int index);
int lx_particle_preset_aims(int index);

/* ---------- cutscenes (src/cutscene/cutscene.c) ---------- */
struct LxStrBuf;
LxShotPose lx_cutscene_bare_pose(LxScene *s, const LxShot *h, float t);
void lx_cutscene_update(LxScene *s, float dt, float real_dt);   /* the end of a simulated frame: over scripts and physics */
void lx_cutscene_scene_stop(LxScene *s);                        /* play mode ends */
void lx_cutscene_free(LxCutscene *c);
void lx_cutscene_copy_component(LxEntityData *dst, const LxEntityData *src);
void lx_cutscene_write(struct LxStrBuf *sb, const LxCutscene *c);
void lx_cutscene_read(LxCutscene *c, const char *field, const char *value);   /* a "cut.<field> = value" line */
LxEntity lx_cutscene_track_object(LxScene *s, LxCutTrack *t);
void lx_cutscene_sounds(const LxCutscene *c, float from, float to, bool join);
/* audio.c: a film's sounds - heard as they are, wherever the camera is. `end` is in the film's time */
void lx_audio_film_play(const char *clip_ref, float volume, float offset, float end);
void lx_audio_film_update(float time);   /* fades out the ones whose clip has ended */
void lx_audio_film_stop(void);
/* the editor's preview: poses the scene at a moment of the film, then puts every object back as it was */
typedef struct LxCutPreview LxCutPreview;
LxCutPreview *lx_cutscene_preview_begin(LxScene *s, LxCutscene *c, float time);
void lx_cutscene_preview_end(LxScene *s, LxCutPreview *p);
/* what a playing cutscene lays over the game's picture (src/gameui); NULL = nothing */
typedef struct LxFilmOverlay {
    float film_aspect, bars, black;
    bool side_bars, hide_hud, lock;
    char subtitle[LX_REF_MAX];
    float subtitle_alpha, skip;   /* skip: 0..1 while the skip button is held */
} LxFilmOverlay;
void lx_game_ui_film(const LxFilmOverlay *f);
void lx_input_block_actions(bool on);   /* input.c: actions and axes read as nothing */

/* ---------- Lux Forge (src/forge/forge.c) ---------- */
struct LxStrBuf;
void lx_forge_update(LxScene *s);                     /* rebuilds the meshes of Forge Meshes that changed; keeps their parts */
void lx_forge_component_free(LxForgeMesh *m);
LxForgeMesh *lx_forge_component_ensure(LxScene *s, LxEntity e);   /* empty, no shape made (loading) */
void lx_forge_copy_component(LxEntityData *dst, const LxEntityData *src);
LxMesh *lx_forge_mesh_ref(const char *ref);           /* "forge:<uid>/<slot>" */
bool lx_forge_is_building(const LxForgeMesh *m);   /* still made from its plan */
void lx_forge_write(struct LxStrBuf *sb, const LxForgeMesh *m);
void lx_forge_read(LxForgeMesh *m, const char *field, const char *value);   /* a "forge.<field> = value" line */
void lx_forge_shutdown(void);

/* ---------- Terrain (src/terrain/terrain.c) ---------- */
void lx_terrain_update(LxScene *s, LxVec3 focus, bool editing);   /* streams chunks around focus, keeps chunk objects in step */
void lx_terrain_scene_destroyed(LxScene *s);
LxVec3 lx_terrain_focus(LxScene *s, LxVec3 fallback);   /* the player while playing, else fallback */
void lx_terrain_component_free(LxTerrainComponent *t);
LxTerrainComponent *lx_terrain_component_ensure(LxScene *s, LxEntity e);   /* defaults only: no data made */
LxMesh *lx_terrain_mesh_ref(const char *ref);          /* "terrain:<id>/..." meshes and materials the terrain owns */
LxMaterial *lx_terrain_material_ref(const char *ref);
LxTexture *lx_terrain_texture_ref(const char *ref);
typedef struct LxTerrainGpuLayers {
    int count, size;           /* layers, texels along an edge */
    const uint8_t *a, *b;      /* count x size x size RGBA8: albedo (sRGB) + roughness; normal xy, height, ao */
    float tiling[LX_TERRAIN_LAYERS];
    float parallax_depth;      /* metres (0 = off) */
    uint32_t version;          /* changes when the layers change */
} LxTerrainGpuLayers;
const LxTerrainGpuLayers *lx_terrain_gpu_layers(const LxMaterial *m);   /* NULL: not a terrain material */

/* ---- reflection cards (src/gfx/cards.c): each object seen from its six sides, for traced reflections ---- */
#define LX_CARD_RES 32       /* texels a card is across */
#define LX_CARD_ATLAS 2048   /* the atlas all cards live in */
bool lx_cards_wanted(const LxMesh *m, const LxMaterial *mat);   /* solid / cut-out, not terrain */
void lx_cards_box(const LxMesh *m, LxVec3 *mn, LxVec3 *ext);  /* the box they look at (never flat) */
void lx_cards_capture(const LxMesh *m, const LxMaterial *mat, uint8_t *albedo, uint8_t *depth);   /* 6 cards: RGBA8 + R8 */
void lx_cards_begin_frame(uint32_t frame);
int lx_cards_lookup(const LxMesh *m, const LxMaterial *mat);  /* first of six tiles, -1 = not ready (queued) */
int lx_cards_capture_pending(int budget);
void lx_cards_forget_mesh(const LxMesh *m);
int lx_cards_take_dirty(int *tiles, int cap);                 /* tiles to upload */
void lx_cards_tile_pixels(int tile, uint8_t *albedo, uint8_t *depth);
void lx_cards_reset(void);
bool lx_cards_tex_sample(const char *ref, float u, float v, float out[4]);   /* a colour map, shrunk: linear rgba at uv */
float lx_cards_trace_box(const uint8_t *albedo, const uint8_t *depth, LxVec3 o, LxVec3 d, int steps, uint8_t rgb_out[3], int *face_out);
void lx_terrain_shutdown(void);
float lx_terrain_test_seams(LxScene *s, LxEntity e);   /* tests: worst mismatch along shared chunk edges */

/* ---------- Day-night sky and weather (src/scene/sky.c) ---------- */
typedef struct LxSkyEval {
    bool day_night;                /* the scene uses the Day-night sky */
    LxVec3 sun_dir, moon_dir;      /* towards them */
    LxVec3 sun_light, moon_light;  /* light arriving at the ground (colour * intensity), clouds included */
    LxVec3 zenith, horizon, ground;/* sky radiance overhead, at the horizon, from below: what the Gradient sky would be */
    LxVec3 fog;
    float ambient, fog_density, exposure_scale;
    float night;                   /* 0 day .. 1 night (the sun well below the horizon) */
    /* the weather as it is now (blending towards the scene's settings) */
    float coverage, density, ctype, rain, snow, lightning, mist, haze, wind_speed, wind_dir;
    float wetness, snow_cover;
    float cloud_shade;             /* how much sunlight the clouds take on average (0..1) */
    float wind_offset[2];          /* how far the clouds have drifted (m) */
    float flash;                   /* lightning: brightness of the flash now */
    LxVec3 bolt_dir;               /* towards the last bolt */
    float bolt_seed, bolt_age;     /* its shape; seconds since it struck (big = none) */
} LxSkyEval;
typedef struct LxSkyLive {
    bool started;                  /* the live weather has been set from the targets */
    float coverage, density, ctype, rain, snow, lightning, mist, haze, wind_speed;
    float wetness, snow_cover;
    float wind_offset[2];
    float flash_t, bolt_age, bolt_seed, bolt_dist;
    LxVec3 bolt_dir;
    float next_strike;             /* seconds until the next lightning */
    float thunder_in;              /* seconds until its thunder (<0 none) */
 float thunder_vol;
    int last_thunder;              /* the last thunder variant played */
    bool raining;                  /* the rain sound may be playing */
    float last_hour;               /* for the SUNRISE / SUNSET ... events */
    float last_sun_y;
    uint32_t rng;
    uint64_t eval_hash;
    LxSkyEval eval;
} LxSkyLive;
void lx_sky_prepare(LxScene *s);                       /* before rendering: evaluates the sky, drives the sun light */
void lx_sky_simulate(LxScene *s, float dt);            /* while playing: the clock, weather blending, lightning, events */
const LxSkyEval *lx_sky_eval(LxScene *s);
void lx_env_effective(LxScene *s, LxEnvironment *out); /* the environment with the Day-night sky's colours filled in */
LxVec3 lx_sky_atmosphere(LxVec3 dir, LxVec3 to_sun, float sun_irr, float haze, float height, LxVec3 ground_albedo, LxVec3 *transmittance);
LxSound *lx_sky_builtin_sound(const char *name);       /* "thunder", "thunder0".."thunder7", "rain_light", "rain_heavy" */
void lx_sky_stop(LxScene *s);                          /* play stopped: silence the rain */
void lx_audio_ambient(int slot, LxSound *snd, float volume);   /* a looping non-positional sound per slot (0..3); volume 0 stops it */
void lx_audio_play_oneshot_sound(LxSound *snd, LxVec3 pos, float volume);
float lx_audio_test_history(uint32_t written, float delay);   /* tests */

struct LxScene {
    char name[LX_NAME_MAX];
    LxEntityData *entities; /* slot 0 reserved */
    int capacity, count;    /* count = slots used incl. 0 */
    uint32_t *free_slots;
    int free_count, free_cap;
    uint32_t next_order;
    LxEnvironment env;
    uint32_t static_version;
    bool simulating;
    LxEntity first_root;      /* roots form a sibling list like children */
    LxEntity *order_cache;    /* alive entities in creation order */
    int order_count, order_cap;
    bool order_dirty;
    struct LxPhysicsWorld *physics;  /* created when simulation starts */
    float last_dt;                   /* last simulate() delta */
    struct LxGameplay *gameplay;     /* timers, tweens, deferred destroys (src/scene/gameplay.c) */
    bool in_update;                  /* inside lx_scene_simulate: destroys are deferred */
    LxBakeSettings bake;             /* baked lighting */
    char lightmap_ref[LX_REF_MAX];   /* folder of the baked lightmaps (lm0.lxlm ...), "" = none */
    int lightmap_count;
    int volume_count;                /* baked volumes in the same folder (vol0.lxlv ...) */
    uint32_t lightmap_version;       /* runtime: changes when lightmaps are baked or cleared */
    LxSkyLive sky;                   /* runtime: the Day-night sky and weather as they are now */
};

/* gameplay (src/scene/gameplay.c) */
void lx_gameplay_begin_frame(LxScene *s, float dt, float unscaled_dt);   /* timers */
void lx_gameplay_after_update(LxScene *s, float dt);                     /* tweens */
void lx_gameplay_end_frame(LxScene *s);                                  /* deferred destroys, save data */
void lx_gameplay_entity_destroyed(LxScene *s, LxEntity e);
void lx_gameplay_free(LxScene *s);
void lx_anim_free_entity(LxEntityData *d);                 /* src/model/anim.c: after a component is removed */
void lx_scene_animation_begin(LxScene *s);
void lx_anim_release(LxEntityData *d);                     /* the object is destroyed */

/* ---------------- poses (src/model/anim.c) ----------------
 * A pose is one local transform per node of a model's skeleton. Everything that can produce a pose - a
 * clip, a blend tree, an animator layer - produces one of these, so anything can be mixed with anything
 * else by the same weighted blend.
 *
 * Blending: begin, add each contributor with its weight, then end. Positions and scales are a weighted
 * mean; rotations are accumulated with their signs aligned and normalised at the end, which is the usual
 * nlerp blend and is what makes a blend tree's output continuous as its weights move. Weights need not
 * sum to 1 - the result is divided by the total - so a caller can hand out raw weights and not care. */
typedef struct LxPose {
    LxVec3 *pos;
    LxQuat *rot;
    LxVec3 *scl;
    int count;      /* nodes; the arrays are this long */
} LxPose;

/* foot grounding, as two rules (anim_ik.c) */
#define LX_FOOT_IK_BAND 0.12f   /* a foot this far above the ground is in the air and is left there */
float lx_ik_ground_weight(float foot_above_target, float band);
/* root motion: the step the root took, with the jump at a clip's loop point handled (anim.c) */
LxVec3 lx_root_motion_step(LxVec3 prev, LxVec3 now, bool wrapped, LxVec3 last_step);
float lx_root_motion_turn(float prev, float now, bool wrapped, float last_step);
float lx_ik_hip_drop(float reach, float leg_length);

bool lx_pose_alloc(LxPose *p, int nodes);   /* false when it cannot allocate; a zeroed pose is safe to free */
void lx_pose_free(LxPose *p);
void lx_pose_rest(LxPose *p, const LxModel *m);          /* the model's own rest pose */
void lx_pose_copy(LxPose *dst, const LxPose *src);
void lx_pose_blend_begin(LxPose *acc, float *total);
void lx_pose_blend_add(LxPose *acc, const LxPose *in, float weight, float *total);
/* Divides through by the total weight. With no weight at all the pose is left as `fallback` (or
 * untouched when that is NULL), so a blend tree with every weight at zero still poses the skeleton. */
void lx_pose_blend_end(LxPose *acc, float total, const LxPose *fallback);
LxMesh *lx_model_mesh_ref(const char *ref);                 /* "Models/x.fbx#mesh3" (src/model/model.c) */
void lx_models_clear(void);
LxMesh *lx_skin_mesh_for(LxScene *s, LxEntity e);           /* the deformed mesh to draw, or NULL */
LxMesh *lx_skin_mesh_of(LxEntityData *d);
bool lx_gameplay_defer_destroy(LxScene *s, LxEntity e);   /* true: queued until the frame ends */
void lx_prefab_cache_clear(void);                          /* after a prefab file changes */
/* serialize.c: entities from scene/prefab text added to an existing scene; returns the first root */
LxEntity lx_scene_deserialize_into(LxScene *s, const char *text, LxEntity parent);
float lx_gameplay_scale_dt(float dt);

/* physics (src/physics) */
void lx_physics_simulate(LxScene *s, float dt);   /* fixed steps + events; called by lx_scene_simulate */
void lx_physics_world_free(LxScene *s);
/* script modules (src/script/module.c): compiled game scripts loaded at runtime */
#if defined(_WIN32) && (defined(__x86_64__) || defined(_M_X64))
#define LX_MODULE_ABI "x86_64-windows"
#elif defined(__x86_64__) || defined(_M_X64)
#define LX_MODULE_ABI "x86_64-sysv"
#elif defined(__aarch64__) || defined(_M_ARM64)
#define LX_MODULE_ABI "arm64"
#else
#define LX_MODULE_ABI "unsupported"
#endif
typedef struct LxModule LxModule;
LxModule *lx_module_load(const void *data, size_t size, char *err, size_t err_cap);
void *lx_module_symbol(const LxModule *m, const char *name);
bool lx_module_contains(const LxModule *m, const void *p);
void lx_module_unload(LxModule *m);
const void *lx_script_api_symbol(const char *name);   /* src/script/script_api.c */
int lx_script_api_count(void);
bool lx_scripts_load(const char *path);                /* registers the module's behaviours */
bool lx_scripts_load_memory(const void *data, size_t size, char *err, size_t err_cap);
void lx_scripts_unload(void);
bool lx_scripts_loaded(void);
void lx_behaviours_drop_module(const LxModule *m);     /* forget behaviours whose code is in m */

/* behaviours (src/scene/behaviours.c): physics events */
void lx_behaviour_collision_enter(LxScene *s, LxEntity self, const LxCollision *c);
void lx_behaviour_collision_exit(LxScene *s, LxEntity self, LxEntity other);
void lx_behaviour_trigger(LxScene *s, LxEntity self, LxEntity other, bool enter);
void lx_behaviour_fixed_update(LxScene *s, float fixed_dt);

LxEntityData *lx_entity_data(const LxScene *s, LxEntity e);
#define LX_INDEX_BITS 20u
#define LX_INDEX_MASK ((1u << LX_INDEX_BITS) - 1u)
LxEntity lx_entity_make(uint32_t index, uint32_t gen);

/* ---------- geometry acceleration (shared by GI + acoustics) ---------- */
typedef struct LxBvhNode {
    LxAabb bounds;
    int left_or_first; /* inner: left child index, leaf: first tri */
    int count;         /* 0 = inner */
} LxBvhNode;

typedef struct LxTriMaterial {
    LxVec3 albedo;
    LxVec3 emissive;
    float absorption, transmission;
} LxTriMaterial;

typedef struct LxBvh {
    LxVec3 *v0, *e1, *e2; /* triangle as v0 + edges */
    LxVec3 *normals;
    uint16_t *mat_index;
    int *tri_index;
    int tri_count;
    LxBvhNode *nodes;
    int node_count;
    LxTriMaterial *materials;
    uint32_t *tri_albedo;   /* GI builds: each triangle's own colour from its part of the texture (sRGB packed), or NULL */
    int material_count;
    LxAabb bounds;
} LxBvh;

/* a triangle's diffuse colour for bounce light (GI builds: its part of the texture; otherwise its material's) */
LxVec3 lx_bvh_tri_albedo(const LxBvh *b, int tri);
typedef struct LxHit {
    float t;
    int tri;
    float u, v;
} LxHit;

void lx_bvh_build_from_scene(LxBvh *bvh, LxScene *s);
void lx_bvh_build_gi(LxBvh *bvh, LxScene *s);   /* without terrain chunks */
void lx_bvh_build_light(LxBvh *bvh, LxScene *s);   /* without see-through materials (glass, smoke): what light can't pass */
/* terrain heights for threads (GI): prepared on the main thread, read-only afterwards */
typedef struct LxTerrainQuery {
    int n;
    struct { void *data; LxMat4 world, inv; LxVec3 albedo; float cell; } t[8];
} LxTerrainQuery;
int lx_terrain_query_prepare(LxScene *s, LxTerrainQuery *q);
bool lx_terrain_query(const LxTerrainQuery *q, float x, float z, float *y, LxVec3 *normal, LxVec3 *albedo);
uint64_t lx_terrain_signature(LxScene *s);   /* changes when any terrain's heights (or chunks) change */
void lx_bvh_build_moving(LxBvh *b, LxScene *s);
bool lx_gi_moving_takes(LxScene *s, int entity_index);   /* a moving object big enough (and not a camera's view model) for GI */
bool lx_bvh_refit_moving(LxBvh *b, LxScene *s);   /* same objects, new poses: refit (false: build again) */   /* moving objects' current triangles (GI, rebuilt as they move) */
void lx_bvh_free(LxBvh *bvh);
bool lx_bvh_intersect(const LxBvh *bvh, LxRay ray, float tmax, LxHit *hit);
bool lx_bvh_occluded(const LxBvh *bvh, LxRay ray, float tmax);

/* ---------- lightmapper (src/gi/lightmapper.c) ---------- */
typedef struct LxLmLight {
    LxLightType type;
    LxLightMode mode;
    LxVec3 color, pos, dir;   /* colour * intensity; dir = where the light points */
    float range, cos_outer;   /* spot cone */
    float radius, cos_size;   /* soft shadows: point/spot sphere radius; directional cos(half its angle) */
    int entity;
    int mask_channel;         /* Mixed lights: shadowmask channel in Baked Lighting Volumes (0..3), -1 none */
} LxLmLight;
#define LX_VOLUME_MAX_RES 64
#define LX_MAX_BAKE_VOLUMES 8
typedef struct LxLmVolume { int entity; int n[3]; int first; } LxLmVolume;
typedef struct LxLmTile { int entity, atlas, x, y, size; } LxLmTile;
#define LX_LM_ACC 16
typedef struct LxLightmapBake {
    LxBakeSettings set;
    int bounces;
    LxBvh bvh;
    LxLmLight *lights;
    int light_count, light_cap;
    LxVec3 sky_zenith, sky_horizon, ground;
    float ambient, eps;
    bool sky_separate;        /* Day-night: texels keep how much sky they see (the shader lights it with the sky of the moment) */
    int atlas_size, atlas_count;
    LxLmTile *tiles;
    int tile_count;
    int texel_count;          /* atlas_count * atlas_size^2 */
    float *texels;            /* 12 per texel: position, valid; normal, texel size (m); face normal, 0 */
    int *owner;               /* tile of each texel, -1 = none */
    float *accum;             /* LX_LM_ACC per texel: irradiance sum rgb, samples; direction sum xyz, back-face hits; open (AO), direct rgb (Baked lights straight on); sky seen (x pi), -, -, - */
    float *color, *dir;       /* resolved: RGBA per texel */
    /* Baked Lighting Volumes: 3D textures of light, traced after the texels (work items texel_count + voxel) */
    LxLmVolume *vols;
    int vol_count, vol_cap;
    int voxel_count;
    float *vox_pos;           /* 4 per voxel: position, 1 */
    float *vox_acc;           /* 20 per voxel: SH red / green / blue (L0, y, z, x), samples, back-face hits, -, -, shadowmask 0..3 */
    float *vox_out;           /* resolved: 16 per voxel: SH red / green / blue, shadowmask */
} LxLightmapBake;
LxLightmapBake *lx_lightmap_prepare(LxScene *s);
void lx_lightmap_trace_cpu(LxLightmapBake *b, int first, int count, uint32_t sample);
void lx_lightmap_resolve(LxLightmapBake *b);
bool lx_lightmap_apply(LxLightmapBake *b, LxScene *s, const char *dir_ref);
void lx_lightmap_bake_free(LxLightmapBake *b);
bool lx_lightmap_write(const char *path, int size, const float *color, const float *dir);
/* a volume's 3D textures: <dir>/vol<i>.lxlv = magic, version, nx, ny, nz, then 4 layers of RGBA half floats
 * (SH red, green, blue, shadowmask), each nz * ny * nx */
bool lx_volume_write(const char *path, const int n[3], const float *voxels16);
uint16_t *lx_volume_read(const char *path, int n[3]);
uint16_t *lx_lightmap_read(const char *path, int *size);   /* 2 layers of RGBA half floats */
float lx_lightmap_half(uint16_t h);
uint32_t lx_lightmap_epoch(void);
void lx_renderer_set_preview(bool on);   /* asset thumbnails: no GI, lightmaps or probes of their own */
bool lx_renderer_can_draw_view(void);     /* this frame has room for another view */   /* changes whenever lightmaps are written or cleared (the renderer reloads) */
/* renderer: GPU tracing of a bake (false: no GPU, the CPU does it) */
bool lx_renderer_lightmap_begin(const LxLightmapBake *b);
void lx_renderer_lightmap_trace(LxLightmapBake *b, int first, int count, uint32_t sample);
bool lx_renderer_lightmap_end(LxLightmapBake *b, bool read_back);

/* ---------- GI (src/gi/gi.c): Live GI ---------- */
#define LX_GI_CASCADES 2
typedef struct LxGiVolume {
    LxVec3 origin, cell_size;   /* the far level (the shader's whole grid) */
    int res[3];
    const float *sh;    /* res.x*res.y*res.z cells x 12 floats (L1 SH: 4 coeffs x RGB, channel-major) */
    uint32_t version;   /* bumps when data changes */
    const float *vis;   /* per cell: distance to the first surface along +x -x +y -y +z -z, in cells (walls stop leaks) */
    uint32_t vis_version;
    bool valid;
    struct {            /* the finer levels around the camera (0 is the finest): res^3 cells each */
        bool on;
        LxVec3 origin;
        float cell;
        int res;
        const float *sh, *vis;
        uint32_t version, vis_version;
        const float *sdf;   /* its distance field: (2 res)^3 voxels of half a cell, in metres (contact shadows in the shader) */
        uint32_t sdf_version;
    } casc[LX_GI_CASCADES];
} LxGiVolume;
void lx_gi_init(void);
void lx_gi_shutdown(void);
void lx_gi_update(LxScene *s, const LxGraphicsSettings *g, LxVec3 eye);
void lx_gi_set_view_dir(LxVec3 fwd);   /* the camera's forward: levels slide towards what it looks down (or up) at */
const LxGiVolume *lx_gi_volume(void);
int lx_gi_last_ray_count(void);
int lx_gi_moving_triangles(void);   /* moving objects' triangles in GI this frame (tests) */
LxVec3 lx_gi_irradiance(LxVec3 p, LxVec3 n, bool walls);
bool lx_gi_sh_at(LxVec3 p, LxVec3 n, bool walls, float out[12]);   /* the shader's GI lookup on the CPU (tests) */
float lx_gi_eval_l1(const float *c, LxVec3 n);   /* one channel's irradiance from L1 SH (never negative) */
void lx_gi_set_walls(bool on);   /* tests: false = no walls between probes */
/* Live GI on the GPU. gi.c still builds the distance fields, the surface cache's list and the probes' walls, picks
 * which probes update and blends their results into the history; the renderer runs the rays: it lights the surface
 * cache and traces the picked probes in compute shaders (gi_light.comp, gi_probe.comp), and hands the probes'
 * estimates back (lx_gi_gpu_apply) once the frame that traced them has finished. */
#define LX_GI_GPU_LEVELS 3
#define LX_GI_GPU_JOBS 8192
typedef struct LxGiGpuJob { uint32_t level, probe, rays, gen; float quat[4]; } LxGiGpuJob;   /* 32 bytes, as the shader reads it */
typedef struct LxGiGpuLevel {
    bool on;
    float origin[3], scell, pcell, far;
    int sres[3], pres[3], bres[3];
    const float *sdf;          /* sres voxels: signed distance (world units) */
    const uint8_t *bricks;     /* bres bricks: empty-space distance */
    const float *sh;           /* pres probes x 12 */
    const uint8_t *cls;        /* pres probes: 0 buried */
    const uint32_t *surf;      /* nsurf x 4: voxel, albedo (rgba8), normal (oct snorm16x2), glow (rgb9e5) */
    int nsurf;
    uint32_t sdf_version, surf_version, sh_version, gen;
    int relight_first, relight_count;   /* this frame's share of the surface list to light (wrapping) */
    bool clear;                         /* the surface list changed: the light volume starts from nothing */
} LxGiGpuLevel;
typedef struct LxGiGpuWork {
    bool active;
    LxGiGpuLevel lev[LX_GI_GPU_LEVELS];
    float lights[64][12];      /* (pos, kind), (dir, cos cone), (colour, range) */
    int nlights;
    float sky[12];             /* (zenith, ambient), (horizon, -), (ground, -) */
    bool bounce;               /* the surfaces take the probes' light too (more than one bounce) */
    int njobs;
    const LxGiGpuJob *jobs;
} LxGiGpuWork;
void lx_gi_set_gpu(bool on);     /* the renderer has the compute pipelines: the rays run there */
bool lx_gi_gpu(void);
const LxGiGpuWork *lx_gi_gpu_work(void);   /* this frame's, after lx_gi_update */
void lx_gi_gpu_apply(const LxGiGpuJob *jobs, const float *results, int n);   /* 12 floats per job */
void lx_gi_gpu_emulate(void);    /* tests: run this frame's GPU work on the CPU and apply it */
float lx_gi_dfao(LxVec3 p, LxVec3 n);   /* the shader's contact occlusion on the CPU (tests) */
float lx_gi_last_ms(void);

/* ---------- builtin behaviours / crowd rendering ---------- */
int lx_crowd_positions(const LxCrowd *c, const LxVec3 **pos, const LxVec3 **vel);

/* ---------- text key/value files (.lxscene, .lxmat, .lxproj) ----------
 * Format: "[section]" lines and "key = value" lines; '#' starts a comment. */
typedef struct LxStrBuf { char *data; size_t len, cap; } LxStrBuf;
void lx_sb_printf(LxStrBuf *sb, const char *fmt, ...);
/* Returns 0 at end, 1 for key/value (key,val filled), 2 for a [section] (key = section name). */
int lx_kv_next(const char **cursor, char *key, size_t kcap, char *val, size_t vcap);
LxVec3 lx_parse_vec3(const char *s);
LxVec4 lx_parse_vec4(const char *s);
bool lx_parse_bool(const char *s);

bool lx_take_scene_request(char *out, size_t cap);   /* editor Play mode: Load Scene / Quit from the game */
bool lx_take_quit_request(void);
#include "model/anim_graph.h"
#include "fsm/fsm.h"

/* ---------- engine state ---------- */
void lx_engine_set_project(const LxProject *p);

bool lx_project_template_build(int tpl, const char *assets, LxScene *s);
#endif
