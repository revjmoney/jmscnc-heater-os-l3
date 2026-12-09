/* demo_fx2.h: 3D effects. */

/* ===== SOLIDS: flat-shaded platonic solids with dithered faces ===== */
#define MAXV 12
#define MAXF 20
typedef struct { int nv, nf, fn[MAXF]; V3 v[MAXV]; int f[MAXF][4]; } Mesh;
static Mesh SOL[3];
static int sol_ready;
static void mesh_cube(Mesh *m) {
    static const int F[6][4] = {{0, 2, 3, 1}, {4, 5, 7, 6}, {0, 4, 6, 2}, {1, 3, 7, 5}, {0, 1, 5, 4}, {2, 6, 7, 3}};
    m->nv = 8; m->nf = 6;
    for (int i = 0; i < 8; i++) m->v[i] = v3(i & 1 ? 1 : -1, i & 2 ? 1 : -1, i & 4 ? 1 : -1);
    for (int i = 0; i < 6; i++) { m->fn[i] = 4; for (int k = 0; k < 4; k++) m->f[i][k] = F[i][k]; }
}
static void mesh_octa(Mesh *m) {
    m->nv = 6; m->nf = 8;
    m->v[0] = v3(1.45f, 0, 0); m->v[1] = v3(-1.45f, 0, 0); m->v[2] = v3(0, 1.45f, 0);
    m->v[3] = v3(0, -1.45f, 0); m->v[4] = v3(0, 0, 1.45f); m->v[5] = v3(0, 0, -1.45f);
    for (int i = 0; i < 8; i++) { m->fn[i] = 3; m->f[i][0] = i & 1; m->f[i][1] = 2 + (i >> 1 & 1); m->f[i][2] = 4 + (i >> 2 & 1); }
}
static void mesh_icosa(Mesh *m) {
    const float p = 1.618034f, s = 0.85f;
    int n = 0;
    for (int a = -1; a <= 1; a += 2)
        for (int b = -1; b <= 1; b += 2) {
            m->v[n++] = v3(0, a * s, b * p * s);
            m->v[n++] = v3(a * s, b * p * s, 0);
            m->v[n++] = v3(b * p * s, 0, a * s);
        }
    m->nv = 12; m->nf = 0;
    float e2 = 4 * s * s;
    for (int i = 0; i < 12; i++)
        for (int j = i + 1; j < 12; j++)
            for (int k = j + 1; k < 12; k++) {
                V3 a = vsub(m->v[i], m->v[j]), b = vsub(m->v[j], m->v[k]), c = vsub(m->v[i], m->v[k]);
                if (fabsf(vdot(a, a) - e2) < 0.1f && fabsf(vdot(b, b) - e2) < 0.1f && fabsf(vdot(c, c) - e2) < 0.1f && m->nf < MAXF) {
                    m->fn[m->nf] = 3; m->f[m->nf][0] = i; m->f[m->nf][1] = j; m->f[m->nf][2] = k; m->nf++;
                }
            }
}
static void solids_init(void) {
    if (sol_ready) return;
    sol_ready = 1;
    mesh_cube(&SOL[0]); mesh_octa(&SOL[1]); mesh_icosa(&SOL[2]);
}
static void draw_mesh(const Mesh *m, float ax, float ay, float az, float sc, float cx, int edges) {
    V3 w[MAXV];
    float sx[MAXV], sy[MAXV];
    for (int i = 0; i < m->nv; i++) {
        V3 p = rotxyz(v3(m->v[i].x * sc, m->v[i].y * sc, m->v[i].z * sc), ax, ay, az);
        w[i] = p;
        proj(p, 5.5f, 70, &sx[i], &sy[i]);
        sx[i] += cx;
    }
    V3 L = vnorm(v3(-0.5f, 0.7f, -0.6f));
    for (int f = 0; f < m->nf; f++) {
        V3 c = v3(0, 0, 0);
        for (int k = 0; k < m->fn[f]; k++) { c.x += w[m->f[f][k]].x; c.y += w[m->f[f][k]].y; c.z += w[m->f[f][k]].z; }
        V3 n = vnorm(c);
        V3 view = v3(c.x / m->fn[f], c.y / m->fn[f], c.z / m->fn[f] + 5.5f);
        if (vdot(n, view) >= 0) continue; /* back face */
        float lam = vdot(n, L);
        int shade = 6 + (int)(clampf(lam, 0, 1) * 58);
        const int *q = m->f[f];
        for (int k = 1; k + 1 < m->fn[f]; k++) ftri(sx[q[0]], sy[q[0]], sx[q[k]], sy[q[k]], sx[q[k + 1]], sy[q[k + 1]], shade, 0);
        if (edges)
            for (int k = 0; k < m->fn[f]; k++) {
                int a = q[k], b = q[(k + 1) % m->fn[f]];
                dline((int)sx[a], (int)sy[a], (int)sx[b], (int)sy[b], 1);
            }
    }
}
static void solids_draw(float t, float dt) {
    (void)dt;
    memset(C, 0, sizeof C);
    for (int i = 0; i < 40; i++) pset((i * 53 + 7) % 128, (i * 29 + 3) % 64, 1);
    int which = (int)(t / 5) % 3;
    float ph = fmodf(t, 5);
    float sc = ph < 0.4f ? smooth(ph / 0.4f) : ph > 4.6f ? smooth((5 - ph) / 0.4f) : 1;
    sc *= 1.0f + 0.08f * S(t * 3);
    draw_mesh(&SOL[which], t * 0.9f, t * 1.3f, t * 0.4f, sc, 30 * S(t * 0.5f), 1);
}

