/* Particle Systems: the component, its clock and its settings.
 *
 * No particle is ever stored. Each one's birth, place, speed and looks follow from its number and the effect's time,
 * and the vertex shader works them out (shaders/fx_motion.glsl). What happens here is the little that's left: the
 * clock, where a moving effect has been (so what it left behind stays put), the floor under it, and its light. */
#include "../lx_internal.h"
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* ======================================================================
 *  the settings table
 * ====================================================================== */
#define O(f) offsetof(LxParticleLayer, f)
#define F(k, l, f, lo, hi, st, g, tip) {k, l, tip, LX_PF_FLOAT, O(f), lo, hi, st, g, NULL}
#define I(k, l, f, n, g, opt, tip) {k, l, tip, LX_PF_INT, O(f), 0, (n) - 1, 1, g, opt}
#define B(k, l, f, g, tip) {k, l, tip, LX_PF_BOOL, O(f), 0, 1, 1, g, NULL}
#define V(k, l, f, lo, hi, st, g, tip) {k, l, tip, LX_PF_VEC3, O(f), lo, hi, st, g, NULL}
#define C(k, l, f, g, tip) {k, l, tip, LX_PF_COLOR, O(f), 0, 1, 0.01f, g, NULL}
const LxParticleField LX_PARTICLE_FIELDS[] = {
    B("burst", "All At Once", burst, 0, "On: a burst, everything together. Off: a steady stream."),
    F("rate", "Per Second", rate, 0, 16000, 1, 0, "How many new ones appear every second."),
    F("count", "How Many", count, 1, 5000, 1, 0, "How many appear in one burst."),
    F("every", "Again Every (s)", every, 0, 600, 0.1f, 0, "The burst repeats every so many seconds. 0 = just once."),
    F("delay", "Starts After (s)", delay, 0, 600, 0.05f, 0, "This layer waits so long before it begins."),
    F("lasts", "Lasts (s)", lasts, 0, 600, 0.05f, 0, "A stream stops after so long (0 = it never stops). A burst is spread over so long."),
    F("life", "Life (s)", life, 0.05f, 60, 0.05f, 0, "How long each one lives."),
    F("life_vary", "Life Variety", life_vary, 0, 1, 0.01f, 0, "0 = all live equally long. 1 = some die almost at once."),
    I("from", "Comes From", from, LX_FROM_COUNT, 0, "This Object|Trail Of A Layer|End Of A Layer",
      "This Object: they appear where the effect is. Trail: another layer's particles leave these behind. End: they burst out where another layer's particles die."),
    I("from_layer", "That Layer", from_layer, LX_PARTICLE_LAYERS, 0, "1|2|3|4|5|6|7|8", "Which layer they trail behind or burst out of."),

    I("area", "Area", area, LX_AREA_COUNT, 1, "Point|Disc|Ball|Box|Ring", "The shape they appear in."),
    V("area_size", "Area Size", area_size, 0, 500, 0.02f, 1, "How big that shape is, in metres from its middle."),
    B("shell", "Only On Its Surface", shell, 1, "They appear on the outside of the shape, not inside it."),
    V("offset", "Offset", offset, -500, 500, 0.02f, 1, "Moves this layer away from the object's middle."),
    I("path", "Source Travels", path, LX_PATH_COUNT, 1, "Stays Put|In A Circle|Up A Spiral|Figure Of Eight|Wanders", "The spot they appear at moves along a path: twirling lights and magic swirls."),
    F("path_radius", "Path Size (m)", path_radius, 0, 100, 0.02f, 1, "How wide the path is."),
    F("path_speed", "Turns Per Second", path_speed, -20, 20, 0.05f, 1, "How fast the source travels round. Negative goes the other way."),
    F("path_height", "Path Height (m)", path_height, -100, 100, 0.05f, 1, "How far up the path climbs before it starts again."),
    I("path_arms", "Arms", path_arms, 9, 1, "1|1|2|3|4|5|6|7|8", "How many sources go round at once."),
    B("local", "Moves With The Object", local, 1, "On: they stay attached when the object moves. Off: they're left behind in the world, like real smoke."),

    V("direction", "Direction", direction, -1, 1, 0.02f, 2, "Which way they set off (0 1 0 is up)."),
    F("speed", "Speed (m/s)", speed, 0, 200, 0.05f, 2, "How fast they set off."),
    F("speed_vary", "Speed Variety", speed_vary, 0, 1, 0.01f, 2, "0 = all equally fast. 1 = from standing still to full speed."),
    F("spread", "Spread (degrees)", spread, 0, 180, 0.5f, 2, "How far they stray from the direction. 180 = every way."),
    F("outward", "Outwards", outward, 0, 1, 0.01f, 2, "0 = along the direction. 1 = straight away from the middle."),
    F("gravity", "Falls (m/s2)", gravity, -50, 50, 0.1f, 2, "How hard they're pulled down: 9.8 is real gravity. Negative floats up, like heat."),
    F("drag", "Air Drag", drag, 0, 20, 0.05f, 2, "How quickly the air slows them down."),
    F("wind", "Wind", wind, 0, 2, 0.01f, 2, "How much the scene's wind carries them."),
    F("turbulence", "Turbulence", turbulence, 0, 20, 0.02f, 2, "Swirling air that pushes them about: what makes smoke and fire look alive."),
    F("turbulence_size", "Swirl Size (m)", turbulence_size, 0.01f, 50, 0.05f, 2, "How big the swirls of air are."),
    F("turbulence_speed", "Swirl Speed", turbulence_speed, 0, 20, 0.05f, 2, "How quickly the swirling air changes."),
    F("swirl", "Twirl (turns/s)", swirl, -20, 20, 0.02f, 2, "They turn around the middle as they go."),
    F("pull", "Ends Up At", pull, 0, 20, 0.02f, 2, "How far from the middle they end up: 1 = no change, 0 = sucked into the middle, 2 = twice as far out."),
    I("floor", "At The Floor", floor, LX_FLOOR_COUNT, 2, "Pass Through|Bounce|Splat|Vanish", "What happens when they reach the ground under the effect."),
    F("bounce", "Bounciness", bounce, 0, 1, 0.01f, 2, "How much speed each bounce keeps."),

    I("shape", "Shape", shape, LX_PSHAPE_COUNT, 3, "Star|Ring|Rune Circle|Snowflake|Leaf|Heart|Bubble|Plus|Square|Vortex|Feather|Crescent", "Which shape is drawn."),
    F("size", "Size (m)", size, 0.001f, 100, 0.01f, 3, "How big they are when they appear."),
    F("size_end", "Size At The End", size_end, 0, 100, 0.01f, 3, "How big they are when they die."),
    F("size_vary", "Size Variety", size_vary, 0, 1, 0.01f, 3, "0 = all the same size. 1 = some are tiny."),
    F("stretch", "Stretch", stretch, 0, 50, 0.005f, 3, "Drawn out along their flight. For lightning: how long the bolt is."),
    F("spin", "Spin (turns/s)", spin, -20, 20, 0.02f, 3, "How fast each one turns."),
    I("facing", "Faces", facing, LX_FACE_COUNT, 3, "The Camera|Flat On The Ground|Upright|Tumbles", "Which way each one is turned."),
    C("color", "Color", color, 3, "Their colour when they appear."),
    C("color_mid", "Color Halfway", color_mid, 3, "Their colour in the middle of their life."),
    C("color_end", "Color At The End", color_end, 3, "Their colour when they die."),
    F("brightness", "Brightness", brightness, 0, 200, 0.05f, 3, "How strongly they shine. Above 1 they glow."),
    F("opacity", "Opacity", opacity, 0, 1, 0.01f, 3, "How solid they are: 0 can't be seen."),
    F("fade_in", "Fade In", fade_in, 0, 1, 0.01f, 3, "The part of their life they take to appear."),
    F("fade_out", "Fade Out", fade_out, 0, 1, 0.01f, 3, "The part of their life they take to disappear."),
    F("twinkle", "Twinkle", twinkle, 0, 1, 0.01f, 3, "How much their brightness flickers."),
    F("detail", "Detail", detail, 0, 1, 0.01f, 3, "How torn and wispy they are. For liquid: how rippled. For lightning: how jagged."),
    F("inner_glow", "Fire Inside", inner_glow, 0, 20, 0.05f, 3, "Smoke that is still burning inside: fire glows through its cracks and dies down."),
};
const int LX_PARTICLE_FIELD_COUNT = (int)(sizeof LX_PARTICLE_FIELDS / sizeof LX_PARTICLE_FIELDS[0]);
#undef O
#undef F
#undef I
#undef B
#undef V
#undef C

