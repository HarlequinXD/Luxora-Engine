/* =====================================================================
 *  Luxora Engine — public C API
 *  Everything a game needs: core, input, assets, scene, behaviours,
 *  rendering, global illumination, acoustics, crowds and projects.
 * ===================================================================== */
#ifndef LUXORA_H
#define LUXORA_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include "lx_math.h"

#ifdef __cplusplus
extern "C" {
#endif

#define LX_VERSION_MAJOR 0
#define LX_VERSION_MINOR 1
#define LX_VERSION_PATCH 0
#define LX_VERSION_STRING "0.1.0"

#define LX_NAME_MAX 64
#define LX_REF_MAX 160
#define LX_PATH_MAX 512

/* ===================================================================
 *  Core
 * =================================================================== */
typedef enum LxLogLevel { LX_LOG_INFO, LX_LOG_WARN, LX_LOG_ERROR } LxLogLevel;
typedef void (*LxLogSink)(LxLogLevel level, const char *msg, void *user);

void lx_log(LxLogLevel level, const char *fmt, ...);
void lx_log_add_sink(LxLogSink sink, void *user);
#define LX_INFO(...)  lx_log(LX_LOG_INFO, __VA_ARGS__)
#define LX_WARN(...)  lx_log(LX_LOG_WARN, __VA_ARGS__)
#define LX_ERROR(...) lx_log(LX_LOG_ERROR, __VA_ARGS__)

void *lx_alloc(size_t size);
void *lx_calloc(size_t count, size_t size);
void *lx_realloc(void *p, size_t size);
void lx_free(void *p);
char *lx_strdup(const char *s);
void lx_strcpy(char *dst, size_t cap, const char *src);
bool lx_str_icontains(const char *hay, const char *needle);   /* ASCII case ignored; an empty needle is in everything */

/* Files and directories (UTF-8 paths, '/' separators accepted everywhere) */
typedef struct LxDirEntry { char name[256]; bool is_dir; uint64_t size; } LxDirEntry;
char *lx_file_read(const char *path, size_t *out_size); /* NUL-terminated, free with lx_free */
bool lx_file_write(const char *path, const void *data, size_t size);
bool lx_file_exists(const char *path);
uint64_t lx_file_size(const char *path);   /* 0 if missing */
bool lx_dir_exists(const char *path);
bool lx_mkdir_p(const char *path);
bool lx_path_remove(const char *path); /* file or directory (recursive) */
bool lx_path_rename(const char *from, const char *to);
int lx_dir_list(const char *path, LxDirEntry **out_entries); /* sorted: dirs first; free with lx_free */
void lx_path_join(char *out, size_t cap, const char *a, const char *b);
const char *lx_path_filename(const char *path);
const char *lx_path_ext(const char *path); /* ".png" or "" */
void lx_path_parent(char *out, size_t cap, const char *path);
const char *lx_home_dir(void);
const char *lx_exe_dir(void);   /* folder of the running program ("" if unknown) */

double lx_time(void);  /* seconds, monotonic */
void lx_sleep_ms(int ms);

/* Job system: work is split into [begin,end) ranges and run on all cores. */
typedef void (*LxJobFn)(void *user, int begin, int end, int thread_index);
void lx_jobs_init(int threads); /* 0 = number of cores - 1 */
void lx_jobs_shutdown(void);
int lx_jobs_thread_count(void); /* worker threads + calling thread */
void lx_parallel_for(int count, int grain, LxJobFn fn, void *user);

/* ===================================================================
 *  Input
 * =================================================================== */
typedef enum LxKey {
    LX_KEY_UNKNOWN = 0,
    LX_KEY_A = 'A', LX_KEY_B, LX_KEY_C, LX_KEY_D, LX_KEY_E, LX_KEY_F, LX_KEY_G, LX_KEY_H, LX_KEY_I,
    LX_KEY_J, LX_KEY_K, LX_KEY_L, LX_KEY_M, LX_KEY_N, LX_KEY_O, LX_KEY_P, LX_KEY_Q, LX_KEY_R,
    LX_KEY_S, LX_KEY_T, LX_KEY_U, LX_KEY_V, LX_KEY_W, LX_KEY_X, LX_KEY_Y, LX_KEY_Z,
    LX_KEY_0 = '0', LX_KEY_1, LX_KEY_2, LX_KEY_3, LX_KEY_4, LX_KEY_5, LX_KEY_6, LX_KEY_7, LX_KEY_8, LX_KEY_9,
    LX_KEY_SPACE = ' ',
    LX_KEY_ESCAPE = 128, LX_KEY_ENTER, LX_KEY_TAB, LX_KEY_BACKSPACE, LX_KEY_DELETE, LX_KEY_INSERT,
    LX_KEY_LEFT, LX_KEY_RIGHT, LX_KEY_UP, LX_KEY_DOWN, LX_KEY_HOME, LX_KEY_END, LX_KEY_PAGE_UP, LX_KEY_PAGE_DOWN,
    LX_KEY_SHIFT, LX_KEY_CTRL, LX_KEY_ALT,
    LX_KEY_F1, LX_KEY_F2, LX_KEY_F3, LX_KEY_F4, LX_KEY_F5, LX_KEY_F6, LX_KEY_F7, LX_KEY_F8,
    LX_KEY_F9, LX_KEY_F10, LX_KEY_F11, LX_KEY_F12,
    LX_KEY_COUNT
} LxKey;

typedef enum LxMouseButton { LX_MOUSE_LEFT, LX_MOUSE_RIGHT, LX_MOUSE_MIDDLE, LX_MOUSE_COUNT } LxMouseButton;

bool lx_key_down(LxKey k);
bool lx_key_pressed(LxKey k);  /* went down this frame */
bool lx_key_released(LxKey k);
bool lx_mouse_down(LxMouseButton b);
bool lx_mouse_pressed(LxMouseButton b);
bool lx_mouse_released(LxMouseButton b);
LxVec2 lx_mouse_pos(void);
LxVec2 lx_mouse_delta(void);
/* The mouse pointer (the State Graph's "Set Mouse" action uses these).
   Lock: for mouse look - hidden and held in the game view; lx_mouse_delta keeps reporting movement.
   Show/hide: the pointer moves freely but isn't drawn. Image: a picture drawn as the pointer (a texture asset,
   "" for the normal arrow); the hotspot is where in the picture it points (0..1 from its top-left), size in game UI units.
   In the editor's Play mode Escape gives the pointer back (click the game view to take it again). */
void lx_mouse_lock(bool lock);
bool lx_mouse_locked(void);       /* locked right now (the window has focus, nothing blocks it) */
bool lx_mouse_lock_wanted(void);
void lx_mouse_show(bool show);
bool lx_mouse_shown(void);
void lx_mouse_set_image(const char *texture_ref, float hotspot_x, float hotspot_y, float size);
const char *lx_mouse_image(void);
float lx_mouse_wheel(void);
int lx_touch_count(void);
LxVec2 lx_touch_pos(int index);
typedef enum LxTouchPhase { LX_TOUCH_NONE, LX_TOUCH_BEGAN, LX_TOUCH_MOVED, LX_TOUCH_STATIONARY, LX_TOUCH_ENDED } LxTouchPhase;
LxTouchPhase lx_touch_phase(int index);   /* ENDED on the frame the finger lifts (lx_touch_last_pos says where) */
LxVec2 lx_touch_delta(int index);         /* window pixels moved this frame */
LxVec2 lx_touch_last_pos(int index);
const uint32_t *lx_text_input(int *count); /* unicode codepoints typed this frame */
void lx_window_size(int *w, int *h);
float lx_dpi_scale(void);

/* ===================================================================
 *  Input manager
 *  Name what the player does (actions like "Jump", axes like "MoveX"), bind each name to
 *  any number of keys, mouse buttons/axes, gamepad buttons/sticks and touch controls, and
 *  read it in game code with one call:
 *
 *      if (lx_action_pressed("Jump")) jump();
 *      LxVec2 move = lx_axis2("MoveX", "MoveY");
 *
 *  Bindings live in the project (ProjectSettings/input.lxinput) and are edited in the
 *  editor's Input Manager window. New projects start with sensible defaults.
 * =================================================================== */
typedef enum LxGamepadButton {
    LX_PAD_A, LX_PAD_B, LX_PAD_X, LX_PAD_Y, LX_PAD_LB, LX_PAD_RB, LX_PAD_BACK, LX_PAD_START,
    LX_PAD_LSTICK, LX_PAD_RSTICK, LX_PAD_UP, LX_PAD_DOWN, LX_PAD_LEFT, LX_PAD_RIGHT, LX_PAD_GUIDE,
    LX_PAD_BUTTON_COUNT
} LxGamepadButton;

typedef enum LxGamepadAxis {
    LX_PAD_LEFT_X, LX_PAD_LEFT_Y, LX_PAD_RIGHT_X, LX_PAD_RIGHT_Y, LX_PAD_LT, LX_PAD_RT, LX_PAD_AXIS_COUNT
} LxGamepadAxis; /* sticks: -1..1 with +Y = up; triggers: 0..1 */

typedef enum LxMouseAxis { LX_MOUSE_AXIS_X, LX_MOUSE_AXIS_Y, LX_MOUSE_AXIS_WHEEL } LxMouseAxis;

typedef enum LxBindingType {
    LX_BIND_KEY,            /* code = LxKey */
    LX_BIND_KEY_AXIS,       /* code = positive key, code2 = negative key */
    LX_BIND_MOUSE_BUTTON,   /* code = LxMouseButton */
    LX_BIND_MOUSE_AXIS,     /* code = LxMouseAxis (per-frame delta) */
    LX_BIND_PAD_BUTTON,     /* code = LxGamepadButton */
    LX_BIND_PAD_AXIS,       /* code = LxGamepadAxis */
    LX_BIND_TOUCH_BUTTON,   /* code = touch control index */
    LX_BIND_TOUCH_STICK_X,  /* code = touch control index */
    LX_BIND_TOUCH_STICK_Y,
    LX_BIND_TYPE_COUNT
} LxBindingType;

typedef struct LxBinding {
    LxBindingType type;
    int code, code2;
    float scale;            /* multiplier, negative to invert */
} LxBinding;

#define LX_MAX_ACTIONS 64
#define LX_MAX_ACTION_BINDINGS 8
#define LX_MAX_TOUCH_CONTROLS 16

typedef struct LxInputAction {
    char name[32];
    bool is_axis;           /* false = button action, true = analog axis (-1..1) */
    LxBinding bindings[LX_MAX_ACTION_BINDINGS];
    int binding_count;
    float dead_zone;        /* axes: values below this read as 0 */
    float sensitivity;      /* axes: overall multiplier */
} LxInputAction;

typedef enum LxTouchControlType { LX_TOUCH_BUTTON, LX_TOUCH_STICK, LX_TOUCH_LOOK_AREA } LxTouchControlType;
typedef struct LxTouchControl {
    char name[32];
    LxTouchControlType type;
    float x, y;             /* centre, 0..1 of the screen (look areas: left/top corner) */
    float size;             /* radius as a fraction of the screen's short side (look areas: width) */
    float height;           /* look areas only: height fraction */
} LxTouchControl;

typedef struct LxInputMap {
    LxInputAction actions[LX_MAX_ACTIONS];
    int action_count;
    LxTouchControl touch[LX_MAX_TOUCH_CONTROLS];
    int touch_count;
    float trigger_threshold;    /* analog value that counts as "pressed" for button actions */
    int touch_controls_mode;    /* 0 auto (touch devices), 1 always, 2 never */
} LxInputMap;

typedef enum LxInputDevice { LX_DEVICE_KEYBOARD_MOUSE, LX_DEVICE_GAMEPAD, LX_DEVICE_TOUCH } LxInputDevice;

/* game API */
bool lx_action_down(const char *action);
bool lx_action_pressed(const char *action);   /* this frame */
bool lx_action_released(const char *action);
float lx_axis(const char *axis);                 /* -1..1 (mouse axes may exceed) */
LxVec2 lx_axis2(const char *x_axis, const char *y_axis);  /* with radial dead zone */
LxInputDevice lx_input_last_device(void);       /* for showing the right button prompts */

/* gamepads (up to 4) */
int lx_gamepad_count(void);
bool lx_gamepad_connected(int pad);
const char *lx_gamepad_name(int pad);
bool lx_gamepad_button(int pad, LxGamepadButton b);
float lx_gamepad_axis(int pad, LxGamepadAxis a);
void lx_gamepad_rumble(int pad, float low, float high, float seconds);

/* mapping */
LxInputMap *lx_input_map(void);
void lx_input_map_defaults(LxInputMap *map);
bool lx_input_map_save(const LxInputMap *map, const char *path);
bool lx_input_map_load(LxInputMap *map, const char *path);
LxInputAction *lx_input_find(LxInputMap *map, const char *name);
LxInputAction *lx_input_add_action(LxInputMap *map, const char *name, bool is_axis);
bool lx_input_add_binding(LxInputAction *a, LxBinding b);
void lx_input_update(float dt);                  /* called by the engine once per frame */
bool lx_input_touch_controls_visible(void);
void lx_input_draw_touch_controls(void);         /* runtime overlay on touch devices */
/* names for display and file storage */
const char *lx_key_name(LxKey k);
const char *lx_pad_button_name(LxGamepadButton b);
const char *lx_pad_axis_name(LxGamepadAxis a);
const char *lx_mouse_button_name(LxMouseButton b);
const char *lx_mouse_axis_name(LxMouseAxis a);
const char *lx_binding_type_name(LxBindingType t);
void lx_binding_describe(const LxInputMap *map, const LxBinding *b, char *out, size_t cap);
/* "press any input" capture for rebinding UIs: returns true and fills `out` when something is pressed */
bool lx_input_capture(LxBinding *out, bool want_axis);

/* ===================================================================
 *  Assets
 *  References are strings: "builtin:cube", "Meshes/rock.obj",
 *  "Materials/stone.lxmat", "Textures/stone.png", "Sounds/step.wav".
 *  Paths are relative to the project's Assets folder.
 * =================================================================== */
typedef struct LxMesh LxMesh;
typedef struct LxTexture LxTexture;
typedef struct LxSound LxSound;

typedef enum LxPrimitive {
    LX_PRIM_CUBE, LX_PRIM_SPHERE, LX_PRIM_PLANE, LX_PRIM_CYLINDER, LX_PRIM_CAPSULE, LX_PRIM_COUNT
} LxPrimitive;

/* How a material treats see-through pixels. Alpha is the Color's alpha x the Color Map's alpha (x a crowd tint's). */
typedef enum LxBlendMode {
    LX_BLEND_OPAQUE,         /* alpha ignored */
    LX_BLEND_CUTOUT,         /* pixels under Alpha Cutoff are not there at all (leaves, fences, hair cards); sharp, sorted for free */
    LX_BLEND_FADE,           /* see-through by alpha, reflections and all (ghosts, fading out, smoke cards) */
    LX_BLEND_GLASS,          /* see-through by alpha but keeps its reflections and shine (windows, water, bottles) */
    LX_BLEND_ADDITIVE,       /* adds light (fire, glows, magic, lasers); casts no shadow */
    LX_BLEND_COUNT
} LxBlendMode;
const char *lx_blend_mode_name(LxBlendMode m);
bool lx_blend_see_through(LxBlendMode m);   /* Fade, Glass, Additive: drawn after the solid world, back to front */

typedef struct LxMaterial {
    char name[LX_NAME_MAX];
    LxVec4 albedo;           /* linear RGB + alpha (see blend_mode) */
    float metallic;
    float roughness;
    LxVec3 emissive;
    float emissive_strength;
    char albedo_map[LX_REF_MAX];
    char normal_map[LX_REF_MAX];
    char roughness_map[LX_REF_MAX];  /* green channel (a grayscale map, or the G of an AO/rough/metal pack) x roughness */
    char metallic_map[LX_REF_MAX];   /* blue channel x metallic */
    char ao_map[LX_REF_MAX];         /* red channel: ambient occlusion */
    char height_map[LX_REF_MAX];     /* red channel, white = high: parallax occlusion mapping */
    float uv_scale;
    float normal_strength;           /* 1 = as authored */
    bool normal_flip_green;          /* DirectX-style normal maps (green points down) */
    bool roughness_is_smoothness;    /* the roughness map is a gloss/smoothness map */
    float ao_strength;               /* 0..1 */
    float height_scale;              /* parallax depth in UV units (0.02 - 0.1 typical) */
    bool parallax_shadows;           /* the height field shadows itself from the sun */
    LxBlendMode blend_mode;
    float alpha_cutoff;              /* Cutout: alpha below this is cut away (0.5) */
    bool double_sided;               /* both faces drawn (leaves, cloth, glass panes); the back faces are lit as their own side */
    /* acoustics: fraction of sound energy absorbed on reflection (0..1) and blocked on transmission */
    float acoustic_absorption;
    float acoustic_transmission;
} LxMaterial;

void lx_assets_set_root(const char *assets_dir);
const char *lx_assets_root(void);
void lx_asset_path(char *out, size_t cap, const char *ref);
LxMesh *lx_asset_mesh(const char *ref);
LxMaterial *lx_asset_material(const char *ref);
LxTexture *lx_asset_texture(const char *ref);
LxSound *lx_asset_sound(const char *ref);
void lx_assets_reload(const char *ref); /* drop cached copy so it reloads */
void lx_assets_clear(void);

LxMaterial lx_material_default(void);
bool lx_material_save(const LxMaterial *m, const char *path);
bool lx_material_load(LxMaterial *m, const char *path);

LxAabb lx_mesh_bounds(const LxMesh *m);
int lx_mesh_triangle_count(const LxMesh *m);
int lx_mesh_lod_count(const LxMesh *m);
const char *lx_primitive_name(LxPrimitive p);

/* ===================================================================
 *  Scene
 * =================================================================== */
typedef uint32_t LxEntity; /* 0 = none */
#define LX_NULL_ENTITY 0u

typedef enum LxComponentBits {
    LX_COMP_CAMERA = 1 << 0,
    LX_COMP_LIGHT = 1 << 1,
    LX_COMP_MESH = 1 << 2,
    LX_COMP_AUDIO_SOURCE = 1 << 3,
    LX_COMP_AUDIO_LISTENER = 1 << 4,
    LX_COMP_BEHAVIOUR = 1 << 5,
    LX_COMP_CROWD = 1 << 6,
    LX_COMP_REFLECTION_PROBE = 1 << 7,
    LX_COMP_COLLIDER = 1 << 8,
    LX_COMP_RIGIDBODY = 1 << 9,
    LX_COMP_CHARACTER = 1 << 10,
    LX_COMP_ANIMATOR = 1 << 11,
    LX_COMP_STATE_GRAPH = 1 << 12,
    LX_COMP_BAKE_VOLUME = 1 << 13,
    LX_COMP_TERRAIN = 1 << 14,
    LX_COMP_FORGE = 1 << 15,    /* Lux Forge: a mesh modelled in the scene */
    LX_COMP_CUTSCENE = 1 << 16, /* a film: camera shots, moving objects, animation, sound and subtitles on a timeline */
    LX_COMP_PARTICLES = 1 << 17, /* fire, smoke, liquid, sparks, magic: layers of particles moved by the graphics card */
} LxComponentBits;

typedef struct LxCamera {
    float fov_deg, near_clip, far_clip;
    bool orthographic;
    float ortho_size;
    LxVec4 clear_color;
    int priority;          /* highest priority camera renders the game */
} LxCamera;

typedef enum LxLightType { LX_LIGHT_DIRECTIONAL, LX_LIGHT_POINT, LX_LIGHT_SPOT } LxLightType;
/* How a light takes part in baked lighting (like Unity/Bakery):
 *   Mixed    - lights everything in real time (with real-time shadows); its bounced light is baked
 *   Realtime - real time only; nothing of it is baked
 *   Baked    - everything is baked: lightmapped surfaces get no real-time light from it at all */
typedef enum LxLightMode { LX_LIGHT_MIXED, LX_LIGHT_REALTIME, LX_LIGHT_BAKED } LxLightMode;
typedef struct LxLight {
    LxLightType type;
    LxVec3 color;
    float intensity;       /* directional: lux-like scale; point/spot: candela-like */
    float range;
    float spot_angle_deg;
    bool cast_shadows;
    bool contribute_gi;    /* lights the scene's bounce light (GI) */
    LxLightMode mode;      /* baked lighting */
    float shadow_radius;   /* baked soft shadows: point/spot the light's radius (m), directional its size (degrees) */
    int8_t mask_channel;   /* set by the bake: Mixed lights' shadowmask channel in lighting volumes (-1 none) */
} LxLight;

typedef struct LxMeshRenderer {
    char mesh[LX_REF_MAX];
    char material[LX_REF_MAX];
    bool cast_shadows;
    bool static_geometry;  /* part of the GI's distance fields + acoustics */
} LxMeshRenderer;

typedef enum LxAudioBus { LX_BUS_SFX, LX_BUS_MUSIC, LX_BUS_VOICE, LX_BUS_AMBIENT, LX_BUS_COUNT } LxAudioBus;
typedef struct LxAudioSource {
    char clip[LX_REF_MAX];
    float volume, pitch;
    bool loop, play_on_start, spatial;
    float min_distance, max_distance;
    LxAudioBus bus;
} LxAudioSource;

#define LX_BEHAVIOUR_PARAMS 8
typedef struct LxBehaviourRef {
    char name[LX_NAME_MAX];
    float params[LX_BEHAVIOUR_PARAMS];
} LxBehaviourRef;

typedef struct LxCrowdComponent {
    int agent_count;
    float area_radius;
    float agent_speed;
    char mesh[LX_REF_MAX];
    char material[LX_REF_MAX];
} LxCrowdComponent;

/* Captures the scene around it into a cubemap that nearby surfaces reflect.
 * The box is centred on the entity; inside it, reflections are parallax-corrected
 * (box projection) so floors and walls line up. Probes re-capture automatically when
 * the scene changes; realtime probes keep updating every few frames. */
typedef struct LxReflectionProbe {
    LxVec3 size;            /* influence box, world units */
    float intensity;
    float blend_distance;   /* fade-in distance at the box edges */
    bool box_projection;
    bool realtime;
} LxReflectionProbe;

/* Baked Lighting Volume: a box of light probes filled by the lightmap bake. Objects without lightmaps inside it -
 * characters, anything that moves - take their bounced light and the light of Baked lights (with their baked
 * shadows) from it, like Bakery Volumes. The box is centred on the entity; probes are spaced 1 / density apart. */
typedef struct LxBakeVolume {
    LxVec3 size;            /* box, local units (the entity's scale and rotation apply) */
    float density;          /* probes per metre */
} LxBakeVolume;

/* ---- Physics components ----
 * Collider alone            = static scenery (never moves)
 * Collider + Rigidbody      = simulated body (or kinematic: moved by your code, pushes others)
 * Character Controller      = capsule moved with lx_character_move(), slides along walls, climbs steps
 * Sizes are local and scaled by the entity's scale. */
#define LX_LAYER_COUNT 32
#define LX_LAYER_NAME_MAX 32

typedef struct LxPhysicsSettings {
    LxVec3 gravity;             /* m/s^2, default (0, -9.81, 0) */
    float fixed_timestep;       /* seconds, default 1/60 */
    int solver_iterations;      /* default 10 */
    uint32_t layer_mask[LX_LAYER_COUNT];   /* bit j of layer_mask[i]: layer i collides with layer j */
} LxPhysicsSettings;

typedef enum LxColliderShape { LX_COLLIDER_BOX, LX_COLLIDER_SPHERE, LX_COLLIDER_CAPSULE, LX_COLLIDER_MESH } LxColliderShape;
typedef struct LxCollider {
    LxColliderShape shape;
    LxVec3 center;          /* offset from the entity origin */
    LxVec3 size;            /* box: full size */
    float radius;           /* sphere, capsule */
    float height;           /* capsule: total height along local Y */
    bool is_trigger;        /* reports overlaps (on_trigger_enter/exit) instead of colliding */
    float friction;         /* 0 ice .. 1 rubber */
    float bounciness;       /* 0 dead .. 1 superball */
} LxCollider;

typedef struct LxRigidbody {
    float mass;             /* kg */
    float linear_damping, angular_damping;
    bool use_gravity;
    bool is_kinematic;      /* not simulated: moved by code, pushes dynamic bodies */
    bool freeze_rotation;   /* never tips over (characters, pickups) */
    LxVec3 velocity;        /* world space, live while playing (writeable) */
    LxVec3 angular_velocity;/* radians/second, live */
} LxRigidbody;

typedef enum LxCharacterFlags { LX_CHAR_GROUNDED = 1, LX_CHAR_SIDES = 2, LX_CHAR_ABOVE = 4 } LxCharacterFlags;
typedef struct LxCharacterController {
    float radius, height;   /* capsule; the entity origin is at the feet */
    float step_height;      /* climbs stairs/ledges up to this */
    float slope_limit_deg;  /* steeper surfaces are walls */
    float push_power;       /* how hard it shoves rigidbodies */
    bool grounded;          /* live: standing on walkable ground */
    LxVec3 velocity;        /* live: world velocity of the last move */
} LxCharacterController;

typedef enum LxSkyMode {
    LX_SKY_GRADIENT,    /* the zenith / horizon / ground colours below */
    LX_SKY_DAY_NIGHT,   /* a physically based atmosphere, sun, moon, stars and clouds that follow the time of day */
    LX_SKY_COLOUR       /* one flat background colour (background_color): no sun disc and no sky light */
} LxSkyMode;
typedef enum LxWeather {
    LX_WEATHER_CLEAR, LX_WEATHER_CLOUDY, LX_WEATHER_RAIN, LX_WEATHER_STORM, LX_WEATHER_SNOW, LX_WEATHER_FOG,
    LX_WEATHER_CUSTOM,  /* settings edited by hand */
    LX_WEATHER_COUNT
} LxWeather;
typedef enum LxCloudType { LX_CLOUDS_CUMULUS, LX_CLOUDS_STRATUS, LX_CLOUDS_STORM } LxCloudType;

#define LX_THUNDER_FILES 4
typedef struct LxEnvironment {
    LxVec3 sky_zenith, sky_horizon, ground_color;   /* Gradient sky; Day-night uses the ground as its albedo */
    float ambient_intensity;
    float exposure;
    LxVec3 fog_color;                               /* Day-night: the sky's horizon colour instead */
    float fog_density;
    /* ---- Day-night (sky_mode = LX_SKY_DAY_NIGHT). The scene's first directional light becomes the sun
     * (the moon at night): its angle, colour and brightness follow the clock. ---- */
    int sky_mode;           /* LxSkyMode */
    float time_of_day;      /* hours, 0..24 (12 = noon) */
    float day_length;       /* real minutes for a whole day while playing; 0 = the clock stands still */
    float latitude;         /* degrees: how high the sun climbs and how long days are (-90..90) */
    float day_of_year;      /* 1..365: the season */
    float sun_heading;      /* degrees: turns the sun's path around the scene (0 = it rises along +X) */
    float sun_intensity;    /* sunlight at noon */
    float moon_intensity;   /* moonlight when the moon is full */
    float moon_phase;       /* 0 new .. 0.5 full .. 1 */
    float star_intensity;
    float haze;             /* 1 crystal clear .. 10 thick haze */
    /* clouds */
    float cloud_coverage;   /* 0..1 of the sky */
    float cloud_density;    /* 0..1: thin and bright .. thick and dark */
    int cloud_type;         /* LxCloudType */
    float cloud_height;     /* metres to the cloud base */
    float cloud_thickness;  /* metres */
    float wind_direction;   /* degrees, where the wind blows towards (0 = +X) */
    float wind_speed;       /* m/s: clouds drift and rain slants */
    /* weather: a preset sets the values below, which then change over weather_blend seconds */
    int weather;            /* LxWeather */
    float rain, snow;       /* 0..1 */
    float lightning;        /* 0..1: how often lightning strikes */
    float mist;             /* 0..1: weather fog on top of fog_density */
    float weather_blend;    /* seconds the weather takes to change while playing */
    /* the sound of rain (it follows how hard it rains) */
    int rain_sound;                       /* LxRainSound */
    char rain_sound_light[LX_REF_MAX];    /* Your Own Sounds: a loop for light rain */
    char rain_sound_heavy[LX_REF_MAX];    /* ...and for heavy rain (empty = the light one, louder) */
    float rain_volume;                    /* 0..2, 1 = as made */
    /* thunder: it comes as late as sound would from where the lightning struck, louder and more often as the storm
     * gets stronger (Lightning, and heavier rain) - and closer: strikes move towards Closest Strike */
    int thunder_sound;                            /* LxRainSound: procedural, your own files, or none */
    char thunder_close[LX_THUNDER_FILES][LX_REF_MAX];   /* Your Own Sounds: claps for near strikes (any empty) */
    char thunder_far[LX_THUNDER_FILES][LX_REF_MAX];     /* ...and rumbles for far ones (a missing group uses the other) */
    float thunder_min_distance, thunder_max_distance;   /* metres from the listener a strike can land */
    float thunder_volume;                         /* 0..2 */
    /* ---- Colour (sky_mode = LX_SKY_COLOUR): the background is this colour; it lights nothing ---- */
    LxVec3 background_color;
} LxEnvironment;
typedef enum LxRainSound { LX_RAIN_SOUND_PROCEDURAL, LX_RAIN_SOUND_CUSTOM, LX_RAIN_SOUND_OFF, LX_RAIN_SOUND_COUNT } LxRainSound;

typedef struct LxScene LxScene;

LxScene *lx_scene_create(const char *name);
/* New scene with "Main Camera", "Directional Light" and a default "Cube". */
LxScene *lx_scene_create_default(const char *name);
void lx_scene_destroy(LxScene *s);
const char *lx_scene_name(const LxScene *s);

/* ---- baked lighting (lightmaps) ----
 * Static objects with lightmap UVs are path traced into lightmap atlases (GPU compute when there is a GPU,
 * else all CPU cores). Bakes are progressive: begin, then call update every frame until it returns 0. */
typedef struct LxBakeSettings {
    float texels_per_unit;   /* lightmap texels per metre */
    int max_atlas_size;      /* largest lightmap (texels across) */
    int bounces;             /* times light bounces between surfaces (0 = direct and sky only) */
    int samples;             /* paths per texel */
    bool directional;        /* also store where light comes from, so normal maps respond to baked light */
    bool denoise;
    float ao_intensity;      /* ambient occlusion: how much corners and contact darken (0 off, 1 full) */
    float ao_radius;         /* how far it looks (m) */
} LxBakeSettings;
LxBakeSettings lx_bake_settings_defaults(void);
LxBakeSettings *lx_scene_bake_settings(LxScene *s);
bool lx_lightmap_bake_begin(LxScene *s);
int lx_lightmap_bake_update(LxScene *s, double budget_ms);   /* 1 running, 0 finished / idle, -1 failed */
bool lx_lightmap_bake_now(LxScene *s);                       /* a whole bake at once */
bool lx_lightmap_baking(void);
float lx_lightmap_bake_progress(void);                       /* 0..1, or -1 when no bake runs */
const char *lx_lightmap_bake_status(void);
void lx_lightmap_bake_cancel(void);
void lx_lightmap_clear(LxScene *s);
int lx_scene_lightmap_count(const LxScene *s);
void lx_scene_set_name(LxScene *s, const char *name);
LxEnvironment *lx_scene_environment(LxScene *s);
LxScene *lx_scene_clone(const LxScene *s);

LxEntity lx_entity_create(LxScene *s, const char *name);
void lx_entity_destroy(LxScene *s, LxEntity e); /* destroys children too */
bool lx_entity_valid(const LxScene *s, LxEntity e);
LxEntity lx_entity_duplicate(LxScene *s, LxEntity e);
LxEntity lx_entity_find(const LxScene *s, const char *name);
const char *lx_entity_name(const LxScene *s, LxEntity e);
void lx_entity_set_name(LxScene *s, LxEntity e, const char *name);
bool lx_entity_active(const LxScene *s, LxEntity e);
bool lx_entity_can_be_static(const LxScene *s, LxEntity e, const char **why);   /* false (and why) for things that move or bend */
void lx_entity_set_active(LxScene *s, LxEntity e, bool active);
uint32_t lx_entity_components(const LxScene *s, LxEntity e);

void lx_entity_set_parent(LxScene *s, LxEntity child, LxEntity parent);
LxEntity lx_entity_parent(const LxScene *s, LxEntity e);
LxEntity lx_entity_first_child(const LxScene *s, LxEntity e);
LxEntity lx_entity_next_sibling(const LxScene *s, LxEntity e);
int lx_scene_entity_count(const LxScene *s);
LxEntity lx_scene_entity_at(const LxScene *s, int index); /* stable creation order */
bool lx_entity_generated(const LxScene *s, LxEntity e);    /* made by the engine (a terrain's chunks, grass, scatter): never saved */
LxEntity lx_scene_root_first(const LxScene *s);           /* first root entity */

/* Transform (local space) */
LxVec3 lx_entity_position(const LxScene *s, LxEntity e);
void lx_entity_set_position(LxScene *s, LxEntity e, LxVec3 p);
LxVec3 lx_entity_euler(const LxScene *s, LxEntity e); /* degrees */
void lx_entity_set_euler(LxScene *s, LxEntity e, LxVec3 deg);
LxQuat lx_entity_rotation(const LxScene *s, LxEntity e);
LxVec3 lx_entity_scale(const LxScene *s, LxEntity e);
void lx_entity_set_scale(LxScene *s, LxEntity e, LxVec3 sc);
LxMat4 lx_entity_world_matrix(LxScene *s, LxEntity e);
LxVec3 lx_entity_world_position(LxScene *s, LxEntity e);
LxVec3 lx_entity_forward(LxScene *s, LxEntity e); /* +Z in world (cameras look and lights shine this way) */
LxVec3 lx_entity_right(LxScene *s, LxEntity e);
void lx_scene_update_transforms(LxScene *s);
LxQuat lx_entity_world_rotation(LxScene *s, LxEntity e);
void lx_entity_set_rotation(LxScene *s, LxEntity e, LxQuat q);                      /* local */
void lx_entity_set_world_pose(LxScene *s, LxEntity e, LxVec3 pos, LxQuat rot);       /* handles parents */
void lx_entity_look_at(LxScene *s, LxEntity e, LxVec3 target, LxVec3 up);

/* Components */
LxCamera *lx_add_camera(LxScene *s, LxEntity e);
LxLight *lx_add_light(LxScene *s, LxEntity e, LxLightType type);
LxMeshRenderer *lx_add_mesh(LxScene *s, LxEntity e, const char *mesh_ref, const char *material_ref);
LxAudioSource *lx_add_audio_source(LxScene *s, LxEntity e, const char *clip_ref);
void lx_add_audio_listener(LxScene *s, LxEntity e);
LxBehaviourRef *lx_add_behaviour(LxScene *s, LxEntity e, const char *behaviour_name);
LxCrowdComponent *lx_add_crowd(LxScene *s, LxEntity e, int agents);
LxReflectionProbe *lx_add_reflection_probe(LxScene *s, LxEntity e);
LxBakeVolume *lx_add_bake_volume(LxScene *s, LxEntity e);

/* ---------------- Terrain (src/terrain): one object made of square chunks that join seamlessly. Grow it by adding
 * chunks at its edge; brushes work across chunk borders. Each chunk is saved to its own file in the terrain's folder;
 * chunks near the player (or the editor camera) are loaded in full with collision, those further off are drawn from
 * a simplified copy. Paint layers blend by height; grass sways in the wind; prefabs can be scattered on a layer. */
#define LX_TERRAIN_LAYERS 6
#define LX_TERRAIN_SCATTERS 4
#define LX_TERRAIN_EDIT_LAYERS 8
typedef struct LxTerrainLayer {
    char material[LX_REF_MAX];    /* its colour, normal, roughness, height and AO maps */
    char texture[LX_REF_MAX];     /* or simply an image (with an optional normal map): used instead of the material when set */
    char normal_map[LX_REF_MAX];
    float tiling;                 /* metres one repeat of its textures covers */
    float slope_min, slope_max;   /* paints itself on slopes between these (degrees); max <= min = off */
    float height_min, height_max; /* paints itself between these heights (metres); max <= min = off */
} LxTerrainLayer;
typedef struct LxTerrainScatter {
    char prefab[LX_REF_MAX];      /* a prefab (or a mesh) placed over the terrain: trees, rocks, bushes */
    float density;                /* per 100 square metres where its layer is painted */
    int layer;                    /* the paint layer it grows on (-1 = anywhere) */
    float scale_min, scale_max;
    float max_slope;              /* degrees */
} LxTerrainScatter;
typedef struct LxTerrainEditLayer {
    char name[32];
    bool visible;
    float strength;               /* 0..1: how much of its sculpting shows */
} LxTerrainEditLayer;
typedef struct LxTerrainComponent {
    char folder[LX_REF_MAX];      /* where its chunks are saved, under Assets ("Terrains/Island") */
    float chunk_size;             /* metres along a chunk's edge */
    int resolution;               /* height points along a chunk's edge: 33, 65, 129 or 257 */
    float load_radius;            /* metres: full detail and collision within, simplified beyond (0 = everything) */
    float lod_distance;           /* how far each level of detail reaches (1 = default) */
    int layer_count;
    LxTerrainLayer layers[LX_TERRAIN_LAYERS];
    int grass_layer;              /* the paint layer grass grows on (-1 = no grass) */
    float grass_density;          /* tufts per square metre */
    float grass_height;           /* metres */
    LxVec3 grass_color;
    float grass_distance;         /* metres from the camera */
    float parallax_depth;         /* metres the ground's relief reaches down (stones, cracks; 0 = flat) */
    int scatter_count;
    LxTerrainScatter scatter[LX_TERRAIN_SCATTERS];
    int edit_layer_count;         /* edit layers stack on the Base (layer 0): sculpt a road on its own layer, hide or erase it later */
    LxTerrainEditLayer edit_layers[LX_TERRAIN_EDIT_LAYERS];
    int active_edit_layer;
    uint32_t revision;            /* which state of the terrain this scene shows (the editor's undo) */
} LxTerrainComponent;
typedef enum LxTerrainTool {
    LX_TERRAIN_RAISE, LX_TERRAIN_LOWER, LX_TERRAIN_SMOOTH, LX_TERRAIN_FLATTEN, LX_TERRAIN_SET_HEIGHT, LX_TERRAIN_NOISE,
    LX_TERRAIN_ERODE, LX_TERRAIN_TERRACE, LX_TERRAIN_PAINT, LX_TERRAIN_HOLE, LX_TERRAIN_FILL_HOLE, LX_TERRAIN_ERASE_LAYER,
    LX_TERRAIN_TOOL_COUNT
} LxTerrainTool;
typedef enum LxTerrainStamp { LX_STAMP_HILL, LX_STAMP_MOUNTAIN, LX_STAMP_CRATER, LX_STAMP_MESA, LX_STAMP_VOLCANO, LX_STAMP_VALLEY, LX_STAMP_COUNT } LxTerrainStamp;
typedef enum LxTerrainPreset { LX_TERRAIN_FLAT, LX_TERRAIN_HILLS, LX_TERRAIN_MOUNTAINS, LX_TERRAIN_ISLAND, LX_TERRAIN_CANYONS, LX_TERRAIN_PRESET_COUNT } LxTerrainPreset;
typedef struct LxTerrainBrush {
    int tool;                     /* LxTerrainTool */
    float radius;                 /* metres */
    float strength;               /* 0..1 */
    float falloff;                /* 0 hard edge .. 1 soft */
    float target;                 /* Flatten / Set Height: the height (metres, world) */
    float spacing;                /* Terrace: metres between steps */
    int layer;                    /* Paint: the layer */
} LxTerrainBrush;

LxTerrainComponent *lx_add_terrain(LxScene *s, LxEntity e, const char *folder);   /* folder "" = Terrains/<name>; one flat chunk */
LxTerrainComponent *lx_get_terrain(LxScene *s, LxEntity e);
LxEntity lx_terrain_of(LxScene *s, LxEntity e);                 /* the terrain an object belongs to (itself, or a chunk's terrain) */
bool lx_terrain_height(LxScene *s, float x, float z, float *y); /* the ground of any terrain at world x, z */
bool lx_terrain_sample(LxScene *s, float x, float z, float *y, LxVec3 *normal, int *layer);   /* ... its normal and most painted layer */
bool lx_terrain_raycast(LxScene *s, LxEntity terrain, LxRay ray, float max_dist, LxVec3 *hit);
bool lx_terrain_add_chunk(LxScene *s, LxEntity terrain, int cx, int cz);       /* edges blended from its neighbours */
bool lx_terrain_remove_chunk(LxScene *s, LxEntity terrain, int cx, int cz);
bool lx_terrain_has_chunk(LxScene *s, LxEntity terrain, int cx, int cz);
int lx_terrain_chunk_count(LxScene *s, LxEntity terrain);
int lx_terrain_chunks(LxScene *s, LxEntity terrain, int *xz, int max);   /* fills up to max (x, z) pairs; returns how many there are */
int lx_terrain_loaded_count(LxScene *s, LxEntity terrain);     /* chunks in full detail now */
bool lx_terrain_chunk_at(LxScene *s, LxEntity terrain, LxVec3 world, int *cx, int *cz);   /* the chunk square under a point */
void lx_terrain_begin_stroke(LxScene *s, LxEntity terrain);     /* brush strokes between begin and end are one undo step */
void lx_terrain_brush(LxScene *s, LxEntity terrain, LxVec3 world, const LxTerrainBrush *b, float dt);
void lx_terrain_stamp(LxScene *s, LxEntity terrain, LxVec3 world, LxTerrainStamp shape, float radius, float height);
void lx_terrain_ramp(LxScene *s, LxEntity terrain, LxVec3 a, LxVec3 b, float width, float falloff);   /* a smooth road from a to b */
void lx_terrain_generate(LxScene *s, LxEntity terrain, LxTerrainPreset preset, float height, uint32_t seed);   /* every chunk */
void lx_terrain_end_stroke(LxScene *s, LxEntity terrain);
int lx_terrain_add_edit_layer(LxScene *s, LxEntity terrain, const char *name);   /* returns its index (-1 when full) */
void lx_terrain_remove_edit_layer(LxScene *s, LxEntity terrain, int index);      /* its sculpting goes */
void lx_terrain_collapse_edit_layers(LxScene *s, LxEntity terrain);              /* all of them into the Base */
void lx_terrain_remove_layer(LxScene *s, LxEntity terrain, int layer);   /* where it was painted becomes layer 0; one undo step */
void lx_terrain_layers_changed(LxScene *s, LxEntity terrain);   /* after changing paint layers, grass or scatter settings */
bool lx_terrain_save(LxScene *s);                               /* writes every changed chunk of the scene's terrains */
bool lx_terrain_unsaved(LxScene *s);
void lx_terrain_stream(LxScene *s, LxVec3 focus);              /* load chunks around a point (the editor camera); play mode streams by itself */
/* ---------------- Lux Forge (src/forge): meshes you model right in the scene, for level design - box modelling
 * like a modelling program. A Forge Mesh is a list of points and flat polygon faces (any number of sides, wound
 * counter-clockwise seen from outside) that the object draws, collides with and lightmaps like any mesh. It starts
 * as a shape (most often the Forge Cube) and is then modelled: extrude, bevel, cut in edge loops, delete faces...
 * Faces, edges and points are named by index: an edge is the two points at its ends. Operations keep the indices of
 * the faces and points they don't remove, so a selection stays good across them. Each face has a material slot;
 * slot 0 is the object's own Mesh Renderer material, the others draw as parts of it. The data is saved inside the
 * scene (and prefabs), so the editor's undo, copies and builds all carry it. */
#define LX_FORGE_MATERIALS 8
typedef enum LxForgeShape {
    LX_FORGE_CUBE, LX_FORGE_PLANE, LX_FORGE_STAIRS, LX_FORGE_CURVED_STAIRS, LX_FORGE_ARCH, LX_FORGE_DOOR,
    LX_FORGE_PIPE, LX_FORGE_CYLINDER, LX_FORGE_CONE, LX_FORGE_PRISM, LX_FORGE_SPHERE, LX_FORGE_TORUS,
    LX_FORGE_BUILDING,            /* made from a plan of walls: see LxForgePlan */
    LX_FORGE_SHAPE_COUNT
} LxForgeShape;
typedef struct LxForgeShapeDesc {
    int shape;                    /* LxForgeShape */
    LxVec3 size;                  /* width (x), height (y), depth (z) in metres; the shape stands on its pivot */
    int segments;                 /* round shapes: sides around; Plane: cuts across each way */
    int steps;                    /* Stairs: steps; Sphere: rings; Torus: sides of the tube */
    float thickness;              /* Arch, Pipe, Torus, Door: wall or tube thickness (metres) */
    float angle;                  /* Arch, Curved Stairs: degrees of turn */
    float inner;                  /* Curved Stairs: radius of the inside edge; Door: width of the opening */
    float inner_height;           /* Door: height of the opening */
    bool sides;                   /* Stairs: solid sides down to the ground (else floating steps) */
} LxForgeShapeDesc;
typedef struct LxForgeFace {
    int first, count;             /* its points: corners[first .. first + count) */
    int material;                 /* slot 0 .. LX_FORGE_MATERIALS - 1 */
    int smooth;                   /* smoothing group: faces in the same group (not 0) share their normals */
    LxVec2 uv_scale;              /* repeats per metre along u and v (1 = one repeat a metre) */
    LxVec2 uv_offset;
    float uv_rotation;            /* degrees */
} LxForgeFace;
typedef struct LxForgeEdge { int a, b; } LxForgeEdge;   /* points at its two ends (either order) */
typedef struct LxForgeBevel { int a, b; float amount; } LxForgeBevel;   /* a bevelled edge, and how wide (metres each side) */
/* A Building's plan: per storey, points on the ground, walls between them, and what's in the walls. The mesh is made
 * from it (lx_forge_build_plan) and never edited itself, so everything can be moved, resized or taken out again. */
#define LX_FORGE_LEVELS 16
enum { LX_FORGE_SLOT_EXTERIOR, LX_FORGE_SLOT_INTERIOR, LX_FORGE_SLOT_TRIM, LX_FORGE_SLOT_FLOOR, LX_FORGE_SLOT_CEILING, LX_FORGE_SLOT_ROOF, LX_FORGE_SLOT_GLASS, LX_FORGE_SLOT_COUNT };
typedef enum LxForgeOpeningKind { LX_FORGE_DOORWAY, LX_FORGE_ARCHWAY, LX_FORGE_GRAND_DOORWAY, LX_FORGE_WINDOW, LX_FORGE_ARCHED_WINDOW, LX_FORGE_WIDE_OPENING, LX_FORGE_OPENING_COUNT } LxForgeOpeningKind;
typedef enum LxForgeRoof { LX_FORGE_ROOF_NONE, LX_FORGE_ROOF_FLAT, LX_FORGE_ROOF_PARAPET, LX_FORGE_ROOF_GABLE, LX_FORGE_ROOF_COUNT } LxForgeRoof;
typedef struct LxForgeNode { float x, z; int level; } LxForgeNode;
typedef struct LxForgeWall { int a, b; float thickness; int paint[2]; } LxForgeWall;   /* paint: each side's material slot + 1 (0 = by itself) */
typedef struct LxForgeOpening { int wall, kind; float at, width, height, sill; } LxForgeOpening;   /* at: its middle, metres from the wall's a */
typedef struct LxForgeStairs { int level; float x, z; int turn; float width, length; } LxForgeStairs;   /* their middle; up from `level`, along +x turned 90 degrees `turn` times */
typedef struct LxForgePlan {
    LxForgeNode *nodes;       int node_count, node_cap;
    LxForgeWall *walls;       int wall_count, wall_cap;
    LxForgeOpening *openings; int opening_count, opening_cap;
    LxForgeStairs *stairs;    int stair_count, stair_cap;
    int levels;                   /* storeys */
    float heights[LX_FORGE_LEVELS];   /* of each one's walls */
    float thickness;              /* new walls' */
    float trim_width, skirting, cornice, plinth;   /* round openings; heights inside at the foot and head, outside at the foot (0 = none) */
    int roof;                     /* LxForgeRoof; Gable needs a rectangle (else it's flat) */
    bool trims, floors, bars, panes, rails;   /* all trims; floors; window frames; glass; stair rails */
} LxForgePlan;
typedef struct LxForgeMesh {
    LxVec3 *points;               /* local space */
    int point_count, point_cap;
    int *corners;                 /* faces' points, face by face */
    int corner_count, corner_cap;
    LxForgeFace *faces;
    int face_count, face_cap;
    LxForgeBevel *bevels;         /* not cut in: the edges above stay sharp, and what's drawn is made from both */
    int bevel_count, bevel_cap;
    int material_count;           /* slots in use (1..LX_FORGE_MATERIALS); slot 0 is the Mesh Renderer's material */
    char materials[LX_FORGE_MATERIALS][LX_REF_MAX];
    LxForgeShapeDesc shape;       /* what it was made as */
    LxForgePlan *plan;            /* a Building's (NULL for anything else) */
    bool modelled;                /* edited since: remaking the shape would lose that work */
    uint32_t uid;                 /* runtime: names its meshes ("forge:<uid>/<slot>"); not saved */
} LxForgeMesh;
typedef enum LxForgeAxis { LX_FORGE_X, LX_FORGE_Y, LX_FORGE_Z } LxForgeAxis;

LxForgeMesh *lx_add_forge(LxScene *s, LxEntity e, LxForgeShape shape);   /* also a Mesh Renderer, made as the shape */
LxForgeMesh *lx_get_forge(LxScene *s, LxEntity e);
LxEntity lx_spawn_forge(LxScene *s, LxForgeShape shape, const char *name, LxVec3 pos);   /* + mesh collider */
const char *lx_forge_shape_name(LxForgeShape shape);                      /* "Forge Cube", "Stairs", ... */
void lx_forge_shape_defaults(LxForgeShapeDesc *d, LxForgeShape shape);
void lx_forge_make_shape(LxForgeMesh *m, const LxForgeShapeDesc *d);     /* replaces everything in it */
void lx_forge_clear(LxForgeMesh *m);
int lx_forge_add_point(LxForgeMesh *m, LxVec3 p);
int lx_forge_add_face(LxForgeMesh *m, const int *points, int count, int material);   /* -1 if under 3 points */
void lx_forge_copy(LxForgeMesh *dst, const LxForgeMesh *src);            /* deep copy (dst's uid stays) */
/* asking about it */
LxVec3 lx_forge_face_normal(const LxForgeMesh *m, int face);
LxVec3 lx_forge_face_center(const LxForgeMesh *m, int face);
LxAabb lx_forge_bounds(const LxForgeMesh *m);
int lx_forge_edge_faces(const LxForgeMesh *m, LxForgeEdge e, int *faces, int max);   /* faces that have this edge */
int lx_forge_edges(const LxForgeMesh *m, LxForgeEdge *out, int max);    /* every edge once; returns how many there are */
bool lx_forge_is_closed(const LxForgeMesh *m);                           /* watertight: every edge has two faces */
int lx_forge_triangle_count(const LxForgeMesh *m);
/* modelling: each returns how many things it made or changed (0 = nothing could be done) */
void lx_forge_move_points(LxForgeMesh *m, const int *points, int count, LxVec3 delta);
int lx_forge_extrude_faces(LxForgeMesh *m, const int *faces, int count, float distance, bool each_alone);
int lx_forge_extrude_edges(LxForgeMesh *m, const LxForgeEdge *edges, int count, float distance, LxForgeEdge *out_edges);
int lx_forge_delete_faces(LxForgeMesh *m, const int *faces, int count);   /* points nothing uses go too (renumbered) */
int lx_forge_set_bevel(LxForgeMesh *m, const LxForgeEdge *edges, int count, float amount);   /* keeps the edges; 0 takes it off */
float lx_forge_get_bevel(const LxForgeMesh *m, LxForgeEdge e);           /* 0 = that edge isn't bevelled */
int lx_forge_bevelled(const LxForgeMesh *m, LxForgeMesh *out);           /* the shape with its bevels cut in; returns how many */
int lx_forge_apply_bevels(LxForgeMesh *m);                               /* cuts them in for good, as faces of their own */
int lx_forge_bevel_edges(LxForgeMesh *m, const LxForgeEdge *edges, int count, float amount);   /* both at once */
/* buildings: positions are (x, z) in the object's space. These say what's wrong, or return NULL when it's done */
const char *lx_forge_add_wall(LxForgeMesh *m, int level, LxVec2 from, LxVec2 to);   /* joins onto walls it meets or crosses */
const char *lx_forge_add_room(LxForgeMesh *m, int level, LxVec2 from, LxVec2 to);   /* four walls, corner to corner */
int lx_forge_add_opening(LxForgeMesh *m, int wall, int kind, float at);   /* a LxForgeOpeningKind; -1 if there's no room */
const char *lx_forge_add_storey(LxForgeMesh *m);
const char *lx_forge_remove_storey(LxForgeMesh *m, int level);
const char *lx_forge_add_stairs(LxForgeMesh *m, LxForgeStairs s);
void lx_forge_build_plan(LxForgeMesh *m);                                /* after changing the plan by hand */
int lx_forge_insert_edge_loop(LxForgeMesh *m, LxForgeEdge across, float t);   /* a loop cutting this edge (t 0..1 along it) */
int lx_forge_subdivide_faces(LxForgeMesh *m, const int *faces, int count);
int lx_forge_subdivide_edges(LxForgeMesh *m, const LxForgeEdge *edges, int count, int cuts);
int lx_forge_connect_points(LxForgeMesh *m, const int *points, int count);    /* splits faces between chosen points */
int lx_forge_connect_edges(LxForgeMesh *m, const LxForgeEdge *edges, int count);   /* through their middles */
int lx_forge_merge_faces(LxForgeMesh *m, const int *faces, int count);    /* side by side faces into one */
int lx_forge_triangulate_faces(LxForgeMesh *m, const int *faces, int count);
int lx_forge_flip_faces(LxForgeMesh *m, const int *faces, int count);     /* turn them inside out */
int lx_forge_collapse_points(LxForgeMesh *m, const int *points, int count);   /* into one, at their middle */
int lx_forge_weld_points(LxForgeMesh *m, const int *points, int count, float distance);   /* those this close become one */
int lx_forge_fill_hole(LxForgeMesh *m, const LxForgeEdge *edges, int count);   /* a face over each open loop they touch */
int lx_forge_bridge_edges(LxForgeMesh *m, LxForgeEdge a, LxForgeEdge b);  /* a face between two open edges */
int lx_forge_detach_faces(LxForgeMesh *m, const int *faces, int count, LxForgeMesh *into);   /* moved into another mesh */
void lx_forge_mirror(LxForgeMesh *m, LxForgeAxis axis);                 /* about the pivot */
void lx_forge_offset(LxForgeMesh *m, LxVec3 delta);                     /* every point (moving the pivot the other way) */
void lx_forge_transform(LxForgeMesh *m, LxMat4 t);                      /* every point (freezing a transform) */
int lx_forge_set_material(LxForgeMesh *m, const int *faces, int count, int slot);
int lx_forge_set_smoothing(LxForgeMesh *m, const int *faces, int count, int group);
int lx_forge_set_uv(LxForgeMesh *m, const int *faces, int count, LxVec2 scale, LxVec2 offset, float rotation_deg);
void lx_forge_changed(LxScene *s, LxEntity e);                          /* after editing its data: draw and collide with it now */
LxCollider *lx_add_collider(LxScene *s, LxEntity e, LxColliderShape shape); /* sized to the mesh when there is one */
LxRigidbody *lx_add_rigidbody(LxScene *s, LxEntity e);
LxCharacterController *lx_add_character(LxScene *s, LxEntity e);
struct LxAnimator *lx_add_animator(LxScene *s, LxEntity e, const char *model_ref);
LxCamera *lx_get_camera(LxScene *s, LxEntity e);
LxLight *lx_get_light(LxScene *s, LxEntity e);
LxMeshRenderer *lx_get_mesh(LxScene *s, LxEntity e);
LxAudioSource *lx_get_audio_source(LxScene *s, LxEntity e);
LxBehaviourRef *lx_get_behaviour(LxScene *s, LxEntity e);
LxCrowdComponent *lx_get_crowd(LxScene *s, LxEntity e);
LxReflectionProbe *lx_get_reflection_probe(LxScene *s, LxEntity e);
LxBakeVolume *lx_get_bake_volume(LxScene *s, LxEntity e);
LxCollider *lx_get_collider(LxScene *s, LxEntity e);
LxRigidbody *lx_get_rigidbody(LxScene *s, LxEntity e);
LxCharacterController *lx_get_character(LxScene *s, LxEntity e);
struct LxAnimator *lx_get_animator(LxScene *s, LxEntity e);
void lx_remove_component(LxScene *s, LxEntity e, LxComponentBits comp);

/* ===================================================================
 *  Cutscenes (src/cutscene) - a film on a timeline, made in the editor's Cutscene workspace.
 *  Shots play one after the other, each with its own camera; tracks move objects, play animation clips and
 *  sounds and show subtitles underneath them. Start one with lx_cutscene_play, the State Graph's Play Cutscene
 *  action, or its Play On Start switch. While it plays the film's camera is the scene's main camera, and the
 *  game's own comes back when it ends.
 * =================================================================== */
typedef enum LxShotMove {
    LX_SHOT_STILL,              /* the camera stays at A */
    LX_SHOT_MOVE,               /* from A to B: dolly, crane, slide, pan */
    LX_SHOT_ORBIT,              /* round what it looks at, starting from A */
    LX_SHOT_KEYS                /* along its keyframes: position, rotation and lens, each on its own curves */
} LxShotMove;
typedef enum LxShotCut {
    LX_CUT_HARD,                /* straight to the next picture */
    LX_CUT_BLEND,               /* the camera travels from the shot before (the first shot: from the game's camera) */
    LX_CUT_FADE                 /* through black */
} LxShotCut;
typedef struct LxShotPose {
    LxVec3 position, euler;     /* world; degrees, clockwise positive. Cameras look along +Z */
    float lens_mm;              /* focal length on a full-frame film camera: 24 wide, 50 natural, 85 portrait */
} LxShotPose;
/* A shot's keyframes. Each row (position, rotation, lens) is a smooth curve through its keys; how fast the camera comes
 * into and leaves a key is that key's two slopes. */
enum { LX_SHOT_ROW_POSITION, LX_SHOT_ROW_ROTATION, LX_SHOT_ROW_LENS, LX_SHOT_ROWS };
#define LX_SHOT_MAX_KEYS 64     /* in a row */
typedef enum LxShotSlope {
    LX_SLOPE_SMOOTH,            /* worked out from the keys around it: glides through, eases at the ends */
    LX_SLOPE_CHORD,             /* v.x times the straight line to the neighbour: 0 stops, 1 is an even speed, 3 rushes */
    LX_SLOPE_FREE,              /* v, per second: set by hand */
    LX_SLOPE_HOLD               /* leaving only: stays put until the next key, then jumps */
} LxShotSlope;
typedef struct LxShotSide { LxShotSlope kind; LxVec3 v; } LxShotSide;
typedef struct LxShotKey {
    float time;                 /* seconds into the shot */
    LxVec3 v;                   /* position; degrees; or the lens in x */
    LxShotSide in, out;
} LxShotKey;
typedef struct LxShotRow { int count; LxShotKey keys[LX_SHOT_MAX_KEYS]; } LxShotRow;

/* the shot preset it was made with, and who it films: changing one of these films it again */
typedef struct LxShotSetup {
    char preset[LX_NAME_MAX];   /* "" = the shot is all your own */
    char subject[LX_NAME_MAX], partner[LX_NAME_MAX];   /* objects; "" = the spot kept below */
    LxVec3 at, partner_at;      /* where they stand */
    float height;               /* the subject's, metres */
    float front;                /* which way the subject faces, degrees clockwise from +Z */
    float size;                 /* 1 = as designed, 2 = from twice as far */
    float turn;                 /* degrees round the subject */
    bool flip;                  /* mirrored, left for right */
    bool placed;                /* at, height and front have been worked out */
    bool changed;               /* edited by hand since */
} LxShotSetup;

typedef struct LxShot {
    char name[LX_NAME_MAX];
    float length;               /* seconds */
    LxShotMove move;
    int ease;                   /* LxEase */
    LxShotPose a, b;            /* B is used by LX_SHOT_MOVE (its lens by every move: a zoom) */
    float orbit;                /* LX_SHOT_ORBIT: degrees, clockwise from above */
    char look_at[LX_NAME_MAX];  /* the object it keeps in frame, "" = none */
    LxVec3 look_offset;
    bool follow;                /* the camera travels with that object */
    bool look_free;             /* look_at is only travelled with: the camera aims by its own rotation */
    LxVec3 follow_from;         /* where the object was when Follow was switched on */
    float shake;                /* 0..1: handheld */
    LxShotCut cut;              /* how the film gets into this shot */
    float cut_time;             /* seconds */
    LxShotRow rows[LX_SHOT_ROWS];   /* LX_SHOT_KEYS */
    LxShotSetup setup;
} LxShot;

typedef enum LxCutTrackKind { LX_TRACK_MOVE, LX_TRACK_ANIMATION, LX_TRACK_SOUND, LX_TRACK_SUBTITLE } LxCutTrackKind;
typedef struct LxCutKey {       /* LX_TRACK_MOVE: where the object is at a moment (its own Position / Rotation / Scale) */
    float time;
    int ease;                   /* LxEase: how it gets here from the key before */
    LxVec3 position, euler, scale;
} LxCutKey;
typedef struct LxCutClip {
    float start, length;
    float volume;               /* sounds */
    float speed;                /* animations */
    float fade;                 /* animations: seconds blending in */
    char text[LX_REF_MAX];      /* the animation or sound asset, or the words of a subtitle */
} LxCutClip;
typedef struct LxCutTrack {
    LxCutTrackKind kind;
    bool muted;
    char object[LX_NAME_MAX];   /* move and animation tracks */
    LxCutKey *keys;
    int key_count, key_cap;
    LxCutClip *clips;
    int clip_count, clip_cap;
    LxEntity bound;             /* runtime: the object, once found */
    int playing_clip;           /* runtime: index + 1 */
    char kept_graph[LX_REF_MAX];/* runtime: the character's animator graph, put back after its clip */
    bool kept_root_motion;
} LxCutTrack;

typedef struct LxCutscene {
    LxShot *shots;
    int shot_count, shot_cap;
    LxCutTrack *tracks;
    int track_count, track_cap;
    /* black bars */
    float film_aspect;          /* width / height of the picture (2.39 = widescreen cinema); 0 = no bars */
    float bars_time;            /* seconds the bars take to slide in and out; 0 = always there */
    bool side_bars;             /* on a screen wider than the film, put bars at the sides (else none) */
    /* playing it */
    bool play_on_start;
    bool skippable;             /* hold Space, Enter, Esc, a gamepad button or a finger to skip */
    bool lock_player;           /* input actions and axes read as nothing while it plays */
    bool hide_hud;
    LxShotCut out;              /* how it gives the picture back: LX_CUT_BLEND travels to the game's camera */
    float out_time;
    /* runtime */
    bool playing, started, fresh;
    float time, skip_hold;
    LxEntity camera;            /* the film's camera while playing */
    int kept_priority;          /* the rig's camera as it was */
    bool kept_active;
    LxShotPose game;            /* the game's camera (lens as mm) */
    bool has_game;
} LxCutscene;

typedef struct LxCutsceneFrame {   /* the film at one moment */
    int shot;                   /* -1 = no shots */
    float shot_time;
    LxVec3 position;
    LxQuat rotation;
    float fov_deg, lens_mm;
    float black;                /* 0..1: faded to black */
    float bars;                 /* 0..1: how far in the black bars are */
    const char *subtitle;       /* "" = none */
    float subtitle_alpha;
} LxCutsceneFrame;

LxCutscene *lx_add_cutscene(LxScene *s, LxEntity e);
LxCutscene *lx_get_cutscene(LxScene *s, LxEntity e);
#define LX_CUTSCENE_CAMERA_REST (-1000)                  /* a film camera's priority while it isn't filming: below the game's */
LxEntity lx_spawn_cutscene(LxScene *s, const char *name, LxVec3 pos);   /* a cutscene rig: the object with the film, its camera under it */
LxEntity lx_cutscene_camera(LxScene *s, LxEntity e);     /* the rig's camera, 0 = none (one is made while it plays) */
/* keyframed shots (src/cutscene/shot_keys.c) */
LxShotPose lx_shot_pose(const LxShot *h, float t);       /* where its keys have the camera `t` seconds in (before Look At, Travel With It and Handheld) */
LxVec3 lx_shot_row_at(const LxShotRow *r, float t, LxVec3 *per_second);   /* one row's value, and how fast it changes (may be NULL) */
void lx_shot_slopes(const LxShotRow *r, int key, LxVec3 *in, LxVec3 *out);   /* a key's slopes, worked out */
int lx_shot_set_key(LxShot *h, int row, float t, LxVec3 v);   /* adds one, or changes the one there; its index, -1 = the row is full */
void lx_shot_remove_key(LxShot *h, int row, int key);
void lx_shot_to_keys(LxScene *s, LxShot *h);             /* turns a still, move or orbit into keyframes that look the same */
void lx_shot_from_keys(LxShot *h);                       /* ...and back: A and B become its first and last */
void lx_shot_fit(LxShot *h, const float *times, const LxShotPose *poses, int count, float position_error, float degrees_error);   /* the fewest keys that follow a recording */
void lx_shot_stretch(LxShot *h, float by);               /* the same movement, `by` times as long */
/* the shot library (src/cutscene/shot_presets.c): film shots that arrange themselves round a subject */
int lx_shot_preset_count(void);
int lx_shot_preset_find(const char *name);               /* -1 = no such shot */
const char *lx_shot_preset_name(int i);
const char *lx_shot_preset_group(int i);
const char *lx_shot_preset_about(int i);
float lx_shot_preset_seconds(int i);
int lx_shot_preset_people(int i);                        /* 1, or 2 for conversations */
bool lx_shot_preset_walks(int i);                        /* made for a subject on the move: the camera travels with it */
void lx_shot_place(LxScene *s, LxShot *h, const LxShotPose *from);   /* works out where h->setup's people stand, seen from `from` */
bool lx_shot_use_preset(LxScene *s, LxShot *h, int preset, float film_aspect);   /* h->setup says who; keeps its length. s may be NULL */
void lx_cutscene_play(LxScene *s, LxEntity e);           /* from the start; another one that is playing stops */
void lx_cutscene_stop(LxScene *s, LxEntity e);           /* the picture goes back to the game at once */
void lx_cutscene_skip(LxScene *s, LxEntity e);           /* to the end: everything finishes where it would have */
bool lx_cutscene_playing(LxScene *s, LxEntity e);
LxEntity lx_cutscene_current(LxScene *s);                /* the one playing, 0 = none */
float lx_cutscene_time(LxScene *s, LxEntity e);
float lx_cutscene_length(const LxCutscene *c);
float lx_cutscene_shot_start(const LxCutscene *c, int shot);
int lx_cutscene_shot_at(const LxCutscene *c, float time);
void lx_cutscene_evaluate(LxScene *s, LxCutscene *c, float time, LxCutsceneFrame *out);
/* editing */
int lx_cutscene_add_shot(LxCutscene *c, int at, const LxShotPose *pose);   /* at < 0: the end; returns its index */
void lx_cutscene_remove_shot(LxCutscene *c, int index);
void lx_cutscene_move_shot(LxCutscene *c, int from, int to);
int lx_cutscene_add_track(LxCutscene *c, LxCutTrackKind kind, const char *object);
void lx_cutscene_remove_track(LxCutscene *c, int index);
int lx_cutscene_set_key(LxCutTrack *t, const LxCutKey *key);               /* replaces a key at the same moment */
void lx_cutscene_remove_key(LxCutTrack *t, int index);
int lx_cutscene_add_clip(LxCutTrack *t, const LxCutClip *clip);            /* kept in time order; returns its index */
void lx_cutscene_remove_clip(LxCutTrack *t, int index);
/* the black bars on a screen: the height of the top (= bottom) bar and the width of each side bar, 0..0.5 */
void lx_cutscene_bars(float screen_aspect, float film_aspect, float amount, bool sides, float *top, float *side);
float lx_lens_to_fov(float mm);                          /* vertical degrees */
float lx_fov_to_lens(float fov_deg);

/* ===================================================================
 *  Particle Systems (src/fx): fire, smoke, explosions, blood, water, spells, lights.
 *  An effect is a stack of up to LX_PARTICLE_LAYERS layers (flames + smoke + embers...). Nothing is simulated or
 *  stored per particle: the graphics card works out where each one is from its number and the time, so an effect
 *  costs the CPU next to nothing, looks the same every time and can be paused or played at any speed.
 * =================================================================== */
#define LX_PARTICLE_LAYERS 8
#define LX_PARTICLE_MAX 16384   /* particles per layer */
typedef enum LxParticleLook {
    LX_LOOK_GLOW,      /* a soft point of light */
    LX_LOOK_SPARK,     /* a hot streak along its flight */
    LX_LOOK_FLAME,     /* fire: overlapping heat melts together into licking tongues */
    LX_LOOK_SMOKE,     /* smoke, dust, steam, clouds: lit by the scene */
    LX_LOOK_LIQUID,    /* water, blood, slime: drops melt together into one shiny 3D surface */
    LX_LOOK_DEBRIS,    /* tumbling solid chunks */
    LX_LOOK_SHAPE,     /* a drawn shape (LxParticleShape) */
    LX_LOOK_BOLT,      /* lightning and beams */
    LX_LOOK_HAZE,      /* bends the view behind it: heat, shock waves */
    LX_LOOK_COUNT
} LxParticleLook;
typedef enum LxParticleShape {
    LX_PSHAPE_STAR, LX_PSHAPE_RING, LX_PSHAPE_RUNE, LX_PSHAPE_SNOWFLAKE, LX_PSHAPE_LEAF, LX_PSHAPE_HEART, LX_PSHAPE_BUBBLE,
    LX_PSHAPE_PLUS, LX_PSHAPE_SQUARE, LX_PSHAPE_VORTEX, LX_PSHAPE_FEATHER, LX_PSHAPE_CRESCENT, LX_PSHAPE_COUNT
} LxParticleShape;
typedef enum LxParticleArea { LX_AREA_POINT, LX_AREA_DISC, LX_AREA_SPHERE, LX_AREA_BOX, LX_AREA_RING, LX_AREA_COUNT } LxParticleArea;
typedef enum LxParticlePath { LX_PATH_NONE, LX_PATH_CIRCLE, LX_PATH_SPIRAL, LX_PATH_FIGURE8, LX_PATH_WANDER, LX_PATH_COUNT } LxParticlePath;
typedef enum LxParticleFloor { LX_FLOOR_NONE, LX_FLOOR_BOUNCE, LX_FLOOR_SPLAT, LX_FLOOR_VANISH, LX_FLOOR_COUNT } LxParticleFloor;
typedef enum LxParticleFacing { LX_FACE_CAMERA, LX_FACE_FLAT, LX_FACE_UPRIGHT, LX_FACE_TUMBLE, LX_FACE_COUNT } LxParticleFacing;
typedef enum LxParticleFrom { LX_FROM_SOURCE, LX_FROM_TRAIL, LX_FROM_END, LX_FROM_COUNT } LxParticleFrom;

typedef struct LxParticleLayer {
    char name[32];
    bool on;
    int look, shape;            /* LxParticleLook; LxParticleShape for LX_LOOK_SHAPE */
    /* when they appear */
    bool burst;                 /* all at once, instead of a steady stream */
    float rate;                 /* stream: new particles per second */
    float count;                /* burst: how many */
    float every;                /* burst: again every so many seconds (0 = once) */
    float delay;                /* seconds before the layer starts */
    float lasts;                /* stream: stops after so long (0 = never); burst: spread over so long */
    float life, life_vary;      /* seconds; vary 0..1 */
    int from, from_layer;       /* LxParticleFrom: this layer's own place, or another layer's particles */
    /* where they appear */
    int area;
    LxVec3 area_size;           /* radius (x) or half size, metres */
    bool shell;                 /* only on the area's surface */
    LxVec3 offset;
    int path;                   /* the source travels: twirling lights, spirals */
    float path_radius, path_speed, path_height;   /* metres, turns per second, metres climbed per life */
    int path_arms;
    bool local;                 /* they move with the object instead of staying behind */
    /* how they move */
    LxVec3 direction;
    float speed, speed_vary, spread, outward;     /* m/s, 0..1, degrees, 0..1 away from the middle */
    float gravity;              /* m/s2 down; negative rises */
    float drag, wind;
    float turbulence, turbulence_size, turbulence_speed;
    float swirl;                /* turns per second around the middle */
    float pull;                 /* how far out they end up: 1 = unchanged, 0 = gathered into the middle, 2 = twice as far */
    int floor;
    float bounce;
    /* how they look */
    float size, size_end, size_vary, stretch, spin;   /* metres, metres, 0..1, seconds of flight, turns per second */
    int facing;
    LxVec3 color, color_mid, color_end;
    float brightness, opacity, fade_in, fade_out;     /* fades: a part of the life, 0..1 */
    float twinkle, detail, inner_glow;
} LxParticleLayer;

typedef struct LxParticles {
    char preset[48];            /* where it started from */
    bool play_on_start;
    float repeat;               /* the whole effect again every so many seconds (0 = plays through once) */
    /* over every layer */
    float size, amount, speed, brightness;   /* 1 = as designed */
    LxVec3 tint;
    /* the light it throws on the world around it */
    bool light_on, light_shadows;
    LxVec3 light_color;
    float light_intensity, light_range, light_flicker, light_height;
    float light_life;           /* 0 = as long as it plays; else a flash that dies away in so many seconds */
    int count;
    LxParticleLayer layers[LX_PARTICLE_LAYERS];
    /* running */
    bool playing;
    float time, stop_time;      /* seconds since it started; when it was told to stop (< 0 = it wasn't) */
    bool remove_when_done, extra_layer;
} LxParticles;

LxParticles *lx_add_particles(LxScene *s, LxEntity e, const char *preset);   /* NULL = "Campfire" */
LxParticles *lx_get_particles(LxScene *s, LxEntity e);
bool lx_particles_use_preset(LxParticles *p, const char *preset);            /* replaces its layers; false = no such preset */
void lx_particles_play(LxScene *s, LxEntity e);                              /* from the start */
void lx_particles_stop(LxScene *s, LxEntity e, bool at_once);                /* no new ones appear; at_once: the living vanish too */
bool lx_particles_playing(LxScene *s, LxEntity e);                           /* anything still to see */
float lx_particles_length(const LxParticles *p);                             /* seconds until it's over, 0 = it runs on */
/* a one-off effect at a place in the world; it removes itself when it's over (an endless one stays until it's destroyed) */
LxEntity lx_spawn_effect(LxScene *s, const char *preset, LxVec3 position, float size);
int lx_particle_preset_count(void);
const char *lx_particle_preset_name(int index);
const char *lx_particle_preset_group(int index);
const char *lx_particle_preset_about(int index);
int lx_particle_add_layer(LxParticles *p, LxParticleLook look);              /* a sensible new layer; its index, -1 = full */
void lx_particle_remove_layer(LxParticles *p, int index);
void lx_particle_layer_defaults(LxParticleLayer *l, LxParticleLook look);

LxEntity lx_spawn_primitive(LxScene *s, LxPrimitive p, const char *name, LxVec3 pos);
LxEntity lx_scene_main_camera(const LxScene *s);
LxEntity lx_scene_listener(const LxScene *s);
/* Marks static geometry as changed so GI/acoustic structures rebuild. */
void lx_scene_mark_static_dirty(LxScene *s);
uint32_t lx_scene_static_version(const LxScene *s);

/* Ray picking against mesh renderers. Returns hit entity or 0. */
LxEntity lx_scene_raycast(LxScene *s, LxRay ray, float max_dist, float *out_dist);

/* Serialization (.lxscene text format) */
char *lx_scene_serialize(const LxScene *s); /* free with lx_free */
LxScene *lx_scene_deserialize(const char *text);
bool lx_scene_save(const LxScene *s, const char *path);
LxScene *lx_scene_load(const char *path);

/* ===================================================================
 *  Behaviours — the game coding API.
 *  Register a behaviour once at startup; attach it to entities by name.
 * =================================================================== */
typedef struct LxBehaviourCtx {
    LxScene *scene;
    LxEntity self;
    void *state;      /* zero-initialised block of state_size bytes */
    float *params;    /* editable in the inspector */
} LxBehaviourCtx;

/* What a behaviour learns about a collision. `normal` points away from `other`, towards you. */
typedef struct LxCollision {
    LxEntity other;
    LxVec3 point, normal;
    float impulse;              /* strength of the hit (N*s): use it for impact sounds/damage */
    LxVec3 relative_velocity;   /* other's velocity relative to you at the contact */
} LxCollision;

typedef struct LxBehaviourDesc {
    const char *name;
    size_t state_size;
    const char *param_names[LX_BEHAVIOUR_PARAMS];
    float param_defaults[LX_BEHAVIOUR_PARAMS];
    void (*on_start)(LxBehaviourCtx *ctx);
    void (*on_update)(LxBehaviourCtx *ctx, float dt);
    void (*on_destroy)(LxBehaviourCtx *ctx);
    /* optional: */
    void (*on_fixed_update)(LxBehaviourCtx *ctx, float fixed_dt);   /* before each physics step */
    void (*on_late_update)(LxBehaviourCtx *ctx, float dt);          /* after physics: cameras */
    void (*on_collision_enter)(LxBehaviourCtx *ctx, const LxCollision *c);
    void (*on_collision_exit)(LxBehaviourCtx *ctx, LxEntity other);
    void (*on_trigger_enter)(LxBehaviourCtx *ctx, LxEntity other);
    void (*on_trigger_exit)(LxBehaviourCtx *ctx, LxEntity other);
    /* messages sent with lx_send_message / lx_broadcast / lx_send_message_after / finished tweens */
    void (*on_message)(LxBehaviourCtx *ctx, const char *message, float value, LxEntity sender);
} LxBehaviourDesc;

void lx_register_behaviour(const LxBehaviourDesc *desc);
int lx_behaviour_count(void);
const LxBehaviourDesc *lx_behaviour_at(int index);
const LxBehaviourDesc *lx_behaviour_find(const char *name);
void lx_register_builtin_behaviours(void);

/* Game scripts: each file in Assets/Scripts registers its behaviours with
 *     LX_SCRIPT_REGISTER(filename_without_extension) { lx_register_behaviour(&desc); }
 * The build generates the call for every script file automatically. */
#define LX_SCRIPT_REGISTER(name) void lx_script_##name(void)

/* Runs behaviours (start on first tick), physics and crowds for a scene. */
void lx_scene_simulate(LxScene *s, float dt);
void lx_scene_stop_simulation(LxScene *s);

/* ===================================================================
 *  State Graphs: visual state machines (.lxgraph assets).
 *  A graph has states; a state runs a list of actions; events move it to another state.
 *  Objects run graphs through the State Graph component (several per object).
 * =================================================================== */
typedef enum LxFsmType {
    LX_FSM_FLOAT, LX_FSM_INT, LX_FSM_BOOL, LX_FSM_STRING, LX_FSM_VEC3, LX_FSM_COLOR, LX_FSM_OBJECT,
    LX_FSM_ASSET,      /* a reference to an asset ("Prefabs/Coin.lxprefab") */
    LX_FSM_EVENT,      /* an event name (parameters only) */
    LX_FSM_ENUM,       /* one of the options in the parameter's options ("A|B|C"), stored as its index */
    LX_FSM_VEC2,       /* "x y" */
    LX_FSM_QUAT,       /* a rotation; written as degrees "x y z" */
    LX_FSM_RECT,       /* "x y width height" */
    LX_FSM_MATERIAL,   /* a material asset ("Materials/Stone.lxmat") */
    LX_FSM_TEXTURE,    /* a texture asset */
    LX_FSM_ARRAY,      /* a list of values of one type: "float: 1, 2, 3"; a handle at run time (lx_array_*) */
    LX_FSM_ANY,        /* parameters only: takes a value or a variable of any type (array items) */
    LX_FSM_TYPE_COUNT
} LxFsmType;

#define LX_FSM_MAX_PARAMS 16
#define LX_FSM_GRAPHS_PER_OBJECT 4
#define LX_FSM_P_OUT 1u        /* the parameter receives a result: it must be a variable */
#define LX_FSM_P_OPTIONAL 2u   /* may be left as None */

typedef struct LxFsmParamDesc {
    const char *name;
    LxFsmType type;
    const char *def;          /* default value as text ("1.5", "Owner", "true", "0 1 0") */
    unsigned flags;
    const char *options;      /* ENUM: "Linear|Ease In|..."; ASSET: kind ("prefab", "sound", "material", "scene", "texture", "model") */
    const char *tooltip;
} LxFsmParamDesc;

typedef enum LxFsmUpdate { LX_FSM_ONCE, LX_FSM_EVERY_FRAME, LX_FSM_FIXED, LX_FSM_LATE } LxFsmUpdate;
#define LX_FSM_A_CONTINUOUS 1u   /* runs until it calls lx_fsm_finish (Wait, Move Object...): update mode doesn't apply */

struct LxFsmCtx;
typedef struct LxFsmActionDesc {
    const char *name;
    const char *category;     /* "Transform/Movement": a slash makes sub-categories */
    const char *description;
    const char *summary;      /* plain-English line with {0}..{11} for parameter values */
    LxFsmParamDesc params[LX_FSM_MAX_PARAMS];
    size_t state_size;        /* zeroed every time the state is entered */
    unsigned flags;
    LxFsmUpdate default_update;
    void (*on_enter)(struct LxFsmCtx *c);
    void (*on_update)(struct LxFsmCtx *c);   /* EVERY_FRAME / FIXED / LATE, or continuous actions */
    void (*on_exit)(struct LxFsmCtx *c);
} LxFsmActionDesc;

typedef struct LxFsmCtx {
    LxScene *scene;
    LxEntity self;
    float dt;
    void *state;
    struct LxFsmRun *run;
    int action;
} LxFsmCtx;

void lx_fsm_register_action(const LxFsmActionDesc *desc);   /* also from scripts: your own actions */
int lx_fsm_action_count(void);
const LxFsmActionDesc *lx_fsm_action_at(int i);
const LxFsmActionDesc *lx_fsm_action_find(const char *name);
void lx_fsm_register_builtin_actions(void);

/* parameter values inside an action */
float lx_fsm_float(struct LxFsmCtx *c, int p);
int lx_fsm_int(struct LxFsmCtx *c, int p);
bool lx_fsm_bool(struct LxFsmCtx *c, int p);
const char *lx_fsm_string(struct LxFsmCtx *c, int p);
LxVec3 lx_fsm_vec3(struct LxFsmCtx *c, int p);
LxVec4 lx_fsm_color(struct LxFsmCtx *c, int p);
LxEntity lx_fsm_object(struct LxFsmCtx *c, int p);   /* 0 = None */
const char *lx_fsm_asset(struct LxFsmCtx *c, int p);
const char *lx_fsm_event(struct LxFsmCtx *c, int p); /* "" = None */
bool lx_fsm_is_none(struct LxFsmCtx *c, int p);      /* left empty (None) */
void lx_fsm_set_float(struct LxFsmCtx *c, int p, float v);   /* parameter bound to a variable */
void lx_fsm_set_int(struct LxFsmCtx *c, int p, int v);
void lx_fsm_set_bool(struct LxFsmCtx *c, int p, bool v);
void lx_fsm_set_string(struct LxFsmCtx *c, int p, const char *v);
void lx_fsm_set_vec3(struct LxFsmCtx *c, int p, LxVec3 v);
void lx_fsm_set_color(struct LxFsmCtx *c, int p, LxVec4 v);
void lx_fsm_set_object(struct LxFsmCtx *c, int p, LxEntity v);
void lx_fsm_finish(struct LxFsmCtx *c);                       /* this action is done */
/* how far along a long action is, 0..1: the State Graph editor shows it as a bar while playing. Actions with a
 * Duration, Time, Delay or Timeout setting get one without calling this. */
void lx_fsm_progress(struct LxFsmCtx *c, float p);
void lx_fsm_send(struct LxFsmCtx *c, const char *event);      /* to this graph (changes state) */
float lx_fsm_state_time(struct LxFsmCtx *c);                  /* seconds in the current state */
/* the event that entered this state: its value, who sent it, and the other object (collisions, triggers) */
float lx_fsm_event_value(struct LxFsmCtx *c);
LxEntity lx_fsm_event_sender(struct LxFsmCtx *c);
LxEntity lx_fsm_event_other(struct LxFsmCtx *c);

/* the State Graph component */
typedef struct LxStateGraphOverride { char var[LX_NAME_MAX]; char value[LX_REF_MAX]; } LxStateGraphOverride;
typedef struct LxStateGraphSlot {
    char graph[LX_REF_MAX];               /* "Graphs/Enemy.lxgraph" */
    int override_count;
    LxStateGraphOverride overrides[16];   /* per-object values of the graph's Inspector variables */
} LxStateGraphSlot;
typedef struct LxStateGraph { int count; LxStateGraphSlot slots[LX_FSM_GRAPHS_PER_OBJECT]; } LxStateGraph;
LxStateGraph *lx_add_state_graph(LxScene *s, LxEntity e, const char *graph_ref);   /* adds a slot if it has one */
LxStateGraph *lx_get_state_graph(LxScene *s, LxEntity e);

/* talking to graphs from code */
int lx_fsm_send_event(LxScene *s, LxEntity target, const char *event, float value, LxEntity sender);   /* returns graphs that reacted */
int lx_fsm_broadcast_event(LxScene *s, const char *event, float value, LxEntity sender);
const char *lx_fsm_current_state(LxScene *s, LxEntity e, int slot);   /* "" when not running */
float lx_fsm_get_var_float(LxScene *s, LxEntity e, int slot, const char *var);
bool lx_fsm_set_var_float(LxScene *s, LxEntity e, int slot, const char *var, float v);
/* global variables (Assets/Globals.lxglobals) */
float lx_fsm_global_float(const char *name);
void lx_fsm_set_global_float(const char *name, float v);

/* more parameter types inside an action */
LxQuat lx_fsm_quat(struct LxFsmCtx *c, int p);
void lx_fsm_set_quat(struct LxFsmCtx *c, int p, LxQuat q);
int lx_fsm_array(struct LxFsmCtx *c, int p);   /* the array a parameter is bound to (0 = none) */

/* ===================================================================
 *  Arrays: lists of floats, ints, bools, strings, vectors, colours, objects... (the State Graph's Array
 *  variables are these). An LxArray is a handle: 0 is none, a destroyed array's handle stops working.
 *  Indexes start at 0; out-of-range reads give 0 / "" / None, out-of-range writes do nothing.
 * =================================================================== */
typedef int LxArray;
LxArray lx_array_create(LxFsmType element_type);
void lx_array_destroy(LxArray a);
bool lx_array_valid(LxArray a);
LxFsmType lx_array_type(LxArray a);
int lx_array_length(LxArray a);
void lx_array_clear(LxArray a);
void lx_array_resize(LxArray a, int length);          /* new items are 0 / "" / None */
void lx_array_remove_at(LxArray a, int index);
void lx_array_insert_at(LxArray a, int index);        /* an empty item, then set it */
void lx_array_swap(LxArray a, int i, int j);
void lx_array_reverse(LxArray a);
void lx_array_shuffle(LxArray a);
void lx_array_sort(LxArray a, bool descending);       /* numbers by value, text alphabetically, objects by name */
void lx_array_copy(LxArray to, LxArray from);         /* to becomes a copy (converted to its type) */
float lx_array_get_float(LxArray a, int i);
int lx_array_get_int(LxArray a, int i);
bool lx_array_get_bool(LxArray a, int i);
const char *lx_array_get_string(LxArray a, int i);    /* any type as text */
LxVec3 lx_array_get_vec3(LxArray a, int i);
LxVec4 lx_array_get_color(LxArray a, int i);
LxEntity lx_array_get_object(LxArray a, int i);
void lx_array_set_float(LxArray a, int i, float v);
void lx_array_set_int(LxArray a, int i, int v);
void lx_array_set_bool(LxArray a, int i, bool v);
void lx_array_set_string(LxArray a, int i, const char *v);
void lx_array_set_vec3(LxArray a, int i, LxVec3 v);
void lx_array_set_color(LxArray a, int i, LxVec4 v);
void lx_array_set_object(LxArray a, int i, LxEntity v);
int lx_array_add_float(LxArray a, float v);           /* the add functions return the new item's index */
int lx_array_add_int(LxArray a, int v);
int lx_array_add_bool(LxArray a, bool v);
int lx_array_add_string(LxArray a, const char *v);
int lx_array_add_vec3(LxArray a, LxVec3 v);
int lx_array_add_color(LxArray a, LxVec4 v);
int lx_array_add_object(LxArray a, LxEntity v);
int lx_array_find_float(LxArray a, float v);          /* the first index holding it, or -1 */
int lx_array_find_string(LxArray a, const char *v);
int lx_array_find_object(LxArray a, LxEntity v);
/* the arrays State Graphs use */
LxArray lx_fsm_get_var_array(LxScene *s, LxEntity e, int slot, const char *var);
LxArray lx_fsm_global_array(const char *name);

/* ===================================================================
 *  Models (FBX), skinned meshes, animation and humanoid avatars
 * =================================================================== */

/* Import settings live next to the model in "<file>.lximport" (the editor writes them). */
typedef enum LxRigType {
    LX_RIG_NONE,       /* a static model: no skeleton, no animation */
    LX_RIG_GENERIC,    /* the skeleton as it is: its animations play on models with the same bone names */
    LX_RIG_HUMANOID    /* bones mapped to a standard human (an avatar): animations retarget to any humanoid */
} LxRigType;

/* The humanoid avatar's bones, in Unity's HumanBodyBones order. */
typedef enum LxHumanBone {
    LX_HB_HIPS, LX_HB_LEFT_UPPER_LEG, LX_HB_RIGHT_UPPER_LEG, LX_HB_LEFT_LOWER_LEG, LX_HB_RIGHT_LOWER_LEG,
    LX_HB_LEFT_FOOT, LX_HB_RIGHT_FOOT, LX_HB_SPINE, LX_HB_CHEST, LX_HB_NECK, LX_HB_HEAD,
    LX_HB_LEFT_SHOULDER, LX_HB_RIGHT_SHOULDER, LX_HB_LEFT_UPPER_ARM, LX_HB_RIGHT_UPPER_ARM,
    LX_HB_LEFT_LOWER_ARM, LX_HB_RIGHT_LOWER_ARM, LX_HB_LEFT_HAND, LX_HB_RIGHT_HAND,
    LX_HB_LEFT_TOES, LX_HB_RIGHT_TOES, LX_HB_LEFT_EYE, LX_HB_RIGHT_EYE, LX_HB_JAW,
    LX_HB_LEFT_THUMB_PROXIMAL, LX_HB_LEFT_THUMB_INTERMEDIATE, LX_HB_LEFT_THUMB_DISTAL,
    LX_HB_LEFT_INDEX_PROXIMAL, LX_HB_LEFT_INDEX_INTERMEDIATE, LX_HB_LEFT_INDEX_DISTAL,
    LX_HB_LEFT_MIDDLE_PROXIMAL, LX_HB_LEFT_MIDDLE_INTERMEDIATE, LX_HB_LEFT_MIDDLE_DISTAL,
    LX_HB_LEFT_RING_PROXIMAL, LX_HB_LEFT_RING_INTERMEDIATE, LX_HB_LEFT_RING_DISTAL,
    LX_HB_LEFT_LITTLE_PROXIMAL, LX_HB_LEFT_LITTLE_INTERMEDIATE, LX_HB_LEFT_LITTLE_DISTAL,
    LX_HB_RIGHT_THUMB_PROXIMAL, LX_HB_RIGHT_THUMB_INTERMEDIATE, LX_HB_RIGHT_THUMB_DISTAL,
    LX_HB_RIGHT_INDEX_PROXIMAL, LX_HB_RIGHT_INDEX_INTERMEDIATE, LX_HB_RIGHT_INDEX_DISTAL,
    LX_HB_RIGHT_MIDDLE_PROXIMAL, LX_HB_RIGHT_MIDDLE_INTERMEDIATE, LX_HB_RIGHT_MIDDLE_DISTAL,
    LX_HB_RIGHT_RING_PROXIMAL, LX_HB_RIGHT_RING_INTERMEDIATE, LX_HB_RIGHT_RING_DISTAL,
    LX_HB_RIGHT_LITTLE_PROXIMAL, LX_HB_RIGHT_LITTLE_INTERMEDIATE, LX_HB_RIGHT_LITTLE_DISTAL,
    LX_HB_UPPER_CHEST,
    LX_HB_COUNT
} LxHumanBone;
const char *lx_human_bone_name(LxHumanBone b);      /* "LeftUpperArm" ... */
bool lx_human_bone_required(LxHumanBone b);         /* the 15 an avatar must have */

/* Lightmap UVs of a model: Auto uses the model's own second UV set when it has one and generates one when it
 * doesn't; Generate always unwraps; Model's Own never does (meshes without one can't take baked lighting). */
typedef enum LxLightmapUvMode { LX_LMUV_AUTO, LX_LMUV_GENERATE, LX_LMUV_OWN } LxLightmapUvMode;
#define LX_MAX_CLIPS 64
/* What a clip does with each part of its root's movement. Three things can be done with it, and all
 * three are wanted: a walk's travel should move the object so the character goes somewhere and takes
 * its collider with it; a run's bob should stay in the animation, because that is the run; and a clip
 * whose root wanders when it should not wants that thrown away. */
typedef enum LxRootChannel {
    LX_ROOT_TO_OBJECT,   /* leaves the pose and moves the object - root motion */
    LX_ROOT_IN_POSE,     /* stays in the animation, and the object does not move */
    LX_ROOT_PINNED       /* leaves the pose and goes nowhere: neither the body nor the object moves */
} LxRootChannel;

typedef struct LxClipSettings {
    char name[64];
    bool loop;
    LxRootChannel travel;    /* side to side and forward (default: it moves the object) */
    LxRootChannel up_down;   /* default: in the pose, because a run is meant to rise and fall */
    LxRootChannel turn;      /* default: in the pose, until a clip is meant to steer */
} LxClipSettings;
typedef struct LxModelImport {
    float scale;                     /* extra scale on top of the file's units (1 = as authored, in metres) */
    bool import_materials, import_animations, calculate_normals;
    float smoothing_angle;           /* degrees, when normals are calculated */
    LxLightmapUvMode lightmap_uvs;   /* where the second UV set for baked lighting comes from */
    LxRigType rig;
    char avatar[LX_HB_COUNT][64];    /* humanoid: the rig's bone for each human bone ("" = none) */
    int clip_count;
    LxClipSettings clips[LX_MAX_CLIPS];
} LxModelImport;
LxModelImport lx_model_import_defaults(void);
void lx_clip_settings_defaults(LxClipSettings *c);   /* loop, and where each of the root's channels goes */
const char *lx_root_channel_name(LxRootChannel c);
bool lx_model_import_load(const char *model_path, LxModelImport *out);    /* reads <model>.lximport */
bool lx_model_import_save(const char *model_path, const LxModelImport *imp);

typedef struct LxModel LxModel;
LxModel *lx_asset_model(const char *ref);            /* "Models/Hero.fbx" (cached; NULL if it fails) */
void lx_model_reload(const char *ref);              /* after its file or import settings change */
int lx_model_bone_count(const LxModel *m);
const char *lx_model_bone_name(const LxModel *m, int i);
int lx_model_bone_parent(const LxModel *m, int i);
int lx_model_node_count(const LxModel *m);           /* every node: bones, meshes, empties */
const char *lx_model_node_name(const LxModel *m, int i);
int lx_model_node_parent(const LxModel *m, int i);
bool lx_model_node_is_bone(const LxModel *m, int i);
int lx_model_mesh_count(const LxModel *m);
int lx_model_clip_count(const LxModel *m);
const char *lx_model_clip_name(const LxModel *m, int i);
float lx_model_clip_length(const LxModel *m, int i);   /* seconds */
const LxModelImport *lx_model_settings(const LxModel *m);
LxRigType lx_model_rig(const LxModel *m);
int lx_model_avatar_bone(const LxModel *m, LxHumanBone b);   /* bone index or -1 */
const char *lx_model_error(const char *ref);           /* why a model failed to load */
LxAabb lx_model_bounds(const LxModel *m);

/* Humanoid avatars: fill the mapping from bone names (Unity, Mixamo, Unreal, Blender/Rigify, 3ds Max Biped). */
int lx_avatar_automap(const LxModel *m, char out[LX_HB_COUNT][64]);   /* returns bones mapped */
bool lx_avatar_is_valid(char avatar[LX_HB_COUNT][64], char *missing, size_t cap);

/* Places a model in the scene: its node hierarchy (bones included, so things can be attached to a
 * hand), mesh renderers and - with a rig - an Animator on the root. */
LxEntity lx_model_instantiate(LxScene *s, const char *model_ref, LxVec3 position, LxEntity parent);

/* Animator: plays clips on a model's skeleton. Clips are "Models/Dance.fbx#ClipName" (or "#0").
 * Generic rigs play clips whose bone names match; humanoid rigs retarget any humanoid clip. */
typedef struct LxAnimator {
    char model[LX_REF_MAX];          /* the model whose skeleton this object has */
    char clip[LX_REF_MAX];           /* clip played on start (ignored when a graph drives the animator) */
    char graph[LX_REF_MAX];          /* an animator graph (.lxanim) that drives it: states, parameters, blend trees */
    float speed;
    bool loop, play_on_start;
    bool root_motion;                /* keep the hips' horizontal movement (else it stays in place) */
    bool foot_ik;                    /* plant the feet on the ground under them */
    float foot_ik_weight;            /* how much of that shows (0..1) */
} LxAnimator;
void lx_animator_play(LxScene *s, LxEntity e, const char *clip_ref, float fade_seconds);
void lx_animator_stop(LxScene *s, LxEntity e);
LxEntity lx_find_animator(LxScene *s, LxEntity e);   /* e if it has an Animator, else the first one below it (0 = none) */
bool lx_animator_playing(LxScene *s, LxEntity e);
float lx_animator_time(LxScene *s, LxEntity e);
void lx_animator_set_time(LxScene *s, LxEntity e, float seconds);
const char *lx_animator_current_clip(LxScene *s, LxEntity e);
void lx_animator_reset_pose(LxScene *s, LxEntity e);           /* stop and return the bones to the model's rest pose */
void lx_animator_update(LxScene *s, LxEntity e, float dt);   /* advance + pose now (the editor's preview uses it) */
void lx_scene_update_animation(LxScene *s, float dt);        /* every animator (lx_scene_simulate calls it) */

/* ---- animator graphs (.lxanim): a state machine over animation ----
 * An animator graph's states play clips or blend trees, and its transitions are driven by parameters
 * rather than by events: set a float as the character speeds up and the graph walks, then runs, blending
 * as it goes. Setting a parameter is all a game ever does; the graph decides what plays. */
float lx_animator_get_float(LxScene *s, LxEntity e, const char *param);
void lx_animator_set_float(LxScene *s, LxEntity e, const char *param, float v);
int lx_animator_get_int(LxScene *s, LxEntity e, const char *param);
void lx_animator_set_int(LxScene *s, LxEntity e, const char *param, int v);
bool lx_animator_get_bool(LxScene *s, LxEntity e, const char *param);
void lx_animator_set_bool(LxScene *s, LxEntity e, const char *param, bool v);
void lx_animator_set_trigger(LxScene *s, LxEntity e, const char *param);     /* fires one transition, then clears */
void lx_animator_reset_trigger(LxScene *s, LxEntity e, const char *param);
bool lx_animator_has_param(LxScene *s, LxEntity e, const char *param);
/* layers: 0 is the base, the rest blend over it by weight (and through their bone mask) */
int lx_animator_layer_count(LxScene *s, LxEntity e);
float lx_animator_layer_weight(LxScene *s, LxEntity e, int layer);
void lx_animator_set_layer_weight(LxScene *s, LxEntity e, int layer, float weight);
/* what a layer is playing: its state's name, its tag, and how far through it is (in cycles) */
const char *lx_animator_state(LxScene *s, LxEntity e, int layer);
const char *lx_animator_state_tag(LxScene *s, LxEntity e, int layer);
float lx_animator_normalized_time(LxScene *s, LxEntity e, int layer);
bool lx_animator_in_transition(LxScene *s, LxEntity e, int layer);
/* go to a state now, cross-fading over fade seconds (0 = at once), whatever the transitions say */
bool lx_animator_play_state(LxScene *s, LxEntity e, int layer, const char *state, float fade);

/* What root motion is doing on an object right now: which bone drives it, whose clip settings are in
 * force, where each channel is going, and what it moved the object by on the last frame. Everything
 * about root motion is decided per clip and can look like a bug from the outside, so it can be read. */
typedef struct LxRootMotionInfo {
    bool has_root;                  /* the animator has a skeleton with a root to move */
    bool enabled;                   /* the Animator's own Root Motion switch */
    char root_bone[64];             /* the bone the movement is taken from */
    char clip[LX_REF_MAX];          /* the clip whose settings are in force ("" = none playing) */
    bool travel_moves_object;       /* false: it stays in the pose, and the body travels away from the object */
    bool up_down_moves_object;
    bool turn_moves_object;
    LxVec3 last_step;               /* what the object was moved by, last frame */
    float last_turn;                /* and turned by, in radians */
} LxRootMotionInfo;
bool lx_animator_root_motion_info(LxScene *s, LxEntity e, LxRootMotionInfo *out);

/* ---- inverse kinematics ----
 * A goal moves the end of a limb to a point in the world, and the limb bends to follow. The weight
 * decides how much of that shows, so a hand can be eased onto a ledge rather than snapped to it. */
typedef enum LxIkGoal { LX_IK_LEFT_FOOT, LX_IK_RIGHT_FOOT, LX_IK_LEFT_HAND, LX_IK_RIGHT_HAND, LX_IK_GOAL_COUNT } LxIkGoal;
void lx_animator_set_ik_goal(LxScene *s, LxEntity e, LxIkGoal goal, LxVec3 position, float weight);
void lx_animator_set_ik_rotation(LxScene *s, LxEntity e, LxIkGoal goal, LxQuat rotation, float weight);
void lx_animator_clear_ik_goal(LxScene *s, LxEntity e, LxIkGoal goal);
void lx_animator_set_look_at(LxScene *s, LxEntity e, LxVec3 position, float weight);   /* turns the head */
void lx_animator_clear_look_at(LxScene *s, LxEntity e);

/* The two-bone solver itself: hip, knee and ankle (or shoulder, elbow and wrist) in world space, and
 * where the ankle should end up. The pole decides which way the knee points. Hands back the world
 * rotations the two bones need; false when the limb has no length to work with. */
typedef struct LxIkResult { LxQuat root, mid; bool reached; } LxIkResult;
bool lx_ik_two_bone(LxVec3 root, LxVec3 mid, LxVec3 end, LxVec3 target, LxVec3 pole,
                    LxQuat root_world, LxQuat mid_world, float weight, LxIkResult *out);
void lx_scene_update_skins(LxScene *s);                      /* deform skinned meshes (the renderer calls it) */

/* ===================================================================
 *  Gameplay: prefabs, tags, messages, timers, tweens, time, random, save data
 * =================================================================== */

/* Prefabs (.lxprefab): a saved object with its children and components, spawned any number of times.
 * The root is saved without its position; instances remember which prefab they came from. */
bool lx_prefab_save(const LxScene *s, LxEntity root, const char *path);
LxEntity lx_prefab_instantiate(LxScene *s, const char *prefab_ref, LxVec3 position, LxEntity parent);
LxEntity lx_prefab_instantiate_text(LxScene *s, const char *text, LxVec3 position, LxEntity parent);
const char *lx_entity_prefab(const LxScene *s, LxEntity e);           /* "" when not a prefab instance */
void lx_entity_set_prefab(LxScene *s, LxEntity e, const char *prefab_ref);
char *lx_entity_serialize(const LxScene *s, LxEntity root);           /* prefab text; free with lx_free */

LxEntity lx_entity_find_child(const LxScene *s, LxEntity parent, const char *name);   /* searches all descendants */

/* Layers: every object is on one, and they are named in Project Settings. What a layer is for is up
 * to the game - ground, enemies, scenery - and two things use them: the collision matrix, which decides
 * which layers touch each other at all, and the queries, which take a mask of the layers to look at.
 *
 * A mask is a bit per layer. In a graph, where bits are awkward, the queries take the names instead:
 * "Ground, Props" means those two, and nothing means every layer. */
typedef struct LxLayers { char name[LX_LAYER_COUNT][LX_LAYER_NAME_MAX]; } LxLayers;
/* the project's tags, for the editor's lists. The game itself goes by the text an object carries */
#define LX_TAGS_MAX 64
typedef struct LxTags { char name[LX_TAGS_MAX][32]; } LxTags;
LxLayers *lx_layers(void);                        /* the project's, live: editing it changes the game */
const char *lx_layer_name(int layer);             /* its name, or "Layer 9" when it has none */
bool lx_layer_named(int layer);                   /* someone gave it a name */
int lx_layer_find(const char *name);              /* -1 when no layer is called that */
/* "Ground, Props" -> the bits for those layers. Empty or NULL is every layer, and a name no layer has
 * is ignored, so a typo narrows the search rather than silently finding nothing. */
uint32_t lx_layer_mask(const char *names);
void lx_layer_mask_names(uint32_t mask, char *out, size_t cap);   /* back the other way, for showing it */

/* An object's layer. Its colliders are on it, so this is what the collision matrix and every query see. */
void lx_entity_set_layer(LxScene *s, LxEntity e, int layer);
int lx_entity_layer(const LxScene *s, LxEntity e);

/* Tags: one short label per object ("Player", "Enemy", "Pickup") for finding things quickly. */
#define LX_TAG_MAX 32
void lx_entity_set_tag(LxScene *s, LxEntity e, const char *tag);
const char *lx_entity_tag(const LxScene *s, LxEntity e);
bool lx_entity_has_tag(const LxScene *s, LxEntity e, const char *tag);
LxEntity lx_entity_find_with_tag(const LxScene *s, const char *tag);     /* first one, or 0 */
int lx_entities_with_tag(const LxScene *s, const char *tag, LxEntity *out, int max);

/* Messages: call on_message on an object's behaviour. Returns true if a behaviour received it. */
bool lx_send_message(LxScene *s, LxEntity target, const char *message, float value, LxEntity sender);
int lx_broadcast(LxScene *s, const char *message, float value, LxEntity sender);   /* every object; returns receivers */
int lx_send_message_to_tag(LxScene *s, const char *tag, const char *message, float value, LxEntity sender);
/* Global events for systems that aren't objects (score, game state, UI). */
typedef void (*LxEventFn)(const char *event, float value, void *user);
int lx_event_listen(const char *event, LxEventFn fn, void *user);   /* returns an id for lx_event_unlisten */
void lx_event_unlisten(int id);
int lx_event_emit(const char *event, float value);                  /* returns listeners called */

/* Timers run on game time (paused, slowed or sped up with the time scale). A timer that belongs to an
 * object is cancelled when the object is destroyed. interval 0 = once, else repeats. */
typedef void (*LxTimerFn)(LxScene *s, LxEntity owner, void *user);
int lx_timer_start(LxScene *s, LxEntity owner, float delay, float interval, LxTimerFn fn, void *user);
int lx_send_message_after(LxScene *s, LxEntity target, const char *message, float value, float delay);
void lx_timer_cancel(LxScene *s, int timer);

/* Tweens: animate a value over time with easing. The object gets the message (if set) when it finishes. */
typedef enum LxEase {
    LX_EASE_LINEAR, LX_EASE_IN, LX_EASE_OUT, LX_EASE_IN_OUT, LX_EASE_BACK_OUT, LX_EASE_ELASTIC_OUT, LX_EASE_BOUNCE_OUT
} LxEase;
float lx_ease(LxEase ease, float t);
int lx_tween_position(LxScene *s, LxEntity e, LxVec3 to, float seconds, LxEase ease);
int lx_tween_scale(LxScene *s, LxEntity e, LxVec3 to, float seconds, LxEase ease);
int lx_tween_euler(LxScene *s, LxEntity e, LxVec3 to_degrees, float seconds, LxEase ease);
int lx_tween_float(LxScene *s, LxEntity owner, float *value, float to, float seconds, LxEase ease);
void lx_tween_set_done_message(LxScene *s, int tween, const char *message);
void lx_tween_set_loop(LxScene *s, int tween, bool ping_pong);      /* repeats forever (back and forth) */
void lx_tween_cancel(LxScene *s, int tween);
void lx_tweens_cancel_for(LxScene *s, LxEntity e);

/* Time */
void lx_time_set_scale(float scale);   /* 0 = paused, 0.5 = slow motion, 1 = normal */
float lx_time_scale(void);
float lx_game_time(const LxScene *s);  /* game-time seconds since play started */
float lx_delta_unscaled(const LxScene *s);

/* Random numbers (one shared generator; seed it for repeatable runs) */
void lx_random_seed(uint64_t seed);
float lx_random(void);                         /* 0 .. 1 */
float lx_random_range(float min, float max);
int lx_random_int(int min, int max);           /* min .. max inclusive */
LxVec3 lx_random_in_sphere(float radius);
bool lx_random_chance(float probability);

/* Save data: named values kept between runs of the game (written at the end of each frame they change). */
void lx_save_set_int(const char *key, int value);
void lx_save_set_float(const char *key, float value);
void lx_save_set_string(const char *key, const char *value);
int lx_save_get_int(const char *key, int fallback);
float lx_save_get_float(const char *key, float fallback);
const char *lx_save_get_string(const char *key, const char *fallback);
bool lx_save_has(const char *key);
void lx_save_delete(const char *key);
void lx_save_clear(void);
bool lx_save_write(void);                       /* write now (it also happens automatically) */
void lx_save_set_file(const char *path);        /* where save data lives (set up by the engine) */
const char *lx_save_file(void);

/* Another object's behaviour */
void *lx_behaviour_state(LxScene *s, LxEntity e);   /* its state block (NULL before it starts) */
float *lx_behaviour_params(LxScene *s, LxEntity e);
const char *lx_behaviour_name(const LxScene *s, LxEntity e);

/* ===================================================================
 *  Physics
 * =================================================================== */

LxPhysicsSettings *lx_physics_settings(void);
LxPhysicsSettings lx_physics_defaults(void);

typedef struct LxRaycastHit {
    LxEntity entity;
    LxVec3 point, normal;
    float distance;
} LxRaycastHit;
#define LX_ALL_LAYERS 0xffffffffu

/* Queries test colliders (and character controllers) as they are right now. Triggers are ignored. */
bool lx_physics_raycast(LxScene *s, LxVec3 origin, LxVec3 dir, float max_dist, uint32_t layer_mask, LxRaycastHit *hit);
/* the same, skipping colliders on `ignore` and everything under it (a gun's ray never hits its own player) */
bool lx_physics_raycast_ignore(LxScene *s, LxVec3 origin, LxVec3 dir, float max_dist, uint32_t layer_mask, LxEntity ignore, LxRaycastHit *hit);
bool lx_physics_sphere_cast(LxScene *s, LxVec3 origin, float radius, LxVec3 dir, float max_dist, uint32_t layer_mask,
                            LxRaycastHit *hit);
/* the same, skipping `ignore` and everything under it: a camera's occlusion check from inside its own player */
bool lx_physics_sphere_cast_ignore(LxScene *s, LxVec3 origin, float radius, LxVec3 dir, float max_dist, uint32_t layer_mask,
                                   LxEntity ignore, LxRaycastHit *hit);
int lx_physics_overlap_sphere(LxScene *s, LxVec3 center, float radius, uint32_t layer_mask, LxEntity *out, int max_out);
int lx_physics_overlap_box(LxScene *s, LxVec3 center, LxVec3 half_extents, LxQuat rot, uint32_t layer_mask, LxEntity *out,
                           int max_out);

/* Rigidbodies (no-ops for entities without one) */
void lx_rigidbody_add_force(LxScene *s, LxEntity e, LxVec3 force);           /* N, applied over the next step */
void lx_rigidbody_add_impulse(LxScene *s, LxEntity e, LxVec3 impulse);       /* N*s, instant (jumps, explosions) */
void lx_rigidbody_add_impulse_at(LxScene *s, LxEntity e, LxVec3 impulse, LxVec3 world_point); /* also spins it */
void lx_rigidbody_add_torque(LxScene *s, LxEntity e, LxVec3 torque);
void lx_rigidbody_set_velocity(LxScene *s, LxEntity e, LxVec3 v);
LxVec3 lx_rigidbody_velocity(LxScene *s, LxEntity e);
void lx_rigidbody_wake(LxScene *s, LxEntity e);
bool lx_rigidbody_sleeping(LxScene *s, LxEntity e);
void lx_physics_explosion(LxScene *s, LxVec3 center, float radius, float impulse); /* pushes nearby bodies */

/* Character controller: moves by `displacement` (already multiplied by dt), sliding along walls,
 * climbing steps and snapping to slopes. Add gravity yourself. Returns LxCharacterFlags. */
int lx_character_move(LxScene *s, LxEntity e, LxVec3 displacement);
bool lx_character_grounded(LxScene *s, LxEntity e);

/* ===================================================================
 *  Rendering + global illumination
 * =================================================================== */
typedef enum LxGrainStyle {
    LX_GRAIN_MONO,              /* black and white: classic film */
    LX_GRAIN_COLOUR,            /* red, green and blue speckle: pushed film, night cameras */
    LX_GRAIN_HORROR             /* red-heavy, clumpy, strongest in the dark */
} LxGrainStyle;
typedef struct LxGraphicsSettings {
    float render_scale;         /* 0.5 .. 2.0 */
    int particle_quality;       /* 0 low (phones) .. 3 ultra: how finely fire, smoke and liquid are drawn */
    int shadow_resolution;      /* per cascade */
    int shadow_cascades;        /* 1..4 */
    float shadow_distance;
    bool gi_enabled;            /* Live GI: real-time bounce light, sky light and glow */
    int gi_rays_per_frame;      /* the work budget: rays traced per frame (spread over the probes that need light) */
    int gi_rays_per_probe;      /* rays each probe traces when it updates */
    int gi_max_bounces;         /* 1 = one bounce; more = light keeps bouncing */
    int gi_probe_resolution;    /* probes along each axis of each level (the finest level covers ~12 m) */
    float gi_intensity;
    float gi_responsiveness;    /* 0..1 temporal blend per frame */
    bool lod_enabled;
    float lod_bias;
    bool vsync;
    int target_fps;             /* 0 = unlimited */
    float exposure;
    int quality_preset;         /* 0 low, 1 medium, 2 high, 3 ultra */
    /* reflections: probes (cubemaps of the scene, plus an automatic environment probe)
       and screen-space reflections layered on top for exact on-screen detail */
    bool reflections_enabled;
    int reflection_resolution;  /* probe cube face size: 64 .. 512 */
    bool ssr_enabled;
    int ssr_steps;              /* ray-march steps (half resolution) */
    float ssr_max_distance;     /* world units */
    float ssr_thickness;        /* how thick on-screen surfaces are assumed to be */
    float ssr_max_roughness;    /* rougher surfaces use probes only */
    bool reflection_cards;      /* where a screen-space ray misses (off screen, hidden), objects' six-side snapshots stand in */
    /* screen-space ambient occlusion: small creases and contact darkening (only the bounce and sky light darkens) */
    bool ao_enabled;
    float ao_radius;            /* world units */
    float ao_intensity;         /* 0..2 */
    /* camera and lens */
    bool bloom_enabled;         /* bright light glows over its surroundings */
    float bloom_intensity;      /* 0..1 */
    bool godrays_enabled;       /* shafts of light from the sun through gaps (trees, clouds, windows) */
    float godrays_intensity;    /* 0..2 */
    float vignette;             /* 0..1: darker corners */
    float film_grain;           /* 0..1: how strong */
    int grain_style;            /* LX_GRAIN_* */
    float grain_size;           /* 1..4: fine to coarse */
    float chromatic_aberration; /* 0..1: colour fringes towards the edges */
    float contrast;             /* 1 = unchanged */
    float saturation;           /* 1 = unchanged */
    float temperature;          /* -1 cool .. +1 warm */
} LxGraphicsSettings;

typedef struct LxRenderStats {
    int draw_calls, instances_drawn, instances_culled;
    int64_t triangles;
    int gi_rays_traced;
    float gi_ms, cull_ms, frame_ms;
    int probes_active, probe_faces_rendered;
    int particles;              /* particle slots drawn this frame */
    int local_shadows;          /* point / spot lights drawn with shadows this frame */
} LxRenderStats;

typedef struct LxRenderView {
    LxMat4 view, proj;
    LxVec3 eye;
    int width, height;
    float near_clip, far_clip;
    bool draw_grid;
    float grid_cell;             /* the grid's spacing in metres (0: one metre); the editor matches it to snapping */
    bool draw_gizmos;            /* light/camera icons for the editor */
    LxEntity highlight;          /* selection outline */
    LxVec4 clear_color;
} LxRenderView;

typedef struct LxRenderTarget LxRenderTarget;

bool lx_renderer_init(void);
void lx_renderer_shutdown(void);
LxGraphicsSettings *lx_graphics_settings(void);
LxGraphicsSettings lx_graphics_defaults(int quality_preset);
void lx_graphics_apply_preset(LxGraphicsSettings *g, int preset);
/* Render a scene into a target (NULL = window backbuffer). */
void lx_render_scene(LxScene *s, const LxRenderView *view, LxRenderTarget *target);
bool lx_camera_view(LxScene *s, LxEntity camera, int w, int h, LxRenderView *out);
const LxRenderStats *lx_render_stats(void);
LxRenderTarget *lx_render_target_create(int w, int h);
void lx_render_target_resize(LxRenderTarget *rt, int w, int h);
void lx_render_target_destroy(LxRenderTarget *rt);
uint32_t lx_render_target_texture(const LxRenderTarget *rt); /* GL texture of the final LDR image */
void lx_gi_reset(void);  /* GI forgets what it has and gathers its light again */
void lx_reflections_refresh(void);  /* re-capture every reflection probe */

/* ===================================================================
 *  Audio + acoustics
 * =================================================================== */
typedef struct LxAudioSettings {
    float master_volume;
    float bus_volume[LX_BUS_COUNT];
    int sample_rate;
    float speed_of_sound;       /* m/s; 343 in air */
    bool propagation;           /* ray-traced reflections + occlusion */
    int rays_per_source;
    int max_bounces;
    float air_absorption;       /* per metre */
    bool doppler;
} LxAudioSettings;

bool lx_audio_init(void);
void lx_audio_shutdown(void);
LxAudioSettings *lx_audio_settings(void);
LxAudioSettings lx_audio_defaults(void);
const char *lx_audio_backend_name(void);
/* Sync audio sources/listener/geometry from a scene. Call once per frame. */
void lx_audio_update(LxScene *s, float dt);
void lx_audio_play(LxScene *s, LxEntity source);
void lx_audio_stop(LxScene *s, LxEntity source);
void lx_audio_stop_all(void);
void lx_audio_play_oneshot(const char *clip_ref, LxVec3 pos, float volume);
/* Preview channel (editor tools, menus): one non-spatial sound at a time; a new preview replaces the old. */
void lx_audio_preview(const char *clip_ref, float volume, float pitch);
void lx_audio_preview_stop(void);
bool lx_audio_preview_playing(void);
int lx_audio_playing_count(void);   /* sounds currently audible (not fading out) */
float lx_sound_duration(const LxSound *snd);
/* Offline: compute the impulse response between two points (for tests/tools). */
int lx_acoustic_impulse(LxScene *s, LxVec3 src, LxVec3 lst, float *out_ir, int ir_len, int sample_rate);

/* ===================================================================
 *  Crowds — data-oriented, multithreaded agent simulation
 * =================================================================== */
typedef struct LxCrowd LxCrowd;
LxCrowd *lx_crowd_create(int max_agents);
void lx_crowd_destroy(LxCrowd *c);
int lx_crowd_add(LxCrowd *c, LxVec3 pos, float radius, float max_speed);
void lx_crowd_set_target(LxCrowd *c, int agent, LxVec3 target);
void lx_crowd_update(LxCrowd *c, float dt);
int lx_crowd_count(const LxCrowd *c);
LxVec3 lx_crowd_position(const LxCrowd *c, int agent);
LxVec3 lx_crowd_velocity(const LxCrowd *c, int agent);
void lx_crowd_add_obstacle(LxCrowd *c, LxVec3 center, float radius);

/* ===================================================================
 *  Projects
 * =================================================================== */
typedef enum LxPlatform { LX_PLATFORM_WINDOWS, LX_PLATFORM_LINUX, LX_PLATFORM_ANDROID, LX_PLATFORM_COUNT } LxPlatform;
#define LX_MAX_BUILD_SCENES 32



typedef struct LxBuildSettings {
    LxPlatform target;
    char scenes[LX_MAX_BUILD_SCENES][LX_REF_MAX];
    int scene_count;
    bool development_build;
    bool fullscreen;
    int window_width, window_height;
    char android_package[128];
    int android_min_sdk;
    int android_orientation;    /* 0 landscape, 1 portrait */
    char output_dir[LX_PATH_MAX];
    char icon[LX_REF_MAX];      /* game icon image in Assets (PNG/TGA/BMP); empty = default game-controller icon */
    /* the game's mouse pointer when it starts (Set Cursor / lx_mouse_* change it while playing) */
    char cursor[LX_REF_MAX];    /* image in Assets (transparent PNG); empty = the system arrow */
    float cursor_hotspot[2];    /* 0..1 across and down the image: the point that clicks */
    float cursor_size;          /* canvas units (the screen is 1080 tall) */
    int cursor_mode;            /* 0 visible, 1 hidden, 2 locked (mouse look) */
} LxBuildSettings;

typedef struct LxProject {
    char name[LX_NAME_MAX];
    LxLayers layers;
    LxTags tags;
    char company[LX_NAME_MAX];
    char version[32];
    char root[LX_PATH_MAX];       /* project folder */
    char assets[LX_PATH_MAX];     /* <root>/Assets */
    char startup_scene[LX_REF_MAX];
    LxGraphicsSettings graphics;
    LxAudioSettings audio;
    LxPhysicsSettings physics;
    LxBuildSettings build;
} LxProject;

typedef enum LxProjectTemplate { LX_TEMPLATE_EMPTY_3D, LX_TEMPLATE_SAMPLE_3D, LX_TEMPLATE_MOBILE_3D, LX_TEMPLATE_FPS, LX_TEMPLATE_THIRD_PERSON } LxProjectTemplate;

bool lx_project_create(LxProject *p, const char *parent_dir, const char *name, LxProjectTemplate tpl);
bool lx_project_load(LxProject *p, const char *root_dir);
bool lx_project_save(const LxProject *p);
/* the project's starting mouse pointer (Project Settings > General > Game Cursor); games start with it */
void lx_mouse_apply_project_cursor(const LxBuildSettings *b);
const char *lx_platform_name(LxPlatform p);
LxPlatform lx_platform_current(void);
/* the platform the game should behave as: lx_platform_current(), except in the editor's Play mode with Android as the
   Build Settings target - then Android (touch controls on screen, the mouse acts as a finger) */
LxPlatform lx_game_platform(void);

/* ===================================================================
 *  Game UI: HUDs, menus, health bars, buttons (immediate mode)
 *
 *  Call these every frame from a behaviour (on_update or on_late_update); what you draw is shown
 *  for that frame, over the game. Units are "canvas" units: the screen scaled to 1080 units tall
 *  (see lx_ui_set_reference_height), x to the right, y down - so a layout designed at 1080p fits
 *  any resolution and aspect. lx_ui_anchor() chooses which screen point x/y are measured from;
 *  the element is aligned to that point too (TOP_RIGHT puts its top-right corner there).
 *  Text uses the Inter font (regular/bold) or DejaVu Sans Mono.
 * =================================================================== */
#define LX_RGBA(r, g, b, a) ((uint32_t)(r) | ((uint32_t)(g) << 8) | ((uint32_t)(b) << 16) | ((uint32_t)(a) << 24))
#define LX_RGB(r, g, b) LX_RGBA(r, g, b, 255)
#define LX_COLOR_WHITE LX_RGB(255, 255, 255)
#define LX_COLOR_BLACK LX_RGB(0, 0, 0)
#define LX_COLOR_RED LX_RGB(229, 72, 77)
#define LX_COLOR_GREEN LX_RGB(70, 190, 100)
#define LX_COLOR_BLUE LX_RGB(66, 135, 245)
#define LX_COLOR_YELLOW LX_RGB(245, 200, 66)

typedef enum LxUiAnchor {
    LX_ANCHOR_TOP_LEFT, LX_ANCHOR_TOP, LX_ANCHOR_TOP_RIGHT,
    LX_ANCHOR_LEFT, LX_ANCHOR_CENTER, LX_ANCHOR_RIGHT,
    LX_ANCHOR_BOTTOM_LEFT, LX_ANCHOR_BOTTOM, LX_ANCHOR_BOTTOM_RIGHT
} LxUiAnchor;
typedef enum LxUiFont { LX_FONT_REGULAR, LX_FONT_BOLD, LX_FONT_MONO } LxUiFont;

LxVec2 lx_ui_canvas_size(void);                 /* e.g. 1920 x 1080 on a 16:9 screen */
void lx_ui_set_reference_height(float units);   /* default 1080 */
void lx_ui_anchor(LxUiAnchor anchor);           /* for the following calls; resets to TOP_LEFT each frame */
void lx_ui_font(LxUiFont font);                 /* resets to REGULAR each frame */
void lx_ui_rect(float x, float y, float w, float h, uint32_t color, float corner_radius);
void lx_ui_rect_outline(float x, float y, float w, float h, uint32_t color, float corner_radius, float thickness);
void lx_ui_circle(float x, float y, float radius, uint32_t color);           /* x, y is the centre */
void lx_ui_line(float x0, float y0, float x1, float y1, float thickness, uint32_t color);
void lx_ui_text(float x, float y, float size, uint32_t color, const char *fmt, ...);
float lx_ui_text_width(float size, const char *text);
void lx_ui_image(const char *texture_ref, float x, float y, float w, float h, uint32_t tint);
void lx_ui_bar(float x, float y, float w, float h, float value01, uint32_t fill, uint32_t background); /* health, loading */
bool lx_ui_button(const char *label, float x, float y, float w, float h);   /* true on the frame it's clicked or tapped */
LxVec2 lx_ui_pointer(void);                     /* mouse / first touch, in canvas units */
bool lx_ui_pointer_over(void);                  /* over a button: don't treat the click as gameplay */
/* project a world position (e.g. above an enemy's head) to canvas units with the scene's main camera */
bool lx_ui_world_to_canvas(LxScene *s, LxVec3 world, LxVec2 *out);
/* Overlays: shown for a while without being drawn every frame, and kept through scene changes.
   toast: a message near the bottom ("Checkpoint reached"); popup text: rises and fades from a world point
   (damage numbers, "+50"); objective: a line at the top left until changed ("" hides it); flash: the whole
   screen in a colour, fading out (hits, fades between scenes). */
void lx_ui_toast(const char *text, float seconds);
void lx_ui_popup_text(LxScene *s, LxVec3 world, const char *text, uint32_t color, float size, float seconds);
void lx_ui_set_objective(const char *text);
const char *lx_ui_objective(void);
void lx_ui_flash(LxVec4 color, float seconds);
void lx_ui_overlays_clear(void);
LxVec2 lx_ui_screen_to_canvas(LxVec2 window_pixels);   /* a touch or mouse position in canvas units */
/* the ray from the main camera through a canvas point (Mouse Pick, tapping objects) */
bool lx_ui_canvas_ray(LxScene *s, LxVec2 canvas, LxVec3 *origin, LxVec3 *dir);

/* ===================================================================
 *  Application runtime
 * =================================================================== */
typedef struct LxAppDesc {
    const char *title;
    int width, height;
    const char *project_dir;   /* folder containing project.lxproj (NULL = no project) */
    const char *start_scene;   /* overrides project startup scene */
    void (*on_init)(void);     /* register behaviours here */
    void (*on_start)(LxScene *scene);
    void (*on_update)(LxScene *scene, float dt);
    void (*on_shutdown)(void);
} LxAppDesc;

int lx_run(const LxAppDesc *desc);
LxScene *lx_active_scene(void);
bool lx_load_scene(const char *ref); /* switches scene at end of frame */
void lx_quit(void);
const LxProject *lx_active_project(void);

#ifdef __cplusplus
}
#endif
/* ===================================================================
 *  Game kit: building blocks for game logic. The State Graph actions are built on these, so a script can
 *  do anything a graph can.
 * =================================================================== */
