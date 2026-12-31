/* Particle Systems on the graphics card. Part of renderer.c (it uses the renderer's own helpers and state).
 *
 * A frame's particles, in order:
 *   soft    fire and smoke into two small pictures (a half or a third of the size: they are soft anyway, and it is what
 *           makes big overlapping puffs affordable)
 *   liquid  drops into two more, where they flow together
 *   then over the finished picture: haze, the soft pictures, the liquid's surface, and the crisp ones on top
 * Each layer is one draw call; its particles are worked out in shaders/fx.vert from 24 rows of settings. */
#define FX_ROWS 24
#define FX_MAX_DRAWS 512
#define FX_BUF_BYTES (3u << 20)
enum { FX_SOFT, FX_LIQUID, FX_SHARP, FX_HAZE, FX_COMP_SOFT, FX_COMP_LIQUID, FX_PIPES };

typedef struct FxDraw { int base, count, look, kind; float key; int order; } FxDraw;
static struct {
    bool ready;
    GpuImage noise, curl;
    GpuBuffer quads;                     /* four corners per particle, shared: the card reuses them */
    GpuBuffer buf[FRAMES];
    VkDeviceSize used;
    uint64_t frame;
    VkDescriptorSetLayout set_layout, rt_layout;
    VkPipelineLayout layout;
    VkDescriptorSet set[FRAMES];
    VkPipeline pipe[FX_PIPES];
    FxDraw draw[FX_MAX_DRAWS];
    int draws, kinds[4];
    bool lost_note;
} FX;

