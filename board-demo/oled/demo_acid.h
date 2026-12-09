/* demo_acid.h: a 1-bit port of Acidwarp (Noah Spurrier 1992-93; Linux port Steven Wills, SDL port
 * Boris Gjenero, github.com/dreamlayers/acidwarp, GPL). Its 40 image functions are reproduced from
 * gen_img.c (float path, 320x200 virtual plane stretched to 128x64), and its palette engine from
 * palinit.c / rolnfade.c: three sub-palettes (R, G, B, 6-bit) roll one step every 30 ms, each with
 * a direction that flips at random; palettes fade one unit per tick toward a target; images change
 * through a fade to black or white. On the OLED, each palette entry's brightness is dithered. */

static uint8_t AI[DH][DW];                 /* palette index per pixel, 1..255 */
static int acp[3][256], act[3][256];       /* main and target palettes, 6-bit per channel */
static int ac_dir[3], ac_list[40], ac_pos = 40, ac_state, ac_morph, ac_fade_white;
static float ac_tick_acc, ac_img_t, ac_image_secs = 11;
static uint8_t AL[256];                    /* brightness per index, 0..255 */

static int A_RND(int a) { return (int)(rnd() % (uint32_t)a); }
static double A_S(double a) { return 510 * sin(2 * M_PI * a / 255); }
static double A_C(double a) { return 510 * cos(2 * M_PI * a / 255); }
static double A_D(double a, double b) { return sqrt(a * a + b * b); }
static double A_A(double dx, double dy) { double a = atan2(dy, dx) * 255 / (2 * M_PI); return a < 0 ? a + 510 : a; }
static int A_X(double a, double b) { return (int)a ^ (int)b; }