/* looking, aiming, finding */
bool lx_pick_at(LxScene *s, LxVec2 canvas, float max_dist, LxRaycastHit *hit);   /* through the main camera: colliders, then meshes */
bool lx_mouse_pick(LxScene *s, float max_dist, LxRaycastHit *hit);              /* what's under the mouse pointer / first finger */
float lx_entity_angle_to(LxScene *s, LxEntity e, LxVec3 point, bool flat);     /* degrees to turn to face it; flat: + right, - left */
LxVec3 lx_entity_transform_point(LxScene *s, LxEntity e, LxVec3 local);        /* its own space -> the world */
LxVec3 lx_entity_inverse_transform_point(LxScene *s, LxEntity e, LxVec3 world);
LxVec3 lx_entity_transform_direction(LxScene *s, LxEntity e, LxVec3 local);
LxVec3 lx_entity_inverse_transform_direction(LxScene *s, LxEntity e, LxVec3 world);
/* turn to face a direction at `speed` (0 = at once); returns the degrees still to go */
float lx_entity_turn_towards(LxScene *s, LxEntity e, LxVec3 direction, LxVec3 up, bool keep_vertical, float speed, float dt);
void lx_entity_face_camera(LxScene *s, LxEntity e, bool upright);              /* billboards, name tags */
/* can `from` see `target`: in range, inside the view angle (degrees, 360 = all round), nothing in between */
bool lx_line_of_sight(LxScene *s, LxEntity from, LxEntity target, float range, float view_angle, float eye_height, float target_height);
LxEntity lx_find_closest_with_tag(LxScene *s, LxVec3 from, const char *tag, float max_dist, float *out_dist);
int lx_count_with_tag(LxScene *s, const char *tag);
LxEntity lx_random_with_tag(LxScene *s, const char *tag);