/* ---- the noise every effect is carved out of: made here once, no picture files ---- */
static uint32_t fx_hash(int x, int y, int z, uint32_t seed) {
    uint32_t h = seed ^ ((uint32_t)x * 374761393u) ^ ((uint32_t)y * 668265263u) ^ ((uint32_t)z * 2147483647u);
    h = (h ^ (h >> 13)) * 1274126177u;
    h = (h ^ (h >> 16)) * 2246822519u;
    return h ^ (h >> 13);
}
static float fx_grad(uint32_t h, float x, float y, float z) {
    static const float G[12][3] = {{1, 1, 0}, {-1, 1, 0}, {1, -1, 0}, {-1, -1, 0}, {1, 0, 1}, {-1, 0, 1}, {1, 0, -1}, {-1, 0, -1}, {0, 1, 1}, {0, -1, 1}, {0, 1, -1}, {0, -1, -1}};
    const float *g = G[h % 12];
    return g[0] * x + g[1] * y + g[2] * z;
}
static float fx_perlin(float x, float y, float z, int period, uint32_t seed) {   /* tiles every `period` units */
    int ix = (int)floorf(x), iy = (int)floorf(y), iz = (int)floorf(z);
    float f[3] = {x - (float)ix, y - (float)iy, z - (float)iz}, w[3], v[8];
    for (int i = 0; i < 3; i++) w[i] = f[i] * f[i] * f[i] * (f[i] * (f[i] * 6 - 15) + 10);
    for (int i = 0; i < 8; i++) {
        int a = i & 1, b = (i >> 1) & 1, c = i >> 2;
        v[i] = fx_grad(fx_hash((ix + a) % period, (iy + b) % period, (iz + c) % period, seed), f[0] - (float)a, f[1] - (float)b, f[2] - (float)c);
    }
    float p = lx_lerpf(v[0], v[1], w[0]), q = lx_lerpf(v[2], v[3], w[0]), r = lx_lerpf(v[4], v[5], w[0]), s = lx_lerpf(v[6], v[7], w[0]);
    return lx_lerpf(lx_lerpf(p, q, w[1]), lx_lerpf(r, s, w[1]), w[2]);
}
static void fx_volume(GpuImage *im, int n, VkFormat fmt, const void *px) {
    ImageDesc d = {(uint32_t)n, (uint32_t)n, (uint32_t)n, 1, 1, fmt, VK_IMAGE_USAGE_SAMPLED_BIT | VK_IMAGE_USAGE_TRANSFER_DST_BIT,
                   VK_IMAGE_ASPECT_COLOR_BIT, VK_IMAGE_VIEW_TYPE_3D, false, 0};
    image_create(im, &d);
    size_t bytes = (size_t)n * n * n * 4;
    GpuBuffer st;
    buffer_create(&st, bytes, VK_BUFFER_USAGE_TRANSFER_SRC_BIT, true);
    memcpy(st.mapped, px, bytes);
    VkCommandBuffer cmd = one_shot_begin();
    image_barrier(cmd, im->img, VK_IMAGE_ASPECT_COLOR_BIT, VK_IMAGE_LAYOUT_UNDEFINED, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL,
                  VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT, 0, VK_PIPELINE_STAGE_TRANSFER_BIT, VK_ACCESS_TRANSFER_WRITE_BIT, 0, 1, 1);
    VkBufferImageCopy region = {0};
    region.imageSubresource = (VkImageSubresourceLayers){VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1};
    region.imageExtent = (VkExtent3D){(uint32_t)n, (uint32_t)n, (uint32_t)n};
    vkCmdCopyBufferToImage(cmd, st.buf, im->img, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, 1, &region);
    image_barrier(cmd, im->img, VK_IMAGE_ASPECT_COLOR_BIT, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL,
                  VK_PIPELINE_STAGE_TRANSFER_BIT, VK_ACCESS_TRANSFER_WRITE_BIT, VK_PIPELINE_STAGE_VERTEX_SHADER_BIT | VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT,
                  VK_ACCESS_SHADER_READ_BIT, 0, 1, 1);
    one_shot_end(cmd);
    buffer_destroy(&st);
}
typedef struct { uint8_t *px; int n; } FxNoiseJob;
static uint8_t fx_u8(float v) { return (uint8_t)(lx_clampf(v, 0, 1) * 255.0f + 0.5f); }
static void fx_noise_slices(void *user, int begin, int end, int thread) {
    FxNoiseJob *j = user;
    LX_UNUSED(thread);
    int n = j->n;
    float k = 4.0f / (float)n;   /* four units across */
    for (int z = begin; z < end; z++) for (int y = 0; y < n; y++)
        for (int x = 0; x < n; x++) {
            float p[3] = {(float)x * k, (float)y * k, (float)z * k};
            float soft = 0, again = 0, bill = 0, a = 0.5f;
            for (int o = 0, f = 1; o < 4; o++, f *= 2, a *= 0.5f) {
                soft += a * fx_perlin(p[0] * f, p[1] * f, p[2] * f, 4 * f, 11u + (uint32_t)o);
                again += a * fx_perlin(p[0] * f, p[1] * f, p[2] * f, 4 * f, 71u + (uint32_t)o);
                bill += a * fabsf(fx_perlin(p[0] * f, p[1] * f, p[2] * f, 4 * f, 131u + (uint32_t)o));
            }
            float fine = fx_perlin(p[0] * 4, p[1] * 4, p[2] * 4, 16, 211u);
            uint8_t *o = j->px + (((size_t)z * n + y) * n + x) * 4;
            o[0] = fx_u8(soft * 0.95f + 0.5f);
            o[1] = fx_u8(1.0f - bill * 1.55f);
            o[2] = fx_u8(fine * 0.75f + 0.5f);
            o[3] = fx_u8(again * 0.95f + 0.5f);
        }
}
static void fx_curl_slices(void *user, int begin, int end, int thread) {
    FxNoiseJob *j = user;
    LX_UNUSED(thread);
    int n = j->n;
    float k = 4.0f / (float)n, h = 0.05f;
    for (int z = begin; z < end; z++) for (int y = 0; y < n; y++)
        for (int x = 0; x < n; x++) {
            float p[3] = {(float)x * k + 4, (float)y * k + 4, (float)z * k + 4}, d[3][3];   /* d[potential][axis] */
            for (int c = 0; c < 3; c++)
                for (int a = 0; a < 3; a++) {
                    float q[3] = {p[0], p[1], p[2]}, r[3] = {p[0], p[1], p[2]};
                    q[a] += h; r[a] -= h;
                    d[c][a] = (fx_perlin(q[0], q[1], q[2], 4, 301u + (uint32_t)c) - fx_perlin(r[0], r[1], r[2], 4, 301u + (uint32_t)c)) / (2 * h);
                }
            float v[3] = {d[2][1] - d[1][2], d[0][2] - d[2][0], d[1][0] - d[0][1]};
            int8_t *o = (int8_t *)j->px + (((size_t)z * n + y) * n + x) * 4;
            for (int c = 0; c < 3; c++) o[c] = (int8_t)(lx_clampf(v[c] * 0.5f, -1, 1) * 127.0f);
            o[3] = 0;
        }
}

