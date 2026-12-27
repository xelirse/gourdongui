#ifndef SIEVE_H
#define SIEVE_H

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/* Criba original (unsigned long): se mantiene por compatibilidad con tests. */
void sieve_simple(unsigned long limit,
                  unsigned long **primes,
                  size_t *count);

/* Array de primos uint64_t ordenado ascendentemente hasta `limit` (inclusive).
 * Reserva memoria con malloc; el llamador debe liberar el puntero con free(). */
uint64_t *sieve_primes(uint64_t limit, size_t *count);

#ifdef __cplusplus
}
#endif

#endif /* SIEVE_H */
