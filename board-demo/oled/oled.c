/* oled: live status on a 0.96" SSD1306 128x64 I2C OLED (address 0x3C) on the L3+ control board's
 * hashboard I2C bus (/dev/i2c-0, the PIC bus; idle in CPU-miner mode).
 * Shows hashrate, shares, both fan RPMs, CPU use, MPU clock and uptime. Refreshes every 2 s.
 * No display connected: it retries quietly every 10 s, so it is safe to run always.
 * Fun: a pixel miner swings a pickaxe next to the hashrate (snoozes when offline), and every accepted
 * share sets off fireworks and "SHARE!" across the whole screen.
 * Demo show: when the miner has been stopped for 15 s (/config/mine off), or /tmp/oled.demo exists,
 * the screen plays 42 demo effects (demo_*.h) at up to 60 fps, pushing frames straight through the
 * I2C2 registers (i2cfast.h, /config/oled.khz, default 1500) instead of the kernel's 100 kHz.
 * Mining back on: the status screen returns within a second.
 * Build: arm-linux-gnueabihf-gcc -static -O2 -mcpu=cortex-a8 -mfpu=neon -mfloat-abi=hard -o oled oled.c -lm -lpthread
 * Usage: oled            run forever
 *        oled -pbm FILE [N]  render one frame to a PBM image (no I2C): N 0-5 miner pose,
 *                            20+ fireworks step N-20, 99 snoozing
 *        oled -demo [NAME]   play the show (or one effect, looping) now, in the foreground
 *        oled -render FILE [FPS] [NAME]  render one pass of the show (or one effect) to raw frames,
 *                            1024 bytes each in SSD1306 page order; the index goes to stderr */
#include <dirent.h>
#include <sys/stat.h>
#include <sys/socket.h>
#include <netinet/in.h>
#include <arpa/inet.h>
#include <pthread.h>
#include <sched.h>
#include <fcntl.h>
#include <linux/i2c-dev.h>
#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/ioctl.h>
#include <sys/mman.h>
#include <time.h>
#include <unistd.h>
#include "font.h"

#define ADDR 0x3C
static uint8_t fb[8][128];

/* ---------- drawing ---------- */
static void px(int x, int y) {
    if (x >= 0 && x < 128 && y >= 0 && y < 64) fb[y >> 3][x] |= 1 << (y & 7);
}
static void text(int col, int row, const char *s) { /* 21 x 8 grid of 6x8 cells */
    for (int x = col * 6; *s && x < 128; s++, x += 6) {
        int c = *s >= 'a' && *s <= 'z' ? *s - 32 : *s;
        if (c < 32 || c > 126) c = '?';
        for (int i = 0; i < 6 && x + i < 128; i++) fb[row][x + i] |= font6x8[c - 32][i];
    }
}
static void big(int x0, int y0, const char *s) { /* 2x scaled */
    for (int x = x0; *s; s++, x += 12) {
        int c = *s >= 'a' && *s <= 'z' ? *s - 32 : *s;
        if (c < 32 || c > 126) c = '?';
        for (int i = 0; i < 6; i++)
            for (int y = 0; y < 8; y++)
                if (font6x8[c - 32][i] >> y & 1) {
                    px(x + 2 * i, y0 + 2 * y); px(x + 2 * i + 1, y0 + 2 * y);
                    px(x + 2 * i, y0 + 2 * y + 1); px(x + 2 * i + 1, y0 + 2 * y + 1);
                }
    }
}

static void line(int x0, int y0, int x1, int y1) {
    int dx = abs(x1 - x0), dy = -abs(y1 - y0), sx = x0 < x1 ? 1 : -1, sy = y0 < y1 ? 1 : -1, e = dx + dy;
    for (;;) {
        px(x0, y0);
        if (x0 == x1 && y0 == y1) break;
        int e2 = 2 * e;
        if (e2 >= dy) { e += dy; x0 += sx; }
        if (e2 <= dx) { e += dx; y0 += sy; }
    }
}
static void circle(int cx, int cy, int r) {
    for (int a = 0; a < 32; a++) px(cx + (int)lround(r * cos(a * M_PI / 16)), cy + (int)lround(r * sin(a * M_PI / 16)));
}

