/* demo_fx1.h: classic 2D demo effects. Each effect has init() and draw(t, dt) that leaves C ready. */

/* ===== INTRO: typed credit, then the logo unfolds with a shine sweep over a dim starfield ===== */
static float in_sx[60], in_sy[60];
static void intro_init(void) { for (int i = 0; i < 60; i++) { in_sx[i] = frnd() * 128; in_sy[i] = frnd() * 64; } }
static void typed(int y, const char *s, float t, float cps, int sc, int cursor) {
    char b[40];
    int n = (int)(t * cps), len = (int)strlen(s);
    if (n < 0) n = 0;
    if (n > len) n = len;
    memcpy(b, s, n); b[n] = 0;
    int x = (DW - tw(s, sc)) / 2;
    dtext(x, y, b, sc, 1);
    if (cursor && ((int)(t * 4) & 1)) for (int yy = 0; yy < 8 * sc; yy++) hspan(y + yy, x + n * 6 * sc, x + n * 6 * sc + 5 * sc - 1, 1);
}
static void intro_draw(float t, float dt) {
    memset(C, 0, sizeof C);
    for (int i = 0; i < 60; i++) { /* slow drifting stars */
        in_sx[i] -= dt * (4 + (i % 3) * 5);
        if (in_sx[i] < 0) in_sx[i] += 128;
        if (t > 2.6f || (i & 3) == 0) pset((int)in_sx[i], (int)in_sy[i], 1);
    }
    if (t < 2.6f) {
        typed(20, "REV J MONEY", t, 7, 1, t < 1.7f);
        if (t > 1.7f) typed(34, "PRESENTS", t - 1.7f, 10, 1, 1);
        return;
    }
    float k = smooth((t - 2.6f) / 0.7f); /* logo unfolds from a line */
    static uint8_t M[24][128];
    memset(C, 0, sizeof C);
    for (int i = 0; i < 60; i++) pset((int)in_sx[i], (int)in_sy[i], 1);
    memset(M, 0, sizeof M);
    { /* rasterise "ORPHAN" at 2x into M */
        const char *s = "ORPHAN";
        int x0 = (DW - tw(s, 2)) / 2;
        for (int c = 0; s[c]; c++)
            for (int i = 0; i < 6; i++) {
                int col = glyph(s[c], i);
                for (int b = 0; b < 8; b++)
                    if (col >> b & 1)
                        for (int yy = 0; yy < 2; yy++)
                            for (int xx = 0; xx < 2; xx++) M[4 + b * 2 + yy][x0 + c * 12 + i * 2 + xx] = 1;
            }
    }
    int cy = 18;
    float shine = (t - 3.4f) * 110 - 20; /* diagonal band position */
    for (int y = 0; y < 24; y++) {
        int sy = cy + (int)((y - 12) * k);
        for (int x = 0; x < DW; x++)
            if (M[y][x]) {
                int band = fabsf(x + y * 0.6f - shine) < 6;
                pset(x, sy, 1);
                if (band) { pset(x, sy - 1, 1); pset(x + 1, sy, 1); }
            }
    }
    /* frame lines open out with the logo */
    int half = (int)(k * 60);
    hspan(cy - 15, 64 - half, 63 + half, 1);
    hspan(cy + 14, 64 - half, 63 + half, 1);
    if (t > 3.3f) typed(40, "L3+ DEMO SHOW", t - 3.3f, 14, 1, 0);
    static char neff[16];
    if (!neff[0]) snprintf(neff, sizeof neff, "%d EFFECTS", NDEMOS - 2); /* minus intro and outro */
    if (t > 4.6f) typed(52, neff, t - 4.6f, 14, 1, 0);
}

