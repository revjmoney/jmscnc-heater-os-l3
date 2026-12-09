/*
 * lofi: zero-CPU 1-bit audio on the L3+ control board beeper (GPIO0_20).
 * Copyright 2026 JMSCNC / Rev. J. Money.
 *
 * The beeper pad cannot be remuxed from user space, so the pin stays a GPIO. DMTimer7 overflows at the
 * sample rate; its event (EDMA event 51) makes the EDMA write one sample: two words into GPIO0
 * CLEARDATAOUT/SETDATAOUT (one of them 1<<20, the other 0). That transfer chains to a second channel
 * that clears the timer's overflow flag so the next event can fire. The samples sit in a ring in the
 * on-chip SRAM (OCMC); the CPU only refills the ring a few times a second.
 *
 *   lofi -probe              which EDMA event timer 7 raises
 *   lofi -tone HZ SECS       square wave test
 *   lofi -play FILE RATE     packed 1-bit stream, MSB first (from a PC-side encoder)
 */
#include <fcntl.h>
#include <signal.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <time.h>
#include <sched.h>
#include <unistd.h>

#define CM_PER 0x44E00000u
#define TIMER7 0x4804A000u
#define GPIO0 0x44E07000u
#define EDMA 0x49000000u
#define OCMC 0x40300000u

#define EV 51        /* TINT7 */
#define CHCLR 60     /* chained channel: clears the timer flag */
#define LINKSET 250  /* reload copy of the main PaRAM */
#define BEEP (1u << 20)

#define RING_BYTES 0xFF00u                 /* nearly all of the 64 KB OCMC */
#define RING_N (RING_BYTES / 8)             /* samples (2 words each) */
#define CLRWORD_OFF 0xFF80u                 /* the constant 2 for the timer IRQSTATUS */

static volatile uint32_t *cm, *tm, *gp, *ed, *oc;
static volatile int stop_flag;

#define R(b, off) (b)[(off) / 4]
#define PARAM(n) (ed + (0x4000 + (n) * 0x20) / 4)

static void *map(int fd, uint32_t base, uint32_t len)
{
    void *p = mmap(0, len, PROT_READ | PROT_WRITE, MAP_SHARED, fd, base);
    if (p == MAP_FAILED) { perror("mmap"); exit(2); }
    return p;
}

static void msleep(int ms)
{
    struct timespec t = {ms / 1000, (ms % 1000) * 1000000L};
    nanosleep(&t, 0);
}

static void on_sig(int s) { (void)s; stop_flag = 1; }

static void timer_on(uint32_t rate)
{
    R(cm, 0x504) = 1;               /* CLKSEL_TIMER7_CLK = CLK_M_OSC (24 MHz) */
    R(cm, 0x7C) = 2;                /* CM_PER_TIMER7_CLKCTRL enable */
    for (int i = 0; i < 1000 && (R(cm, 0x7C) >> 16 & 3); i++) usleep(100);
    R(tm, 0x10) = 1;                /* TIOCP_CFG soft reset: drops any un-acked event line */
    for (int i = 0; i < 1000 && (R(tm, 0x10) & 1); i++) usleep(10);
    R(tm, 0x38) = 0;                /* TCLR stop */
    uint32_t ld = 0xFFFFFFFFu - (24000000u / rate) + 1;
    R(tm, 0x40) = ld;               /* TLDR */
    R(tm, 0x3C) = ld;               /* TCRR */
    R(tm, 0x28) = 7;                /* IRQSTATUS clear */
    R(tm, 0x2C) = 2;                /* IRQENABLE_SET overflow */
    R(tm, 0x20) = 0;                /* IRQ_EOI: re-arm the event line */
}

static void timer_start(void) { R(tm, 0x38) = 3; } /* AR | ST */

static void all_off(void)
{
    if (ed) {
        R(ed, 0x102C) = 1u << (EV - 32);  /* EECRH: no more events */
        R(ed, 0x100C) = 1u << (EV - 32);  /* ECRH */
        R(ed, 0x030C) = 1u << (EV - 32);  /* EMCRH */
    }
    if (tm && cm && (R(cm, 0x7C) & 3) == 2) {
        R(tm, 0x38) = 0;
        R(tm, 0x30) = 7;                  /* IRQENABLE_CLR */
        R(tm, 0x28) = 7;
    }
    if (gp) R(gp, 0x190) = BEEP;          /* pin low */
    if (cm) R(cm, 0x7C) = 0;              /* gate the timer clock */
}