/* ===== GLENZ: two see-through tetrahedra (a star), xor-filled ===== */
static void glenz_init(void) {}
static void glenz_draw(float t, float dt) {
    (void)dt;
    memset(C, 0, sizeof C);
    static const int T[2][4] = {{0, 3, 5, 6}, {1, 2, 4, 7}};
    V3 w[8];
    float sx[8], sy[8];
    float sc = 1.25f + 0.2f * S(t * 1.7f);
    for (int i = 0; i < 8; i++) {
        w[i] = rotxyz(v3((i & 1 ? 1 : -1) * sc, (i & 2 ? 1 : -1) * sc, (i & 4 ? 1 : -1) * sc), t * 0.7f, t * 1.1f, t * 0.3f);
        proj(w[i], 5.5f, 62, &sx[i], &sy[i]);
        sx[i] += 28 * S(t * 0.6f);
        sy[i] += 6 * S(t * 1.4f);
    }
    for (int k = 0; k < 2; k++)
        for (int f = 0; f < 4; f++) { /* each tetra face: the 3 vertices other than f */
            int a = T[k][(f + 1) & 3], b = T[k][(f + 2) & 3], c = T[k][(f + 3) & 3];
            V3 n = vcross(vsub(w[b], w[a]), vsub(w[c], w[a]));
            V3 mid = v3((w[a].x + w[b].x + w[c].x) / 3, (w[a].y + w[b].y + w[c].y) / 3, (w[a].z + w[b].z + w[c].z) / 3 + 5.5f);
            int front = vdot(n, mid) * (k ? 1 : -1) < 0;
            int shade = front ? 40 + 20 * k : 14 + 8 * k;
            ftri(sx[a], sy[a], sx[b], sy[b], sx[c], sy[c], shade, 1);
        }
    for (int k = 0; k < 2; k++)
        for (int i = 0; i < 4; i++)
            for (int j = i + 1; j < 4; j++) dline((int)sx[T[k][i]], (int)sy[T[k][i]], (int)sx[T[k][j]], (int)sy[T[k][j]], 1);
}