static void fx_init(void) {
    memset(&FX, 0, sizeof FX);
    enum { N = 64, C = 32 };
    uint8_t *px = lx_alloc((size_t)N * N * N * 4);
    FxNoiseJob j = {px, N};
    lx_parallel_for(N, 4, fx_noise_slices, &j);
    fx_volume(&FX.noise, N, VK_FORMAT_R8G8B8A8_UNORM, px);
    j.n = C;
    lx_parallel_for(C, 4, fx_curl_slices, &j);
    fx_volume(&FX.curl, C, VK_FORMAT_R8G8B8A8_SNORM, px);
    lx_free(px);
    uint32_t *ix = lx_alloc(sizeof(uint32_t) * 6 * LX_PARTICLE_MAX), *o = ix;
    for (uint32_t i = 0; i < LX_PARTICLE_MAX; i++) {
        uint32_t v = i * 4;
        *o++ = v; *o++ = v + 1; *o++ = v + 2; *o++ = v; *o++ = v + 2; *o++ = v + 3;
    }
    FX.quads = upload_buffer(ix, sizeof(uint32_t) * 6 * LX_PARTICLE_MAX, VK_BUFFER_USAGE_INDEX_BUFFER_BIT);
    lx_free(ix);
    VkShaderStageFlags both = VK_SHADER_STAGE_VERTEX_BIT | VK_SHADER_STAGE_FRAGMENT_BIT;
    VkDescriptorSetLayoutBinding b[3] = {{0, VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, 1, both, NULL},
                                         {1, VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, 1, VK_SHADER_STAGE_FRAGMENT_BIT, NULL},
                                         {2, VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, 1, VK_SHADER_STAGE_VERTEX_BIT, NULL}};
    FX.set_layout = set_layout(b, 3);
    VkDescriptorSetLayoutBinding rb[6];
    for (uint32_t i = 0; i < 6; i++) rb[i] = (VkDescriptorSetLayoutBinding){i, VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, 1, VK_SHADER_STAGE_FRAGMENT_BIT, NULL};
    FX.rt_layout = set_layout(rb, 6);
    VkDescriptorSetLayout sets[4] = {R.scene_layout, FX.set_layout, R.probe_layout, FX.rt_layout};
    FX.layout = pipe_layout(sets, 4, 32, both);
    for (int f = 0; f < FRAMES; f++) {
        buffer_create(&FX.buf[f], FX_BUF_BYTES, VK_BUFFER_USAGE_STORAGE_BUFFER_BIT, true);
        FX.set[f] = alloc_set(FX.set_layout);
        write_storage(FX.set[f], 0, FX.buf[f].buf);
        write_image(FX.set[f], 1, FX.noise.view, R.linear_repeat, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL);
        write_image(FX.set[f], 2, FX.curl.view, R.linear_repeat, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL);
    }
    PipeDesc p;
    memset(&p, 0, sizeof p);
    p.vs = lx_spv_fx_vert; p.vs_size = sizeof lx_spv_fx_vert;
    p.layout = FX.layout;
    p.color = p.second = VK_FORMAT_R16G16B16A16_SFLOAT; p.color_count = 2;
    p.fs = lx_spv_fx_soft_frag; p.fs_size = sizeof lx_spv_fx_soft_frag; p.premul = true;
    pipeline_later(&FX.pipe[FX_SOFT], &p);
    p.fs = lx_spv_fx_liquid_frag; p.fs_size = sizeof lx_spv_fx_liquid_frag; p.premul = false; p.sum = true;
    pipeline_later(&FX.pipe[FX_LIQUID], &p);
    p.sum = false; p.premul = true; p.color_count = 1; p.color = R.hdr_format; p.second = 0;
    p.depth = R.depth_format; p.depth_test = true; p.compare = VK_COMPARE_OP_LESS_OR_EQUAL;
    p.fs = lx_spv_fx_sharp_frag; p.fs_size = sizeof lx_spv_fx_sharp_frag;
    pipeline_later(&FX.pipe[FX_SHARP], &p);
    p.fs = lx_spv_fx_haze_frag; p.fs_size = sizeof lx_spv_fx_haze_frag;
    pipeline_later(&FX.pipe[FX_HAZE], &p);
    p.depth_test = false;
    p.vs = lx_spv_fullscreen_vert; p.vs_size = sizeof lx_spv_fullscreen_vert;
    p.fs = lx_spv_fx_soft_comp_frag; p.fs_size = sizeof lx_spv_fx_soft_comp_frag;
    pipeline_later(&FX.pipe[FX_COMP_SOFT], &p);
    p.fs = lx_spv_fx_liquid_comp_frag; p.fs_size = sizeof lx_spv_fx_liquid_comp_frag;
    pipeline_later(&FX.pipe[FX_COMP_LIQUID], &p);
}
static void fx_ready(void) {   /* its shaders are built */
    FX.ready = FX.noise.img && FX.curl.img && FX.quads.buf;
    for (int i = 0; i < FX_PIPES; i++) if (!FX.pipe[i]) FX.ready = false;
    if (!FX.ready) LX_WARN("Particles can't be drawn on this graphics card");
}
static void fx_free(void) {
    image_destroy(&FX.noise);
    image_destroy(&FX.curl);
    buffer_destroy(&FX.quads);
    for (int f = 0; f < FRAMES; f++) buffer_destroy(&FX.buf[f]);
    for (int i = 0; i < FX_PIPES; i++) if (FX.pipe[i]) vkDestroyPipeline(R.device, FX.pipe[i], NULL);
    if (FX.layout) vkDestroyPipelineLayout(R.device, FX.layout, NULL);
    if (FX.set_layout) vkDestroyDescriptorSetLayout(R.device, FX.set_layout, NULL);
    if (FX.rt_layout) vkDestroyDescriptorSetLayout(R.device, FX.rt_layout, NULL);
    memset(&FX, 0, sizeof FX);
}