/* ---------- fun: pickaxe miner in the corner (x 100..127, pages 1..3 = y 8..31) ---------- */
#define MX 100
#define MY 8
static void miner(int pose, int snooze) {
    for (int p = 1; p <= 3; p++) memset(&fb[p][MX], 0, 128 - MX);
    /* rock */
    line(MX + 19, MY + 23, MX + 21, MY + 17); line(MX + 21, MY + 17, MX + 25, MY + 15);
    line(MX + 25, MY + 15, MX + 27, MY + 18); line(MX + 27, MY + 18, MX + 27, MY + 23);
    line(MX + 18, MY + 23, MX + 27, MY + 23); px(MX + 23, MY + 19); px(MX + 25, MY + 21);
    /* miner: helmet with lamp, head, body, legs */
    circle(MX + 6, MY + 6, 3);
    line(MX + 2, MY + 3, MX + 10, MY + 3); px(MX + 10, MY + 2); px(MX + 11, MY + 2);
    line(MX + 6, MY + 9, MX + 6, MY + 16);
    line(MX + 6, MY + 16, MX + 3, MY + 23); line(MX + 6, MY + 16, MX + 9, MY + 23);
    if (snooze) { /* resting: pickaxe leaning on the rock, Zz floating up */
        line(MX + 6, MY + 12, MX + 12, MY + 15); line(MX + 12, MY + 15, MX + 19, MY + 18);
        line(MX + 18, MY + 15, MX + 20, MY + 21);
        int z = pose % 3;
        int zx = MX + 12, zy = MY + 6 - z * 2;
        line(zx, zy, zx + 3, zy); line(zx + 3, zy, zx, zy + 3); line(zx, zy + 3, zx + 3, zy + 3);
        if (z) { zx += 5; zy -= 3; line(zx, zy, zx + 2, zy); line(zx + 2, zy, zx, zy + 2); line(zx, zy + 2, zx + 2, zy + 2); }
        return;
    }
    /* swing: handle angle per pose (0 = raised behind, 3 = striking the rock) */
    static const double ang[6] = {-150, -105, -45, 15, -45, -105};
    double a = ang[pose % 6] * M_PI / 180;
    int hx = MX + 9, hy = MY + 12; /* hands */
    int ex = hx + (int)lround(11 * cos(a)), ey = hy + (int)lround(11 * sin(a));
    line(MX + 6, MY + 11, hx, hy); /* arms */
    line(hx, hy, ex, ey);          /* handle */
    double pa = a + M_PI / 2;      /* pick head across the handle end */
    line(ex - (int)lround(4 * cos(pa)), ey - (int)lround(4 * sin(pa)), ex + (int)lround(4 * cos(pa)), ey + (int)lround(4 * sin(pa)));
    if (pose % 6 == 3) { /* sparks on impact */
        static const int sp[][2] = {{0, -3}, {2, -5}, {-2, -4}, {3, -1}, {1, -7}, {-3, -2}};
        for (int i = 0; i < 6; i++)
            if (rand() & 1) px(ex + sp[i][0], ey + sp[i][1]);
    }
}

/* ---------- fun: share fireworks, full screen ---------- */
static void fireworks_frame(int step, long shares) {
    static const int cx[3] = {30, 96, 64}, cy[3] = {22, 18, 40}, t0[3] = {0, 4, 8};
    memset(fb, 0, sizeof fb);
    for (int b = 0; b < 3; b++) {
        int t = step - t0[b];
        if (t < 0) { /* rocket on its way up */
            int y = 63 - (step + 1) * (63 - cy[b]) / (t0[b] + 1);
            line(cx[b], y, cx[b], y + 3);
            continue;
        }
        if (t > 9) continue;
        int r = 3 + t * 3;
        for (int k = 0; k < 14; k++) {
            double a = k * 2 * M_PI / 14 + b;
            int x = cx[b] + (int)lround(r * cos(a)), y = cy[b] + (int)lround(r * sin(a)) + t * t / 6; /* gravity */
            px(x, y);
            if (t < 7) px(cx[b] + (int)lround((r - 3) * cos(a)), cy[b] + (int)lround((r - 3) * sin(a)) + t * t / 6);
        }
    }
    if (step >= 10) { /* the banner */
        memset(&fb[2][10], 0, 108); memset(&fb[3][10], 0, 108); memset(&fb[4][10], 0, 108); memset(&fb[5][10], 0, 108);
        big(28, 18, "SHARE!");
        char l[24];
        snprintf(l, sizeof l, "#%ld ACCEPTED", shares);
        text((21 - (int)strlen(l)) / 2, 5, l);
    }
}