/* ===== DONUT: shaded torus with a z-buffer ===== */
static float ZB[DH][DW];
static void donut_init(void) {}
static void donut_draw(float t, float dt) {
    (void)dt;
    memset(G, 0, sizeof G);
    for (int y = 0; y < DH; y++) for (int x = 0; x < DW; x++) ZB[y][x] = 0;
    float A = t * 1.0f, B = t * 0.6f;
    float cA = Cs(A), sA = S(A), cB = Cs(B), sB = S(B);
    const float R1 = 1, R2 = 2, K2 = 6, K1 = 30 * K2 / 3.2f;
    float ox = 64 + 26 * S(t * 0.4f);
    enum { NTH = 104, NPH = 260 };
    static float CT[NTH], ST[NTH], CP[NPH], SP[NPH];
    static int tabs;
    if (!tabs) {
        tabs = 1;
        for (int i = 0; i < NTH; i++) { CT[i] = cosf(i * TAU_F / NTH); ST[i] = sinf(i * TAU_F / NTH); }
        for (int i = 0; i < NPH; i++) { CP[i] = cosf(i * TAU_F / NPH); SP[i] = sinf(i * TAU_F / NPH); }
    }
    for (int it = 0; it < NTH; it++) {
        float ct = CT[it], st = ST[it];
        for (int ip = 0; ip < NPH; ip++) {
            float cp = CP[ip], sp = SP[ip];
            float cx = R2 + R1 * ct, cy = R1 * st;
            float x = cx * (cB * cp + sA * sB * sp) - cy * cA * sB;
            float y = cx * (sB * cp - sA * cB * sp) + cy * cA * cB;
            float z = K2 + cA * cx * sp + cy * sA;
            float ooz = 1 / z;
            int xp = (int)(ox + K1 * ooz * x), yp = (int)(32 - K1 * ooz * y);
            if ((unsigned)xp >= DW || (unsigned)yp >= DH) continue;
            float L = cp * ct * sB - cA * ct * sp - sA * st + cB * (cA * st - ct * sA * sp);
            if (ooz > ZB[yp][xp]) { ZB[yp][xp] = ooz; G[yp][xp] = g8(L > 0 ? 50 + L * 145 : 22); }
        }
    }
    dither();
}

/* ===== BOUNCER: a shaded checkered ball bouncing in a grid room ===== */
static void bounce_init(void) {}
static void bounce_draw(float t, float dt) {
    (void)dt;
    memset(C, 0, sizeof C);
    /* room: back wall grid and a perspective floor, dotted lines */
    for (int y = 0; y <= 40; y += 8) for (int x = 8; x <= 120; x += 2) pset(x, y, 1);
    for (int x = 8; x <= 120; x += 8) for (int y = 0; y <= 40; y += 2) pset(x, y, 1);
    for (int x = 8; x <= 120; x += 8) dline(x, 40, 64 + (x - 64) * 2, 63, 1);
    static const int FL[4] = {43, 47, 53, 62};
    for (int k = 0; k < 4; k++) hspan(FL[k], 0, DW - 1, 1);
    float ph = fmodf(t * 0.75f, 2), xx = ph < 1 ? ph : 2 - ph;
    float bx = 22 + xx * 84;
    float hop = fabsf(S(t * 2.3f));
    float by = 40 - hop * 22;
    float squash = hop < 0.12f ? 0.8f + hop * 1.66f : 1;
    float rx = 18 / sqrtf(squash), ry = 18 * squash;
    /* shadow on the floor: dithered ellipse that shrinks as the ball rises */
    float sw = 17 - hop * 6;
    for (int y = 53; y < 63; y++)
        for (int x = (int)(bx + 7 - sw); x <= (int)(bx + 7 + sw); x++) {
            float dx = (x - bx - 7) / sw, dy = (y - 58) / 4.0f;
            if (dx * dx + dy * dy < 1 && (unsigned)x < DW) C[y][x] = ((x + y) & 1) && ((y & 1) == 0);
        }
    float spin = t * 3.2f, tilt = 0.35f;
    float ct = Cs(tilt), stl = S(tilt), cs = Cs(spin), ss = S(spin);
    V3 L = vnorm(v3(-0.45f, -0.55f, 0.7f));
    for (int y = (int)(by - ry) - 1; y <= (int)(by + ry) + 1; y++)
        for (int x = (int)(bx - rx) - 1; x <= (int)(bx + rx) + 1; x++) {
            float nx = (x - bx) / rx, ny = (y - by) / ry, d = nx * nx + ny * ny;
            if (d >= 1 || (unsigned)x >= DW || (unsigned)y >= DH) continue;
            float nz = sqrtf(1 - d);
            /* rotate the normal into ball space: tilt about z, spin about y */
            float px = nx * ct - ny * stl, py = nx * stl + ny * ct, pz = nz;
            float qx = px * cs + pz * ss, qz = -px * ss + pz * cs;
            int lat = (int)((asinf(clampf(py, -1, 1)) / PI_F + 0.5f) * 6);
            int lon = (int)((atan2f(qx, qz) / TAU_F + 0.5f) * 10);
            int chk = (lat + lon) & 1;
            float lam = clampf(nx * L.x + ny * L.y + nz * L.z, 0, 1);
            float spec = nz * 2 * (nx * L.x + ny * L.y + nz * L.z) - L.z; /* reflect . view */
            spec = spec > 0 ? powf(spec, 18) : 0;
            float v = chk ? 0.35f + 0.75f * lam : 0.05f + 0.12f * lam;
            v += spec;
            if (d > 0.86f) v = 0; /* dark rim keeps the ball round against the grid */
            C[y][x] = v * 64 > B8[y & 7][x & 7];
        }
}

