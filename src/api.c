/* ============================================================================
 *  src/api.c
 *  ---------------------------------------------------------------------------
 *  Implementación completa de la API pública de primecount_gui:
 *
 *    - pcgui_version_string()
 *    - pcgui_validate_x_str()
 *    - pcgui_session_*()           (serialización con cJSON)
 *    - pcgui_pi() / pcgui_pi_str() (integración con core/gourdon.c)
 *
 *  Dependencias:
 *    - GMP      (mpz_t)
 *    - cJSON    (sesiones JSON)
 *    - pthreads (pcgui_pi en hilo + polling de progreso/cancelación)
 *    - core/gourdon.h  (gourdon_pi_bigint)
 * ============================================================================
 */

#include "api.h"

#include "core/gourdon.h"
#include "cJSON.h"

#include <pthread.h>
#include <stdatomic.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

/* ============================================================================
 *  Versión
 * ============================================================================
 */

const char *pcgui_version_string(void)
{
    return PCGUI_VERSION_STRING;
}

/* ============================================================================
 *  Validación de cadenas decimales
 * ============================================================================
 */

pcgui_status pcgui_validate_x_str(const char *x_decimal)
{
    if (!x_decimal || !x_decimal[0])
        return PCGUI_ERR_PARSE;

    const size_t n = strlen(x_decimal);
    if (n > PCGUI_MAX_DECIMAL_DIGITS)
        return PCGUI_ERR_RANGE;

    /* Todos los caracteres deben ser dígitos ASCII. */
    for (size_t i = 0; i < n; ++i) {
        if (x_decimal[i] < '0' || x_decimal[i] > '9')
            return PCGUI_ERR_PARSE;
    }

    /* Rechazar x == 0 (cualquier combinación de ceros). */
    int all_zero = 1;
    for (size_t i = 0; i < n; ++i) {
        if (x_decimal[i] != '0') { all_zero = 0; break; }
    }
    if (all_zero)
        return PCGUI_ERR_RANGE;

    return PCGUI_OK;
}

pcgui_status pcgui_parse_x(const char *x_decimal, mpz_t out)
{
    pcgui_status st = pcgui_validate_x_str(x_decimal);
    if (st != PCGUI_OK) return st;

    if (mpz_set_str(out, x_decimal, 10) != 0)
        return PCGUI_ERR_PARSE;

    return PCGUI_OK;
}

/* ============================================================================
 *  Sesiones: creación / destrucción
 * ============================================================================
 */

pcgui_session *pcgui_session_create(void)
{
    pcgui_session *s = calloc(1, sizeof(*s));
    if (!s) return NULL;

    s->x[0]             = '\0';          /* sin x fijada */
    s->progress         = 0.0;
    s->phase            = 1;
    s->idx              = 0;
    s->format_version   = PCGUI_SESSION_FORMAT_VERSION;

    return s;
}

void pcgui_session_destroy(pcgui_session *s)
{
    /* free(NULL) es seguro en C. */
    free(s);
}

/* ============================================================================
 *  Sesiones: getters / setters
 * ============================================================================
 */

const char *pcgui_session_get_x(const pcgui_session *s)
{
    return s ? s->x : "";
}

pcgui_status pcgui_session_set_x(pcgui_session *s, const char *x_decimal)
{
    if (!s) return PCGUI_ERR_INTERNAL;

    pcgui_status st = pcgui_validate_x_str(x_decimal);
    if (st != PCGUI_OK) return st;

    strncpy(s->x, x_decimal, sizeof(s->x) - 1);
    s->x[sizeof(s->x) - 1] = '\0';
    return PCGUI_OK;
}

double pcgui_session_get_progress(const pcgui_session *s)
{
    return s ? s->progress : 0.0;
}

void pcgui_session_set_progress(pcgui_session *s, double p)
{
    if (!s) return;
    if (p < 0.0) p = 0.0;
    if (p > 1.0) p = 1.0;
    s->progress = p;
}

