/* hbcheck: quick health check of one Antminer L3+ hashboard (72 x BM1485) on the L3+ control board.
 * Part of JMSCNC Heater OS. Copyright (C) 2026 Rev. J. Money / JMSCNC.COM. GPL-3.0-or-later.
 *
 *   hbcheck J          J = connector 1..4 (J1..J4)
 *
 * Order follows stock L3+ cgminer (F:\s9-research\lab-work\l3-re\BM1485-L3plus-protocol.md, section 2.3) and the
 * H4SHR-CH3KR L3Board bring-up, minus the mining part: plug detect, PIC reset -> app (07, 06), PIC version and
 * board id, DC-DC on (15 01, no voltage command: stock never sends one), 5 s, chip reset twice, count chips,
 * address them (0, 3, 6 ...) and list the ones that do not answer, board temperatures through the two sensor
 * host chips, then DC-DC off (15 00). No frequency change and no work: the chips stay at their power-on clock,
 * so the board barely warms up. Fans run at 100 % during the check.
 * Safety: refuses while cgminer runs or when no board is detected on that connector; the DC-DC goes off on any
 * error, Ctrl+C or kill, after 40 s at most, and at 86 C (stock's cut).
 * The OLED shares the I2C bus: /tmp/hbcheck.busy asks the OLED daemon to stay on the kernel driver (and to show
 * this check's progress); we wait for /tmp/oled.bus to say "kernel" first.
 * Exit: 0 pass, 1 problems found, 2 could not run. */
#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <linux/i2c-dev.h>
#include <linux/i2c.h>
#include <poll.h>
#include <signal.h>
#include <stdarg.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/ioctl.h>
#include <termios.h>
#include <time.h>
#include <unistd.h>

#define CHIPS 72
#define INTERVAL 3
#define REG_ADDR 0x00
#define REG_MISC 0x18
#define REG_I2C 0x1C
#define REG_TEMP 0x44
#define OVER_TEMP 86
#define MAX_ON_S 40.0

static const int PLUG[4] = {51, 48, 47, 44}, RST[4] = {5, 4, 27, 22}, TTY[4] = {1, 2, 4, 5};
static const uint8_t HOSTS[2] = {0x0C, 0xC9};

static volatile sig_atomic_t g_stop;
static int g_i2c = -1, g_uart = -1, g_j, g_dcdc;
static double g_on_t, g_last_hb;
static char g_fan_save[32];
static char g_busy_lines[6][24];

static void on_sig(int s) { (void)s; g_stop = 1; }
static double now(void) { struct timespec t; clock_gettime(CLOCK_MONOTONIC, &t); return t.tv_sec + t.tv_nsec / 1e9; }
static void sleep_s(double s) { if (s > 0) { struct timespec t = {(time_t)s, (long)((s - (time_t)s) * 1e9)}; nanosleep(&t, 0); } }

/* progress: full line on stdout, a short one (upper case, 21 chars) on the OLED */
static void oled_line(const char *s) {
    memmove(g_busy_lines[0], g_busy_lines[1], sizeof g_busy_lines - sizeof g_busy_lines[0]);
    snprintf(g_busy_lines[5], sizeof g_busy_lines[5], "%s", s);
    for (char *p = g_busy_lines[5]; *p; p++) if (*p >= 'a' && *p <= 'z') *p -= 32;
    FILE *f = fopen("/tmp/hbcheck.busy.new", "w");
    if (!f) return;
    fprintf(f, "J%d\n", g_j + 1);
    for (int i = 0; i < 6; i++) fprintf(f, "%s\n", g_busy_lines[i]);
    fclose(f);
    rename("/tmp/hbcheck.busy.new", "/tmp/hbcheck.busy");
}
static void say(const char *oled, const char *fmt, ...) {
    va_list a;
    va_start(a, fmt);
    vprintf(fmt, a);
    va_end(a);
    printf("\n");
    fflush(stdout);
    if (oled) oled_line(oled);
}

/* ---------- GPIO ---------- */
static int gpio_get(int g) {
    char p[64], v = '0';
    snprintf(p, sizeof p, "/sys/class/gpio/gpio%d/value", g);
    int fd = open(p, O_RDONLY);
    if (fd < 0) return -1;
    if (read(fd, &v, 1) != 1) v = '?';
    close(fd);
    return v == '1' ? 1 : v == '0' ? 0 : -1;
}
static void gpio_set(int g, int on) {
    char p[64];
    snprintf(p, sizeof p, "/sys/class/gpio/gpio%d/value", g);
    int fd = open(p, O_WRONLY);
    if (fd < 0) return;
    if (write(fd, on ? "1" : "0", 1) != 1) { /* nothing more to do */ }
    close(fd);
}

