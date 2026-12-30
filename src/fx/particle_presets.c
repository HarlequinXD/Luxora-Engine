/* The 100 ready-made effects, simple ones first in every group. Each is only layers and settings: everything one does
 * can be opened up, changed and learned from in the Inspector. */
#include "../lx_internal.h"
#include <string.h>

typedef LxParticleLayer L;
#define C3(r, g, b) lx_v3((r), (g), (b))
#define FIRE C3(1, 0.33f, 0.055f)

/* ---- building blocks ---- */
static L *add(LxParticles *p, LxParticleLook look, const char *name) {
    if (p->count >= LX_PARTICLE_LAYERS) return &p->layers[LX_PARTICLE_LAYERS - 1];
    L *l = &p->layers[p->count++];
    lx_particle_layer_defaults(l, look);
    lx_strcpy(l->name, sizeof l->name, name);
    return l;
}
static void paint(L *l, LxVec3 a, LxVec3 b, LxVec3 c) { l->color = a; l->color_mid = b; l->color_end = c; }
static void one(L *l, LxVec3 c) { paint(l, c, c, c); }
static void where(L *l, LxParticleArea a, float x, float y, float z) { l->area = a; l->area_size = lx_v3(x, y, z); }
static void burst(L *l, float n, float spread_over) { l->burst = true; l->count = n; l->lasts = spread_over; }
static void air(L *l, float turb, float size, float speed) { l->turbulence = turb; l->turbulence_size = size; l->turbulence_speed = speed; }
static void sizes(L *l, float a, float b, float vary) { l->size = a; l->size_end = b; l->size_vary = vary; }
static void go(L *l, float speed, float spread, float gravity, float drag) { l->speed = speed; l->spread = spread; l->gravity = gravity; l->drag = drag; }
static void lives(L *l, float life, float vary) { l->life = life; l->life_vary = vary; }
static void fades(L *l, float in, float out) { l->fade_in = in; l->fade_out = out; }
static void lamp(LxParticles *p, LxVec3 c, float power, float range, float flicker, float height, bool shadows) {
    p->light_on = true;
    p->light_color = c;
    p->light_intensity = power * 0.32f;
    p->light_range = range;
    p->light_flicker = flicker;
    p->light_height = height * 1.35f + 0.04f;
    p->light_shadows = shadows;
}
static void flash(LxParticles *p, LxVec3 c, float power, float range, float secs) { lamp(p, c, power, range, 0, 0.5f, false); p->light_life = secs; }

/* r: how wide the fire is, h: how tall its flames stand, m */
static L *flames(LxParticles *p, const char *name, float r, float h, LxVec3 hot) {
    L *l = add(p, LX_LOOK_FLAME, name);
    lives(l, 0.45f + 0.35f * sqrtf(h), 0.45f);
    l->rate = 64;
    where(l, LX_AREA_DISC, r, 0, r);
    go(l, h / l->life * 1.35f, 7, -h / (l->life * l->life) * 0.8f, 0.3f);
    air(l, 0.32f * h, 0.5f * r + 0.16f * h, 1.4f);
    sizes(l, r * 0.42f + h * 0.13f, h * 0.10f, 0.45f);
    l->stretch = 0.10f;
    l->pull = 0.25f;
    one(l, hot);
    l->color_end = C3(hot.x, hot.y * 0.75f, hot.z * 0.6f);
    l->brightness = 0.85f;
    l->detail = 0.62f;
    fades(l, 0.14f, 0.5f);
    l->wind = 0.5f;
    return l;
}
static L *smoke(LxParticles *p, const char *name, float rate, float life, float rise, float s0, float s1, float opacity, float shade) {
    L *l = add(p, LX_LOOK_SMOKE, name);
    l->rate = rate;
    lives(l, life, 0.25f);
    go(l, rise, 10, 0, 0.12f);
    air(l, 0.28f * rise + 0.08f, s1 * 0.9f, 0.7f);
    sizes(l, s0, s1, 0.35f);
    l->opacity = opacity;
    l->spin = 0.04f;
    l->wind = 1;
    one(l, C3(shade, shade * 0.99f, shade * 0.98f));
    fades(l, 0.18f, 0.72f);
    l->detail = 0.6f;
    return l;
}
static L *embers(LxParticles *p, const char *name, float rate, float r, float rise) {
    L *l = add(p, LX_LOOK_SPARK, name);
    l->rate = rate;
    lives(l, 2.2f, 0.6f);
    where(l, LX_AREA_DISC, r, 0, r);
    go(l, rise, 22, -0.5f, 0.35f);
    air(l, 0.55f, 0.55f, 1.2f);
    sizes(l, 0.006f, 0.003f, 0.6f);
    l->stretch = 0.012f;
    paint(l, C3(1, 0.62f, 0.25f), C3(1, 0.36f, 0.08f), C3(0.8f, 0.10f, 0.02f));
    l->brightness = 9;
    l->twinkle = 0.45f;
    l->wind = 1;
    fades(l, 0.05f, 0.5f);
    return l;
}
static L *sparks(LxParticles *p, const char *name, float n, float speed, float spread, LxVec3 c) {
    L *l = add(p, LX_LOOK_SPARK, name);
    burst(l, n, 0.02f);
    lives(l, 0.9f, 0.6f);
    go(l, speed, spread, 9.8f, 0.5f);
    l->speed_vary = 0.75f;
    sizes(l, 0.012f, 0.004f, 0.5f);
    l->stretch = 0.028f;
    paint(l, C3(1, 0.92f, 0.75f), c, lx_scale3(c, 0.6f));
    l->brightness = 14;
    l->floor = LX_FLOOR_BOUNCE;
    fades(l, 0, 0.4f);
    return l;
}
static L *glow(LxParticles *p, const char *name, float size, LxVec3 c, float bright) {
    L *l = add(p, LX_LOOK_GLOW, name);
    sizes(l, size, size, 0.3f);
    one(l, c);
    l->brightness = bright;
    return l;
}
static L *flare(LxParticles *p, const char *name, float size, LxVec3 c, float bright, float secs) {   /* one flash */
    L *l = glow(p, name, size, c, bright);
    burst(l, 1, 0);
    lives(l, secs, 0);
    l->speed = 0;
    l->size_end = size * 1.35f;
    l->size_vary = 0;
    fades(l, 0, 1);
    return l;
}
static L *drops(LxParticles *p, const char *name, float speed, float spread, float size, LxVec3 c, float murk) {
    L *l = add(p, LX_LOOK_LIQUID, name);
    lives(l, 1.6f, 0.2f);
    go(l, speed, spread, 9.8f, 0.05f);
    sizes(l, size * 1.5f, size * 1.2f, 0.85f);
    l->stretch = 0.022f;
    one(l, c);
    l->opacity = murk;
    l->floor = LX_FLOOR_SPLAT;
    l->detail = 0.4f;
    fades(l, 0, 0.3f);
    return l;
}
#define WATER C3(0.72f, 0.88f, 0.95f)
#define BLOOD C3(0.30f, 0.004f, 0.006f)
#define SLIME C3(0.20f, 0.62f, 0.05f)
static L *mist(LxParticles *p, const char *name, float n, float speed, float s0, float s1, float opacity, LxVec3 c) {   /* fine spray hanging in the air */
    L *l = add(p, LX_LOOK_SMOKE, name);
    l->rate = n;
    lives(l, 0.9f, 0.4f);
    go(l, speed, 30, 2.5f, 1.2f);
    sizes(l, s0, s1, 0.4f);
    l->opacity = opacity;
    one(l, c);
    l->detail = 0.55f;
    air(l, 0.25f, 0.6f, 1);
    fades(l, 0.1f, 0.7f);
    l->wind = 0.6f;
    return l;
}
static L *chunks(LxParticles *p, const char *name, float n, float speed, float spread, float size, LxVec3 c) {
    L *l = add(p, LX_LOOK_DEBRIS, name);
    burst(l, n, 0.03f);
    lives(l, 2.6f, 0.4f);
    go(l, speed, spread, 9.8f, 0.05f);
    l->speed_vary = 0.7f;
    sizes(l, size, size, 0.8f);
    l->spin = 1.6f;
    one(l, c);
    l->floor = LX_FLOOR_BOUNCE;
    l->bounce = 0.32f;
    fades(l, 0, 0.12f);
    return l;
}
static L *ring_haze(LxParticles *p, float radius, float secs) {
    L *l = add(p, LX_LOOK_HAZE, "Shock Wave");
    burst(l, 1, 0);
    lives(l, secs, 0);
    l->speed = 0;
    l->shape = LX_PSHAPE_RING;
    sizes(l, radius * 0.1f, radius, 0);
    l->opacity = 1;
    fades(l, 0, 0.8f);
    return l;
}
static L *fireball(LxParticles *p, const char *name, float r, float n, LxVec3 hot) {   /* a burst of flame that swells and dies */
    L *l = add(p, LX_LOOK_FLAME, name);
    burst(l, n, 0.05f);
    lives(l, 0.55f + r * 0.12f, 0.4f);
    where(l, LX_AREA_SPHERE, r * 0.25f, r * 0.2f, r * 0.25f);
    go(l, r * 3.4f, 85, -1.5f, 4.2f);
    l->outward = 0.75f;
    air(l, r * 0.6f, r * 0.55f, 1.2f);
    sizes(l, r * 0.40f, r * 0.62f, 0.5f);
    one(l, hot);
    l->color_end = C3(hot.x * 0.8f, hot.y * 0.55f, hot.z * 0.4f);
    l->brightness = 8.0f / lx_maxf(n, 10);
    l->detail = 0.85f;
    fades(l, 0.02f, 0.85f);
    return l;
}
static L *blast_smoke(LxParticles *p, const char *name, float r, float n, float life, float fire_inside, float shade) {
    L *l = add(p, LX_LOOK_SMOKE, name);
    burst(l, n, 0.10f);
    lives(l, life, 0.35f);
    where(l, LX_AREA_SPHERE, r * 0.3f, r * 0.2f, r * 0.3f);
    go(l, r * 2.6f, 85, -0.55f, 3.0f);
    l->outward = 0.7f;
    air(l, r * 0.32f, r * 0.8f, 0.5f);
    sizes(l, r * 0.30f, r * 0.85f, 0.45f);
    l->opacity = 0.8f;
    one(l, C3(shade, shade * 0.95f, shade * 0.9f));
    l->inner_glow = fire_inside;
    l->detail = 0.8f;
    l->spin = 0.05f;
    l->wind = 0.7f;
    fades(l, 0.08f, 0.75f);
    return l;
}
static L *shape(LxParticles *p, const char *name, LxParticleShape k, float size, LxVec3 c, float bright) {
    L *l = add(p, LX_LOOK_SHAPE, name);
    l->shape = k;
    sizes(l, size, size, 0.3f);
    one(l, c);
    l->brightness = bright;
    return l;
}
static L *still(L *l, float secs) { l->rate = 1.0f / secs; lives(l, secs * 1.35f, 0); l->speed = 0; l->size_vary = 0; fades(l, 0.26f, 0.26f); return l; }   /* one after the other, melting over */
static L *bolts(LxParticles *p, const char *name, float rate, float len, float width, LxVec3 c, float bright) {
    L *l = add(p, LX_LOOK_BOLT, name);
    l->rate = rate;
    lives(l, 0.16f, 0.4f);
    l->speed = 0;
    l->spread = 180;
    l->stretch = len;
    sizes(l, width, width, 0.4f);
    one(l, c);
    l->brightness = bright;
    l->detail = 0.7f;
    fades(l, 0, 0.6f);
    return l;
}
static L *twirl(LxParticles *p, const char *name, LxParticlePath path, int arms, float r, float turns, LxVec3 c, float bright) {   /* lights drawn by a travelling source */
    L *l = glow(p, name, 0.035f, c, bright);
    l->rate = 90.0f * (float)arms;
    lives(l, 0.7f, 0.1f);
    l->speed = 0;
    l->path = path;
    l->path_arms = arms;
    l->path_radius = r;
    l->path_speed = turns;
    l->size_end = 0.006f;
    l->size_vary = 0.1f;
    fades(l, 0, 0.9f);
    return l;
}

/* ======================================================================
 *  basics: one layer each
 * ====================================================================== */
static void glowing_dot(LxParticles *p) { still(glow(p, "Glow", 0.25f, C3(1, 0.75f, 0.35f), 3), 1); }
static void puff(LxParticles *p) { L *l = smoke(p, "Puff", 1, 1.6f, 0.4f, 0.1f, 0.55f, 0.6f, 0.8f); burst(l, 9, 0.05f); l->spread = 90; l->drag = 2; l->speed = 0.9f; l->every = 2; }
static void sparkle(LxParticles *p) { L *l = shape(p, "Sparkles", LX_PSHAPE_STAR, 0.11f, C3(1, 0.93f, 0.75f), 5); l->rate = 14; where(l, LX_AREA_SPHERE, 0.4f, 0.4f, 0.4f); l->speed = 0; lives(l, 0.7f, 0.4f); fades(l, 0.3f, 0.6f); l->size_vary = 0.7f; }
static void dust_motes(LxParticles *p) { L *l = glow(p, "Motes", 0.007f, C3(1, 0.93f, 0.8f), 1.3f); l->rate = 26; lives(l, 7, 0.3f); where(l, LX_AREA_BOX, 1.6f, 1, 1.6f); go(l, 0.05f, 180, 0, 0); air(l, 0.10f, 0.8f, 0.3f); l->twinkle = 0.3f; fades(l, 0.25f, 0.3f); l->size_vary = 0.7f; }
static void bubbles(LxParticles *p) { L *l = shape(p, "Bubbles", LX_PSHAPE_BUBBLE, 0.09f, C3(1, 1, 1), 1); l->rate = 9; lives(l, 4, 0.4f); where(l, LX_AREA_DISC, 0.25f, 0, 0.25f); go(l, 0.55f, 25, -0.03f, 0.2f); air(l, 0.22f, 0.7f, 0.5f); l->size_vary = 0.75f; fades(l, 0.05f, 0.04f); l->wind = 1; }
static void hearts(LxParticles *p) { L *l = shape(p, "Hearts", LX_PSHAPE_HEART, 0.10f, C3(1, 0.12f, 0.25f), 1.6f); l->rate = 6; lives(l, 1.8f, 0.2f); where(l, LX_AREA_DISC, 0.3f, 0, 0.3f); go(l, 0.7f, 12, 0, 0.3f); air(l, 0.15f, 0.6f, 0.5f); l->size = 0.05f; l->size_end = 0.12f; fades(l, 0.1f, 0.4f); }
static void rings(LxParticles *p) { L *l = shape(p, "Rings", LX_PSHAPE_RING, 0.1f, C3(0.45f, 0.8f, 1), 2.5f); l->rate = 1.6f; lives(l, 1.4f, 0); l->speed = 0; l->facing = LX_FACE_FLAT; sizes(l, 0.05f, 1.1f, 0); fades(l, 0.05f, 0.8f); l->offset = lx_v3(0, 0.03f, 0); }
static void plus_signs(LxParticles *p) { L *l = shape(p, "Plus Signs", LX_PSHAPE_PLUS, 0.06f, C3(0.35f, 1, 0.45f), 2); l->rate = 9; lives(l, 1.3f, 0.3f); where(l, LX_AREA_DISC, 0.45f, 0, 0.45f); go(l, 0.8f, 0, 0, 0.2f); fades(l, 0.15f, 0.5f); }
static void pixels(LxParticles *p) { L *l = shape(p, "Squares", LX_PSHAPE_SQUARE, 0.045f, C3(0.3f, 0.9f, 1), 2); l->rate = 34; lives(l, 1.2f, 0.4f); where(l, LX_AREA_BOX, 0.35f, 0.02f, 0.35f); go(l, 1, 0, 0, 0); l->size_end = 0; l->size_vary = 0.6f; fades(l, 0.05f, 0.2f); }
static void drip(LxParticles *p) { L *l = drops(p, "Drip", 0, 0, 0.035f, WATER, 0.05f); l->rate = 1.6f; lives(l, 1.4f, 0); l->size_vary = 0.15f; l->stretch = 0.012f; l->offset = lx_v3(0, 1.5f, 0); }

