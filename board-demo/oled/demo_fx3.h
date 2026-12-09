/* demo_fx3.h: fractals, simulations, generative art, and the outro. */

/* ===== MANDELBROT: a deep zoom into the seahorse valley ===== */
static void mandel_init(void) {}
static void mandel_draw(float t, float dt) {
    (void)dt;
    /* single precision is enough down to this zoom (pixel step > 1e-5), and much faster on the A8 */
    const float cx = -0.743643887f, cy = 0.131825904f;
    float w = 3.2f * expf(-t * 0.45f), h = w * 0.5f;
    int maxit = 40 + (int)(t * 6);
    float sx = w / DW, sy = h / DH;
    for (int y = 0; y < DH; y++) {
        float ci = cy - h / 2 + y * sy;
        for (int x = 0; x < DW; x++) {
            float cr = cx - w / 2 + x * sx, zr = 0, zi = 0, r2 = 0, i2 = 0;
            float q = (cr - 0.25f) * (cr - 0.25f) + ci * ci; /* main cardioid and period-2 bulb: inside */
            if (q * (q + cr - 0.25f) < 0.25f * ci * ci || (cr + 1) * (cr + 1) + ci * ci < 0.0625f) { G[y][x] = 0; continue; }
            int it = 0;
            while (it < maxit && r2 + i2 < 64) { zi = 2 * zr * zi + ci; zr = r2 - i2 + cr; r2 = zr * zr; i2 = zi * zi; it++; }
            if (it >= maxit) { G[y][x] = 0; continue; }
            float mu = it + 1 - log2f(logf(r2 + i2) * 0.5f);
            G[y][x] = g8(tri(sqrtf(mu) * 0.42f - t * 0.04f) * 255);
        }
    }
    dither();
}

/* ===== JULIA: the set morphs as c circles the main cardioid ===== */
static void julia_init(void) {}
static void julia_draw(float t, float dt) {
    (void)dt;
    float a = 3.15f + 0.55f * S(t * 0.33f), cr = 0.7885f * Cs(a), ci = 0.7885f * S(a);
    float zoom = 1.0f + 0.25f * S(t * 0.4f);
    for (int y = 0; y < DH; y++)
        for (int x = 0; x < DW; x++) {
            float zr = (x - 64) / 36.0f / zoom, zi = (y - 32) / 36.0f / zoom;
            int it = 0;
            float r2 = zr * zr, i2 = zi * zi;
            while (it < 36 && r2 + i2 < 16) { zi = 2 * zr * zi + ci; zr = r2 - i2 + cr; r2 = zr * zr; i2 = zi * zi; it++; }
            if (it >= 36) { G[y][x] = 255; continue; }
            float mu = it + 1 - log2f(logf(r2 + i2) * 0.5f);
            G[y][x] = g8(mu * 9);
        }
    dither();
}

/* ===== LIFE: Conway's game; soup, then glider guns, then soup again ===== */
static uint8_t LF[2][DH][DW], LG[DH][DW];
static int lf_cur;
static float lf_acc;
static int lf_phase;
static const uint8_t GOSPER[36][2] = {{24, 0}, {22, 1}, {24, 1}, {12, 2}, {13, 2}, {20, 2}, {21, 2}, {34, 2}, {35, 2}, {11, 3},
    {15, 3}, {20, 3}, {21, 3}, {34, 3}, {35, 3}, {0, 4}, {1, 4}, {10, 4}, {16, 4}, {20, 4}, {21, 4}, {0, 5}, {1, 5}, {10, 5},
    {14, 5}, {16, 5}, {17, 5}, {22, 5}, {24, 5}, {10, 6}, {16, 6}, {24, 6}, {11, 7}, {15, 7}, {12, 8}, {13, 8}};
static void life_soup(void) {
    for (int y = 0; y < DH; y++) for (int x = 0; x < DW; x++) LF[lf_cur][y][x] = (rnd() % 100) < 33;
}
static void life_init(void) { lf_cur = 0; lf_acc = 0; lf_phase = 0; memset(LG, 0, sizeof LG); life_soup(); }
static void life_draw(float t, float dt) {
    int want = t < 7 ? 0 : t < 15 ? 1 : 2;
    if (want != lf_phase) {
        lf_phase = want;
        if (want == 1) {
            memset(LF[lf_cur], 0, sizeof LF[0]);
            for (int i = 0; i < 36; i++) { LF[lf_cur][4 + GOSPER[i][1]][2 + GOSPER[i][0]] = 1; LF[lf_cur][50 - GOSPER[i][1]][125 - GOSPER[i][0]] = 1; }
        } else life_soup();
    }
    lf_acc += dt * 24;
    while (lf_acc >= 1) {
        lf_acc -= 1;
        int n = lf_cur ^ 1;
        for (int y = 0; y < DH; y++) {
            int ya = (y + DH - 1) % DH, yb = (y + 1) % DH;
            for (int x = 0; x < DW; x++) {
                int xa = (x + DW - 1) & (DW - 1), xb = (x + 1) & (DW - 1);
                int c = LF[lf_cur][ya][xa] + LF[lf_cur][ya][x] + LF[lf_cur][ya][xb] + LF[lf_cur][y][xa] + LF[lf_cur][y][xb] +
                        LF[lf_cur][yb][xa] + LF[lf_cur][yb][x] + LF[lf_cur][yb][xb];
                int alive = LF[lf_cur][y][x];
                LF[n][y][x] = c == 3 || (alive && c == 2);
                if (alive && !LF[n][y][x]) LG[y][x] = 120; /* fresh ghost */
            }
        }
        lf_cur = n;
        for (int y = 0; y < DH; y++) for (int x = 0; x < DW; x++) LG[y][x] = LG[y][x] * 200 >> 8;
    }
    for (int y = 0; y < DH; y++) for (int x = 0; x < DW; x++) G[y][x] = LF[lf_cur][y][x] ? 255 : LG[y][x];
    dither();
}

