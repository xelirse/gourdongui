/* ============================================================================
 *  tests/test_session.c
 *  ---------------------------------------------------------------------------
 *  Tests de la API pública de sesiones (pcgui_session_*) y del validador
 *  de x (pcgui_validate_x_str), declarados en include/primecount_gui.h.
 *
 *  Requisitos para enlazar:
 *    - src/api.c debe implementar (aunque sea con stubs) los símbolos
 *      declarados en include/primecount_gui.h:
 *        pcgui_version_string, pcgui_validate_x_str,
 *        pcgui_session_create, pcgui_session_destroy,
 *        pcgui_session_load,   pcgui_session_save,
 *        pcgui_session_get_x,  pcgui_session_set_x,
 *        pcgui_session_get_progress, pcgui_session_set_progress
 *      (pcgui_pi / pcgui_pi_str no se usan aquí, pero pueden estar
 *       declarados igualmente; no importa si no están implementados).
 *
 *  Ejecución:
 *      make test
 *  o bien:
 *      make build/bin/test_session.test
 *      ./build/bin/test_session.test
 * ============================================================================
 */

#include "primecount_gui.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <errno.h>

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
 *  Helpers
 * ---------------------------------------------------------------------------
 */

/* Crea un archivo temporal único y devuelve su ruta en `buf`.
 * El archivo queda creado (vacío) en disco. */
static int make_temp_path(char *buf, size_t buflen) {
    if (buflen < 32) return -1;
    snprintf(buf, buflen, "/tmp/pcgui_test_XXXXXX");
    int fd = mkstemp(buf);
    if (fd < 0) {
        fprintf(stderr, "    mkstemp(%s): %s\n", buf, strerror(errno));
        return -1;
    }
    close(fd);
    return 0;
}

/* Lee un archivo entero a memoria. Devuelve NULL si falla.
 * El buffer debe liberarse con free(). */
static char *slurp(const char *path) {
    FILE *f = fopen(path, "rb");
    if (!f) return NULL;
    fseek(f, 0, SEEK_END);
    long sz = ftell(f);
    fseek(f, 0, SEEK_SET);
    char *buf = malloc((size_t)sz + 1);
    if (!buf) { fclose(f); return NULL; }
    size_t n = fread(buf, 1, (size_t)sz, f);
    buf[n] = '\0';
    fclose(f);
    return buf;
}

/* ---------------------------------------------------------------------------
 *  Tests
 * ---------------------------------------------------------------------------
 */

/* create/destroy básicos */
static int test_session_create_destroy(void) {
    pcgui_session *s = pcgui_session_create();
    CHECK(s != NULL);
    pcgui_session_destroy(s);
    pcgui_session_destroy(NULL);   /* debe ser no-op */
    return 0;
}

/* valores por defecto de una sesión recién creada */
static int test_session_defaults(void) {
    pcgui_session *s = pcgui_session_create();
    CHECK(s != NULL);

    const char *x = pcgui_session_get_x(s);
    CHECK(x != NULL);
    /* Aceptamos "0" o "" como valor por defecto. Si la implementación
     * elige otra cosa, este CHECK avisará de que hay que alinear el
     * contrato. */
    CHECK(strcmp(x, "0") == 0 || strcmp(x, "") == 0);

    CHECK(pcgui_session_get_progress(s) == 0.0);

    pcgui_session_destroy(s);
    return 0;
}

/* set/get de x válidos */
static int test_session_set_get_x_valid(void) {
    pcgui_session *s = pcgui_session_create();
    CHECK(s != NULL);

    CHECK(pcgui_session_set_x(s, "1") == PCGUI_OK);
    CHECK(strcmp(pcgui_session_get_x(s), "1") == 0);

    CHECK(pcgui_session_set_x(s, "1234567890") == PCGUI_OK);
    CHECK(strcmp(pcgui_session_get_x(s), "1234567890") == 0);

    /* 47 dígitos exactos: debe aceptarse */
    char s47[48];
    memset(s47, '7', 47);
    s47[47] = '\0';
    CHECK(pcgui_session_set_x(s, s47) == PCGUI_OK);
    CHECK(strcmp(pcgui_session_get_x(s), s47) == 0);

    pcgui_session_destroy(s);
    return 0;
}