/* ---------- data ---------- */
static double jnum(const char *j, const char *key) { /* "key":number */
    char k[64];
    snprintf(k, sizeof k, "\"%s\":", key);
    const char *p = strstr(j, k);
    return p ? atof(p + strlen(k)) : -1;
}
static double now(void) {
    struct timespec t;
    clock_gettime(CLOCK_MONOTONIC, &t);
    return t.tv_sec + t.tv_nsec / 1e9;
}
/* tach pulse counts: gpio112 = IRQ 256 (fan 1), gpio110 = IRQ 254 (fan 2) */
static void tach(double *f1, double *f2) {
    char l[256];
    *f1 = *f2 = -1;
    FILE *f = fopen("/proc/interrupts", "r");
    if (!f) return;
    while (fgets(l, sizeof l, f)) {
        int irq; double n;
        if (sscanf(l, " %d: %lf", &irq, &n) == 2) {
            if (irq == 256) *f1 = n;
            if (irq == 254) *f2 = n;
        }
    }
    fclose(f);
}
static void cpustat(double *total, double *idle) {
    double v[10] = {0};
    *total = *idle = 0;
    FILE *f = fopen("/proc/stat", "r");
    if (!f) return;
    if (fscanf(f, "cpu %lf %lf %lf %lf %lf %lf %lf %lf", &v[0], &v[1], &v[2], &v[3], &v[4], &v[5], &v[6], &v[7]) >= 4)
        for (int i = 0; i < 8; i++) *total += v[i];
    *idle = v[3] + v[4];
    fclose(f);
}
static int mpu_mhz(void) { /* CM_CLKSEL_DPLL_MPU M/N and M2 */
    static volatile uint32_t *cm;
    if (!cm) {
        int fd = open("/dev/mem", O_RDONLY | O_SYNC);
        if (fd < 0) return 0;
        void *m = mmap(0, 4096, PROT_READ, MAP_SHARED, fd, 0x44E00000);
        close(fd);
        if (m == MAP_FAILED) return 0;
        cm = m;
    }
    uint32_t sel = cm[0x42C / 4], m2 = cm[0x4A8 / 4] & 0x1f;
    uint32_t M = sel >> 8 & 0x7ff, N = sel & 0x7f;
    if (!m2 || !M) return 0;
    return (int)(24.0 * M / (N + 1) / m2 + 0.5);
}

/* /config/mode = "hashboards": stock cgminer mines on the hashboards, which share this I2C bus (PICs at
 * 0x50..0x53), so the screen stays on the kernel driver and the demo show (fast path) never runs. */
