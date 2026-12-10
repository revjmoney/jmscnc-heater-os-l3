#include <stdint.h>
struct ypf;
struct ypf *ypf_new(int version10, int N, int r);
void ypf_smix(struct ypf *c, uint8_t *B);