/* ---- the pictures effects are built up in: made the first time a view needs them ---- */
static void fx_target_free(LxRenderTarget *rt) {
    for (int i = 0; i < 2; i++) { image_destroy(&rt->fx_soft[i]); image_destroy(&rt->fx_liquid[i]); }
    image_destroy(&rt->fx_behind);
    if (rt->fx_set) vkFreeDescriptorSets(R.device, R.desc_pool, 1, &rt->fx_set);
    rt->fx_set = VK_NULL_HANDLE;
    rt->fx_quality = 0;
}
static bool fx_target(LxRenderTarget *rt, bool soft, bool liquid, bool behind) {
    int q = lx_clampi(R.settings.particle_quality, 0, 3) + 1;
    bool have = rt->fx_set && rt->fx_quality == q && (!soft || rt->fx_soft[0].img) && (!liquid || rt->fx_liquid[0].img) && (!behind || rt->fx_behind.img);
    if (have) return true;
    soft |= rt->fx_soft[0].img != VK_NULL_HANDLE;
    liquid |= rt->fx_liquid[0].img != VK_NULL_HANDLE;
    behind |= rt->fx_behind.img != VK_NULL_HANDLE;
    if (rt->fx_set) vkDeviceWaitIdle(R.device);
    fx_target_free(rt);
    static const int SOFT[] = {3, 2, 2, 1}, LIQUID[] = {2, 2, 1, 1};
    rt->fx_quality = q;
    ImageDesc d = {0, 0, 1, 1, 1, VK_FORMAT_R16G16B16A16_SFLOAT, VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT | VK_IMAGE_USAGE_SAMPLED_BIT,
                   VK_IMAGE_ASPECT_COLOR_BIT, VK_IMAGE_VIEW_TYPE_2D, false, 0};
    bool ok = true;
    rt->fx_sw = lx_maxi(1, (rt->iw + SOFT[q - 1] - 1) / SOFT[q - 1]); rt->fx_sh = lx_maxi(1, (rt->ih + SOFT[q - 1] - 1) / SOFT[q - 1]);
    rt->fx_lw = lx_maxi(1, (rt->iw + LIQUID[q - 1] - 1) / LIQUID[q - 1]); rt->fx_lh = lx_maxi(1, (rt->ih + LIQUID[q - 1] - 1) / LIQUID[q - 1]);
    for (int i = 0; i < 2; i++) {
        d.w = (uint32_t)rt->fx_sw; d.h = (uint32_t)rt->fx_sh;
        if (soft) ok = image_create(&rt->fx_soft[i], &d) && ok;
        d.w = (uint32_t)rt->fx_lw; d.h = (uint32_t)rt->fx_lh;
        if (liquid) ok = image_create(&rt->fx_liquid[i], &d) && ok;
    }
    if (behind) {
        d.w = (uint32_t)rt->iw; d.h = (uint32_t)rt->ih; d.fmt = R.hdr_format;
        d.usage = VK_IMAGE_USAGE_SAMPLED_BIT | VK_IMAGE_USAGE_TRANSFER_DST_BIT;
        ok = image_create(&rt->fx_behind, &d) && ok;
    }
    rt->fx_set = alloc_set(FX.rt_layout);
    const VkImageLayout RO = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;
    write_image(rt->fx_set, 0, rt->depth.view, R.point_clamp, VK_IMAGE_LAYOUT_DEPTH_STENCIL_READ_ONLY_OPTIMAL);
    write_image(rt->fx_set, 1, behind ? rt->fx_behind.view : R.white.view, R.linear_clamp, RO);
    for (uint32_t i = 0; i < 2; i++) {
        write_image(rt->fx_set, 2 + i, soft ? rt->fx_soft[i].view : R.white.view, R.linear_clamp, RO);
        write_image(rt->fx_set, 4 + i, liquid ? rt->fx_liquid[i].view : R.white.view, R.linear_clamp, RO);
    }
    if (!ok) fx_target_free(rt);
    return ok;
}

/* ---- gathering ---- */
static int fx_far_first(const void *a, const void *b) {
    const FxDraw *x = a, *y = b;
    if (x->key != y->key) return x->key < y->key ? 1 : -1;
    return x->order - y->order;
}
static void row(float *r, int k, float x, float y, float z, float w) { r += k * 4; r[0] = x; r[1] = y; r[2] = z; r[3] = w; }

