/* demo_fx4.h: Rev's sites. JMSCNC (a CNC pocket cut of the logo) and ROTATOCAM (4-axis rotary stock).
 * Copyright 2026 JMSCNC / Rev. J. Money. */

/* text into a 1-bit mask at scale sc (glyph columns are 8 px tall, LSB at the top) */
static void mask_text(uint8_t m[DH][DW], int x, int y, const char *s, int sc) {
    for (int i = 0; s[i]; i++)
        for (int c = 0; c < 6; c++) {
            int col = glyph(s[i], c);
            for (int b = 0; b < 8; b++)
                if (col >> b & 1)
                    for (int dy = 0; dy < sc; dy++)
                        for (int dx = 0; dx < sc; dx++) {
                            int px = x + (i * 6 + c) * sc + dx, py = y + b * sc + dy;
                            if ((unsigned)px < DW && (unsigned)py < DH) m[py][px] = 1;
                        }
        }
}

/* ===== JMSCNC: the tool pocket-clears the logo out of the stock, then the address ===== */
static uint8_t jm_logo[DH][DW];
static float jm_chip[24][4];
#define JM_X0 10
#define JM_Y0 6
#define JM_W 108
#define JM_H 24
static void jm_init(void) {
    memset(jm_logo, 0, sizeof jm_logo);
    mask_text(jm_logo, JM_X0, JM_Y0, "JMSCNC", 3);
    for (int i = 0; i < 24; i++) jm_chip[i][3] = 0;
}
static void jm_draw(float t, float dt) {
    memset(C, 0, sizeof C);
    const float cut_secs = 8.5f;
    long total = (long)JM_W * JM_H, done = (long)(total * clampf(t / cut_secs, 0, 1));
    int row = (int)(done / JM_W), along = (int)(done % JM_W);
    int tx = (row & 1) ? JM_X0 + JM_W - 1 - along : JM_X0 + along, ty = JM_Y0 + row;
    for (int y = 0; y < JM_H; y++)
        for (int x = 0; x < JM_W; x++) {
            int X = JM_X0 + x, Y = JM_Y0 + y;
            long idx = (long)y * JM_W + ((y & 1) ? JM_W - 1 - x : x);
            int cut = idx < done;
            if (cut) C[Y][X] = jm_logo[Y][X];
            else C[Y][X] = ((X + Y) & 3) == 0;   /* uncut stock */
        }
    if (t < cut_secs) {
        dline(tx, 0, tx, ty - 3, 1);                     /* spindle */
        hspan(0, tx - 4, tx + 4, 1); hspan(1, tx - 3, tx + 3, 1);
        fcircle(tx, ty, 2, 1);
        for (int i = 0; i < 24; i++) {                   /* chips */
            if (jm_chip[i][3] <= 0 && frnd() < 0.3f) {
                jm_chip[i][0] = tx; jm_chip[i][1] = ty; jm_chip[i][2] = srnd() * 40; jm_chip[i][3] = 0.6f;
                jm_chip[i][3] += frnd() * 0.4f;
            }
            if (jm_chip[i][3] > 0) {
                jm_chip[i][0] += jm_chip[i][2] * dt; jm_chip[i][1] += (-30 + 120 * (1 - jm_chip[i][3])) * dt;
                jm_chip[i][3] -= dt;
                pset((int)jm_chip[i][0], (int)jm_chip[i][1], 1);
            }
        }
        dtext(2, 56, "CUTTING...", 1, 1);
    } else {
        float k = t - cut_secs;
        if (k > 0.4f) ctext(36, "JMSCNC.COM", 1, 1);
        if (k > 1.4f) ctext(47, "CNC + ELECTRONICS", 1, 1);
        if (k > 2.4f) ctext(56, "BY REV J MONEY", 1, ((int)(k * 3) & 1) || k > 4.5f);
        int sx = (int)((k * 90)) % 260 - 60;             /* a shine sweeps across the logo */
        for (int y = JM_Y0; y < JM_Y0 + JM_H; y++)
            for (int x = sx - (y - JM_Y0) / 2; x < sx + 6 - (y - JM_Y0) / 2; x++)   /* slanted band */
                if ((unsigned)x < DW && jm_logo[y][x]) C[y][x] = 0;
    }
}