/* ======================================================================
 *  fire
 * ====================================================================== */
static void candle(LxParticles *p) {
    L *l = flames(p, "Flame", 0.010f, 0.11f, C3(1, 0.5f, 0.12f));
    l->rate = 46; lives(l, 0.42f, 0.15f); go(l, 0.20f, 0, -0.18f, 0); sizes(l, 0.022f, 0.007f, 0.1f); air(l, 0.02f, 0.14f, 0.5f); l->detail = 0.12f; l->brightness = 1.0f;
    L *g = still(glow(p, "Glow", 0.16f, C3(1, 0.5f, 0.15f), 0.35f), 0.5f); g->offset = lx_v3(0, 0.05f, 0);
    lamp(p, C3(1, 0.6f, 0.28f), 1.1f, 4, 0.25f, 0.09f, true);
}
static void match(LxParticles *p) {
    L *s = sparks(p, "Strike", 26, 1.1f, 70, C3(1, 0.6f, 0.2f)); s->size = 0.004f; lives(s, 0.3f, 0.5f); s->floor = LX_FLOOR_NONE;
    L *l = flames(p, "Flame", 0.012f, 0.13f, C3(1, 0.48f, 0.11f)); l->rate = 46; lives(l, 0.4f, 0.2f); l->detail = 0.2f; l->lasts = 5; sizes(l, 0.026f, 0.008f, 0.2f);
    L *m = smoke(p, "Wisp", 14, 1.6f, 0.35f, 0.012f, 0.09f, 0.35f, 0.7f); m->delay = 5; m->lasts = 1.2f;
    lamp(p, C3(1, 0.6f, 0.28f), 1.3f, 4, 0.35f, 0.08f, false);
}
static void embers_only(LxParticles *p) { embers(p, "Embers", 26, 0.6f, 0.9f); L *g = embers(p, "Bright Ones", 7, 0.5f, 1.2f); g->size = 0.012f; g->brightness = 12; }
static void torch(LxParticles *p) {
    flames(p, "Flames", 0.05f, 0.42f, FIRE);
    L *s = smoke(p, "Smoke", 7, 2.2f, 0.7f, 0.05f, 0.30f, 0.14f, 0.16f); s->offset = lx_v3(0, 0.35f, 0);
    embers(p, "Embers", 7, 0.04f, 0.8f);
    lamp(p, C3(1, 0.5f, 0.18f), 5, 9, 0.55f, 0.25f, true);
}
static void campfire(LxParticles *p) {
    L *s = smoke(p, "Smoke", 8, 4.2f, 0.95f, 0.13f, 0.85f, 0.13f, 0.12f); s->offset = lx_v3(0, 0.85f, 0);
    L *h = add(p, LX_LOOK_HAZE, "Heat"); h->rate = 7; lives(h, 1.1f, 0.2f); h->speed = 0.9f; h->offset = lx_v3(0, 0.7f, 0); sizes(h, 0.28f, 0.5f, 0.2f); h->opacity = 0.55f; fades(h, 0.3f, 0.6f);
    flames(p, "Flames", 0.20f, 1.05f, FIRE);
    L *c = flames(p, "Hot Heart", 0.13f, 0.42f, C3(1, 0.52f, 0.16f)); c->brightness = 1.0f; c->detail = 0.4f;
    embers(p, "Embers", 15, 0.16f, 1.1f);
    lamp(p, C3(1, 0.47f, 0.16f), 11, 14, 0.5f, 0.45f, true);
}
static void bonfire(LxParticles *p) {
    L *s = smoke(p, "Smoke", 11, 6, 1.7f, 0.5f, 2.3f, 0.32f, 0.13f); s->offset = lx_v3(0, 2, 0);
    L *h = add(p, LX_LOOK_HAZE, "Heat"); h->rate = 7; lives(h, 1.3f, 0.2f); h->speed = 1.6f; h->offset = lx_v3(0, 1.8f, 0); sizes(h, 0.7f, 1.2f, 0.2f); h->opacity = 0.6f; fades(h, 0.3f, 0.6f);
    flames(p, "Flames", 0.55f, 2.5f, FIRE)->rate = 66;
    L *c = flames(p, "Hot Heart", 0.4f, 1.1f, C3(1, 0.52f, 0.16f)); c->detail = 0.45f;
    L *t = flames(p, "Loose Tongues", 0.45f, 3.4f, C3(1, 0.36f, 0.07f)); t->rate = 14; t->detail = 0.8f;
    embers(p, "Embers", 45, 0.5f, 2.4f);
    lamp(p, C3(1, 0.45f, 0.15f), 45, 26, 0.45f, 1.3f, true);
}
static void house_fire(LxParticles *p) {
    L *s = smoke(p, "Black Smoke", 15, 8, 2.4f, 0.9f, 3.6f, 0.62f, 0.045f); s->offset = lx_v3(0, 2.4f, 0); where(s, LX_AREA_BOX, 1.5f, 0.2f, 0.6f); 
    L *f = flames(p, "Wall Of Flame", 1.0f, 3.0f, FIRE); where(f, LX_AREA_BOX, 1.7f, 0.1f, 0.5f); f->rate = 95; f->pull = 0.9f; sizes(f, 0.62f, 0.28f, 0.4f);
    L *t = flames(p, "Loose Tongues", 1.0f, 4.3f, C3(1, 0.34f, 0.06f)); where(t, LX_AREA_BOX, 1.5f, 0.3f, 0.5f); t->rate = 24; t->pull = 0.9f; sizes(t, 0.5f, 0.2f, 0.4f); t->detail = 0.8f;
    L *c = flames(p, "Hot Base", 1.0f, 1.1f, C3(1, 0.52f, 0.16f)); where(c, LX_AREA_BOX, 1.5f, 0.05f, 0.45f); c->rate = 60; c->pull = 1; sizes(c, 0.42f, 0.2f, 0.3f);
    L *e = embers(p, "Embers", 90, 1.4f, 3); e->size = 0.009f;
    L *d = embers(p, "Burning Scraps", 8, 1.3f, 2.2f); d->look = LX_LOOK_FLAME; sizes(d, 0.05f, 0.02f, 0.6f); one(d, FIRE); d->brightness = 1.3f; d->twinkle = 0; d->detail = 0.3f; d->stretch = 0;
    lamp(p, C3(1, 0.42f, 0.13f), 80, 34, 0.5f, 1.8f, true);
}
static void brazier(LxParticles *p) {
    L *k = glow(p, "Coals", 0.05f, C3(1, 0.22f, 0.04f), 2.2f); k->rate = 24; lives(k, 2.4f, 0.4f); k->speed = 0; where(k, LX_AREA_DISC, 0.27f, 0, 0.27f); k->twinkle = 0.5f; fades(k, 0.4f, 0.5f);
    L *f = flames(p, "Flames", 0.24f, 0.62f, FIRE); f->detail = 0.72f;
    embers(p, "Embers", 16, 0.22f, 0.9f);
    lamp(p, C3(1, 0.42f, 0.13f), 8, 11, 0.45f, 0.3f, true);
}
static void gas_flame(LxParticles *p) {
    L *f = flames(p, "Blue Flame", 0.09f, 0.20f, C3(0.12f, 0.36f, 1)); where(f, LX_AREA_RING, 0.09f, 0, 0.09f); f->rate = 90; f->detail = 0.2f; f->pull = 0.75f; sizes(f, 0.032f, 0.012f, 0.15f); f->turbulence = 0.03f;
    L *t = flames(p, "Tips", 0.09f, 0.26f, C3(0.55f, 0.35f, 1)); where(t, LX_AREA_RING, 0.09f, 0, 0.09f); t->rate = 26; t->detail = 0.35f; t->pull = 0.7f; sizes(t, 0.022f, 0.008f, 0.2f); t->brightness = 0.7f; t->turbulence = 0.04f;
    lamp(p, C3(0.3f, 0.5f, 1), 1.4f, 4, 0.15f, 0.1f, false);
}
static void cursed_flame(LxParticles *p) {
    flames(p, "Green Flames", 0.17f, 1.1f, C3(0.10f, 0.80f, 0.13f));
    L *c = flames(p, "Pale Heart", 0.1f, 0.4f, C3(0.22f, 0.85f, 0.30f)); c->detail = 0.4f; c->brightness = 0.6f;
    L *e = embers(p, "Green Embers", 18, 0.16f, 0.9f); one(e, C3(0.3f, 1, 0.35f)); e->color_end = C3(0.05f, 0.5f, 0.1f);
    L *s = smoke(p, "Fumes", 6, 3.5f, 0.6f, 0.12f, 0.7f, 0.22f, 0.12f); one(s, C3(0.10f, 0.20f, 0.09f)); s->offset = lx_v3(0, 0.6f, 0);
    lamp(p, C3(0.25f, 1, 0.35f), 7, 11, 0.5f, 0.45f, true);
}
static void fire_ring(LxParticles *p) {
    L *f = flames(p, "Ring Of Flames", 0.2f, 0.7f, FIRE); where(f, LX_AREA_RING, 1.5f, 0, 1.5f); f->rate = 520; f->pull = 1; sizes(f, 0.26f, 0.09f, 0.35f); f->detail = 0.5f;
    L *e = embers(p, "Embers", 45, 1.5f, 1); where(e, LX_AREA_RING, 1.5f, 0, 1.5f);
    lamp(p, C3(1, 0.45f, 0.15f), 22, 16, 0.4f, 0.6f, false);
}
static void flamethrower(LxParticles *p) {
    L *s = smoke(p, "Smoke", 14, 2.2f, 5, 0.3f, 1.3f, 0.26f, 0.08f); s->direction = lx_v3(0, 0.1f, 1); s->drag = 1.3f; s->gravity = -0.8f; s->delay = 0.35f;
    L *f = add(p, LX_LOOK_FLAME, "Jet"); f->rate = 135; lives(f, 0.85f, 0.35f); f->direction = lx_v3(0, 0.04f, 1); go(f, 17, 5, -1.6f, 1.6f); sizes(f, 0.07f, 0.9f, 0.35f); f->stretch = 0.03f; air(f, 0.9f, 0.7f, 2); one(f, FIRE); f->color_end = C3(1, 0.3f, 0.05f); f->detail = 0.65f; fades(f, 0.02f, 0.6f); f->brightness = 0.8f;
    L *c = add(p, LX_LOOK_FLAME, "Nozzle"); c->rate = 60; lives(c, 0.18f, 0.2f); c->direction = lx_v3(0, 0, 1); go(c, 9, 2, 0, 0); sizes(c, 0.035f, 0.13f, 0.2f); one(c, C3(0.75f, 0.6f, 1)); c->detail = 0.2f;
    L *e = embers(p, "Drips Of Fire", 30, 0.02f, 9); e->direction = lx_v3(0, 0.05f, 1); e->gravity = 7; e->drag = 0.7f; e->floor = LX_FLOOR_BOUNCE; e->size = 0.01f;
    lamp(p, C3(1, 0.47f, 0.16f), 26, 16, 0.5f, 0, false);
}
static void engulfed(LxParticles *p) {
    L *s = smoke(p, "Smoke", 10, 3.2f, 1.5f, 0.25f, 1.1f, 0.34f, 0.08f); s->offset = lx_v3(0, 1.8f, 0);
    L *f = flames(p, "Flames", 0.28f, 1.1f, FIRE); where(f, LX_AREA_SPHERE, 0.30f, 0.85f, 0.30f); f->offset = lx_v3(0, 0.9f, 0); f->rate = 105; f->pull = 0.7f; sizes(f, 0.24f, 0.08f, 0.4f);
    embers(p, "Embers", 30, 0.3f, 1.5f)->offset = lx_v3(0, 1, 0);
    lamp(p, C3(1, 0.45f, 0.15f), 18, 14, 0.5f, 1.1f, false);
}
static void lava(LxParticles *p) {
    L *g = glow(p, "Simmer", 0.8f, C3(1, 0.16f, 0.02f), 0.45f); g->rate = 60; lives(g, 1.8f, 0.4f); g->speed = 0; where(g, LX_AREA_DISC, 1.0f, 0, 1.0f); g->facing = LX_FACE_FLAT; g->offset = lx_v3(0, 0.04f, 0); fades(g, 0.4f, 0.5f);
    L *l = sparks(p, "Spatter", 7, 3.2f, 24, C3(1, 0.32f, 0.05f)); l->every = 0.55f; l->lasts = 0.4f; sizes(l, 0.045f, 0.025f, 0.6f); where(l, LX_AREA_DISC, 0.8f, 0, 0.8f); l->stretch = 0.012f; l->brightness = 7; l->bounce = 0;
    L *f = flames(p, "Licks", 0.8f, 0.35f, C3(1, 0.32f, 0.05f)); f->rate = 34; sizes(f, 0.14f, 0.05f, 0.5f); f->pull = 1; f->detail = 0.8f;
    L *s = smoke(p, "Fumes", 5, 4, 0.6f, 0.3f, 1.2f, 0.09f, 0.05f); where(s, LX_AREA_DISC, 0.8f, 0, 0.8f);
    embers(p, "Embers", 20, 0.9f, 0.9f);
    lamp(p, C3(1, 0.3f, 0.07f), 15, 13, 0.3f, 0.3f, false);
}

/* ======================================================================
 *  smoke and air
 * ====================================================================== */