/* how many slots a layer cycles through, and the real numbers behind them */
static int fx_slots(const LxParticles *p, int i, const int *slots, float *rate, float *per) {
    const LxParticleLayer *l = &p->layers[i];
    int most = l->look == LX_LOOK_DEBRIS ? LX_PARTICLE_MAX / 6 : LX_PARTICLE_MAX;
    float amount = lx_clampf(p->amount, 0, 10);
    *per = lx_maxf(1, floorf(l->count * amount + 0.5f));
    if (l->from == LX_FROM_END && l->from_layer >= 0 && l->from_layer < p->count && l->from_layer != i) {
        int up = lx_maxi(1, slots[l->from_layer]);
        *per = lx_clampf(*per, 1, floorf((float)most / (float)lx_mini(up, most)));
        return lx_mini(up * (int)*per, most);
    }
    if (l->burst && l->from == LX_FROM_SOURCE) {
        int waves = l->every > 0 ? (int)ceilf((l->life + l->lasts) / lx_maxf(l->every, 0.02f)) + 1 : 1;
        waves = lx_clampi(waves, 1, 256);
        *per = lx_minf(*per, floorf((float)most / (float)waves));
        return waves * (int)*per;
    }
    float r = lx_maxf(l->rate * amount, 0);
    if (r * l->life > (float)(most - 2)) r = (float)(most - 2) / l->life;
    *rate = r;
    return r > 0 ? (int)ceilf(r * l->life) + 1 : 0;
}

