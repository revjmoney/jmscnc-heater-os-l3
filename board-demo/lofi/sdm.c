/* sdm: 16-bit mono PCM (stdin, IN Hz) -> packed 1-bit stream at OUT Hz (stdout, MSB first) for lofi -play.
 * Linear interpolation up to OUT, then a 2nd-order sigma-delta modulator. Copyright 2026 JMSCNC / Rev. J. Money.
 * usage: sdm IN OUT < pcm.raw > bits */
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>

int main(int argc, char **argv)
{
    if (argc < 3) { fprintf(stderr, "usage: sdm IN OUT < pcm > bits\n"); return 2; }
    double in = atof(argv[1]), out = atof(argv[2]), step = in / out;
    size_t n = 0, cap = 1 << 20;
    int16_t *x = malloc(cap * 2);
    for (size_t r; (r = fread(x + n, 2, cap - n, stdin)) > 0;) {
        n += r;
        if (n == cap) { cap *= 2; x = realloc(x, cap * 2); }
    }
    double i1 = 0, i2 = 0, pos = 0;
    int byte = 0, nb = 0, y = 0;
    long outn = 0;
    while (pos < n - 1) {
        size_t k = (size_t)pos;
        double f = pos - k, s = (x[k] * (1 - f) + x[k + 1] * f) / 32768.0 * 0.8;
        double fb = y ? 1.0 : -1.0;
        i1 += s - fb;
        i2 += i1 - fb;
        y = i2 > 0;
        byte = byte << 1 | y;
        if (++nb == 8) { putchar(byte); byte = 0; nb = 0; }
        pos += step;
        outn++;
    }
    if (nb) putchar(byte << (8 - nb));
    fprintf(stderr, "sdm: %ld bits (%.1f s)\n", outn, outn / out);
    return 0;
}