static void acid_gen(int which) {
    int x1 = A_RND(40) - 20, x2 = A_RND(40) - 20, x3 = A_RND(40) - 20, x4 = A_RND(40) - 20;
    int y1 = A_RND(40) - 20, y2 = A_RND(40) - 20, y3 = A_RND(40) - 20, y4 = A_RND(40) - 20;
    const double xc = 160, yc = 100;
    for (int py = 0; py < DH; py++)
        for (int px = 0; px < DW; px++) {
            double x = px * 2.5, y = py * 3.125, dx = x - xc, dy = y - yc;
            double dist = A_D(dx, dy), angle = A_A(dx, dy), X = x * 255 / 320, Y = y * 255 / 200, color = 0;
            double D1 = A_D(dx + x1, dy + y1), D2 = A_D(dx + x2, dy + y2), D3 = A_D(dx + x3, dy + y3), D4 = A_D(dx + x4, dy + y4);
            int border = px == 0 || py == 0;
            int L = border ? 0 : AI[py][px - 1], U = border ? 0 : AI[py - 1][px];
            switch (which) {
            case 0: color = angle + A_S(dist * 10) / 64 + A_C(X * 2) / 32 + A_C(Y * 2) / 32; break;
            case 1: color = angle + A_S(dist * 10) / 16 + A_C(X * 2) / 8 + A_C(Y * 2) / 8; break;
            case 2: color = A_S(D1 * 4) / 32 + A_S(D2 * 8) / 32 + A_S(D3 * 16) / 32 + A_S(D4 * 32) / 32; break;
            case 3: color = angle + A_S(A_D(dx + 20, dy) * 10) / 32 + angle + A_S(A_D(dx - 20, dy) * 10) / 32; break;
            case 4: color = A_S(dist) / 16; break;
            case 5: color = A_C(X) / 8 + A_C(Y) / 8 + angle + A_S(dist) / 32; break;
            case 6: color = A_S(A_D(dx, dy - 20) * 4) / 32 + A_S(A_D(dx + 20, dy + 20) * 4) / 32 + A_S(A_D(dx - 20, dy + 20) * 4) / 32; break;
            case 7: color = angle + A_S(A_D(dx, dy - 20) * 8) / 32 + A_S(A_D(dx + 20, dy + 20) * 8) / 32 + A_S(A_D(dx - 20, dy + 20) * 8) / 32; break;
            case 8: color = A_S(A_D(dx, dy - 20) * 12) / 32 + A_S(A_D(dx + 20, dy + 20) * 12) / 32 + A_S(A_D(dx - 20, dy + 20) * 12) / 32; break;
            case 9: color = dist + A_S(5 * angle) / 64; break;
            case 10: color = A_C(X * 2) / 4 + A_C(Y * 2) / 4; break;
            case 11: color = A_C(X) / 8 + A_C(Y) / 8; break;
            case 12: color = dist; break;
            case 13: color = angle; break;
            case 14: color = angle + A_S(dist * 8) / 32; break;
            case 15: color = A_S(dist * 4) / 32; break;
            case 16: color = dist + A_S(dist * 4) / 32; break;
            case 17: color = A_S(A_C(2 * X)) / (20 + dist) + A_S(A_C(2 * Y)) / (20 + dist); break;
            case 18: color = A_C(7 * X) / (20 + dist) + A_C(7 * Y) / (20 + dist); break;
            case 19: color = A_C(17 * X) / (20 + dist) + A_C(17 * Y) / (20 + dist); break;
            case 20: color = A_C(17 * X) / 32 + A_C(17 * Y) / 32 + dist + angle; break;
            case 21: color = A_C(7 * X) / 32 + A_C(7 * Y) / 32 + dist; break;
            case 22: color = A_C(7 * X) / 32 + A_C(7 * Y) / 32 + A_C(11 * X) / 32 + A_C(11 * Y) / 32; break;
            case 23: color = A_S(angle * 7) / 32; break;
            case 24: color = A_S(D1 * 2) / 12 + A_S(D2 * 4) / 12 + A_S(D3 * 6) / 12 + A_S(D4 * 8) / 12; break;
            case 25: color = angle + A_S(D1 * 2) / 16 + angle + A_S(D2 * 4) / 16 + A_S(D3 * 6) / 8 + A_S(D4 * 8) / 8; break;
            case 26: color = angle + A_S(D1 * 2) / 12 + angle + A_S(D2 * 4) / 12 + angle + A_S(D3 * 6) / 12 + angle + A_S(D4 * 8) / 12; break;
            case 27: color = A_S(D1 * 2) / 32 + A_S(D2 * 4) / 32 + A_S(D3 * 6) / 32 + A_S(D4 * 8) / 32; break;
            case 28: color = border ? A_RND(16) : (L + U) / 2 + A_RND(16) - 8; break;
            case 29: color = border ? A_RND(1024) : dist / 6 + (L + U) / 2 + A_RND(16) - 8; break;
            case 30: color = A_X(A_X(A_S(A_D(dx, dy - 20) * 4) / 32, A_S(A_D(dx + 20, dy + 20) * 4) / 32), A_S(A_D(dx - 20, dy + 20) * 4) / 32); break;
            case 31: color = A_X(fmod(angle, 255 / 4), dist); break;
            case 32: color = A_X(dy, dx); break;
            case 33: color = border ? A_RND(16) : (L + U) / 2; color += A_RND(2) - 1; if (color < 64) color += A_RND(16) - 8; break;
            case 34: color = border ? A_RND(16) : (L + U) / 2; if (color < 100) color += A_RND(16) - 8; break;
            case 35: color = angle + A_S(dist * 8) / 32; dy = (y - yc) * 2; dist = A_D(dx, dy); angle = A_A(dx, dy);
                color = (color + angle + A_S(dist * 8) / 32) / 2; break;
            case 36: color = angle + A_S(dist * 10) / 16 + A_C(X * 2) / 8 + A_C(Y * 2) / 8; dy = (y - yc) * 2; dist = A_D(dx, dy); angle = A_A(dx, dy);
                color = (color + angle + A_S(dist * 8) / 32) / 2; break;
            case 37: color = angle + A_S(dist * 10) / 16 + A_C(X * 2) / 8 + A_C(Y * 2) / 8; dy = (y - yc) * 2; dist = A_D(dx, dy); angle = A_A(dx, dy);
                color = (color + angle + A_S(dist * 10) / 16 + A_C(X * 2) / 8 + A_C(Y * 2) / 8) / 2; break;
            case 38: if (py % 2) { dy *= 2; dist = A_D(dx, dy); angle = A_A(dx, dy); } color = angle + A_S(dist * 8) / 32; break;
            default: color = A_X(fmod(angle, 255 / 4), dist); dy = (y - yc) * 2; dist = A_D(dx, dy); angle = A_A(dx, dy);
                color = (color + A_X(fmod(angle, 255 / 4), dist)) / 2; break; /* 39 */
            }
            long c = (long)color % 255;
            if (color < 0) c += 254;
            c++;
            AI[py][px] = (uint8_t)c;
        }
}

