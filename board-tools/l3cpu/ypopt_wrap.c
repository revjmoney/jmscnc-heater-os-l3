// Official yespower 1.0.1 optimized code (BSD, Openwall; files in ypopt/ keep their license headers).
// Built through this one file so cgo does not compile yespower-platform.c on its own.
#include "ypopt/sha256.c"
#include "ypopt/yespower-opt.c"

#include <stdlib.h>

struct ypo {
	yespower_local_t local;
	yespower_params_t params;
};

struct ypo *ypo_new(int N, int r)
{
	struct ypo *c = calloc(1, sizeof(*c));
	if (!c || yespower_init_local(&c->local)) return NULL;
	c->params.version = YESPOWER_1_0;
	c->params.N = N;
	c->params.r = r;
	return c;
}

int ypo_hash(struct ypo *c, const uint8_t *src, size_t len, uint8_t *dst)
{
	return yespower(&c->local, src, len, &c->params, (yespower_binary_t *)dst);
}