/* ===== RAIN: falling alien glyphs with fading trails ===== */
#define MCOLS 32
#define MROWS 11
static uint16_t MG[64];
static uint8_t MCELL[MROWS][MCOLS];
static float mhead[MCOLS], mspeed[MCOLS], mlen[MCOLS];
static void rain_init(void) {
    for (int i = 0; i < 64; i++) { uint16_t g; do g = rnd() & 0x7FFF; while (__builtin_popcount(g) < 6 || __builtin_popcount(g) > 10); MG[i] = g; }
    for (int y = 0; y < MROWS; y++) for (int x = 0; x < MCOLS; x++) MCELL[y][x] = rnd() & 63;
    for (int c = 0; c < MCOLS; c++) { mhead[c] = -frnd() * 14; mspeed[c] = 5 + frnd() * 10; mlen[c] = 4 + frnd() * 8; }
}
static void rain_draw(float t, float dt) {
    memset(G, 0, sizeof G);
    for (int c = 0; c < MCOLS; c++) {
        mhead[c] += mspeed[c] * dt;
        if (mhead[c] - mlen[c] > MROWS) { mhead[c] = -frnd() * 6; mspeed[c] = 5 + frnd() * 10; mlen[c] = 4 + frnd() * 8; }
        if ((rnd() & 15) == 0) MCELL[rnd() % MROWS][c] = rnd() & 63;
        for (int r = 0; r < MROWS; r++) {
            float d = mhead[c] - r;
            if (d < 0 || d > mlen[c]) continue;
            int b = d < 1 ? 255 : g8((1 - d / mlen[c]) * 200 + 30);
            uint16_t g = MG[MCELL[r][c]];
            for (int gy = 0; gy < 5; gy++)
                for (int gx = 0; gx < 3; gx++)
                    if (g >> (gy * 3 + gx) & 1) { int x = c * 4 + gx, y = r * 6 + gy; if (y < DH) G[y][x] = b; }
        }
    }
    dither();
    if (t > 4.5f && t < 12.5f) {
        const char *s = "THE BOARD IS ALIVE";
        int n = (int)((t - 4.5f) * 9), len = (int)strlen(s);
        char b[24];
        if (n > len) n = len;
        memcpy(b, s, n); b[n] = 0;
        int x = (DW - tw(s, 1)) / 2;
        for (int y = 26; y < 38; y++) hspan(y, x - 3, x + tw(s, 1) + 2, 0);
        dtext(x, 28, b, 1, 1);
    }
}

/* ===== RIPPLES: a wave simulation refracting a tiled pool floor ===== */
static int16_t WA[DH][DW], WB[DH][DW];
static uint8_t POOL[DH][DW];
static float rp_next;
static void ripple_init(void) {
    memset(WA, 0, sizeof WA); memset(WB, 0, sizeof WB); rp_next = 0;
    memset(C, 0, sizeof C);
    ctext(20, "L3+", 3, 1);
    for (int y = 0; y < DH; y++)
        for (int x = 0; x < DW; x++) POOL[y][x] = C[y][x] ? 255 : 0;
}
static void ripple_draw(float t, float dt) {
    (void)dt;
    if (t >= rp_next) {
        rp_next = t + 0.5f + frnd() * 0.6f;
        int x = 4 + rnd() % 120, y = 4 + rnd() % 56;
        for (int dy = -2; dy <= 2; dy++) for (int dx = -2; dx <= 2; dx++) WA[y + dy][x + dx] = -1600;
    }
    for (int y = 1; y < DH - 1; y++)
        for (int x = 1; x < DW - 1; x++) {
            int n = ((WA[y - 1][x] + WA[y + 1][x] + WA[y][x - 1] + WA[y][x + 1]) >> 1) - WB[y][x];
            WB[y][x] = (int16_t)(n - (n >> 5));
        }
    for (int y = 1; y < DH - 1; y++)
        for (int x = 1; x < DW - 1; x++) {
            int gx = WB[y][x - 1] - WB[y][x + 1], gy = WB[y - 1][x] - WB[y + 1][x];
            int sx = x + (gx >> 4), sy = y + (gy >> 4);
            if (sx < 0) sx = 0;
            if (sx >= DW) sx = DW - 1;
            if (sy < 0) sy = 0;
            if (sy >= DH) sy = DH - 1;
            G[y][x] = g8((POOL[sy][sx] ? 235 : 18) + (gx + gy) * 0.4f);
        }
    memcpy(G[0], G[1], DW); memcpy(G[DH - 1], G[DH - 2], DW);
    for (int y = 0; y < DH; y++) { G[y][0] = G[y][1]; G[y][DW - 1] = G[y][DW - 2]; }
    static int16_t TMPW[DH][DW]; /* swap: the new field becomes current, current becomes previous */
    memcpy(TMPW, WA, sizeof WA); memcpy(WA, WB, sizeof WA); memcpy(WB, TMPW, sizeof WA);
    dither();
}