/* ---------- fans ---------- */
static void fans(int pct) {
    FILE *f = fopen("/sys/class/pwm/pwm1/duty_ns", "w");
    if (f) { fprintf(f, "%d\n", pct * 1000); fclose(f); }
}
static void fans_save(void) {
    FILE *f = fopen("/sys/class/pwm/pwm1/duty_ns", "r");
    if (f) { if (!fgets(g_fan_save, sizeof g_fan_save, f)) g_fan_save[0] = 0; fclose(f); }
}
static void fans_restore(void) {
    if (!g_fan_save[0]) return;
    FILE *f = fopen("/sys/class/pwm/pwm1/duty_ns", "w");
    if (f) { fputs(g_fan_save, f); fclose(f); }
}

/* ---------- PIC on /dev/i2c-0 (kernel driver, shared with the OLED) ---------- */
static int pic_addr(void) { return 0x50 + g_j; }
static int pic_send(const uint8_t *c, int n) { /* 55 AA c..., one byte per transfer, 2 ms gaps (as hashrd) */
    uint8_t b[16] = {0x55, 0xAA};
    memcpy(b + 2, c, n);
    if (ioctl(g_i2c, I2C_SLAVE, pic_addr()) < 0) return -1;
    for (int i = 0; i < n + 2; i++) {
        int ok = write(g_i2c, &b[i], 1) == 1;
        sleep_s(0.002);
        if (!ok) return -1;
    }
    return 0;
}
static int pic_read(uint8_t *d, int n) {
    if (ioctl(g_i2c, I2C_SLAVE, pic_addr()) < 0) return -1;
    for (int i = 0; i < n; i++) {
        int ok = read(g_i2c, &d[i], 1) == 1;
        sleep_s(0.002);
        if (!ok) return -1;
    }
    return 0;
}
static int pic_present(void) { uint8_t b; return pic_read(&b, 1) == 0; }
static int pic_wait(double s) {
    double end = now() + s;
    while (now() < end && !g_stop) { if (pic_present()) return 1; sleep_s(0.05); }
    return 0;
}
static int pic_version(void) {
    static const uint8_t c[] = {0x17};
    uint8_t v;
    if (pic_send(c, 1) || pic_read(&v, 1)) return -1;
    return v;
}
static void dcdc(int on) {
    uint8_t c[2] = {0x15, (uint8_t)(on ? 1 : 0)};
    int r = pic_send(c, 2);
    if (!on) { if (r) pic_send(c, 2); g_dcdc = 0; } /* off: one retry */
    else if (!r) { g_dcdc = 1; g_on_t = now(); g_last_hb = now(); }
}
static void heartbeat(void) {
    static const uint8_t c[] = {0x16};
    if (g_dcdc && now() - g_last_hb > 5) { pic_send(c, 1); g_last_hb = now(); }
}
/* the wait used everywhere while the board is powered: heartbeat, time limit, Ctrl+C */
static int wait_s(double s) {
    double end = now() + s;
    while (now() < end) {
        if (g_stop) return 0;
        if (g_dcdc && now() - g_on_t > MAX_ON_S) { say(0, "  time limit reached"); return 0; }
        heartbeat();
        sleep_s(0.02);
    }
    return 1;
}

/* ---------- BM1485 frames ---------- */
static uint8_t crc5(const uint8_t *d, int n) {
    uint8_t crc = 0x1F;
    for (int k = 0; k < n; k++)
        for (int i = 7; i >= 0; i--) {
            int top = (crc >> 4) & 1;
            crc = (crc << 1) & 0x1F;
            if (((d[k] >> i) & 1) ^ top) crc ^= 0x05;
        }
    return crc;
}
static void tx(const uint8_t *f, int n) {
    uint8_t b[16];
    memcpy(b, f, n);
    b[n] = crc5(f, n);
    if (write(g_uart, b, n + 1) != n + 1) { /* counted as missing replies */ }
    tcdrain(g_uart);
}
static void cmd_read(int chip, uint8_t reg) { uint8_t f[4] = {(uint8_t)(chip < 0 ? 0x52 : 0x42), 0x04, (uint8_t)(chip < 0 ? 0 : chip), reg}; tx(f, 4); }
static void cmd_write(int chip, uint8_t reg, uint32_t v) { /* immediates go out LSB first */
    uint8_t f[8] = {(uint8_t)(chip < 0 ? 0x51 : 0x41), 0x08, (uint8_t)(chip < 0 ? 0 : chip), reg,
                    (uint8_t)v, (uint8_t)(v >> 8), (uint8_t)(v >> 16), (uint8_t)(v >> 24)};
    tx(f, 8);
}
static void cmd_inactive(void) { uint8_t f[4] = {0x53, 0x04, 0x00, 0x00}; tx(f, 4); }
static void cmd_address(uint8_t a) { uint8_t f[4] = {0x40, 0x04, a, 0x00}; tx(f, 4); }