/* ===== VECTOR BALLS: shaded ball sprites morphing between shapes ===== */
#define NVB 27
static V3 VB[4][NVB];
static void vball_init(void) {
    for (int i = 0; i < NVB; i++) {
        VB[0][i] = v3((i % 3 - 1) * 1.1f, (i / 3 % 3 - 1) * 1.1f, (i / 9 - 1) * 1.1f);
        float y = 1 - (i + 0.5f) * 2 / NVB, r = sqrtf(1 - y * y), a = i * 2.39996f;
        VB[1][i] = v3(r * cosf(a) * 1.8f, y * 1.8f, r * sinf(a) * 1.8f);
        float b = i * TAU_F / NVB;
        VB[2][i] = v3(cosf(b) * 1.9f, sinf(b * 3) * 0.5f, sinf(b) * 1.9f);
        VB[3][i] = v3(cosf(b * 2) * 1.0f, (i - 13) * 0.14f, sinf(b * 2) * 1.0f);
    }
}
static void ball_sprite(int cx, int cy, int r) {
    fcircle(cx, cy, r + 1, 0);
    for (int dy = -r; dy <= r; dy++)
        for (int dx = -r; dx <= r; dx++) {
            float d = (dx * dx + dy * dy) / (float)(r * r);
            if (d > 1) continue;
            float nz = sqrtf(1 - d), lam = (-dx * 0.45f - dy * 0.55f) / r + nz * 0.7f;
            int shade = (int)(clampf(lam * 1.25f, 0, 1) * 70);
            if (d > 0.8f && lam < 0.5f) shade = 0;
            int x = cx + dx, y = cy + dy;
            if ((unsigned)x < DW && (unsigned)y < DH) C[y][x] = shade > B8[y & 7][x & 7];
        }
}
static void vball_draw(float t, float dt) {
    (void)dt;
    memset(C, 0, sizeof C);
    for (int x = 0; x < DW; x += 2) pset(x, 63, 1);
    int a = (int)(t / 4) % 4, b = (a + 1) % 4;
    float k = smooth((fmodf(t, 4) - 3) / 1);
    float sx[NVB], sy[NVB], sz[NVB];
    int ord[NVB];
    for (int i = 0; i < NVB; i++) {
        V3 p = rotxyz(vlerp(VB[a][i], VB[b][i], k), t * 0.6f, t * 0.9f, 0);
        proj(p, 6, 78, &sx[i], &sy[i]);
        sz[i] = p.z; ord[i] = i;
    }
    for (int i = 1; i < NVB; i++) { int v = ord[i], j = i; while (j > 0 && sz[ord[j - 1]] < sz[v]) { ord[j] = ord[j - 1]; j--; } ord[j] = v; }
    for (int n = 0; n < NVB; n++) {
        int i = ord[n];
        int r = (int)(5.2f - sz[i] * 1.1f);
        ball_sprite((int)sx[i], (int)sy[i], r < 3 ? 3 : r);
    }
}