static int hb_mode(void) {
    char b[16] = "";
    FILE *f = fopen("/config/mode", "r");
    if (!f) return 0;
    if (!fgets(b, sizeof b, f)) b[0] = 0;
    fclose(f);
    return !strncmp(b, "hashboards", 10);
}
/* hbcheck is testing a hashboard: stay on the kernel driver and show its progress */
static int hb_busy(void) { return access("/tmp/hbcheck.busy", F_OK) == 0; }
static void bus_state(const char *s) {
    FILE *f = fopen("/tmp/oled.bus", "w");
    if (f) { fprintf(f, "%s\n", s); fclose(f); }
}
/* cgminer's text API on 127.0.0.1:4028: "summary" -> "...,MHS 5s=1.23,...,Accepted=4,..." */
static int cg_summary(char *out, int n) {
    int s = socket(AF_INET, SOCK_STREAM, 0);
    if (s < 0) return -1;
    struct sockaddr_in a = {0};
    a.sin_family = AF_INET;
    a.sin_port = htons(4028);
    a.sin_addr.s_addr = htonl(0x7F000001);
    struct timeval tv = {1, 0};
    setsockopt(s, SOL_SOCKET, SO_RCVTIMEO, &tv, sizeof tv);
    setsockopt(s, SOL_SOCKET, SO_SNDTIMEO, &tv, sizeof tv);
    int got = 0;
    if (!connect(s, (struct sockaddr *)&a, sizeof a) && write(s, "summary", 7) == 7) {
        int r;
        while (got < n - 1 && (r = read(s, out + got, n - 1 - got)) > 0) got += r;
    }
    close(s);
    out[got] = 0;
    return got > 0 ? 0 : -1;
}
static double cg_num(const char *j, const char *k) {
    const char *p = strstr(j, k);
    return p ? atof(p + strlen(k)) : -1;
}

static double pt, pf1 = -1, pf2 = -1, ptot, pidle;
static int g_conn;
static long g_acc = -1, g_party;

static void frame(void) {
    char j[4096] = "", l[32];
    memset(fb, 0, sizeof fb);
    if (hb_busy()) { /* hbcheck progress: "J2" then up to 6 lines */
        char b[24];
        FILE *h = fopen("/tmp/hbcheck.busy", "r");
        int row = 0;
        if (h) {
            if (fgets(b, sizeof b, h)) { b[strcspn(b, "\n")] = 0; snprintf(l, sizeof l, "HASHBOARD CHECK %s", b); text(0, 0, l); }
            while (row < 6 && fgets(b, sizeof b, h)) { b[strcspn(b, "\n")] = 0; text(0, 2 + row++, b); }
            fclose(h);
        }
        return;
    }
    if (hb_mode()) { /* stock cgminer on the hashboards */
        int ok = !cg_summary(j, sizeof j) && strstr(j, "SUMMARY");
        g_conn = ok;
        if (ok) {
            long acc = (long)cg_num(j, "Accepted=");
            if (g_acc >= 0 && acc > g_acc) g_party = acc;
            g_acc = acc;
        }
        text(0, 0, ok ? "ORPHAN/L3+ HASHBOARDS" : "ORPHAN/L3+ NO CGMINER");
        double mh = ok ? cg_num(j, "MHS 5s=") : -1;
        if (ok && mh < 0) mh = cg_num(j, "GHS 5s="); /* the L3+ cgminer puts MH/s in its GHS fields */
        if (mh >= 0) snprintf(l, sizeof l, "%.1f MH/S", mh); else snprintf(l, sizeof l, "-- MH/S");
        big(0, 10, l);
        snprintf(l, sizeof l, "SHARES %.0f/%.0f", ok ? cg_num(j, "Accepted=") : 0, ok ? cg_num(j, "Rejected=") : 0);
        text(0, 4, l);
        double t = now(), f1, f2;
        tach(&f1, &f2);
        char r1[8] = "----", r2[8] = "----";
        double dt = t - pt;
        if (pt > 0 && dt > 0.5) {
            if (f1 >= 0 && pf1 >= 0 && f1 >= pf1) snprintf(r1, sizeof r1, "%4.0f", (f1 - pf1) / dt * 30);
            if (f2 >= 0 && pf2 >= 0 && f2 >= pf2) snprintf(r2, sizeof r2, "%4.0f", (f2 - pf2) / dt * 30);
        }
        pt = t; pf1 = f1; pf2 = f2;
        snprintf(l, sizeof l, "FAN1 %s FAN2 %s", r1, r2);
        text(0, 5, l);
        long up = ok ? (long)cg_num(j, "Elapsed=") : 0;
        if (up >= 86400) snprintf(l, sizeof l, "UP %ldD %ldH", up / 86400, up % 86400 / 3600);
        else snprintf(l, sizeof l, "UP %ldH %02ldM", up / 3600, up % 3600 / 60);
        text(0, 7, l);
        return;
    }
    FILE *f = fopen("/tmp/l3lab/l3cpu.json", "r");
    if (f) { j[fread(j, 1, sizeof j - 1, f)] = 0; fclose(f); }
    int fresh = j[0] && time(NULL) - (long)jnum(j, "time") < 60;
    int conn = fresh && strstr(j, "\"connected\":true");
    g_conn = conn;
    if (fresh) {
        long acc = (long)jnum(j, "accepted");
        if (g_acc >= 0 && acc > g_acc) g_party = acc; /* new share: celebrate */
        g_acc = acc;
    }

    double t = now(), f1, f2, tot, idl;
    tach(&f1, &f2);
    cpustat(&tot, &idl);
    double dt = t - pt;
    char r1[8] = "----", r2[8] = "----", cpu[8] = "--";
    if (pt > 0 && dt > 0.5) {
        if (f1 >= 0 && pf1 >= 0 && f1 >= pf1) snprintf(r1, sizeof r1, "%4.0f", (f1 - pf1) / dt * 30);
        if (f2 >= 0 && pf2 >= 0 && f2 >= pf2) snprintf(r2, sizeof r2, "%4.0f", (f2 - pf2) / dt * 30);
        if (tot > ptot) snprintf(cpu, sizeof cpu, "%.0f%%", 100 * (1 - (idl - pidle) / (tot - ptot)));
    }
    pt = t; pf1 = f1; pf2 = f2; ptot = tot; pidle = idl;

    text(0, 0, conn ? "ORPHAN/L3+ MINING" : fresh ? "ORPHAN/L3+ OFFLINE" : "ORPHAN/L3+ NO MINER");
    if (fresh) snprintf(l, sizeof l, "%.2f H/S", jnum(j, "hashrate")); else snprintf(l, sizeof l, "-- H/S");
    big(0, 10, l);
    snprintf(l, sizeof l, "SHARES %.0f/%.0f", fresh ? jnum(j, "accepted") : 0, fresh ? jnum(j, "rejected") : 0);
    text(0, 4, l);
    snprintf(l, sizeof l, "FAN1 %s FAN2 %s", r1, r2);
    text(0, 5, l);
    snprintf(l, sizeof l, "CPU %s  %d MHZ", cpu, mpu_mhz());
    text(0, 6, l);
    long up = fresh ? (long)jnum(j, "elapsed") : 0;
    if (up >= 86400) snprintf(l, sizeof l, "UP %ldD %ldH", up / 86400, up % 86400 / 3600);
    else snprintf(l, sizeof l, "UP %ldH %02ldM", up / 3600, up % 3600 / 60);
    text(0, 7, l);
}

