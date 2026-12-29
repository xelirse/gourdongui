#ifndef SESSION_H
#define SESSION_H

#include "app.h"
#include <time.h>

int session_save(AppState *app, const char *path);
int session_load(AppState *app, const char *path);

/* ============================================================================
 *  Listado y borrado de sesiones
 * ============================================================================
 */
#define SESSION_MAX_LIST 128

typedef struct {
    char   name[128];      /* basename, p.ej. "default.json" */
    char   path[512];      /* ruta completa */
    char   x[64];          /* x decimal (o "" si no se pudo leer) */
    double progress;       /* 0..1 */
    double elapsed_sec;
    int    resumable;      /* 1 si tiene checkpoint valido */
    time_t mtime;
    long   size;
} SessionEntry;

/* Escanea `dir` buscando *.json, parsea campos basicos y ordena por mtime
 * descendente. Devuelve cuantos entries lleno (hasta `max`). */
int session_list_dir(const char *dir, SessionEntry *out, int max);

/* Borra un archivo de sesion. Devuelve 0 si ok, -1 si fallo. */
int session_delete_file(const char *path);

#endif /* SESSION_H */