static void incense(LxParticles *p) { L *l = smoke(p, "Thread Of Smoke", 60, 3.4f, 0.32f, 0.007f, 0.10f, 0.30f, 0.75f); l->spread = 0; air(l, 0.13f, 0.32f, 0.5f); l->speed_vary = 0; l->detail = 0.25f; l->drag = 0; }
static void food_steam(LxParticles *p) { L *l = smoke(p, "Steam", 9, 1.7f, 0.30f, 0.03f, 0.20f, 0.17f, 0.95f); where(l, LX_AREA_DISC, 0.08f, 0, 0.08f); }
static void chimney(LxParticles *p) { L *l = smoke(p, "Smoke", 11, 7, 1.1f, 0.18f, 1.6f, 0.5f, 0.5f); l->spread = 6; }
static void heat_haze(LxParticles *p) { L *h = add(p, LX_LOOK_HAZE, "Hot Air"); h->rate = 9; lives(h, 1.6f, 0.3f); h->speed = 0.7f; where(h, LX_AREA_BOX, 0.8f, 0.05f, 0.3f); sizes(h, 0.4f, 0.7f, 0.2f); h->opacity = 0.9f; fades(h, 0.35f, 0.5f); }
static void ground_fog(LxParticles *p) { L *l = smoke(p, "Fog", 9, 9, 0.12f, 1.3f, 2.0f, 0.20f, 0.72f); where(l, LX_AREA_BOX, 4, 0.12f, 4); l->spread = 90; l->offset = lx_v3(0, 0.25f, 0); air(l, 0.16f, 2.5f, 0.2f); l->detail = 0.5f; fades(l, 0.35f, 0.45f); }
static void footstep(LxParticles *p) { L *l = smoke(p, "Dust", 1, 0.8f, 0.7f, 0.04f, 0.22f, 0.34f, 0.5f); burst(l, 8, 0.03f); one(l, C3(0.5f, 0.42f, 0.32f)); l->spread = 80; l->drag = 3; }
static void dust_cloud(LxParticles *p) {
    L *l = smoke(p, "Dust", 1, 3, 2.4f, 0.3f, 1.4f, 0.5f, 0.5f); burst(l, 24, 0.12f); one(l, C3(0.52f, 0.43f, 0.32f)); l->spread = 88; l->drag = 2.4f; where(l, LX_AREA_DISC, 0.5f, 0, 0.5f); l->outward = 0.4f;
    chunks(p, "Grit", 26, 2.6f, 60, 0.018f, C3(0.4f, 0.33f, 0.25f));
}
static void steam_vent(LxParticles *p) {
    L *l = smoke(p, "Jet", 46, 1.7f, 4.6f, 0.05f, 0.85f, 0.32f, 0.95f); l->spread = 6; l->drag = 1.5f; l->gravity = -0.4f; fades(l, 0.03f, 0.8f);
    L *h = add(p, LX_LOOK_HAZE, "Hot Air"); h->rate = 9; lives(h, 0.7f, 0.2f); h->speed = 2.2f; sizes(h, 0.12f, 0.5f, 0.2f); h->opacity = 0.7f;
}
static void black_smoke(LxParticles *p) { L *l = smoke(p, "Smoke", 15, 7, 1.9f, 0.4f, 2.4f, 0.72f, 0.03f); l->detail = 0.55f; L *w = smoke(p, "Thin Edges", 5, 8, 1.7f, 0.6f, 3.2f, 0.16f, 0.12f); w->detail = 0.8f; }
static void smoke_bomb(LxParticles *p) {
    L *l = smoke(p, "Cloud", 34, 5, 2.6f, 0.25f, 1.5f, 0.75f, 0.72f); l->lasts = 4; l->spread = 80; l->drag = 2.2f;
    L *s = sparks(p, "Fizz", 1, 2.2f, 60, C3(1, 0.7f, 0.3f)); s->burst = false; s->lasts = 0; s->rate = 70; s->lasts = 1; s->size = 0.006f; lives(s, 0.35f, 0.5f);
}
static void toxic_gas(LxParticles *p) {
    L *l = smoke(p, "Gas", 17, 5, 0.45f, 0.35f, 1.5f, 0.36f, 0.5f); one(l, C3(0.36f, 0.50f, 0.06f)); l->spread = 75; where(l, LX_AREA_DISC, 0.7f, 0, 0.7f); air(l, 0.4f, 1.2f, 0.5f);
    L *b = shape(p, "Bubbles", LX_PSHAPE_BUBBLE, 0.035f, C3(0.6f, 1, 0.2f), 1); b->rate = 9; lives(b, 1.5f, 0.5f); where(b, LX_AREA_DISC, 0.7f, 0, 0.7f); b->speed = 0.4f; b->size_vary = 0.7f;
}
static void sandstorm(LxParticles *p) {
    L *l = smoke(p, "Sand Clouds", 22, 3.4f, 6, 1.0f, 2.4f, 0.24f, 0.5f); one(l, C3(0.66f, 0.47f, 0.27f)); l->direction = lx_v3(1, 0.03f, 0); l->spread = 6; l->drag = 0; where(l, LX_AREA_BOX, 1, 1.6f, 5); l->offset = lx_v3(-10, 1.6f, 0); fades(l, 0.25f, 0.3f); air(l, 0.8f, 2.4f, 1);
    L *g = shape(p, "Grains", LX_PSHAPE_SQUARE, 0.010f, C3(0.75f, 0.55f, 0.33f), 1); g->rate = 420; lives(g, 2, 0.2f); g->direction = lx_v3(1, 0, 0); go(g, 10, 4, 0.6f, 0); where(g, LX_AREA_BOX, 1, 1.4f, 4); g->offset = lx_v3(-9, 1.5f, 0); air(g, 1.2f, 1.6f, 1); g->facing = LX_FACE_TUMBLE;
}

/* ======================================================================
 *  explosions and hits
 * ====================================================================== */
static void muzzle_flash(LxParticles *p) {
    L *f = add(p, LX_LOOK_FLAME, "Flash"); burst(f, 9, 0); lives(f, 0.07f, 0.4f); f->direction = lx_v3(0, 0, 1); go(f, 5, 12, 0, 6); sizes(f, 0.05f, 0.12f, 0.4f); one(f, C3(1, 0.62f, 0.25f)); f->brightness = 1.6f; f->detail = 0.4f; fades(f, 0, 0.6f);
    flare(p, "Glare", 0.24f, C3(1, 0.7f, 0.35f), 3.5f, 0.06f);
    L *s = smoke(p, "Smoke", 1, 0.7f, 1.6f, 0.03f, 0.22f, 0.28f, 0.6f); burst(s, 6, 0.03f); s->direction = lx_v3(0, 0.15f, 1); s->drag = 3;
    L *k = sparks(p, "Sparks", 9, 7, 16, C3(1, 0.6f, 0.2f)); k->direction = lx_v3(0, 0, 1); lives(k, 0.16f, 0.5f); k->size = 0.005f;
    flash(p, C3(1, 0.65f, 0.3f), 9, 8, 0.08f);
}
static void bullet_impact(LxParticles *p) {
    L *k = sparks(p, "Sparks", 20, 6, 48, C3(1, 0.6f, 0.2f)); k->size = 0.006f; lives(k, 0.4f, 0.6f);
    L *s = smoke(p, "Dust", 1, 1.1f, 1.5f, 0.03f, 0.26f, 0.46f, 0.6f); burst(s, 9, 0.03f); s->spread = 30; s->drag = 3;
    chunks(p, "Chips", 12, 3.4f, 45, 0.014f, C3(0.5f, 0.48f, 0.45f));
}
static void shock_wave(LxParticles *p) {
    ring_haze(p, 4, 0.5f);
    L *r = shape(p, "Ring", LX_PSHAPE_RING, 0.3f, C3(0.8f, 0.9f, 1), 1.6f); burst(r, 1, 0); lives(r, 0.5f, 0); r->speed = 0; r->facing = LX_FACE_FLAT; sizes(r, 0.3f, 4, 0); fades(r, 0, 0.95f); r->offset = lx_v3(0, 0.05f, 0);
    L *d = smoke(p, "Dust Ring", 1, 1.4f, 7, 0.2f, 0.7f, 0.3f, 0.5f); burst(d, 44, 0.02f); where(d, LX_AREA_RING, 0.4f, 0, 0.4f); d->outward = 1; d->drag = 2.8f; one(d, C3(0.52f, 0.45f, 0.36f));
}
static void debris_burst(LxParticles *p) {
    chunks(p, "Big Pieces", 14, 5, 55, 0.13f, C3(0.42f, 0.38f, 0.34f));
    chunks(p, "Chips", 60, 6.5f, 65, 0.035f, C3(0.5f, 0.46f, 0.42f));
    L *s = smoke(p, "Dust", 1, 2.2f, 1.8f, 0.25f, 1.0f, 0.42f, 0.55f); burst(s, 16, 0.08f); s->spread = 85; s->drag = 2.2f;
}
static void small_explosion(LxParticles *p) {
    fireball(p, "Fire", 0.6f, 24, FIRE);
    blast_smoke(p, "Smoke", 0.55f, 16, 1.7f, 2.0f, 0.10f);
    sparks(p, "Sparks", 36, 7, 85, C3(1, 0.5f, 0.14f));
    flare(p, "Flash", 1.2f, C3(1, 0.7f, 0.35f), 5, 0.12f);
    flash(p, C3(1, 0.55f, 0.22f), 40, 14, 0.45f);
}
static void grenade(LxParticles *p) {
    ring_haze(p, 4.5f, 0.35f);
    fireball(p, "Fire", 1.1f, 32, FIRE);
    blast_smoke(p, "Smoke", 1.1f, 28, 3.2f, 2.2f, 0.09f);
    sparks(p, "Sparks", 90, 14, 85, C3(1, 0.52f, 0.15f));
    chunks(p, "Dirt", 46, 8, 60, 0.04f, C3(0.16f, 0.12f, 0.09f));
    flare(p, "Flash", 2.4f, C3(1, 0.75f, 0.45f), 8, 0.12f);
    flash(p, C3(1, 0.6f, 0.28f), 140, 24, 0.5f);
}
static void big_explosion(LxParticles *p) {
    ring_haze(p, 11, 0.6f);
    L *g = blast_smoke(p, "Ground Dust", 1.6f, 40, 3.8f, 0, 0.36f); go(g, 13, 4, 0, 2.4f); g->outward = 1; where(g, LX_AREA_RING, 0.8f, 0, 0.8f); one(g, C3(0.42f, 0.36f, 0.29f)); sizes(g, 0.5f, 1.6f, 0.4f); g->opacity = 0.45f;
    fireball(p, "Fire", 2.5f, 42, FIRE);
    blast_smoke(p, "Fire Cloud", 2.6f, 56, 5, 2.8f, 0.075f);
    L *t = chunks(p, "Burning Pieces", 13, 13, 60, 0.06f, C3(0.12f, 0.10f, 0.09f)); lives(t, 1.7f, 0.2f);
    L *s = smoke(p, "Their Trails", 460, 1.5f, 0.1f, 0.10f, 0.42f, 0.5f, 0.10f); s->from = LX_FROM_TRAIL; s->from_layer = 4; s->lasts = 1.4f; s->inner_glow = 2.2f; s->wind = 0.4f;
    sparks(p, "Sparks", 170, 21, 80, C3(1, 0.5f, 0.14f))->size = 0.02f;
    flare(p, "Flash", 5.5f, C3(1, 0.78f, 0.5f), 10, 0.15f);
    flash(p, C3(1, 0.6f, 0.28f), 520, 50, 0.9f);
}
static void fuel_explosion(LxParticles *p) {
    L *f = fireball(p, "Rolling Fire", 2.2f, 60, FIRE); lives(f, 1.7f, 0.35f); f->gravity = -4.5f; f->drag = 2.4f; f->speed = 6; f->lasts = 0.3f;
    L *s = blast_smoke(p, "Black Smoke", 2.2f, 44, 5.5f, 2.2f, 0.03f); s->gravity = -2.2f; s->drag = 1.7f; s->speed = 5; s->lasts = 0.5f;
    L *d = sparks(p, "Burning Drops", 46, 9, 65, C3(1, 0.45f, 0.1f)); sizes(d, 0.035f, 0.015f, 0.5f); lives(d, 1.6f, 0.4f); d->bounce = 0.1f;
    L *g = flames(p, "Fire Left Behind", 1.6f, 0.8f, FIRE); g->rate = 70; g->delay = 0.4f; g->lasts = 4; g->pull = 0.9f; sizes(g, 0.32f, 0.1f, 0.4f);
    flare(p, "Flash", 4, C3(1, 0.65f, 0.3f), 5, 0.2f);
    flash(p, C3(1, 0.5f, 0.2f), 300, 42, 2.4f);
}
static void mine_blast(LxParticles *p) {
    L *d = blast_smoke(p, "Earth Column", 1.2f, 90, 2.8f, 0, 0.15f); go(d, 13, 14, 7, 1.4f); d->outward = 0; one(d, C3(0.17f, 0.125f, 0.09f)); d->opacity = 0.7f; d->detail = 0.9f; sizes(d, 0.22f, 1.1f, 0.6f); d->speed_vary = 0.85f;
    chunks(p, "Clods", 80, 12, 24, 0.07f, C3(0.15f, 0.11f, 0.08f));
    fireball(p, "Fire", 0.9f, 22, FIRE);
    L *g = smoke(p, "Low Dust", 1, 3.4f, 6, 0.4f, 1.3f, 0.4f, 0.4f); burst(g, 26, 0.05f); where(g, LX_AREA_RING, 0.5f, 0, 0.5f); g->outward = 1; g->drag = 2; one(g, C3(0.38f, 0.31f, 0.24f));
    flash(p, C3(1, 0.55f, 0.22f), 120, 22, 0.35f);
}
static void burning_wreck(LxParticles *p) {
    L *s = smoke(p, "Black Smoke", 14, 8, 2.1f, 0.6f, 3.0f, 0.66f, 0.03f); s->offset = lx_v3(0, 1.3f, 0);
    L *f = flames(p, "Flames", 0.75f, 1.8f, FIRE); f->rate = 85; f->pull = 0.7f; sizes(f, 0.42f, 0.13f, 0.45f);
    L *b = fireball(p, "Pops", 0.6f, 14, FIRE); b->every = 3.1f; b->delay = 1.5f; b->gravity = -4;
    L *k = sparks(p, "Crackle", 26, 5, 50, C3(1, 0.5f, 0.14f)); k->every = 1.7f; k->delay = 0.8f;
    embers(p, "Embers", 34, 0.7f, 1.9f);
    lamp(p, C3(1, 0.42f, 0.13f), 42, 24, 0.55f, 1.1f, true);
}
static void mushroom(LxParticles *p) {
    flare(p, "Flash", 30, C3(1, 0.9f, 0.75f), 9, 0.5f);
    ring_haze(p, 34, 1.3f);
    L *b = blast_smoke(p, "Base Surge", 5, 70, 9, 0, 0.4f); where(b, LX_AREA_RING, 2, 0, 2); go(b, 17, 3, 0, 1.1f); b->outward = 1; one(b, C3(0.42f, 0.37f, 0.31f)); sizes(b, 1.2f, 3.6f, 0.4f); b->opacity = 0.6f;
    L *c = smoke(p, "Stem", 44, 9, 9, 1.6f, 3.2f, 0.85f, 0.18f); c->lasts = 6; c->spread = 3; c->drag = 0.26f; c->speed_vary = 0.1f; one(c, C3(0.24f, 0.19f, 0.155f)); c->inner_glow = 0.5f; c->wind = 0.1f;
    L *h = smoke(p, "Cap", 1, 11, 5.4f, 2.6f, 6.2f, 0.95f, 0.16f); burst(h, 130, 0.9f); h->gravity = 0; where(h, LX_AREA_SPHERE, 4.2f, 1.6f, 4.2f); go(h, 10, 6, 0, 0.42f); h->speed_vary = 0.12f; h->pull = 2.6f; h->delay = 0.3f; one(h, C3(0.25f, 0.19f, 0.15f)); h->inner_glow = 2.8f; h->wind = 0.1f; h->turbulence = 0.9f; h->turbulence_size = 4;
    L *f = fireball(p, "Fireball", 5, 60, FIRE); lives(f, 2.4f, 0.3f); f->gravity = -6; f->drag = 1.4f;
    flash(p, C3(1, 0.7f, 0.42f), 4000, 160, 3.5f);
}

/* ======================================================================
 *  water
 * ====================================================================== */
