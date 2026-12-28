/* Lux Forge buildings (included by test_main.c): the plan's rules, and thousands of random buildings */
/* what the ground storey's walls should come to (their tops, less their openings) and what they do; -1 if there's a gap */
static float walls_expected(const LxForgePlan *src, float *made) {
    LxForgePlan *p = lx_forge_plan_copy(src);
    LxForgeMesh m;
    memset(&m, 0, sizeof m);
    p->floors = p->bars = p->trims = false;
    p->roof = LX_FORGE_ROOF_NONE;
    p->stair_count = 0;
    p->levels = 1;
    for (int w = p->wall_count - 1; w >= 0; w--) if (lx_forge_wall_level(p, w)) lx_forge_plan_remove_wall(p, w);
    for (int i = 0; i < p->opening_count; i++) if (p->openings[i].kind == LX_FORGE_GRAND_DOORWAY) p->openings[i].kind = LX_FORGE_DOORWAY;
    lx_forge_build_plan_view(&m, p, LX_FORGE_SHOW_ALL, 0);
    float want = 0, H = p->heights[0];
    for (int f = 0; f < m.face_count; f++) {
        LxVec3 n = lx_forge_poly_normal(&m, FC(&m, f), m.faces[f].count);
        bool top = n.y > 0;
        for (int k = 0; k < m.faces[f].count; k++) top &= NEAR(m.points[FC(&m, f)[k]].y, H, 1e-4f);
        if (top) want += n.y * 0.5f * H;
    }
    for (int i = 0; i < p->opening_count; i++) {
        float lo, hi, y0, y1;
        const LxForgeOpening *o = &p->openings[i];
        if (!lx_forge_opening_rect(p, i, &lo, &hi, &y0, &y1)) continue;
        float w = hi - lo, area = w * (y1 - y0);
        if (o->kind == LX_FORGE_ARCHWAY || o->kind == LX_FORGE_ARCHED_WINDOW) {   /* half an ellipse, in twelve pieces */
            float rise = lx_minf(w * 0.5f, (y1 - y0) * 0.6f);
            area = w * (y1 - y0 - rise) + 6 * sinf(LX_PI / 12) * w * 0.5f * rise;
        }
        want -= area * p->walls[o->wall].thickness;
    }
    *made = lx_forge_is_closed(&m) || !m.face_count ? forge_volume(&m) : -1;
    forge_free(&m);
    lx_forge_plan_free(p);
    return want;
}
/* openings, trims and all, stay on their wall and off each other */
static bool openings_clear(const LxForgePlan *p) {
    float t = p->trims ? p->trim_width : 0;
    for (int i = 0; i < p->opening_count; i++) {
        float lo, hi, y0, y1, l2, h2, a, b;
        if (!lx_forge_opening_rect(p, i, &lo, &hi, &y0, &y1)) continue;
        if (lo - t < -1e-3f || hi + t > lx_forge_wall_length(p, p->openings[i].wall) + 1e-3f) return false;
        for (int k = 0; k < i; k++)
            if (p->openings[k].wall == p->openings[i].wall && lx_forge_opening_rect(p, k, &l2, &h2, &a, &b) && lo - 2 * t < h2 && l2 - 2 * t < hi) return false;
    }
    return true;
}
static void read_forge_lines(LxForgeMesh *m, char *text) {
    for (char *line = text, *end; line && (end = strchr(line, '\n')); line = end + 1) {
        *end = 0;
        char *eq = strstr(line, " =");
        if (!eq) continue;
        *eq = 0;
        lx_forge_read(m, line + 6, eq[2] ? eq + 3 : "");
    }
}

