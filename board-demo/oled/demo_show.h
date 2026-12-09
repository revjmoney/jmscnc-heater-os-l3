/* demo_show.h: the playlist and the show runner (name tags, transitions, pacing).
 * run_show() calls show_present() for every frame after packing C into fb, and stops when
 * show_stop() says so. In render mode the clock is simulated at a fixed frame rate. */

typedef struct { const char *name; float secs; void (*init)(void); void (*draw)(float t, float dt); } Demo;

static Demo DEMOS[] = {
    {"", 7.5f, intro_init, intro_draw},
    {"STARFIELD", 14, star_init, star_draw},
    {"PLASMA", 13, plasma_init, plasma_draw},
    {"SOLIDS", 15, solids_init, solids_draw},
    {"FIRE", 15, fire_init, fire_draw},
    {"TUNNEL", 13, tunnel_init, tunnel_draw},
    {"DONUT", 12, donut_init, donut_draw},
    {"METABALLS", 12, meta_init, meta_draw},
    {"ROTOZOOM", 12, roto_init, roto_draw},
    {"BOUNCER", 13, bounce_init, bounce_draw},
    {"SCROLLER", 16, scroll_init, scroll_draw},
    {"GLENZ", 12, glenz_init, glenz_draw},
    {"MANDELBROT", 17, mandel_init, mandel_draw},
    {"TWISTER", 12, twist_init, twist_draw},
    {"VOXEL", 16, voxel_init, voxel_draw},
    {"LIFE", 21, life_init, life_draw},
    {"ACIDWARP", 38, acid_init, acid_draw},
    {"VECTOR BALLS", 16, vball_init, vball_draw},
    {"MOIRE", 13, moire_init, moire_draw},
    {"RAIN", 14, rain_init, rain_draw},
    {"DOT MORPH", 17.5f, dmorph_init, dmorph_draw},
    {"RIPPLES", 13, ripple_init, ripple_draw},
    {"OUTRUN", 14, outrun_init, outrun_draw},
    {"JULIA", 14, julia_init, julia_draw},
    {"RAYCASTER", 20, ray_init, ray_draw},
    {"SHADEBOBS", 12, bobs_add_init, shadebob_draw},
    {"FOUNTAIN", 12, fountain_init, fountain_draw},
    {"LORENZ", 14, lorenz_init, lorenz_draw},
    {"KALEIDOSCOPE", 13, kal_init, kal_draw},
    {"DOT TUNNEL", 12, dtun_init, dtun_draw},
    {"SCOPE", 15, scope_init, scope_draw},
    {"IFS MORPH", 16, ifs_init, ifs_draw},
    {"SPIROGRAPH", 14, spiro_init, spiro_draw},
    {"MAZE", 18, maze_init, maze_draw},
    {"TREE", 13, tree_init, tree_draw},
    {"ANTS", 14, ants_init, ants_draw},
    {"RULES", 20.8f, ca_init, ca_draw},
    {"SNOWFALL", 20, snow_init, snow_draw},
    {"FLOW", 14, flow_init, flow_draw},
    {"BOBS", 14, bobs_init, bobs_draw},
    {"FIREWORKS", 17, fw_init, fw_draw},
    {"ROTATOCAM", 17, rc_init, rc_draw},
    {"JMSCNC", 15, jm_init, jm_draw},
    {"", 21, outro_init, outro_draw},
};

static int (*show_present)(void);
static int (*show_stop)(void);
static int show_sim;          /* 1: simulated clock (render to file) */
static float show_fps = 60;   /* frame cap (live) or fixed rate (render) */
static int show_label = 1;
static int show_count;        /* frames presented */
static int show_once;         /* render: one pass, print the index to stderr */
static FILE *show_log;        /* live: fps per effect */

static void pack_fb(void) {
    for (int p = 0; p < 8; p++)
        for (int x = 0; x < DW; x++) {
            uint8_t b = 0;
            for (int k = 0; k < 8; k++) b |= C[p * 8 + k][x] << k;
            fb[p][x] = b;
        }
}