/* ===== DOT MORPH: 512 dots flowing between five shapes ===== */
#define NDM 512
static V3 DM[5][NDM];
static void dmorph_init(void) {
    for (int i = 0; i < NDM; i++) {
        float y = 1 - (i + 0.5f) * 2 / NDM, r = sqrtf(1 - y * y), a = i * 2.39996f;
        DM[0][i] = v3(r * cosf(a) * 1.9f, y * 1.9f, r * sinf(a) * 1.9f);
        float u = (i % 32) * TAU_F / 32, v = (i / 32) * TAU_F / 16;
        DM[1][i] = v3((1.4f + 0.6f * cosf(v)) * cosf(u), 0.6f * sinf(v), (1.4f + 0.6f * cosf(v)) * sinf(u));
        int f = i % 6, q = i / 6; float s = (q % 9) / 4.0f - 1, w = (q / 9 % 9) / 4.0f - 1;
        V3 c = f == 0 ? v3(1, s, w) : f == 1 ? v3(-1, s, w) : f == 2 ? v3(s, 1, w) : f == 3 ? v3(s, -1, w) : f == 4 ? v3(s, w, 1) : v3(s, w, -1);
        DM[2][i] = v3(c.x * 1.3f, c.y * 1.3f, c.z * 1.3f);
        float h = i / (float)NDM;
        DM[3][i] = v3(cosf(h * TAU_F * 5) * 1.2f, (h - 0.5f) * 3.6f, sinf(h * TAU_F * 5) * 1.2f);
        DM[4][i] = v3(((i % 32) - 15.5f) * 0.12f, 0, ((i / 32) - 7.5f) * 0.24f);
    }
}
static void dmorph_draw(float t, float dt) {
    (void)dt;
    memset(C, 0, sizeof C);
    int a = (int)(t / 3.5f) % 5, b = (a + 1) % 5;
    float k = smooth((fmodf(t, 3.5f) - 2.3f) / 1.2f);
    for (int i = 0; i < NDM; i++) {
        V3 p = vlerp(DM[a][i], DM[b][i], k);
        if (a == 4 || b == 4) { /* the flag waves */
            float wv = 0.35f * S(p.x * 2.5f + t * 3) * S(p.z * 1.5f + t * 2);
            p.y += wv * (a == 4 ? 1 - k : k);
        }
        p = rotxyz(p, 0.5f + 0.3f * S(t * 0.4f), t * 0.8f, 0);
        float sx, sy;
        if (!proj(p, 5, 60, &sx, &sy)) continue;
        int x = (int)sx, y = (int)sy;
        if (p.z < -0.8f) { pset(x, y, 1); pset(x + 1, y, 1); pset(x, y + 1, 1); pset(x + 1, y + 1, 1); }
        else if (p.z < 0.9f || ((x ^ y) & 1)) pset(x, y, 1);
    }
}

/* ===== DOT TUNNEL: rings of dots flying past on a curving path ===== */
static void dtun_init(void) {}
static void dtun_draw(float t, float dt) {
    (void)dt;
    memset(C, 0, sizeof C);
    float fz = fmodf(t * 4, 1);
    for (int r = 15; r >= 0; r--) {
        float z = r + 1 - fz, zz = r + t * 4;
        float cx = 2.4f * S(zz * 0.21f + t * 0.4f) - 2.4f * S(t * 4 * 0.21f + t * 0.4f);
        float cy = 1.4f * S(zz * 0.17f) - 1.4f * S(t * 4 * 0.17f);
        int n = 20;
        for (int i = 0; i < n; i++) {
            float a = i * TAU_F / n + zz * 0.15f;
            float x = cx + 2.2f * Cs(a), y = cy + 2.2f * S(a);
            int sx = 64 + (int)(x / z * 40), sy = 32 + (int)(y / z * 40);
            if (z < 3) { pset(sx, sy, 1); pset(sx + 1, sy, 1); pset(sx, sy + 1, 1); pset(sx + 1, sy + 1, 1); }
            else if (z < 9 || (i & 1)) pset(sx, sy, 1);
        }
    }
}