static void setup_dma(uint32_t nsamp)
{
    uint32_t ring = OCMC, clrw = OCMC + CLRWORD_OFF;
    R(oc, CLRWORD_OFF) = 2;          /* to IRQSTATUS: clear overflow */
    R(oc, CLRWORD_OFF + 4) = 0;      /* to IRQ_EOI: re-arm the event line */
    volatile uint32_t *p = PARAM(EV), *l = PARAM(LINKSET), *c = PARAM(CHCLR);
    uint32_t opt = (1u << 2) /* AB-sync */ | (CHCLR << 12) /* TCC */ | (1u << 22) /* TCCHEN */ | (1u << 23) /* ITCCHEN */;
    uint32_t set[8] = {
        opt, ring, (2u << 16) | 4u, GPIO0 + 0x190,
        (4u << 16) | 4u,                                   /* DSTBIDX 4, SRCBIDX 4 */
        (2u << 16) | (0x4000u + LINKSET * 0x20),           /* BCNTRLD, LINK */
        (0u << 16) | 8u,                                   /* DSTCIDX 0, SRCCIDX 8 */
        nsamp,
    };
    for (int i = 0; i < 8; i++) { l[i] = set[i]; p[i] = set[i]; }
    uint32_t cs[8] = {
        (1u << 3) | (1u << 2) /* STATIC, AB-sync */, clrw, (2u << 16) | 4u, TIMER7 + 0x28,
        (0xFFF8u << 16) | 4u /* DSTBIDX -8: 0x28 then 0x20, SRCBIDX 4 */, 0xFFFFu, 0, 1,
    };
    for (int i = 0; i < 8; i++) c[i] = cs[i];
    R(ed, 0x0100 + EV * 4) = EV * 0x20;       /* DCHMAP (if present) */
    R(ed, 0x0100 + CHCLR * 4) = CHCLR * 0x20;
    R(ed, 0x100C) = (1u << (EV - 32)) | (1u << (CHCLR - 32));  /* ECRH */
    R(ed, 0x030C) = (1u << (EV - 32)) | (1u << (CHCLR - 32));  /* EMCRH */
    R(ed, 0x1044) = (1u << (EV - 32)) | (1u << (CHCLR - 32));  /* SECRH */
    R(ed, 0x1074) = (1u << (EV - 32)) | (1u << (CHCLR - 32));  /* ICRH: no stale completions */
    R(ed, 0x1034) = 1u << (EV - 32);          /* EESRH: enable event 51 */
}

/* ring position the DMA is reading now */
static uint32_t dma_pos(void)
{
    uint32_t src = PARAM(EV)[1];
    if (src < OCMC || src >= OCMC + RING_BYTES) return 0;
    return (src - OCMC) / 8;
}

static void put(uint32_t i, int bit)
{
    R(oc, i * 8) = bit ? 0 : BEEP;       /* CLEAR word */
    R(oc, i * 8 + 4) = bit ? BEEP : 0;   /* SET word */
}