const char *lx_particle_field_off(const LxParticles *p, int layer, const LxParticleField *f) {
    const LxParticleLayer *l = &p->layers[layer];
    const char *k = f->key;
    bool light = l->look == LX_LOOK_GLOW || l->look == LX_LOOK_SPARK || l->look == LX_LOOK_FLAME || l->look == LX_LOOK_BOLT;
#define IS(x) (!strcmp(k, x))
    if (l->from == LX_FROM_END) {
        if (IS("burst") || IS("rate") || IS("every") || IS("delay")) return "They burst out each time one of the other layer's particles dies";
    } else {
        if (IS("rate") && l->burst) return "Only for a steady stream: turn off All At Once";
        if ((IS("count") || IS("every")) && !l->burst) return "Only for bursts: turn on All At Once";
    }
    if (IS("burst") && l->from == LX_FROM_TRAIL) return "A trail is always a steady stream";
    if (IS("count") && l->from == LX_FROM_TRAIL) return "A trail is always a steady stream";
    if (IS("from_layer") && l->from == LX_FROM_SOURCE) return "Only when they come from another layer";
    if (IS("shell") && (l->area == LX_AREA_POINT || l->area == LX_AREA_RING)) return "This area has no inside";
    if (IS("area_size") && l->area == LX_AREA_POINT) return "A point has no size: choose another Area";
    if (l->path == LX_PATH_NONE && (IS("path_radius") || IS("path_speed") || IS("path_height") || IS("path_arms"))) return "Only when the source travels";
    if (IS("path_height") && l->path != LX_PATH_SPIRAL) return "Only a spiral climbs";
    if (IS("speed_vary") && l->speed <= 0) return "They have no speed: raise Speed";
    if ((IS("spread") || IS("direction")) && l->speed <= 0 && l->look != LX_LOOK_BOLT) return "They have no speed: raise Speed";
    if ((IS("turbulence_size") || IS("turbulence_speed")) && l->turbulence <= 0) return "Raise Turbulence first";
    if (IS("bounce") && l->floor != LX_FLOOR_BOUNCE) return "Only when they bounce at the floor";
    if (IS("shape") && l->look != LX_LOOK_SHAPE && l->look != LX_LOOK_HAZE) return "Only for layers that look like a Shape";
    if (IS("inner_glow") && l->look != LX_LOOK_SMOKE) return "Only for smoke";
    if (IS("facing") && (l->look != LX_LOOK_SHAPE && l->look != LX_LOOK_GLOW && l->look != LX_LOOK_HAZE)) return "This look turns itself";
    if (IS("spin") && (l->look == LX_LOOK_SPARK || l->look == LX_LOOK_LIQUID || l->look == LX_LOOK_BOLT)) return "It follows its flight";
    if (IS("detail") && (l->look == LX_LOOK_GLOW || l->look == LX_LOOK_SPARK || l->look == LX_LOOK_SHAPE)) return "Only for fire, smoke, liquid, debris, lightning and haze";
    if (IS("brightness") && (l->look == LX_LOOK_SMOKE || l->look == LX_LOOK_LIQUID || l->look == LX_LOOK_DEBRIS || l->look == LX_LOOK_HAZE))
        return "It doesn't shine by itself: the scene lights it";
    if (IS("opacity") && l->look == LX_LOOK_DEBRIS) return "Debris is solid";
    if (IS("stretch") && (l->look == LX_LOOK_SMOKE || l->look == LX_LOOK_DEBRIS || l->look == LX_LOOK_HAZE || l->look == LX_LOOK_SHAPE)) return "This look isn't stretched";
    if ((IS("color") || IS("color_mid") || IS("color_end")) && l->look == LX_LOOK_HAZE) return "Haze is see-through: it only bends the view";
    if (IS("twinkle") && !light && l->look != LX_LOOK_SHAPE) return "Only for things that shine";
#undef IS
    return NULL;
}