/* ===== FOUNTAIN: glowing sparks with gravity and bounce ===== */
#define NPT 520
static float ptx[NPT], pty[NPT], pvx[NPT], pvy[NPT], plife[NPT];
static void fountain_init(void) { memset(G, 0, sizeof G); for (int i = 0; i < NPT; i++) plife[i] = 0; }
static void fountain_draw(float t, float dt) {
    gfade(205);
    int spawn = 16;
    float ex = 64 + 40 * S(t * 0.3f);
    for (int i = 0; i < NPT && spawn; i++)
        if (plife[i] <= 0) {
            float a = -PI_F / 2 + 0.55f * S(t * 1.4f) + srnd() * 0.18f, v = 62 + frnd() * 18;
            ptx[i] = ex; pty[i] = 62; pvx[i] = Cs(a) * v; pvy[i] = S(a) * v; plife[i] = 2.2f + frnd(); spawn--;
        }
    for (int i = 0; i < NPT; i++) {
        if (plife[i] <= 0) continue;
        plife[i] -= dt;
        pvy[i] += 70 * dt;
        ptx[i] += pvx[i] * dt; pty[i] += pvy[i] * dt;
        if (pty[i] > 63) { pty[i] = 63; pvy[i] *= -0.45f; pvx[i] *= 0.8f; }
        if (ptx[i] < 0 || ptx[i] > 127) pvx[i] = -pvx[i];
        gadd((int)ptx[i], (int)pty[i], plife[i] > 1 ? 255 : (int)(plife[i] * 255));
    }
    dither();
}

/* ===== SCOPE: Lissajous figures on a phosphor screen ===== */
static void scope_init(void) { memset(G, 0, sizeof G); }
static void scope_draw(float t, float dt) {
    (void)dt;
    gfade(175);
    static const float R[6][2] = {{1, 2}, {3, 2}, {3, 4}, {5, 4}, {1, 3}, {5, 6}};
    int i = (int)(t / 2.5f) % 6, j = (i + 1) % 6;
    float k = smooth(fmodf(t, 2.5f) - 1.5f);
    float a = lerpf(R[i][0], R[j][0], k), b = lerpf(R[i][1], R[j][1], k), d = t * 0.9f;
    int px = 0, py = 0;
    for (int n = 0; n <= 500; n++) {
        float s = n * TAU_F / 500;
        int x = 64 + (int)(56 * S(a * s + d)), y = 32 + (int)(28 * S(b * s));
        if (n) gline(px, py, x, y, 255);
        px = x; py = y;
    }
    dither();
    for (int x = 0; x < DW; x += 4) { pset(x, 32, 1); if (x % 16 == 0) for (int y = 0; y < DH; y += 4) pset(x, y, 1); }
}

/* ===== SPIROGRAPH: two pens drawing hypotrochoids ===== */
static float sp_s, sp_R[2], sp_r[2], sp_d[2];
static void spiro_new(void) {
    for (int k = 0; k < 2; k++) { sp_R[k] = 5 + rnd() % 6; sp_r[k] = 1 + rnd() % 4; if (sp_r[k] >= sp_R[k]) sp_r[k] = sp_R[k] - 1; sp_d[k] = 0.5f + frnd() * 2.5f; }
    sp_s = 0;
}
static void spiro_init(void) { memset(C, 0, sizeof C); spiro_new(); }
static void spiro_draw(float t, float dt) {
    float cyc = fmodf(t, 7);
    if (cyc < dt * 1.5f && t > 1) { memset(C, 0, sizeof C); spiro_new(); }
    if (cyc > 6.2f) { /* dissolve away */
        int th = (int)((cyc - 6.2f) / 0.8f * 256);
        for (int y = 0; y < DH; y++) for (int x = 0; x < DW; x++) if (NZ[y][x] < th) C[y][x] = 0;
        return;
    }
    for (int n = 0; n < 60; n++, sp_s += 0.035f)
        for (int k = 0; k < 2; k++) {
            float R = sp_R[k], r = sp_r[k], d = sp_d[k], sc = 29 / (R - r + d);
            float x = (R - r) * Cs(sp_s) + d * Cs((R - r) / r * sp_s), y = (R - r) * S(sp_s) - d * S((R - r) / r * sp_s);
            pset(32 + k * 64 + (int)(x * sc), 32 + (int)(y * sc), 1);
        }
}