static void rain_splash(LxParticles *p) {
    L *r = shape(p, "Rings", LX_PSHAPE_RING, 0.02f, C3(0.75f, 0.85f, 0.95f), 0.9f); r->rate = 26; lives(r, 0.45f, 0.2f); r->speed = 0; r->facing = LX_FACE_FLAT; where(r, LX_AREA_BOX, 1.5f, 0, 1.5f); r->offset = lx_v3(0, 0.02f, 0); sizes(r, 0.015f, 0.11f, 0.4f); r->opacity = 0.5f;
    L *d = drops(p, "Drops", 1.4f, 30, 0.011f, WATER, 0.05f); d->rate = 95; lives(d, 0.4f, 0.3f); where(d, LX_AREA_BOX, 1.5f, 0, 1.5f); d->offset = lx_v3(0, 0.03f, 0); d->floor = LX_FLOOR_VANISH;
}
static void splash(LxParticles *p) {
    L *c = drops(p, "Crown", 3.1f, 14, 0.045f, WATER, 0.06f); burst(c, 110, 0.03f); where(c, LX_AREA_RING, 0.13f, 0, 0.13f); c->outward = 0.32f; c->speed_vary = 0.35f;
    L *d = drops(p, "Droplets", 4, 28, 0.018f, WATER, 0.06f); burst(d, 90, 0.05f); d->speed_vary = 0.6f;
    L *m = mist(p, "Spray", 1, 1.7f, 0.08f, 0.30f, 0.20f, C3(0.9f, 0.95f, 1)); burst(m, 9, 0.05f);
}
static void big_splash(LxParticles *p) {
    L *k = drops(p, "Column", 8.5f, 7, 0.085f, WATER, 0.08f); burst(k, 320, 0.16f); where(k, LX_AREA_DISC, 0.25f, 0, 0.25f); k->speed_vary = 0.75f; lives(k, 2.2f, 0.1f);
    L *c = drops(p, "Crown", 6, 14, 0.055f, WATER, 0.08f); burst(c, 480, 0.06f); where(c, LX_AREA_RING, 0.5f, 0, 0.5f); c->outward = 0.42f; c->speed_vary = 0.35f;
    L *d = drops(p, "Droplets", 8, 32, 0.028f, WATER, 0.08f); burst(d, 240, 0.10f); d->speed_vary = 0.6f;
    L *m = mist(p, "Spray", 1, 4, 0.35f, 1.2f, 0.30f, C3(0.92f, 0.96f, 1)); burst(m, 26, 0.12f); lives(m, 1.8f, 0.4f);
}
static void fountain(LxParticles *p) {
    L *j = drops(p, "Jet", 6, 3, 0.05f, WATER, 0.05f); j->rate = 460; j->speed_vary = 0.12f; lives(j, 1.5f, 0.05f);
    L *a = drops(p, "Falling Sheets", 5.2f, 13, 0.034f, WATER, 0.05f); a->rate = 620; a->speed_vary = 0.14f; lives(a, 1.4f, 0.05f);
    mist(p, "Spray", 20, 2.6f, 0.12f, 0.5f, 0.10f, C3(0.92f, 0.96f, 1))->offset = lx_v3(0, 0.7f, 0);
}
static void waterfall(LxParticles *p) {
    L *w = drops(p, "Falling Water", 1.0f, 6, 0.10f, WATER, 0.16f); w->direction = lx_v3(0, 0, 1); w->rate = 2400; sizes(w, 0.075f, 0.095f, 0.5f); where(w, LX_AREA_BOX, 0.9f, 0.05f, 0.05f); w->offset = lx_v3(0, 4, 0); lives(w, 1.15f, 0.05f); w->stretch = 0.10f; w->floor = LX_FLOOR_VANISH; w->detail = 0.9f; w->speed_vary = 0.6f;
    L *f = drops(p, "Leaping Drops", 2.6f, 38, 0.03f, WATER, 0.08f); f->rate = 260; where(f, LX_AREA_BOX, 0.9f, 0, 0.12f); f->offset = lx_v3(0, 0.05f, 0.95f); lives(f, 0.7f, 0.3f); f->floor = LX_FLOOR_VANISH;
    L *m = mist(p, "Mist", 26, 1.1f, 0.35f, 1.2f, 0.22f, C3(0.93f, 0.97f, 1)); where(m, LX_AREA_BOX, 0.9f, 0.05f, 0.2f); m->offset = lx_v3(0, 0.15f, 0.95f); lives(m, 2, 0.3f); m->gravity = 0.1f;
}
static void hose(LxParticles *p) {
    L *j = drops(p, "Stream", 8.5f, 1.2f, 0.028f, WATER, 0.04f); j->direction = lx_v3(0, 0.35f, 1); j->rate = 620; j->speed_vary = 0.05f;
    L *d = drops(p, "Droplets", 7.6f, 5, 0.014f, WATER, 0.04f); d->direction = lx_v3(0, 0.38f, 1); d->rate = 220; d->speed_vary = 0.2f;
}
static void burst_pipe(LxParticles *p) {
    L *j = drops(p, "Jet", 9, 9, 0.045f, WATER, 0.07f); j->direction = lx_v3(0, 0.5f, 1); j->rate = 700; j->speed_vary = 0.3f;
    L *d = drops(p, "Spatter", 7, 26, 0.022f, WATER, 0.07f); d->direction = lx_v3(0, 0.5f, 1); d->rate = 420; d->speed_vary = 0.6f;
    L *m = mist(p, "Spray", 34, 6, 0.08f, 0.8f, 0.17f, C3(0.92f, 0.96f, 1)); m->direction = lx_v3(0, 0.5f, 1); m->drag = 1.6f;
}
static void sprinkler(LxParticles *p) {
    L *a = drops(p, "Arms", 5.5f, 3, 0.02f, WATER, 0.04f); a->rate = 640; a->path = LX_PATH_CIRCLE; a->path_radius = 0.05f; a->path_speed = 0.55f; a->path_arms = 4; a->outward = 0; a->direction = lx_v3(0, 1, 0); a->spread = 48;
    L *m = mist(p, "Mist", 22, 2.4f, 0.12f, 0.6f, 0.08f, C3(0.92f, 0.96f, 1)); m->spread = 70;
}
static void sea_spray(LxParticles *p) {
    L *w = drops(p, "Wave Top", 5, 22, 0.05f, WATER, 0.12f); burst(w, 420, 0.35f); w->every = 3.2f; where(w, LX_AREA_BOX, 2, 0.05f, 0.12f); w->direction = lx_v3(0, 1, 0.25f); w->speed_vary = 0.7f;
    L *d = drops(p, "Droplets", 6.4f, 26, 0.024f, WATER, 0.1f); burst(d, 260, 0.35f); d->every = 3.2f; where(d, LX_AREA_BOX, 2, 0.05f, 0.12f); d->direction = lx_v3(0, 1, 0.3f); d->speed_vary = 0.7f;
    L *m = mist(p, "Foam Mist", 1, 3.6f, 0.4f, 1.5f, 0.32f, C3(0.95f, 0.98f, 1)); burst(m, 34, 0.35f); m->every = 3.2f; where(m, LX_AREA_BOX, 2, 0.1f, 0.2f); lives(m, 2.2f, 0.3f);
}
static void geyser(LxParticles *p) {
    L *j = drops(p, "Boiling Water", 13, 3.5f, 0.12f, WATER, 0.16f); j->rate = 560; j->speed_vary = 0.45f; lives(j, 2.5f, 0.1f);
    L *d = drops(p, "Droplets", 11, 11, 0.04f, WATER, 0.1f); d->rate = 460; d->speed_vary = 0.5f; lives(d, 2.2f, 0.2f);
    L *s = smoke(p, "Steam", 26, 4, 9, 0.4f, 2.3f, 0.36f, 0.96f); s->drag = 0.9f; s->spread = 5;
}

/* ======================================================================
 *  blood and goo
 * ====================================================================== */
static void blood_drip(LxParticles *p) { L *l = drops(p, "Drops", 0, 0, 0.032f, BLOOD, 0.9f); l->rate = 2.2f; lives(l, 2.2f, 0.1f); l->size_vary = 0.4f; l->offset = lx_v3(0, 1.4f, 0); l->stretch = 0.014f; }
static void blood_hit(LxParticles *p) {
    L *d = drops(p, "Drops", 3.2f, 34, 0.024f, BLOOD, 0.92f); d->direction = lx_v3(0, 0.45f, 1); burst(d, 70, 0.04f); d->speed_vary = 0.75f; lives(d, 2.6f, 0.2f);
    L *m = mist(p, "Fine Spray", 1, 1.7f, 0.03f, 0.20f, 0.45f, C3(0.30f, 0.006f, 0.008f)); burst(m, 8, 0.02f); m->direction = lx_v3(0, 0.4f, 1); lives(m, 0.45f, 0.3f);
}
static void blood_spray(LxParticles *p) {
    L *c = drops(p, "Gush", 4.6f, 10, 0.036f, BLOOD, 0.94f); c->direction = lx_v3(0, 0.6f, 1); burst(c, 180, 0.35f); c->speed_vary = 0.55f; lives(c, 3, 0.15f);
    L *d = drops(p, "Droplets", 5.6f, 24, 0.014f, BLOOD, 0.94f); d->direction = lx_v3(0, 0.6f, 1); burst(d, 190, 0.35f); d->speed_vary = 0.7f; lives(d, 2.8f, 0.2f);
    L *m = mist(p, "Fine Spray", 1, 2.8f, 0.04f, 0.34f, 0.42f, C3(0.30f, 0.006f, 0.008f)); burst(m, 14, 0.25f); m->direction = lx_v3(0, 0.5f, 1); lives(m, 0.6f, 0.3f);
}
static void artery(LxParticles *p) {
    L *j = drops(p, "Pulse", 4.4f, 3, 0.026f, BLOOD, 0.94f); j->direction = lx_v3(0, 0.75f, 1); burst(j, 130, 0.38f); j->every = 0.85f; j->speed_vary = 0.35f; lives(j, 2.6f, 0.1f);
    L *d = drops(p, "Droplets", 4, 13, 0.012f, BLOOD, 0.94f); d->direction = lx_v3(0, 0.75f, 1); burst(d, 60, 0.4f); d->every = 0.85f; d->speed_vary = 0.6f; lives(d, 2.4f, 0.2f);
}
static void blood_explosion(LxParticles *p) {
    L *c = drops(p, "Splatter", 6.5f, 85, 0.065f, BLOOD, 0.95f); burst(c, 300, 0.04f); c->speed_vary = 0.8f; where(c, LX_AREA_SPHERE, 0.25f, 0.3f, 0.25f); c->outward = 0.5f; lives(c, 3.4f, 0.2f);
    L *d = drops(p, "Droplets", 9, 85, 0.02f, BLOOD, 0.95f); burst(d, 380, 0.05f); d->speed_vary = 0.8f; lives(d, 3, 0.25f);
    L *m = mist(p, "Red Mist", 1, 3.2f, 0.18f, 0.95f, 0.52f, C3(0.26f, 0.005f, 0.007f)); burst(m, 24, 0.04f); m->spread = 90; m->drag = 3; lives(m, 1.1f, 0.4f);
    L *g = chunks(p, "Bits", 14, 5, 70, 0.045f, C3(0.32f, 0.02f, 0.02f)); g->bounce = 0.12f;
}
static void slime_drip(LxParticles *p) { L *l = drops(p, "Slime", 0, 0, 0.055f, SLIME, 0.55f); l->rate = 2.6f; lives(l, 2.4f, 0.1f); l->gravity = 4.5f; l->offset = lx_v3(0, 1.4f, 0); where(l, LX_AREA_DISC, 0.12f, 0, 0.12f); l->stretch = 0.035f; }
static void slime_burst(LxParticles *p) {
    L *c = drops(p, "Slime", 4.2f, 75, 0.085f, SLIME, 0.6f); burst(c, 130, 0.04f); c->speed_vary = 0.75f; lives(c, 3, 0.2f);
    L *d = drops(p, "Drops", 5.6f, 80, 0.03f, SLIME, 0.6f); burst(d, 130, 0.04f); d->speed_vary = 0.75f; lives(d, 2.8f, 0.2f);
    L *b = shape(p, "Bubbles", LX_PSHAPE_BUBBLE, 0.06f, C3(0.6f, 1, 0.25f), 1); burst(b, 16, 0.2f); lives(b, 1.5f, 0.4f); go(b, 1.3f, 60, 0, 1); b->size_vary = 0.7f;
}
static void acid_spit(LxParticles *p) {
    L *c = drops(p, "Acid", 6, 6, 0.045f, C3(0.62f, 0.85f, 0.03f), 0.45f); c->direction = lx_v3(0, 0.45f, 1); burst(c, 130, 0.3f); c->speed_vary = 0.35f; lives(c, 2.5f, 0.1f);
    L *s = smoke(p, "Fumes", 60, 1.6f, 0.3f, 0.04f, 0.32f, 0.26f, 0.6f); one(s, C3(0.55f, 0.66f, 0.12f)); s->from = LX_FROM_TRAIL; s->from_layer = 0; s->lasts = 2; s->gravity = -0.3f;
    L *g = glow(p, "Shine", 0.10f, C3(0.6f, 1, 0.1f), 0.25f); g->from = LX_FROM_TRAIL; g->from_layer = 0; g->rate = 80; g->lasts = 1.4f; g->speed = 0; lives(g, 0.3f, 0.3f);
}
static void oil_leak(LxParticles *p) { L *l = drops(p, "Oil", 1.3f, 5, 0.03f, C3(0.012f, 0.010f, 0.008f), 0.95f); l->direction = lx_v3(0, 0, 1); l->rate = 95; l->offset = lx_v3(0, 0.9f, 0); lives(l, 2.8f, 0.1f); l->stretch = 0.03f; l->speed_vary = 0.15f; }

/* ======================================================================
 *  magic
 * ====================================================================== */
