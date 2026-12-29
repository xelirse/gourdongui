#include "ui.h"
#include "input_field.h"
#include "progress_bar.h"
#include "button.h"
#include "sessions_tab.h"

#include "app.h"
#include "session/session.h"
#include "core/gourdon.h"

#include <SDL2/SDL.h>
#include <SDL2/SDL_ttf.h>
#include <gmp.h>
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
        /* Save the exact result as soon as calculation succeeds. */
        if (session_save(app, app->session_file) != 0 &&
            atomic_load(&app->running)) {
            app_set_status_timed(app, "Error al guardar resultado", 3500);
        }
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

    int is_resume = 0;
    {
        mpz_t x_tmp;
        mpz_init_set_str(x_tmp, app->input_str, 10);
        is_resume = gourdon_has_resume_for_x(x_tmp);
        mpz_clear(x_tmp);
    }

    if (!is_resume) {
        /* A fresh calculation always owns a new session file. Preserve x
         * across the reset, which also clears obsolete checkpoints. */
        char requested_x[APP_INPUT_MAX];
        char previous_path[APP_SESSION_PATH_MAX];
        snprintf(requested_x, sizeof(requested_x), "%s", app->input_str);
        snprintf(previous_path, sizeof(previous_path), "%s", app->session_file);
        app_reset_for_new_session(app);
        if (strcmp(previous_path, app->session_file) == 0) {
            /* File reservation failed; never overwrite the old session. */
            snprintf(app->input_str, sizeof(app->input_str), "%s", requested_x);
            return -1;
        }
        snprintf(app->input_str, sizeof(app->input_str), "%s", requested_x);
    }

    app_set_status(app, NULL);
    app_clear_result(app);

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
 *  Barra de pestanas
 * ============================================================================
 */
static SDL_Rect tab_rect(int i)
{
    if (i == 0) return (SDL_Rect){50, 10, 140, 30};
    return              (SDL_Rect){200, 10, 140, 30};
}

static void render_tabs(AppState *app)
{
    if (!app || !app->renderer) return;

    SDL_Color white = {255, 255, 255, 255};
    const char *labels[2] = {"Calculadora", "Sesiones"};

    for (int i = 0; i < 2; ++i) {
        SDL_Rect rc = tab_rect(i);

        if (app->tab == i)
            SDL_SetRenderDrawColor(app->renderer, 80, 120, 180, 255);
        else
            SDL_SetRenderDrawColor(app->renderer, 50, 50, 50, 255);
        SDL_RenderFillRect(app->renderer, &rc);

        SDL_SetRenderDrawColor(app->renderer, 150, 150, 150, 255);
        SDL_RenderDrawRect(app->renderer, &rc);

        if (app->font) {
            SDL_Surface *s = TTF_RenderUTF8_Blended(
                app->font, labels[i], white);
            if (s) {
                SDL_Texture *t = SDL_CreateTextureFromSurface(
                    app->renderer, s);
                if (t) {
                    SDL_Rect dst = {
                        rc.x + (rc.w - s->w) / 2,
                        rc.y + (rc.h - s->h) / 2,
                        s->w, s->h
                    };
                    SDL_RenderCopy(app->renderer, t, NULL, &dst);
                    SDL_DestroyTexture(t);
                }
                SDL_FreeSurface(s);
            }
        }
    }
}

/* ============================================================================
 *  ui_handle_events
 * ============================================================================
 */
void ui_handle_events(AppState *app)
{
    if (!app) return;

    /* Carga pendiente: tras cancelar un calculo con L o Cargar */
    if (app->pending_load && !atomic_load(&app->calculating)) {
        app->pending_load = 0;
        if (session_load(app, app->session_file) == 0) {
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

    /* Nueva sesion pendiente: tras cancelar un calculo con N */
    if (app->pending_new && !atomic_load(&app->calculating)) {
        app->pending_new = 0;
        app_reset_for_new_session(app);
        app_set_status_timed(app, "Nueva sesion creada", 2500);
    }

    SDL_Event e;
    while (SDL_PollEvent(&e)) {
        if (e.type == SDL_QUIT) {
            atomic_store(&app->running, false);
            atomic_store(&app->paused, false);
            atomic_store(&app->calc_continue, false);
            continue;
        }

        /* Clic en la barra de pestanas */
        if (e.type == SDL_MOUSEBUTTONDOWN &&
            e.button.button == SDL_BUTTON_LEFT) {
            int mx = e.button.x, my = e.button.y;
            int tab_clicked = 0;
            for (int i = 0; i < 2; ++i) {
                SDL_Rect rc = tab_rect(i);
                if (mx >= rc.x && mx < rc.x + rc.w &&
                    my >= rc.y && my < rc.y + rc.h) {
                    if (app->tab != i) {
                        app->tab = i;
                        if (i == 1) sessions_tab_enter(app);
                    }
                    tab_clicked = 1;
                    break;
                }
            }
            if (tab_clicked) continue;
        }

        /* Tecla Tab: alternar pestana (global) */
        if (e.type == SDL_KEYDOWN &&
            e.key.keysym.sym == SDLK_TAB) {
            app->tab = (app->tab == 0) ? 1 : 0;
            if (app->tab == 1) sessions_tab_enter(app);
            continue;
        }

        /* Ruteo por pestana */
        if (app->tab == 1) {
            sessions_tab_handle_event(app, &e);
            continue;
        }

        /* Pestana 0: calculadora */
        if (e.type == SDL_KEYDOWN) {
            SDL_Keycode k = e.key.keysym.sym;

            switch (k) {
                case SDLK_SPACE:
                    if (atomic_load(&app->calculating)) {
                        bool was_paused = atomic_load(&app->paused);
                        atomic_store(&app->paused, !was_paused);
                        app_set_status_timed(app,
                            was_paused ? "Reanudando..." : "Pausado",
                            1500);
                    } else if (app->loaded_resumable) {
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

    render_tabs(app);

    if (app->tab == 0) {
        input_field_render(app);
        progress_bar_render(app);
        button_render(app,
            "Enter/Space: iniciar | Space: pausa | S: guardar | L: cargar | Tab: sesiones");
    } else {
        sessions_tab_render(app);
    }

    SDL_RenderPresent(app->renderer);
}
