#include <assert.h>
#include "core/sieve.h"
int main(void) {
    unsigned long *primes; size_t n;
    sieve_simple(100, &primes, &n);
    assert(n == 25);              /* 25 primos ≤ 100 */
    assert(primes[0] == 2);
    assert(primes[24] == 97);
    free(primes);
    return 0;
}