static void fairy_dust(LxParticles *p) {
    L *t = glow(p, "Dust", 0.014f, C3(1, 0.85f, 0.4f), 6); t->rate = 130; lives(t, 1.6f, 0.5f); go(t, 0.15f, 180, 0.35f, 0.4f); t->path = LX_PATH_WANDER; t->path_radius = 0.6f; t->path_speed = 0.35f; t->twinkle = 0.8f; t->size_vary = 0.7f;
    L *s = shape(p, "Twinkles", LX_PSHAPE_STAR, 0.07f, C3(1, 0.95f, 0.8f), 5); s->rate = 14; lives(s, 0.8f, 0.4f); s->speed = 0.1f; s->path = LX_PATH_WANDER; s->path_radius = 0.6f; s->path_speed = 0.35f; s->gravity = 0.2f;
}
static void twirling_lights(LxParticles *p) {
    twirl(p, "Gold", LX_PATH_CIRCLE, 2, 0.65f, 0.7f, C3(1, 0.65f, 0.2f), 5);
    L *b = twirl(p, "Blue", LX_PATH_CIRCLE, 2, 0.42f, -0.95f, C3(0.25f, 0.6f, 1), 5); b->offset = lx_v3(0, 0.25f, 0);
    L *s = glow(p, "Loose Sparkles", 0.012f, C3(1, 0.9f, 0.7f), 5); s->rate = 30; lives(s, 1.2f, 0.4f); where(s, LX_AREA_RING, 0.6f, 0, 0.6f); s->speed = 0.35f; s->swirl = 0.3f; s->twinkle = 0.7f;
    lamp(p, C3(0.9f, 0.75f, 0.6f), 2, 6, 0.1f, 0.2f, false);
}
static void rising_lights(LxParticles *p) {
    L *g = glow(p, "Lights", 0.05f, C3(0.4f, 0.8f, 1), 3.2f); g->rate = 15; lives(g, 3, 0.4f); where(g, LX_AREA_DISC, 0.8f, 0, 0.8f); go(g, 0.7f, 4, 0, 0); air(g, 0.12f, 0.7f, 0.5f); g->swirl = 0.06f; fades(g, 0.2f, 0.5f); g->size_vary = 0.6f;
    L *s = glow(p, "Little Ones", 0.014f, C3(0.7f, 0.95f, 1), 5); s->rate = 42; lives(s, 2.4f, 0.5f); where(s, LX_AREA_DISC, 0.9f, 0, 0.9f); go(s, 1.1f, 4, 0, 0); s->twinkle = 0.5f;
    lamp(p, C3(0.4f, 0.75f, 1), 2, 7, 0.1f, 0.6f, false);
}
static void magic_spiral(LxParticles *p) {
    L *a = twirl(p, "Spiral", LX_PATH_SPIRAL, 3, 0.55f, 1.2f, C3(0.7f, 0.35f, 1), 5); a->path_height = 2; a->rate = 420; lives(a, 1.0f, 0.1f);
    L *s = shape(p, "Stars", LX_PSHAPE_STAR, 0.07f, C3(0.9f, 0.75f, 1), 4); s->rate = 16; lives(s, 0.9f, 0.3f); s->path = LX_PATH_SPIRAL; s->path_arms = 3; s->path_radius = 0.55f; s->path_speed = 1.2f; s->path_height = 2; s->speed = 0.15f;
    lamp(p, C3(0.7f, 0.4f, 1), 3, 7, 0.1f, 1, false);
}
static void healing(LxParticles *p) {
    L *c = still(shape(p, "Circle", LX_PSHAPE_RUNE, 0.85f, C3(0.25f, 1, 0.4f), 1.6f), 2.5f); c->facing = LX_FACE_FLAT; c->offset = lx_v3(0, 0.03f, 0);
    plus_signs(p);
    L *g = glow(p, "Rising Lights", 0.02f, C3(0.4f, 1, 0.5f), 4); g->rate = 44; lives(g, 1.7f, 0.4f); where(g, LX_AREA_DISC, 0.7f, 0, 0.7f); go(g, 1.1f, 3, 0, 0); g->swirl = 0.22f; g->twinkle = 0.4f;
    lamp(p, C3(0.35f, 1, 0.45f), 3, 6, 0.1f, 0.5f, false);
}
static void rune_circle(LxParticles *p) {
    L *c = still(shape(p, "Circle", LX_PSHAPE_RUNE, 1.2f, C3(0.3f, 0.65f, 1), 2.2f), 3); c->facing = LX_FACE_FLAT; c->offset = lx_v3(0, 0.03f, 0);
    L *g = glow(p, "Rising Motes", 0.013f, C3(0.5f, 0.8f, 1), 5); g->rate = 60; lives(g, 1.5f, 0.5f); where(g, LX_AREA_RING, 1.1f, 0, 1.1f); go(g, 0.8f, 5, 0, 0); g->twinkle = 0.5f;
    lamp(p, C3(0.35f, 0.65f, 1), 4, 7, 0.1f, 0.3f, false);
}
static void magic_shield(LxParticles *p) {
    L *b = still(shape(p, "Dome", LX_PSHAPE_BUBBLE, 1.1f, C3(0.45f, 0.8f, 1), 1), 2); b->offset = lx_v3(0, 0.9f, 0);
    L *g = glow(p, "Surface Lights", 0.018f, C3(0.4f, 0.8f, 1), 4); g->rate = 80; lives(g, 1.2f, 0.4f); where(g, LX_AREA_SPHERE, 1.08f, 1.08f, 1.08f); g->shell = true; g->speed = 0; g->swirl = 0.15f; g->offset = lx_v3(0, 0.9f, 0); g->twinkle = 0.5f;
    L *r = shape(p, "Pulse", LX_PSHAPE_RING, 1.1f, C3(0.4f, 0.75f, 1), 1.4f); r->rate = 0.8f; lives(r, 1.1f, 0); r->speed = 0; sizes(r, 0.95f, 1.35f, 0); r->offset = lx_v3(0, 0.9f, 0); fades(r, 0.1f, 0.9f);
    lamp(p, C3(0.4f, 0.75f, 1), 3, 6, 0.1f, 0.9f, false);
}
static void magic_burst(LxParticles *p) {
    flare(p, "Flash", 1.1f, C3(0.75f, 0.5f, 1), 4, 0.25f);
    L *r = shape(p, "Ring", LX_PSHAPE_RING, 0.1f, C3(0.6f, 0.4f, 1), 3); burst(r, 1, 0); lives(r, 0.6f, 0); r->speed = 0; sizes(r, 0.1f, 1.7f, 0); fades(r, 0, 0.9f);
    L *f = fireball(p, "Swirl", 0.6f, 24, C3(0.45f, 0.18f, 1)); f->swirl = 0.5f;
    L *s = shape(p, "Stars", LX_PSHAPE_STAR, 0.10f, C3(0.95f, 0.8f, 1), 5); burst(s, 26, 0.05f); lives(s, 1.2f, 0.4f); go(s, 4, 180, 0.6f, 2.6f); s->size_vary = 0.7f;
    L *g = glow(p, "Sparkles", 0.018f, C3(0.8f, 0.5f, 1), 6); burst(g, 90, 0.05f); lives(g, 1.6f, 0.5f); go(g, 5, 180, 0.9f, 2.4f); g->twinkle = 0.7f;
    flash(p, C3(0.7f, 0.4f, 1), 45, 13, 0.7f);
}
static void fireball_spell(LxParticles *p) {   /* throw it: move the object and it leaves its tail behind */
    L *f = flames(p, "Ball Of Fire", 0.10f, 0.32f, FIRE); where(f, LX_AREA_SPHERE, 0.09f, 0.09f, 0.09f); f->rate = 110; lives(f, 0.42f, 0.4f); go(f, 0.5f, 90, -1.2f, 0.5f); sizes(f, 0.19f, 0.06f, 0.3f); f->pull = 1; f->detail = 0.6f;
    L *c = still(glow(p, "White Heart", 0.17f, C3(1, 0.62f, 0.25f), 3), 0.4f); c->local = true;
    embers(p, "Tail Of Sparks", 90, 0.07f, 0.5f)->spread = 180;
    L *s = smoke(p, "Smoke", 12, 1.3f, 0.3f, 0.08f, 0.38f, 0.09f, 0.07f); s->spread = 90;
    lamp(p, C3(1, 0.48f, 0.17f), 9, 11, 0.4f, 0, false);
}
static void frost_breath(LxParticles *p) {
    L *m = mist(p, "Freezing Mist", 60, 5, 0.05f, 0.75f, 0.28f, C3(0.78f, 0.92f, 1)); m->direction = lx_v3(0, 0, 1); m->spread = 13; lives(m, 1.1f, 0.3f); m->gravity = 0.5f; m->drag = 1.6f;
    L *c = shape(p, "Snowflakes", LX_PSHAPE_SNOWFLAKE, 0.035f, C3(0.85f, 0.95f, 1), 2); c->rate = 44; lives(c, 1.1f, 0.4f); c->direction = lx_v3(0, 0, 1); go(c, 5.5f, 16, 0.8f, 1.6f); c->size_vary = 0.6f; c->facing = LX_FACE_TUMBLE; c->spin = 0.3f;
    L *g = glow(p, "Glitter", 0.009f, C3(0.6f, 0.9f, 1), 6); g->rate = 150; lives(g, 1, 0.5f); g->direction = lx_v3(0, 0, 1); go(g, 6, 14, 0.9f, 1.6f); g->twinkle = 0.8f;
    lamp(p, C3(0.6f, 0.85f, 1), 2.5f, 6, 0.1f, 0, false);
}
static void ice_blast(LxParticles *p) {
    flare(p, "Flash", 0.9f, C3(0.6f, 0.9f, 1), 4, 0.2f);
    chunks(p, "Ice", 40, 6, 80, 0.055f, C3(0.62f, 0.84f, 0.95f));
    L *m = mist(p, "Freezing Mist", 1, 4, 0.2f, 1.0f, 0.42f, C3(0.82f, 0.94f, 1)); burst(m, 26, 0.05f); m->spread = 90; m->drag = 3; lives(m, 2, 0.4f);
    L *s = shape(p, "Snowflakes", LX_PSHAPE_SNOWFLAKE, 0.07f, C3(0.8f, 0.95f, 1), 2.4f); burst(s, 26, 0.05f); lives(s, 1.7f, 0.4f); go(s, 4.5f, 100, 1.2f, 2.4f); s->facing = LX_FACE_TUMBLE; s->size_vary = 0.6f; s->spin = 0.3f;
    L *g = glow(p, "Glitter", 0.012f, C3(0.55f, 0.88f, 1), 7); burst(g, 110, 0.05f); lives(g, 1.6f, 0.5f); go(g, 6, 120, 2, 2); g->twinkle = 0.8f;
    flash(p, C3(0.5f, 0.85f, 1), 40, 12, 0.5f);
}
static void lightning(LxParticles *p) {
    L *b = bolts(p, "Bolt", 1, 9, 0.9f, C3(0.50f, 0.68f, 1), 16); burst(b, 3, 0.16f); lives(b, 0.2f, 0.3f); b->direction = lx_v3(0, 1, 0); b->spread = 3; b->size_vary = 0.1f; b->detail = 0.55f;
    flare(p, "Impact Glare", 1.6f, C3(0.7f, 0.82f, 1), 6, 0.18f);
    L *r = shape(p, "Ring", LX_PSHAPE_RING, 0.1f, C3(0.55f, 0.75f, 1), 3); burst(r, 1, 0); lives(r, 0.35f, 0); r->speed = 0; r->facing = LX_FACE_FLAT; r->offset = lx_v3(0, 0.04f, 0); sizes(r, 0.1f, 1.8f, 0); fades(r, 0, 0.9f);
    sparks(p, "Sparks", 80, 8, 75, C3(0.5f, 0.7f, 1));
    L *s = smoke(p, "Scorch Smoke", 1, 2.4f, 0.9f, 0.12f, 0.7f, 0.36f, 0.22f); burst(s, 12, 0.3f); s->spread = 40; s->delay = 0.06f;
    flash(p, C3(0.6f, 0.75f, 1), 300, 34, 0.3f);
}
static void electric_orb(LxParticles *p) {
    still(glow(p, "Core", 0.22f, C3(0.35f, 0.6f, 1), 2.6f), 0.5f);
    L *b = bolts(p, "Arcs", 34, 0.5f, 0.12f, C3(0.45f, 0.7f, 1), 9); b->local = true;
    L *f = flames(p, "Plasma", 0.05f, 0.1f, C3(0.16f, 0.36f, 1)); where(f, LX_AREA_SPHERE, 0.10f, 0.10f, 0.10f); f->shell = true; lives(f, 0.4f, 0.3f); go(f, 0.12f, 180, 0, 0); sizes(f, 0.12f, 0.05f, 0.3f); f->pull = 1; f->swirl = 0.5f; f->detail = 0.55f;
    L *s = sparks(p, "Sparks", 1, 1.8f, 180, C3(0.5f, 0.75f, 1)); s->burst = false; s->lasts = 0; s->rate = 34; lives(s, 0.45f, 0.5f); s->size = 0.006f; s->floor = LX_FLOOR_NONE;
    lamp(p, C3(0.4f, 0.65f, 1), 7, 9, 0.6f, 0, false);
}
static void arcane_orb(LxParticles *p) {
    still(glow(p, "Core", 0.20f, C3(0.8f, 0.3f, 1), 2.4f), 0.6f);
    twirl(p, "Orbit One", LX_PATH_CIRCLE, 2, 0.36f, 1.3f, C3(1, 0.4f, 0.9f), 4)->size = 0.022f;
    L *b = twirl(p, "Orbit Two", LX_PATH_FIGURE8, 2, 0.42f, 0.9f, C3(0.4f, 0.5f, 1), 4); b->size = 0.022f;
    L *g = glow(p, "Drawn In", 0.016f, C3(0.85f, 0.55f, 1), 5); g->rate = 70; lives(g, 1.1f, 0.2f); where(g, LX_AREA_SPHERE, 0.8f, 0.8f, 0.8f); g->shell = true; g->speed = 0; g->pull = 0; g->swirl = 0.4f; fades(g, 0.4f, 0.1f);
    lamp(p, C3(0.75f, 0.4f, 1), 5, 8, 0.2f, 0, false);
}
static void poison_spell(LxParticles *p) {
    L *g = smoke(p, "Poison Cloud", 26, 2.6f, 0.7f, 0.2f, 0.9f, 0.46f, 0.4f); one(g, C3(0.22f, 0.46f, 0.07f)); g->spread = 80; where(g, LX_AREA_DISC, 0.4f, 0, 0.4f); g->drag = 1;
    L *b = shape(p, "Bubbles", LX_PSHAPE_BUBBLE, 0.05f, C3(0.6f, 1, 0.3f), 1); b->rate = 16; lives(b, 1.5f, 0.4f); where(b, LX_AREA_DISC, 0.5f, 0, 0.5f); b->speed = 0.7f; b->size_vary = 0.7f;
    L *d = glow(p, "Motes", 0.013f, C3(0.5f, 1, 0.15f), 4); d->rate = 40; lives(d, 1.6f, 0.4f); where(d, LX_AREA_DISC, 0.5f, 0, 0.5f); d->speed = 0.6f; air(d, 0.4f, 0.5f, 1); d->twinkle = 0.4f;
    lamp(p, C3(0.4f, 1, 0.2f), 2.5f, 6, 0.2f, 0.4f, false);
}
static void dark_magic(LxParticles *p) {
    L *s = smoke(p, "Shadow", 32, 1.8f, 0.7f, 0.18f, 0.6f, 0.8f, 0.012f); one(s, C3(0.018f, 0.008f, 0.03f)); where(s, LX_AREA_DISC, 0.3f, 0, 0.3f); s->swirl = 0.35f; s->detail = 0.7f;
    L *f = flames(p, "Violet Fire", 0.26f, 1.2f, C3(0.42f, 0.07f, 0.95f)); f->rate = 70; f->swirl = 0.3f; f->detail = 0.75f;
    L *g = glow(p, "Drawn In", 0.014f, C3(0.7f, 0.2f, 1), 5); g->rate = 60; lives(g, 1.2f, 0.2f); where(g, LX_AREA_SPHERE, 1, 0.8f, 1); g->shell = true; g->offset = lx_v3(0, 0.5f, 0); g->speed = 0; g->pull = 0.05f; g->swirl = 0.35f; fades(g, 0.4f, 0.1f);
    lamp(p, C3(0.55f, 0.15f, 1), 5, 8, 0.4f, 0.5f, false);
}
static void holy_light(LxParticles *p) {
    L *b = still(bolts(p, "Beam", 1, 6, 1.5f, C3(1, 0.86f, 0.5f), 1.2f), 1.5f); b->direction = lx_v3(0, 1, 0); b->spread = 0; b->detail = 0; b->stretch = 6;
    L *r = still(shape(p, "Circle", LX_PSHAPE_RUNE, 0.95f, C3(1, 0.82f, 0.4f), 2), 2.5f); r->facing = LX_FACE_FLAT; r->offset = lx_v3(0, 0.03f, 0);
    L *g = glow(p, "Rising Lights", 0.018f, C3(1, 0.88f, 0.55f), 5); g->rate = 66; lives(g, 2, 0.4f); where(g, LX_AREA_DISC, 0.75f, 0, 0.75f); go(g, 1.2f, 2, 0, 0); g->twinkle = 0.4f;
    L *f = shape(p, "Feathers", LX_PSHAPE_FEATHER, 0.12f, C3(1, 0.98f, 0.92f), 1); f->rate = 3; lives(f, 3.4f, 0.2f); where(f, LX_AREA_DISC, 0.7f, 0, 0.7f); f->offset = lx_v3(0, 2.6f, 0); go(f, 0.1f, 90, 0.5f, 1); f->facing = LX_FACE_TUMBLE; f->swirl = 0.1f; air(f, 0.2f, 0.8f, 0.5f);
    lamp(p, C3(1, 0.85f, 0.5f), 8, 10, 0.08f, 1, false);
}
static void soul_drain(LxParticles *p) {
    L *s = glow(p, "Souls", 0.05f, C3(0.35f, 1, 0.8f), 3); s->rate = 7; lives(s, 1.7f, 0.2f); where(s, LX_AREA_SPHERE, 1.7f, 0.9f, 1.7f); s->shell = true; s->speed = 0; s->pull = 0; s->swirl = 0.4f; air(s, 0.25f, 0.6f, 1); fades(s, 0.25f, 0.1f); s->size_vary = 0.3f;
    L *t = glow(p, "Their Trails", 0.028f, C3(0.2f, 0.9f, 0.7f), 1.6f); t->from = LX_FROM_TRAIL; t->from_layer = 0; t->rate = 1700; lives(t, 0.55f, 0.2f); t->speed = 0; t->size_end = 0.004f; fades(t, 0, 0.9f);
    still(glow(p, "Heart", 0.22f, C3(0.3f, 1, 0.75f), 1.6f), 0.7f);
    lamp(p, C3(0.3f, 1, 0.75f), 3.5f, 7, 0.2f, 0, false);
}
static void level_up(LxParticles *p) {
    L *b = bolts(p, "Pillar", 1, 4, 1.0f, C3(1, 0.8f, 0.3f), 2.2f); burst(b, 1, 0); lives(b, 1.2f, 0); b->direction = lx_v3(0, 1, 0); b->spread = 0; b->detail = 0; b->size_vary = 0; fades(b, 0.12f, 0.75f);
    L *r = shape(p, "Rings", LX_PSHAPE_RING, 0.7f, C3(1, 0.8f, 0.35f), 2.6f); burst(r, 3, 0.55f); lives(r, 0.9f, 0); r->facing = LX_FACE_FLAT; go(r, 2, 0, 0, 0); r->speed_vary = 0; sizes(r, 0.8f, 0.45f, 0); fades(r, 0.1f, 0.6f);
    L *s = shape(p, "Stars", LX_PSHAPE_STAR, 0.11f, C3(1, 0.92f, 0.6f), 5); burst(s, 22, 0.6f); lives(s, 1.2f, 0.3f); where(s, LX_AREA_DISC, 0.6f, 0, 0.6f); go(s, 2, 12, 0, 0.6f); s->size_vary = 0.6f;
    L *g = glow(p, "Sparkles", 0.017f, C3(1, 0.85f, 0.4f), 7); burst(g, 110, 0.7f); lives(g, 1.5f, 0.4f); where(g, LX_AREA_DISC, 0.6f, 0, 0.6f); go(g, 2.6f, 8, 0, 0.5f); g->swirl = 0.4f; g->twinkle = 0.5f;
    flash(p, C3(1, 0.8f, 0.4f), 26, 10, 1.4f);
}
static void teleport(LxParticles *p) {
    L *a = twirl(p, "Spiral", LX_PATH_SPIRAL, 4, 0.5f, 3, C3(0.3f, 0.7f, 1), 5); a->path_height = 2.1f; a->rate = 900; a->lasts = 1; lives(a, 0.5f, 0.1f);
    L *q = shape(p, "Pixels", LX_PSHAPE_SQUARE, 0.03f, C3(0.4f, 0.8f, 1), 3); burst(q, 130, 0.9f); lives(q, 0.9f, 0.4f); where(q, LX_AREA_BOX, 0.3f, 0.9f, 0.3f); q->offset = lx_v3(0, 0.95f, 0); go(q, 1.6f, 4, 0, 0); q->size_end = 0;
    L *f = flare(p, "Flash", 1.4f, C3(0.6f, 0.85f, 1), 4, 0.25f); f->delay = 0.95f; f->offset = lx_v3(0, 0.95f, 0);
    L *r = shape(p, "Ring", LX_PSHAPE_RING, 0.1f, C3(0.4f, 0.75f, 1), 3); burst(r, 1, 0); r->delay = 0.95f; lives(r, 0.5f, 0); r->speed = 0; r->facing = LX_FACE_FLAT; r->offset = lx_v3(0, 0.04f, 0); sizes(r, 0.2f, 1.6f, 0); fades(r, 0, 0.9f);
    lamp(p, C3(0.4f, 0.75f, 1), 7, 8, 0.3f, 1, false);
}
static void portal(LxParticles *p) {
    L *v = still(shape(p, "Whirlpool", LX_PSHAPE_VORTEX, 1.05f, C3(0.3f, 0.35f, 1), 2.4f), 6); v->offset = lx_v3(0, 1.2f, 0); v->facing = LX_FACE_UPRIGHT;
    L *f = flames(p, "Burning Edge", 0.2f, 0.32f, C3(0.22f, 0.42f, 1)); f->path = LX_PATH_NONE; where(f, LX_AREA_POINT, 0, 0, 0); f->on = false;
    L *g = glow(p, "Drawn In", 0.016f, C3(0.55f, 0.65f, 1), 5); g->rate = 90; lives(g, 1.3f, 0.3f); where(g, LX_AREA_SPHERE, 1.5f, 1.5f, 1.5f); g->shell = true; g->offset = lx_v3(0, 1.2f, 0); g->speed = 0; g->pull = 0.05f; g->swirl = 0.25f; fades(g, 0.4f, 0.15f);
    L *h = add(p, LX_LOOK_HAZE, "Bent Space"); h->rate = 5; lives(h, 1.2f, 0.2f); h->speed = 0; sizes(h, 1.3f, 1.3f, 0.1f); h->offset = lx_v3(0, 1.2f, 0); h->opacity = 0.8f; h->detail = 0.8f; fades(h, 0.4f, 0.4f);
    lamp(p, C3(0.35f, 0.45f, 1), 8, 9, 0.15f, 1.2f, false);
    lx_particle_remove_layer(p, 1);
}
static void summoning(LxParticles *p) {
    L *c = still(shape(p, "Circle", LX_PSHAPE_RUNE, 1.7f, C3(1, 0.14f, 0.06f), 2.4f), 3.5f); c->facing = LX_FACE_FLAT; c->offset = lx_v3(0, 0.03f, 0);
    L *f = flames(p, "Edge Of Fire", 0.12f, 0.36f, C3(1, 0.22f, 0.05f)); where(f, LX_AREA_RING, 1.62f, 0, 1.62f); f->rate = 150; f->pull = 1; sizes(f, 0.12f, 0.04f, 0.4f);
    L *s = smoke(p, "Black Smoke", 13, 2.8f, 0.8f, 0.3f, 1.0f, 0.5f, 0.02f); where(s, LX_AREA_DISC, 0.7f, 0, 0.7f); s->swirl = 0.15f; s->inner_glow = 0.6f;
    L *b = bolts(p, "Red Lightning", 7, 1.5f, 0.3f, C3(1, 0.2f, 0.12f), 7); where(b, LX_AREA_DISC, 1, 0, 1); b->direction = lx_v3(0, 1, 0); b->spread = 40;
    L *e = embers(p, "Embers", 46, 1.3f, 1.4f); e->swirl = 0.12f;
    lamp(p, C3(1, 0.22f, 0.08f), 13, 11, 0.45f, 0.5f, false);
}
static void meteor(LxParticles *p) {
    L *m = add(p, LX_LOOK_DEBRIS, "Meteor"); burst(m, 1, 0); lives(m, 0.9f, 0); m->offset = lx_v3(-5.4f, 9.5f, 0); m->direction = lx_v3(0.494f, -0.869f, 0); go(m, 12.1f, 0, 0, 0); m->speed_vary = 0; sizes(m, 0.42f, 0.42f, 0); m->spin = 0.8f; one(m, C3(0.10f, 0.08f, 0.07f)); m->detail = 1; fades(m, 0, 0);
    L *t = flames(p, "Tail Of Fire", 0.2f, 0.4f, FIRE); t->from = LX_FROM_TRAIL; t->from_layer = 0; t->rate = 170; t->lasts = 0.9f; lives(t, 0.6f, 0.4f); where(t, LX_AREA_SPHERE, 0.22f, 0.22f, 0.22f); go(t, 0.7f, 180, 0, 0.5f); sizes(t, 0.52f, 0.14f, 0.3f); t->pull = 1;
    L *s = smoke(p, "Tail Of Smoke", 70, 2, 0.3f, 0.32f, 0.9f, 0.4f, 0.09f); s->from = LX_FROM_TRAIL; s->from_layer = 0; s->lasts = 0.9f; s->inner_glow = 1.6f;
    L *f = fireball(p, "Impact", 1.8f, 36, FIRE); f->from = LX_FROM_END; f->from_layer = 0; f->burst = false;
    L *c = blast_smoke(p, "Impact Smoke", 1.8f, 34, 3.6f, 1.5f, 0.08f); c->from = LX_FROM_END; c->from_layer = 0; c->burst = false;
    L *d = chunks(p, "Rocks", 40, 9, 60, 0.08f, C3(0.14f, 0.11f, 0.09f)); d->from = LX_FROM_END; d->from_layer = 0; d->burst = false;
    L *k = sparks(p, "Sparks", 90, 13, 75, C3(1, 0.5f, 0.14f)); k->from = LX_FROM_END; k->from_layer = 0; k->burst = false;
    lamp(p, C3(1, 0.5f, 0.2f), 40, 26, 0.3f, 1, false);
}
static void fire_tornado(LxParticles *p) {
    L *f = flames(p, "Spinning Fire", 0.35f, 3.6f, FIRE); f->rate = 230; lives(f, 1.7f, 0.2f); go(f, 3, 0, -0.6f, 0); where(f, LX_AREA_RING, 0.30f, 0, 0.30f); f->swirl = 1.1f; f->pull = 2.9f; sizes(f, 0.27f, 0.48f, 0.3f); f->turbulence = 0.3f; f->detail = 0.6f; fades(f, 0.1f, 0.5f);
    L *e = embers(p, "Embers", 110, 0.5f, 2.8f); e->swirl = 0.9f; e->pull = 2.2f; e->drag = 0;
    L *s = smoke(p, "Smoke", 12, 2.6f, 2.6f, 0.4f, 1.4f, 0.32f, 0.07f); s->swirl = 0.5f; where(s, LX_AREA_RING, 0.4f, 0, 0.4f); s->pull = 2.4f; s->drag = 0; s->offset = lx_v3(0, 0.8f, 0);
    L *d = smoke(p, "Dust At Its Foot", 14, 1.4f, 0.5f, 0.2f, 0.7f, 0.32f, 0.4f); where(d, LX_AREA_RING, 0.7f, 0, 0.7f); d->swirl = 0.7f; one(d, C3(0.45f, 0.37f, 0.28f));
    lamp(p, C3(1, 0.45f, 0.15f), 45, 24, 0.4f, 1.7f, false);
}
static void black_hole(LxParticles *p) {
    L *h = still(add(p, LX_LOOK_HAZE, "Bent Space"), 1.5f); sizes(h, 1.5f, 1.5f, 0); h->opacity = 1; h->detail = 1;
    L *d = glow(p, "Spinning Disc", 0.03f, C3(1, 0.55f, 0.2f), 2.6f); d->rate = 900; lives(d, 1.8f, 0.3f); where(d, LX_AREA_RING, 1.25f, 0, 1.25f); d->speed = 0; d->pull = 0.24f; d->swirl = 0.75f; d->color = C3(1, 0.28f, 0.07f); d->color_mid = C3(1, 0.55f, 0.2f); d->color_end = C3(0.8f, 0.85f, 1); fades(d, 0.25f, 0.12f); d->size_end = 0.014f; d->size_vary = 0.6f;
    L *s = smoke(p, "Darkness", 14, 0.9f, 0, 0.40f, 0.38f, 1, 0); one(s, C3(0, 0, 0)); s->detail = 0.05f; s->turbulence = 0; s->wind = 0; fades(s, 0.3f, 0.3f); s->size_vary = 0.05f; s->local = true;
    L *r = still(shape(p, "Edge Of Light", LX_PSHAPE_RING, 0.36f, C3(1, 0.75f, 0.45f), 4), 1); r->local = true;
    L *g = glow(p, "Falling In", 0.014f, C3(0.75f, 0.8f, 1), 5); g->rate = 60; lives(g, 1.6f, 0.3f); where(g, LX_AREA_SPHERE, 2, 2, 2); g->shell = true; g->speed = 0; g->pull = 0; g->swirl = 0.3f; fades(g, 0.4f, 0.05f);
    lamp(p, C3(1, 0.6f, 0.3f), 6, 9, 0.1f, 0, false);
}

