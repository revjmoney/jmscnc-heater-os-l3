/* demo_core.h: drawing core for the OLED demo show (included by oled.c after its fb[8][128]).
 * Two canvases: C = 1-bit pixels (0/1, one byte each), G = grey 0..255 that dither() turns into C.
 * Everything is 128x64, square pixels. Trig comes from a 4096-entry table (S, Cs). */
#define DW 128
#define DH 64
#define PI_F 3.14159265f
#define TAU_F 6.2831853f

static uint8_t C[DH][DW];
static uint8_t G[DH][DW];
static uint8_t NZ[DH][DW]; /* fixed noise 0..255, used by dissolves */
static float SNT[4096];
static uint8_t BT[8][8];

static const uint8_t B8[8][8] = {
    {0, 32, 8, 40, 2, 34, 10, 42},   {48, 16, 56, 24, 50, 18, 58, 26},
    {12, 44, 4, 36, 14, 46, 6, 38},  {60, 28, 52, 20, 62, 30, 54, 22},
    {3, 35, 11, 43, 1, 33, 9, 41},   {51, 19, 59, 27, 49, 17, 57, 25},
    {15, 47, 7, 39, 13, 45, 5, 37},  {63, 31, 55, 23, 61, 29, 53, 21}};

static uint32_t rs = 2463534242u;
static inline uint32_t rnd(void) { rs ^= rs << 13; rs ^= rs >> 17; rs ^= rs << 5; return rs; }
static inline float frnd(void) { return (rnd() >> 8) * (1.0f / 16777216.0f); }
static inline float srnd(void) { return frnd() * 2 - 1; }
static inline float S(float a) { return SNT[(int)(a * (4096 / TAU_F)) & 4095]; }
static inline float Cs(float a) { return S(a + PI_F / 2); }
static inline float clampf(float v, float a, float b) { return v < a ? a : v > b ? b : v; }
static inline uint8_t g8(float v) { return v <= 0 ? 0 : v >= 255 ? 255 : (uint8_t)v; }
static inline float tri(float v) { v -= floorf(v); return v < 0.5f ? v * 2 : 2 - v * 2; }
static inline float smooth(float v) { v = clampf(v, 0, 1); return v * v * (3 - 2 * v); }
static inline float lerpf(float a, float b, float k) { return a + (b - a) * k; }

static void core_init(void) {
    for (int i = 0; i < 4096; i++) SNT[i] = sinf(i * TAU_F / 4096);
    for (int y = 0; y < 8; y++)
        for (int x = 0; x < 8; x++) BT[y][x] = B8[y][x] * 4 + 2;
    for (int y = 0; y < DH; y++)
        for (int x = 0; x < DW; x++) NZ[y][x] = rnd() & 255;
}

/* ---------- grey to 1-bit ---------- */
static void dither(void) { /* ordered 8x8 Bayer: stable when animated */
    for (int y = 0; y < DH; y++) {
        const uint8_t *b = BT[y & 7];
        for (int x = 0; x < DW; x++) C[y][x] = G[y][x] > b[x & 7];
    }
}
static void dither_fs(void) { /* Floyd-Steinberg, serpentine: finer for slow-moving images */
    static int16_t e[2][DW + 2];
    memset(e, 0, sizeof e);
    for (int y = 0; y < DH; y++) {
        int16_t *cur = e[y & 1], *nx = e[(y + 1) & 1];
        memset(nx, 0, sizeof e[0]);
        int dir = y & 1 ? -1 : 1, x = dir > 0 ? 0 : DW - 1;
        for (int i = 0; i < DW; i++, x += dir) {
            int v = G[y][x] + cur[x + 1] / 16, o = v > 127 ? 255 : 0, er = v - o;
            C[y][x] = o != 0;
            cur[x + 1 + dir] += er * 7;
            nx[x + 1 - dir] += er * 3;
            nx[x + 1] += er * 5;
            nx[x + 1 + dir] += er;
        }
    }
}
static void gfade(int k) { /* G *= k/256 */
    uint8_t *p = &G[0][0];
    for (int i = 0; i < DW * DH; i++) p[i] = p[i] * k >> 8;
}

