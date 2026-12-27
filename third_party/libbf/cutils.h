/* ============================================================================
 *  third_party/libbf/cutils.h
 *  ---------------------------------------------------------------------------
 *  Utilidades de bajo nivel para libbf (bigfloat).
 *
 *  Contenido:
 *    - Tipos básicos (BOOL, TRUE, FALSE).
 *    - Macros de compilador (likely/unlikely, force_inline, countof, ...).
 *    - Capa de asignación de memoria (bf_realloc / bf_free / bf_malloc) con
 *      hook configurable vía bf_set_realloc_func().
 *    - Debug helpers (dbg_printf condicional, bf_hex_dump).
 *    - Helpers de lectura/escritura little-endian y alineación.
 *
 *  Licencia: MIT (misma que el resto del proyecto).
 * ============================================================================
 */

#ifndef CUTILS_H
#define CUTILS_H

#include <stddef.h>
#include <stdint.h>
#include <stdlib.h>
#include <stdio.h>
#include <string.h>
#include <stdarg.h>
#include <inttypes.h>
#include <assert.h>

#ifdef __cplusplus
extern "C" {
#endif

/* ============================================================================
 *  Tipos básicos
 * ============================================================================
 */

typedef int BOOL;
#ifndef TRUE
#define TRUE  1
#endif
#ifndef FALSE
#define FALSE 0
#endif

/* ============================================================================
 *  Macros de compilador
 * ============================================================================
 */

#ifndef countof
#define countof(x) (sizeof(x) / sizeof((x)[0]))
#endif

#if defined(__GNUC__) || defined(__clang__)
#  define likely(x)       __builtin_expect(!!(x), 1)
#  define unlikely(x)     __builtin_expect(!!(x), 0)
#  define force_inline    inline __attribute__((always_inline))
#  define no_inline       __attribute__((noinline))
#  define unreachable()   __builtin_unreachable()
#else
#  define likely(x)       (x)
#  define unlikely(x)     (x)
#  define force_inline    inline
#  define no_inline
#  define unreachable()   ((void)0)
#endif

/* ============================================================================
 *  Capa de memoria
 * ============================================================================
 *
 *  El hook de realloc tiene la misma firma que realloc() de libc, más un
 *  puntero opaco. Se usa así:
 *
 *      void *my_alloc(void *opaque, void *ptr, size_t size) {
 *          MyPool *p = (MyPool *)opaque;
 *          return my_pool_realloc(p, ptr, size);
 *      }
 *      bf_set_realloc_func(my_alloc, &my_pool);
 *
 *  Si size == 0, la convención es liberar ptr y devolver NULL.
 *  Si no se instala hook, se usa realloc/free estándar.
 */

typedef void *bf_realloc_func_t(void *opaque, void *ptr, size_t size);

void  bf_set_realloc_func(bf_realloc_func_t *realloc_func, void *opaque);
void *bf_realloc(void *ptr, size_t size);
void  bf_free(void *ptr);

static inline void *bf_malloc(size_t size)
{
    return bf_realloc(NULL, size);
}

/* ============================================================================
 *  Debug
 * ============================================================================
 *
 *  dbg_printf() solo emite si se compila con -DBF_DEBUG. Si no, es un no-op
 *  inline que el compilador elimina por completo.
 */

#ifdef BF_DEBUG
void dbg_printf(const char *fmt, ...);
#else
static inline void dbg_printf(const char *fmt, ...)
{
    (void)fmt;
}
#endif

/* Volcado hexadecimal a stderr (útil en depuración de bigfloats). */
void bf_hex_dump(const void *buf, size_t len);

/* ============================================================================
 *  Helpers little-endian
 * ============================================================================
 *
 *  No dependen de la endianness del host: siempre interpretan/producen
 *  bytes en orden little-endian (LSB primero).
 */

static inline uint16_t bf_get_u16(const uint8_t *b)
{
    return (uint16_t)((uint16_t)b[0] | ((uint16_t)b[1] << 8));
}

static inline uint32_t bf_get_u32(const uint8_t *b)
{
    return  (uint32_t)b[0]
         | ((uint32_t)b[1] <<  8)
         | ((uint32_t)b[2] << 16)
         | ((uint32_t)b[3] << 24);
}

static inline uint64_t bf_get_u64(const uint8_t *b)
{
    return  (uint64_t)b[0]
         | ((uint64_t)b[1] <<  8)
         | ((uint64_t)b[2] << 16)
         | ((uint64_t)b[3] << 24)
         | ((uint64_t)b[4] << 32)
         | ((uint64_t)b[5] << 40)
         | ((uint64_t)b[6] << 48)
         | ((uint64_t)b[7] << 56);
}

static inline void bf_put_u16(uint8_t *b, uint16_t v)
{
    b[0] = (uint8_t)(v);
    b[1] = (uint8_t)(v >> 8);
}

static inline void bf_put_u32(uint8_t *b, uint32_t v)
{
    b[0] = (uint8_t)(v);
    b[1] = (uint8_t)(v >>  8);
    b[2] = (uint8_t)(v >> 16);
    b[3] = (uint8_t)(v >> 24);
}

static inline void bf_put_u64(uint8_t *b, uint64_t v)
{
    b[0] = (uint8_t)(v);
    b[1] = (uint8_t)(v >>  8);
    b[2] = (uint8_t)(v >> 16);
    b[3] = (uint8_t)(v >> 24);
    b[4] = (uint8_t)(v >> 32);
    b[5] = (uint8_t)(v >> 40);
    b[6] = (uint8_t)(v >> 48);
    b[7] = (uint8_t)(v >> 56);
}

/* ============================================================================
 *  Miscelánea
 * ============================================================================
 */

/* Redondea x hacia arriba al siguiente múltiplo de a (a debe ser potencia
 * de 2). */
static inline size_t bf_align_up(size_t x, size_t a)
{
    return (x + a - 1) & ~(a - 1);
}

/* Intercambio genérico de dos valores del mismo tipo (usando un temporal
 * en el stack). Más limpio que un macro con XOR tricks. */
#define BF_SWAP(a, b)                                     \
    do {                                                  \
        __typeof__(a) _tmp_ = (a);                        \
        (a) = (b);                                        \
        (b) = _tmp_;                                      \
    } while (0)

#ifdef __cplusplus
}
#endif

#endif /* CUTILS_H */