typedef struct { uint32_t val; uint8_t chip, reg; } Reply;
/* collect register replies (7 bytes each, b6 bit 7 clear) for s seconds */
static int collect(Reply *out, int max, double s) {
    static uint8_t buf[4096];
    int have = 0, n = 0;
    double end = now() + s;
    while (now() < end && !g_stop) {
        struct pollfd p = {g_uart, POLLIN, 0};
        heartbeat();
        if (poll(&p, 1, 20) <= 0) continue;
        int r = read(g_uart, buf + have, sizeof buf - have);
        if (r > 0) have += r;
        while (have >= 7) {
            if (!(buf[6] & 0x80) && n < max) {
                out[n].val = (uint32_t)buf[0] << 24 | buf[1] << 16 | buf[2] << 8 | buf[3];
                out[n].chip = buf[4];
                out[n].reg = buf[5];
                n++;
            }
            memmove(buf, buf + 7, have - 7);
            have -= 7;
        }
        if (have == (int)sizeof buf) have = 0;
    }
    return n;
}
static int uart_open(int tty) {
    char p[32];
    snprintf(p, sizeof p, "/dev/ttyO%d", tty);
    int fd = open(p, O_RDWR | O_NOCTTY | O_NONBLOCK);
    if (fd < 0) return -1;
    struct termios t;
    if (tcgetattr(fd, &t)) { close(fd); return -1; }
    cfmakeraw(&t);
    t.c_cflag |= CS8 | CREAD | CLOCAL;
    t.c_cflag &= ~(PARENB | CSTOPB | CRTSCTS);
    t.c_cc[VMIN] = 0;
    t.c_cc[VTIME] = 0;
    cfsetispeed(&t, B115200);
    cfsetospeed(&t, B115200);
    if (tcsetattr(fd, TCSANOW, &t)) { close(fd); return -1; }
    tcflush(fd, TCIOFLUSH);
    return fd;
}

/* ---------- the OLED daemon hand-off ---------- */
static int proc_running(const char *name) {
    DIR *d = opendir("/proc");
    struct dirent *e;
    int found = 0;
    if (!d) return 0;
    while (!found && (e = readdir(d))) {
        if (e->d_name[0] < '1' || e->d_name[0] > '9') continue;
        char p[64], c[32] = "";
        snprintf(p, sizeof p, "/proc/%.20s/comm", e->d_name);
        FILE *f = fopen(p, "r");
        if (!f) continue;
        if (fgets(c, sizeof c, f)) { c[strcspn(c, "\n")] = 0; found = !strcmp(c, name); }
        fclose(f);
    }
    closedir(d);
    return found;
}
static int oled_on_kernel(void) {
    char b[16] = "";
    FILE *f = fopen("/tmp/oled.bus", "r");
    if (!f) return 1;
    if (!fgets(b, sizeof b, f)) b[0] = 0;
    fclose(f);
    return strncmp(b, "fast", 4) != 0;
}

static void cleanup(void) {
    if (g_dcdc) { dcdc(0); say("POWER OFF", "  DC-DC off (15 00)"); }
    if (g_uart >= 0) { close(g_uart); g_uart = -1; }
    gpio_set(RST[g_j], 1);
    fans_restore();
}