/* ======================================================================
 *  nature
 * ====================================================================== */
static L *drifting(LxParticles *p, const char *name, LxParticleShape k, float size, LxVec3 c, float rate, float fall) {
    L *l = shape(p, name, k, size, c, 1); l->rate = rate; lives(l, 7, 0.2f); where(l, LX_AREA_BOX, 3, 0.4f, 3); l->offset = lx_v3(0, 4, 0); go(l, fall, 14, 0, 0); l->direction = lx_v3(0, -1, 0); air(l, 0.32f, 1.3f, 0.4f); l->facing = LX_FACE_TUMBLE; l->spin = 0.2f; l->size_vary = 0.45f; l->wind = 1; l->floor = LX_FLOOR_NONE; fades(l, 0.06f, 0.08f); return l;
}
static void leaves(LxParticles *p) { L *a = drifting(p, "Orange Leaves", LX_PSHAPE_LEAF, 0.13f, C3(0.72f, 0.26f, 0.04f), 5, 0.6f); a->color_mid = C3(0.66f, 0.32f, 0.05f); L *b = drifting(p, "Yellow Leaves", LX_PSHAPE_LEAF, 0.11f, C3(0.78f, 0.52f, 0.07f), 4, 0.55f); LX_UNUSED(b); }
static void blossom(LxParticles *p) { L *l = drifting(p, "Petals", LX_PSHAPE_LEAF, 0.055f, C3(0.95f, 0.50f, 0.64f), 34, 0.45f); l->color_mid = C3(0.98f, 0.76f, 0.83f); }
static void feathers(LxParticles *p) { drifting(p, "Feathers", LX_PSHAPE_FEATHER, 0.2f, C3(0.92f, 0.92f, 0.9f), 5, 0.4f)->spin = 0.08f; }
static void snowfall(LxParticles *p) { L *l = drifting(p, "Snow", LX_PSHAPE_SNOWFLAKE, 0.022f, C3(0.95f, 0.97f, 1), 90, 0.6f); l->size_vary = 0.6f; L *g = drifting(p, "Fine Snow", LX_PSHAPE_COUNT - 1, 0.012f, C3(0.95f, 0.97f, 1), 1, 0.7f); g->look = LX_LOOK_GLOW; g->shape = 0; g->facing = LX_FACE_CAMERA; g->rate = 130; g->brightness = 0.8f; }
static void fireflies(LxParticles *p) { L *l = glow(p, "Fireflies", 0.022f, C3(0.75f, 1, 0.25f), 6); l->rate = 5; lives(l, 6, 0.3f); where(l, LX_AREA_BOX, 2, 0.6f, 2); l->offset = lx_v3(0, 0.8f, 0); go(l, 0.12f, 180, 0, 0); air(l, 0.5f, 0.9f, 0.5f); l->twinkle = 0.95f; fades(l, 0.15f, 0.2f); }
static void pollen(LxParticles *p) { L *l = glow(p, "Pollen", 0.010f, C3(1, 0.9f, 0.5f), 1.6f); l->rate = 40; lives(l, 6, 0.3f); where(l, LX_AREA_BOX, 2, 0.8f, 2); l->offset = lx_v3(0, 0.8f, 0); go(l, 0.1f, 60, 0, 0); air(l, 0.22f, 1.1f, 0.4f); l->wind = 0.8f; }
static void blizzard(LxParticles *p) {
    L *s = drifting(p, "Driven Snow", LX_PSHAPE_SQUARE, 0.012f, C3(0.95f, 0.97f, 1), 900, 9); s->direction = lx_v3(1, -0.28f, 0.1f); s->look = LX_LOOK_GLOW; s->shape = 0; s->facing = LX_FACE_CAMERA; s->brightness = 0.8f; lives(s, 1.5f, 0.2f); where(s, LX_AREA_BOX, 1, 2, 5); s->offset = lx_v3(-6, 2.8f, 0); s->stretch = 0.012f; air(s, 1.1f, 1.6f, 1);
    L *m = smoke(p, "White Wind", 16, 2.6f, 6, 1.0f, 2.2f, 0.16f, 0.95f); m->direction = lx_v3(1, -0.05f, 0); m->spread = 5; m->drag = 0; where(m, LX_AREA_BOX, 1, 1.5f, 5); m->offset = lx_v3(-8, 1.6f, 0); fades(m, 0.3f, 0.35f);
}
static void tornado(LxParticles *p) {
    L *f = smoke(p, "Funnel", 170, 4.4f, 2.4f, 0.24f, 1.5f, 0.6f, 0.30f); where(f, LX_AREA_RING, 0.22f, 0, 0.22f); f->spread = 0; f->drag = 0; f->swirl = 0.85f; f->pull = 9; f->turbulence = 0.25f; f->turbulence_size = 1.5f; f->wind = 0; one(f, C3(0.30f, 0.27f, 0.24f)); fades(f, 0.1f, 0.35f); f->speed_vary = 0.12f;
    L *d = smoke(p, "Dust At Its Foot", 34, 1.9f, 0.6f, 0.5f, 1.4f, 0.46f, 0.4f); where(d, LX_AREA_RING, 1.2f, 0, 1.2f); d->swirl = 0.7f; one(d, C3(0.42f, 0.34f, 0.26f)); d->wind = 0;
    L *c = chunks(p, "Things Caught Up", 1, 2.1f, 0, 0.07f, C3(0.2f, 0.16f, 0.12f)); c->burst = false; c->lasts = 0; c->rate = 16; lives(c, 3, 0.2f); c->gravity = 0; c->drag = 0; c->floor = LX_FLOOR_NONE; where(c, LX_AREA_RING, 0.7f, 0, 0.7f); c->swirl = 0.95f; c->pull = 3.4f; fades(c, 0, 0.1f);
}