static void fx_collect(LxScene *s, const LxRenderView *view, const SceneUBO *ubo) {
    FX.draws = 0;
    memset(FX.kinds, 0, sizeof FX.kinds);
    if (!FX.ready) return;
    if (FX.frame != R.frame_serial) { FX.frame = R.frame_serial; FX.used = 0; }
    float *buf = FX.buf[R.frame].mapped;
    LxFrustum fr = lx_frustum_from_matrix(ubo->view_proj);
    bool persp = view->proj.m[15] < 0.5f;
    static const float FEWER[] = {0.55f, 0.8f, 1, 1};
    float quality = FEWER[lx_clampi(R.settings.particle_quality, 0, 3)];
    for (int e = 1; e < s->count; e++) {
        LxEntityData *d = &s->entities[e];
        if (!d->alive || !d->active || !(d->comps & LX_COMP_PARTICLES) || !d->fx || !d->fx->playing || !d->fx->count || entity_hidden(s, d)) continue;
        const LxParticles *p = d->fx;
        const LxParticlesRun *run = d->fx_run;
        LxVec3 pos = lx_v3(d->world.m[12], d->world.m[13], d->world.m[14]);
        LxVec3 sc3 = lx_mat4_scale_of(&d->world);
        float scale = p->size * lx_maxf(1e-3f, (sc3.x + sc3.y + sc3.z) / 3.0f);
        float strayed = 0;
        if (run->moved) for (int i = 0; i < LX_PFX_HIST; i++) strayed = lx_maxf(strayed, lx_len3(lx_sub3(run->pos[i], pos)));
        float dist = lx_len3(lx_sub3(pos, view->eye));
        /* the whole effect at a glance: out of view, or too small to matter? */
        bool seen = false;
        float reach[LX_PARTICLE_LAYERS];
        for (int i = 0; i < p->count; i++) {
            reach[i] = lx_particle_layer_radius(p, i) * (scale / lx_maxf(p->size, 1e-3f)) + strayed;
            if (p->layers[i].on && lx_frustum_test_sphere(&fr, pos, reach[i])) seen = true;
        }
        if (!seen) { R.stats.instances_culled++; continue; }
        VkDeviceSize need = ((VkDeviceSize)p->count * FX_ROWS + LX_PFX_HIST * 2) * 16;
        if (FX.used + need > FX_BUF_BYTES) {
            if (!FX.lost_note) LX_WARN("Too many particle layers in view at once: some aren't drawn");
            FX.lost_note = true;
            break;
        }
        int first = (int)(FX.used / 16), hist = first + p->count * FX_ROWS;
        FX.used += need;
        for (int i = 0; i < LX_PFX_HIST; i++) {
            float *h = buf + (hist + i * 2) * 4;
            h[0] = run->pos[i].x; h[1] = run->pos[i].y; h[2] = run->pos[i].z; h[3] = 0;
            h[4] = run->rot[i].x; h[5] = run->rot[i].y; h[6] = run->rot[i].z; h[7] = run->rot[i].w;
        }
        LxQuat q = lx_entity_world_rotation(s, lx_entity_make((uint32_t)e, d->generation & 0xfffu));
        int slots[LX_PARTICLE_LAYERS] = {0};
        float rate[LX_PARTICLE_LAYERS] = {0}, per[LX_PARTICLE_LAYERS] = {0};
        for (int pass = 0; pass < 3; pass++)   /* partners first, whichever order they stand in */
            for (int i = 0; i < p->count; i++) slots[i] = fx_slots(p, i, slots, &rate[i], &per[i]);
        for (int i = 0; i < p->count; i++) {
            const LxParticleLayer *l = &p->layers[i];
            float *r = buf + (first + i * FX_ROWS) * 4;
            int from = l->from != LX_FROM_SOURCE && l->from_layer >= 0 && l->from_layer < p->count && l->from_layer != i ? l->from_layer : -1;
            bool burst = l->burst && l->from != LX_FROM_TRAIL;
            float all = R.settings.lod_enabled && persp ? lx_clampf(reach[i] * view->proj.m[5] / lx_maxf(dist, 0.01f) * 5.0f, 0.2f, 1) : 1;
            float share = all * quality;
            bool soft = l->look == LX_LOOK_SMOKE || l->look == LX_LOOK_FLAME;
            LxVec3 t = p->tint;
            row(r, 0, p->time, 0, p->stop_time >= 0 ? p->stop_time : 1e9f, (float)(i * 131 + 7));
            row(r, 1, (float)slots[i], burst ? 1.0f : 0.0f, rate[i] > 0 ? 1.0f / rate[i] : 1.0f, 0);
            row(r, 2, l->life, l->life_vary * 0.95f, per[i], l->every > 0 ? lx_maxf(l->every, 0.02f) : 0);
            row(r, 3, l->lasts, l->delay, from >= 0 ? (float)(first + from * FX_ROWS) : -1.0f, from >= 0 ? (float)l->from : 0);
            row(r, 4, (float)l->area, l->area_size.x, l->area_size.y, l->area_size.z);
            row(r, 5, l->offset.x, l->offset.y, l->offset.z, l->shell);
            row(r, 6, (float)l->path, l->path_radius, l->path_speed, l->path_height);
            row(r, 7, (float)lx_maxi(l->path_arms, 1), l->speed, l->speed_vary, l->spread * LX_DEG2RAD);
            row(r, 8, l->direction.x, l->direction.y, l->direction.z, l->outward);
            row(r, 9, l->gravity, l->drag, l->turbulence, lx_maxf(l->turbulence_size, 0.02f));
            row(r, 10, l->turbulence_speed, l->swirl, l->pull, (float)l->floor);
            row(r, 11, ubo->weather_b[0] * l->wind, 0, ubo->weather_b[1] * l->wind, run->floor_y);
            row(r, 12, l->size, l->size_end, l->size_vary * 0.95f, l->stretch);
            row(r, 13, l->spin, (float)l->facing, (float)l->look, (float)l->shape);
            row(r, 14, l->color.x * t.x, l->color.y * t.y, l->color.z * t.z, l->brightness * (l->brightness > 1 || (l->look != LX_LOOK_SHAPE) ? p->brightness : 1));
            row(r, 15, l->color_mid.x * t.x, l->color_mid.y * t.y, l->color_mid.z * t.z, l->opacity);
            row(r, 16, l->color_end.x * t.x, l->color_end.y * t.y, l->color_end.z * t.z, l->twinkle);
            row(r, 17, l->fade_in, l->fade_out, l->detail, l->inner_glow * p->brightness);
            row(r, 18, l->bounce, run->moved && !l->local ? (float)LX_PFX_HIST : 0, run->hist_dt, run->hist_t);
            row(r, 19, pos.x, pos.y, pos.z, l->local);
            row(r, 20, q.x, q.y, q.z, q.w);
            row(r, 21, scale, share, soft || l->look == LX_LOOK_LIQUID ? 1.0f / sqrtf(lx_maxf(share, 0.3f)) : 1.0f, 0);
            float rise = (l->speed + lx_maxf(-l->gravity, 0) * l->life * 0.5f) * scale;
            row(r, 22, (float)hist, lx_maxf(rise, 0.3f * scale), 0, 0);
            row(r, 23, 0, 0, 0, 0);
            if (!l->on || !slots[i] || p->time < (from >= 0 ? 0 : l->delay) || !lx_frustum_test_sphere(&fr, pos, reach[i])) continue;
            if (persp && lx_maxf(l->size, l->size_end) * scale * view->proj.m[5] / lx_maxf(dist - reach[i], 0.05f) < 0.0004f) continue;   /* under half a pixel, all of it */
            if (FX.draws >= FX_MAX_DRAWS) continue;
            int kind = soft ? FX_SOFT : l->look == LX_LOOK_LIQUID ? FX_LIQUID : l->look == LX_LOOK_HAZE ? FX_HAZE : FX_SHARP;
            FX.draw[FX.draws++] = (FxDraw){first + i * FX_ROWS, slots[i], l->look, kind, dist, i};
            FX.kinds[kind]++;
        }
    }
    if (FX.draws > 1) qsort(FX.draw, (size_t)FX.draws, sizeof FX.draw[0], fx_far_first);
}