/* ===== TREE: a fractal tree in the wind under a moon, leaves blowing ===== */
static float lvx[40], lvy[40];
static void tree_init(void) { for (int i = 0; i < 40; i++) { lvx[i] = frnd() * 128; lvy[i] = frnd() * 64; } }
static void branch(float x, float y, float a, float len, int depth, float t) {
    float wind = (0.012f + 0.014f * S(t * 0.7f)) * (depth + 1) * S(t * 1.9f + depth * 0.7f);
    float aa = a + wind;
    float x2 = x + Cs(aa) * len, y2 = y + S(aa) * len;
    dline((int)x, (int)y, (int)x2, (int)y2, 1);
    if (depth >= 9) {
        for (int k = 0; k < 3; k++) pset((int)x2 + (int)(rnd() % 3) - 1, (int)y2 + (int)(rnd() % 3) - 1, 1);
        return;
    }
    float spread = 0.38f + 0.06f * S(t * 0.5f);
    branch(x2, y2, aa - spread, len * 0.74f, depth + 1, t);
    branch(x2, y2, aa + spread * 0.9f, len * 0.7f, depth + 1, t);
}
static void tree_draw(float t, float dt) {
    memset(C, 0, sizeof C);
    fcircle(104, 13, 8, 1); fcircle(100, 11, 7, 0); /* crescent moon */
    for (int i = 0; i < 12; i++) pset((i * 37 + 5) % 90, (i * 13 + 2) % 30, 1);
    hspan(63, 0, DW - 1, 1);
    for (int x = 0; x < DW; x += 3) pset(x + (int)(S(t * 2 + x) * 1.5f), 62, 1);
    rs = 777;
    branch(56, 63, -PI_F / 2, 15, 0, t);
    rs = (uint32_t)(t * 1000) | 1;
    for (int i = 0; i < 40; i++) { /* blowing leaves */
        lvx[i] += dt * (18 + 10 * S(t + i)); lvy[i] += dt * (6 + 4 * S(t * 2 + i));
        if (lvx[i] > 130 || lvy[i] > 63) { lvx[i] = 20 + frnd() * 60; lvy[i] = 10 + frnd() * 30; }
        pset((int)lvx[i], (int)lvy[i], 1);
        if (i & 1) pset((int)lvx[i] + 1, (int)lvy[i], 1);
    }
}

/* ===== ANTS: three of Langton's ants building highways ===== */
static int ax_[3], ay_[3], ad_[3];
static void ants_init(void) {
    memset(C, 0, sizeof C);
    for (int i = 0; i < 3; i++) { ax_[i] = 30 + i * 34; ay_[i] = 20 + i * 12; ad_[i] = i; }
}
static void ants_draw(float t, float dt) {
    (void)t; (void)dt;
    for (int s = 0; s < 160; s++)
        for (int i = 0; i < 3; i++) {
            int on = C[ay_[i]][ax_[i]];
            ad_[i] = (ad_[i] + (on ? 3 : 1)) & 3;
            C[ay_[i]][ax_[i]] = !on;
            ax_[i] = (ax_[i] + DIRX[ad_[i]] + DW) % DW;
            ay_[i] = (ay_[i] + DIRY[ad_[i]] + DH) % DH;
        }
}

/* ===== RULES: elementary cellular automata scrolling up ===== */
static const uint8_t RULES[8] = {30, 90, 110, 150, 18, 73, 105, 126};
static int ca_rule = -1;
static void ca_init(void) { memset(C, 0, sizeof C); ca_rule = -1; }
static void ca_draw(float t, float dt) {
    (void)dt;
    int r = (int)(t / 2.6f) % 8;
    static uint8_t row[DW];
    if (r != ca_rule) {
        ca_rule = r;
        memset(row, 0, sizeof row);
        if (r & 1) for (int x = 0; x < DW; x++) row[x] = rnd() & 1; else row[DW / 2] = 1;
    }
    uint8_t nr[DW];
    for (int x = 0; x < DW; x++) {
        int p = row[(x + DW - 1) & 127] << 2 | row[x] << 1 | row[(x + 1) & 127];
        nr[x] = RULES[r] >> p & 1;
    }
    memcpy(row, nr, DW);
    memmove(C[0], C[1], sizeof C - DW);
    memcpy(C[DH - 1], row, DW);
    char l[12];
    snprintf(l, sizeof l, "RULE %d", RULES[r]);
    for (int y = 0; y < 10; y++) hspan(y, 0, tw(l, 1) + 3, 0);
    dtext(2, 1, l, 1, 1);
}