/* ======================================================================
 *  sparks and machines
 * ====================================================================== */
static void grinder(LxParticles *p) { L *s = sparks(p, "Sparks", 1, 8.5f, 9, C3(1, 0.5f, 0.13f)); s->burst = false; s->lasts = 0; s->rate = 240; s->direction = lx_v3(0, 0.25f, 1); lives(s, 0.85f, 0.6f); s->size = 0.007f; s->speed_vary = 0.5f; lamp(p, C3(1, 0.6f, 0.25f), 3, 6, 0.8f, 0, false); }
static void welding(LxParticles *p) {
    L *g = glow(p, "Arc", 0.26f, C3(0.6f, 0.78f, 1), 9); g->rate = 30; lives(g, 0.08f, 0.5f); g->speed = 0; g->twinkle = 0.4f; g->size_vary = 0.6f; fades(g, 0, 0.3f);
    L *s = sparks(p, "Sparks", 1, 4.6f, 62, C3(1, 0.62f, 0.25f)); s->burst = false; s->lasts = 0; s->rate = 190; s->size = 0.006f; lives(s, 0.9f, 0.6f); s->bounce = 0.5f;
    L *m = smoke(p, "Smoke", 9, 2.4f, 0.55f, 0.03f, 0.32f, 0.2f, 0.6f); LX_UNUSED(m);
    lamp(p, C3(0.65f, 0.8f, 1), 13, 13, 1, 0.05f, false);
}
static void short_circuit(LxParticles *p) {
    L *b = bolts(p, "Arcs", 1, 0.42f, 0.10f, C3(0.55f, 0.75f, 1), 11); burst(b, 5, 0.16f); b->every = 1.3f;
    L *s = sparks(p, "Sparks", 34, 3.4f, 70, C3(1, 0.7f, 0.35f)); s->every = 1.3f; s->size = 0.006f; s->lasts = 0.14f;
    L *m = smoke(p, "Smoke", 1, 1.5f, 0.5f, 0.03f, 0.26f, 0.3f, 0.35f); burst(m, 5, 0.2f); m->every = 1.3f;
    L *g = flare(p, "Flash", 0.3f, C3(0.6f, 0.8f, 1), 5, 0.1f); g->every = 1.3f;
}
static void tesla(LxParticles *p) {
    L *b = bolts(p, "Big Arcs", 13, 1.9f, 0.36f, C3(0.62f, 0.42f, 1), 13); b->spread = 105;
    L *c = bolts(p, "Small Arcs", 34, 0.7f, 0.15f, C3(0.5f, 0.5f, 1), 8); c->spread = 130;
    still(glow(p, "Glow", 0.36f, C3(0.55f, 0.4f, 1), 1.3f), 0.4f);
    lamp(p, C3(0.6f, 0.5f, 1), 13, 11, 0.9f, 0, false);
}
static void thruster(LxParticles *p) {
    L *f = add(p, LX_LOOK_FLAME, "Exhaust"); f->rate = 150; lives(f, 0.34f, 0.2f); f->direction = lx_v3(0, 0, -1); go(f, 7.5f, 2, 0, 0); sizes(f, 0.15f, 0.05f, 0.15f); one(f, C3(0.18f, 0.44f, 1)); f->detail = 0.15f; f->brightness = 0.5f; f->rate = 330; f->stretch = 0.035f; fades(f, 0.04f, 0.85f); f->local = true;
    L *c = add(p, LX_LOOK_FLAME, "White Core"); c->rate = 120; lives(c, 0.15f, 0.2f); c->direction = lx_v3(0, 0, -1); go(c, 7, 1, 0, 0); sizes(c, 0.09f, 0.03f, 0.1f); c->rate = 260; c->stretch = 0.02f; c->brightness = 0.6f; one(c, C3(0.8f, 0.85f, 1)); c->detail = 0.05f; c->local = true;
    L *h = add(p, LX_LOOK_HAZE, "Heat"); h->rate = 16; lives(h, 0.6f, 0.2f); h->direction = lx_v3(0, 0, -1); go(h, 5, 5, 0, 0); sizes(h, 0.2f, 0.55f, 0.2f); h->opacity = 0.8f; fades(h, 0.2f, 0.7f);
    L *s = sparks(p, "Sparks", 1, 9, 6, C3(0.5f, 0.75f, 1)); s->burst = false; s->lasts = 0; s->rate = 34; s->direction = lx_v3(0, 0, -1); s->gravity = 0; lives(s, 0.45f, 0.4f); s->size = 0.006f; s->floor = LX_FLOOR_NONE;
    lamp(p, C3(0.4f, 0.65f, 1), 10, 9, 0.25f, 0, false);
}
static void laser(LxParticles *p) {
    L *b = still(bolts(p, "Beam", 1, 6, 0.34f, C3(1, 0.06f, 0.04f), 3.2f), 0.6f); b->direction = lx_v3(0, 0, 1); b->spread = 0; b->detail = 0; b->local = true; b->stretch = 6;
    L *g = glow(p, "Hot Spot", 0.18f, C3(1, 0.2f, 0.1f), 5); g->rate = 24; lives(g, 0.1f, 0.4f); g->speed = 0; g->offset = lx_v3(0, 0, 6); fades(g, 0, 0.4f);
    L *s = sparks(p, "Sparks", 1, 3, 70, C3(1, 0.4f, 0.15f)); s->burst = false; s->lasts = 0; s->rate = 60; s->direction = lx_v3(0, 0.2f, -1); s->offset = lx_v3(0, 0, 6); s->size = 0.006f; lives(s, 0.6f, 0.5f);
    L *m = smoke(p, "Smoke", 7, 1.5f, 0.5f, 0.03f, 0.26f, 0.26f, 0.4f); m->offset = lx_v3(0, 0, 6);
    lamp(p, C3(1, 0.15f, 0.08f), 3, 6, 0.2f, 0, false);
}
static void hologram(LxParticles *p) {
    L *q = shape(p, "Pixels", LX_PSHAPE_SQUARE, 0.011f, C3(0.25f, 0.85f, 1), 2.4f); q->rate = 260; lives(q, 1.3f, 0.4f); where(q, LX_AREA_BOX, 0.4f, 0.02f, 0.4f); go(q, 0.75f, 0, 0, 0); q->twinkle = 0.7f; q->size_vary = 0.6f;
    L *r = shape(p, "Scan Rings", LX_PSHAPE_RING, 0.5f, C3(0.25f, 0.8f, 1), 1.6f); r->rate = 1.3f; lives(r, 1.5f, 0); r->facing = LX_FACE_FLAT; go(r, 0.7f, 0, 0, 0); r->speed_vary = 0; sizes(r, 0.5f, 0.5f, 0); fades(r, 0.1f, 0.5f);
    L *c = still(shape(p, "Base", LX_PSHAPE_RUNE, 0.55f, C3(0.2f, 0.75f, 1), 1.8f), 2); c->facing = LX_FACE_FLAT; c->offset = lx_v3(0, 0.02f, 0);
    lamp(p, C3(0.25f, 0.8f, 1), 1.6f, 4, 0.15f, 0.3f, false);
}

/* ======================================================================
 *  celebration
 * ====================================================================== */
static void treasure(LxParticles *p) {
    L *s = shape(p, "Glints", LX_PSHAPE_STAR, 0.12f, C3(1, 0.85f, 0.4f), 5); s->rate = 5; where(s, LX_AREA_BOX, 0.4f, 0.12f, 0.3f); s->offset = lx_v3(0, 0.2f, 0); s->speed = 0; lives(s, 0.8f, 0.3f); fades(s, 0.4f, 0.5f); s->spin = 0.08f; s->size_vary = 0.6f;
    L *g = glow(p, "Gold Dust", 0.010f, C3(1, 0.75f, 0.25f), 5); g->rate = 26; lives(g, 1.6f, 0.4f); where(g, LX_AREA_BOX, 0.4f, 0.05f, 0.3f); g->speed = 0.35f; g->twinkle = 0.7f;
}
static void confetti(LxParticles *p) {
    static const float C[4][3] = {{0.95f, 0.12f, 0.2f}, {0.1f, 0.45f, 0.95f}, {0.98f, 0.75f, 0.05f}, {0.15f, 0.75f, 0.3f}};
    static const char *N[4] = {"Red", "Blue", "Yellow", "Green"};
    for (int i = 0; i < 4; i++) {
        L *l = shape(p, N[i], LX_PSHAPE_SQUARE, 0.045f, C3(C[i][0], C[i][1], C[i][2]), 1); burst(l, 60, 0.05f); lives(l, 4.2f, 0.2f); go(l, 9, 24, 3, 2.1f); l->speed_vary = 0.6f; l->facing = LX_FACE_TUMBLE; l->spin = 1.3f; air(l, 0.4f, 0.7f, 0.6f); l->size_vary = 0.4f; fades(l, 0, 0.12f); l->wind = 1; l->floor = LX_FLOOR_BOUNCE; l->bounce = 0;
    }
}
static void sparkler(LxParticles *p) {
    L *s = sparks(p, "Sparks", 1, 1.9f, 180, C3(1, 0.8f, 0.45f)); s->burst = false; s->lasts = 0; s->rate = 300; lives(s, 0.34f, 0.6f); s->size = 0.0045f; s->gravity = 2; s->drag = 3; s->floor = LX_FLOOR_NONE;
    L *t = shape(p, "Bursts", LX_PSHAPE_STAR, 0.07f, C3(1, 0.88f, 0.6f), 5); t->rate = 60; lives(t, 0.14f, 0.5f); go(t, 1.6f, 180, 0, 3); t->size_vary = 0.7f; fades(t, 0, 0.5f);
    L *g = glow(p, "Burning Tip", 0.13f, C3(1, 0.75f, 0.4f), 5); g->rate = 24; lives(g, 0.1f, 0.4f); g->speed = 0; fades(g, 0, 0.4f);
    lamp(p, C3(1, 0.75f, 0.42f), 4, 7, 0.7f, 0, false);
}
static void firework_fountain(LxParticles *p) {
    L *s = sparks(p, "Gold Rain", 1, 5.6f, 13, C3(1, 0.62f, 0.2f)); s->burst = false; s->lasts = 0; s->rate = 420; lives(s, 1.3f, 0.4f); s->size = 0.009f; s->speed_vary = 0.35f; s->twinkle = 0.3f;
    L *t = shape(p, "Crackle", LX_PSHAPE_STAR, 0.08f, C3(1, 0.95f, 0.85f), 6); t->rate = 80; lives(t, 0.12f, 0.4f); t->speed = 0; where(t, LX_AREA_SPHERE, 0.5f, 0.6f, 0.5f); t->offset = lx_v3(0, 1.4f, 0); t->size_vary = 0.7f; fades(t, 0, 0.4f);
    L *m = smoke(p, "Smoke", 11, 3, 1.2f, 0.12f, 0.8f, 0.2f, 0.6f); LX_UNUSED(m);
    lamp(p, C3(1, 0.68f, 0.3f), 14, 13, 0.5f, 0.5f, false);
}
static void firework(LxParticles *p) {
    L *r = sparks(p, "Rocket", 1, 15, 5, C3(1, 0.75f, 0.4f)); r->lasts = 0; lives(r, 1.35f, 0); r->speed_vary = 0.1f; r->gravity = 6; r->drag = 0; r->size = 0.03f; r->size_end = 0.03f; r->floor = LX_FLOOR_NONE; r->every = 2.6f; fades(r, 0, 0.05f);
    L *t = sparks(p, "Rocket Trail", 1, 0.5f, 180, C3(1, 0.6f, 0.2f)); t->burst = false; t->lasts = 0; t->from = LX_FROM_TRAIL; t->from_layer = 0; t->rate = 160; lives(t, 0.7f, 0.5f); t->gravity = 1.5f; t->size = 0.008f; t->floor = LX_FLOOR_NONE;
    L *s = sparks(p, "Stars", 90, 8.5f, 180, C3(1, 0.15f, 0.3f)); s->burst = false; s->from = LX_FROM_END; s->from_layer = 0; lives(s, 1.7f, 0.25f); s->speed_vary = 0.12f; s->gravity = 2.2f; s->drag = 1.7f; s->size = 0.07f; s->size_end = 0.03f; s->brightness = 13; s->floor = LX_FLOOR_NONE; s->color = C3(1, 0.8f, 0.8f);
    L *c = glow(p, "Star Trails", 0.055f, C3(1, 0.22f, 0.28f), 3.5f); c->from = LX_FROM_TRAIL; c->from_layer = 2; c->rate = 6500; lives(c, 0.75f, 0.4f); c->speed = 0; c->gravity = 0.6f; c->size_end = 0.004f; c->twinkle = 0.6f; fades(c, 0, 0.8f);
    L *f = glow(p, "Flash", 2.4f, C3(1, 0.6f, 0.6f), 4); f->from = LX_FROM_END; f->from_layer = 0; f->count = 1; lives(f, 0.22f, 0); f->speed = 0; f->size_vary = 0; fades(f, 0, 1);
    L *m = smoke(p, "Smoke", 1, 3, 1.4f, 0.4f, 1.7f, 0.12f, 0.5f); m->from = LX_FROM_END; m->from_layer = 0; m->count = 10; m->spread = 180; m->drag = 2;
}