/* ---------- SSD1306 ---------- */
static int fd = -1;
static int cmds(const uint8_t *c, int n) {
    uint8_t b[40];
    b[0] = 0x00;
    memcpy(b + 1, c, n);
    return write(fd, b, n + 1) == n + 1 ? 0 : -1;
}
static int oled_open(void) {
    static const uint8_t init[] = {0xAE, 0xD5, 0x80, 0xA8, 0x3F, 0xD3, 0x00, 0x40, 0x8D, 0x14, 0x20, 0x00,
                                   0xA1, 0xC8, 0xDA, 0x12, 0x81, 0x8F, 0xD9, 0xF1, 0xDB, 0x40, 0xA4, 0xA6, 0xAF};
    if (fd < 0) fd = open("/dev/i2c-0", O_RDWR);
    if (fd < 0 || ioctl(fd, I2C_SLAVE, ADDR) < 0) return -1;
    return cmds(init, sizeof init);
}
static int oled_show(void) {
    static const uint8_t win[] = {0x21, 0, 127, 0x22, 0, 7};
    if (cmds(win, sizeof win)) return -1;
    uint8_t b[33];
    b[0] = 0x40;
    for (int p = 0; p < 8; p++)
        for (int x = 0; x < 128; x += 32) {
            memcpy(b + 1, &fb[p][x], 32);
            if (write(fd, b, 33) != 33) return -1;
        }
    return 0;
}