/* ===== STARFIELD: 3D warp with streaks and roll ===== */
#define NST 360
static float stx[NST], sty[NST], stz[NST];
static void star_spawn(int i, float z) { stx[i] = srnd(); sty[i] = srnd(); stz[i] = z; }
static void star_init(void) { for (int i = 0; i < NST; i++) star_spawn(i, 0.05f + frnd()); }
static void star_draw(float t, float dt) {
    memset(C, 0, sizeof C);
    float sp = 0.3f + 1.1f * smooth(0.5f + 0.5f * S(t * 0.42f - 1.5f)); /* cruise, warp, cruise */
    float ra = t * 0.22f + 0.6f * S(t * 0.15f), ca = Cs(ra), sa = S(ra);
    for (int i = 0; i < NST; i++) {
        float z0 = stz[i];
        stz[i] -= sp * dt;
        if (stz[i] < 0.03f) { star_spawn(i, 1.0f + frnd() * 0.1f); continue; }
        float x = stx[i] * ca - sty[i] * sa, y = stx[i] * sa + sty[i] * ca;
        float zt = z0 + sp * 0.05f; /* tail: where the star was a moment ago */
        int sx = 64 + (int)(x / stz[i] * 50), sy = 32 + (int)(y / stz[i] * 50);
        int px = 64 + (int)(x / zt * 50), py = 32 + (int)(y / zt * 50);
        if (sx < -20 || sx > 148 || sy < -20 || sy > 84) { star_spawn(i, 1.0f + frnd() * 0.1f); continue; }
        if (stz[i] > 0.7f) { if ((i & 1) || stz[i] < 0.85f) pset(sx, sy, 1); continue; }
        dline(px, py, sx, sy, 1);
        if (stz[i] < 0.22f) { pset(sx + 1, sy, 1); pset(sx, sy + 1, 1); pset(sx + 1, sy + 1, 1); }
    }
}

/* ===== PLASMA: four sines, smooth then banded palette ===== */
static void plasma_init(void) {}
static void plasma_draw(float t, float dt) {
    (void)dt;
    float cx = 64 + 44 * S(t * 0.37f), cy = 32 + 22 * S(t * 0.53f + 1);
    float freq = 1.6f + 1.0f * S(t * 0.21f);
    static float PX[DW], PY[DH], PXY[DW + DH], DX2[DW];
    for (int x = 0; x < DW; x++) { PX[x] = S(x * 0.055f + t); DX2[x] = (x - cx) * (x - cx); }
    for (int y = 0; y < DH; y++) PY[y] = S(y * 0.08f - t * 1.3f);
    for (int k = 0; k < DW + DH; k++) PXY[k] = S(k * 0.04f + t * 0.7f);
    for (int y = 0; y < DH; y++)
        for (int x = 0; x < DW; x++) {
            float dy = y - cy;
            float v = PX[x] + PY[y] + PXY[x + y] + S(sqrtf(DX2[x] + dy * dy) * 0.11f - t * 2.1f);
            float b = v * 0.125f + 0.5f;
            float q = tri(b * freq + t * 0.25f);
            q = q * q * (3 - 2 * q);
            G[y][x] = g8(q * 255);
        }
    dither();
}

/* ===== FIRE: rising flames, then the logo catches fire ===== */
static uint8_t FI[DH + 2][DW];
static uint8_t FMASK[DH][DW];
static void fire_init(void) {
    memset(FI, 0, sizeof FI);
    memset(C, 0, sizeof C);
    dtext((DW - tw("ORPHAN", 3)) / 2, 30, "ORPHAN", 3, 1);
    memcpy(FMASK, C, sizeof C);
}
static void fire_draw(float t, float dt) {
    (void)dt;
    /* heat levels 0..36; each pixel takes the heat from below, drifts sideways and cools a little */
    int base = t > 13.5f ? 0 : 36;
    for (int x = 0; x < DW; x++) FI[DH + 1][x] = FI[DH][x] = base;
    if (t > 5 && t < 13.5f)
        for (int y = 0; y < DH; y++)
            for (int x = 0; x < DW; x++) if (FMASK[y][x]) FI[y][x] = 30 + (rnd() % 7);
    for (int y = 1; y <= DH + 1; y++)
        for (int x = 0; x < DW; x++) {
            int r = rnd() & 3, src = FI[y][x];
            int cool = (r & 1) + (int)(rnd() & 1);
            int dx = x - r + 1;
            if (dx < 0) dx = 0;
            if (dx >= DW) dx = DW - 1;
            int v = src - cool;
            if (!(t > 5 && t < 13.5f && y - 1 < DH && FMASK[y - 1][dx])) FI[y - 1][dx] = v < 0 ? 0 : v;
        }
    for (int y = 0; y < DH; y++)
        for (int x = 0; x < DW; x++) {
            float f = FI[y][x] / 36.0f;
            G[y][x] = g8((f * f * 1.25f) * 255);
        }
    dither();
    if (t > 5 && t < 13.5f) /* letters stay readable: dark outline */
        for (int y = 1; y < DH - 1; y++)
            for (int x = 1; x < DW - 1; x++)
                if (!FMASK[y][x] && (FMASK[y - 1][x] || FMASK[y + 1][x] || FMASK[y][x - 1] || FMASK[y][x + 1])) C[y][x] = 0;
}

