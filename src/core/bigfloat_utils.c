/* bigfloat_utils.c */
#include "bigfloat_utils.h"
void bigfloat_cbrt(bf_t *out, const bf_t *in) {
    bf_cbrt(out, in, BF_PREC_INF, BF_RNDN);
}