/* ---------- 1-bit drawing ---------- */
static inline void pset(int x, int y, int v) { if ((unsigned)x < DW && (unsigned)y < DH) C[y][x] = v; }
static inline void pxor(int x, int y) { if ((unsigned)x < DW && (unsigned)y < DH) C[y][x] ^= 1; }
static inline void gmax(int x, int y, int v) { if ((unsigned)x < DW && (unsigned)y < DH && G[y][x] < v) G[y][x] = v; }
static inline void gadd(int x, int y, int v) {
    if ((unsigned)x < DW && (unsigned)y < DH) { int s = G[y][x] + v; G[y][x] = s > 255 ? 255 : s; }
}
static void hspan(int y, int x0, int x1, int v) {
    if ((unsigned)y >= DH) return;
    if (x0 < 0) x0 = 0;
    if (x1 > DW - 1) x1 = DW - 1;
    for (int x = x0; x <= x1; x++) C[y][x] = v;
}
static void dline(int x0, int y0, int x1, int y1, int v) { /* v 0/1 set, 2 xor */
    int dx = abs(x1 - x0), dy = -abs(y1 - y0), sx = x0 < x1 ? 1 : -1, sy = y0 < y1 ? 1 : -1, e = dx + dy;
    for (int n = 0; n < 400; n++) {
        if (v == 2) pxor(x0, y0); else pset(x0, y0, v);
        if (x0 == x1 && y0 == y1) break;
        int e2 = 2 * e;
        if (e2 >= dy) { e += dy; x0 += sx; }
        if (e2 <= dx) { e += dx; y0 += sy; }
    }
}
static void gline(int x0, int y0, int x1, int y1, int v) { /* grey line, max blend */
    int dx = abs(x1 - x0), dy = -abs(y1 - y0), sx = x0 < x1 ? 1 : -1, sy = y0 < y1 ? 1 : -1, e = dx + dy;
    for (int n = 0; n < 400; n++) {
        gmax(x0, y0, v);
        if (x0 == x1 && y0 == y1) break;
        int e2 = 2 * e;
        if (e2 >= dy) { e += dy; x0 += sx; }
        if (e2 <= dx) { e += dx; y0 += sy; }
    }
}
static void fcircle(int cx, int cy, int r, int v) {
    for (int dy = -r; dy <= r; dy++) {
        int w = (int)sqrtf((float)(r * r - dy * dy) + 0.5f);
        hspan(cy + dy, cx - w, cx + w, v);
    }
}
static void ocircle(int cx, int cy, int r, int v) {
    int x = r, y = 0, e = 1 - r;
    while (x >= y) {
        pset(cx + x, cy + y, v); pset(cx - x, cy + y, v); pset(cx + x, cy - y, v); pset(cx - x, cy - y, v);
        pset(cx + y, cy + x, v); pset(cx - y, cy + x, v); pset(cx + y, cy - x, v); pset(cx - y, cy - x, v);
        y++;
        if (e < 0) e += 2 * y + 1; else { x--; e += 2 * (y - x) + 1; }
    }
}
/* filled triangle with a dither pattern: shade 0..64; mode 0 = set pattern, 1 = xor pattern */
static void ftri(float x0, float y0, float x1, float y1, float x2, float y2, int shade, int mode) {
    float t;
    if (y1 < y0) { t = y0; y0 = y1; y1 = t; t = x0; x0 = x1; x1 = t; }
    if (y2 < y0) { t = y0; y0 = y2; y2 = t; t = x0; x0 = x2; x2 = t; }
    if (y2 < y1) { t = y1; y1 = y2; y2 = t; t = x1; x1 = x2; x2 = t; }
    int ys = (int)ceilf(y0 - 0.5f), ye = (int)ceilf(y2 - 0.5f);
    if (ys < 0) ys = 0;
    if (ye > DH) ye = DH;
    for (int y = ys; y < ye; y++) {
        float yc = y + 0.5f;
        float xa = x0 + (x2 - x0) * (yc - y0) / (y2 - y0);
        float xb = yc < y1 ? (y1 > y0 ? x0 + (x1 - x0) * (yc - y0) / (y1 - y0) : x1)
                           : (y2 > y1 ? x1 + (x2 - x1) * (yc - y1) / (y2 - y1) : x1);
        if (xa > xb) { t = xa; xa = xb; xb = t; }
        int xs = (int)ceilf(xa - 0.5f), xe = (int)ceilf(xb - 0.5f);
        if (xs < 0) xs = 0;
        if (xe > DW) xe = DW;
        const uint8_t *b = B8[y & 7];
        for (int x = xs; x < xe; x++) {
            int on = shade > b[x & 7];
            if (mode == 0) C[y][x] = on;
            else if (on) C[y][x] ^= 1;
        }
    }
}