/* ======================================================================
 *  layers
 * ====================================================================== */
void lx_particle_layer_defaults(LxParticleLayer *l, LxParticleLook look) {
    static const char *NAMES[] = {"Glow", "Sparks", "Flames", "Smoke", "Liquid", "Debris", "Shapes", "Lightning", "Haze"};
    memset(l, 0, sizeof *l);
    if (look < 0 || look >= LX_LOOK_COUNT) look = LX_LOOK_GLOW;
    l->on = true;
    l->look = look;
    lx_strcpy(l->name, sizeof l->name, NAMES[look]);
    l->rate = 30;
    l->count = 30;
    l->life = 1;
    l->life_vary = 0.3f;
    l->area = LX_AREA_POINT;
    l->area_size = lx_v3(0.2f, 0.2f, 0.2f);
    l->path_radius = 0.5f;
    l->path_speed = 1;
    l->path_height = 1;
    l->path_arms = 1;
    l->direction = lx_v3(0, 1, 0);
    l->speed = 1;
    l->speed_vary = 0.3f;
    l->spread = 20;
    l->turbulence_size = 0.6f;
    l->turbulence_speed = 1;
    l->pull = 1;
    l->bounce = 0.4f;
    l->size = l->size_end = 0.1f;
    l->size_vary = 0.3f;
    l->color = l->color_mid = l->color_end = lx_v3(1, 1, 1);
    l->brightness = 1;
    l->opacity = 1;
    l->fade_in = 0.1f;
    l->fade_out = 0.4f;
    l->detail = 0.5f;
}

