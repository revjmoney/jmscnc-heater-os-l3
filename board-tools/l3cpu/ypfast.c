// yespower smix in C for the AM335x (Cortex-A8). Same algorithm as yespower.go, kept in step with it.
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include "ypfast.h"

#define ROTL(a, b) (((a) << (b)) | ((a) >> (32 - (b))))

struct ypf {
	int v10, N, r, salsa_rounds, pwx_rounds;
	uint32_t swidth, smask;
	uint32_t *S, *V, *X;
	uint32_t s0, s1, s2, w;
	size_t s_words;
};

static inline uint32_t le32(const uint8_t *p) { return p[0] | p[1] << 8 | p[2] << 16 | (uint32_t)p[3] << 24; }
static inline void ple32(uint8_t *p, uint32_t v) { p[0] = v; p[1] = v >> 8; p[2] = v >> 16; p[3] = v >> 24; }

static void salsa(uint32_t *b, int rounds)
{
	uint32_t x[16];
	int i;
	for (i = 0; i < 16; i++) x[i * 5 % 16] = b[i];
	for (i = 0; i < rounds; i += 2) {
		x[4] ^= ROTL(x[0] + x[12], 7);   x[8] ^= ROTL(x[4] + x[0], 9);
		x[12] ^= ROTL(x[8] + x[4], 13);  x[0] ^= ROTL(x[12] + x[8], 18);
		x[9] ^= ROTL(x[5] + x[1], 7);    x[13] ^= ROTL(x[9] + x[5], 9);
		x[1] ^= ROTL(x[13] + x[9], 13);  x[5] ^= ROTL(x[1] + x[13], 18);
		x[14] ^= ROTL(x[10] + x[6], 7);  x[2] ^= ROTL(x[14] + x[10], 9);
		x[6] ^= ROTL(x[2] + x[14], 13);  x[10] ^= ROTL(x[6] + x[2], 18);
		x[3] ^= ROTL(x[15] + x[11], 7);  x[7] ^= ROTL(x[3] + x[15], 9);
		x[11] ^= ROTL(x[7] + x[3], 13);  x[15] ^= ROTL(x[11] + x[7], 18);
		x[1] ^= ROTL(x[0] + x[3], 7);    x[2] ^= ROTL(x[1] + x[0], 9);
		x[3] ^= ROTL(x[2] + x[1], 13);   x[0] ^= ROTL(x[3] + x[2], 18);
		x[6] ^= ROTL(x[5] + x[4], 7);    x[7] ^= ROTL(x[6] + x[5], 9);
		x[4] ^= ROTL(x[7] + x[6], 13);   x[5] ^= ROTL(x[4] + x[7], 18);
		x[11] ^= ROTL(x[10] + x[9], 7);  x[8] ^= ROTL(x[11] + x[10], 9);
		x[9] ^= ROTL(x[8] + x[11], 13);  x[10] ^= ROTL(x[9] + x[8], 18);
		x[12] ^= ROTL(x[15] + x[14], 7); x[13] ^= ROTL(x[12] + x[15], 9);
		x[14] ^= ROTL(x[13] + x[12], 13); x[15] ^= ROTL(x[14] + x[13], 18);
	}
	for (i = 0; i < 16; i++) b[i] += x[i * 5 % 16];
}

static void pwxform(struct ypf *c, uint32_t *restrict X)
{
	uint32_t *restrict S = c->S;
	uint32_t s0 = c->s0, s1 = c->s1, s2 = c->s2, w = c->w, smask = c->smask;
	int i, j, k;
	for (i = 0; i < c->pwx_rounds; i++) {
		for (j = 0; j < 4; j++) {
			uint32_t *xj = X + j * 4;
			const uint32_t *p0 = S + s0 + ((xj[0] & smask) >> 2);
			const uint32_t *p1 = S + s1 + ((xj[1] & smask) >> 2);
			for (k = 0; k < 2; k++) {
				uint64_t sv0 = (uint64_t)p0[k * 2 + 1] << 32 | p0[k * 2];
				uint64_t sv1 = (uint64_t)p1[k * 2 + 1] << 32 | p1[k * 2];
				uint64_t x = (uint64_t)xj[k * 2 + 1] * xj[k * 2] + sv0;
				x ^= sv1;
				xj[k * 2] = (uint32_t)x;
				xj[k * 2 + 1] = (uint32_t)(x >> 32);
			}
			if (c->v10 && (i == 0 || j < 2)) {
				if (j & 1) {
					for (k = 0; k < 2; k++) {
						S[s1 + w * 2] = xj[k * 2];
						S[s1 + w * 2 + 1] = xj[k * 2 + 1];
						w++;
					}
				} else {
					for (k = 0; k < 2; k++) {
						S[s0 + (w + k) * 2] = xj[k * 2];
						S[s0 + (w + k) * 2 + 1] = xj[k * 2 + 1];
					}
				}
			}
		}
	}
	if (c->v10) {
		c->s0 = s2; c->s1 = s0; c->s2 = s1;
		c->w = w & ((1u << c->swidth) * 2 - 1);
	}
}