/* combat: "Damage" (or any message) goes to the top object of whatever is hit */
bool lx_shoot_ray(LxScene *s, LxVec3 from, LxVec3 dir, float range, float spread_deg, float damage, const char *message,
                  const char *impact_prefab, LxEntity shooter, LxRaycastHit *hit);
int lx_area_damage(LxScene *s, LxVec3 center, float radius, float damage, bool falloff, const char *message, const char *tag, LxEntity sender);
/* a projectile: put lx_projectile_update on the bullet; it flies along its forward (+Z), falls with gravity,
   hits the first collider not tagged ignore_tag, and removes itself. Returns 0 flying, 1 hit (hit filled), 2 timed out */
typedef struct LxProjectile { LxVec3 velocity; float age; bool started, done; } LxProjectile;
int lx_projectile_update(LxScene *s, LxEntity e, LxProjectile *p, float speed, float gravity, float lifetime, float damage,
                         const char *message, const char *ignore_tag, const char *impact_prefab, float dt, LxRaycastHit *hit);
LxEntity lx_fire_projectile(LxScene *s, const char *prefab, LxEntity from, LxVec3 offset, float spread_deg);

/* moving characters and objects (with a Character Controller: gravity and collisions; without: straight there) */
bool lx_walk_to(LxScene *s, LxEntity e, LxVec3 point, float speed, float stop_distance, float turn_speed, float *vy, float dt);   /* true when there */
typedef struct LxPatrol { int index, step; float wait, vy; bool done; } LxPatrol;
typedef enum LxPatrolMode { LX_PATROL_LOOP, LX_PATROL_PING_PONG, LX_PATROL_ONCE } LxPatrolMode;
#define LX_PATROL_REACHED 1
#define LX_PATROL_FINISHED 2
/* follows the children of `waypoints` in order; returns LX_PATROL_ flags for this frame */
int lx_patrol_update(LxScene *s, LxEntity e, LxEntity waypoints, LxPatrol *p, float speed, float wait_seconds, LxPatrolMode mode, float dt);
typedef struct LxWander { LxVec3 home, target; float wait, vy; bool started, moving; } LxWander;
bool lx_wander_update(LxScene *s, LxEntity e, LxWander *w, float radius, float speed, float min_wait, float max_wait, float dt);   /* true on arriving */
/* spawning: keeps up to max_alive copies alive, one every `interval` seconds, `total` in all (0 = forever).
   At `at` (or one of its children), within `radius`. Returns the new object this frame, or 0. */
