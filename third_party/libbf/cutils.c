/* ============================================================================
 *  third_party/libbf/cutils.c
 *  ---------------------------------------------------------------------------
 *  Implementación de las utilidades de cutils.h:
 *
 *    - bf_set_realloc_func / bf_realloc / bf_free   (capa de memoria)
 *    - dbg_printf (solo con -DBF_DEBUG)
 *    - bf_hex_dump
 *
 *  Nota: si más adelante integras el libbf.c upstream y este ya define
 *  bf_set_realloc_func / bf_realloc / bf_free, elimina esas tres funciones
 *  de este archivo (deja solo dbg_printf y bf_hex_dump) para evitar
 *  símbolos duplicados en el enlazado.
 * ============================================================================
 */

#include "cutils.h"

/* ============================================================================
 *  Capa de memoria
 * ============================================================================
 */

static bf_realloc_func_t *g_realloc_func   = NULL;
static void              *g_realloc_opaque = NULL;

void bf_set_realloc_func(bf_realloc_func_t *realloc_func, void *opaque)
{
    g_realloc_func   = realloc_func;
    g_realloc_opaque = opaque;
}

void *bf_realloc(void *ptr, size_t size)
{
    if (g_realloc_func)
        return g_realloc_func(g_realloc_opaque, ptr, size);

    /* Comportamiento por defecto: realloc/free estándar.
     * La convención size==0 => free+NULL es la misma que usa cJSON
     * y simplifica la escritura de los callers. */
    if (size == 0) {
        free(ptr);
        return NULL;
    }
    return realloc(ptr, size);
}

void bf_free(void *ptr)
{
    if (g_realloc_func)
        g_realloc_func(g_realloc_opaque, ptr, 0);
    else
        free(ptr);
}

/* ============================================================================
 *  Debug
 * ============================================================================
 */

#ifdef BF_DEBUG

void dbg_printf(const char *fmt, ...)
{
    va_list ap;
    va_start(ap, fmt);
    vfprintf(stderr, fmt, ap);
    va_end(ap);
    fflush(stderr);
}

#endif /* BF_DEBUG */

void bf_hex_dump(const void *buf, size_t len)
{
    const unsigned char *p = (const unsigned char *)buf;
    size_t i;

    for (i = 0; i < len; ++i) {
        if ((i & 0x0F) == 0)
            fprintf(stderr, "%04zx: ", i);
        fprintf(stderr, "%02x ", p[i]);
        if ((i & 0x0F) == 0x0F || i + 1 == len)
            fputc('\n', stderr);
    }
}
