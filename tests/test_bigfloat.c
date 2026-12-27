/* ============================================================================
 *  tests/test_bigfloat.c
 *  ---------------------------------------------------------------------------
 *  Tests completos de:
 *    - third_party/libbf/cutils.h  (capa de memoria, byte order, align, swap)
 *    - core/bigfloat_utils.h       (bigfloat_cbrt, vía libbf)
 *
 *  Requisitos:
 *    - cutils.h / cutils.c        (implementación propia, siempre disponibles)
 *    - libbf.h con la API estándar:
 *        bf_context_t, bf_context_init/end
 *        bf_t, bf_init/end
 *        bf_set_ui, bf_get_float64
 *        bf_cbrt (usado por bigfloat_cbrt)
 *
 *  Si tu libbf.h tiene una API diferente (p. ej. bf_init sin contexto),
 *  ajusta o elimina la sección "Tests de bf_t" al final del archivo.
 * ============================================================================
 */

#include "cutils.h"
#include "libbf.h"
#include "core/bigfloat_utils.h"

#include <math.h>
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

/* ---------------------------------------------------------------------------
 *  Hooks de memoria para cutils
 * ---------------------------------------------------------------------------
 */
static int g_hook_calls = 0;

static void *counting_hook(void *op, void *p, size_t n)
{
    (void)op;
    g_hook_calls++;
    if (n == 0) { free(p); return NULL; }
    return realloc(p, n);
}

static void *fail_realloc_hook(void *op, void *p, size_t n)
{
    (void)op;
    if (n > 1024) return NULL;   /* simula fallo */
    if (n == 0) { free(p); return NULL; }
    return realloc(p, n);
}

/* ============================================================================
 *  cutils: capa de memoria
 * ============================================================================
 */

static int test_cutils_alloc_free_default(void)
{
    bf_set_realloc_func(NULL, NULL);

    void *p = bf_malloc(64);
    CHECK(p != NULL);
    bf_free(p);

    /* bf_free(NULL) debe ser seguro */
    bf_free(NULL);

    /* bf_malloc(0): no debe crashear (puede devolver NULL) */
    void *q = bf_malloc(0);
    if (q) bf_free(q);

    return 0;
}

static int test_cutils_realloc_default(void)
{
    bf_set_realloc_func(NULL, NULL);

    void *p = bf_malloc(64);
    CHECK(p != NULL);

    /* Escribimos para verificar que la memoria es usable */
    memset(p, 0xAA, 64);

    p = bf_realloc(p, 128);
    CHECK(p != NULL);

    /* Los primeros 64 bytes deben preservarse */
    unsigned char *b = (unsigned char *)p;
    for (int i = 0; i < 64; ++i)
        CHECK(b[i] == 0xAA);

    p = bf_realloc(p, 32);
    CHECK(p != NULL);

    bf_free(p);
    return 0;
}

static int test_cutils_hook_installed(void)
{
    g_hook_calls = 0;
    bf_set_realloc_func(counting_hook, NULL);

    void *p = bf_malloc(64);
    CHECK(p != NULL);
    CHECK(g_hook_calls == 1);

    bf_free(p);
    CHECK(g_hook_calls == 2);

    /* Restaurar el comportamiento por defecto para no afectar a otros tests */
    bf_set_realloc_func(NULL, NULL);
    return 0;
}

static int test_cutils_hook_size_zero(void)
{
    g_hook_calls = 0;
    bf_set_realloc_func(counting_hook, NULL);

    void *p = bf_malloc(64);
    CHECK(p != NULL);

    /* bf_free debe llamar al hook con size=0 */
    g_hook_calls = 0;
    bf_free(p);
    CHECK(g_hook_calls == 1);

    /* bf_realloc(ptr, 0) también debe llamar al hook con size=0 y
     * devolver NULL */
    p = bf_malloc(64);
    CHECK(p != NULL);
    g_hook_calls = 0;

    void *q = bf_realloc(p, 0);
    CHECK(q == NULL);
    CHECK(g_hook_calls == 1);

    bf_set_realloc_func(NULL, NULL);
    return 0;
}

static int test_cutils_hook_restore_default(void)
{
    /* Hook que rechaza > 1024 bytes */
    bf_set_realloc_func(fail_realloc_hook, NULL);

    CHECK(bf_malloc(64)   != NULL);
    CHECK(bf_malloc(2048) == NULL);

    /* Restaurar comportamiento por defecto */
    bf_set_realloc_func(NULL, NULL);

    void *p = bf_malloc(2048);
    CHECK(p != NULL);
    bf_free(p);

    return 0;
}