int lx_particle_add_layer(LxParticles *p, LxParticleLook look) {
    if (!p || p->count >= LX_PARTICLE_LAYERS) return -1;
    LxParticleLayer *l = &p->layers[p->count];
    lx_particle_layer_defaults(l, look);
    switch (look) {   /* something worth looking at straight away */
    case LX_LOOK_GLOW: l->brightness = 4; l->color = l->color_mid = lx_v3(1, 0.8f, 0.4f); l->color_end = lx_v3(1, 0.4f, 0.1f); break;
    case LX_LOOK_SPARK:
        l->speed = 4; l->spread = 35; l->gravity = 6; l->size = 0.012f; l->size_end = 0.004f; l->stretch = 0.03f; l->brightness = 12;
        l->color = lx_v3(1, 0.8f, 0.5f); l->color_mid = lx_v3(1, 0.5f, 0.15f); l->color_end = lx_v3(1, 0.2f, 0.03f); l->floor = LX_FLOOR_BOUNCE;
        break;
    case LX_LOOK_FLAME:
        l->rate = 45; l->life = 0.9f; l->area = LX_AREA_DISC; l->speed = 1.3f; l->spread = 8; l->gravity = -1.5f; l->turbulence = 0.5f; l->pull = 0.35f;
        l->size = 0.4f; l->size_end = 0.12f; l->color = l->color_mid = lx_v3(1, 0.42f, 0.09f); l->color_end = lx_v3(1, 0.3f, 0.05f); l->brightness = 1;
        break;
    case LX_LOOK_SMOKE:
        l->rate = 12; l->life = 4; l->speed = 0.7f; l->turbulence = 0.4f; l->size = 0.3f; l->size_end = 1.4f; l->opacity = 0.4f; l->spin = 0.05f; l->wind = 1;
        l->color = l->color_mid = l->color_end = lx_v3(0.35f, 0.35f, 0.37f); l->fade_out = 0.7f;
        break;
    case LX_LOOK_LIQUID:
        l->rate = 150; l->life = 1.6f; l->speed = 3.5f; l->spread = 12; l->gravity = 9.8f; l->size = 0.06f; l->size_end = 0.05f; l->stretch = 0.02f;
        l->color = l->color_mid = l->color_end = lx_v3(0.75f, 0.9f, 1); l->opacity = 0.12f; l->floor = LX_FLOOR_SPLAT;
        break;
    case LX_LOOK_DEBRIS:
        l->burst = true; l->count = 24; l->every = 2; l->speed = 4; l->spread = 50; l->gravity = 9.8f; l->life = 2; l->size = 0.06f; l->size_end = 0.06f; l->size_vary = 0.7f;
        l->spin = 1.5f; l->floor = LX_FLOOR_BOUNCE; l->color = l->color_mid = l->color_end = lx_v3(0.35f, 0.32f, 0.3f);
        break;
    case LX_LOOK_SHAPE: l->rate = 12; l->brightness = 3; l->size = l->size_end = 0.12f; l->color = l->color_mid = l->color_end = lx_v3(1, 0.85f, 0.4f); l->spin = 0.2f; break;
    case LX_LOOK_BOLT:
        l->rate = 10; l->life = 0.18f; l->speed = 0; l->spread = 60; l->size = 0.25f; l->size_end = 0.25f; l->stretch = 1.2f; l->brightness = 10;
        l->color = l->color_mid = l->color_end = lx_v3(0.5f, 0.7f, 1);
        break;
    case LX_LOOK_HAZE: l->rate = 10; l->size = 0.6f; l->size_end = 1; l->opacity = 0.5f; break;
    default: break;
    }
    return p->count++;
}

void lx_particle_remove_layer(LxParticles *p, int index) {
    if (!p || index < 0 || index >= p->count) return;
    memmove(&p->layers[index], &p->layers[index + 1], sizeof p->layers[0] * (size_t)(p->count - index - 1));
    p->count--;
    for (int i = 0; i < p->count; i++) {   /* layers that came from it stand on their own; the others keep their partner */
        LxParticleLayer *l = &p->layers[i];
        if (l->from == LX_FROM_SOURCE) continue;
        if (l->from_layer == index) l->from = LX_FROM_SOURCE;
        else if (l->from_layer > index) l->from_layer--;
    }
}

/* the layer this one comes from, or -1. Layers can hang off each other two deep (rocket, stars, their trails); a layer
 * that is switched off still counts, or its partner would have nowhere to be. */
static int parent_of(const LxParticles *p, int i) {
    const LxParticleLayer *l = &p->layers[i];
    if (l->from == LX_FROM_SOURCE || l->from_layer < 0 || l->from_layer >= p->count || l->from_layer == i) return -1;
    return l->from_layer;
}

/* when the last particle of a layer has died; -1 = never. depth guards against layers that hang off each other in a ring */
static float layer_end(const LxParticles *p, int i, int depth) {
    const LxParticleLayer *l = &p->layers[i];
    int up = depth < 3 ? parent_of(p, i) : -1;
    if (up >= 0) {
        float e = layer_end(p, up, depth + 1);
        if (e < 0) {
            if (l->from == LX_FROM_TRAIL && l->lasts > 0) return l->delay + l->lasts + l->life;
            return -1;
        }
        if (l->from == LX_FROM_TRAIL && l->lasts > 0) e = lx_minf(e, l->delay + l->lasts);
        return e + (l->from == LX_FROM_END ? l->lasts : 0) + l->life;
    }
    if (l->burst) return l->every > 0 ? -1 : l->delay + l->lasts + l->life;
    return l->lasts > 0 ? l->delay + l->lasts + l->life : -1;
}
static float longest_life(const LxParticles *p) {
    float m = 0.1f;
    for (int i = 0; i < p->count; i++) {
        float t = p->layers[i].life;
        for (int u = parent_of(p, i), g = 0; u >= 0 && g < 2; u = parent_of(p, u), g++) t += p->layers[u].life;
        m = lx_maxf(m, t);
    }
    return m;
}
float lx_particles_length(const LxParticles *p) {
    if (!p) return 0;
    if (p->repeat > 0) return 0;
    float end = 0;
    for (int i = 0; i < p->count; i++) {
        if (!p->layers[i].on) continue;
        float e = layer_end(p, i, 0);
        if (e < 0) return 0;
        end = lx_maxf(end, e);
    }
    if (p->light_on && p->light_life > 0) end = lx_maxf(end, p->light_life);
    return lx_maxf(end, 0.01f);
}