/* ---------- text (6x8 font, capitals) ---------- */
static int glyph(int c, int i) {
    if (c >= 'a' && c <= 'z') c -= 32;
    if (c < 32 || c > 126) c = '?';
    return font6x8[c - 32][i];
}
static int tw(const char *s, int sc) { return (int)strlen(s) * 6 * sc; }
static void dtext(int x, int y, const char *s, int sc, int v) {
    for (; *s; s++, x += 6 * sc)
        for (int i = 0; i < 6; i++) {
            int col = glyph(*s, i);
            for (int b = 0; b < 8; b++)
                if (col >> b & 1)
                    for (int yy = 0; yy < sc; yy++)
                        for (int xx = 0; xx < sc; xx++) pset(x + i * sc + xx, y + b * sc + yy, v);
        }
}
static void dtext_ol(int x, int y, const char *s, int sc) { /* white text with a black outline */
    for (int dy = -1; dy <= 1; dy++)
        for (int dx = -1; dx <= 1; dx++)
            if (dx || dy) dtext(x + dx, y + dy, s, sc, 0);
    dtext(x, y, s, sc, 1);
}
static void ctext(int y, const char *s, int sc, int v) { dtext((DW - tw(s, sc)) / 2, y, s, sc, v); }

/* ---------- 3D ---------- */
typedef struct { float x, y, z; } V3;
static inline V3 v3(float x, float y, float z) { V3 r = {x, y, z}; return r; }
static inline float vdot(V3 a, V3 b) { return a.x * b.x + a.y * b.y + a.z * b.z; }
static inline V3 vsub(V3 a, V3 b) { return v3(a.x - b.x, a.y - b.y, a.z - b.z); }
static inline V3 vcross(V3 a, V3 b) { return v3(a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x); }
static inline V3 vnorm(V3 a) { float l = sqrtf(vdot(a, a)); return l > 0 ? v3(a.x / l, a.y / l, a.z / l) : a; }
static inline V3 vlerp(V3 a, V3 b, float k) { return v3(lerpf(a.x, b.x, k), lerpf(a.y, b.y, k), lerpf(a.z, b.z, k)); }
static V3 rotxyz(V3 p, float ax, float ay, float az) {
    float c = Cs(ax), s = S(ax), y = p.y * c - p.z * s, z = p.y * s + p.z * c;
    p.y = y; p.z = z;
    c = Cs(ay); s = S(ay);
    float x = p.x * c + p.z * s;
    z = -p.x * s + p.z * c;
    p.x = x; p.z = z;
    c = Cs(az); s = S(az);
    x = p.x * c - p.y * s; y = p.x * s + p.y * c;
    p.x = x; p.y = y;
    return p;
}
/* camera at z = -dist looking +z; f = focal length in pixels */
static inline int proj(V3 p, float dist, float f, float *sx, float *sy) {
    float z = p.z + dist;
    if (z < 0.05f) return 0;
    *sx = 64 + p.x * f / z;
    *sy = 32 - p.y * f / z;
    return 1;
}

/* simple smooth value noise, 2D, wraps every 256 */
static uint8_t VN[256][256];
static int vn_ready;
static void vn_init(void) {
    if (vn_ready) return;
    vn_ready = 1;
    for (int y = 0; y < 256; y++)
        for (int x = 0; x < 256; x++) VN[y][x] = rnd() & 255;
}
static float vnoise(float x, float y) { /* 0..1 */
    int xi = (int)floorf(x), yi = (int)floorf(y);
    float fx = x - xi, fy = y - yi;
    fx = fx * fx * (3 - 2 * fx); fy = fy * fy * (3 - 2 * fy);
    float a = VN[yi & 255][xi & 255], b = VN[yi & 255][(xi + 1) & 255];
    float c = VN[(yi + 1) & 255][xi & 255], d = VN[(yi + 1) & 255][(xi + 1) & 255];
    return (lerpf(lerpf(a, b, fx), lerpf(c, d, fx), fy)) * (1.0f / 255);
}
