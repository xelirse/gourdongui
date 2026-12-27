/* bigint_utils.c */
#include "bigint_utils.h"
#include <stdio.h>

int bigint_from_decimal(mpz_t out, const char *s) {
    return mpz_set_str(out, s, 10);
}

void bigint_to_decimal(const mpz_t x, char *buf, size_t buflen) {
    mpz_get_str(buf, 10, x);
    (void)buflen;
}