/* ===== TUNNEL: textured, twisting, the camera swings around ===== */
static uint8_t TU[DH * 2][DW * 2], TV[DH * 2][DW * 2], TS[DH * 2][DW * 2];
static int tun_ready;
static void tunnel_init(void) {
    if (tun_ready) return;
    tun_ready = 1;
    for (int y = 0; y < DH * 2; y++)
        for (int x = 0; x < DW * 2; x++) {
            float dx = x - DW, dy = (y - DH) * 1.0f, d = sqrtf(dx * dx + dy * dy) + 0.5f;
            TU[y][x] = (uint8_t)((int)(3000.0f / d) & 255);
            TV[y][x] = (uint8_t)((int)(128 * atan2f(dy, dx) / PI_F) & 255);
            TS[y][x] = g8(d * 6.0f);
        }
}
static void tunnel_draw(float t, float dt) {
    (void)dt;
    int ox = 64 + (int)(30 * S(t * 0.55f)), oy = 32 + (int)(15 * S(t * 0.8f + 1));
    int su = (int)(t * 70), sv = (int)(t * 25 + 40 * S(t * 0.3f));
    for (int y = 0; y < DH; y++)
        for (int x = 0; x < DW; x++) {
            int yy = y + oy, xx = x + ox;
            int u = TU[yy][xx] + su, v = TV[yy][xx] + sv;
            int tex = ((u >> 4) ^ (v >> 5)) & 1 ? 255 : 90;
            if ((u & 15) < 2 || (v & 31) < 2) tex = 0; /* grout lines */
            G[y][x] = tex * TS[yy][xx] >> 8;
        }
    dither();
}

/* ===== ROTOZOOM: a rotating, zooming textured plane ===== */
static uint8_t RT[64][64];
static void roto_init(void) {
    memset(C, 0, sizeof C);
    dtext(6, 10, "L3", 3, 1);
    dtext(14, 38, "+", 2, 1);
    for (int y = 0; y < 64; y++)
        for (int x = 0; x < 64; x++) {
            int v = C[y][x];
            if (x < 2 || y < 2) v = 1;                               /* tile frame */
            if (((x >> 2) + (y >> 2)) % 4 == 0 && x > 40 && y > 40) v = 1; /* corner stripes */
            RT[y][x] = v;
        }
}
static void roto_draw(float t, float dt) {
    (void)dt;
    float a = t * 0.55f + S(t * 0.2f) * 1.5f, z = 0.35f + 0.4f * (1 + S(t * 0.45f));
    float ca = Cs(a) * z, sa = S(a) * z;
    float ox = 32 + 40 * S(t * 0.3f), oy = 32 + 40 * Cs(t * 0.23f);
    for (int y = 0; y < DH; y++) {
        float u = ox + (-64) * ca - (y - 32) * sa, v = oy + (-64) * sa + (y - 32) * ca;
        for (int x = 0; x < DW; x++, u += ca, v += sa) C[y][x] = RT[(int)floorf(v) & 63][(int)floorf(u) & 63];
    }
}

/* ===== METABALLS: solid blobs, black rim, dithered glow ===== */
static void meta_init(void) {}
static void meta_draw(float t, float dt) {
    (void)dt;
    float bx[6], by[6], r2[6];
    for (int i = 0; i < 6; i++) {
        bx[i] = 64 + 48 * S(t * (0.45f + i * 0.13f) + i);
        by[i] = 32 + 22 * S(t * (0.62f + i * 0.11f) + i * 2.1f);
        r2[i] = (8.0f + i * 1.3f) * (8.0f + i * 1.3f);
    }
    for (int y = 0; y < DH; y++)
        for (int x = 0; x < DW; x++) {
            float f = 0;
            for (int i = 0; i < 6; i++) { float dx = x - bx[i], dy = y - by[i]; f += r2[i] / (dx * dx + dy * dy + 1); }
            G[y][x] = f >= 1.0f ? 255 : f > 0.86f ? 0 : g8(f * f * 230);
        }
    dither();
}