/* ===== LORENZ: the attractor's trail, rotating, brightest at the head ===== */
#define NLZ 1400
static float LZ[NLZ][3];
static int lz_head;
static float lx, ly, lz;
static void lorenz_init(void) {
    lx = 0.1f; ly = 0; lz = 0; lz_head = 0;
    for (int i = 0; i < NLZ; i++) { LZ[i][0] = 0.1f; LZ[i][1] = 0; LZ[i][2] = 0; }
    for (int i = 0; i < 1500; i++) { /* settle onto the attractor */
        float dx = 10 * (ly - lx), dy = lx * (28 - lz) - ly, dz = lx * ly - 8.0f / 3 * lz;
        lx += dx * 0.005f; ly += dy * 0.005f; lz += dz * 0.005f;
        LZ[i % NLZ][0] = lx; LZ[i % NLZ][1] = ly; LZ[i % NLZ][2] = lz;
    }
    lz_head = 1500 % NLZ;
}
static void lorenz_draw(float t, float dt) {
    (void)dt;
    for (int s = 0; s < 7; s++) {
        float dx = 10 * (ly - lx), dy = lx * (28 - lz) - ly, dz = lx * ly - 8.0f / 3 * lz;
        lx += dx * 0.005f; ly += dy * 0.005f; lz += dz * 0.005f;
        LZ[lz_head][0] = lx; LZ[lz_head][1] = ly; LZ[lz_head][2] = lz;
        lz_head = (lz_head + 1) % NLZ;
    }
    memset(G, 0, sizeof G);
    float a = t * 0.35f, ca = Cs(a), sa = S(a);
    int px = 0, py = 0;
    for (int n = 0; n < NLZ; n++) {
        int i = (lz_head + n) % NLZ;
        float X = LZ[i][0] * ca - LZ[i][1] * sa;
        int x = 64 + (int)(X * 2.0f), y = 62 - (int)(LZ[i][2] * 1.12f);
        if (n) gline(px, py, x, y, 40 + n * 215 / NLZ);
        px = x; py = y;
    }
    dither();
    fcircle(px, py, 1, 1);
}

/* ===== OUTRUN: striped sun, mountains and a rushing neon grid ===== */
static const uint8_t MTN[17] = {6, 10, 4, 13, 8, 15, 7, 3, 9, 14, 6, 11, 5, 12, 9, 4, 7};
static void outrun_init(void) {}
static void outrun_draw(float t, float dt) {
    (void)dt;
    const int hz = 34;
    memset(G, 0, sizeof G);
    for (int y = hz - 10; y < hz; y++) for (int x = 0; x < DW; x++) G[y][x] = (y - hz + 10) * 9; /* glow at the horizon */
    for (int i = 0; i < 30; i++) G[(i * 7 + 1) % (hz - 12)][(i * 41 + 9) % DW] = (i & 3) == ((int)(t * 3) & 3) ? 0 : 255;
    int scy = 26, R = 17;
    for (int y = scy - R; y < hz; y++)
        for (int x = 64 - R; x <= 64 + R; x++) {
            int dx = x - 64, dy = y - scy;
            if (dx * dx + dy * dy > R * R || y < 0) continue;
            int cut = y > scy - 4 && ((y - (scy - 4) + (int)(t * 6)) % 5) < (y - scy + 8) / 4; /* stripes thicken downward */
            if (!cut) G[y][x] = g8(255 - (y - (scy - R)) * 3);
        }
    dither();
    /* mountains: black silhouette, white ridge */
    for (int x = 0; x < DW; x++) {
        float fx = (x + t * 3) / 8.0f;
        int i = (int)fx, i0 = i % 17, i1 = (i + 1) % 17;
        float k = fx - i, h = MTN[i0] + (MTN[i1] - MTN[i0]) * k;
        int top = hz - (int)h;
        for (int y = top; y < hz; y++) pset(x, y, 0);
        pset(x, top, 1);
    }
    for (int y = hz; y < DH; y++) hspan(y, 0, DW - 1, 0);
    hspan(hz, 0, DW - 1, 1);
    float ph = fmodf(t * 1.8f, 1);
    for (int k = 0; k < 12; k++) { /* horizontal lines come toward us */
        float z = k + 1 - ph;
        int y = hz + (int)(30.0f / z);
        if (y < DH) hspan(y, 0, DW - 1, 1);
    }
    float curve = 30 * S(t * 0.35f);
    for (int i = -10; i <= 10; i++) dline(64 + (int)(curve * 0.2f), hz, 64 + i * 22 + (int)curve, DH - 1, 1);
}