static void test_buildings(void) {
    LxForgeMesh m;
    LxForgeShapeDesc d;
    memset(&m, 0, sizeof m);
    lx_forge_shape_defaults(&d, LX_FORGE_BUILDING);
    lx_forge_make_shape(&m, &d);
    LxForgePlan *p = m.plan;
    CHECK(p && p->wall_count == 4 && p->opening_count == 2 && lx_forge_is_closed(&m), "a new Building: a room with a doorway and a window, watertight");
    float made, want = walls_expected(p, &made), plain = (6.2f * 4.2f - 5.8f * 3.8f) * 2.8f - 0.2f * (1.0f * 2.1f + 1.2f * 1.2f);
    CHECK(NEAR(made, plain, 1e-3f) && NEAR(want, plain, 1e-3f), "its walls are exactly the size they should be (%g, %g, %g)", made, want, plain);
    CHECK(!lx_forge_add_wall(&m, 0, lx_v2(1, -2), lx_v2(1, 2)) && m.plan->wall_count == 7 && m.plan->node_count == 6, "a wall across joins on at both ends");
    CHECK(lx_forge_is_closed(&m) && openings_clear(m.plan), "still watertight, openings clear of the new corners");
    CHECK(lx_forge_add_wall(&m, 0, lx_v2(1.15f, -2), lx_v2(1.15f, 2)) && m.plan->wall_count == 7, "one right beside it isn't let in, and nothing changes");
    int w = 0;
    for (int i = 0; i < m.plan->wall_count; i++) if (lx_forge_wall_length(m.plan, i) > lx_forge_wall_length(m.plan, w)) w = i;
    float L = lx_forge_wall_length(m.plan, w);
    for (int i = m.plan->opening_count - 1; i >= 0; i--) lx_forge_plan_remove_opening(m.plan, i);
    int put = lx_forge_add_opening(&m, w, LX_FORGE_WINDOW, 1.0f);
    CHECK(put == 0, "a window goes in");
    LxForgeOpening o = m.plan->openings[0];
    o.at = 100;
    CHECK(lx_forge_plan_fit(m.plan, 0, &o) && o.at + o.width * 0.5f + 0.1f + 0.1f < L && o.at > L * 0.5f, "pushed past the end, it stops before the corner, trim and all (%g of %g)", o.at, L);
    o.width = 50;
    CHECK(lx_forge_plan_fit(m.plan, 0, &o) && o.width < L, "made too wide, it's as wide as the wall takes (%g)", o.width);
    LxForgeStairs s = lx_forge_stairs_default(m.plan, 0);
    s.length = 2.4f; s.x = -0.9f; s.z = -1.3f;
    CHECK(lx_forge_add_stairs(&m, s) != NULL, "no stairs without a storey to go up to");
    CHECK(!lx_forge_add_storey(&m) && m.plan->levels == 2, "add a storey");
    const char *why = lx_forge_add_stairs(&m, s);
    CHECK(!why && m.plan->stair_count == 1 && lx_forge_is_closed(&m), "stairs up to it, with a way through its floor (%s)", why ? why : "ok");
    s.x = 1;
    CHECK(lx_forge_add_stairs(&m, s) && m.plan->stair_count == 1, "but not through a wall");
    s.x = -1.9f; s.z = 1;
    CHECK(lx_forge_add_stairs(&m, s) && m.plan->stair_count == 1, "nor with a wall right at their foot");
    for (int r = 0; r < LX_FORGE_ROOF_COUNT; r++) {
        m.plan->roof = r;
        lx_forge_build_plan(&m);
        CHECK(lx_forge_is_closed(&m) && forge_volume(&m) > 0, "roof %d is watertight", r);
    }
    LxStrBuf sb;
    LxForgeMesh back;
    memset(&sb, 0, sizeof sb);
    memset(&back, 0, sizeof back);
    lx_forge_write(&sb, &m);
    read_forge_lines(&back, sb.data);
    lx_free(sb.data);
    lx_forge_build_plan(&back);
    CHECK(back.face_count == m.face_count && NEAR(forge_volume(&back), forge_volume(&m), 1e-3f), "saved and loaded: the same (%d, %d faces)", back.face_count, m.face_count);
    forge_free(&back);
    CHECK(!lx_forge_remove_storey(&m, 1) && m.plan->levels == 1 && !m.plan->stair_count && lx_forge_is_closed(&m), "take the storey off: its stairs go too");
    forge_free(&m);

    uint32_t seed = 4242;
    int runs = getenv("LUXORA_BUILDING_RUNS") ? atoi(getenv("LUXORA_BUILDING_RUNS")) : 300, open = 0, odd = 0, crowd = 0, view = 0, total = 0, refused = 0;
    #define R(n) bevel_rnd(&seed, n)
    #define RF(a, b) ((a) + ((b) - (a)) * (float)R(1000) / 999.0f)
    for (int run = 0; run < runs; run++) {
        memset(&m, 0, sizeof m);
        lx_forge_make_shape(&m, &d);
        m.plan->trims = R(4) != 0;
        m.plan->panes = R(2) != 0;
        m.plan->roof = R(LX_FORGE_ROOF_COUNT);
        float g = run % 2 ? 0.5f : 0.001f;
        for (int step = 0; step < 14; step++) {
            int level = R(m.plan->levels), op = R(10);
            const char *no = NULL;
            LxVec2 a, b;
            a.x = roundf(RF(-6, 6) / g) * g; a.y = roundf(RF(-6, 6) / g) * g;
            b.x = roundf(RF(-6, 6) / g) * g; b.y = roundf(RF(-6, 6) / g) * g;
            if (op < 2) no = lx_forge_add_wall(&m, level, a, b);
            else if (op == 2) no = lx_forge_add_room(&m, level, a, b);
            else if (op < 6) {
                int k = R(m.plan->wall_count), kind = R(LX_FORGE_OPENING_COUNT);
                lx_forge_add_opening(&m, k, kind, RF(0, 1) * lx_forge_wall_length(m.plan, k));
            } else if (op == 6) no = lx_forge_add_storey(&m);
            else if (op == 7) {
                LxForgeStairs st = lx_forge_stairs_default(m.plan, level);
                st.x = a.x; st.z = a.y; st.turn = R(4);
                no = lx_forge_add_stairs(&m, st);
            } else {
                LxForgePlan *q = lx_forge_plan_copy(m.plan);
                lx_forge_plan_move_node(q, R(q->node_count), a.x, a.y);
                no = lx_forge_plan_try(&m, q);
            }
            refused += no != NULL;
            total++;
            bool o1 = !lx_forge_is_closed(&m), o2 = !openings_clear(m.plan);
            want = walls_expected(m.plan, &made);
            bool o3 = !(fabsf(want - made) < 0.002f + want * 3e-4f);
            LxForgeMesh in;
            memset(&in, 0, sizeof in);
            lx_forge_build_plan_view(&in, m.plan, LX_FORGE_SHOW_INSIDE, level);
            view += !lx_forge_is_closed(&in);
            forge_free(&in);
            if ((o1 || o2 || o3) && getenv("LUXORA_BUILDING_SHOW") && open + odd + crowd < atoi(getenv("LUXORA_BUILDING_SHOW"))) {
                printf("run %d step %d op %d: open %d crowded %d walls %g for %g\n", run, step, op, o1, o2, made, want);
                memset(&sb, 0, sizeof sb);
                lx_forge_write(&sb, &m);
                puts(sb.data);
                lx_free(sb.data);
            }
            open += o1; crowd += o2; odd += o3;
            if (o1 || o2 || o3) break;
        }
        forge_free(&m);
    }
    #undef R
    #undef RF
    printf("buildings: %d random plans (%d changes refused), %d open, %d walls the wrong size, %d crowded, %d inside views open\n", total, refused, open, odd, crowd, view);
    CHECK(!open && !odd && !crowd && !view, "random buildings hold together (%d open, %d odd, %d crowded, %d views, of %d)", open, odd, crowd, view, total);
}