typedef struct LxSpawner { LxEntity alive[64]; int alive_count, spawned; float timer; } LxSpawner;
LxEntity lx_spawner_update(LxScene *s, LxSpawner *sp, const char *prefab, LxEntity at, float radius, float interval, int max_alive, int total, float dt);

/* inventory: item names and counts, kept through scene changes */
int lx_inventory_add(const char *item, int count);       /* the new count */
bool lx_inventory_remove(const char *item, int count);   /* false (and nothing removed) when there aren't enough */
int lx_inventory_count(const char *item);
int lx_inventory_size(void);                              /* different items held */
const char *lx_inventory_item(int index, int *count);
void lx_inventory_clear(void);
bool lx_inventory_save(const char *slot);                 /* into the save data */
bool lx_inventory_load(const char *slot);

/* checkpoints and saving the global variables */
void lx_checkpoint_set(LxScene *s, LxEntity e);
bool lx_checkpoint_get(LxVec3 *position, float *yaw, char *scene, size_t scene_cap);
bool lx_checkpoint_respawn(LxScene *s, LxEntity e);       /* false when there's none for this scene */
int lx_globals_save(const char *slot);                    /* every global variable; returns how many */
int lx_globals_load(const char *slot);

/* time and the world */
void lx_date_time(int out[7]);                            /* year, month, day, hour, minute, second, weekday (0 = Sunday) */
void lx_format_time(char *out, size_t cap, float seconds, int style);   /* 0 "m:ss", 1 "h:mm:ss", 2 "m:ss.cc" */
void lx_day_night_apply(LxScene *s, LxEntity sun, float hour);           /* sun angle and colour, sky, ambient for 0..24 */