/* ===== VOXEL: a flight over shaded hills (heightmap ray casting) ===== */
static uint8_t HM[256][256], HC[256][256];
static int vox_ready;
static void voxel_init(void) {
    if (vox_ready) return;
    vox_ready = 1;
    vn_init();
    for (int y = 0; y < 256; y++)
        for (int x = 0; x < 256; x++) {
            float h = 0, amp = 1, f = 1.0f / 64, tot = 0;
            for (int o = 0; o < 5; o++) { h += vnoise(x * f * 1.0f + o * 17, y * f + o * 31) * amp; tot += amp; amp *= 0.5f; f *= 2; }
            h /= tot;
            h = h * h * 1.6f;
            HM[y][x] = g8(h * 255);
        }
    for (int y = 0; y < 256; y++)
        for (int x = 0; x < 256; x++) {
            int d = HM[y][x] - HM[y][(x + 2) & 255] + HM[y][x] - HM[(y + 2) & 255][x];
            int c = 90 + d * 16 + HM[y][x] / 3;
            if (HM[y][x] < 40) c = 40 + ((x + y) & 4 ? 10 : 0); /* water */
            HC[y][x] = g8((float)c);
        }
}
static void voxel_draw(float t, float dt) {
    (void)dt;
    float ang = 0.4f * S(t * 0.18f) + t * 0.12f;
    float px = 128 + t * 26 * Cs(ang * 0.5f), py = 128 + t * 26 * S(ang * 0.5f);
    float ground = 0; /* clear the highest point just ahead */
    for (int k = 0; k < 40; k += 4) {
        int g = HM[(int)(py + S(ang) * k) & 255][(int)(px + Cs(ang) * k) & 255];
        if (g > ground) ground = g;
    }
    static float camh = 0;
    float want = (ground < 40 ? 40 : ground) * 0.25f + 14;
    camh = camh == 0 ? want : camh + (want - camh) * 0.06f;
    float bank = 0.25f * S(t * 0.18f + 0.8f);
    int ybuf[DW];
    for (int x = 0; x < DW; x++) ybuf[x] = DH;
    memset(G, 0, sizeof G);
    for (int x = 0; x < DW; x++) {
        float ra = ang + (x - 64) / 128.0f * 1.0f, ca = Cs(ra), sa = S(ra);
        float z = 1, dz = 0.6f;
        float roll = (x - 64) * bank;
        while (z < 170) {
            int mx = (int)(px + ca * z) & 255, my = (int)(py + sa * z) & 255;
            float h = HM[my][mx] < 40 ? 40 : HM[my][mx];
            int sy = (int)((camh - h * 0.25f) * 90 / z + 22 + roll);
            if (sy < ybuf[x]) {
                float fog = clampf(z / 170, 0, 1);
                int c = g8(HC[my][mx] * (1 - fog));
                for (int y = sy < 0 ? 0 : sy; y < ybuf[x]; y++) G[y][x] = c;
                if (sy >= 0 && ybuf[x] - sy > 0) G[sy][x] = 255; /* ridge line */
                ybuf[x] = sy;
            }
            z += dz; dz *= 1.025f;
        }
        for (int y = 0; y < ybuf[x] && y < DH; y++) G[y][x] = ((x * 7 + y * 13) % 97 == 0) ? 255 : 0; /* stars */
    }
    dither();
}