/* ===== IFS: chaos-game fractals morphing: fern, triangle, dragon, tree ===== */
static const float IFS[4][4][7] = {
    {{0, 0, 0, 0.16f, 0, 0, 0.01f}, {0.85f, 0.04f, -0.04f, 0.85f, 0, 1.6f, 0.85f}, {0.2f, -0.26f, 0.23f, 0.22f, 0, 1.6f, 0.07f}, {-0.15f, 0.28f, 0.26f, 0.24f, 0, 0.44f, 0.07f}},
    {{0.5f, 0, 0, 0.5f, 0, 0, 0.34f}, {0.5f, 0, 0, 0.5f, 1, 0, 0.33f}, {0.5f, 0, 0, 0.5f, 0.5f, 0.866f, 0.33f}, {0.5f, 0, 0, 0.5f, 0, 0, 0}},
    {{0.5f, -0.5f, 0.5f, 0.5f, 0, 0, 0.5f}, {-0.5f, -0.5f, 0.5f, -0.5f, 1, 0, 0.5f}, {0.5f, -0.5f, 0.5f, 0.5f, 0, 0, 0}, {0.5f, -0.5f, 0.5f, 0.5f, 0, 0, 0}},
    {{0, 0, 0, 0.5f, 0, 0, 0.05f}, {0.42f, -0.42f, 0.42f, 0.42f, 0, 0.2f, 0.4f}, {0.42f, 0.42f, -0.42f, 0.42f, 0, 0.2f, 0.4f}, {0.1f, 0, 0, 0.1f, 0, 0.2f, 0.15f}}};
static float ifs_bx0, ifs_bx1, ifs_by0, ifs_by1;
static uint16_t IH[DH][DW];
static void ifs_init(void) { ifs_bx0 = -3; ifs_bx1 = 3; ifs_by0 = 0; ifs_by1 = 10; }
static void ifs_draw(float t, float dt) {
    (void)dt;
    int a = (int)(t / 4) % 4, b = (a + 1) % 4;
    float k = smooth((fmodf(t, 4) - 2.6f) / 1.4f), M[4][7], cum[4], acc = 0;
    for (int i = 0; i < 4; i++) { for (int j = 0; j < 7; j++) M[i][j] = lerpf(IFS[a][i][j], IFS[b][i][j], k); acc += M[i][6]; cum[i] = acc; }
    memset(IH, 0, sizeof IH);
    float x = 0, y = 0, nx0 = 1e9f, nx1 = -1e9f, ny0 = 1e9f, ny1 = -1e9f;
    float sx = (ifs_bx1 - ifs_bx0), sy = (ifs_by1 - ifs_by0), sc = fminf(120 / (sx > 1e-3f ? sx : 1e-3f), 60 / (sy > 1e-3f ? sy : 1e-3f));
    float ox = 64 - (ifs_bx0 + ifs_bx1) / 2 * sc, oy = 32 + (ifs_by0 + ifs_by1) / 2 * sc;
    for (int n = 0; n < 26000; n++) {
        float r = frnd() * acc;
        int m = r < cum[0] ? 0 : r < cum[1] ? 1 : r < cum[2] ? 2 : 3;
        float x2 = M[m][0] * x + M[m][1] * y + M[m][4];
        y = M[m][2] * x + M[m][3] * y + M[m][5];
        x = x2;
        if (fabsf(x) > 100 || fabsf(y) > 100) { x = y = 0; continue; }
        if (n < 20) continue;
        if (x < nx0) nx0 = x;
        if (x > nx1) nx1 = x;
        if (y < ny0) ny0 = y;
        if (y > ny1) ny1 = y;
        int px = (int)(ox + x * sc), py = (int)(oy - y * sc);
        if ((unsigned)px < DW && (unsigned)py < DH && IH[py][px] < 60000) IH[py][px]++;
    }
    ifs_bx0 += (nx0 - ifs_bx0) * 0.2f; ifs_bx1 += (nx1 - ifs_bx1) * 0.2f;
    ifs_by0 += (ny0 - ifs_by0) * 0.2f; ifs_by1 += (ny1 - ifs_by1) * 0.2f;
    for (int yy = 0; yy < DH; yy++) for (int xx = 0; xx < DW; xx++) G[yy][xx] = IH[yy][xx] ? g8(70 + logf((float)IH[yy][xx]) * 60) : 0;
    dither();
}