/* ===== MOIRE: interfering ring sets, pure 1-bit ===== */
static void moire_init(void) {}
static void moire_draw(float t, float dt) {
    (void)dt;
    float x1 = 64 + 46 * S(t * 0.7f), y1 = 32 + 24 * S(t * 0.9f);
    float x2 = 64 + 46 * S(t * 0.5f + 2), y2 = 32 + 24 * S(t * 0.8f + 1);
    float x3 = 64 + 40 * S(t * 0.33f + 4), y3 = 32 + 20 * S(t * 0.61f + 3);
    int three = t > 7;
    for (int y = 0; y < DH; y++)
        for (int x = 0; x < DW; x++) {
            float a = (x - x1) * (x - x1) + (y - y1) * (y - y1), b = (x - x2) * (x - x2) + (y - y2) * (y - y2);
            int v = ((int)(sqrtf(a) * 0.34f) ^ (int)(sqrtf(b) * 0.34f)) & 1;
            if (three) { float c = (x - x3) * (x - x3) + (y - y3) * (y - y3); v ^= (int)(sqrtf(c) * 0.25f) & 1; }
            C[y][x] = v;
        }
}

/* ===== SHADEBOBS: additive blobs wrapping through a banded palette ===== */
static uint8_t SB[DH][DW];
static void bobs_add_init(void) { memset(SB, 0, sizeof SB); }
static void shadebob_draw(float t, float dt) {
    (void)dt;
    for (int i = 0; i < 5; i++) {
        int bx = 64 + (int)(50 * S(t * (0.9f + i * 0.21f) + i)), by = 32 + (int)(24 * S(t * (1.3f + i * 0.17f) + i * 2));
        for (int dy = -9; dy <= 9; dy++)
            for (int dx = -9; dx <= 9; dx++)
                if (dx * dx + dy * dy < 81) {
                    int x = bx + dx, y = by + dy;
                    if ((unsigned)x < DW && (unsigned)y < DH) SB[y][x] += 3;
                }
    }
    for (int y = 0; y < DH; y++)
        for (int x = 0; x < DW; x++) G[y][x] = g8(tri(SB[y][x] / 96.0f) * 255);
    dither();
}

/* ===== KALEIDOSCOPE: six-fold mirror of a moving pattern ===== */
static float KR[DH][DW], KA[DH][DW];
static int kal_ready;
static void kal_init(void) {
    if (kal_ready) return;
    kal_ready = 1;
    for (int y = 0; y < DH; y++)
        for (int x = 0; x < DW; x++) {
            float dx = x - 63.5f, dy = y - 31.5f;
            KR[y][x] = sqrtf(dx * dx + dy * dy);
            KA[y][x] = atan2f(dy, dx);
        }
}
static void kal_draw(float t, float dt) {
    (void)dt;
    const float seg = TAU_F / 6;
    for (int y = 0; y < DH; y++)
        for (int x = 0; x < DW; x++) {
            float a = KA[y][x] + t * 0.35f + PI_F * 4;
            a = fmodf(a, seg);
            if (a > seg / 2) a = seg - a;
            float r = KR[y][x], u = r * Cs(a), v = r * S(a);
            float f = S(u * 0.16f + t * 1.1f) * S(v * 0.23f - t * 1.4f) + 0.6f * S(r * 0.13f - t * 2.2f) + 0.4f * S(u * 0.07f - v * 0.11f + t);
            G[y][x] = g8(tri(f * 0.6f + t * 0.1f) * 255);
        }
    dither();
}