int main(int argc, char **argv) {
    if (argc < 2 || atoi(argv[1]) < 1 || atoi(argv[1]) > 4) {
        fprintf(stderr, "usage: hbcheck J   (J = connector 1..4)\n");
        return 2;
    }
    g_j = atoi(argv[1]) - 1;
    signal(SIGINT, on_sig);
    signal(SIGTERM, on_sig);
    signal(SIGHUP, on_sig);
    setvbuf(stdout, 0, _IOLBF, 0);

    say(0, "Hashboard check on J%d (PIC 0x%02X, /dev/ttyO%d, plug gpio%d, reset gpio%d)", g_j + 1, pic_addr(), TTY[g_j], PLUG[g_j], RST[g_j]);
    if (proc_running("cgminer")) { say(0, "FAIL: cgminer is running. Switch to CPU mining (menu) or stop it first."); return 2; }
    int plug = gpio_get(PLUG[g_j]);
    if (plug != 1) { say(0, "FAIL: no hashboard detected on J%d (plug-detect gpio%d = %d).", g_j + 1, PLUG[g_j], plug); return 2; }
    say(0, "  board detected on J%d", g_j + 1);

    /* the OLED daemon: off the fast path, onto the kernel driver, showing our progress */
    oled_line("HASHBOARD CHECK");
    double t0 = now();
    while (!oled_on_kernel() && now() - t0 < 8) sleep_s(0.2);
    if (!oled_on_kernel()) say(0, "  note: the OLED did not hand the bus back in 8 s; continuing");

    int rc = 2;
    g_i2c = open("/dev/i2c-0", O_RDWR);
    if (g_i2c < 0) { say(0, "FAIL: cannot open /dev/i2c-0"); goto out; }
    fans_save();
    fans(100);

    /* PIC: stock order 07, 1.1 s, 06, 1.1 s; then the version must be the application's (0x03) */
    gpio_set(RST[g_j], 0); /* chips held in reset while the power comes up */
    if (!pic_wait(3)) { say("PIC: NO ANSWER", "FAIL: the PIC at 0x%02X does not answer (no 12 V on the board? cable?)", pic_addr()); goto out; }
    { static const uint8_t r[] = {0x07}, a[] = {0x06};
      pic_send(r, 1); sleep_s(1.1); pic_wait(3);
      pic_send(a, 1); sleep_s(1.1); pic_wait(3); }
    int v = pic_version();
    if (v == 0xCC) { static const uint8_t a[] = {0x06}; pic_send(a, 1); sleep_s(1.1); v = pic_version(); }
    say(v == 0x03 ? "PIC OK V03" : "PIC: BAD VERSION", "  PIC version 0x%02X (%s)", v & 0xFF,
        v == 0x03 ? "application, OK" : v == 0xCC ? "stuck in its bootloader" : v < 0 ? "no reply" : "unknown");
    if (v != 0x03) { say(0, "FAIL: the PIC is not running its application; the board cannot be powered."); goto out; }
    { static const uint8_t c[] = {0x13};
      uint8_t id[12];
      if (!pic_send(c, 1) && !pic_read(id, 12)) {
          char h[40] = "";
          for (int i = 0; i < 12; i++) snprintf(h + 2 * i, 3, "%02X", id[i]);
          say(0, "  board id %s", h);
      } }

    g_uart = uart_open(TTY[g_j]);
    if (g_uart < 0) { say(0, "FAIL: cannot open /dev/ttyO%d", TTY[g_j]); goto out; }

    /* power */
    dcdc(1);
    if (!g_dcdc) { say("DC-DC: NO ANSWER", "FAIL: the PIC did not take the DC-DC on command"); goto out; }
    say("POWER ON, WAIT 5 S", "  DC-DC on (15 01), waiting 5 s as stock does");
    if (!wait_s(5)) goto out;
    for (int k = 0; k < 2; k++) { /* stock: reset low 500 ms, high, twice */
        gpio_set(RST[g_j], 0); if (!wait_s(0.5)) goto out;
        gpio_set(RST[g_j], 1); if (!wait_s(0.5)) goto out;
    }
    tcflush(g_uart, TCIOFLUSH);

    /* 1. count */
    static Reply R[512];
    cmd_read(-1, REG_ADDR);
    int n = collect(R, 512, 2.0), cnt = 0;
    uint32_t idv = 0; int idn = 0;
    for (int i = 0; i < n; i++) if (R[i].reg == REG_ADDR) {
        cnt++;
        if (!idn || R[i].val == idv) { idv = R[i].val; idn++; }
    }
    { char o[24]; snprintf(o, sizeof o, "CHIPS %d/%d", cnt, CHIPS); say(o, "  chips answering the count: %d of %d", cnt, CHIPS); }
    if (cnt) say(0, "  chip id word 0x%08X (%d of %d replies)", idv, idn, cnt);
    if (g_stop) goto out;

    /* 2. address 0, 3, 6 ... and see which positions answer */
    int addressed = 0, missing[CHIPS], nmiss = 0;
    if (cnt) {
        cmd_inactive(); wait_s(0.03);
        for (int a = 0; a < 256 / INTERVAL; a++) { cmd_address((uint8_t)(a * INTERVAL)); wait_s(0.01); }
        wait_s(0.01);
        tcflush(g_uart, TCIFLUSH);
        cmd_read(-1, REG_ADDR);
        n = collect(R, 512, 1.0);
        int seen[CHIPS] = {0};
        for (int i = 0; i < n; i++)
            if (R[i].reg == REG_ADDR && R[i].chip % INTERVAL == 0 && R[i].chip / INTERVAL < CHIPS) seen[R[i].chip / INTERVAL] = 1;
        for (int i = 0; i < CHIPS; i++) { if (seen[i]) addressed++; else missing[nmiss++] = i; }
        { char o[24]; snprintf(o, sizeof o, "ADDRESSED %d/%d", addressed, CHIPS); say(o, "  chips answering at their own address: %d of %d", addressed, CHIPS); }
        if (nmiss && nmiss < CHIPS) {
            printf("  not answering (chip numbers 0..71):");
            for (int i = 0; i < nmiss; i++) printf(" %d", missing[i]);
            printf("\n");
            if (missing[0] > 0) say(0, "  the chain answers up to chip %d; look at chips %d..%d first (signal path or their power domain)", missing[0] - 1, missing[0] - 1, missing[0]);
        }
    }
    if (g_stop) goto out;

    /* 3. temperatures: sensor-host chips 0x0C and 0xC9 read the board sensor (I2C 0x98) into reg 0x44 */
    int loc[2] = {-1, -1}, rem[2] = {-1, -1};
    if (cnt) {
        cmd_write(-1, REG_MISC, 0x103a4041); wait_s(0.002);
        for (int h = 0; h < 2; h++) { cmd_write(HOSTS[h], REG_MISC, 0x707a4041); wait_s(0.002); }
        wait_s(0.1);
        for (int h = 0; h < 2; h++) { cmd_write(HOSTS[h], REG_I2C, 0x00009803); wait_s(0.01); }
        wait_s(1.5);
        for (int h = 0; h < 2; h++) {
            tcflush(g_uart, TCIFLUSH);
            cmd_read(HOSTS[h], REG_TEMP);
            n = collect(R, 512, 0.5);
            for (int i = 0; i < n; i++)
                if (R[i].reg == REG_TEMP && R[i].chip == HOSTS[h] && R[i].val) { loc[h] = R[i].val >> 16 & 0xFF; rem[h] = R[i].val & 0xFF; }
        }
        for (int h = 0; h < 2; h++) {
            if (loc[h] < 0) say(0, "  sensor at chip 0x%02X: no reading", HOSTS[h]);
            else say(0, "  sensor at chip 0x%02X: board %d C, chip diode %d C (uncalibrated)", HOSTS[h], loc[h], rem[h]);
        }
        char o[24];
        snprintf(o, sizeof o, "TEMP %s/%s", loc[0] < 0 ? "--" : "", loc[1] < 0 ? "--" : "");
        if (loc[0] >= 0 || loc[1] >= 0) snprintf(o, sizeof o, "TEMP %dC %dC", loc[0], loc[1]);
        oled_line(o);
        if ((loc[0] >= OVER_TEMP) || (loc[1] >= OVER_TEMP)) { say("OVER TEMP: OFF", "FAIL: board at %d C or more: power off now", OVER_TEMP); goto out; }
    }

    /* verdict */
    {
        int temp_ok = (loc[0] > 0 && loc[0] < OVER_TEMP) || (loc[1] > 0 && loc[1] < OVER_TEMP);
        int ok = cnt == CHIPS && addressed == CHIPS && temp_ok;
        printf("\n");
        say(ok ? "RESULT: PASS" : "RESULT: PROBLEMS", "RESULT J%d: %s", g_j + 1, ok ? "PASS (PIC, power, all 72 chips, temperature)" : "PROBLEMS FOUND");
        if (!ok) {
            if (cnt == 0) say(0, "  no chip answered: check the 12 V supply, the ribbon cable, then the first chips and the board's 14 V boost");
            else if (cnt != CHIPS || addressed != CHIPS) say(0, "  some chips are missing: see the chip numbers above");
            if (!temp_ok) say(0, "  no board temperature: the sensor or its host chips (4 and 67) do not answer");
        }
        rc = ok ? 0 : 1;
    }
out:
    cleanup();
    if (g_stop && rc == 2) say(0, "stopped");
    sleep_s(3); /* leave the result on the OLED for a moment */
    unlink("/tmp/hbcheck.busy");
    return rc;
}
