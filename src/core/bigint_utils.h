/* bigint_utils.h */
#ifndef BIGINT_UTILS_H
#define BIGINT_UTILS_H
#include <gmp.h>
int  bigint_from_decimal(mpz_t out, const char *s);
void bigint_to_decimal(const mpz_t x, char *buf, size_t buflen);
#endif