/* ====================================================================== */
typedef struct Preset { const char *name, *group, *about; void (*make)(LxParticles *); float metres, seconds; } Preset;   /* the last two: how to take its picture */
#define G_BASIC "Basics"
#define G_FIRE "Fire"
#define G_SMOKE "Smoke & Air"
#define G_BOOM "Explosions"
#define G_WATER "Water"
#define G_GORE "Blood & Goo"
#define G_MAGIC "Magic"
#define G_NATURE "Nature"
#define G_TECH "Sparks & Machines"
#define G_PARTY "Celebration"
static const Preset PRESETS[] = {
    {"Glowing Dot", G_BASIC, "One soft light. The simplest effect there is.", glowing_dot, 1, 1},
    {"Puff", G_BASIC, "A little cloud that pops out and fades.", puff, 2, 0.6},
    {"Sparkle", G_BASIC, "Stars twinkling around a spot.", sparkle, 1.3, 1},
    {"Dust Motes", G_BASIC, "Specks drifting in the light.", dust_motes, 2.4, 5},
    {"Bubbles", G_BASIC, "Soap bubbles floating up.", bubbles, 2.2, 3},
    {"Hearts", G_BASIC, "Hearts rising and growing.", hearts, 2, 2},
    {"Rings", G_BASIC, "Rings spreading over the ground.", rings, 2.6, 2},
    {"Plus Signs", G_BASIC, "Plus signs floating up.", plus_signs, 1.8, 2},
    {"Pixels", G_BASIC, "Little squares rising and shrinking.", pixels, 1.8, 2},
    {"Drip", G_BASIC, "A drop falling and splashing.", drip, 2, 2.6},

    {"Embers", G_FIRE, "Glowing specks carried up by hot air.", embers_only, 2.4, 3},
    {"Candle", G_FIRE, "One calm little flame.", candle, 0.36, 2},
    {"Gas Flame", G_FIRE, "A blue ring, like a stove.", gas_flame, 0.6, 2},
    {"Fire Ring", G_FIRE, "A circle of low flames.", fire_ring, 4.2, 2},
    {"Match", G_FIRE, "Strikes, burns, goes out and smokes.", match, 0.45, 2},
    {"Torch", G_FIRE, "For walls and hands. Lights up what's around it.", torch, 1.1, 3},
    {"Brazier", G_FIRE, "Glowing coals with low flames.", brazier, 1.7, 3},
    {"Cursed Flame", G_FIRE, "Green witch fire.", cursed_flame, 2.2, 3},
    {"Engulfed", G_FIRE, "Someone or something wrapped in fire.", engulfed, 3.4, 3},
    {"Flamethrower", G_FIRE, "A roaring jet of fire, pointing forward.", flamethrower, 9, 2.5},
    {"Campfire", G_FIRE, "Logs would look good under this one.", campfire, 2.4, 4},
    {"Lava", G_FIRE, "A simmering, spitting pool.", lava, 3.4, 3},
    {"Bonfire", G_FIRE, "Taller than a person, throwing embers.", bonfire, 6.5, 4},
    {"House Fire", G_FIRE, "A wall of flame under black smoke.", house_fire, 10, 6},

    {"Incense", G_SMOKE, "One thin curling thread.", incense, 1.3, 5},
    {"Hot Food", G_SMOKE, "Gentle steam from a plate or a cup.", food_steam, 0.8, 3},
    {"Chimney", G_SMOKE, "Soft grey smoke that drifts with the wind.", chimney, 6, 8},
    {"Heat Haze", G_SMOKE, "Hot air that makes the view shimmer.", heat_haze, 3, 3},
    {"Ground Fog", G_SMOKE, "Low fog creeping over the floor.", ground_fog, 8, 10},
    {"Footstep Dust", G_SMOKE, "A tiny kick of dust.", footstep, 0.9, 0.25},
    {"Black Smoke", G_SMOKE, "Thick, oily and dark.", black_smoke, 12, 8},
    {"Steam Vent", G_SMOKE, "A hissing jet of steam.", steam_vent, 5, 3},
    {"Dust Cloud", G_SMOKE, "Something heavy landed here.", dust_cloud, 4.5, 0.6},
    {"Smoke Bomb", G_SMOKE, "Fizzes, then hides everything.", smoke_bomb, 6, 3},
    {"Toxic Gas", G_SMOKE, "Sick green gas with bubbles.", toxic_gas, 5, 5},
    {"Sandstorm", G_SMOKE, "Sand driven sideways by the wind.", sandstorm, 9, 4},

    {"Shock Wave", G_BOOM, "A ring of force over the ground.", shock_wave, 9, 0.22},
    {"Bullet Impact", G_BOOM, "Sparks, chips and a puff.", bullet_impact, 1.8, 0.16},
    {"Debris Burst", G_BOOM, "Something breaks to pieces.", debris_burst, 5, 0.35},
    {"Muzzle Flash", G_BOOM, "For the end of a gun, pointing forward.", muzzle_flash, 1.2, 0.025},
    {"Small Explosion", G_BOOM, "A quick pop of fire.", small_explosion, 3.4, 0.17},
    {"Mine Blast", G_BOOM, "Throws up a column of earth.", mine_blast, 9, 0.6},
    {"Burning Wreck", G_BOOM, "Fire that crackles and pops, under thick smoke.", burning_wreck, 8, 6},
    {"Fuel Explosion", G_BOOM, "Rolling fire that leaves the ground burning.", fuel_explosion, 13, 0.6},
    {"Grenade", G_BOOM, "A hard bang with dirt and sparks.", grenade, 8, 0.2},
    {"Mushroom Cloud", G_BOOM, "Enormous. Look at it from far away.", mushroom, 70, 4.2},
    {"Big Explosion", G_BOOM, "Every layer: fire cloud, burning pieces with trails, dust, shock wave.", big_explosion, 17, 0.32},

    {"Rain Splashes", G_WATER, "Rings and drops where rain lands.", rain_splash, 3, 2},
    {"Garden Hose", G_WATER, "A clean stream, pointing forward.", hose, 9, 3},
    {"Sprinkler", G_WATER, "Water thrown all around.", sprinkler, 5.5, 3},
    {"Splash", G_WATER, "Something dropped into water.", splash, 2, 0.24},
    {"Fountain", G_WATER, "A jet that falls back in sheets.", fountain, 4, 3},
    {"Burst Pipe", G_WATER, "Water forced out hard.", burst_pipe, 9, 3},
    {"Waterfall", G_WATER, "Four metres of falling water and mist.", waterfall, 6, 3},
    {"Sea Spray", G_WATER, "Waves breaking on rocks, again and again.", sea_spray, 5.5, 0.6},
    {"Geyser", G_WATER, "Boiling water and steam, high in the air.", geyser, 17, 3.5},
    {"Big Splash", G_WATER, "Something heavy hit the water.", big_splash, 7, 0.5},

    {"Blood Drip", G_GORE, "Slow drops that leave spots.", blood_drip, 2, 2.6},
    {"Oil Leak", G_GORE, "A thin black stream.", oil_leak, 1.8, 3},
    {"Slime Drip", G_GORE, "Slow green goo.", slime_drip, 2, 3},
    {"Blood Hit", G_GORE, "A quick hit, for a bullet or a blade.", blood_hit, 2.4, 0.2},
    {"Blood Artery", G_GORE, "Pumps with the heartbeat.", artery, 3, 2},
    {"Blood Spray", G_GORE, "A long wet arc that spatters the floor.", blood_spray, 3.6, 0.45},
    {"Acid Spit", G_GORE, "Glowing acid that leaves fumes.", acid_spit, 5, 0.55},
    {"Slime Burst", G_GORE, "A slime pops.", slime_burst, 3.4, 0.3},
    {"Blood Explosion", G_GORE, "Splatter in every direction, with red mist.", blood_explosion, 4.5, 0.25},

    {"Fairy Dust", G_MAGIC, "Glitter from something flying about.", fairy_dust, 2.6, 3},
    {"Rising Lights", G_MAGIC, "Soft lights drifting upwards.", rising_lights, 3.4, 3},
    {"Twirling Lights", G_MAGIC, "Lights circling both ways.", twirling_lights, 1.9, 2},
    {"Magic Spiral", G_MAGIC, "Three lights climbing a spiral.", magic_spiral, 3, 2.4},
    {"Rune Circle", G_MAGIC, "A turning circle of signs on the ground.", rune_circle, 3.2, 4},
    {"Healing", G_MAGIC, "A green circle with rising plus signs.", healing, 2.6, 3},
    {"Magic Shield", G_MAGIC, "A shining bubble around someone.", magic_shield, 3.2, 3},
    {"Poison Spell", G_MAGIC, "A bubbling green cloud.", poison_spell, 3, 3},
    {"Frost Breath", G_MAGIC, "Freezing mist and snowflakes, pointing forward.", frost_breath, 6, 2},
    {"Soul Drain", G_MAGIC, "Souls with trails, sucked into one point.", soul_drain, 4, 3},
    {"Dark Magic", G_MAGIC, "Shadow and violet fire.", dark_magic, 2.6, 3},
    {"Portal", G_MAGIC, "A whirlpool of light that bends the view.", portal, 3.6, 4},
    {"Electric Orb", G_MAGIC, "A ball of crackling lightning.", electric_orb, 1.5, 2},
    {"Arcane Orb", G_MAGIC, "A glowing heart with lights orbiting it.", arcane_orb, 1.8, 2.5},
    {"Fireball", G_MAGIC, "Move the object: it leaves a burning tail.", fireball_spell, 1.3, 2},
    {"Teleport", G_MAGIC, "A fast spiral, pixels, and a flash.", teleport, 3, 0.9},
    {"Level Up", G_MAGIC, "A pillar of light with rings and stars.", level_up, 3.6, 0.7},
    {"Holy Light", G_MAGIC, "A beam from above, with falling feathers.", holy_light, 5, 4},
    {"Fire Tornado", G_MAGIC, "A spinning column of fire.", fire_tornado, 7, 4},
    {"Magic Burst", G_MAGIC, "A spell hitting something.", magic_burst, 4, 0.22},
    {"Ice Blast", G_MAGIC, "Shattering ice and freezing mist.", ice_blast, 4, 0.25},
    {"Lightning Strike", G_MAGIC, "Out of the sky, with sparks and smoke.", lightning, 10, 0.07},
    {"Summoning", G_MAGIC, "A red circle with fire, smoke and lightning.", summoning, 4.6, 4},
    {"Black Hole", G_MAGIC, "Light spinning into the dark.", black_hole, 3.6, 4},
    {"Meteor", G_MAGIC, "Falls burning out of the sky and explodes.", meteor, 14, 0.72},

    {"Cherry Blossom", G_NATURE, "Pink petals on the wind.", blossom, 5, 6},
    {"Fireflies", G_NATURE, "Little lights that come and go.", fireflies, 3.6, 6},
    {"Falling Leaves", G_NATURE, "Autumn leaves tumbling down.", leaves, 5, 6},
    {"Tornado", G_NATURE, "A dark funnel picking things up.", tornado, 12, 6},

    {"Grinder Sparks", G_TECH, "A stream of sparks that bounce.", grinder, 3.6, 2},
    {"Welding", G_TECH, "A blinding arc and flying sparks.", welding, 1.8, 2},
    {"Hologram", G_TECH, "Blue pixels and scan rings.", hologram, 1.7, 3},
    {"Thruster", G_TECH, "A clean blue engine flame, pointing back.", thruster, 3.4, 2},

    {"Confetti", G_PARTY, "Four colours of paper, thrown up high.", confetti, 8, 0.75},
    {"Firework", G_PARTY, "A rocket that bursts into stars with trails.", firework, 25, 2.05},

    /* and more of nature, machines and parties */
    {"Snowfall", G_NATURE, "Quiet snow.", snowfall, 5, 6},
    {"Feathers", G_NATURE, "A few feathers floating down.", feathers, 5, 6},
    {"Pollen", G_NATURE, "Golden specks in a meadow.", pollen, 4, 6},
    {"Blizzard", G_NATURE, "Snow driven hard by the wind.", blizzard, 9, 4},
    {"Short Circuit", G_TECH, "Crackles now and then, with smoke.", short_circuit, 1.4, 1.38},
    {"Tesla Coil", G_TECH, "Violet lightning in every direction.", tesla, 4, 2},
    {"Laser", G_TECH, "A burning red beam, pointing forward.", laser, 8, 2},
    {"Treasure", G_PARTY, "Gold glinting in a chest.", treasure, 1.3, 2},
    {"Sparkler", G_PARTY, "The hand-held kind.", sparkler, 1.2, 2},
    {"Fountain Firework", G_PARTY, "Gold rain with crackling stars.", firework_fountain, 4, 3},
};
enum { PRESET_COUNT = sizeof PRESETS / sizeof PRESETS[0] };

int lx_particle_preset_count(void) { return PRESET_COUNT; }
const char *lx_particle_preset_name(int i) { return i >= 0 && i < PRESET_COUNT ? PRESETS[i].name : ""; }
const char *lx_particle_preset_group(int i) { return i >= 0 && i < PRESET_COUNT ? PRESETS[i].group : ""; }
const char *lx_particle_preset_about(int i) { return i >= 0 && i < PRESET_COUNT ? PRESETS[i].about : ""; }

bool lx_particle_preset_build(int i, LxParticles *p) {
    if (i < 0 || i >= PRESET_COUNT) return false;
    p->size = p->amount = p->speed = p->brightness = 1;
    p->tint = lx_v3(1, 1, 1);
    p->light_color = lx_v3(1, 1, 1);
    p->light_intensity = 5;
    p->light_range = 8;
    p->stop_time = -1;
    p->play_on_start = true;
    PRESETS[i].make(p);
    return p->count > 0;
}

void lx_particle_preset_picture(int i, float *metres, float *seconds) {
    bool ok = i >= 0 && i < PRESET_COUNT;
    *metres = ok ? PRESETS[i].metres : 2;
    *seconds = ok ? PRESETS[i].seconds : 1;
}

/* how high above the ground it belongs (a fraction of what its picture shows): 0 stands on the ground */
float lx_particle_preset_lift(int i) {
    static const char *const AIR[] = {"Glowing Dot", "Sparkle", "Dust Motes", "Fairy Dust", "Electric Orb", "Arcane Orb", "Soul Drain", "Black Hole", "Fireball",
        "Welding", "Sparkler", "Twirling Lights", "Blood Hit", "Blood Artery", "Blood Spray", "Blood Explosion", "Slime Burst", "Oil Leak", "Muzzle Flash", "Flamethrower",
        "Frost Breath", "Thruster", "Laser", "Grinder Sparks", "Garden Hose", "Burst Pipe", "Acid Spit", "Tesla Coil", "Short Circuit", "Magic Burst"};
    const char *n = lx_particle_preset_name(i);
    for (size_t k = 0; k < sizeof AIR / sizeof AIR[0]; k++) if (!strcmp(n, AIR[k])) return !strcmp(n, "Garden Hose") || !strcmp(n, "Burst Pipe") || !strcmp(n, "Oil Leak") ? 0.12f : 0.36f;
    return 0;
}
/* which way it points: 1 forwards, -1 backwards, 0 up or all round */
int lx_particle_preset_aims(int i) {
    static const char *const F[] = {"Blood Hit", "Blood Artery", "Blood Spray", "Muzzle Flash", "Flamethrower", "Frost Breath", "Laser", "Grinder Sparks", "Garden Hose", "Burst Pipe", "Acid Spit"};
    const char *n = lx_particle_preset_name(i);
    if (!strcmp(n, "Thruster")) return -1;
    for (size_t k = 0; k < sizeof F / sizeof F[0]; k++) if (!strcmp(n, F[k])) return 1;
    return 0;
}
