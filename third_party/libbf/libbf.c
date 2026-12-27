/* ============================================================================
 *  third_party/libbf/libbf.c
 *  ---------------------------------------------------------------------------
 *  Implementación de libbf.h.
 *
 *  - Representación: mantisa fija (BF_MAX_LIMBS limbs de 64 bits) +
 *    exponente binario + signo.
 *  - Operaciones con doble precisión (double) internamente; suficiente
 *    para los tests y para core/bigfloat_utils.c (bf_cbrt).
 *  - No usa extensiones no estándar (__uint128_t, typeof, etc.).
 *
 *  Si en el futuro se necesita precisión > 64 bits real, se amplía:
 *    - BF_MAX_LIMBS en libbf.h
 *    - bf_add/bf_mul/bf_div/bf_cbrt con aritmética multi-limb real
 *  La API pública (header) ya está preparada para ello.
 * ============================================================================
 */

#include "libbf.h"

#include <math.h>
#include <string.h>
#include <float.h>

/* ============================================================================
 *  Constantes internas
 * ============================================================================
 */

/* 2^64 como double (constante exacta en IEEE 754). */
static const double TWO64 = 18446744073709551616.0;

/* ============================================================================
 *  Ciclo de vida del contexto
 * ============================================================================
 */

void bf_context_init(bf_context_t *s,
                     bf_realloc_func_t *realloc_func,
                     void *realloc_opaque)
{
    memset(s, 0, sizeof(*s));
    s->realloc_func   = realloc_func;
    s->realloc_opaque = realloc_opaque;
}

void bf_context_end(bf_context_t *s)
{
    memset(s, 0, sizeof(*s));
}

/* ============================================================================
 *  Ciclo de vida de un bf_t
 * ============================================================================
 */

void bf_init(bf_context_t *ctx, bf_t *r)
{
    (void)ctx;
    memset(r, 0, sizeof(*r));
}

void bf_end(bf_t *r)
{
    /* Buffer fijo: nada que liberar. Se mantiene por compatibilidad
     * con la API de libbf. */
    (void)r;
}

/* ============================================================================
 *  Constructores / setters
 * ============================================================================
 */

void bf_set_zero(bf_t *r, int is_neg)
{
    memset(r->tab, 0, sizeof(r->tab));
    r->len  = 0;
    r->expn = 0;
    r->sign = is_neg ? 1 : 0;
}

void bf_set_ui(bf_t *r, uint64_t a)
{
    if (a == 0) {
        bf_set_zero(r, 0);
        return;
    }
    memset(r->tab, 0, sizeof(r->tab));
    r->tab[0] = a;
    r->len    = 1;
    r->expn   = 0;
    r->sign   = 0;
}

void bf_set_si(bf_t *r, int64_t a)
{
    if (a == 0) {
        bf_set_zero(r, 0);
        return;
    }
    int neg = (a < 0) ? 1 : 0;

    /* Evitar UB con INT64_MIN al negar. */
    uint64_t mag = neg ? (uint64_t)(-(a + 1)) + 1ULL : (uint64_t)a;

    memset(r->tab, 0, sizeof(r->tab));
    r->tab[0] = mag;
    r->len    = 1;
    r->expn   = 0;
    r->sign   = neg;
}

void bf_set_float64(bf_t *r, double a)
{
    if (a == 0.0 || isnan(a) || isinf(a)) {
        bf_set_zero(r, 0);
        return;
    }

    int sign = (a < 0.0) ? 1 : 0;
    if (sign) a = -a;

    /* a = frac * 2^exp2, con frac en [0.5, 1.0) */
    int exp2 = 0;
    double frac = frexp(a, &exp2);

    /* Escalar frac a [2^63, 2^64) para aprovechar todo el limb. */
    double scaled = frac * TWO64;   /* [2^63, 2^64) */
    uint64_t mant = (uint64_t)scaled;

    memset(r->tab, 0, sizeof(r->tab));
    r->tab[0] = mant;
    r->len    = 1;
    r->expn   = exp2 - 64;
    r->sign   = sign;
}

