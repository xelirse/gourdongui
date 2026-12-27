/* ============================================================================
 *  src/api.h
 *  ---------------------------------------------------------------------------
 *  Cabecera interna de la API pública de primecount_gui.
 *
 *  - Define la representación concreta de `struct pcgui_session` (que en
 *    include/primecount_gui.h es un tipo opaco).
 *  - Declara helpers internos compartidos entre api.c y otros módulos
 *    (core/gourdon.c, tests, GUI).
 *
 *  No se instala con `make install`; es solo para uso interno del proyecto.
 * ============================================================================
 */

#ifndef PCGUI_API_H
#define PCGUI_API_H

#include "primecount_gui.h"

#include <gmp.h>

#ifdef __cplusplus
extern "C" {
#endif

/* ---------------------------------------------------------------------------
 *  Representación interna de pcgui_session
 * ---------------------------------------------------------------------------
 *  Pública solo a nivel de proyecto. Los campos son estables mientras
 *  PCGUI_SESSION_FORMAT_VERSION no cambie.
 */
struct pcgui_session {
    char          x[64];       /* decimal, "" si no se ha fijado.
                                * máx. 47 dígitos + NUL. */
    double        progress;    /* 0.0 <= progress <= 1.0 */

    /* Checkpoints del algoritmo de Gourdon */
    int           phase;       /* 1=A, 2=B, 3=C, 4=D (ver core/gourdon.c) */
    unsigned long idx;         /* índice dentro de la fase actual */

    /* Versión del esquema JSON con la que se cargó/creó esta sesión */
    int           format_version;
};

/* Versión actual del esquema JSON de sesiones.
 * Incrementar si se cambia el formato de manera incompatible. */
#define PCGUI_SESSION_FORMAT_VERSION 1

/* ---------------------------------------------------------------------------
 *  Helpers internos
 * ---------------------------------------------------------------------------
 */

/* Valida `x_decimal` con pcgui_validate_x_str() y, si es válida, la
 * convierte a mpz_t. El llamador debe haber inicializado `out`. */
pcgui_status pcgui_parse_x(const char *x_decimal, mpz_t out);

/* Devuelve el x de la sesión como mpz_t. Falla con PCGUI_ERR_RANGE si
 * la sesión no tiene x fijada (cadena vacía). */
pcgui_status pcgui_session_get_x_mpz(const pcgui_session *s, mpz_t out);

/* Comprueba la consistencia interna de la sesión: x válido (si no está
 * vacío), progress en [0,1], phase en [1,4]. Devuelve PCGUI_OK si todo
 * está bien. */
pcgui_status pcgui_session_validate(const pcgui_session *s);

#ifdef __cplusplus
}
#endif

#endif /* PCGUI_API_H */