/* set_x debe rechazar entradas inválidas */
static int test_session_set_x_invalid(void) {
    pcgui_session *s = pcgui_session_create();
    CHECK(s != NULL);

    CHECK(pcgui_session_set_x(s, NULL)   == PCGUI_ERR_PARSE);
    CHECK(pcgui_session_set_x(s, "")     == PCGUI_ERR_PARSE);
    CHECK(pcgui_session_set_x(s, "abc")  == PCGUI_ERR_PARSE);
    CHECK(pcgui_session_set_x(s, "12a")  == PCGUI_ERR_PARSE);
    CHECK(pcgui_session_set_x(s, "-5")   == PCGUI_ERR_PARSE);
    CHECK(pcgui_session_set_x(s, " 1")   == PCGUI_ERR_PARSE);
    CHECK(pcgui_session_set_x(s, "1 ")   == PCGUI_ERR_PARSE);
    CHECK(pcgui_session_set_x(s, "0")    == PCGUI_ERR_RANGE);

    /* 48 dígitos → fuera de rango */
    char s48[49];
    memset(s48, '9', 48);
    s48[48] = '\0';
    CHECK(pcgui_session_set_x(s, s48) == PCGUI_ERR_RANGE);

    pcgui_session_destroy(s);
    return 0;
}

/* progreso: roundtrip y clamping */
static int test_session_progress(void) {
    pcgui_session *s = pcgui_session_create();
    CHECK(s != NULL);

    pcgui_session_set_progress(s, 0.0);
    CHECK(pcgui_session_get_progress(s) == 0.0);

    pcgui_session_set_progress(s, 0.5);
    CHECK(pcgui_session_get_progress(s) == 0.5);

    pcgui_session_set_progress(s, 1.0);
    CHECK(pcgui_session_get_progress(s) == 1.0);

    /* Valores fuera de [0,1]: la implementación puede clampear o
     * rechazar. Aceptamos que el getter devuelva algo dentro de [0,1]. */
    pcgui_session_set_progress(s, -0.5);
    double p = pcgui_session_get_progress(s);
    CHECK(p >= 0.0 && p <= 1.0);

    pcgui_session_set_progress(s, 2.0);
    p = pcgui_session_get_progress(s);
    CHECK(p >= 0.0 && p <= 1.0);

    pcgui_session_destroy(s);
    return 0;
}

/* save → load roundtrip */
static int test_session_save_load_roundtrip(void) {
    char path[64];
    CHECK(make_temp_path(path, sizeof(path)) == 0);
    unlink(path);   /* save debe crear el archivo */

    const char *xval = "123456789012345678901234567890"
                       "12345678901234567"; /* 47 dígitos */

    pcgui_session *s1 = pcgui_session_create();
    CHECK(s1 != NULL);
    CHECK(pcgui_session_set_x(s1, xval) == PCGUI_OK);
    pcgui_session_set_progress(s1, 0.75);

    CHECK(pcgui_session_save(s1, path) == PCGUI_OK);

    /* Verificar que el archivo existe y no está vacío */
    FILE *f = fopen(path, "rb");
    CHECK(f != NULL);
    fseek(f, 0, SEEK_END);
    long sz = ftell(f);
    fclose(f);
    CHECK(sz > 0);

    pcgui_session *s2 = pcgui_session_create();
    CHECK(s2 != NULL);
    CHECK(pcgui_session_load(s2, path) == PCGUI_OK);

    CHECK(strcmp(pcgui_session_get_x(s2), xval) == 0);
    CHECK(pcgui_session_get_progress(s2) == 0.75);

    unlink(path);
    pcgui_session_destroy(s1);
    pcgui_session_destroy(s2);
    return 0;
}

/* load de archivo inexistente → PCGUI_ERR_IO */
static int test_session_load_nonexistent(void) {
    pcgui_session *s = pcgui_session_create();
    CHECK(s != NULL);
    CHECK(pcgui_session_load(s, "/tmp/pcgui_definitely_not_here_42") ==
          PCGUI_ERR_IO);
    pcgui_session_destroy(s);
    return 0;
}

/* load de JSON inválido → PCGUI_ERR_PARSE */
static int test_session_load_invalid_json(void) {
    char path[64];
    CHECK(make_temp_path(path, sizeof(path)) == 0);

    FILE *f = fopen(path, "wb");
    CHECK(f != NULL);
    fputs("{ this is definitely not valid json", f);
    fclose(f);

    pcgui_session *s = pcgui_session_create();
    CHECK(s != NULL);
    CHECK(pcgui_session_load(s, path) == PCGUI_ERR_PARSE);

    unlink(path);
    pcgui_session_destroy(s);
    return 0;
}