pcgui_status pcgui_session_get_x_mpz(const pcgui_session *s, mpz_t out)
{
    if (!s || !out) return PCGUI_ERR_INTERNAL;
    if (s->x[0] == '\0') return PCGUI_ERR_RANGE;

    if (mpz_set_str(out, s->x, 10) != 0)
        return PCGUI_ERR_PARSE;

    return PCGUI_OK;
}

pcgui_status pcgui_session_validate(const pcgui_session *s)
{
    if (!s) return PCGUI_ERR_INTERNAL;

    if (s->x[0] != '\0') {
        pcgui_status st = pcgui_validate_x_str(s->x);
        if (st != PCGUI_OK) return st;
    }

    if (s->progress < 0.0 || s->progress > 1.0)
        return PCGUI_ERR_INTERNAL;
    if (s->phase < 1 || s->phase > 4)
        return PCGUI_ERR_INTERNAL;

    return PCGUI_OK;
}

/* ============================================================================
 *  Sesiones: serialización JSON (cJSON)
 * ============================================================================
 *
 *  Formato de disco:
 *
 *    {
 *      "version": 1,
 *      "x": "1234567890",
 *      "progress": 0.75,
 *      "checkpoint": {
 *        "phase": 1,
 *        "idx": "0"
 *      }
 *    }
 *
 *  - "x" se guarda como cadena (47 dígitos no caben en double).
 *  - "idx" se guarda como cadena para no perder precisión si supera 2^53.
 *  - "progress" se guarda como número (double, suficiente precisión).
 *  - "checkpoint" es opcional; si falta, se deja como está.
 */

pcgui_status pcgui_session_save(const pcgui_session *s, const char *path)
{
    if (!s || !path) return PCGUI_ERR_INTERNAL;

    cJSON *root = cJSON_CreateObject();
    if (!root) return PCGUI_ERR_MEMORY;

    cJSON_AddNumberToObject(root, "version", s->format_version);
    cJSON_AddStringToObject(root, "x", s->x);
    cJSON_AddNumberToObject(root, "progress", s->progress);

    cJSON *cp = cJSON_CreateObject();
    if (cp) {
        cJSON_AddNumberToObject(cp, "phase", s->phase);
        char idx_buf[32];
        snprintf(idx_buf, sizeof(idx_buf), "%lu", s->idx);
        cJSON_AddStringToObject(cp, "idx", idx_buf);
        cJSON_AddItemToObject(root, "checkpoint", cp);
    }

    char *json = cJSON_Print(root);
    cJSON_Delete(root);
    if (!json) return PCGUI_ERR_MEMORY;

    FILE *f = fopen(path, "w");
    if (!f) {
        free(json);
        return PCGUI_ERR_IO;
    }

    size_t len = strlen(json);
    size_t written = fwrite(json, 1, len, f);
    fputc('\n', f);
    if (fclose(f) != 0)
        written = (size_t)-1;

    free(json);
    return (written == len) ? PCGUI_OK : PCGUI_ERR_IO;
}