int main(int argc, char **argv)
{
    if (argc < 2) { fprintf(stderr, "usage: lofi -probe | -tone HZ SECS | -play FILE RATE\n"); return 2; }
    int fd = open("/dev/mem", O_RDWR | O_SYNC);
    if (fd < 0) { perror("/dev/mem"); return 2; }
    cm = map(fd, CM_PER, 0x1000); tm = map(fd, TIMER7, 0x1000); gp = map(fd, GPIO0, 0x1000);
    ed = map(fd, EDMA, 0x8000); oc = map(fd, OCMC, 0x10000);
    signal(SIGINT, on_sig); signal(SIGTERM, on_sig); signal(SIGHUP, on_sig);

    if (!strcmp(argv[1], "-probe")) {
        timer_on(1000);
        R(ed, 0x1008) = ~0u; R(ed, 0x100C) = ~0u;         /* ECR, ECRH (events stay disabled) */
        uint32_t er0 = R(ed, 0x1000), erh0 = R(ed, 0x1004);
        timer_start();
        msleep(20);
        uint32_t er1 = R(ed, 0x1000), erh1 = R(ed, 0x1004);
        R(ed, 0x1008) = er1; R(ed, 0x100C) = erh1;
        msleep(20);
        uint32_t er2 = R(ed, 0x1000), erh2 = R(ed, 0x1004), st = R(tm, 0x28);
        R(tm, 0x28) = 7;
        msleep(20);
        uint32_t er3 = R(ed, 0x1000), erh3 = R(ed, 0x1004);
        printf("ER/ERH before %08x %08x | running %08x %08x | after clear, flag still set %08x %08x (timer status %x) | after flag clear %08x %08x\n",
               er0, erh0, er1, erh1, er2, erh2, st, er3, erh3);
        printf("EER %08x EERH %08x\n", R(ed, 0x1020), R(ed, 0x1024));
        all_off();
        return 0;
    }

    uint32_t rate;
    FILE *f = 0;
    double hz = 0, secs = 0;
    if (!strcmp(argv[1], "-tone") && argc >= 4) { hz = atof(argv[2]); secs = atof(argv[3]); rate = 32000; }
    else if (!strcmp(argv[1], "-play") && argc >= 4) {
        f = fopen(argv[2], "rb");
        if (!f) { perror(argv[2]); return 2; }
        rate = (uint32_t)atoi(argv[3]);
    } else { fprintf(stderr, "bad args\n"); return 2; }
    if (rate < 1000 || rate > 400000) { fprintf(stderr, "rate 1000..400000\n"); return 2; }

    uint64_t gen = 0, total = f ? ~0ull : (uint64_t)(secs * rate);
    double ph = 0;
    int cur = 0, nbits = 0, eof = 0;
    /* fill the whole ring first */
    for (uint32_t i = 0; i < RING_N; i++) put(i, 0);
    uint32_t w = 0;   /* next ring slot to write */
    #define NEXTBIT() ( f ? ( (nbits ? 0 : ((cur = fgetc(f)) == EOF ? (eof = 1, cur = 0, 0) : 0)), \
                             nbits = (nbits + 7) & 7, (cur >> nbits) & 1 ) \
                          : ( ph += hz / rate, ph -= (ph >= 1.0), ph < 0.5 ) )
    for (uint32_t i = 0; i < RING_N; i++, gen++) put(w++ % RING_N, gen < total && !eof ? NEXTBIT() : 0);
    w %= RING_N;
    struct sched_param sp = {.sched_priority = 40};
    if (sched_setscheduler(0, SCHED_FIFO, &sp)) perror("sched");   /* refills must not wait behind the demo */
    if (f) setvbuf(f, 0, _IOFBF, 1 << 16);
    timer_on(rate);
    setup_dma(RING_N);
    timer_start();
    if (getenv("LOFI_DBG")) {
        for (int k = 0; k < 4; k++) {
            msleep(30);
            volatile uint32_t *p = PARAM(EV), *c = PARAM(CHCLR);
            fprintf(stderr, "src %08x abcnt %08x ccnt %08x | clr opt %08x src %08x | ER %08x/%08x EER %08x/%08x EMR %08x/%08x CER %08x/%08x CCERR %08x | TCRR %08x TCLR %08x IRQST %x | DOUT %08x\n",
                    p[1], p[2], p[7], c[0], c[1], R(ed, 0x1000), R(ed, 0x1004), R(ed, 0x1020), R(ed, 0x1024),
                    R(ed, 0x0300), R(ed, 0x0304), R(ed, 0x1018), R(ed, 0x101C), R(ed, 0x0318),
                    R(tm, 0x3C), R(tm, 0x38), R(tm, 0x28), R(gp, 0x13C));
        }
    }
    uint32_t endpad = 0;
    struct timespec t0, tn;
    clock_gettime(CLOCK_MONOTONIC, &t0);
    double limit = f ? 1e9 : secs + 2;
    while (!stop_flag) {
        clock_gettime(CLOCK_MONOTONIC, &tn);
        if (tn.tv_sec - t0.tv_sec + (tn.tv_nsec - t0.tv_nsec) / 1e9 > limit) { fprintf(stderr, "lofi: time limit, DMA not advancing?\n"); break; }
        msleep(6);
        uint32_t r = dma_pos();
        uint32_t ahead = (w + RING_N - r) % RING_N;  /* free slots behind the reader */
        uint32_t room = RING_N - ahead;
        if (room < 64) continue;
        for (uint32_t k = 0; k < room - 32; k++, gen++) {
            int bit = 0;
            if (gen < total && !eof) bit = NEXTBIT(); else endpad++;
            put(w, bit);
            w = (w + 1) % RING_N;
        }
        if (endpad > RING_N + rate / 10) break;
    }
    all_off();
    fprintf(stderr, "lofi: played %.1f s at %u Hz\n", (double)gen / rate, rate);
    return 0;
}