/* ===== MAZE: carve a maze live, flood it, show the path ===== */
#define MW 20
#define MH 10
static uint8_t MZW[MH][MW]; /* bits: 1 east open, 2 south open, 4 visited */
static int mz_stack[MW * MH], mz_sp, mz_dist[MH][MW], mz_q[MW * MH], mz_qh, mz_qt, mz_stage;
static float mz_acc, mz_hold;
static void mz_reset(void) {
    memset(MZW, 0, sizeof MZW);
    mz_sp = 0; mz_stack[mz_sp++] = 0; MZW[0][0] = 4; mz_stage = 0; mz_acc = 0; mz_hold = 0;
}
static void maze_init(void) { mz_reset(); }
static int mz_open(int x, int y, int d) { /* 0 E,1 S,2 W,3 N */
    if (d == 0) return x < MW - 1 && (MZW[y][x] & 1);
    if (d == 1) return y < MH - 1 && (MZW[y][x] & 2);
    if (d == 2) return x > 0 && (MZW[y][x - 1] & 1);
    return y > 0 && (MZW[y - 1][x] & 2);
}
static void maze_draw(float t, float dt) {
    (void)t;
    mz_acc += dt;
    if (mz_stage == 0) {
        while (mz_acc > 0.012f && mz_sp) {
            mz_acc -= 0.012f;
            int c = mz_stack[mz_sp - 1], x = c % MW, y = c / MW, opts[4], no = 0;
            for (int d = 0; d < 4; d++) {
                int nx = x + DIRX[d], ny = y + DIRY[d];
                if (nx >= 0 && ny >= 0 && nx < MW && ny < MH && !(MZW[ny][nx] & 4)) opts[no++] = d;
            }
            if (!no) { mz_sp--; continue; }
            int d = opts[rnd() % no], nx = x + DIRX[d], ny = y + DIRY[d];
            if (d == 0) MZW[y][x] |= 1; else if (d == 1) MZW[y][x] |= 2; else if (d == 2) MZW[ny][nx] |= 1; else MZW[ny][nx] |= 2;
            MZW[ny][nx] |= 4;
            mz_stack[mz_sp++] = ny * MW + nx;
        }
        if (!mz_sp) { mz_stage = 1; memset(mz_dist, -1, sizeof mz_dist); mz_qh = mz_qt = 0; mz_q[mz_qt++] = 0; mz_dist[0][0] = 0; mz_acc = 0; }
    } else if (mz_stage == 1) {
        while (mz_acc > 0.008f && mz_qh < mz_qt) {
            mz_acc -= 0.008f;
            int c = mz_q[mz_qh++], x = c % MW, y = c / MW;
            for (int d = 0; d < 4; d++)
                if (mz_open(x, y, d)) {
                    int nx = x + DIRX[d], ny = y + DIRY[d];
                    if (mz_dist[ny][nx] < 0) { mz_dist[ny][nx] = mz_dist[y][x] + 1; mz_q[mz_qt++] = ny * MW + nx; }
                }
        }
        if (mz_qh >= mz_qt) { mz_stage = 2; mz_hold = 0; }
    } else {
        mz_hold += dt;
        if (mz_hold > 3) mz_reset();
    }
    /* draw: walls white, 3 px units */
    memset(C, 0, sizeof C);
    memset(G, 0, sizeof G);
    for (int y = 0; y < MH; y++)
        for (int x = 0; x < MW; x++) {
            int bx = 2 + x * 6, by = 1 + y * 6;
            if (mz_stage >= 1 && mz_dist[y][x] >= 0) {
                int g = 60 + (mz_dist[y][x] * 7) % 120;
                for (int yy = 0; yy < 4; yy++) for (int xx = 0; xx < 4; xx++) G[by + 1 + yy][bx + 1 + xx] = g;
                if (mz_open(x, y, 0)) for (int yy = 0; yy < 4; yy++) for (int xx = 4; xx < 7; xx++) G[by + 1 + yy][bx + 1 + xx] = g;
                if (mz_open(x, y, 1)) for (int yy = 4; yy < 7; yy++) for (int xx = 0; xx < 4; xx++) G[by + 1 + yy][bx + 1 + xx] = g;
            }
        }
    dither();
    for (int y = 0; y < MH; y++)
        for (int x = 0; x < MW; x++) {
            int bx = 2 + x * 6, by = 1 + y * 6;
            int vis = MZW[y][x] & 4;
            if (!vis) { for (int yy = 0; yy <= 6; yy++) hspan(by + yy, bx, bx + 6, 1); continue; }
            if (!(MZW[y][x] & 1) || x == MW - 1) for (int yy = 0; yy <= 6; yy++) pset(bx + 6, by + yy, 1);
            if (!(MZW[y][x] & 2) || y == MH - 1) hspan(by + 6, bx, bx + 6, 1);
            if (x == 0) for (int yy = 0; yy <= 6; yy++) pset(bx, by + yy, 1);
            if (y == 0) hspan(by, bx, bx + 6, 1);
        }
    if (mz_stage == 0 && mz_sp) { /* the carving head */
        int c = mz_stack[mz_sp - 1];
        for (int yy = 2; yy < 5; yy++) hspan(1 + c / MW * 6 + yy, 2 + c % MW * 6 + 2, 2 + c % MW * 6 + 4, 1);
    }
    if (mz_stage == 2) { /* walk back from the far corner along decreasing distance */
        int x = MW - 1, y = MH - 1;
        while ((x || y) && mz_dist[y][x] > 0) {
            int px = 2 + x * 6 + 3, py = 1 + y * 6 + 3, moved = 0;
            for (int d = 0; d < 4 && !moved; d++)
                if (mz_open(x, y, d)) {
                    int nx = x + DIRX[d], ny = y + DIRY[d];
                    if (mz_dist[ny][nx] == mz_dist[y][x] - 1) {
                        dline(px, py, 2 + nx * 6 + 3, 1 + ny * 6 + 3, ((int)(mz_hold * 6) & 1) || mz_hold > 1.2f);
                        x = nx; y = ny; moved = 1;
                    }
                }
            if (!moved) break;
        }
    }
}