/* ---- drawing ---- */
static void fx_bind(VkCommandBuffer cmd, LxRenderTarget *rt, VkDescriptorSet scene, uint32_t ubo_off) {
    VkDescriptorSet sets[4] = {scene, FX.set[R.frame], R.probe_set, rt->fx_set};
    vkCmdBindDescriptorSets(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, FX.layout, 0, 4, sets, 1, &ubo_off);
    vkCmdBindIndexBuffer(cmd, FX.quads.buf, 0, VK_INDEX_TYPE_UINT32);
}
static void fx_draw_kind(VkCommandBuffer cmd, int kind, int w, int h, float pixels) {
    if (!FX.kinds[kind]) return;
    vkCmdBindPipeline(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, FX.pipe[kind]);
    for (int i = 0; i < FX.draws; i++) {
        const FxDraw *d = &FX.draw[i];
        if (d->kind != kind) continue;
        struct { int32_t a[4]; float b[4]; } pc = {{d->base, d->count, 0, 0}, {1.0f / (float)w, 1.0f / (float)h, pixels, 0}};
        vkCmdPushConstants(cmd, FX.layout, VK_SHADER_STAGE_VERTEX_BIT | VK_SHADER_STAGE_FRAGMENT_BIT, 0, 32, &pc);
        uint32_t quads = (uint32_t)d->count * (d->look == LX_LOOK_DEBRIS ? 6u : 1u);
        vkCmdDrawIndexed(cmd, quads * 6, 1, 0, 0, 0);
        R.stats.draw_calls++;
        R.stats.particles += d->count;
    }
}
static void fx_small_pass(VkCommandBuffer cmd, LxRenderTarget *rt, GpuImage im[2], int w, int h, int kind, VkDescriptorSet scene, uint32_t ubo_off, float pixels) {
    VkRenderingAttachmentInfo a[2];
    memset(a, 0, sizeof a);
    for (int i = 0; i < 2; i++) {
        image_barrier(cmd, im[i].img, VK_IMAGE_ASPECT_COLOR_BIT, VK_IMAGE_LAYOUT_UNDEFINED, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL,
                      VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT, 0, VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT,
                      VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT | VK_ACCESS_COLOR_ATTACHMENT_READ_BIT, 0, 1, 1);
        a[i].sType = VK_STRUCTURE_TYPE_RENDERING_ATTACHMENT_INFO;
        a[i].imageView = im[i].view;
        a[i].imageLayout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL;
        a[i].loadOp = VK_ATTACHMENT_LOAD_OP_CLEAR;
        a[i].storeOp = VK_ATTACHMENT_STORE_OP_STORE;
    }
    VkRenderingInfo ri = {VK_STRUCTURE_TYPE_RENDERING_INFO};
    ri.renderArea.extent = (VkExtent2D){(uint32_t)w, (uint32_t)h};
    ri.layerCount = 1;
    ri.colorAttachmentCount = 2;
    ri.pColorAttachments = a;
    vkCmdBeginRendering(cmd, &ri);
    VkViewport vp = {0, 0, (float)w, (float)h, 0, 1};
    VkRect2D sc = {{0, 0}, {(uint32_t)w, (uint32_t)h}};
    vkCmdSetViewport(cmd, 0, 1, &vp);
    vkCmdSetScissor(cmd, 0, 1, &sc);
    fx_bind(cmd, rt, scene, ubo_off);
    fx_draw_kind(cmd, kind, w, h, pixels);
    vkCmdEndRendering(cmd);
    for (int i = 0; i < 2; i++)
        image_barrier(cmd, im[i].img, VK_IMAGE_ASPECT_COLOR_BIT, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL,
                      VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT, VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT, VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT,
                      VK_ACCESS_SHADER_READ_BIT, 0, 1, 1);
}

