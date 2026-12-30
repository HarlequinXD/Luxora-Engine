/* .lxscene text format: human readable, diff friendly, stable across versions. */
#include "../lx_internal.h"

static const char *light_type_name(LxLightType t) {
    return t == LX_LIGHT_POINT ? "point" : t == LX_LIGHT_SPOT ? "spot" : "directional";
}
static LxLightType light_type_parse(const char *s) {
    return !strcmp(s, "point") ? LX_LIGHT_POINT : !strcmp(s, "spot") ? LX_LIGHT_SPOT : LX_LIGHT_DIRECTIONAL;
}

/* A value is one line with no spaces at the ends (the reader trims them), so names and references are
 * tidied before they're written: what's in memory then matches what loads back. */
static void clean_value(char *v) {
    for (char *p = v; *p; p++) if ((unsigned char)*p < 0x20) *p = ' ';
    char *a = v;
    while (*a == ' ') a++;
    size_t n = strlen(a);
    while (n && a[n - 1] == ' ') n--;
    memmove(v, a, n);
    v[n] = 0;
}

static void write_entity(LxStrBuf *sb, const LxScene *s, LxEntity e, int id_of_parent, int *next_id, bool prefab_root) {
    LxEntityData *dm = lx_entity_data(s, e);
    if (dm) {
        clean_value(dm->name); clean_value(dm->tag); clean_value(dm->prefab); clean_value(dm->mesh.mesh); clean_value(dm->mesh.material);
        clean_value(dm->audio.clip); clean_value(dm->behaviour.name); clean_value(dm->crowd.mesh); clean_value(dm->crowd.material);
        clean_value(dm->animator.model); clean_value(dm->animator.clip); clean_value(dm->animator.graph);
    }
    const LxEntityData *d = dm;
    if (!d || d->generated) return;   /* a terrain's chunks, grass and scatter are made again when the scene loads */
    int id = (*next_id)++;
    lx_sb_printf(sb, "\n[entity]\nid = %d\nparent = %d\nname = %s\nactive = %d\n", id, id_of_parent, d->name, d->active);
    if (d->tag[0]) lx_sb_printf(sb, "tag = %s\n", d->tag);
    if (d->layer) lx_sb_printf(sb, "layer = %d\n", (int)d->layer);
    if (d->prefab[0] && !prefab_root) lx_sb_printf(sb, "prefab = %s\n", d->prefab);
    if (prefab_root) lx_sb_printf(sb, "position = 0 0 0\n");   /* a prefab is placed where it's spawned */
    else lx_sb_printf(sb, "position = %.6g %.6g %.6g\n", d->position.x, d->position.y, d->position.z);
    lx_sb_printf(sb, "rotation = %.6g %.6g %.6g\n", d->euler.x, d->euler.y, d->euler.z);
    lx_sb_printf(sb, "scale = %.6g %.6g %.6g\n", d->scale.x, d->scale.y, d->scale.z);
    if (d->comps & LX_COMP_CAMERA) {
        const LxCamera *c = &d->camera;
        lx_sb_printf(sb, "camera.fov = %g\ncamera.near = %g\ncamera.far = %g\ncamera.ortho = %d\ncamera.ortho_size = %g\n",
                     c->fov_deg, c->near_clip, c->far_clip, c->orthographic, c->ortho_size);
        lx_sb_printf(sb, "camera.clear = %g %g %g %g\ncamera.priority = %d\n", c->clear_color.x, c->clear_color.y,
                     c->clear_color.z, c->clear_color.w, c->priority);
    }
    if (d->comps & LX_COMP_LIGHT) {
        const LxLight *l = &d->light;
        lx_sb_printf(sb, "light.type = %s\nlight.color = %g %g %g\nlight.intensity = %g\nlight.range = %g\n",
                     light_type_name(l->type), l->color.x, l->color.y, l->color.z, l->intensity, l->range);
        lx_sb_printf(sb, "light.spot_angle = %g\nlight.shadows = %d\nlight.gi = %d\n", l->spot_angle_deg, l->cast_shadows, l->contribute_gi);
        static const char *modes[] = {"mixed", "realtime", "baked"};
        lx_sb_printf(sb, "light.mode = %s\nlight.shadow_radius = %g\n", modes[l->mode <= LX_LIGHT_BAKED ? l->mode : 0], l->shadow_radius);
        if (l->mask_channel >= 0 && !prefab_root) lx_sb_printf(sb, "light.mask = %d\n", l->mask_channel);
    }
    if (d->comps & LX_COMP_MESH) {
        /* a Forge Mesh's mesh is named for this run only ("forge:<uid>/0"): the file just says it's the Forge Mesh's */
        const char *mesh_ref = (d->comps & LX_COMP_FORGE) && d->forge ? "forge" : d->mesh.mesh;
        lx_sb_printf(sb, "mesh.mesh = %s\nmesh.material = %s\nmesh.shadows = %d\nmesh.static = %d\n", mesh_ref,
                     d->mesh.material, d->mesh.cast_shadows, d->mesh.static_geometry);
        if (d->lm_index >= 0 && !prefab_root)
            lx_sb_printf(sb, "mesh.lightmap = %d %.9g %.9g %.9g\n", d->lm_index, d->lm_st[0], d->lm_st[1], d->lm_st[2]);
    }
    if (d->comps & LX_COMP_AUDIO_SOURCE) {
        const LxAudioSource *a = &d->audio;
        lx_sb_printf(sb, "audio.clip = %s\naudio.volume = %g\naudio.pitch = %g\naudio.loop = %d\naudio.play_on_start = %d\n",
                     a->clip, a->volume, a->pitch, a->loop, a->play_on_start);
        lx_sb_printf(sb, "audio.spatial = %d\naudio.min = %g\naudio.max = %g\naudio.bus = %d\n", a->spatial, a->min_distance,
                     a->max_distance, (int)a->bus);
    }
    if (d->comps & LX_COMP_AUDIO_LISTENER) lx_sb_printf(sb, "listener = 1\n");
    if (d->comps & LX_COMP_BEHAVIOUR) {
        lx_sb_printf(sb, "behaviour.name = %s\nbehaviour.params =", d->behaviour.name);
        for (int i = 0; i < LX_BEHAVIOUR_PARAMS; i++) lx_sb_printf(sb, " %g", d->behaviour.params[i]);
        lx_sb_printf(sb, "\n");
    }
    if (d->comps & LX_COMP_CROWD) {
        const LxCrowdComponent *c = &d->crowd;
        lx_sb_printf(sb, "crowd.agents = %d\ncrowd.radius = %g\ncrowd.speed = %g\ncrowd.mesh = %s\ncrowd.material = %s\n",
                     c->agent_count, c->area_radius, c->agent_speed, c->mesh, c->material);
    }
    static const char *shape_names[] = {"box", "sphere", "capsule", "mesh"};
    if (d->comps & LX_COMP_COLLIDER) {
        const LxCollider *c = &d->collider;
        lx_sb_printf(sb, "collider.shape = %s\ncollider.center = %g %g %g\ncollider.size = %g %g %g\ncollider.radius = %g\n",
                     shape_names[(int)c->shape & 3], c->center.x, c->center.y, c->center.z, c->size.x, c->size.y, c->size.z, c->radius);
        lx_sb_printf(sb, "collider.height = %g\ncollider.trigger = %d\ncollider.friction = %g\ncollider.bounce = %g\n",
                     c->height, c->is_trigger, c->friction, c->bounciness);
    }
    if (d->comps & LX_COMP_RIGIDBODY) {
        const LxRigidbody *b = &d->body;
        lx_sb_printf(sb, "body.mass = %g\nbody.damping = %g\nbody.angular_damping = %g\nbody.gravity = %d\nbody.kinematic = %d\n"
                         "body.freeze_rotation = %d\n",
                     b->mass, b->linear_damping, b->angular_damping, b->use_gravity, b->is_kinematic, b->freeze_rotation);
    }
    if (d->comps & LX_COMP_CHARACTER) {
        const LxCharacterController *c = &d->character;
        lx_sb_printf(sb, "character.radius = %g\ncharacter.height = %g\ncharacter.step = %g\ncharacter.slope = %g\ncharacter.push = %g\n",
                     c->radius, c->height, c->step_height, c->slope_limit_deg, c->push_power);
    }
    if (d->comps & LX_COMP_ANIMATOR) {
        const LxAnimator *a = &d->animator;
        lx_sb_printf(sb, "animator.model = %s\nanimator.clip = %s\nanimator.speed = %g\nanimator.loop = %d\nanimator.play_on_start = %d\n"
                         "animator.root_motion = %d\n",
                     a->model, a->clip, a->speed, a->loop, a->play_on_start, a->root_motion);
        if (a->graph[0]) lx_sb_printf(sb, "animator.graph = %s\n", a->graph);
        if (a->foot_ik || a->foot_ik_weight != 1)
            lx_sb_printf(sb, "animator.foot_ik = %d\nanimator.foot_ik_weight = %g\n", a->foot_ik, a->foot_ik_weight);
    }
    if ((d->comps & LX_COMP_STATE_GRAPH) && d->sgraph) {
        for (int i = 0; i < d->sgraph->count; i++) {
            const LxStateGraphSlot *sl = &d->sgraph->slots[i];
            lx_sb_printf(sb, "graph.%d = %s\n", i, sl->graph);
            for (int o = 0; o < sl->override_count; o++) lx_sb_printf(sb, "graph.%d.var.%s = %s\n", i, sl->overrides[o].var, sl->overrides[o].value);
        }
    }
    if (d->comps & LX_COMP_REFLECTION_PROBE) {
        const LxReflectionProbe *p = &d->probe;
        lx_sb_printf(sb, "probe.size = %g %g %g\nprobe.intensity = %g\nprobe.blend = %g\nprobe.box = %d\nprobe.realtime = %d\n", p->size.x,
                     p->size.y, p->size.z, p->intensity, p->blend_distance, p->box_projection, p->realtime);
    }
    if (d->comps & LX_COMP_BAKE_VOLUME) {
        lx_sb_printf(sb, "volume.size = %g %g %g\nvolume.density = %g\n", d->bvol.size.x, d->bvol.size.y, d->bvol.size.z, d->bvol.density);
        if (d->vol_index >= 0 && !prefab_root) lx_sb_printf(sb, "volume.baked = %d\n", d->vol_index);
    }
    if ((d->comps & LX_COMP_TERRAIN) && d->terrain) {
        LxTerrainComponent *t = d->terrain;
        clean_value(t->folder);
        lx_sb_printf(sb, "terrain.folder = %s\nterrain.chunk = %g %d\nterrain.load_radius = %g\nterrain.lod = %g\nterrain.revision = %u\n",
                     t->folder, t->chunk_size, t->resolution, t->load_radius, t->lod_distance, prefab_root ? 0u : t->revision);
        for (int l = 0; l < t->layer_count && l < LX_TERRAIN_LAYERS; l++) {
            const LxTerrainLayer *L = &t->layers[l];
            clean_value(t->layers[l].material);
            clean_value(t->layers[l].texture);
            clean_value(t->layers[l].normal_map);
            lx_sb_printf(sb, "terrain.layer%d.material = %s\nterrain.layer%d = %g %g %g %g %g\n", l, L->material, l, L->tiling, L->slope_min,
                         L->slope_max, L->height_min, L->height_max);
            if (L->texture[0]) lx_sb_printf(sb, "terrain.layer%d.texture = %s\n", l, L->texture);
            if (L->normal_map[0]) lx_sb_printf(sb, "terrain.layer%d.normal = %s\n", l, L->normal_map);
        }
        lx_sb_printf(sb, "terrain.grass = %d %g %g %g %g %g %g\n", t->grass_layer, t->grass_density, t->grass_height, t->grass_color.x,
                     t->grass_color.y, t->grass_color.z, t->grass_distance);
        lx_sb_printf(sb, "terrain.parallax = %g\n", t->parallax_depth);
        for (int k = 0; k < t->scatter_count && k < LX_TERRAIN_SCATTERS; k++) {
            const LxTerrainScatter *S = &t->scatter[k];
            clean_value(t->scatter[k].prefab);
            lx_sb_printf(sb, "terrain.scatter%d.prefab = %s\nterrain.scatter%d = %g %d %g %g %g\n", k, S->prefab, k, S->density, S->layer,
                         S->scale_min, S->scale_max, S->max_slope);
        }
        for (int k = 0; k < t->edit_layer_count && k < LX_TERRAIN_EDIT_LAYERS; k++) {
            clean_value(t->edit_layers[k].name);
            lx_sb_printf(sb, "terrain.edit%d.name = %s\nterrain.edit%d = %d %g\n", k, t->edit_layers[k].name, k, t->edit_layers[k].visible,
                         t->edit_layers[k].strength);
        }
        lx_sb_printf(sb, "terrain.active_edit = %d\n", t->active_edit_layer);
    }
    if ((d->comps & LX_COMP_FORGE) && d->forge) lx_forge_write(sb, d->forge);
    if ((d->comps & LX_COMP_CUTSCENE) && d->cutscene) lx_cutscene_write(sb, d->cutscene);
    if ((d->comps & LX_COMP_PARTICLES) && d->fx) lx_particles_write(sb, d->fx);
    for (LxEntity c = d->first_child; c; c = lx_entity_next_sibling(s, c)) write_entity(sb, s, c, id, next_id, false);
}