/* ===== RAYCASTER: walking a maze with textured walls ===== */
#define MZ 15
static uint8_t RM[MZ][MZ];
static float rc_x, rc_y, rc_a, rc_ta, rc_tx, rc_ty, rc_ft;
static int rc_cx, rc_cy, rc_dir, rc_state;
static void maze_carve(uint8_t m[][MZ], int n) { /* perfect maze on the odd cells, walls = 1 */
    int sx[64], sy[64], sp = 0;
    memset(m, 1, MZ * MZ);
    sx[0] = 1; sy[0] = 1; m[1][1] = 0; sp = 1;
    while (sp) {
        int x = sx[sp - 1], y = sy[sp - 1], opts[4], no = 0;
        static const int D[4][2] = {{2, 0}, {-2, 0}, {0, 2}, {0, -2}};
        for (int d = 0; d < 4; d++) {
            int nx = x + D[d][0], ny = y + D[d][1];
            if (nx > 0 && ny > 0 && nx < n - 1 && ny < n - 1 && m[ny][nx]) opts[no++] = d;
        }
        if (!no) { sp--; continue; }
        int d = opts[rnd() % no];
        m[y + D[d][1] / 2][x + D[d][0] / 2] = 0;
        m[y + D[d][1]][x + D[d][0]] = 0;
        sx[sp] = x + D[d][0]; sy[sp] = y + D[d][1]; sp++;
    }
}
static const int DIRX[4] = {1, 0, -1, 0}, DIRY[4] = {0, 1, 0, -1};
static void ray_init(void) {
    maze_carve(RM, MZ);
    rc_cx = 1; rc_cy = 1; rc_dir = RM[1][2] ? 1 : 0;
    rc_x = 1.5f; rc_y = 1.5f; rc_a = rc_ta = rc_dir * PI_F / 2; rc_state = 0; rc_ft = 0;
}
static int open_dir(int d) { return !RM[rc_cy + DIRY[d & 3]][rc_cx + DIRX[d & 3]]; }
static void ray_draw(float t, float dt) {
    (void)t;
    /* right-hand rule walker: state 0 decide, 1 turning, 2 moving */
    if (rc_state == 0) {
        int nd = open_dir(rc_dir + 1) ? rc_dir + 1 : open_dir(rc_dir) ? rc_dir : open_dir(rc_dir + 3) ? rc_dir + 3 : rc_dir + 2;
        nd &= 3;
        float diff = (nd - rc_dir) * PI_F / 2;
        if (nd == ((rc_dir + 3) & 3)) diff = -PI_F / 2;
        if (nd == ((rc_dir + 2) & 3)) diff = PI_F;
        rc_dir = nd;
        rc_ta = rc_a + diff;
        rc_state = diff != 0 ? 1 : 2; rc_ft = 0;
        rc_tx = rc_cx + DIRX[nd] + 0.5f; rc_ty = rc_cy + DIRY[nd] + 0.5f;
    }
    rc_ft += dt;
    if (rc_state == 1 && rc_ft >= 0.45f) { rc_a = rc_ta; rc_state = 2; rc_ft = 0; }
    float view_a = rc_state == 1 ? rc_a + (rc_ta - rc_a) * smooth(rc_ft / 0.45f) : rc_a;
    float vx = rc_cx + 0.5f, vy = rc_cy + 0.5f;
    if (rc_state == 2) {
        float k = smooth(rc_ft / 0.5f);
        vx = lerpf(rc_cx + 0.5f, rc_tx, k); vy = lerpf(rc_cy + 0.5f, rc_ty, k);
        if (rc_ft >= 0.5f) { rc_cx = (int)rc_tx; rc_cy = (int)rc_ty; rc_state = 0; vx = rc_tx; vy = rc_ty; }
    }
    rc_x = vx; rc_y = vy;
    float dx = Cs(view_a), dy = S(view_a), plx = -dy * 0.75f, ply = dx * 0.75f;
    for (int x = 0; x < DW; x++) {
        float cam = 2.0f * x / DW - 1, rx = dx + plx * cam, ry = dy + ply * cam;
        int mx = (int)rc_x, my = (int)rc_y, side = 0, sx = rx < 0 ? -1 : 1, sy = ry < 0 ? -1 : 1;
        float ddx = fabsf(1 / (rx + 1e-6f)), ddy = fabsf(1 / (ry + 1e-6f));
        float sdx = (rx < 0 ? rc_x - mx : mx + 1 - rc_x) * ddx, sdy = (ry < 0 ? rc_y - my : my + 1 - rc_y) * ddy;
        for (int n = 0; n < 64; n++) {
            if (sdx < sdy) { sdx += ddx; mx += sx; side = 0; } else { sdy += ddy; my += sy; side = 1; }
            if (mx < 0 || my < 0 || mx >= MZ || my >= MZ || RM[my][mx]) break;
        }
        float dist = side ? sdy - ddy : sdx - ddx;
        if (dist < 0.05f) dist = 0.05f;
        float hitp = side ? rc_x + dist * rx : rc_y + dist * ry;
        hitp -= floorf(hitp);
        int h = (int)(DH / dist), y0 = 32 - h / 2, y1 = 32 + h / 2;
        int tu = (int)(hitp * 16);
        float shade = clampf(1.15f / (1 + dist * 0.45f), 0, 1) * (side ? 0.72f : 1);
        for (int y = 0; y < DH; y++) {
            if (y < y0) G[y][x] = 0;
            else if (y >= y1) G[y][x] = g8((y - 32) * 3.2f - 20);
            else {
                int tv = (y - y0) * 16 / (h ? h : 1);
                int mortar = (tv & 7) == 0 || ((tu + ((tv >> 3) & 1) * 8) & 15) == 0;
                G[y][x] = mortar ? 0 : g8(255 * shade);
            }
        }
    }
    dither();
}