/* the picture is a colour attachment and the depth buffer read-only, before and after */
static void fx_run(VkCommandBuffer cmd, LxRenderTarget *rt, const LxRenderView *view, VkDescriptorSet scene, uint32_t ubo_off) {
    if (!FX.draws) return;
    bool soft = FX.kinds[FX_SOFT] > 0, liquid = FX.kinds[FX_LIQUID] > 0, haze = FX.kinds[FX_HAZE] > 0;
    if (!fx_target(rt, soft, liquid, liquid || haze)) return;
    /* the light maps are read once per particle, in the vertex shader: they have to be finished by then */
    VkMemoryBarrier mb = {VK_STRUCTURE_TYPE_MEMORY_BARRIER};
    mb.srcAccessMask = VK_ACCESS_DEPTH_STENCIL_ATTACHMENT_WRITE_BIT | VK_ACCESS_TRANSFER_WRITE_BIT;
    mb.dstAccessMask = VK_ACCESS_SHADER_READ_BIT;
    vkCmdPipelineBarrier(cmd, VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT | VK_PIPELINE_STAGE_LATE_FRAGMENT_TESTS_BIT | VK_PIPELINE_STAGE_TRANSFER_BIT,
                         VK_PIPELINE_STAGE_VERTEX_SHADER_BIT, 0, 1, &mb, 0, NULL, 0, NULL);
    float per_px = view->proj.m[5] * 0.5f;   /* picture heights per metre, one metre away */
    if (soft) fx_small_pass(cmd, rt, rt->fx_soft, rt->fx_sw, rt->fx_sh, FX_SOFT, scene, ubo_off, per_px * (float)rt->fx_sh);
    if (liquid) fx_small_pass(cmd, rt, rt->fx_liquid, rt->fx_lw, rt->fx_lh, FX_LIQUID, scene, ubo_off, per_px * (float)rt->fx_lh);
    if (liquid || haze) {   /* what's behind, to look through */
        image_barrier(cmd, rt->hdr.img, VK_IMAGE_ASPECT_COLOR_BIT, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL,
                      VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT, VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT, VK_PIPELINE_STAGE_TRANSFER_BIT, VK_ACCESS_TRANSFER_READ_BIT, 0, 1, 1);
        image_barrier(cmd, rt->fx_behind.img, VK_IMAGE_ASPECT_COLOR_BIT, VK_IMAGE_LAYOUT_UNDEFINED, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL,
                      VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT, 0, VK_PIPELINE_STAGE_TRANSFER_BIT, VK_ACCESS_TRANSFER_WRITE_BIT, 0, 1, 1);
        VkImageCopy c = {0};
        c.srcSubresource = c.dstSubresource = (VkImageSubresourceLayers){VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1};
        c.extent = (VkExtent3D){(uint32_t)rt->iw, (uint32_t)rt->ih, 1};
        vkCmdCopyImage(cmd, rt->hdr.img, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, rt->fx_behind.img, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, 1, &c);
        image_barrier(cmd, rt->fx_behind.img, VK_IMAGE_ASPECT_COLOR_BIT, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL,
                      VK_PIPELINE_STAGE_TRANSFER_BIT, VK_ACCESS_TRANSFER_WRITE_BIT, VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT, VK_ACCESS_SHADER_READ_BIT, 0, 1, 1);
        image_barrier(cmd, rt->hdr.img, VK_IMAGE_ASPECT_COLOR_BIT, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL,
                      VK_PIPELINE_STAGE_TRANSFER_BIT, 0, VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT,
                      VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT | VK_ACCESS_COLOR_ATTACHMENT_READ_BIT, 0, 1, 1);
    } else   /* the same picture is drawn on again: after what the last pass wrote */
        image_barrier(cmd, rt->hdr.img, VK_IMAGE_ASPECT_COLOR_BIT, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL,
                      VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT, VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT, VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT,
                      VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT | VK_ACCESS_COLOR_ATTACHMENT_READ_BIT, 0, 1, 1);
    VkRenderingAttachmentInfo ca = {VK_STRUCTURE_TYPE_RENDERING_ATTACHMENT_INFO}, da = {VK_STRUCTURE_TYPE_RENDERING_ATTACHMENT_INFO};
    ca.imageView = rt->hdr.view;
    ca.imageLayout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL;
    ca.loadOp = da.loadOp = VK_ATTACHMENT_LOAD_OP_LOAD;
    ca.storeOp = da.storeOp = VK_ATTACHMENT_STORE_OP_STORE;
    da.imageView = rt->depth.view;
    da.imageLayout = VK_IMAGE_LAYOUT_DEPTH_STENCIL_READ_ONLY_OPTIMAL;
    VkRenderingInfo ri = {VK_STRUCTURE_TYPE_RENDERING_INFO};
    ri.renderArea.extent = (VkExtent2D){(uint32_t)rt->iw, (uint32_t)rt->ih};
    ri.layerCount = 1;
    ri.colorAttachmentCount = 1;
    ri.pColorAttachments = &ca;
    ri.pDepthAttachment = &da;
    vkCmdBeginRendering(cmd, &ri);
    VkViewport vp = {0, 0, (float)rt->iw, (float)rt->ih, 0, 1};
    VkRect2D sc = {{0, 0}, {(uint32_t)rt->iw, (uint32_t)rt->ih}};
    vkCmdSetViewport(cmd, 0, 1, &vp);
    vkCmdSetScissor(cmd, 0, 1, &sc);
    fx_bind(cmd, rt, scene, ubo_off);
    float pixels = per_px * (float)rt->ih;
    fx_draw_kind(cmd, FX_HAZE, rt->iw, rt->ih, pixels);
    for (int k = 0; k < 2; k++) {
        if (!(k ? liquid : soft)) continue;
        struct { int32_t a[4]; float b[4]; } pc = {{(k ? rt->fx_lw : rt->fx_sw) < rt->iw, 0, 0, 0}, {1.0f / (float)rt->iw, 1.0f / (float)rt->ih, pixels, 0}};
        vkCmdBindPipeline(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, FX.pipe[k ? FX_COMP_LIQUID : FX_COMP_SOFT]);
        vkCmdPushConstants(cmd, FX.layout, VK_SHADER_STAGE_VERTEX_BIT | VK_SHADER_STAGE_FRAGMENT_BIT, 0, 32, &pc);
        vkCmdDraw(cmd, 3, 1, 0, 0);
    }
    fx_draw_kind(cmd, FX_SHARP, rt->iw, rt->ih, pixels);
    vkCmdEndRendering(cmd);
}