/* a character in a building, walking the way a game walks it: speeding up smoothly, gravity all the time */
static LxVec3 walk_in(LxScene *s, LxEntity ch, LxVec3 from, LxVec3 dir, float speed, float metres, float hz) {
    lx_entity_set_position(s, ch, from);
    lx_scene_update_transforms(s);
    float dt = 1 / hz, vy = 0, v = 0;
    for (int f = 0, n = (int)((metres / speed + 0.5f) * hz); f < n; f++) {
        v += (speed - v) * (1 - expf(-14 * dt));
        if (lx_character_grounded(s, ch) && vy < 0) vy = -2;
        vy -= 18 * dt;
        lx_character_move(s, ch, lx_v3(dir.x * v * dt, vy * dt, dir.z * v * dt));
    }
    return lx_entity_world_position(s, ch);
}
static void test_character_in_building(void) {
    LxScene *s = lx_scene_create("House");
    LxEntity g = lx_spawn_primitive(s, LX_PRIM_PLANE, "Ground", lx_v3(0, 0, 0));
    lx_entity_set_scale(s, g, lx_v3(60, 1, 60));
    LxEntity b = lx_spawn_forge(s, LX_FORGE_BUILDING, NULL, lx_v3(0, 0, 0)), ch = lx_entity_create(s, "Player");
    LxForgeMesh *m = lx_get_forge(s, b);
    lx_forge_plan_try(m, lx_forge_plan_new());
    lx_forge_add_room(m, 0, lx_v2(-5, -4), lx_v2(5, 4));
    for (int w = 0; w < m->plan->wall_count; w++)
        if (m->plan->nodes[m->plan->walls[w].a].z > 3 && m->plan->nodes[m->plan->walls[w].b].z > 3) { lx_forge_add_opening(m, w, LX_FORGE_DOORWAY, 5); break; }
    CHECK(!lx_forge_add_storey(m), "a storey");
    LxForgeStairs st = lx_forge_stairs_default(m->plan, 0);
    st.x = -1.5f; st.z = -3.4f;
    const char *why = lx_forge_add_stairs(m, st);
    CHECK(!why, "stairs (%s)", why ? why : "ok");
    lx_forge_changed(s, b);
    LxCharacterController *cc = lx_add_character(s, ch);
    static const float HZ[] = {30, 60, 144}, R[] = {0.3f, 0.35f, 0.45f}, V[] = {0.4f, 1.5f, 3, 6};
    int doors = 0, ups = 0, downs = 0, all = 0;
    for (int body = 0; body < 2; body++) {
        if (body) lx_add_rigidbody(s, b);   /* a building stays a building */
        for (int h = 0; h < 3; h++)
            for (int r = 0; r < 3; r++)
                for (int v = 0; v < 4; v++) {
                    cc = lx_get_character(s, ch);
                    cc->radius = R[r];
                    all++;
                    LxVec3 p = walk_in(s, ch, lx_v3(0.03f, 0.02f, 6), lx_v3(0, 0, -1), V[v], 3.5f, HZ[h]);
                    doors += p.z < 3;
                    p = walk_in(s, ch, lx_v3(-4.3f, 0.05f, -3.4f), lx_v3(1, 0, 0), V[v], 5.5f, HZ[h]);
                    ups += p.y > 3.0f && p.x > 0.4f;
                    p = walk_in(s, ch, lx_v3(1.4f, 3.07f, -3.4f), lx_v3(-1, 0, 0), V[v], 5.2f, HZ[h]);
                    downs += p.y < 0.1f && p.x < -3;
                }
    }
    CHECK(doors == all, "characters walk in at the door at any speed, size and frame rate (%d of %d)", doors, all);
    CHECK(ups == all, "and up the stairs (%d of %d)", ups, all);
    CHECK(downs == all, "and down again (%d of %d)", downs, all);
    lx_scene_destroy(s);
}