static void name_tag(const char *s, float t) {
    if (!show_label || !s[0] || t > 2.6f) return;
    int w = tw(s, 1) + 5;
    float k = t < 0.3f ? smooth(t / 0.3f) : t > 2.25f ? smooth((2.6f - t) / 0.35f) : 1;
    int x0 = (int)(-w + k * w);
    for (int y = 53; y < DH; y++) hspan(y, x0, x0 + w, y == 53 ? 0 : 1);
    pset(x0 + w, 54, 0); /* rounded corner */
    dtext(x0 + 2, 55, s, 1, 0);
}

/* transition masks: 1 = show the new demo at (x, y) for progress p in 0..1 */
static int tmask(int kind, int x, int y, float p) {
    switch (kind) {
    case 0: return NZ[y][x] < p * 256;                                     /* dissolve */
    case 1: return x + 8 * S(y * 0.25f + p * 6) < p * 150 - 10;           /* wavy wipe */
    case 2: { int dx = x - 64, dy = (y - 32) * 2; return dx * dx + dy * dy < p * p * 5500; } /* iris */
    case 3: return (y & 7) < p * 8.5f;                                     /* blinds */
    default: return ((x >> 3) + (y >> 3) * 3) % 16 < p * 16.5f;           /* checker blocks */
    }
}

static double show_clock(void) { return now(); }
static void show_sleep(double s) {
    if (s <= 0) return;
    struct timespec ts = {(time_t)s, (long)((s - (time_t)s) * 1e9)};
    nanosleep(&ts, 0);
}

/* only < 0: the whole show, looping; otherwise that one demo, looping */
/* text effects run as long as their text needs (every word on screen) */
_Static_assert(sizeof DEMOS / sizeof DEMOS[0] == NDEMOS, "update NDEMOS in oled.c");
static void fit_text_lengths(void) {
    for (int i = 0; i < NDEMOS; i++) {
        if (!strcmp(DEMOS[i].name, "SCROLLER")) DEMOS[i].secs = (strlen(SCROLL_MSG) * 18 + DW) / 62.0f + 1;
        if (DEMOS[i].draw == outro_draw) DEMOS[i].secs = outro_end() + 1.6f;
    }
}

static void run_show(int only) {
    static uint8_t PREV[DH][DW], KEEP[DH][DW];
    fit_text_lengths();
    int have_prev = 0, kind = 0;
    core_init();
    for (int idx = only >= 0 ? only : 0;; idx = only >= 0 ? only : (idx + 1) % NDEMOS) {
        if (show_once && have_prev && (only >= 0 || idx == 0)) return;
        const Demo *d = &DEMOS[idx];
        if (show_once) fprintf(stderr, "%d %s\n", show_count, d->name[0] ? d->name : idx ? "OUTRO" : "INTRO");
        d->init();
        double t0 = show_clock(), last = t0;
        int start_count = show_count;
        float t = 0, dt = show_fps > 0 ? 1.0f / show_fps : 1.0f / 60;
        memset(C, 0, sizeof C);
        while (t < d->secs) {
            d->draw(t, dt);
            memcpy(KEEP, C, sizeof C); /* effects that keep their picture must not see tags or wipes */
            if (have_prev && t < 0.6f) {
                float p = smooth(t / 0.6f);
                for (int y = 0; y < DH; y++)
                    for (int x = 0; x < DW; x++)
                        if (!tmask(kind, x, y, p)) C[y][x] = PREV[y][x];
            }
            name_tag(d->name, t);
            pack_fb();
            if (show_present()) return;
            memcpy(C, KEEP, sizeof C);
            show_count++;
            if (show_stop && show_stop()) return;
            if (show_sim) { t += 1.0f / show_fps; dt = 1.0f / show_fps; continue; }
            double n = show_clock();
            if (show_fps > 0) show_sleep(1.0 / show_fps - (n - last)); /* 0 = no cap: as fast as the bus goes */
            n = show_clock();
            dt = (float)(n - last);
            if (dt > 0.1f) dt = 0.1f;
            last = n;
            t = (float)(n - t0);
        }
        if (show_log && !show_sim) { fprintf(show_log, "%-13s %5.1f fps\n", d->name[0] ? d->name : "INTRO/OUTRO", (show_count - start_count) / t); fflush(show_log); }
        memcpy(PREV, C, sizeof C);
        have_prev = 1;
        kind = (kind + 1) % 5;
    }
}