pcgui_status pcgui_session_load(pcgui_session *s, const char *path)
{
    if (!s || !path) return PCGUI_ERR_INTERNAL;

    FILE *f = fopen(path, "r");
    if (!f) return PCGUI_ERR_IO;

    /* Sanity: rechazar archivos absurdamente grandes. */
    if (fseek(f, 0, SEEK_END) != 0) { fclose(f); return PCGUI_ERR_IO; }
    long sz = ftell(f);
    if (sz < 0 || sz > 1024 * 1024) { fclose(f); return PCGUI_ERR_IO; }
    rewind(f);

    char *buf = malloc((size_t)sz + 1);
    if (!buf) { fclose(f); return PCGUI_ERR_MEMORY; }

    size_t n = fread(buf, 1, (size_t)sz, f);
    fclose(f);
    buf[n] = '\0';

    cJSON *root = cJSON_Parse(buf);
    free(buf);
    if (!root) return PCGUI_ERR_PARSE;

    /* version (tolerante: aceptamos cualquier valor numérico >= 0) */
    cJSON *jver = cJSON_GetObjectItemCaseSensitive(root, "version");
    if (jver && cJSON_IsNumber(jver) && jver->valuedouble > 0)
        s->format_version = (int)jver->valuedouble;

    /* x: solo se sobrescribe si es válido; si no, se conserva el actual. */
    cJSON *jx = cJSON_GetObjectItemCaseSensitive(root, "x");
    if (jx && cJSON_IsString(jx) && jx->valuestring) {
        if (pcgui_validate_x_str(jx->valuestring) == PCGUI_OK) {
            strncpy(s->x, jx->valuestring, sizeof(s->x) - 1);
            s->x[sizeof(s->x) - 1] = '\0';
        }
    }

    /* progress: clamp a [0,1]. */
    cJSON *jp = cJSON_GetObjectItemCaseSensitive(root, "progress");
    if (jp && cJSON_IsNumber(jp)) {
        double p = jp->valuedouble;
        if (p < 0.0) p = 0.0;
        if (p > 1.0) p = 1.0;
        s->progress = p;
    }

    /* checkpoint (opcional). Acepta idx como string o como número. */
    cJSON *jcp = cJSON_GetObjectItemCaseSensitive(root, "checkpoint");
    if (jcp && cJSON_IsObject(jcp)) {
        cJSON *jphase = cJSON_GetObjectItemCaseSensitive(jcp, "phase");
        if (jphase && cJSON_IsNumber(jphase)) {
            int ph = (int)jphase->valuedouble;
            if (ph >= 1 && ph <= 4) s->phase = ph;
        }
        cJSON *jidx = cJSON_GetObjectItemCaseSensitive(jcp, "idx");
        if (jidx) {
            if (cJSON_IsString(jidx) && jidx->valuestring) {
                s->idx = strtoul(jidx->valuestring, NULL, 10);
            } else if (cJSON_IsNumber(jidx)) {
                s->idx = (unsigned long)jidx->valuedouble;
            }
        }
    }

    cJSON_Delete(root);
    return PCGUI_OK;
}

/* ============================================================================
 *  Conteo de primos: pcgui_pi / pcgui_pi_str
 * ============================================================================
 *
 *  Estrategia:
 *
 *   1. Validación de rango (x >= 1 y <= 47 dígitos).
 *   2. Fast-path: si no hay callbacks, se invoca gourdon_pi_bigint de
 *      forma síncrona (sin hilo, sin polling).
 *   3. Path con callbacks: se lanza gourdon en un hilo, y el hilo
 *      principal hace polling cada 50 ms sobre:
 *          - *progress  -> dispara progress_cb cuando cambia
 *          - cancel_cb  -> si devuelve true, se señala running=false
 *                          y se espera a que gourdon termine
 *          - *done      -> flag que el hilo pone al salir
 *
 *  Nota sobre cancelación: `gourdon_pi_bigint` consulta `atomic_load(running)`
 *  en su bucle principal. Al poner `running=false` la cancelación es
 *  cooperativa: gourdon termina su iteración actual y sale.
 * ============================================================================
 */

typedef struct {
    mpz_srcptr    x;         /* const mpz_t */
    mpz_ptr       result;    /* mpz_t */
    double       *progress;
    atomic_bool  *paused;
    atomic_bool  *running;
    atomic_bool  *done;
} gourdon_ctx;

static void *gourdon_thread_fn(void *arg)
{
    gourdon_ctx *ctx = (gourdon_ctx *)arg;
    gourdon_pi_bigint(ctx->x, ctx->result,
                      ctx->progress,
                      ctx->paused,
                      ctx->running);
    atomic_store(ctx->done, true);
    return NULL;
}