static float travel(const LxParticleLayer *l, float t) {   /* metres at most in t seconds */
    float k = l->drag, e = k > 1e-3f ? (1 - expf(-k * t)) / k : t;
    float g = k > 1e-3f ? (t - e) / k : 0.5f * t * t;
    float wind = l->wind * 20.0f;   /* a storm */
    return l->speed * e + fabsf(l->gravity) * g + wind * (k > 1e-3f ? t - e : 0) + l->turbulence * t / sqrtf(1 + t);
}
float lx_particle_layer_radius(const LxParticles *p, int i) {
    float r = 0;
    for (int g = 0; i >= 0 && g < 3; i = parent_of(p, i), g++) {
        const LxParticleLayer *l = &p->layers[i];
        float a = l->area == LX_AREA_POINT ? 0 : lx_len3(l->area_size);
        if (l->path != LX_PATH_NONE) a += l->path_radius * 1.5f + (l->path == LX_PATH_SPIRAL ? fabsf(l->path_height) : 0);
        a += travel(l, l->life);
        a *= lx_maxf(1, l->pull);
        float s = lx_maxf(l->size, l->size_end);
        r += a + lx_len3(l->offset) + (l->look == LX_LOOK_BOLT ? l->stretch + s : s * 1.5f);
    }
    return r * lx_maxf(p->size, 0.01f);
}

/* ======================================================================
 *  the component
 * ====================================================================== */
LxParticles *lx_get_particles(LxScene *s, LxEntity e) {
    LxEntityData *d = lx_entity_data(s, e);
    return d && (d->comps & LX_COMP_PARTICLES) ? d->fx : NULL;
}

LxParticles *lx_add_particles(LxScene *s, LxEntity e, const char *preset) {
    LxEntityData *d = lx_entity_data(s, e);
    if (!d) return NULL;
    if (!(d->comps & LX_COMP_PARTICLES)) {
        lx_particles_free(d);
        d->fx = lx_calloc(1, sizeof *d->fx);
        d->fx_run = lx_calloc(1, sizeof *d->fx_run);
        d->fx->stop_time = -1;
        d->fx->play_on_start = true;
        d->comps |= LX_COMP_PARTICLES;
        if (!preset) preset = "Campfire";
    }
    if (preset && !lx_particles_use_preset(d->fx, preset)) {
        LX_WARN("There's no particle preset called \"%s\"", preset);
        if (!d->fx->count) lx_particles_use_preset(d->fx, "Campfire");
    }
    return d->fx;
}

bool lx_particles_use_preset(LxParticles *p, const char *preset) {
    if (!p || !preset) return false;
    for (int i = 0; i < lx_particle_preset_count(); i++)
        if (!strcmp(lx_particle_preset_name(i), preset)) {
            LxParticles keep = *p;
            memset(p, 0, sizeof *p);
            if (!lx_particle_preset_build(i, p)) { *p = keep; return false; }
            lx_strcpy(p->preset, sizeof p->preset, preset);
            p->play_on_start = keep.play_on_start;
            p->playing = keep.playing;
            p->remove_when_done = keep.remove_when_done;
            p->stop_time = -1;
            return true;
        }
    return false;
}

void lx_particles_free(LxEntityData *d) {
    lx_free(d->fx);
    lx_free(d->fx_run);
    d->fx = NULL;
    d->fx_run = NULL;
}
void lx_particles_copy_component(LxEntityData *dst, const LxEntityData *src) {
    if (!src->fx || !(src->comps & LX_COMP_PARTICLES)) return;
    lx_particles_free(dst);
    dst->fx = lx_alloc(sizeof *dst->fx);
    *dst->fx = *src->fx;
    dst->fx->time = 0;
    dst->fx->stop_time = -1;
    dst->fx->remove_when_done = false;
    dst->fx->playing = false;
    dst->fx_run = lx_calloc(1, sizeof *dst->fx_run);
}

static void start(LxParticles *p, LxParticlesRun *r, bool playing) {
    memset(r, 0, sizeof *r);
    p->time = 0;
    p->stop_time = -1;
    p->playing = playing;
    r->floor_y = -1e9f;
}
void lx_particles_play(LxScene *s, LxEntity e) {
    LxEntityData *d = lx_entity_data(s, e);
    if (!lx_get_particles(s, e)) return;
    start(d->fx, d->fx_run, true);
    d->fx_run->was_active = true;
}
void lx_particles_stop(LxScene *s, LxEntity e, bool at_once) {
    LxParticles *p = lx_get_particles(s, e);
    if (!p || !p->playing) return;
    if (at_once) p->playing = false;
    else if (p->stop_time < 0) p->stop_time = p->time;
}
static bool finished(const LxParticles *p) {
    float len = lx_particles_length(p);
    if (len > 0 && p->time >= len) return true;
    return p->stop_time >= 0 && p->time >= p->stop_time + longest_life(p);
}
bool lx_particles_playing(LxScene *s, LxEntity e) {
    LxParticles *p = lx_get_particles(s, e);
    return p && p->playing && !finished(p);
}