/* ===== ROTATOCAM: 4-axis stock turning in a chuck, the name carved around it ===== */
#define RC_X0 18
#define RC_X1 114
#define RC_CY 25
#define RC_R 19
#define RC_CIRC 120
static uint8_t rc_tex[RC_CIRC][DW];   /* [around][along], 1 = carved */
static void rc_init(void) {
    static uint8_t m[DH][DW];
    memset(rc_tex, 0, sizeof rc_tex);
    memset(m, 0, sizeof m);
    mask_text(m, 0, 0, "ROTATOCAM", 2);          /* 108 x 16 */
    mask_text(m, 12, 30, "4-AXIS CAM", 1);       /* 60 x 8 */
    for (int v = 0; v < 16; v++) for (int u = 0; u < 96; u++) rc_tex[(v + 8) % RC_CIRC][RC_X0 + u] = m[v][(u * 108) / 96];
    for (int v = 0; v < 8; v++) for (int u = 0; u < 72; u++) rc_tex[(v + 62) % RC_CIRC][RC_X0 + 12 + u] = m[30 + v][12 + u];
    for (int u = RC_X0; u < RC_X1; u++) { rc_tex[100][u] = (u & 3) == 0; rc_tex[106][u] = (u & 3) == 2; } /* knurl band */
}
static void rc_draw(float t, float dt) {
    memset(G, 0, sizeof G);
    float rot = t * 1.1f;                                 /* rad per s */
    for (int y = RC_CY - RC_R; y <= RC_CY + RC_R; y++) {
        float s = (y - RC_CY) / (float)RC_R;
        float a = asinf(clampf(s, -1, 1));
        float lit = 0.35f + 0.65f * cosf(a) * (0.75f + 0.25f * (-s));
        int v = (int)((a + rot) * RC_R);
        v %= RC_CIRC; if (v < 0) v += RC_CIRC;
        for (int x = RC_X0; x < RC_X1; x++) {
            int carved = rc_tex[v][x];
            float g = carved ? lit * 70 : lit * 235;
            G[y][x] = g8(g);
        }
    }
    dither();
    for (int y = RC_CY - RC_R - 4; y <= RC_CY + RC_R + 4; y++) for (int x = 2; x < RC_X0 - 1; x++) pset(x, y, ((x + y) & 1) || x < 5); /* chuck */
    for (int j = 0; j < 3; j++) { int jy = RC_CY + (int)(RC_R * 1.1f * S(rot + j * 2.094f)); hspan(jy, RC_X0 - 1, RC_X0 + 3, 1); } /* jaws */
    for (int y = RC_CY - 4; y <= RC_CY + 4; y++) hspan(y, RC_X1 + 1, RC_X1 + 6, 1);   /* tailstock */
    dline(RC_X1 + 6, RC_CY, DW - 1, RC_CY, 1);
    float tx = RC_X0 + 6 + (RC_X1 - RC_X0 - 12) * (0.5f + 0.5f * S(t * 0.7f));       /* cutter over the stock */
    int ty = RC_CY - RC_R - 1;
    dline((int)tx, 0, (int)tx, ty - 3, 1);
    for (int k = -2; k <= 2; k++) pset((int)tx + k, ty - 2, 1);
    fcircle((int)tx, ty, 1, 0);
    pset((int)tx, ty, 1);
    for (int i = 0; i < 4; i++) pset((int)tx + (int)(srnd() * 6), ty - (int)(frnd() * 5), 1);   /* chips */
    for (int y = 47; y < DH; y++) hspan(y, 0, DW - 1, 0);
    if (t < 7) ctext(52, "4-AXIS ROTARY CAM", 1, 1);
    else if (t < 12) ctext(52, "ROTATOCAM.COM", 1, 1);
    else ctext(52, ((int)(t * 2) & 1) ? "ROTATOCAM.COM" : "FREE CE + PRO", 1, 1);
}