static void blockmix_pwx(struct ypf *c, uint32_t *B, int r)
{
	uint32_t X[16];
	int r1 = 2 * r, i, k;
	memcpy(X, B + (r1 - 1) * 16, 64);
	for (i = 0; i < r1; i++) {
		if (r1 > 1)
			for (k = 0; k < 16; k++) X[k] ^= B[i * 16 + k];
		pwxform(c, X);
		memcpy(B + i * 16, X, 64);
	}
	i = r1 - 1;
	salsa(B + i * 16, c->salsa_rounds);
	for (i++; i < 2 * r; i++) {
		for (k = 0; k < 16; k++) B[i * 16 + k] ^= B[(i - 1) * 16 + k];
		salsa(B + i * 16, c->salsa_rounds);
	}
}

static void blockmix_salsa(struct ypf *c, uint32_t *B)
{
	uint32_t X[16];
	int i, k;
	memcpy(X, B + 16, 64);
	for (i = 0; i < 2; i++) {
		for (k = 0; k < 16; k++) X[k] ^= B[i * 16 + k];
		salsa(X, c->salsa_rounds);
		memcpy(B + i * 16, X, 64);
	}
}

static uint32_t p2floor(uint32_t x)
{
	uint32_t y;
	while ((y = x & (x - 1))) x = y;
	return x;
}

static void loadX(struct ypf *c, const uint8_t *B, int r)
{
	for (int k = 0; k < 2 * r; k++)
		for (int i = 0; i < 16; i++) c->X[k * 16 + i] = le32(B + (k * 16 + i * 5 % 16) * 4);
}

static void storeX(struct ypf *c, uint8_t *B, int r)
{
	for (int k = 0; k < 2 * r; k++)
		for (int i = 0; i < 16; i++) ple32(B + (k * 16 + i * 5 % 16) * 4, c->X[k * 16 + i]);
}

static void smix1(struct ypf *c, uint8_t *B, int r, int N, uint32_t *V, int isS)
{
	size_t s = 32 * r;
	uint32_t *X = c->X;
	loadX(c, B, r);
	if (c->v10)
		for (int k = 1; k < r; k++) {
			memcpy(X + k * 32, X + (k - 1) * 32, 128);
			blockmix_pwx(c, X + k * 32, 1);
		}
	for (int i = 0; i < N; i++) {
		memcpy(V + i * s, X, s * 4);
		if (i > 1) {
			uint32_t n = p2floor(i);
			uint32_t j = (X[(2 * r - 1) * 16] & (n - 1)) + (i - n);
			const uint32_t *v = V + j * s;
			for (size_t k = 0; k < s; k++) X[k] ^= v[k];
		}
		if (isS) blockmix_salsa(c, X);
		else blockmix_pwx(c, X, r);
	}
	storeX(c, B, r);
}

static void smix2(struct ypf *c, uint8_t *B, int r, int N, int nloop)
{
	size_t s = 32 * r;
	uint32_t *X = c->X, *V = c->V;
	loadX(c, B, r);
	for (int i = 0; i < nloop; i++) {
		uint32_t j = X[(2 * r - 1) * 16] & (N - 1);
		uint32_t *v = V + j * s;
		for (size_t k = 0; k < s; k++) X[k] ^= v[k];
		if (nloop != 2) memcpy(v, X, s * 4);
		blockmix_pwx(c, X, r);
	}
	storeX(c, B, r);
}

struct ypf *ypf_new(int version10, int N, int r)
{
	struct ypf *c = calloc(1, sizeof(*c));
	c->v10 = version10; c->N = N; c->r = r;
	if (version10) { c->salsa_rounds = 2; c->pwx_rounds = 3; c->swidth = 11; }
	else { c->salsa_rounds = 8; c->pwx_rounds = 6; c->swidth = 8; }
	c->smask = ((1u << c->swidth) - 1) * 2 * 8;
	c->s_words = (version10 ? 3 : 2) * (1u << c->swidth) * 2 * 2;
	c->S = aligned_alloc(64, c->s_words * 4);
	c->V = aligned_alloc(64, (size_t)32 * r * N * 4);
	c->X = aligned_alloc(64, (size_t)32 * r * 4);
	return c;
}

void ypf_smix(struct ypf *c, uint8_t *B)
{
	uint32_t bs = (1u << c->swidth) * 2 * 2;
	c->s0 = 0; c->s1 = bs; c->s2 = 2 * bs;
	c->w = 0;
	int nall = (c->N + 2) / 3, nrw = nall;
	nall = (nall + 1) & ~1;
	if (c->v10) nrw = (nrw + 1) & ~1; else nrw &= ~1;
	smix1(c, B, 1, (int)(c->s_words * 4 / 128), c->S, 1);
	smix1(c, B, c->r, c->N, c->V, 0);
	smix2(c, B, c->r, c->N, nrw);
	smix2(c, B, c->r, c->N, nall - nrw);
}