char *lx_scene_serialize(const LxScene *s) {
    LxStrBuf sb = {0};
    const LxEnvironment *e = &s->env;
    clean_value(((LxScene *)s)->name);
    lx_sb_printf(&sb, "# Luxora scene v1\n[scene]\nname = %s\naxes = +z\nturns = cw\n", s->name);
    lx_sb_printf(&sb, "sky_zenith = %g %g %g\nsky_horizon = %g %g %g\nground = %g %g %g\n", e->sky_zenith.x, e->sky_zenith.y,
                 e->sky_zenith.z, e->sky_horizon.x, e->sky_horizon.y, e->sky_horizon.z, e->ground_color.x, e->ground_color.y,
                 e->ground_color.z);
    lx_sb_printf(&sb, "ambient = %g\nexposure = %g\nfog_color = %g %g %g\nfog_density = %g\n", e->ambient_intensity, e->exposure,
                 e->fog_color.x, e->fog_color.y, e->fog_color.z, e->fog_density);
    lx_sb_printf(&sb, "background = %g %g %g\n", e->background_color.x, e->background_color.y, e->background_color.z);
    {   /* the Day-night sky and weather */
        lx_sb_printf(&sb, "sky.mode = %d\nsky.time = %g\nsky.day_length = %g\nsky.latitude = %g\nsky.day_of_year = %g\nsky.heading = %g\n",
                     e->sky_mode, e->time_of_day, e->day_length, e->latitude, e->day_of_year, e->sun_heading);
        lx_sb_printf(&sb, "sky.sun = %g\nsky.moon = %g\nsky.moon_phase = %g\nsky.stars = %g\nsky.haze = %g\n", e->sun_intensity,
                     e->moon_intensity, e->moon_phase, e->star_intensity, e->haze);
        lx_sb_printf(&sb, "clouds.coverage = %g\nclouds.density = %g\nclouds.type = %d\nclouds.height = %g\nclouds.thickness = %g\n",
                     e->cloud_coverage, e->cloud_density, e->cloud_type, e->cloud_height, e->cloud_thickness);
        lx_sb_printf(&sb, "wind.direction = %g\nwind.speed = %g\nweather = %d\nweather.rain = %g\nweather.snow = %g\n", e->wind_direction,
                     e->wind_speed, e->weather, e->rain, e->snow);
        lx_sb_printf(&sb, "weather.lightning = %g\nweather.mist = %g\nweather.blend = %g\n", e->lightning, e->mist, e->weather_blend);
        lx_sb_printf(&sb, "weather.rain_sound = %d\nweather.rain_volume = %g\n", e->rain_sound, e->rain_volume);
        if (e->rain_sound_light[0]) lx_sb_printf(&sb, "weather.rain_sound_light = %s\n", e->rain_sound_light);
        if (e->rain_sound_heavy[0]) lx_sb_printf(&sb, "weather.rain_sound_heavy = %s\n", e->rain_sound_heavy);
        lx_sb_printf(&sb, "weather.thunder_sound = %d\nweather.thunder_volume = %g\nweather.thunder_distance = %g %g\n", e->thunder_sound,
                     e->thunder_volume, e->thunder_min_distance, e->thunder_max_distance);
        for (int t = 0; t < LX_THUNDER_FILES; t++) {
            if (e->thunder_close[t][0]) lx_sb_printf(&sb, "weather.thunder_close.%d = %s\n", t, e->thunder_close[t]);
            if (e->thunder_far[t][0]) lx_sb_printf(&sb, "weather.thunder_far.%d = %s\n", t, e->thunder_far[t]);
        }
    }
    const LxBakeSettings *bk = &s->bake;
    lx_sb_printf(&sb, "bake.texels_per_unit = %g\nbake.max_atlas = %d\nbake.bounces = %d\nbake.samples = %d\nbake.directional = %d\nbake.denoise = %d\n",
                 bk->texels_per_unit, bk->max_atlas_size, bk->bounces, bk->samples, bk->directional, bk->denoise);
    lx_sb_printf(&sb, "bake.ao = %g\nbake.ao_radius = %g\n", bk->ao_intensity, bk->ao_radius);
    if (s->lightmap_count > 0 || s->volume_count > 0) lx_sb_printf(&sb, "lightmaps = %d %s\n", s->lightmap_count, s->lightmap_ref);
    if (s->volume_count > 0) lx_sb_printf(&sb, "volumes = %d\n", s->volume_count);
    int next_id = 1;
    for (LxEntity r = s->first_root; r; r = lx_entity_next_sibling(s, r)) write_entity(&sb, s, r, 0, &next_id, false);
    if (!sb.data) lx_sb_printf(&sb, "");
    return sb.data;
}

