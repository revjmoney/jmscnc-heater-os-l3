/* i2cfast.h: user-space polling driver for the AM335x I2C2 controller (0x4819C000, Linux /dev/i2c-0 on
 * the L3+ board), used only by the demo mode to push SSD1306 frames 4 to 10x faster than the kernel's
 * 100 kHz setting. Nothing else is on that bus in CPU-miner mode (no kernel I2C clients are bound).
 * Handover: the kernel driver suspends its clock ~1 s after its last use; fast_open() waits for that,
 * turns the module clock on itself, masks the controller IRQs and programs its own speed. When the
 * kernel driver is used again it resets and reprograms the controller on resume, so going back is safe.
 * A SIGBUS (clock off under us) is caught and reported as a failure so the caller can fall back. */
#include <setjmp.h>
#include <signal.h>

#define I2C2_BASE 0x4819C000
#define CM_PER_BASE 0x44E00000
#define CM_PER_I2C2_CLKCTRL 0x44

#define R_SYSC 0x10
#define R_IRQSTATUS_RAW 0x24
#define R_IRQSTATUS 0x28
#define R_IRQENABLE_SET 0x2C
#define R_IRQENABLE_CLR 0x30
#define R_WE 0x34
#define R_OA 0xA8
#define R_SYSS 0x90
#define R_BUF 0x94
#define R_CNT 0x98
#define R_DATA 0x9C
#define R_CON 0xA4
#define R_SA 0xAC
#define R_PSC 0xB0
#define R_SCLL 0xB4
#define R_SCLH 0xB8
#define R_BUFSTAT 0xC0
#ifndef FAST_TH
#define FAST_TH 16 /* TX FIFO threshold (FIFO is 32 deep) */
#endif

#define ST_AL 1u
#define ST_NACK 2u
#define ST_ARDY 4u
#define ST_XRDY 16u
#define ST_BB 4096u
#define ST_XDR 16384u

static volatile uint32_t *fi2c, *fcm;
static sigjmp_buf fast_jb;
static volatile int fast_armed;
static int fast_nap; /* 1: sleep ~100 us while the FIFO drains (pusher thread) */
static void fast_sigbus(int s) { (void)s; if (fast_armed) siglongjmp(fast_jb, 1); _exit(3); }

static inline uint32_t RR(int o) { return fi2c[o / 4]; }
static inline void WR(int o, uint32_t v) { fi2c[o / 4] = v; }

static double fast_now(void) { struct timespec t; clock_gettime(CLOCK_MONOTONIC, &t); return t.tv_sec + t.tv_nsec / 1e9; }

/* khz: SCL target, 400 to 2000 (SCL period = (SCLL+7 + SCLH+5) ICLK ticks; the real rate is lower
 * because the controller waits for SCL to rise through the pull-ups). 0 on success. */
static void fast_snapshot(void);
static int fast_open(int khz) {
    if (!fi2c) {
        int m = open("/dev/mem", O_RDWR | O_SYNC);
        if (m < 0) return -1;
        void *a = mmap(0, 4096, PROT_READ | PROT_WRITE, MAP_SHARED, m, I2C2_BASE);
        void *b = mmap(0, 4096, PROT_READ | PROT_WRITE, MAP_SHARED, m, CM_PER_BASE);
        close(m);
        if (a == MAP_FAILED || b == MAP_FAILED) return -1;
        fi2c = a; fcm = b;
        signal(SIGBUS, fast_sigbus);
    }
    fast_armed = 1;
    if (sigsetjmp(fast_jb, 1)) { fast_armed = 0; return -1; }
    /* module clock on (MODULEMODE = 2), wait until functional (IDLEST = 0) */
    fcm[CM_PER_I2C2_CLKCTRL / 4] = (fcm[CM_PER_I2C2_CLKCTRL / 4] & ~3u) | 2;
    for (int i = 0; i < 100000 && (fcm[CM_PER_I2C2_CLKCTRL / 4] >> 16 & 3); i++) ;
    fast_snapshot();
    WR(R_CON, 0);
    WR(R_SYSC, 2); /* soft reset */
    WR(R_CON, 0x8000);
    for (int i = 0; i < 100000 && !(RR(R_SYSS) & 1); i++) ;
    WR(R_CON, 0);
    WR(R_SYSC, 0x0008); /* no idle (SIDLEMODE = 1), clock activity off is fine */
    int psc = khz > 1000 ? 1 : 3;                /* ICLK 24 MHz above 1 MHz, else 12 MHz */
    int total = 48000 / (psc + 1) / (khz > 0 ? khz : 400); /* SCL cycle in ICLK ticks */
    int lo = total * 55 / 100, hi = total - lo;
    if (lo < 7) lo = 7;
    if (hi < 5) hi = 5;
    WR(R_PSC, psc);
    WR(R_SCLL, lo - 7);
    WR(R_SCLH, hi - 5);
    WR(R_BUF, 0x4040 | (FAST_TH - 1)); /* clear both FIFOs, TX threshold FAST_TH */
    WR(R_BUF, FAST_TH - 1);
    WR(R_IRQENABLE_CLR, 0x7FFF); /* keep the kernel ISR quiet: we poll */
    WR(R_IRQSTATUS, 0x7FFF);
    WR(R_CON, 0x8000);
    fast_armed = 0;
    return 0;
}