LxEntity lx_spawn_effect(LxScene *s, const char *preset, LxVec3 position, float size) {
    if (!s) return 0;
    LxEntity e = lx_entity_create(s, preset && preset[0] ? preset : "Effect");
    LxParticles *p = lx_add_particles(s, e, preset && preset[0] ? preset : NULL);
    if (!p) return 0;
    lx_entity_set_position(s, e, position);
    if (size > 0) p->size = size;
    p->remove_when_done = true;
    p->repeat = 0;
    lx_particles_play(s, e);
    return e;
}

/* ======================================================================
 *  running
 * ====================================================================== */
static void remember_place(LxScene *s, LxEntity e, LxEntityData *d) {
    LxParticles *p = d->fx;
    LxParticlesRun *r = d->fx_run;
    LxVec3 pos = lx_v3(d->world.m[12], d->world.m[13], d->world.m[14]);
    LxQuat q = lx_entity_world_rotation(s, e);
    if (!r->ready || p->time < r->hist_t) {
        r->ready = true;
        r->hist_dt = lx_clampf(longest_life(p) / (LX_PFX_HIST - 3), 1.0f / 60.0f, 0.5f);
        r->hist_t = p->time;
        for (int i = 0; i < LX_PFX_HIST; i++) { r->pos[i] = pos; r->rot[i] = q; }
        r->moved = false;
        return;
    }
    int steps = 0;
    LxVec3 from = r->pos[0];
    LxQuat qf = r->rot[0];
    float gap = p->time - r->hist_t;
    int want = (int)(gap / r->hist_dt);
    while (p->time - r->hist_t >= r->hist_dt && steps < LX_PFX_HIST) {   /* a long frame fills in several places along the way */
        steps++;
        float k = want > 0 ? (float)steps / (float)want : 1;
        memmove(&r->pos[1], &r->pos[0], sizeof r->pos[0] * (LX_PFX_HIST - 1));
        memmove(&r->rot[1], &r->rot[0], sizeof r->rot[0] * (LX_PFX_HIST - 1));
        r->pos[0] = lx_lerp3(from, pos, k > 1 ? 1 : k);
        r->rot[0] = k >= 1 ? q : lx_quat_slerp(qf, q, k);
        r->hist_t += r->hist_dt;
    }
    if (steps >= LX_PFX_HIST) r->hist_t = p->time;
    r->moved = false;
    for (int i = 0; i < LX_PFX_HIST && !r->moved; i++) {
        float dq = fabsf(q.x * r->rot[i].x + q.y * r->rot[i].y + q.z * r->rot[i].z + q.w * r->rot[i].w);
        if (lx_len3sq(lx_sub3(pos, r->pos[i])) > 1e-6f || dq < 0.99999f) r->moved = true;
    }
}

static void find_floor(LxScene *s, LxEntity e, LxEntityData *d) {
    LxParticles *p = d->fx;
    LxParticlesRun *r = d->fx_run;
    bool wants = false;
    for (int i = 0; i < p->count; i++) if (p->layers[i].on && p->layers[i].floor != LX_FLOOR_NONE) wants = true;
    if (!wants) return;
    LxVec3 at = lx_v3(d->world.m[12], d->world.m[13], d->world.m[14]);
    double now = lx_time();
    if (r->floor_checked > 0 && now - r->floor_checked < 0.4 && lx_len3sq(lx_sub3(at, r->floor_at)) < 0.0004f) return;
    if (r->floor_checked > 0 && now - r->floor_checked < 0.03) return;
    r->floor_checked = now;
    r->floor_at = at;
    LxRaycastHit h;
    LxVec3 from = lx_v3(at.x, at.y + 0.25f, at.z);
    r->floor_y = lx_physics_raycast_ignore(s, from, lx_v3(0, -1, 0), 200.0f, LX_ALL_LAYERS, e, &h) ? h.point.y : -1e9f;
}

static void advance(LxParticles *p, LxParticlesRun *r, float dt) {
    p->time += dt * lx_clampf(p->speed, 0, 20);
    if (p->repeat > 0 && p->time >= p->repeat && p->stop_time < 0) {
        p->time = fmodf(p->time, lx_maxf(p->repeat, 0.05f));
        r->ready = false;
    }
}

void lx_particles_update(LxScene *s, float dt) {
    int n = s->count;
    for (int i = 1; i < n; i++) {
        LxEntityData *d = &s->entities[i];
        if (!d->alive || !(d->comps & LX_COMP_PARTICLES) || !d->fx) continue;
        LxParticles *p = d->fx;
        LxParticlesRun *r = d->fx_run;
        bool active = d->active;
        for (LxEntity up = d->parent; up && active; up = lx_entity_data(s, up)->parent) active = lx_entity_data(s, up)->active;
        if (!active) { r->was_active = false; continue; }
        if (!r->was_active) {   /* new, or switched on again */
            start(p, r, p->play_on_start || p->remove_when_done);
            r->was_active = true;
        } else if (p->playing) advance(p, r, dt);
        if (p->playing && finished(p)) {
            p->playing = false;
            if (p->remove_when_done) lx_entity_destroy(s, lx_entity_make((uint32_t)i, d->generation & 0xfffu));
        }
    }
}

