/* ============================================================================
 *  tests/test_bigint.c
 *  ---------------------------------------------------------------------------
 *  Tests completos de core/bigint_utils.h (wrapper GMP).
 *
 *  Cubre:
 *    - bigint_from_decimal: casos válidos (0, pequeños, 47 dígitos),
 *      inválidos, negativos (GMP los acepta; el caller los rechaza).
 *    - bigint_to_decimal: roundtrip con buffers suficientes.
 *    - Aritmética GMP con operandos de 47 dígitos (add, sub, mul).
 *
 *  Nota sobre buffers: bigint_to_decimal no valida buflen (llama a
 *  mpz_get_str directamente). Los tests usan buf[64], holgado para
 *  cualquier resultado de 47 dígitos + NUL.
 * ============================================================================
 */

#include "core/bigint_utils.h"

#include <gmp.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* ---------------------------------------------------------------------------
 *  Mini-harness
 * ---------------------------------------------------------------------------
 */
static int g_pass = 0;
static int g_fail = 0;

#define CHECK(cond)                                                     \
    do {                                                                \
        if (!(cond)) {                                                  \
            fprintf(stderr, "    CHECK failed: %s\n", #cond);           \
            fprintf(stderr, "      at %s:%d\n", __FILE__, __LINE__);    \
            return 1;                                                   \
        }                                                               \
    } while (0)

#define RUN(fn)                                                         \
    do {                                                                \
        printf("  [RUN ] %-40s ", #fn);                                 \
        fflush(stdout);                                                 \
        int _rc = (fn)();                                               \
        if (_rc == 0) { printf("PASS\n"); g_pass++; }                   \
        else          { printf("FAIL\n"); g_fail++; }                   \
    } while (0)

/* ============================================================================
 *  bigint_from_decimal
 * ============================================================================
 */

static int test_from_decimal_small(void)
{
    struct { const char *s; long expected; } cases[] = {
        { "0",         0 },
        { "1",         1 },
        { "2",         2 },
        { "9",         9 },
        { "10",        10 },
        { "42",        42 },
        { "1000",      1000 },
        { "123456789", 123456789 },
    };
    size_t n = sizeof(cases) / sizeof(cases[0]);

    mpz_t x;
    mpz_init(x);

    for (size_t i = 0; i < n; ++i) {
        CHECK(bigint_from_decimal(x, cases[i].s) == 0);
        CHECK(mpz_cmp_si(x, cases[i].expected) == 0);
    }

    mpz_clear(x);
    return 0;
}

static int test_from_decimal_47_digits(void)
{
    /* 47 dígitos exactos: 1234567890 ... 1234567 */
    const char *s = "12345678901234567890123456789012345678901234567";

    mpz_t x;
    mpz_init(x);

    CHECK(bigint_from_decimal(x, s) == 0);

    /* GMP reporta >= 47 dígitos en base 10 */
    CHECK(mpz_sizeinbase(x, 10) >= 47);

    mpz_clear(x);
    return 0;
}

static int test_from_decimal_invalid(void)
{
    mpz_t x;
    mpz_init(x);

    CHECK(bigint_from_decimal(x, "abc")  != 0);
    CHECK(bigint_from_decimal(x, "")     != 0);
    CHECK(bigint_from_decimal(x, " 1")   != 0);
    CHECK(bigint_from_decimal(x, "1 ")   != 0);
    CHECK(bigint_from_decimal(x, "12a")  != 0);
    CHECK(bigint_from_decimal(x, "1.5")  != 0);
    CHECK(bigint_from_decimal(x, "1e5")  != 0);
    CHECK(bigint_from_decimal(x, "0x10") != 0);
    CHECK(bigint_from_decimal(x, "++5")  != 0);

    mpz_clear(x);
    return 0;
}

static int test_from_decimal_negative(void)
{
    /* GMP acepta negativos. La validación de rango la hace el caller
     * (pcgui_validate_x_str), no el wrapper de parseo. */
    mpz_t x;
    mpz_init(x);

    CHECK(bigint_from_decimal(x, "-5") == 0);
    CHECK(mpz_cmp_si(x, -5) == 0);

    mpz_clear(x);
    return 0;
}

/* ============================================================================
 *  bigint_to_decimal
 * ============================================================================
 */

static int test_to_decimal_small(void)
{
    const char *cases[] = {
        "0", "1", "42", "1000", "123456789"
    };
    size_t n = sizeof(cases) / sizeof(cases[0]);

    mpz_t x;
    mpz_init(x);

    for (size_t i = 0; i < n; ++i) {
        CHECK(bigint_from_decimal(x, cases[i]) == 0);
        char buf[64];
        bigint_to_decimal(x, buf, sizeof(buf));
        CHECK(strcmp(buf, cases[i]) == 0);
    }

    mpz_clear(x);
    return 0;
}

static int test_to_decimal_47_digits(void)
{
    const char *s = "12345678901234567890123456789012345678901234567";

    mpz_t x;
    mpz_init(x);

    CHECK(bigint_from_decimal(x, s) == 0);

    char buf[64];
    bigint_to_decimal(x, buf, sizeof(buf));
    CHECK(strcmp(buf, s) == 0);

    mpz_clear(x);
    return 0;
}

/* ============================================================================
 *  Roundtrip
 * ============================================================================
 */

static int test_roundtrip_small(void)
{
    const char *cases[] = {
        "0", "1", "2", "9", "10", "42", "100", "1000",
        "999999", "1000000", "123456789", "987654321"
    };
    size_t n = sizeof(cases) / sizeof(cases[0]);

    mpz_t x;
    mpz_init(x);

    for (size_t i = 0; i < n; ++i) {
        CHECK(bigint_from_decimal(x, cases[i]) == 0);
        char buf[64];
        bigint_to_decimal(x, buf, sizeof(buf));
        CHECK(strcmp(buf, cases[i]) == 0);
    }

    mpz_clear(x);
    return 0;
}

static int test_roundtrip_47_digits(void)
{
    const char *cases[] = {
        "12345678901234567890123456789012345678901234567",
        "99999999999999999999999999999999999999999999999",
        "10000000000000000000000000000000000000000000000",
        "55555555555555555555555555555555555555555555555",
    };
    size_t n = sizeof(cases) / sizeof(cases[0]);

    mpz_t x;
    mpz_init(x);

    for (size_t i = 0; i < n; ++i) {
        CHECK(bigint_from_decimal(x, cases[i]) == 0);
        char buf[64];
        bigint_to_decimal(x, buf, sizeof(buf));
        CHECK(strcmp(buf, cases[i]) == 0);
    }

    mpz_clear(x);
    return 0;
}

/* ============================================================================
 *  Aritmética con operandos de 47 dígitos
 * ============================================================================
 */

static int test_arithmetic_add_47_digits(void)
{
    const char *sa       = "11111111111111111111111111111111111111111111111";
    const char *sb       = "22222222222222222222222222222222222222222222222";
    const char *expected = "33333333333333333333333333333333333333333333333";

    mpz_t a, b, sum;
    mpz_init(a); mpz_init(b); mpz_init(sum);

    CHECK(bigint_from_decimal(a, sa) == 0);
    CHECK(bigint_from_decimal(b, sb) == 0);

    mpz_add(sum, a, b);

    char buf[64];
    bigint_to_decimal(sum, buf, sizeof(buf));
    CHECK(strcmp(buf, expected) == 0);

    mpz_clear(a); mpz_clear(b); mpz_clear(sum);
    return 0;
}

static int test_arithmetic_mul_47_digits(void)
{
    /* 10^23 * 10^23 = 10^46  → 47 dígitos */
    const char *sa       = "100000000000000000000000";  /* 10^23, 24 chars */
    const char *sb       = "100000000000000000000000";
    const char *expected =
        "10000000000000000000000000000000000000000000000";

    mpz_t a, b, prod;
    mpz_init(a); mpz_init(b); mpz_init(prod);

    CHECK(bigint_from_decimal(a, sa) == 0);
    CHECK(bigint_from_decimal(b, sb) == 0);

    mpz_mul(prod, a, b);

    char buf[64];
    bigint_to_decimal(prod, buf, sizeof(buf));
    CHECK(strcmp(buf, expected) == 0);

    mpz_clear(a); mpz_clear(b); mpz_clear(prod);
    return 0;
}

static int test_arithmetic_sub_47_digits(void)
{
    const char *sa       = "33333333333333333333333333333333333333333333333";
    const char *sb       = "22222222222222222222222222222222222222222222222";
    const char *expected = "11111111111111111111111111111111111111111111111";

    mpz_t a, b, diff;
    mpz_init(a); mpz_init(b); mpz_init(diff);

    CHECK(bigint_from_decimal(a, sa) == 0);
    CHECK(bigint_from_decimal(b, sb) == 0);

    mpz_sub(diff, a, b);

    char buf[64];
    bigint_to_decimal(diff, buf, sizeof(buf));
    CHECK(strcmp(buf, expected) == 0);

    mpz_clear(a); mpz_clear(b); mpz_clear(diff);
    return 0;
}

/* ============================================================================
 *  main
 * ============================================================================
 */

int main(void)
{
    printf("=== test_bigint ===\n");

    RUN(test_from_decimal_small);
    RUN(test_from_decimal_47_digits);
    RUN(test_from_decimal_invalid);
    RUN(test_from_decimal_negative);
    RUN(test_to_decimal_small);
    RUN(test_to_decimal_47_digits);
    RUN(test_roundtrip_small);
    RUN(test_roundtrip_47_digits);
    RUN(test_arithmetic_add_47_digits);
    RUN(test_arithmetic_mul_47_digits);
    RUN(test_arithmetic_sub_47_digits);

    printf("\nSummary: %d passed, %d failed\n", g_pass, g_fail);
    return g_fail ? 1 : 0;
}