/* ===== TWISTER: a rotating, twisting four-sided bar ===== */
static void twist_init(void) {}
static void twist_draw(float t, float dt) {
    (void)dt;
    memset(G, 0, sizeof G);
    static int edge[DH][5];
    for (int y = 0; y < DH; y++) {
        float a = t * 1.3f + S(t * 0.6f + y * 0.035f) * 2.4f;
        float c = 64 + 14 * S(t * 0.9f + y * 0.05f), R = 22;
        float xs[5];
        for (int i = 0; i < 5; i++) xs[i] = c + R * S(a + i * PI_F / 2);
        for (int i = 0; i < 4; i++) {
            edge[y][i] = -1;
            if (xs[i + 1] <= xs[i]) continue;
            float w = (xs[i + 1] - xs[i]) / (R * 1.4142f);
            int stripe = (((int)(y + t * 30) >> 2) + i) & 1;
            int g = g8((0.25f + 0.75f * w) * (stripe ? 255 : 170));
            for (int x = (int)xs[i]; x < (int)xs[i + 1]; x++) if ((unsigned)x < DW) G[y][x] = g;
            edge[y][i] = (int)xs[i];
        }
    }
    dither();
    for (int y = 0; y < DH; y++)
        for (int i = 0; i < 4; i++) if (edge[y][i] >= 0) pset(edge[y][i], y, 0);
}

/* ===== SCROLLER: wavy big text over copper bars and parallax stars ===== */
static const char *SCROLL_MSG =
    "      ORPHAN/L3+ DEMO SHOW ... EVERY EFFECT YOU SEE RUNS ON A RECYCLED ANTMINER L3+ CONTROL "
    "BOARD: ONE CORTEX-A8 AT 850 MHZ ... THE OLED IS DRIVEN STRAIGHT FROM THE I2C REGISTERS AT ABOUT "
    "70 FRAMES A SECOND ... GREETINGS TO THE LATHE, THE PRINTER, THE CYD BOARDS, THE S9 AND THE "
    "LFD3K-SM ... VISIT JMSCNC.COM FOR CNC AND ELECTRONICS ... ROTATOCAM.COM: 4-AXIS ROTARY CAM, FREE CE AND PRO ... "
    "BUY ME A COFFEE: BUYMEACOFFEE.COM/REVJMONEY ... JMSCNC 2026 ...      ";
static float sc_star[40][3];
static void scroll_init(void) {
    for (int i = 0; i < 40; i++) { sc_star[i][0] = frnd() * 128; sc_star[i][1] = frnd() * 64; sc_star[i][2] = 1 + (i % 3); }
}
static void scroll_draw(float t, float dt) {
    memset(G, 0, sizeof G);
    for (int b = 0; b < 3; b++) { /* copper bars */
        float cy = 32 + 24 * S(t * 1.2f + b * 2.1f);
        for (int y = (int)cy - 5; y <= (int)cy + 5; y++) {
            if ((unsigned)y >= DH) continue;
            int g = g8((1 - fabsf(y - cy) / 5.5f) * 150);
            for (int x = 0; x < DW; x++) if (G[y][x] < g) G[y][x] = g;
        }
    }
    dither();
    for (int i = 0; i < 40; i++) {
        sc_star[i][0] -= dt * sc_star[i][2] * 18;
        if (sc_star[i][0] < 0) { sc_star[i][0] += 128; sc_star[i][1] = frnd() * 64; }
        pset((int)sc_star[i][0], (int)sc_star[i][1], 1);
    }
    static uint8_t M[DH][DW];
    memset(M, 0, sizeof M);
    int len = (int)strlen(SCROLL_MSG), pos = (int)(t * 62);
    for (int x = 0; x < DW; x++) {
        int cx = (x + pos) / 3, ch = (cx / 6) % len, ci = cx % 6;
        int col = glyph(SCROLL_MSG[ch], ci);
        int yo = 20 + (int)(13 * S(x * 0.045f + t * 2.6f));
        for (int b = 0; b < 8; b++)
            if (col >> b & 1)
                for (int k = 0; k < 3; k++) { int y = yo + b * 3 + k; if ((unsigned)y < DH) M[y][x] = 1; }
    }
    for (int y = 0; y < DH; y++)
        for (int x = 0; x < DW; x++) {
            if (M[y][x]) { C[y][x] = 1; continue; }
            int near = (y > 0 && M[y - 1][x]) || (y < DH - 1 && M[y + 1][x]) || (x > 0 && M[y][x - 1]) || (x < DW - 1 && M[y][x + 1]);
            if (near) C[y][x] = 0;
        }
}
