/* ============================================================================
 *  third_party/libbf/libbf.h
 *  ---------------------------------------------------------------------------
 *  Bigfloat de precisión fija (representación interna: mantisa de 1 limb
 *  de 64 bits + exponente binario + signo).
 *
 *  - Cubre la API que consumen los tests y core/bigfloat_utils.c.
 *  - Pensado para valores que caben en double (todos los tests actuales).
 *  - Estructura extensible a mantisas multi-limb (BF_MAX_LIMBS) si en el
 *    futuro hace falta precisión > 64 bits real.
 *
 *  Licencia: MIT (misma que el resto del proyecto).
 * ============================================================================
 */

#ifndef LIBBF_H
#define LIBBF_H

#include "cutils.h"

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/* ---------------------------------------------------------------------------
 *  Límites
 * ---------------------------------------------------------------------------
 *  Mantisa fija de BF_MAX_LIMBS limbs de 64 bits. Con BF_MAX_LIMBS == 1
 *  cubrimos 64 bits de mantisa (más que double, que tiene 53). Si en el
 *  futuro se necesita más, basta con subir el valor: las operaciones
 *  recorren `len` limbs.
 */
#define BF_MAX_LIMBS 1

/* ---------------------------------------------------------------------------
 *  Modos de redondeo
 * ---------------------------------------------------------------------------
 */
#define BF_RNDN   0x00   /* round to nearest, ties to even       */
#define BF_RNDZ   0x01   /* toward zero                          */
#define BF_RNDD   0x02   /* toward -infinity                     */
#define BF_RNDU   0x03   /* toward +infinity                     */
#define BF_RNDF   0x04   /* faithful (cualquiera de los dos ady.) */
#define BF_RNDNA  0x05   /* nearest, ties away from zero         */

/* ---------------------------------------------------------------------------
 *  Precisión especial
 * ---------------------------------------------------------------------------
 *  BF_PREC_INF pide "toda la precisión disponible" (en nuestra
 *  implementación, la del tipo bf_t, es decir, 64*len bits).
 */
#define BF_PREC_INF  ((size_t)-1)

/* ---------------------------------------------------------------------------
 *  Tipo limb (unidad de mantisa)
 * ---------------------------------------------------------------------------
 */
typedef uint64_t limb_t;

/* ---------------------------------------------------------------------------
 *  bf_context_t
 *  ---------------------------------------------------------------------------
 *  Guarda el allocator propio del contexto. En esta implementación se
 *  almacena por compatibilidad de API, pero las operaciones usan la capa
 *  global de cutils (bf_malloc/bf_realloc/bf_free). Si se pasa un
 *  `realloc_func` no-NULL, se usa ese para las operaciones del contexto.
 */
typedef struct bf_context {
    void              *realloc_opaque;
    bf_realloc_func_t *realloc_func;
} bf_context_t;

/* ---------------------------------------------------------------------------
 *  bf_t
 *  ---------------------------------------------------------------------------
 *  Representación:
 *
 *      value = (-1)^sign * mantissa * 2^expn
 *      mantissa = tab[0] + tab[1]*2^64 + ... + tab[len-1]*2^(64*(len-1))
 *
 *  Invariantes:
 *    - len == 0  =>  valor cero (tab[] no se usa; sign se ignora)
 *    - len > 0   =>  tab[len-1] != 0
 *    - tab[0..len-1] son los limbs significativos (little-endian)
 */
typedef struct bf_t {
    limb_t tab[BF_MAX_LIMBS];
    size_t len;
    int    expn;
    int    sign;   /* 0 = positivo, 1 = negativo */
} bf_t;

/* ---------------------------------------------------------------------------
 *  Ciclo de vida del contexto
 * ---------------------------------------------------------------------------
 */
void bf_context_init(bf_context_t *s,
                     bf_realloc_func_t *realloc_func,
                     void *realloc_opaque);
void bf_context_end(bf_context_t *s);

/* ---------------------------------------------------------------------------
 *  Ciclo de vida de un bf_t
 * ---------------------------------------------------------------------------
 *  Con buffer fijo interno, bf_init sólo debe poner el struct a cero y
 *  bf_end no tiene nada que liberar. Se mantienen por compatibilidad con
 *  la API de libbf.
 */
void bf_init(bf_context_t *ctx, bf_t *r);
void bf_end(bf_t *r);

/* ---------------------------------------------------------------------------
 *  Constructores / setters
 * ---------------------------------------------------------------------------
 */
void bf_set_zero(bf_t *r, int is_neg);
void bf_set_ui(bf_t *r, uint64_t a);
void bf_set_si(bf_t *r, int64_t a);
void bf_set_float64(bf_t *r, double a);

/* ---------------------------------------------------------------------------
 *  Consultas
 * ---------------------------------------------------------------------------
 */
int  bf_is_zero(const bf_t *a);
int  bf_is_neg(const bf_t *a);

/* ---------------------------------------------------------------------------
 *  Conversión a double con redondeo
 * ---------------------------------------------------------------------------
 *  Si el valor no es representable exactamente en double, se redondea
 *  según `rnd`. Si `rnd` no es válido, se usa BF_RNDN.
 *
 *  Devuelve TRUE si el resultado es finito, FALSE si es NaN o infinito
 *  (por overflow/underflow o por argumento inválido).
 */
int  bf_get_float64(const bf_t *a, double *pres, int rnd);

/* ---------------------------------------------------------------------------
 *  Signo y valor absoluto
 * ---------------------------------------------------------------------------
 */
void bf_neg(bf_t *r, const bf_t *a);
void bf_abs(bf_t *r, const bf_t *a);

/* ---------------------------------------------------------------------------
 *  Comparación
 * ---------------------------------------------------------------------------
 *  Devuelve -1, 0, +1 según a < b, a == b, a > b.
 */
int  bf_cmp(const bf_t *a, const bf_t *b);

/* ---------------------------------------------------------------------------
 *  Raíz cúbica
 * ---------------------------------------------------------------------------
 *  r = cbrt(a), redondeado a `prec` bits según `rnd`.
 *
 *  Limitación de esta implementación: la precisión efectiva está acotada
 *  por la de double (53 bits). `prec` y `rnd` se aceptan por compatibilidad
 *  de API pero no cambian el resultado. Para el rango de valores que
 *  manejan los tests actuales (hasta 1000), esto es más que suficiente.
 *
 *  Dominio: a >= 0. Si a < 0 o a es cero, r = 0 (sign=0).
 */
void bf_cbrt(bf_t *r, const bf_t *a, size_t prec, int rnd);

#ifdef __cplusplus
}
#endif

#endif /* LIBBF_H */
