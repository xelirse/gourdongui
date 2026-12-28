/* ============================================================================
 *  src/ui/ui.c
 *  ---------------------------------------------------------------------------
 *  Bucle de eventos y render de la UI.
 *
 *    - ui_handle_events(): procesa SDL_QUIT, teclas globales
 *                          (Enter, Space, S, L), carga pendiente tras cancelar,
 *                          y delega el resto a input_field.
 *    - ui_render():        limpia framebuffer y dibuja input, progreso,
 *                          resultado/status y pie con atajos.
 *
 *  El calculo se ejecuta en un hilo separado (calc_thread_fn) para que la UI
 *  siga respondiendo. Los flags atomicos de AppState coordinan pausa /
 *  reanudacion / cancelacion.
 * ============================================================================
 */

#include "ui.h"
#include "input_field.h"
#include "progress_bar.h"
#include "button.h"

#include "app.h"
#include "session/session.h"
#include "core/gourdon.h"

#include <SDL2/SDL.h>
#include <gmp.h>
#include <pthread.h>
#include <stdatomic.h>
#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* ============================================================================
 *  Hilo de calculo
 * ============================================================================
 *  Ejecuta gourdon_pi_bigint con la copia local de x, guarda el resultado en
 *  AppState con app_set_result() y marca calculating=false al terminar.
 * ============================================================================
 */
typedef struct CalcThreadArgs {
    AppState *app;
    char      x_str[APP_INPUT_MAX];
} CalcThreadArgs;

static void *calc_thread_fn(void *arg)
{
    CalcThreadArgs *a = (CalcThreadArgs *)arg;
    AppState *app     = a->app;

    mpz_t x, result;
    mpz_init_set_str(x, a->x_str, 10);
    mpz_init(result);

    gourdon_pi_bigint(x, result, &app->progress,
                      &app->paused, &app->calc_continue);

    bool cancelled = !atomic_load(&app->calc_continue);

    if (!cancelled) {
        char buf[APP_RESULT_MAX];
        mpz_get_str(buf, 10, result);
        app_set_result(app, buf, a->x_str);
    } else if (atomic_load(&app->running)) {
        /* Cancelado por el usuario (no por cierre de la app). */
        app_set_status_timed(app, "Calculo cancelado", 2500);
        app->progress = 0.0;
    }

    mpz_clear(x);
    mpz_clear(result);
    free(a);
    atomic_store(&app->calculating, false);
    return NULL;
}

/* ============================================================================
 *  start_calculation
 *  ---------------------------------------------------------------------------
 *  Logica comun a Enter y Space (cuando loaded_resumable).
 *
 *  - Valida x.
 *  - Detecta si hay checkpoint valido para esta x -> is_resume.
 *  - Limpia el estado de display.
 *  - Si NO es resume, resetea elapsed_sec y last_backup_sec.
 *  - NO limpia checkpoints de gourdon (los consume el hilo).
 * ============================================================================
 */
static int start_calculation(AppState *app)
{
    if (atomic_load(&app->calculating)) return 0;

    pcgui_status st = pcgui_validate_x_str(app->input_str);
    if (st != PCGUI_OK) {
        app_set_status_timed(app,
            "x invalido: solo digitos, 1..47 digitos", 2500);
        return -1;
    }

    /* Determinar si es resume: hay checkpoint valido para esta x? */
    int is_resume = 0;
    {
        mpz_t x_tmp;
        mpz_init_set_str(x_tmp, app->input_str, 10);
        is_resume = gourdon_has_resume_for_x(x_tmp);
        mpz_clear(x_tmp);
    }

    app_set_status(app, NULL);
    app_clear_result(app);

    /* NO resetear app->progress aqui: si es resume, queremos que la barra
     * arranque en el valor restaurado por session_load; si no es resume,
     * se resetea abajo. */
    if (!is_resume) {
        app->progress        = 0.0;
        app->elapsed_sec     = 0.0;
        app->last_backup_sec = 0.0;
    }

    /* Limpiar los valores de display de sesion cargada. */
    app->loaded_phi_ops   = 0;
    app->loaded_log_x     = 0.0;
    app->loaded_resumable = 0;

    app->last_tick_ms = SDL_GetTicks();

    atomic_store(&app->calculating,   true);
    atomic_store(&app->paused,        false);
    atomic_store(&app->calc_continue, true);

    CalcThreadArgs *args = malloc(sizeof(*args));
    if (!args) {
        atomic_store(&app->calculating, false);
        app_set_status_timed(app,
            "Sin memoria para iniciar el calculo", 2500);
        return -1;
    }
    args->app = app;
    snprintf(args->x_str, sizeof(args->x_str), "%s", app->input_str);

    pthread_t tid;
    if (pthread_create(&tid, NULL, calc_thread_fn, args) != 0) {
        free(args);
        atomic_store(&app->calculating, false);
        app_set_status_timed(app,
            "No se pudo crear el hilo de calculo", 2500);
        return -1;
    }
    pthread_detach(tid);
    return 0;
}