/* ============================================================================
 *  cutils: byte order helpers
 * ============================================================================
 */

static int test_cutils_byte_order_u16(void)
{
    uint8_t buf[2];

    bf_put_u16(buf, 0xABCD);
    CHECK(buf[0] == 0xCD);   /* LSB primero */
    CHECK(buf[1] == 0xAB);
    CHECK(bf_get_u16(buf) == 0xABCD);

    bf_put_u16(buf, 0x0000);
    CHECK(bf_get_u16(buf) == 0x0000);
    CHECK(buf[0] == 0x00 && buf[1] == 0x00);

    bf_put_u16(buf, 0xFFFF);
    CHECK(bf_get_u16(buf) == 0xFFFF);
    CHECK(buf[0] == 0xFF && buf[1] == 0xFF);

    return 0;
}

static int test_cutils_byte_order_u32(void)
{
    uint8_t buf[4];

    bf_put_u32(buf, 0x12345678);
    CHECK(buf[0] == 0x78);
    CHECK(buf[1] == 0x56);
    CHECK(buf[2] == 0x34);
    CHECK(buf[3] == 0x12);
    CHECK(bf_get_u32(buf) == 0x12345678);

    bf_put_u32(buf, 0x00000000);
    CHECK(bf_get_u32(buf) == 0x00000000);

    bf_put_u32(buf, 0xFFFFFFFF);
    CHECK(bf_get_u32(buf) == 0xFFFFFFFF);

    return 0;
}

static int test_cutils_byte_order_u64(void)
{
    uint8_t buf[8];

    bf_put_u64(buf, 0x0123456789ABCDEFULL);
    CHECK(buf[0] == 0xEF);
    CHECK(buf[1] == 0xCD);
    CHECK(buf[2] == 0xAB);
    CHECK(buf[3] == 0x89);
    CHECK(buf[4] == 0x67);
    CHECK(buf[5] == 0x45);
    CHECK(buf[6] == 0x23);
    CHECK(buf[7] == 0x01);
    CHECK(bf_get_u64(buf) == 0x0123456789ABCDEFULL);

    bf_put_u64(buf, 0);
    CHECK(bf_get_u64(buf) == 0);

    bf_put_u64(buf, 0xFFFFFFFFFFFFFFFFULL);
    CHECK(bf_get_u64(buf) == 0xFFFFFFFFFFFFFFFFULL);

    return 0;
}

static int test_cutils_byte_order_roundtrip(void)
{
    uint8_t buf[8];

    uint64_t vals[] = {
        0ULL,
        1ULL,
        42ULL,
        0xDEADBEEFULL,
        0x0123456789ABCDEFULL,
        0xFFFFFFFFFFFFFFFFULL,
    };
    size_t n = sizeof(vals) / sizeof(vals[0]);

    for (size_t i = 0; i < n; ++i) {
        bf_put_u64(buf, vals[i]);
        CHECK(bf_get_u64(buf) == vals[i]);
    }

    return 0;
}

/* ============================================================================
 *  cutils: align_up y swap
 * ============================================================================
 */

static int test_cutils_align_up(void)
{
    CHECK(bf_align_up(0,  1) == 0);
    CHECK(bf_align_up(0,  8) == 0);
    CHECK(bf_align_up(1,  8) == 8);
    CHECK(bf_align_up(7,  8) == 8);
    CHECK(bf_align_up(8,  8) == 8);
    CHECK(bf_align_up(9,  8) == 16);
    CHECK(bf_align_up(15, 16) == 16);
    CHECK(bf_align_up(16, 16) == 16);
    CHECK(bf_align_up(17, 16) == 32);
    CHECK(bf_align_up(0,  4096) == 0);
    CHECK(bf_align_up(1,  4096) == 4096);
    CHECK(bf_align_up(4096, 4096) == 4096);
    CHECK(bf_align_up(4097, 4096) == 8192);

    return 0;
}

static int test_cutils_swap(void)
{
    int a = 1, b = 2;
    BF_SWAP(a, b);
    CHECK(a == 2 && b == 1);

    double d1 = 1.5, d2 = 2.5;
    BF_SWAP(d1, d2);
    CHECK(d1 == 2.5 && d2 == 1.5);

    uint64_t u1 = 0xDEADBEEFULL, u2 = 0xCAFEBABEULL;
    BF_SWAP(u1, u2);
    CHECK(u1 == 0xCAFEBABEULL && u2 == 0xDEADBEEFULL);

    return 0;
}