void lx_particles_scene_start(LxScene *s, bool playing) {
    LX_UNUSED(playing);
    for (int i = 1; i < s->count; i++) {
        LxEntityData *d = &s->entities[i];
        if (d->alive && d->fx && d->fx_run) start(d->fx, d->fx_run, false);
    }
}

void lx_particles_prepare(LxScene *s) {
    double now = lx_time();
    for (int i = 1; i < s->count; i++) {
        LxEntityData *d = &s->entities[i];
        if (!d->alive || !d->active || !(d->comps & LX_COMP_PARTICLES) || !d->fx) continue;
        LxParticles *p = d->fx;
        LxParticlesRun *r = d->fx_run;
        if (!s->simulating && !p->remove_when_done) {   /* editing: it always shows, and what plays once plays again */
            float dt = r->edit_clock > 0 ? (float)(now - r->edit_clock) : 0;
            if (r->edit_clock <= 0 && p->time <= 0) { double keep = now; start(p, r, true); r->edit_clock = keep; }
            r->edit_clock = now;
            p->playing = true;
            if (dt > 0) advance(p, r, lx_minf(dt, 0.1f));
            float len = lx_particles_length(p);
            if ((len > 0 && p->time > len + 0.6f) || (p->stop_time >= 0 && finished(p))) { double keep = now; start(p, r, true); r->edit_clock = keep; }
        }
        if (!p->playing) continue;
        LxEntity e = lx_entity_make((uint32_t)i, d->generation & 0xfffu);
        remember_place(s, e, d);
        find_floor(s, e, d);
    }
}

static float wobble(float t) {   /* smooth noise, -1..1 */
    float i = floorf(t), f = t - i;
    f = f * f * (3 - 2 * f);
#define H(x) (sinf((x) * 127.1f) * 43758.547f - floorf(sinf((x) * 127.1f) * 43758.547f))
    float a = H(i), b = H(i + 1);
#undef H
    return (a + (b - a) * f) * 2 - 1;
}
float lx_particles_light(const LxParticles *p) {
    if (!p->light_on || !p->playing) return 0;
    float k = p->light_life > 0 ? lx_clampf(1 - p->time / p->light_life, 0, 1) : lx_clampf(p->time * 4, 0, 1);
    if (p->light_life > 0) k *= k;
    float end = lx_particles_length(p);
    if (p->light_life <= 0 && end > 0) k *= lx_clampf((end - p->time) * 1.5f, 0, 1);
    if (p->stop_time >= 0) k *= lx_clampf(1 - (p->time - p->stop_time) * 1.5f, 0, 1);
    float t = p->time * 7.0f;
    float n = wobble(t) * 0.55f + wobble(t * 2.3f + 40) * 0.3f + wobble(t * 0.37f + 90) * 0.4f;
    return lx_maxf(0, k * (1 + n * lx_clampf(p->light_flicker, 0, 1) * 0.6f));
}

/* ======================================================================
 *  files
 * ====================================================================== */
static void write_field(LxStrBuf *sb, const LxParticleField *f, const uint8_t *at) {
    if (f->type == LX_PF_FLOAT) lx_sb_printf(sb, "fx.l.%s = %.6g\n", f->key, *(const float *)at);
    else if (f->type == LX_PF_INT) lx_sb_printf(sb, "fx.l.%s = %d\n", f->key, *(const int *)at);
    else if (f->type == LX_PF_BOOL) lx_sb_printf(sb, "fx.l.%s = %d\n", f->key, *(const bool *)at);
    else {
        const LxVec3 *v = (const LxVec3 *)at;
        lx_sb_printf(sb, "fx.l.%s = %.6g %.6g %.6g\n", f->key, v->x, v->y, v->z);
    }
}
static size_t field_size(LxPfType t) { return t == LX_PF_FLOAT ? sizeof(float) : t == LX_PF_INT ? sizeof(int) : t == LX_PF_BOOL ? sizeof(bool) : sizeof(LxVec3); }