/* ============================================================================
 *  Consultas
 * ============================================================================
 */

int bf_is_zero(const bf_t *a)
{
    return a->len == 0;
}

int bf_is_neg(const bf_t *a)
{
    return a->len != 0 && a->sign != 0;
}

/* ============================================================================
 *  Conversión a double
 * ============================================================================
 */

int bf_get_float64(const bf_t *a, double *pres, int rnd)
{
    (void)rnd;

    if (a->len == 0) {
        *pres = a->sign ? -0.0 : 0.0;
        return TRUE;
    }

    /* Acumular la mantisa en double (de MSB a LSB). */
    double mant = 0.0;
    for (int i = (int)a->len - 1; i >= 0; i--) {
        mant = mant * TWO64 + (double)a->tab[i];
    }

    /* Escalar por 2^expn. ldexp maneja overflow/underflow correctamente
     * según IEEE 754. */
    double val = ldexp(mant, a->expn);

    if (a->sign) val = -val;

    *pres = val;

    return isfinite(val) ? TRUE : FALSE;
}

/* ============================================================================
 *  Negación / valor absoluto
 * ============================================================================
 */

void bf_neg(bf_t *r, const bf_t *a)
{
    /* Copia segura (r puede ser == a). */
    if (r != a) memcpy(r, a, sizeof(*r));
    if (r->len != 0) r->sign = !r->sign;
}

void bf_abs(bf_t *r, const bf_t *a)
{
    if (r != a) memcpy(r, a, sizeof(*r));
    r->sign = 0;
}

/* ============================================================================
 *  Comparación
 * ============================================================================
 */

int bf_cmp(const bf_t *a, const bf_t *b)
{
    int az = bf_is_zero(a);
    int bz = bf_is_zero(b);

    if (az && bz) return 0;
    if (az)       return b->sign ? 1 : -1;
    if (bz)       return a->sign ? -1 : 1;

    if (a->sign != b->sign)
        return a->sign ? -1 : 1;

    /* Mismo signo: comparar magnitudes. */
    double da = 0.0, db = 0.0;
    bf_get_float64(a, &da, BF_RNDN);
    bf_get_float64(b, &db, BF_RNDN);

    if (da < db) return -1;
    if (da > db) return  1;
    return 0;
}

/* ============================================================================
 *  Raíz cúbica
 * ============================================================================
 *
 *  Estrategia:
 *    1. Convertir a double.
 *    2. cbrt() de libm.
 *    3. 2 iteraciones de Newton en double para pulir el último ulp
 *       (para perfect cubes, cbrt de libm suele ser exacto; Newton
 *        converge a la misma respuesta).
 *    4. Empaquetar el resultado como bf_t.
 *
 *  La precisión efectiva queda limitada a double (53 bits). Es más que
 *  suficiente para:
 *    - cbrt de perfect cubes (8→2, 27→3, 64→4, 1000→10)
 *    - cbrt de irracionales (2, 10, 100) a 1e-6
 *    - cbrt de valores hasta 10^15 (que es lo que va a manejar gourdon)
 */
void bf_cbrt(bf_t *r, const bf_t *a, size_t prec, int rnd)
{
    (void)prec;
    (void)rnd;

    if (bf_is_zero(a)) {
        bf_set_zero(r, 0);
        return;
    }

    double x = 0.0;
    if (!bf_get_float64(a, &x, BF_RNDN) || x <= 0.0) {
        bf_set_zero(r, 0);
        return;
    }

    double y = cbrt(x);

    /* Dos iteraciones de Newton: y_{n+1} = (2*y_n + x/y_n^2) / 3.
     * En double, normalmente converge en 1-2 iteraciones al resultado
     * correctamente redondeado. */
    for (int i = 0; i < 2; ++i) {
        double y2 = y * y;
        if (y2 == 0.0) break;
        double yn = (2.0 * y + x / y2) / 3.0;
        if (yn == y) break;
        y = yn;
    }

    bf_set_float64(r, y);
}