/* Day-night sky and weather (Lighting panel: Sky Mode = Day-night). The clock runs while playing when the
 * day length is above 0. State graphs receive SUNRISE, SUNSET, NOON, MIDNIGHT and LIGHTNING events. */
void lx_sky_set_time(LxScene *s, float hour);              /* jumps the clock (0..24) */
float lx_sky_time(const LxScene *s);
bool lx_sky_is_day(const LxScene *s);                      /* the sun is above the horizon */
LxVec3 lx_sky_sun_direction(const LxScene *s);             /* towards the sun */
LxVec3 lx_sky_moon_direction(const LxScene *s);
void lx_sky_set_weather(LxScene *s, LxWeather w, float blend_seconds);   /* applies a preset; < 0 = the scene's blend time */
LxWeather lx_sky_weather(const LxScene *s);
void lx_sky_weather_preset(LxWeather w, LxEnvironment *e); /* writes a preset's values into e */
const char *lx_weather_name(LxWeather w);
float lx_sky_wetness(const LxScene *s);                    /* 0..1: how wet the ground is now */
void lx_sky_strike_lightning(LxScene *s);                  /* a flash and thunder now, somewhere in view */
float lx_sky_storm_strength(const LxScene *s);             /* 0..1: Lightning, made stronger by heavy rain (thunder closer, louder, more often) */