/* ============================================================================
 *  bf_t / bigfloat_cbrt
 *  ---------------------------------------------------------------------------
 *  Asume la API estándar de libbf:
 *    bf_context_init(&ctx, realloc_func, opaque)
 *    bf_context_end(&ctx)
 *    bf_init(&ctx, &a)
 *    bf_end(&a)
 *    bf_set_ui(&a, value)
 *    bf_get_float64(&a, &double_var, BF_RNDN)
 *
 *  Si tu libbf.h difiere, ajusta o elimina esta sección.
 * ============================================================================
 */

static int test_bf_basic(void)
{
    bf_context_t ctx;
    bf_context_init(&ctx, NULL, NULL);

    bf_t a;
    bf_init(&ctx, &a);

    double d = -1.0;

    bf_set_ui(&a, 0);
    bf_get_float64(&a, &d, BF_RNDN);
    CHECK(d == 0.0);

    bf_set_ui(&a, 42);
    bf_get_float64(&a, &d, BF_RNDN);
    CHECK(d == 42.0);

    bf_set_ui(&a, 1000000);
    bf_get_float64(&a, &d, BF_RNDN);
    CHECK(d == 1000000.0);

    bf_end(&a);
    bf_context_end(&ctx);
    return 0;
}

static int test_bf_cbrt_perfect(void)
{
    bf_context_t ctx;
    bf_context_init(&ctx, NULL, NULL);

    struct { uint64_t in; double expected; } cases[] = {
        { 0,    0.0  },
        { 1,    1.0  },
        { 8,    2.0  },
        { 27,   3.0  },
        { 64,   4.0  },
        { 125,  5.0  },
        { 1000, 10.0 },
    };
    size_t n = sizeof(cases) / sizeof(cases[0]);

    for (size_t i = 0; i < n; ++i) {
        bf_t a, b;
        bf_init(&ctx, &a);
        bf_init(&ctx, &b);

        bf_set_ui(&a, cases[i].in);
        bigfloat_cbrt(&b, &a);

        double d;
        bf_get_float64(&b, &d, BF_RNDN);
        CHECK(fabs(d - cases[i].expected) < 1e-12);

        bf_end(&a);
        bf_end(&b);
    }

    bf_context_end(&ctx);
    return 0;
}

static int test_bf_cbrt_irrational(void)
{
    bf_context_t ctx;
    bf_context_init(&ctx, NULL, NULL);

    struct { uint64_t in; double expected; } cases[] = {
        { 2,   1.2599210498948732 },
        { 10,  2.1544346900318837 },
        { 100, 4.6415888336127787 },
    };
    size_t n = sizeof(cases) / sizeof(cases[0]);

    for (size_t i = 0; i < n; ++i) {
        bf_t a, b;
        bf_init(&ctx, &a);
        bf_init(&ctx, &b);

        bf_set_ui(&a, cases[i].in);
        bigfloat_cbrt(&b, &a);

        double d;
        bf_get_float64(&b, &d, BF_RNDN);
        CHECK(fabs(d - cases[i].expected) < 1e-6);

        bf_end(&a);
        bf_end(&b);
    }

    bf_context_end(&ctx);
    return 0;
}

/* ============================================================================
 *  main
 * ============================================================================
 */

int main(void)
{
    printf("=== test_bigfloat ===\n");

    /* cutils: memoria */
    RUN(test_cutils_alloc_free_default);
    RUN(test_cutils_realloc_default);
    RUN(test_cutils_hook_installed);
    RUN(test_cutils_hook_size_zero);
    RUN(test_cutils_hook_restore_default);

    /* cutils: byte order */
    RUN(test_cutils_byte_order_u16);
    RUN(test_cutils_byte_order_u32);
    RUN(test_cutils_byte_order_u64);
    RUN(test_cutils_byte_order_roundtrip);

    /* cutils: miscelánea */
    RUN(test_cutils_align_up);
    RUN(test_cutils_swap);

    /* bf_t / bigfloat_cbrt */
    RUN(test_bf_basic);
    RUN(test_bf_cbrt_perfect);
    RUN(test_bf_cbrt_irrational);

    printf("\nSummary: %d passed, %d failed\n", g_pass, g_fail);
    return g_fail ? 1 : 0;
}
