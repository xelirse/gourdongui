#ifndef APP_H
#define APP_H

#include <SDL2/SDL.h>
#include <SDL2/SDL_ttf.h>
#include <stdbool.h>
#include <stdatomic.h>
#include <stdint.h>

#include "primecount_gui.h"

#define APP_WIDTH   1024
#define APP_HEIGHT  600

#define APP_INPUT_MAX        64
#define APP_RESULT_MAX       (PCGUI_MAX_DECIMAL_DIGITS + 32)
#define APP_STATUS_MAX       128
#define APP_SESSION_PATH_MAX 256

typedef struct AppState {
    SDL_Window   *window;
    SDL_Renderer *renderer;
    TTF_Font     *font;
    TTF_Font     *font_big;

    atomic_bool   paused;
    atomic_bool   running;
    atomic_bool   calculating;
    atomic_bool   calc_continue;      /* controla cancelacion */

    double        progress;

    char          input_str[APP_INPUT_MAX];
    char          session_file[APP_SESSION_PATH_MAX];

    char          result_str[APP_RESULT_MAX];
    char          result_x[APP_INPUT_MAX];
    atomic_bool   has_result;

    char          status_str[APP_STATUS_MAX];
    Uint32        status_expire_ms;

    /* Valores restaurados de sesion para display. */
    uint64_t      loaded_phi_ops;
    double        loaded_log_x;

    /* Si la sesion cargada tiene checkpoint resumible. */
    int           loaded_resumable;

    /* Peticion de cargar cuando el hilo de calculo termine. */
    int           pending_load;

    /* Tiempo activo de calculo (pausado no cuenta) */
    double        elapsed_sec;
    double        last_backup_sec;  /* elapsed_sec en el ultimo backup */
    Uint32        last_tick_ms;     /* SDL_GetTicks() del frame anterior */
} AppState;

int  app_init(AppState *app, const char *session_file);
void app_run(AppState *app);
void app_shutdown(AppState *app);

void app_set_result(AppState *app, const char *result_str, const char *x_str);
void app_clear_result(AppState *app);
void app_set_status(AppState *app, const char *msg);
void app_set_status_timed(AppState *app, const char *msg, Uint32 duration_ms);

#endif /* APP_H */