/* music (one track at a time, crossfaded) and scene changes behind a fade */
void lx_music_play(LxScene *s, const char *clip, float volume, float fade_seconds);
void lx_music_stop(float fade_seconds);
const char *lx_music_current(void);
void lx_load_scene_faded(const char *ref, float seconds, LxVec4 color);

/* game UI helpers (call every frame while they should show) */
void lx_ui_bar_over(LxScene *s, LxVec3 world, float value01, float width, float height, uint32_t fill, uint32_t back);
void lx_ui_marker(LxScene *s, LxVec3 world, const char *label, uint32_t color, bool clamp_to_edge, bool show_distance);
void lx_ui_prompt(const char *text);                     /* "[E]  Open" near the bottom: the key for the player's device */
typedef struct LxDialogue { float t; int page; bool started, done; } LxDialogue;
/* a dialogue box at the bottom, typed out; pages separated by '|'. Interact / Jump / Enter / a click skips or turns
   the page. Returns true on the frame the last page is closed. */
bool lx_ui_dialogue(LxDialogue *d, const char *speaker, const char *text, float chars_per_second, float dt);
typedef struct LxChoice { int selected; bool started; float stick; } LxChoice;
/* a menu of up to 8 options (arrow keys / stick / mouse, confirm with Interact / Jump / Enter / a click): the picked index, or -1 */
int lx_ui_choice(LxChoice *c, const char *title, const char *const *options, int count);
/* an object the player can use: in range (and facing it), shows the prompt; true when Interact is pressed */
bool lx_interactable_update(LxScene *s, LxEntity e, LxEntity player, float distance, bool need_facing, const char *prompt);

#endif