/* Comprueba que x esté en [1, 10^47). */
static pcgui_status check_x_range(const mpz_t x)
{
    if (mpz_cmp_ui(x, 1) < 0)
        return PCGUI_ERR_RANGE;

    /* Longitud decimal exacta (evita los off-by-one de mpz_sizeinbase). */
    char *s = mpz_get_str(NULL, 10, x);
    if (!s) return PCGUI_ERR_MEMORY;
    size_t len = strlen(s);
    free(s);

    if (len > PCGUI_MAX_DECIMAL_DIGITS)
        return PCGUI_ERR_RANGE;

    return PCGUI_OK;
}

pcgui_status pcgui_pi(const mpz_t x,
                      mpz_t result,
                      pcgui_progress_fn progress_cb, void *progress_ud,
                      pcgui_cancel_fn   cancel_cb,   void *cancel_ud)
{
    pcgui_status st = check_x_range(x);
    if (st != PCGUI_OK) return st;

    /* ---------------------------------------------------------------- */
    /* Fast-path: sin callbacks -> síncrono                              */
    /* ---------------------------------------------------------------- */
    if (!progress_cb && !cancel_cb) {
        atomic_bool paused  = false;
        atomic_bool running = true;
        double      prog    = 0.0;
        gourdon_pi_bigint(x, result, &prog, &paused, &running);
        return PCGUI_OK;
    }

    /* ---------------------------------------------------------------- */
    /* Path con callbacks: hilo + polling                                */
    /* ---------------------------------------------------------------- */
    atomic_bool paused  = false;
    atomic_bool running = true;
    atomic_bool done    = false;
    double      prog    = 0.0;

    gourdon_ctx ctx = {
        .x        = x,
        .result   = result,
        .progress = &prog,
        .paused   = &paused,
        .running  = &running,
        .done     = &done,
    };

    pthread_t tid;
    if (pthread_create(&tid, NULL, gourdon_thread_fn, &ctx) != 0)
        return PCGUI_ERR_INTERNAL;

    if (progress_cb) progress_cb(0.0, progress_ud);

    double last_reported = 0.0;
    const struct timespec sleep_50ms = { 0, 50 * 1000 * 1000 };

    while (!atomic_load(&done)) {
        double p = prog;
        if (p > last_reported && p <= 1.0) {
            last_reported = p;
            if (progress_cb) progress_cb(p, progress_ud);
        }

        if (cancel_cb && cancel_cb(cancel_ud)) {
            atomic_store(&running, false);
            atomic_store(&paused,  false);
            pthread_join(tid, NULL);
            return PCGUI_ERR_CANCELLED;
        }

        nanosleep(&sleep_50ms, NULL);
    }

    pthread_join(tid, NULL);
    if (progress_cb) progress_cb(1.0, progress_ud);
    return PCGUI_OK;
}

pcgui_status pcgui_pi_str(const char *x_decimal,
                          char *result_buf, size_t result_buf_len,
                          pcgui_progress_fn progress_cb, void *progress_ud,
                          pcgui_cancel_fn   cancel_cb,   void *cancel_ud)
{
    if (!result_buf || result_buf_len == 0)
        return PCGUI_ERR_INTERNAL;

    pcgui_status st = pcgui_validate_x_str(x_decimal);
    if (st != PCGUI_OK) return st;

    mpz_t x, result;
    mpz_init_set_str(x, x_decimal, 10);
    mpz_init(result);

    st = pcgui_pi(x, result,
                  progress_cb, progress_ud,
                  cancel_cb,   cancel_ud);

    if (st == PCGUI_OK) {
        /* Serializar a un buffer temporal para medir longitud exacta. */
        char *tmp = mpz_get_str(NULL, 10, result);
        if (!tmp) {
            st = PCGUI_ERR_MEMORY;
        } else {
            size_t needed = strlen(tmp) + 1;
            if (needed > result_buf_len) {
                st = PCGUI_ERR_RANGE;
                result_buf[0] = '\0';
            } else {
                memcpy(result_buf, tmp, needed);
            }
            free(tmp);
        }
    }

    mpz_clear(x);
    mpz_clear(result);
    return st;
}