static void acid_pal(int type, int p[3][256]) {
    memset(p, 0, sizeof(int) * 3 * 256);
    int base = type & 3;
    for (int i = 0; i < 256; i++) {
        int v = 0;
        switch (base) {
        case 0: { int k = i & 63; v = k < 32 ? 2 * k : (63 - k) * 2; int b = i >> 6;
                  if (b == 0 || b == 3) p[0][i] = v;
                  if (b == 1 || b == 3) p[1][i] = v;
                  if (b == 2 || b == 3) p[2][i] = v;
                  continue; }
        case 1: v = i < 128 ? i / 2 : (255 - i) / 2; break;
        case 2: v = i < 64 ? i : i < 128 ? 127 - i : 0; break;
        default: v = i < 128 ? 31 + i / 4 : 31 + (127 - (i - 128)) / 4; break;
        }
        p[0][i] = p[1][i] = p[2][i] = v;
    }
    if (type >= 4) /* lightning: sparkles on every 4th entry */
        for (int i = 1; i < 256; i += 4)
            for (int c = 0; c < 3; c++) p[c][i] = p[c][i] + 9 > 63 ? 63 : p[c][i] + 9;
}
static void acid_new_palette(void) {
    int n = A_RND(9);
    ac_morph = n == 8;
    acid_pal(ac_morph ? A_RND(8) : n, act);
}
static void acid_next_image(void) {
    if (ac_pos >= 40) { /* shuffled list of the 40 images */
        for (int i = 0; i < 40; i++) ac_list[i] = i;
        for (int i = 39; i > 0; i--) { int j = A_RND(i + 1), t = ac_list[i]; ac_list[i] = ac_list[j]; ac_list[j] = t; }
        ac_pos = 0;
    }
    acid_gen(ac_list[ac_pos++]);
}
static void acid_roll(int p[3][256]) {
    for (int c = 0; c < 3; c++) {
        int *q = p[c];
        if (ac_dir[c]) { int t = q[1]; memmove(q + 1, q + 2, 254 * sizeof(int)); q[255] = t; }
        else { int t = q[255]; memmove(q + 2, q + 1, 254 * sizeof(int)); q[1] = t; }
    }
}
static int acid_fade_to(int target_all) { /* -1: toward act; 0 or 63: toward black or white. returns 1 when done */
    int done = 1;
    for (int c = 0; c < 3; c++)
        for (int i = 1; i < 256; i++) {
            int want = target_all < 0 ? act[c][i] : target_all;
            if (acp[c][i] < want) { acp[c][i]++; done = 0; }
            else if (acp[c][i] > want) { acp[c][i]--; done = 0; }
        }
    return done;
}
static void acid_tick(void) { /* one 30 ms Acidwarp tick */
    int r = A_RND(256);
    if (r < 3) ac_dir[r] ^= 1;
    acid_roll(acp);
    acid_roll(act);
    if (ac_state == 0) { /* showing: fade toward the target palette (morph mode keeps picking new ones) */
        if (acid_fade_to(-1) && ac_morph) acid_pal(A_RND(8), act);
    } else if (acid_fade_to(ac_fade_white ? 63 : 0)) { /* faded out: next image, new palette */
        acid_next_image();
        acid_new_palette();
        ac_state = 0;
        ac_img_t = 0;
    }
}
static void acid_init(void) {
    memset(acp, 0, sizeof acp);
    ac_dir[0] = ac_dir[1] = ac_dir[2] = 1;
    ac_state = 0; ac_img_t = 0; ac_tick_acc = 0;
    acid_next_image();
    acid_new_palette();
}
static void acid_draw(float t, float dt) {
    (void)t;
    ac_img_t += dt;
    if (ac_state == 0 && ac_img_t > ac_image_secs) { ac_state = 1; ac_fade_white = A_RND(2); }
    ac_tick_acc += dt;
    int n = 0;
    while (ac_tick_acc >= 0.03f && n < 8) { ac_tick_acc -= 0.03f; acid_tick(); n++; }
    if (n == 8) ac_tick_acc = 0;
    for (int i = 0; i < 256; i++) { /* brightness: half luma, half the strongest channel, so pure colours still show */
        int r = acp[0][i], g = acp[1][i], b = acp[2][i], m = r > g ? (r > b ? r : b) : (g > b ? g : b);
        float l = (r * 0.30f + g * 0.59f + b * 0.11f) * 0.5f + m * 0.5f;
        AL[i] = g8(l * (255.0f / 63));
    }
    /* 1-bit needs contrast: stretch pale palettes (pastel spans only 31..62) to the full range,
       mostly; a palette fading to one flat level keeps its fade */
    int lo = 255, hi = 0;
    for (int i = 1; i < 256; i++) { if (AL[i] < lo) lo = AL[i]; if (AL[i] > hi) hi = AL[i]; }
    if (hi - lo > 24)
        for (int i = 1; i < 256; i++) AL[i] = g8(lerpf(AL[i], (AL[i] - lo) * 255.0f / (hi - lo), 0.85f));
    for (int y = 0; y < DH; y++)
        for (int x = 0; x < DW; x++) G[y][x] = AL[AI[y][x]];
    dither();
}