static int oled_corner(void) { /* push only the miner corner */
    static const uint8_t win[] = {0x21, MX, 127, 0x22, 1, 3};
    if (cmds(win, sizeof win)) return -1;
    uint8_t b[1 + 128 - MX];
    b[0] = 0x40;
    for (int p = 1; p <= 3; p++) {
        memcpy(b + 1, &fb[p][MX], 128 - MX);
        if (write(fd, b, sizeof b) != (ssize_t)sizeof b) return -1;
    }
    return 0;
}
static void msleep(int ms) {
    struct timespec t = {ms / 1000, ms % 1000 * 1000000L};
    nanosleep(&t, 0);
}

/* ---------- demo show ---------- */
#include "i2cfast.h"
#define NDEMOS 44 /* intro + 42 effects + outro; demo_show.h checks it */
#include "demo_core.h"
#include "demo_fx1.h"
#include "demo_fx2.h"
#include "demo_fx3.h"
#include "demo_acid.h"
#include "demo_fx4.h"
#include "demo_show.h"

static int miner_running(void) { /* a process named l3cpu */
    DIR *d = opendir("/proc");
    struct dirent *e;
    int found = 0;
    if (!d) return 1;
    while (!found && (e = readdir(d))) {
        if (e->d_name[0] < '0' || e->d_name[0] > '9') continue;
        char p[64], c[32] = "";
        snprintf(p, sizeof p, "/proc/%s/comm", e->d_name);
        FILE *f = fopen(p, "r");
        if (!f) continue;
        if (fgets(c, sizeof c, f) && (!strncmp(c, "l3cpu", 5) || !strncmp(c, "cgminer", 7))) found = 1;
        fclose(f);
        if (found) { /* the overclock check runs l3cpu -selftest for a few seconds: not mining */
            char cl[256] = "";
            snprintf(p, sizeof p, "/proc/%s/cmdline", e->d_name);
            if ((f = fopen(p, "r"))) {
                size_t n = fread(cl, 1, sizeof cl - 1, f);
                fclose(f);
                for (size_t i = 0; i < n; i++) if (!cl[i]) cl[i] = ' ';
                cl[n] = 0;
                if (strstr(cl, "-selftest")) found = 0;
            }
        }
    }
    closedir(d);
    return found;
}
/* soft-reset the I2C2 controller and finish one tiny transfer (SSD1306 NOP), so the bus is idle
 * and the kernel driver can take over again */
static void bus_recover(void) { /* only possible once a kernel snapshot exists this boot */
    if (access("/tmp/i2c2.kernel", F_OK)) return;
    if (!fast_open(400)) fast_release();
}
static volatile sig_atomic_t g_quit;
static void on_term(int s) { (void)s; g_quit = 1; }
static int demo_forced(void) { return access("/tmp/oled.demo", F_OK) == 0; }
/* /tmp/oled.demo may name one effect to loop (the ORPHAN/L3+ menu writes it); any change to the file
 * (new effect, removed) restarts the show so the new choice shows at once */
static long demo_stamp(void) {
    struct stat st;
    if (stat("/tmp/oled.demo", &st)) return -1;
    return (long)st.st_mtime * 1000003L + (long)st.st_size;
}
static long demo_stamp0;
static int demo_wanted(void); /* below: effect named in /tmp/oled.demo, or -1 */

static int present_kernel(void) { return oled_show(); }

/* fast path: a pusher thread (SCHED_FIFO, naps while the I2C FIFO drains) sends frame N while the
 * show draws frame N+1, so slow effects lose only max(draw, push) per frame instead of the sum */