/* ===== SNOWFALL: flakes drift down and pile up on the letters ===== */
static uint8_t SNW[DH][DW];
static float fx_[160], fy_[160];
static void snow_init(void) {
    memset(C, 0, sizeof C);
    ctext(26, "L3+", 3, 1);
    for (int y = 0; y < DH; y++) for (int x = 0; x < DW; x++) SNW[y][x] = C[y][x] ? 2 : 0;
    for (int x = 0; x < DW; x++) SNW[DH - 1][x] = 1;
    for (int i = 0; i < 160; i++) { fx_[i] = frnd() * 128; fy_[i] = -frnd() * 64; }
}
static void snow_draw(float t, float dt) {
    float wind = 6 * S(t * 0.4f);
    for (int i = 0; i < 160; i++) {
        float sp = 9 + (i % 4) * 4;
        fy_[i] += sp * dt;
        fx_[i] += (wind + 3 * S(t * 2 + i)) * dt;
        if (fx_[i] < 0) fx_[i] += 128;
        if (fx_[i] >= 128) fx_[i] -= 128;
        int x = (int)fx_[i], y = (int)fy_[i];
        if (y < 0) continue;
        if (y >= DH - 1) y = DH - 2; /* the bottom row is the ground */
        if (SNW[y + 1][x]) { /* land: slide like sand, then settle */
            int l = x > 0 && !SNW[y + 1][x - 1], r = x < DW - 1 && !SNW[y + 1][x + 1];
            if (l || r) { fx_[i] += (l && (!r || (rnd() & 1))) ? -1 : 1; continue; }
            if (y > 2 && !SNW[y][x]) SNW[y][x] = 1;
            fx_[i] = frnd() * 128; fy_[i] = -frnd() * 10;
        }
    }
    for (int y = 0; y < DH; y++) for (int x = 0; x < DW; x++) C[y][x] = SNW[y][x] != 0;
    for (int i = 0; i < 160; i++) {
        int x = (int)fx_[i], y = (int)fy_[i];
        pset(x, y, 1);
        if (i % 4 == 3) pset(x + 1, y, 1);
    }
}

/* ===== FIREWORKS: shells with trails: peony, ring, willow and crackle ===== */
#define NFP 700
static float fpx[NFP], fpy[NFP], fvx[NFP], fvy[NFP], flife[NFP], fdrag[NFP];
static uint8_t fkind[NFP];
static float fw_next;
static void fw_init(void) { memset(G, 0, sizeof G); for (int i = 0; i < NFP; i++) flife[i] = 0; fw_next = 0; }
static int fw_slot(void) { for (int i = 0; i < NFP; i++) if (flife[i] <= 0) return i; return -1; }
static void fw_draw(float t, float dt) {
    gfade(214);
    if (t > fw_next && t < 15) {
        fw_next = t + 0.35f + frnd() * 0.5f;
        int i = fw_slot();
        if (i >= 0) { fpx[i] = 20 + frnd() * 88; fpy[i] = 63; fvx[i] = srnd() * 8; fvy[i] = -(58 + frnd() * 16); flife[i] = 0.75f + frnd() * 0.25f; fkind[i] = 0; fdrag[i] = 0; }
    }
    for (int i = 0; i < NFP; i++) {
        if (flife[i] <= 0) continue;
        flife[i] -= dt;
        if (fkind[i] == 0 && flife[i] <= 0) { /* shell bursts */
            int type = rnd() % 4, n = type == 1 ? 56 : 110;
            for (int k = 0; k < n; k++) {
                int j = fw_slot();
                if (j < 0) break;
                float a = type == 1 ? k * TAU_F / n : frnd() * TAU_F, v = type == 1 ? 34 : 10 + frnd() * 30;
                fpx[j] = fpx[i]; fpy[j] = fpy[i]; fvx[j] = Cs(a) * v; fvy[j] = S(a) * v;
                fkind[j] = 1 + type; fdrag[j] = type == 2 ? 2.2f : 0.9f; flife[j] = type == 2 ? 2.4f : 1.3f + frnd() * 0.4f;
            }
            continue;
        }
        float drag = 1 - fdrag[i] * dt;
        fvx[i] *= drag; fvy[i] *= drag;
        fvy[i] += (fkind[i] == 0 ? 30 : 22) * dt;
        fpx[i] += fvx[i] * dt; fpy[i] += fvy[i] * dt;
        int b = flife[i] > 0.6f ? 255 : (int)(flife[i] / 0.6f * 255);
        if (fkind[i] == 4 && (rnd() & 3)) b = 0; /* crackle */
        gmax((int)fpx[i], (int)fpy[i], b);
    }
    dither();
    static const uint8_t BH[14] = {7, 12, 9, 15, 6, 11, 17, 8, 13, 10, 16, 7, 12, 9};
    for (int x = 0; x < DW; x++) { /* skyline: black blocks, white roofs, a few lit windows */
        int b = x / 9, h = BH[b % 14], top = DH - h, edge = x % 9 == 0;
        for (int y = top; y < DH; y++) pset(x, y, edge ? 1 : (y - top) % 3 == 2 && x % 3 == 1 && ((b * 7 + y + x / 3) % 5 == 0));
        pset(x, top, 1);
    }
}

