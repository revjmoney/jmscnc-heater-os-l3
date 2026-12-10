/* ledd: the L3+ control board's blue LED (GPIO1_21..23 = gpio53..55, BeagleBone USR0-2 pins) breathes
 * slowly while the CPU miner is connected and reporting, and stays dark otherwise.
 * Software PWM at 100 Hz with a gamma curve. Plain C (no runtime threads), sleeps between edges.
 * Build: arm-linux-gnueabihf-gcc -static -O2 -o ledd ledd.c -lm
 * Started from /config/boot.sh: /config/ledd & */
#include <fcntl.h>
#include <math.h>
#include <sched.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <sys/mman.h>
#include <time.h>
#include <unistd.h>

#define GPIO1 0x4804C000
#define OE 0x134
#define CLEAR 0x190
#define SET 0x194
#define BLUE ((1u << 21) | (1u << 22) | (1u << 23))
#define PERIOD_NS 10000000L /* 100 Hz */
#define BREATH_S 4.0

static volatile uint32_t *g;

static void nap(long ns) {
    struct timespec t = {ns / 1000000000L, ns % 1000000000L};
    while (nanosleep(&t, &t) != 0) {
    }
}

static double now(void) {
    struct timespec t;
    clock_gettime(CLOCK_MONOTONIC, &t);
    return t.tv_sec + t.tv_nsec / 1e9;
}

/* Mining = status file says connected and was written in the last minute. */
static int mining(void) {
    char b[4096];
    FILE *f = fopen("/tmp/l3lab/l3cpu.json", "r");
    if (!f) return 0;
    size_t n = fread(b, 1, sizeof b - 1, f);
    fclose(f);
    b[n] = 0;
    if (!strstr(b, "\"connected\":true")) return 0;
    char *p = strstr(b, "\"time\":");
    if (!p) return 0;
    long t = 0;
    sscanf(p + 7, "%ld", &t);
    return time(NULL) - t < 60;
}

int main(void) {
    struct sched_param sp = {.sched_priority = 10};
    sched_setscheduler(0, SCHED_FIFO, &sp); /* wakes on time next to the miner; sleeps nearly always */
    int fd = open("/dev/mem", O_RDWR | O_SYNC);
    if (fd < 0) return 1;
    g = mmap(0, 4096, PROT_READ | PROT_WRITE, MAP_SHARED, fd, GPIO1);
    if (g == MAP_FAILED) return 1;
    g[OE / 4] &= ~BLUE;
    g[CLEAR / 4] = BLUE;
    double t0 = now(), checked = -10;
    int active = 0;
    for (;;) {
        double t = now();
        if (t - checked > 5) {
            active = mining();
            checked = t;
        }
        if (!active) {
            g[CLEAR / 4] = BLUE;
            nap(1000000000L);
            continue;
        }
        double phase = fmod(t - t0, BREATH_S) / BREATH_S;
        double level = (1 - cos(2 * M_PI * phase)) / 2;
        long on = (long)(pow(level, 2.2) * PERIOD_NS);
        if (on > 300000) {
            g[SET / 4] = BLUE;
            nap(on);
        } else {
            on = 0;
        }
        g[CLEAR / 4] = BLUE;
        nap(PERIOD_NS - on);
    }
}
