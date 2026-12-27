#include "sieve.h"

#include <stdlib.h>
#include <string.h>

/* ---------------------------------------------------------------------------
 * sieve_simple (unsigned long) — compatibilidad con tests existentes
 * ---------------------------------------------------------------------------
 */
void sieve_simple(unsigned long limit,
                  unsigned long **primes,
                  size_t *count)
{
    if (count) {
        *count = 0u;
    }
    if (primes) {
        *primes = NULL;
    }
    if (!primes || !count || limit < 2ul) {
        return;
    }

    unsigned char *is_comp = (unsigned char *)calloc(limit + 1ul, 1u);
    if (!is_comp) {
        return;
    }

    size_t cap = 1024u;
    size_t n = 0u;
    unsigned long *out = (unsigned long *)malloc(cap * sizeof(*out));
    if (!out) {
        free(is_comp);
        return;
    }

    for (unsigned long i = 2ul; i <= limit; ++i) {
        if (!is_comp[i]) {
            if (n == cap) {
                cap *= 2u;
                unsigned long *tmp = (unsigned long *)realloc(out, cap * sizeof(*out));
                if (!tmp) {
                    free(out);
                    free(is_comp);
                    return;
                }
                out = tmp;
            }
            out[n++] = i;
            if (i <= limit / i) {
                for (unsigned long j = i * i; j <= limit; j += i) {
                    is_comp[j] = 1u;
                    if (limit - j < i) {
                        break;
                    }
                }
            }
        }
    }

    free(is_comp);
    *primes = out;
    *count = n;
}

/* ---------------------------------------------------------------------------
 * sieve_primes (uint64_t) — criba de impares en arreglo de bytes
 * ---------------------------------------------------------------------------
 */
uint64_t *sieve_primes(uint64_t limit, size_t *count)
{
    if (count) {
        *count = 0u;
    }
    if (limit < 2u) {
        return NULL;
    }

    if (limit == 2u) {
        uint64_t *p = (uint64_t *)malloc(sizeof(uint64_t));
        if (!p) {
            return NULL;
        }
        p[0] = 2u;
        if (count) {
            *count = 1u;
        }
        return p;
    }

    /* El índice i representa el impar (2 * i + 3).
     * Cantidad de impares en [3, limit]: (limit - 1) / 2. */
    size_t n_odd = (size_t)((limit - 1u) / 2u);
    uint8_t *composite = (uint8_t *)calloc(n_odd, 1u);
    if (!composite) {
        return NULL;
    }

    for (uint64_t p = 3u; p <= limit / p; p += 2u) {
        if (!composite[(size_t)((p - 3u) / 2u)]) {
            uint64_t start = p * p;
            uint64_t step = 2u * p;
            for (uint64_t j = start; j <= limit; j += step) {
                composite[(size_t)((j - 3u) / 2u)] = 1u;
                if (limit - j < step) {
                    break;
                }
            }
        }
    }

    size_t cnt = 1u; /* incluye el 2 */
    for (size_t i = 0u; i < n_odd; ++i) {
        if (!composite[i]) {
            cnt++;
        }
    }

    uint64_t *primes = (uint64_t *)malloc(cnt * sizeof(uint64_t));
    if (!primes) {
        free(composite);
        return NULL;
    }

    size_t idx = 0u;
    primes[idx++] = 2u;
    for (size_t i = 0u; i < n_odd; ++i) {
        if (!composite[i]) {
            primes[idx++] = 2u * (uint64_t)i + 3u;
        }
    }

    free(composite);
    if (count) {
        *count = cnt;
    }
    return primes;
}