char *lx_entity_serialize(const LxScene *s, LxEntity root) {
    const LxEntityData *d = lx_entity_data(s, root);
    if (!d) return NULL;
    LxStrBuf sb = {0};
    lx_sb_printf(&sb, "# Luxora prefab v1\n[prefab]\nname = %s\naxes = +z\nturns = cw\n", d->name);
    int next_id = 1;
    write_entity(&sb, s, root, 0, &next_id, true);
    return sb.data;
}

/* Reads scene or prefab text into `s`. Entities without a parent in the text go under `attach`. */
static LxEntity deserialize_into(LxScene *s, const char *text, LxEntity attach) {
    LxEntity first_root = 0;
    const char *cur = text;
    char k[96], v[1024];
    int r;
    bool in_scene = false, in_header = false, old_axes = false;   /* old files: cameras and lights faced -Z */
    bool old_turns = false;   /* old files wrote rotations counter-clockwise positive: the same turn is the negated angles */
    LxEntity cur_e = 0;
    LxEntity *made = NULL;
    int made_n = 0, made_cap = 0;
    LxEntity *ids = NULL;
    int ids_cap = 0;
    while ((r = lx_kv_next(&cur, k, sizeof k, v, sizeof v))) {
        if (r == 2) {
            in_scene = !strcmp(k, "scene");
            in_header = in_scene || !strcmp(k, "prefab");
            if (in_header) old_axes = old_turns = true;   /* until the header says "axes = +z" / "turns = cw" */
            if (!strcmp(k, "entity")) {
                cur_e = lx_entity_create(s, "Entity");
                LX_VEC_PUSH(made, made_n, made_cap, cur_e);
                if (attach) lx_entity_set_parent(s, cur_e, attach);
                if (!first_root) first_root = cur_e;
            } else cur_e = 0;
            continue;
        }
        if (in_header && !strcmp(k, "axes")) { old_axes = strcmp(v, "+z") != 0; continue; }
        if (in_header && !strcmp(k, "turns")) { old_turns = strcmp(v, "cw") != 0; continue; }
        if (in_scene) {
            LxEnvironment *e = &s->env;
            if (!strcmp(k, "name")) lx_strcpy(s->name, sizeof s->name, v);
            else if (!strcmp(k, "sky_zenith")) e->sky_zenith = lx_parse_vec3(v);
            else if (!strcmp(k, "sky_horizon")) e->sky_horizon = lx_parse_vec3(v);
            else if (!strcmp(k, "ground")) e->ground_color = lx_parse_vec3(v);
            else if (!strcmp(k, "ambient")) e->ambient_intensity = (float)atof(v);
            else if (!strcmp(k, "exposure")) e->exposure = (float)atof(v);
            else if (!strcmp(k, "fog_color")) e->fog_color = lx_parse_vec3(v);
            else if (!strcmp(k, "fog_density")) e->fog_density = (float)atof(v);
            else if (!strcmp(k, "background")) e->background_color = lx_parse_vec3(v);
            else if (!strncmp(k, "sky.", 4) || !strncmp(k, "clouds.", 7) || !strncmp(k, "wind.", 5) || !strncmp(k, "weather", 7)) {
                float f = (float)atof(v);
                if (!strcmp(k, "sky.mode")) {
                    int m = atoi(v);   /* anything unknown reads as Gradient */
                    e->sky_mode = (m == LX_SKY_DAY_NIGHT || m == LX_SKY_COLOUR) ? m : LX_SKY_GRADIENT;
                }
                else if (!strcmp(k, "sky.time")) e->time_of_day = lx_clampf(f, 0, 24);
                else if (!strcmp(k, "sky.day_length")) e->day_length = lx_maxf(f, 0);
                else if (!strcmp(k, "sky.latitude")) e->latitude = lx_clampf(f, -90, 90);
                else if (!strcmp(k, "sky.day_of_year")) e->day_of_year = lx_clampf(f, 1, 365);
                else if (!strcmp(k, "sky.heading")) e->sun_heading = f;
                else if (!strcmp(k, "sky.sun")) e->sun_intensity = lx_maxf(f, 0);
                else if (!strcmp(k, "sky.moon")) e->moon_intensity = lx_maxf(f, 0);
                else if (!strcmp(k, "sky.moon_phase")) e->moon_phase = lx_clampf(f, 0, 1);
                else if (!strcmp(k, "sky.stars")) e->star_intensity = lx_maxf(f, 0);
                else if (!strcmp(k, "sky.haze")) e->haze = lx_clampf(f, 0.5f, 12);
                else if (!strcmp(k, "clouds.coverage")) e->cloud_coverage = lx_clampf(f, 0, 1);
                else if (!strcmp(k, "clouds.density")) e->cloud_density = lx_clampf(f, 0, 1);
                else if (!strcmp(k, "clouds.type")) e->cloud_type = (int)lx_clampf(f, 0, LX_CLOUDS_STORM);
                else if (!strcmp(k, "clouds.height")) e->cloud_height = lx_clampf(f, 100, 20000);
                else if (!strcmp(k, "clouds.thickness")) e->cloud_thickness = lx_clampf(f, 50, 15000);
                else if (!strcmp(k, "wind.direction")) e->wind_direction = f;
                else if (!strcmp(k, "wind.speed")) e->wind_speed = lx_clampf(f, 0, 60);
                else if (!strcmp(k, "weather")) e->weather = (int)lx_clampf(f, 0, LX_WEATHER_CUSTOM);
                else if (!strcmp(k, "weather.rain")) e->rain = lx_clampf(f, 0, 1);
                else if (!strcmp(k, "weather.snow")) e->snow = lx_clampf(f, 0, 1);
                else if (!strcmp(k, "weather.lightning")) e->lightning = lx_clampf(f, 0, 1);
                else if (!strcmp(k, "weather.mist")) e->mist = lx_clampf(f, 0, 1);
                else if (!strcmp(k, "weather.blend")) e->weather_blend = lx_clampf(f, 0, 3600);
                else if (!strcmp(k, "weather.rain_sound")) e->rain_sound = (int)lx_clampf(f, 0, LX_RAIN_SOUND_COUNT - 1);
                else if (!strcmp(k, "weather.rain_volume")) e->rain_volume = lx_clampf(f, 0, 2);
                else if (!strcmp(k, "weather.rain_sound_light")) lx_strcpy(e->rain_sound_light, sizeof e->rain_sound_light, v);
                else if (!strcmp(k, "weather.rain_sound_heavy")) lx_strcpy(e->rain_sound_heavy, sizeof e->rain_sound_heavy, v);
                else if (!strcmp(k, "weather.thunder_sound")) e->thunder_sound = (int)lx_clampf(f, 0, LX_RAIN_SOUND_COUNT - 1);
                else if (!strcmp(k, "weather.thunder_volume")) e->thunder_volume = lx_clampf(f, 0, 2);
                else if (!strcmp(k, "weather.thunder_distance")) {
                    LxVec3 d = lx_parse_vec3(v);
                    e->thunder_min_distance = lx_clampf(d.x, 0, 50000);
                    e->thunder_max_distance = lx_clampf(d.y, e->thunder_min_distance, 50000);
                } else if (!strncmp(k, "weather.thunder_close.", 22) || !strncmp(k, "weather.thunder_far.", 20)) {
                    bool close = k[16] == 'c';
                    int t = atoi(k + (close ? 22 : 20));
                    if (t >= 0 && t < LX_THUNDER_FILES) lx_strcpy(close ? e->thunder_close[t] : e->thunder_far[t], LX_REF_MAX, v);
                }
            }
            else if (!strcmp(k, "bake.texels_per_unit")) s->bake.texels_per_unit = (float)atof(v);
            else if (!strcmp(k, "bake.max_atlas")) s->bake.max_atlas_size = atoi(v);
            else if (!strcmp(k, "bake.bounces")) s->bake.bounces = atoi(v);
            else if (!strcmp(k, "bake.samples")) s->bake.samples = atoi(v);
            else if (!strcmp(k, "bake.directional")) s->bake.directional = lx_parse_bool(v);
            else if (!strcmp(k, "bake.denoise")) s->bake.denoise = lx_parse_bool(v);
            else if (!strcmp(k, "bake.ao")) s->bake.ao_intensity = (float)atof(v);
            else if (!strcmp(k, "bake.ao_radius")) s->bake.ao_radius = (float)atof(v);
            else if (!strcmp(k, "lightmaps")) {
                char ref[LX_REF_MAX] = {0};
                int n = 0;
                if (sscanf(v, "%d %159[^\n]", &n, ref) == 2 && n >= 0) { s->lightmap_count = n; lx_strcpy(s->lightmap_ref, sizeof s->lightmap_ref, ref); }
            } else if (!strcmp(k, "volumes")) {
                int n = atoi(v);
                s->volume_count = n >= 0 && n < 64 ? n : 0;
            }
            continue;
        }
        if (!cur_e) continue;
        LxEntityData *d = lx_entity_data(s, cur_e);
        if (!strcmp(k, "id")) {
            int id = atoi(v);
            if (id >= 0 && id < 1 << 20) {
                if (id >= ids_cap) {
                    int nc = ids_cap ? ids_cap : 64;
                    while (nc <= id) nc *= 2;
                    ids = lx_realloc(ids, sizeof(LxEntity) * (size_t)nc);
                    memset(ids + ids_cap, 0, sizeof(LxEntity) * (size_t)(nc - ids_cap));
                    ids_cap = nc;
                }
                ids[id] = cur_e;
            }
        } else if (!strcmp(k, "parent")) {
            int pid = atoi(v);
            if (pid > 0 && pid < ids_cap && ids[pid]) lx_entity_set_parent(s, cur_e, ids[pid]);
        } else if (!strcmp(k, "name")) lx_strcpy(d->name, sizeof d->name, v);
        else if (!strcmp(k, "tag")) lx_strcpy(d->tag, sizeof d->tag, v);
        else if (!strcmp(k, "layer")) d->layer = (int8_t)(atoi(v) & 31);
        else if (!strcmp(k, "prefab")) lx_strcpy(d->prefab, sizeof d->prefab, v);
        else if (!strcmp(k, "active")) d->active = lx_parse_bool(v);
        else if (!strcmp(k, "position")) d->position = lx_parse_vec3(v);
        else if (!strcmp(k, "rotation")) {
            LxVec3 r = lx_parse_vec3(v);
            lx_entity_set_euler(s, cur_e, old_turns ? lx_v3(-r.x, -r.y, -r.z) : r);
        }
        else if (!strcmp(k, "scale")) d->scale = lx_parse_vec3(v);
        else if (!strncmp(k, "camera.", 7)) {
            LxCamera *c = lx_add_camera(s, cur_e);
            const char *f = k + 7;
            if (!strcmp(f, "fov")) c->fov_deg = (float)atof(v);
            else if (!strcmp(f, "near")) c->near_clip = (float)atof(v);
            else if (!strcmp(f, "far")) c->far_clip = (float)atof(v);
            else if (!strcmp(f, "ortho")) c->orthographic = lx_parse_bool(v);
            else if (!strcmp(f, "ortho_size")) c->ortho_size = (float)atof(v);
            else if (!strcmp(f, "clear")) c->clear_color = lx_parse_vec4(v);
            else if (!strcmp(f, "priority")) c->priority = atoi(v);
        } else if (!strncmp(k, "light.", 6)) {
            const char *f = k + 6;
            LxLight *l = (d->comps & LX_COMP_LIGHT) ? &d->light : lx_add_light(s, cur_e, LX_LIGHT_DIRECTIONAL);
            if (!strcmp(f, "type")) l->type = light_type_parse(v);
            else if (!strcmp(f, "color")) l->color = lx_parse_vec3(v);
            else if (!strcmp(f, "intensity")) l->intensity = (float)atof(v);
            else if (!strcmp(f, "range")) l->range = (float)atof(v);
            else if (!strcmp(f, "spot_angle")) l->spot_angle_deg = (float)atof(v);
            else if (!strcmp(f, "shadows")) l->cast_shadows = lx_parse_bool(v);
            else if (!strcmp(f, "gi")) l->contribute_gi = lx_parse_bool(v);
            else if (!strcmp(f, "mode")) l->mode = !strcmp(v, "baked") ? LX_LIGHT_BAKED : !strcmp(v, "realtime") ? LX_LIGHT_REALTIME : LX_LIGHT_MIXED;
            else if (!strcmp(f, "shadow_radius")) l->shadow_radius = (float)atof(v);
            else if (!strcmp(f, "mask")) { int m = atoi(v); l->mask_channel = (int8_t)(m >= 0 && m < 4 ? m : -1); }
        } else if (!strncmp(k, "mesh.", 5)) {
            const char *f = k + 5;
            LxMeshRenderer *m = (d->comps & LX_COMP_MESH) ? &d->mesh : lx_add_mesh(s, cur_e, NULL, NULL);
            if (!strcmp(f, "mesh")) lx_strcpy(m->mesh, sizeof m->mesh, v);
            else if (!strcmp(f, "material")) lx_strcpy(m->material, sizeof m->material, v);
            else if (!strcmp(f, "shadows")) m->cast_shadows = lx_parse_bool(v);
            else if (!strcmp(f, "static")) m->static_geometry = lx_parse_bool(v);
            else if (!strcmp(f, "lightmap")) {
                int li = -1;
                float st[3] = {0};
                if (sscanf(v, "%d %f %f %f", &li, &st[0], &st[1], &st[2]) == 4 && li >= 0 && li < 4096) {
                    d->lm_index = (int16_t)li;
                    memcpy(d->lm_st, st, sizeof st);
                }
            }
        } else if (!strncmp(k, "audio.", 6)) {
            const char *f = k + 6;
            LxAudioSource *a = (d->comps & LX_COMP_AUDIO_SOURCE) ? &d->audio : lx_add_audio_source(s, cur_e, NULL);
            if (!strcmp(f, "clip")) lx_strcpy(a->clip, sizeof a->clip, v);
            else if (!strcmp(f, "volume")) a->volume = (float)atof(v);
            else if (!strcmp(f, "pitch")) a->pitch = (float)atof(v);
            else if (!strcmp(f, "loop")) a->loop = lx_parse_bool(v);
            else if (!strcmp(f, "play_on_start")) a->play_on_start = lx_parse_bool(v);
            else if (!strcmp(f, "spatial")) a->spatial = lx_parse_bool(v);
            else if (!strcmp(f, "min")) a->min_distance = (float)atof(v);
            else if (!strcmp(f, "max")) a->max_distance = (float)atof(v);
            else if (!strcmp(f, "bus")) a->bus = (LxAudioBus)atoi(v);
        } else if (!strcmp(k, "listener")) lx_add_audio_listener(s, cur_e);
        else if (!strcmp(k, "behaviour.name")) lx_add_behaviour(s, cur_e, v);
        else if (!strcmp(k, "behaviour.params")) {
            const char *p = v;
            for (int i = 0; i < LX_BEHAVIOUR_PARAMS && *p; i++) {
                char *end;
                d->behaviour.params[i] = strtof(p, &end);
                if (end == p) break;
                p = end;
            }
        } else if (!strncmp(k, "crowd.", 6)) {
            const char *f = k + 6;
            LxCrowdComponent *c = (d->comps & LX_COMP_CROWD) ? &d->crowd : lx_add_crowd(s, cur_e, 100);
            if (!strcmp(f, "agents")) c->agent_count = atoi(v);
            else if (!strcmp(f, "radius")) c->area_radius = (float)atof(v);
            else if (!strcmp(f, "speed")) c->agent_speed = (float)atof(v);
            else if (!strcmp(f, "mesh")) lx_strcpy(c->mesh, sizeof c->mesh, v);
            else if (!strcmp(f, "material")) lx_strcpy(c->material, sizeof c->material, v);
        } else if (!strncmp(k, "collider.", 9)) {
            const char *f = k + 9;
            LxCollider *c = (d->comps & LX_COMP_COLLIDER) ? &d->collider : lx_add_collider(s, cur_e, LX_COLLIDER_BOX);
            if (!strcmp(f, "shape")) c->shape = !strcmp(v, "sphere") ? LX_COLLIDER_SPHERE : !strcmp(v, "capsule") ? LX_COLLIDER_CAPSULE
                                              : !strcmp(v, "mesh") ? LX_COLLIDER_MESH : LX_COLLIDER_BOX;
            else if (!strcmp(f, "center")) c->center = lx_parse_vec3(v);
            else if (!strcmp(f, "size")) c->size = lx_parse_vec3(v);
            else if (!strcmp(f, "radius")) c->radius = (float)atof(v);
            else if (!strcmp(f, "height")) c->height = (float)atof(v);
            else if (!strcmp(f, "trigger")) c->is_trigger = lx_parse_bool(v);
            else if (!strcmp(f, "friction")) c->friction = (float)atof(v);
            else if (!strcmp(f, "bounce")) c->bounciness = (float)atof(v);
            /* the layer used to live on the collider: an older scene still says so, and it means the object */
            else if (!strcmp(f, "layer")) lx_entity_set_layer(s, cur_e, atoi(v));
        } else if (!strncmp(k, "body.", 5)) {
            const char *f = k + 5;
            bool had_collider = (d->comps & LX_COMP_COLLIDER) != 0;
            LxRigidbody *b = lx_add_rigidbody(s, cur_e);
            d = lx_entity_data(s, cur_e);
            if (!had_collider) d->comps &= ~(uint32_t)LX_COMP_COLLIDER;   /* the file lists its own collider */
            if (!strcmp(f, "mass")) b->mass = (float)atof(v);
            else if (!strcmp(f, "damping")) b->linear_damping = (float)atof(v);
            else if (!strcmp(f, "angular_damping")) b->angular_damping = (float)atof(v);
            else if (!strcmp(f, "gravity")) b->use_gravity = lx_parse_bool(v);
            else if (!strcmp(f, "kinematic")) b->is_kinematic = lx_parse_bool(v);
            else if (!strcmp(f, "freeze_rotation")) b->freeze_rotation = lx_parse_bool(v);
        } else if (!strncmp(k, "character.", 10)) {
            const char *f = k + 10;
            LxCharacterController *c = lx_add_character(s, cur_e);
            if (!strcmp(f, "radius")) c->radius = (float)atof(v);
            else if (!strcmp(f, "height")) c->height = (float)atof(v);
            else if (!strcmp(f, "step")) c->step_height = (float)atof(v);
            else if (!strcmp(f, "slope")) c->slope_limit_deg = (float)atof(v);
            else if (!strcmp(f, "push")) c->push_power = (float)atof(v);
        } else if (!strncmp(k, "animator.", 9)) {
            const char *f = k + 9;
            LxAnimator *a = lx_add_animator(s, cur_e, NULL);
            if (!strcmp(f, "model")) lx_strcpy(a->model, sizeof a->model, v);
            else if (!strcmp(f, "clip")) lx_strcpy(a->clip, sizeof a->clip, v);
            else if (!strcmp(f, "speed")) a->speed = (float)atof(v);
            else if (!strcmp(f, "loop")) a->loop = lx_parse_bool(v);
            else if (!strcmp(f, "play_on_start")) a->play_on_start = lx_parse_bool(v);
            else if (!strcmp(f, "root_motion")) a->root_motion = lx_parse_bool(v);
            else if (!strcmp(f, "graph")) lx_strcpy(a->graph, sizeof a->graph, v);
            else if (!strcmp(f, "foot_ik")) a->foot_ik = lx_parse_bool(v);
            else if (!strcmp(f, "foot_ik_weight")) a->foot_ik_weight = (float)atof(v);
        } else if (!strncmp(k, "graph.", 6)) {
            int idx = atoi(k + 6);
            const char *rest = strchr(k + 6, '.');
            LxEntityData *gd = lx_entity_data(s, cur_e);
            if (gd && idx >= 0 && idx < LX_FSM_GRAPHS_PER_OBJECT) {
                lx_add_state_graph(s, cur_e, NULL);
                gd = lx_entity_data(s, cur_e);
                LxStateGraph *sg = gd->sgraph;
                if (sg->count < idx + 1) sg->count = idx + 1;
                LxStateGraphSlot *sl = &sg->slots[idx];
                if (!rest) lx_strcpy(sl->graph, sizeof sl->graph, v);
                else if (!strncmp(rest, ".var.", 5) && sl->override_count < 16) {
                    lx_strcpy(sl->overrides[sl->override_count].var, LX_NAME_MAX, rest + 5);
                    lx_strcpy(sl->overrides[sl->override_count].value, LX_REF_MAX, v);
                    sl->override_count++;
                }
            }
        } else if (!strncmp(k, "terrain.", 8)) {
            const char *f = k + 8;
            LxTerrainComponent *t = lx_terrain_component_ensure(s, cur_e);
            int n = -1;
            if (!t) {}
            else if (!strcmp(f, "folder")) lx_strcpy(t->folder, sizeof t->folder, v);
            else if (!strcmp(f, "chunk")) { sscanf(v, "%f %d", &t->chunk_size, &t->resolution); }
            else if (!strcmp(f, "load_radius")) t->load_radius = (float)atof(v);
            else if (!strcmp(f, "lod")) t->lod_distance = (float)atof(v);
            else if (!strcmp(f, "parallax")) t->parallax_depth = (float)atof(v);
            else if (!strcmp(f, "revision")) t->revision = (uint32_t)strtoul(v, NULL, 10);
            else if (!strcmp(f, "active_edit")) t->active_edit_layer = atoi(v);
            else if (!strcmp(f, "grass")) {
                sscanf(v, "%d %f %f %f %f %f %f", &t->grass_layer, &t->grass_density, &t->grass_height, &t->grass_color.x, &t->grass_color.y,
                       &t->grass_color.z, &t->grass_distance);
            } else if (sscanf(f, "layer%d", &n) == 1 && n >= 0 && n < LX_TERRAIN_LAYERS) {
                LxTerrainLayer *L = &t->layers[n];
                if (n + 1 > t->layer_count || n == 0) t->layer_count = lx_maxi(n + 1, n == 0 ? 1 : t->layer_count);
                if (strstr(f, ".material")) lx_strcpy(L->material, sizeof L->material, v);
                else if (strstr(f, ".texture")) lx_strcpy(L->texture, sizeof L->texture, v);
                else if (strstr(f, ".normal")) lx_strcpy(L->normal_map, sizeof L->normal_map, v);
                else sscanf(v, "%f %f %f %f %f", &L->tiling, &L->slope_min, &L->slope_max, &L->height_min, &L->height_max);
            } else if (sscanf(f, "scatter%d", &n) == 1 && n >= 0 && n < LX_TERRAIN_SCATTERS) {
                LxTerrainScatter *S = &t->scatter[n];
                if (n + 1 > t->scatter_count) t->scatter_count = n + 1;
                if (strstr(f, ".prefab")) lx_strcpy(S->prefab, sizeof S->prefab, v);
                else sscanf(v, "%f %d %f %f %f", &S->density, &S->layer, &S->scale_min, &S->scale_max, &S->max_slope);
            } else if (sscanf(f, "edit%d", &n) == 1 && n >= 0 && n < LX_TERRAIN_EDIT_LAYERS) {
                LxTerrainEditLayer *E = &t->edit_layers[n];
                if (n + 1 > t->edit_layer_count) t->edit_layer_count = n + 1;
                if (strstr(f, ".name")) lx_strcpy(E->name, sizeof E->name, v);
                else { int vis = 1; sscanf(v, "%d %f", &vis, &E->strength); E->visible = vis != 0; }
            }
        } else if (!strncmp(k, "forge.", 6)) {
            LxForgeMesh *fm = lx_forge_component_ensure(s, cur_e);
            if (fm) lx_forge_read(fm, k + 6, v);
            /* the file names the mesh this Forge Mesh drew when it was saved: point it at this one's now */
            LxEntityData *fd = lx_entity_data(s, cur_e);
            if (fm && fd && !strncmp(fd->mesh.mesh, "forge", 5)) snprintf(fd->mesh.mesh, sizeof fd->mesh.mesh, "forge:%u/0", fm->uid);
        } else if (!strncmp(k, "cut.", 4)) {
            LxCutscene *cs = lx_add_cutscene(s, cur_e);
            if (cs) lx_cutscene_read(cs, k + 4, v);
        } else if (!strncmp(k, "fx.", 3)) {
            LxEntityData *pd = lx_entity_data(s, cur_e);
            bool fresh = pd && !(pd->comps & LX_COMP_PARTICLES);
            LxParticles *fx = lx_add_particles(s, cur_e, NULL);
            if (fx && fresh) fx->count = 0;   /* the file's own layers, not the starting ones */
            if (fx) lx_particles_read(fx, k + 3, v);
        } else if (!strncmp(k, "volume.", 7)) {
            const char *f = k + 7;
            LxBakeVolume *bv = lx_add_bake_volume(s, cur_e);
            if (!strcmp(f, "size")) bv->size = lx_parse_vec3(v);
            else if (!strcmp(f, "density")) bv->density = (float)atof(v);
            else if (!strcmp(f, "baked")) { int vi = atoi(v); lx_entity_data(s, cur_e)->vol_index = (int16_t)(vi >= 0 && vi < 64 ? vi : -1); }
        } else if (!strncmp(k, "probe.", 6)) {
            const char *f = k + 6;
            LxReflectionProbe *p = lx_add_reflection_probe(s, cur_e);
            if (!strcmp(f, "size")) p->size = lx_parse_vec3(v);
            else if (!strcmp(f, "intensity")) p->intensity = (float)atof(v);
            else if (!strcmp(f, "blend")) p->blend_distance = (float)atof(v);
            else if (!strcmp(f, "box")) p->box_projection = lx_parse_bool(v);
            else if (!strcmp(f, "realtime")) p->realtime = lx_parse_bool(v);
        }
    }
    lx_free(ids);
    /* files from before +Z became forward: turn cameras and lights half round so they still look the same way */
    if (old_axes)
        for (int i = 0; i < made_n; i++) {
            LxEntityData *d = lx_entity_data(s, made[i]);
            if (!d || !(d->comps & (LX_COMP_CAMERA | LX_COMP_LIGHT))) continue;
            LxQuat q = lx_entity_rotation(s, made[i]);
            lx_entity_set_rotation(s, made[i], lx_quat_norm(lx_quat_mul(q, lx_quat_axis_angle(lx_v3(0, 1, 0), LX_PI))));
        }
    lx_free(made);
    lx_scene_update_transforms(s);
    return first_root;
}

LxEntity lx_scene_deserialize_into(LxScene *s, const char *text, LxEntity parent) { return deserialize_into(s, text, parent); }

LxScene *lx_scene_deserialize(const char *text) {
    LxScene *s = lx_scene_create("Untitled");
    deserialize_into(s, text, 0);
    return s;
}

bool lx_scene_save(const LxScene *s, const char *path) {
    char *text = lx_scene_serialize(s);
    bool ok = lx_file_write(path, text, strlen(text));
    lx_free(text);
    if (!ok) LX_ERROR("Could not save scene to %s", path);
    if (!lx_terrain_save((LxScene *)s)) ok = false;   /* the terrains' changed chunks go with the scene */
    return ok;
}

LxScene *lx_scene_load(const char *path) {
    char *text = lx_file_read(path, NULL);
    if (!text) { LX_ERROR("Could not open scene %s", path); return NULL; }
    LxScene *s = lx_scene_deserialize(text);
    lx_free(text);
    return s;
}