static pthread_mutex_t push_mu = PTHREAD_MUTEX_INITIALIZER;
static pthread_cond_t push_cv = PTHREAD_COND_INITIALIZER;
static uint8_t push_buf[1025];
static int push_pending, push_busy, push_err, push_started;
static void *pusher(void *arg) {
    (void)arg;
    struct sched_param sp = {.sched_priority = 5};
    pthread_setschedparam(pthread_self(), SCHED_FIFO, &sp);
    fast_nap = 1;
    for (;;) {
        pthread_mutex_lock(&push_mu);
        while (!push_pending) pthread_cond_wait(&push_cv, &push_mu);
        push_pending = 0; push_busy = 1;
        pthread_mutex_unlock(&push_mu);
        static const uint8_t win[] = {0x00, 0x21, 0, 127, 0x22, 0, 7};
        int e = fast_write(ADDR, win, sizeof win) || fast_write(ADDR, push_buf, sizeof push_buf);
        pthread_mutex_lock(&push_mu);
        push_busy = 0;
        if (e) push_err = 1;
        pthread_cond_broadcast(&push_cv);
        pthread_mutex_unlock(&push_mu);
    }
    return 0;
}
static void push_drain(void) { /* wait until the pusher is idle */
    if (!push_started) return;
    pthread_mutex_lock(&push_mu);
    while (push_pending || push_busy) pthread_cond_wait(&push_cv, &push_mu);
    pthread_mutex_unlock(&push_mu);
}
static int present_fast(void) {
    if (!push_started) {
        pthread_t th;
        if (pthread_create(&th, 0, pusher, 0)) return 1;
        push_started = 1;
    }
    pthread_mutex_lock(&push_mu);
    while (push_pending || push_busy) pthread_cond_wait(&push_cv, &push_mu);
    int err = push_err;
    if (!err) {
        push_buf[0] = 0x40;
        memcpy(push_buf + 1, fb, 1024);
        push_pending = 1;
        pthread_cond_broadcast(&push_cv);
    }
    pthread_mutex_unlock(&push_mu);
    if (!err) return 0;
    /* the fast path failed: fall back to the kernel driver for the rest of the show */
    push_err = 0;
    show_present = present_kernel;
    if (oled_open()) return 1;
    return oled_show();
}
static double stop_next;
static int stop_live(void) { /* checked once a second: mining back on ends the show */
    double t = now();
    if (t < stop_next) return 0;
    stop_next = t + 1;
    if (demo_stamp() != demo_stamp0 || hb_busy()) return 1;
    return g_quit || (miner_running() && !demo_forced());
}
static int config_int(const char *path, int def) {
    FILE *f = fopen(path, "r");
    int v = def;
    if (f) { if (fscanf(f, "%d", &v) != 1) v = def; fclose(f); }
    return v;
}
static int demo_find(const char *name) {
    for (int i = 0; i < NDEMOS; i++)
        if (!strcasecmp(DEMOS[i].name, name)) return i;
    int n = atoi(name);
    return n > 0 && n < NDEMOS ? n : -1;
}
static int demo_wanted(void) {
    char b[64] = "";
    FILE *f = fopen("/tmp/oled.demo", "r");
    if (!f) return -1;
    if (!fgets(b, sizeof b, f)) b[0] = 0;
    fclose(f);
    b[strcspn(b, "\r\n")] = 0;
    return b[0] ? demo_find(b) : -1;
}
static void demo_mode(int only, int live) { /* only: -1 whole show; live: stop when mining resumes */
    int khz = config_int("/config/oled.khz", 1500);
    msleep(1500); /* let the kernel I2C driver go idle and switch its clock off */
    show_present = khz > 100 && !fast_open(khz) ? present_fast : present_kernel;
    show_stop = live ? stop_live : 0;
    show_sim = 0;
    show_fps = (float)config_int("/config/oled.fps", 0); /* 0: uncapped */
    if (show_present == present_fast) { /* panel refresh clock to maximum: less tearing at high frame rates */
        static const uint8_t osc[] = {0x00, 0xD5, 0xF0};
        fast_write(ADDR, osc, sizeof osc);
    }
    if (!show_log) show_log = fopen("/tmp/oled-demo.log", "w");
    if (show_log) { fprintf(show_log, "show start: %s at %d kHz\n", show_present == present_fast ? "fast I2C" : "kernel I2C", khz); fflush(show_log); }
    if (show_present == present_fast) bus_state("fast");
    run_show(only);
    push_drain(); /* the kernel driver may use the bus again */
    if (show_present == present_fast) fast_release();
    bus_state("kernel");
}