/* save dos veces → la segunda sobrescribe */
static int test_session_save_overwrites(void) {
    char path[64];
    CHECK(make_temp_path(path, sizeof(path)) == 0);
    unlink(path);

    pcgui_session *s = pcgui_session_create();
    CHECK(s != NULL);

    CHECK(pcgui_session_set_x(s, "100") == PCGUI_OK);
    pcgui_session_set_progress(s, 0.25);
    CHECK(pcgui_session_save(s, path) == PCGUI_OK);

    CHECK(pcgui_session_set_x(s, "200") == PCGUI_OK);
    pcgui_session_set_progress(s, 0.5);
    CHECK(pcgui_session_save(s, path) == PCGUI_OK);

    pcgui_session *s2 = pcgui_session_create();
    CHECK(s2 != NULL);
    CHECK(pcgui_session_load(s2, path) == PCGUI_OK);
    CHECK(strcmp(pcgui_session_get_x(s2), "200") == 0);
    CHECK(pcgui_session_get_progress(s2) == 0.5);

    unlink(path);
    pcgui_session_destroy(s);
    pcgui_session_destroy(s2);
    return 0;
}

/* El archivo guardado debe ser JSON parseable (al menos "{ ... }"). */
static int test_session_save_is_json(void) {
    char path[64];
    CHECK(make_temp_path(path, sizeof(path)) == 0);
    unlink(path);

    pcgui_session *s = pcgui_session_create();
    CHECK(s != NULL);
    CHECK(pcgui_session_set_x(s, "42") == PCGUI_OK);
    pcgui_session_set_progress(s, 0.33);
    CHECK(pcgui_session_save(s, path) == PCGUI_OK);

    char *content = slurp(path);
    CHECK(content != NULL);
    /* Inspección laxa: no forzamos nombres de campo concretos,
     * solo que el contenido tenga pinta de objeto JSON. */
    CHECK(strchr(content, '{') != NULL);
    CHECK(strchr(content, '}') != NULL);
    CHECK(strchr(content, ':') != NULL);
    free(content);

    unlink(path);
    pcgui_session_destroy(s);
    return 0;
}

/* validate_x_str */
static int test_validate_x_str(void) {
    CHECK(pcgui_validate_x_str("1") == PCGUI_OK);
    CHECK(pcgui_validate_x_str("9") == PCGUI_OK);
    CHECK(pcgui_validate_x_str("1234567890") == PCGUI_OK);

    /* 47 dígitos → OK */
    char s47[48];
    memset(s47, '5', 47);
    s47[47] = '\0';
    CHECK(pcgui_validate_x_str(s47) == PCGUI_OK);

    /* 48 dígitos → ERR_RANGE */
    char s48[49];
    memset(s48, '5', 48);
    s48[48] = '\0';
    CHECK(pcgui_validate_x_str(s48) == PCGUI_ERR_RANGE);

    /* Inválidos */
    CHECK(pcgui_validate_x_str(NULL)  == PCGUI_ERR_PARSE);
    CHECK(pcgui_validate_x_str("")    == PCGUI_ERR_PARSE);
    CHECK(pcgui_validate_x_str("abc") == PCGUI_ERR_PARSE);
    CHECK(pcgui_validate_x_str("12a") == PCGUI_ERR_PARSE);
    CHECK(pcgui_validate_x_str("-5")  == PCGUI_ERR_PARSE);
    CHECK(pcgui_validate_x_str(" 1")  == PCGUI_ERR_PARSE);
    CHECK(pcgui_validate_x_str("1 ")  == PCGUI_ERR_PARSE);
    CHECK(pcgui_validate_x_str("0")   == PCGUI_ERR_RANGE);

    return 0;
}

/* ---------------------------------------------------------------------------
 *  main
 * ---------------------------------------------------------------------------
 */
int main(void) {
    printf("=== test_session (primecount_gui v%s) ===\n",
           pcgui_version_string());

    RUN(test_session_create_destroy);
    RUN(test_session_defaults);
    RUN(test_session_set_get_x_valid);
    RUN(test_session_set_x_invalid);
    RUN(test_session_progress);
    RUN(test_session_save_load_roundtrip);
    RUN(test_session_load_nonexistent);
    RUN(test_session_load_invalid_json);
    RUN(test_session_save_overwrites);
    RUN(test_session_save_is_json);
    RUN(test_validate_x_str);

    printf("\nResumen: %d passed, %d failed\n", g_pass, g_fail);
    return g_fail ? 1 : 0;
}