/* ============================================================================
 *  ui_handle_events
 * ============================================================================
 */
void ui_handle_events(AppState *app)
{
    if (!app) return;

    /* Carga pendiente: se ejecuta cuando el hilo de calculo ya termino. */
    if (app->pending_load && !atomic_load(&app->calculating)) {
        app->pending_load = 0;
        if (session_load(app, app->session_file) == 0) {
            app_clear_result(app);
            /* NO resetear app->progress: session_load ya restauro el valor
             * guardado (clampeado a [0,1]). */
            if (app->loaded_resumable)
                app_set_status_timed(app,
                    "Sesion cargada (reanudable): Enter o Space", 3500);
            else
                app_set_status_timed(app,
                    "Sesion cargada (no reanudable)", 3000);
        } else {
            app_set_status_timed(app, "Error al cargar sesion", 2500);
        }
    }

    SDL_Event e;
    while (SDL_PollEvent(&e)) {
        if (e.type == SDL_QUIT) {
            atomic_store(&app->running, false);
            atomic_store(&app->paused, false);
            atomic_store(&app->calc_continue, false);
            continue;
        }

        if (e.type == SDL_KEYDOWN) {
            SDL_Keycode k = e.key.keysym.sym;

            switch (k) {
                case SDLK_SPACE:
                    if (atomic_load(&app->calculating)) {
                        /* Pausa / reanuda el calculo en curso. */
                        bool was_paused = atomic_load(&app->paused);
                        atomic_store(&app->paused, !was_paused);
                        app_set_status_timed(app,
                            was_paused ? "Reanudando..." : "Pausado",
                            1500);
                    } else if (app->loaded_resumable) {
                        /* Sesion cargada reanudable: Space arranca el
                         * calculo, que consumira el checkpoint. */
                        start_calculation(app);
                    }
                    break;

                case SDLK_s: {
                    if (session_save(app, app->session_file) == 0) {
                        GourdonCheckpoint cp;
                        gourdon_checkpoint_get(&cp);

                        static GourdonPhiCheckpoint pcp;
                        gourdon_phi_checkpoint_get(&pcp);

                        if (cp.valid && pcp.valid)
                            app_set_status_timed(app,
                                "Sesion guardada (loop+phi)", 2500);
                        else if (cp.valid)
                            app_set_status_timed(app,
                                "Sesion guardada (loop)", 2500);
                        else if (pcp.valid)
                            app_set_status_timed(app,
                                "Sesion guardada (phi)", 2500);
                        else
                            app_set_status_timed(app,
                                "Sesion guardada", 2500);
                    } else {
                        app_set_status_timed(app,
                            "Error al guardar sesion", 2500);
                    }
                    break;
                }

                case SDLK_l:
                    if (atomic_load(&app->calculating)) {
                        atomic_store(&app->calc_continue, false);
                        atomic_store(&app->paused, false);
                        app->pending_load = 1;
                        app_set_status_timed(app,
                            "Cancelando para cargar...", 2500);
                        break;
                    }
                    if (session_load(app, app->session_file) == 0) {
                        app_clear_result(app);
                        /* NO resetear app->progress: session_load ya restauro
                         * el valor guardado. */
                        if (app->loaded_resumable)
                            app_set_status_timed(app,
                                "Sesion cargada (reanudable): Enter o Space",
                                3500);
                        else
                            app_set_status_timed(app,
                                "Sesion cargada (no reanudable)", 3000);
                    } else {
                        app_set_status_timed(app,
                            "Error al cargar sesion", 2500);
                    }
                    break;

                case SDLK_RETURN:
                    start_calculation(app);
                    break;

                default:
                    break;
            }
        }

        input_field_handle_event(app, &e);
    }
}

/* ============================================================================
 *  ui_render
 * ============================================================================
 */
void ui_render(AppState *app)
{
    if (!app || !app->renderer) return;

    SDL_SetRenderDrawColor(app->renderer, 30, 30, 30, 255);
    SDL_RenderClear(app->renderer);

    input_field_render(app);
    progress_bar_render(app);
    button_render(app,
        "Enter/Space: iniciar | Space: pausa | S: guardar | L: cargar");

    SDL_RenderPresent(app->renderer);
}