/* ===== FLOW: particles riding a noise field, leaving silk trails ===== */
#define NFL 380
static float flx[NFL], fly[NFL], fll[NFL];
static void flow_init(void) { vn_init(); memset(G, 0, sizeof G); for (int i = 0; i < NFL; i++) { flx[i] = frnd() * 128; fly[i] = frnd() * 64; fll[i] = frnd() * 4; } }
static void flow_draw(float t, float dt) {
    gfade(246);
    for (int i = 0; i < NFL; i++) {
        float a = vnoise(flx[i] * 0.035f + t * 0.18f, fly[i] * 0.035f - t * 0.07f) * TAU_F * 2;
        flx[i] += Cs(a) * 28 * dt; fly[i] += S(a) * 28 * dt;
        fll[i] -= dt;
        if (fll[i] < 0 || flx[i] < 0 || flx[i] >= 128 || fly[i] < 0 || fly[i] >= 64) { flx[i] = frnd() * 128; fly[i] = frnd() * 64; fll[i] = 2 + frnd() * 3; }
        gadd((int)flx[i], (int)fly[i], 70);
    }
    dither();
}

/* ===== BOBS: a chain of shaded balls; then trails paint a ribbon ===== */
static void bobs_init(void) { memset(C, 0, sizeof C); }
static void bobs_draw(float t, float dt) {
    (void)dt;
    int trails = t > 5 && t < 12;
    if (!trails) memset(C, 0, sizeof C);
    for (int i = 0; i < 18; i++) {
        float s = t * 1.4f - i * 0.16f;
        int x = 64 + (int)(52 * S(s * 1.1f + 0.4f) * Cs(s * 0.37f)), y = 32 + (int)(24 * S(s * 1.7f));
        ball_sprite(x, y, 4);
    }
}

/* ===== OUTRO: credits roll, then the picture collapses like an old CRT ===== */
static const char *CRED[] = {"ORPHAN/L3+", "DEMO SHOW", "", "DIRECTED BY:", "REV J MONEY", "", "RUNNING ON AN", "ANTMINER L3+", "CONTROL BOARD",
                             "", "AM3352 850 MHZ", "SSD1306 128X64", "", "MINING RESUMES", "WHEN YOU SAY", "MINE ON", "", "JMSCNC.COM", "ROTATOCAM.COM", "", "JMSCNC 2026", 0};
static float outro_end(void) { int n = 0; while (CRED[n]) n++; return (64 + n * 11 + 10 + 10) / 13.0f + 1.0f; } /* last line fully up, then a beat */
static void outro_init(void) { intro_init(); }
static void outro_draw(float t, float dt) {
    memset(C, 0, sizeof C);
    for (int i = 0; i < 60; i++) {
        in_sx[i] -= dt * (6 + (i % 3) * 8);
        if (in_sx[i] < 0) in_sx[i] += 128;
        pset((int)in_sx[i], (int)in_sy[i], 1);
    }
    float scroll = t * 13 - 10;
    for (int i = 0; CRED[i]; i++) {
        int y = 64 + i * 11 - (int)scroll;
        if (y < -8 || y > 64) continue;
        for (int yy = y - 1; yy < y + 9; yy++) hspan(yy, (DW - tw(CRED[i], 1)) / 2 - 2, (DW + tw(CRED[i], 1)) / 2 + 1, 0);
        ctext(y, CRED[i], 1, 1);
    }
    for (int y = 0; y < 10; y++) for (int x = 0; x < DW; x++) if (B8[y & 7][x & 7] > y * 6) C[y][x] = 0; /* fade at the top */
    float end = outro_end();
    if (t > end) { /* CRT off: squash to a line, then to a dot */
        static uint8_t K[DH][DW];
        memcpy(K, C, sizeof C);
        memset(C, 0, sizeof C);
        float k = (t - end) / 0.45f;
        if (k < 1) {
            float sy = 1 - k * 0.97f;
            for (int y = 0; y < DH; y++) {
                int src = 32 + (int)((y - 32) / sy);
                if (src >= 0 && src < DH) memcpy(C[y], K[src], DW);
            }
            hspan(32, 0, DW - 1, 1);
        } else {
            float k2 = (t - end - 0.45f) / 0.4f;
            int half = (int)(64 * (1 - k2));
            if (half > 0) hspan(32, 64 - half, 63 + half, 1);
            else if (k2 < 1.8f) { fcircle(64, 32, 1, 1); }
        }
    }
}