static FILE *render_out;
static int present_file(void) { return fwrite(fb, 1, 1024, render_out) != 1024; }
static int render_stop(void) { return 0; }

int main(int argc, char **argv) {
    if ((argc == 3 || argc == 4) && !strcmp(argv[1], "-pbm")) { /* layout check: two samples so rates exist */
        frame(); sleep(2); frame();
        int n = argc == 4 ? atoi(argv[3]) : 0;
        if (n == 99) miner(1, 1);
        else if (n >= 20) fireworks_frame(n - 20, 42);
        else miner(n, 0);
        FILE *o = fopen(argv[2], "w");
        if (!o) return 1;
        fprintf(o, "P1\n128 64\n");
        for (int y = 0; y < 64; y++, fputc('\n', o))
            for (int x = 0; x < 128; x++) fputc(fb[y >> 3][x] >> (y & 7) & 1 ? '1' : '0', o);
        fclose(o);
        return 0;
    }
    if (argc >= 2 && !strcmp(argv[1], "-render")) { /* frames to a file, simulated clock */
        if (argc < 3 || !(render_out = fopen(argv[2], "wb"))) return 1;
        show_fps = argc >= 4 ? (float)atof(argv[3]) : 30;
        show_sim = 1; show_once = 1;
        show_present = present_file; show_stop = render_stop;
        run_show(argc >= 5 ? demo_find(argv[4]) : -1);
        fclose(render_out);
        return 0;
    }
    if (argc >= 2 && !strcmp(argv[1], "-list")) { /* effect names, for the menu */
        for (int i = 1; i < NDEMOS; i++) if (DEMOS[i].name[0]) printf("%s\n", DEMOS[i].name);
        return 0;
    }
    if (argc >= 2 && !strcmp(argv[1], "-demo")) { /* foreground show for testing */
        if (oled_open()) { fprintf(stderr, "no display\n"); return 1; }
        int only = argc >= 3 ? demo_find(argv[2]) : -1;
        signal(SIGTERM, on_term);
        signal(SIGINT, on_term);
        demo_mode(only, 1); /* live: Ctrl+C / kill ends it cleanly (and mining resuming) */
        return 0;
    }
    if (nice(10) < 0) { /* not fatal */ }
    double idle_since = 0;
    bus_recover(); /* an older daemon may have left the controller set up for the fast path */
    bus_state("kernel");
    signal(SIGTERM, on_term); /* finish the frame, hand the bus back to the kernel, then exit */
    signal(SIGINT, on_term);
    for (;;) {
        if (oled_open()) { bus_recover(); sleep(10); continue; } /* no display (yet): try again later */
        int tick = 0, ok = 1;
        while (ok) {
            if (g_quit) return 0; /* a show in progress has already handed the bus back */
            if (tick % 8 == 0) { /* every 2 s: fresh numbers, whole screen */
                if (miner_running()) idle_since = 0;
                else if (!idle_since) idle_since = now();
                if (!hb_mode() && !hb_busy() && (demo_forced() || (idle_since && now() - idle_since > 15))) { /* mining stopped: the show */
                    demo_stamp0 = demo_stamp();
                    demo_mode(demo_wanted(), 1);
                    idle_since = 0;
                    pt = 0;
                    if (oled_open()) break; /* display gone: outer loop retries */
                }
                frame();
                if (g_party) { /* share! fireworks, then back to the status screen */
                    long n = g_party;
                    g_party = 0;
                    for (int st = 0; st < 26 && ok; st++) {
                        fireworks_frame(st, n);
                        ok = !oled_show();
                        msleep(st < 10 ? 90 : 120);
                    }
                    frame();
                }
                miner(tick / 2, !g_conn);
                if (ok) ok = !oled_show();
            } else if (tick % 2 == 0) { /* 4 fps miner, corner only (snoozing is slower) */
                if (g_conn || tick % 4 == 0) {
                    miner(tick / 2, !g_conn);
                    ok = !oled_corner();
                }
            }
            tick++;
            msleep(125);
        }
    }
}