/* The kernel's omap_i2c driver (and cgminer's PIC traffic through it) expects its own register setup,
 * which it does not fully redo after we reprogram the controller. So: snapshot the kernel's settings
 * once per boot (/tmp/i2c2.kernel, taken before our first reprogram) and put them back when done. */
enum { KS_SYSC, KS_PSC, KS_SCLL, KS_SCLH, KS_BUF, KS_IE, KS_WE, KS_OA, KS_CON, KS_N };
static const int ks_reg[KS_N] = {R_SYSC, R_PSC, R_SCLL, R_SCLH, R_BUF, R_IRQENABLE_SET, R_WE, R_OA, R_CON};
static uint32_t ks_val[KS_N];
static int ks_have;
static void fast_snapshot(void) { /* clock is on; called before we touch anything */
    if (ks_have) return;
    FILE *f = fopen("/tmp/i2c2.kernel", "r");
    if (f) {
        for (int i = 0; i < KS_N; i++) if (fscanf(f, "%x", &ks_val[i]) != 1) { fclose(f); goto take; }
        fclose(f); ks_have = 1; return;
    }
take:
    for (int i = 0; i < KS_N; i++) ks_val[i] = RR(ks_reg[i]);
    if (!(ks_val[KS_CON] & 0x8000) || !ks_val[KS_IE]) return; /* not a kernel setup (already ours?): don't save */
    if ((f = fopen("/tmp/i2c2.kernel", "w"))) {
        for (int i = 0; i < KS_N; i++) fprintf(f, "%x\n", ks_val[i]);
        fclose(f);
    }
    ks_have = 1;
}
/* hand the controller back to the kernel driver: reset, then its own settings */
static int fast_release(void) {
    if (!fi2c || !ks_have) return -1;
    fast_armed = 1;
    if (sigsetjmp(fast_jb, 1)) { fast_armed = 0; return -1; }
    fcm[CM_PER_I2C2_CLKCTRL / 4] = (fcm[CM_PER_I2C2_CLKCTRL / 4] & ~3u) | 2;
    for (int i = 0; i < 100000 && (fcm[CM_PER_I2C2_CLKCTRL / 4] >> 16 & 3); i++) ;
    WR(R_CON, 0);
    WR(R_SYSC, 2);
    WR(R_CON, 0x8000);
    for (int i = 0; i < 100000 && !(RR(R_SYSS) & 1); i++) ;
    WR(R_CON, 0);
    for (int i = 0; i < KS_N; i++) if (ks_reg[i] != R_CON && ks_reg[i] != R_BUF) WR(ks_reg[i], ks_val[i]);
    WR(R_BUF, ks_val[KS_BUF] | 0x4040);
    WR(R_BUF, ks_val[KS_BUF]);
    WR(R_IRQSTATUS, 0x7FFF);
    WR(R_CON, ks_val[KS_CON]);
    fast_armed = 0;
    return 0;
}

/* one complete write transaction to addr; 0 on success */
static int fast_write(int addr, const uint8_t *d, int n) {
    if (!fi2c) return -1;
    fast_armed = 1;
    if (sigsetjmp(fast_jb, 1)) { fast_armed = 0; return -1; }
    double t0 = fast_now();
    while (RR(R_IRQSTATUS_RAW) & ST_BB) {
        if (fast_now() - t0 > 0.05) { fast_armed = 0; return -1; }
        if (fast_nap) { struct timespec ns = {0, 100000}; nanosleep(&ns, 0); }
    }
    WR(R_IRQSTATUS, 0x7FFF);
    WR(R_SA, addr);
    WR(R_CNT, n);
    WR(R_CON, 0x8603); /* EN | MST | TRX | STP | STT */
    int i = 0, rc = -1;
    for (;;) {
        uint32_t s = RR(R_IRQSTATUS_RAW);
        if (s & (ST_NACK | ST_AL)) {
            WR(R_CON, RR(R_CON) | 2); /* stop */
            WR(R_IRQSTATUS, ST_NACK | ST_AL);
            break;
        }
        if (s & ST_XRDY) { /* room for a threshold's worth of bytes */
            for (int k = 0; k < FAST_TH && i < n; k++) WR(R_DATA, d[i++]);
            WR(R_IRQSTATUS, ST_XRDY);
            continue;
        }
        if (s & ST_XDR) { /* draining: the controller says how many it still wants */
            int want = RR(R_BUFSTAT) & 0x3F;
            for (int k = 0; k < want && i < n; k++) WR(R_DATA, d[i++]);
            WR(R_IRQSTATUS, ST_XDR);
            continue;
        }
        if (s & ST_ARDY) { WR(R_IRQSTATUS, ST_ARDY); rc = i == n ? 0 : -1; break; }
        if (fast_now() - t0 > 0.25) break;
        if (fast_nap) { struct timespec ns = {0, 100000}; nanosleep(&ns, 0); } /* 16 bytes still queued: ~240 us */
    }
    fast_armed = 0;
    return rc;
}
