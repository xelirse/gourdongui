/* ============================================================================
 *  primecount_gui — API pública
 *  ---------------------------------------------------------------------------
 *  Interfaz de alto nivel para:
 *    - conteo de primos pi(x) con el algoritmo de Gourdon y BigInt (GMP),
 *    - gestión de sesiones persistentes (JSON),
 *    - utilidades de versión y límites.
 *
 *  No expone detalles de SDL2 ni de la GUI. Es seguro incluirla desde
 *  cualquier módulo (GUI, tests, CLI alternativo, etc.).
 * ============================================================================
 */

#ifndef PRIMECOUNT_GUI_H
#define PRIMECOUNT_GUI_H

#include <gmp.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/* ---------------------------------------------------------------------------
 *  Versión
 * ---------------------------------------------------------------------------
 */
#define PCGUI_VERSION_MAJOR 0
#define PCGUI_VERSION_MINOR 1
#define PCGUI_VERSION_PATCH 0
#define PCGUI_VERSION_STRING "0.1.0"

/* Devuelve la cadena de versión (p.ej. "0.1.0"). */
const char *pcgui_version_string(void);

/* ---------------------------------------------------------------------------
 *  Límites
 * ---------------------------------------------------------------------------
 *  El algoritmo de Gourdon con BigInt está pensado para valores de x que
 *  caben en PCGUI_MAX_DECIMAL_DIGITS dígitos decimales (47 según requisito).
 *  Por debajo de 1 no tiene sentido; por encima, el coste es prohibitivo.
 */
#define PCGUI_MAX_DECIMAL_DIGITS 47
#define PCGUI_MIN_DECIMAL_DIGITS 1

/* ---------------------------------------------------------------------------
 *  Códigos de retorno
 * ---------------------------------------------------------------------------
 *  Todos los errores son < 0. PCGUI_OK == 0.
 */
typedef enum {
    PCGUI_OK                  =  0,   /* éxito                               */
    PCGUI_ERR_PARSE           = -1,   /* cadena decimal inválida             */
    PCGUI_ERR_RANGE           = -2,   /* fuera de [1, 10^47)                 */
    PCGUI_ERR_IO              = -3,   /* error de fichero / E/S              */
    PCGUI_ERR_MEMORY          = -4,   /* fallo de asignación                 */
    PCGUI_ERR_CANCELLED       = -5,   /* cancelado por el usuario            */
    PCGUI_ERR_NOT_IMPLEMENTED = -6,   /* funcionalidad aún no disponible     */
    PCGUI_ERR_INTERNAL        = -99   /* error inesperado                    */
} pcgui_status;

/* ---------------------------------------------------------------------------
 *  Callbacks de progreso y cancelación
 * ---------------------------------------------------------------------------
 *  progress : se invoca periódicamente con 0.0 <= p <= 1.0.
 *  cancel   : se invoca periódicamente; devolver true aborta el cálculo.
 *  Ambos reciben un puntero opaco (user_data) que el llamador gestiona.
 */
typedef void (*pcgui_progress_fn)(double progress, void *user_data);
typedef bool (*pcgui_cancel_fn)(void *user_data);

/* ---------------------------------------------------------------------------
 *  Conteo de primos  pi(x)  —  algoritmo de Gourdon con BigInt
 * ---------------------------------------------------------------------------
 *  pcgui_pi():
 *      Calcula pi(x) y escribe el resultado en `result` (ya inicializado
 *      por el llamador con mpz_init). `x` debe cumplir
 *          1 <= x < 10^PCGUI_MAX_DECIMAL_DIGITS.
 *
 *      `progress` y `cancel` pueden ser NULL si no se necesitan.
 *      Es seguro llamar a esta función desde un hilo secundario; la GUI
 *      lo hace así para poder pausar/reanudar sin bloquear el bucle de
 *      eventos.
 *
 *  pcgui_pi_str():
 *      Variante cómoda que acepta la x como cadena decimal y devuelve el
 *      resultado como cadena en `result_buf` (hasta `result_buf_len-1`
 *      caracteres + NUL). Devuelve PCGUI_ERR_RANGE si la cadena no cabe
 *      o si el valor está fuera de rango.
 */
pcgui_status pcgui_pi(const mpz_t x,
                      mpz_t result,
                      pcgui_progress_fn progress,
                      void *progress_ud,
                      pcgui_cancel_fn cancel,
                      void *cancel_ud);

pcgui_status pcgui_pi_str(const char *x_decimal,
                          char *result_buf,
                          size_t result_buf_len,
                          pcgui_progress_fn progress,
                          void *progress_ud,
                          pcgui_cancel_fn cancel,
                          void *cancel_ud);

/* ---------------------------------------------------------------------------
 *  Sesiones  (guardar / cargar estado del cálculo)
 * ---------------------------------------------------------------------------
 *  Una sesión encapsula:
 *      - la x objetivo (cadena decimal),
 *      - el progreso actual (0.0 – 1.0),
 *      - los checkpoints internos del algoritmo de Gourdon.
 *
 *  El formato de disco es JSON (vía cJSON). La ruta es arbitraria; el
 *  directorio por defecto sugerido por la GUI es "sessions/".
 */
typedef struct pcgui_session pcgui_session;

/* Crea una sesión vacía (x = "0", progreso = 0.0). Devuelve NULL si
 * falla la reserva de memoria. */
pcgui_session *pcgui_session_create(void);

/* Libera todos los recursos de la sesión. NULL es no-op. */
void           pcgui_session_destroy(pcgui_session *s);

/* Carga una sesión desde disco. Si el fichero no existe, devuelve
 * PCGUI_ERR_IO. Si el JSON es inválido, PCGUI_ERR_PARSE. */
pcgui_status   pcgui_session_load(pcgui_session *s, const char *path);

/* Guarda la sesión en disco (sobrescribe). Devuelve PCGUI_ERR_IO si
 * no se puede abrir/cerrar el fichero. */
pcgui_status   pcgui_session_save(const pcgui_session *s, const char *path);

/* Accesores. Las cadenas devueltas son propiedad de la sesión y válidas
 * hasta la próxima modificación / destrucción. */
const char    *pcgui_session_get_x(const pcgui_session *s);
pcgui_status   pcgui_session_set_x(pcgui_session *s, const char *x_decimal);
double         pcgui_session_get_progress(const pcgui_session *s);
void           pcgui_session_set_progress(pcgui_session *s, double p);

/* ---------------------------------------------------------------------------
 *  Utilidades de validación
 * ---------------------------------------------------------------------------
 *  pcgui_validate_x_str():
 *      Comprueba que `x_decimal` es una cadena decimal no vacía, sin signo,
 *      sin espacios, sin ceros a la izquierda (salvo "0" no permitido:
 *      x debe ser >= 1), y con longitud <= PCGUI_MAX_DECIMAL_DIGITS.
 *
 *      Devuelve PCGUI_OK o un código de error apropiado.
 */
pcgui_status pcgui_validate_x_str(const char *x_decimal);

#ifdef __cplusplus
}
#endif

#endif /* PRIMECOUNT_GUI_H */