static void one_line(char *out, size_t cap, const char *in) {
    lx_strcpy(out, cap, in);
    for (char *c = out; *c; c++) if (*c == '\n' || *c == '\r') *c = ' ';
}
void lx_particles_write(LxStrBuf *sb, const LxParticles *p) {
    char text[64];
    one_line(text, sizeof text, p->preset);
    lx_sb_printf(sb, "fx.preset = %s\nfx.play = %d %.6g\n", text, p->play_on_start, p->repeat);
    lx_sb_printf(sb, "fx.all = %.6g %.6g %.6g %.6g %.6g %.6g %.6g\n", p->size, p->amount, p->speed, p->brightness, p->tint.x, p->tint.y, p->tint.z);
    lx_sb_printf(sb, "fx.light = %d %d %.6g %.6g %.6g %.6g %.6g %.6g %.6g %.6g\n", p->light_on, p->light_shadows, p->light_color.x, p->light_color.y,
                 p->light_color.z, p->light_intensity, p->light_range, p->light_flicker, p->light_height, p->light_life);
    for (int i = 0; i < p->count; i++) {
        const LxParticleLayer *l = &p->layers[i];
        LxParticleLayer def;
        lx_particle_layer_defaults(&def, (LxParticleLook)l->look);
        one_line(text, sizeof text, l->name);
        lx_sb_printf(sb, "fx.layer = %d %d %s\n", l->look, l->on, text);
        for (int k = 0; k < LX_PARTICLE_FIELD_COUNT; k++) {   /* only what differs from a plain layer */
            const LxParticleField *f = &LX_PARTICLE_FIELDS[k];
            const uint8_t *a = (const uint8_t *)l + f->offset, *b = (const uint8_t *)&def + f->offset;
            if (memcmp(a, b, field_size(f->type))) write_field(sb, f, a);
        }
    }
}

static float sane(float v, float lo, float hi, float fallback) { return isfinite(v) ? lx_clampf(v, lo, hi) : fallback; }

void lx_particles_read(LxParticles *p, const char *f, const char *v) {
    if (!strcmp(f, "preset")) lx_strcpy(p->preset, sizeof p->preset, v);
    else if (!strcmp(f, "play")) {
        int on = 1;
        sscanf(v, "%d %f", &on, &p->repeat);
        p->play_on_start = on != 0;
        p->repeat = sane(p->repeat, 0, 3600, 0);
    } else if (!strcmp(f, "all")) {
        sscanf(v, "%f %f %f %f %f %f %f", &p->size, &p->amount, &p->speed, &p->brightness, &p->tint.x, &p->tint.y, &p->tint.z);
        p->size = sane(p->size, 0.01f, 100, 1);
        p->amount = sane(p->amount, 0, 10, 1);
        p->speed = sane(p->speed, 0, 20, 1);
        p->brightness = sane(p->brightness, 0, 100, 1);
        p->tint = lx_v3(sane(p->tint.x, 0, 10, 1), sane(p->tint.y, 0, 10, 1), sane(p->tint.z, 0, 10, 1));
    } else if (!strcmp(f, "light")) {
        int on = 0, sh = 0;
        sscanf(v, "%d %d %f %f %f %f %f %f %f %f", &on, &sh, &p->light_color.x, &p->light_color.y, &p->light_color.z, &p->light_intensity,
               &p->light_range, &p->light_flicker, &p->light_height, &p->light_life);
        p->light_on = on != 0;
        p->light_shadows = sh != 0;
        p->light_color = lx_v3(sane(p->light_color.x, 0, 100, 1), sane(p->light_color.y, 0, 100, 1), sane(p->light_color.z, 0, 100, 1));
        p->light_intensity = sane(p->light_intensity, 0, 1e5f, 1);
        p->light_range = sane(p->light_range, 0.01f, 1000, 5);
        p->light_flicker = sane(p->light_flicker, 0, 1, 0);
        p->light_height = sane(p->light_height, -100, 100, 0);
        p->light_life = sane(p->light_life, 0, 600, 0);
    } else if (!strcmp(f, "layer")) {
        if (p->count >= LX_PARTICLE_LAYERS) { p->extra_layer = true; return; }   /* one too many: its settings must not land on the last one */
        int look = 0, on = 1, used = 0;
        sscanf(v, "%d %d %n", &look, &on, &used);
        LxParticleLayer *l = &p->layers[p->count++];
        lx_particle_layer_defaults(l, (LxParticleLook)look);
        l->on = on != 0;
        if (used > 0 && v[used]) lx_strcpy(l->name, sizeof l->name, v + used);
    } else if (!strncmp(f, "l.", 2) && p->count > 0 && !p->extra_layer) {
        LxParticleLayer *l = &p->layers[p->count - 1];
        for (int k = 0; k < LX_PARTICLE_FIELD_COUNT; k++) {
            const LxParticleField *d = &LX_PARTICLE_FIELDS[k];
            if (strcmp(d->key, f + 2)) continue;
            uint8_t *at = (uint8_t *)l + d->offset;
            if (d->type == LX_PF_FLOAT) *(float *)at = sane((float)atof(v), d->min, d->max, *(float *)at);
            else if (d->type == LX_PF_INT) *(int *)at = lx_clampi(atoi(v), (int)d->min, (int)d->max);
            else if (d->type == LX_PF_BOOL) *(bool *)at = lx_parse_bool(v);
            else {
                LxVec3 x = lx_parse_vec3(v), *o = (LxVec3 *)at;
                float hi = d->type == LX_PF_COLOR ? 10 : d->max;   /* colours may be brighter than white */
                *o = lx_v3(sane(x.x, d->min, hi, o->x), sane(x.y, d->min, hi, o->y), sane(x.z, d->min, hi, o->z));
            }
            break;
        }
    }
}
