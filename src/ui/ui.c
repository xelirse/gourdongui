#include "ui.h"
#include "input_field.h"
#include "progress_bar.h"
#include "button.h"

#include "app.h"
#include "session/session.h"
#include "core/gourdon.h"

#include <SDL2/SDL.h>
#include <pthread.h>
#include <stdatomic.h>
#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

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
 *  Valida x, limpia el estado de display y lanza el hilo.
 *  El checkpoint de reanudacion NO se limpia aqui: lo consume
 *  gourdon_pi_bigint dentro del hilo.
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
    app->progress         = 0.0;
    app->loaded_phi_ops   = 0;
    app->loaded_log_x     = 0.0;
    app->loaded_resumable = 0;

    /* elapsed_sec: solo se resetea si NO es resume */
    if (!is_resume) {
        app->elapsed_sec     = 0.0;
        app->last_backup_sec = 0.0;
    }

    app->last_tick_ms = SDL_GetTicks();

    atomic_store(&app->calculating, true);
    atomic_store(&app->paused, false);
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

void ui_handle_events(AppState *app)
{
    if (!app) return;

    /* Carga pendiente: se ejecuta cuando el hilo de calculo ya termino. */
    if (app->pending_load && !atomic_load(&app->calculating)) {
        app->pending_load = 0;
        if (session_load(app, app->session_file) == 0) {
            app_clear_result(app);
            app->progress = 0.0;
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
                        app->progress = 0.0;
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
