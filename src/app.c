#include <stdatomic.h>
#include <stdio.h>
#include <string.h>
#include <time.h>
#include <math.h>
#include <SDL2/SDL.h>
#include <SDL2/SDL_ttf.h>

#include "app.h"
#include "icon_bmp.h"
#include "ui/ui.h"
#include "session/session.h"
#include "util/logger.h"

/* ============================================================================
 *  do_hourly_backup
 *  ---------------------------------------------------------------------------
 *  Cada hora de calculo activo:
 *    1. Guarda copia a  <session_file>.<YYYYMMDD-HHMMSS>.bak
 *    2. Borra <session_file> del disco (en memoria no se toca nada)
 *    3. Guarda fresh a  <session_file>
 *
 *  Definido ANTES de app_run() para que este pueda llamarlo sin forward
 *  declaration.
 * ============================================================================
 */
static void do_hourly_backup(AppState *app)
{
    char backup_path[APP_SESSION_PATH_MAX + 64];
    time_t now = time(NULL);
    struct tm tm;
    localtime_r(&now, &tm);
    char ts[32];
    strftime(ts, sizeof(ts), "%Y%m%d-%H%M%S", &tm);
    snprintf(backup_path, sizeof(backup_path),
             "%s.%s.bak", app->session_file, ts);

    LOG_INFO("hourly backup: %s", backup_path);

    if (session_save(app, backup_path) != 0) {
        LOG_WARN("hourly backup save failed: %s", backup_path);
        return;
    }

    remove(app->session_file);

    if (session_save(app, app->session_file) != 0) {
        LOG_WARN("session save after backup failed");
        return;
    }

    app_set_status_timed(app, "Backup horario guardado", 2500);
}

/* ============================================================================
 *  app_init
 * ============================================================================
 */
int app_init(AppState *app, const char *session_file)
{
    if (!app) return 1;

    /* ------------------------------------------------------------------ */
    /* 1. Inicializar SDL y SDL_ttf                                        */
    /* ------------------------------------------------------------------ */
    if (SDL_Init(SDL_INIT_VIDEO | SDL_INIT_TIMER) != 0) {
        LOG_ERROR("SDL_Init: %s", SDL_GetError());
        return 1;
    }
    if (TTF_Init() != 0) {
        LOG_ERROR("TTF_Init: %s", TTF_GetError());
        SDL_Quit();
        return 1;
    }

    /* Sin esto, SDL2 no emite SDL_TEXTINPUT y el campo de texto queda
     * inerte (no se pueden teclear digitos). */
    SDL_StartTextInput();

    /* ------------------------------------------------------------------ */
    /* 2. Ventana                                                          */
    /* ------------------------------------------------------------------ */
    /* Titulo en ASCII puro: evita el caracter raro 'â' que algunos WMs
     * muestran con em-dash (UTF-8 0xE2 0x80 0x94). */
    app->window = SDL_CreateWindow("primecount-gui - Gourdon BigInt",
        SDL_WINDOWPOS_CENTERED, SDL_WINDOWPOS_CENTERED,
        APP_WIDTH, APP_HEIGHT, SDL_WINDOW_SHOWN);
    if (!app->window) {
        LOG_ERROR("SDL_CreateWindow: %s", SDL_GetError());
        TTF_Quit();
        SDL_Quit();
        return 1;
    }

    /* ------------------------------------------------------------------ */
    /* 3. Icono de la ventana                                              */
    /* ------------------------------------------------------------------ */
    /* El BMP embebido (icon_bmp.h) es 16x16 1bpp: fondo negro, pi blanca.
     * Convertimos a RGBA32 y:
     *   - pixeles negros  -> alpha 0  (fondo transparente)
     *   - pixeles blancos -> gradiente horizontal amarillo -> cyan
     * El gradiente va de (255,255,0) en x=0 a (0,255,255) en x=w-1.
     * SDL_SetWindowIcon respeta el alpha en Windows, X11 y macOS. */
    {
        SDL_RWops *rw = SDL_RWFromConstMem(icon_bmp, (int)sizeof(icon_bmp));
        if (rw) {
            SDL_Surface *raw = SDL_LoadBMP_RW(rw, 1);  /* 1 = libera rw */
            if (raw) {
                SDL_Surface *rgba = SDL_ConvertSurfaceFormat(
                    raw, SDL_PIXELFORMAT_RGBA32, 0);
                SDL_FreeSurface(raw);
                if (rgba) {
                    SDL_PixelFormat *fmt = rgba->format;
                    double denom = (rgba->w > 1)
                        ? (double)(rgba->w - 1) : 1.0;

                    for (int y = 0; y < rgba->h; ++y) {
                        Uint32 *row = (Uint32 *)((Uint8 *)rgba->pixels +
                                                 y * rgba->pitch);
                        for (int x = 0; x < rgba->w; ++x) {
                            Uint8 r, g, b, a;
                            SDL_GetRGBA(row[x], fmt, &r, &g, &b, &a);

                            if (r == 0 && g == 0 && b == 0) {
                                row[x] = SDL_MapRGBA(fmt, 0, 0, 0, 0);
                            } else {
                                double t  = (double)x / denom;
                                Uint8  gr = (Uint8)(255.0 * (1.0 - t) + 0.5);
                                Uint8  gg = 255;
                                Uint8  gb = (Uint8)(255.0 * t + 0.5);
                                row[x] = SDL_MapRGBA(fmt, gr, gg, gb, 255);
                            }
                        }
                    }

                    SDL_SetWindowIcon(app->window, rgba);
                    SDL_FreeSurface(rgba);
                } else {
                    LOG_WARN("SDL_ConvertSurfaceFormat: %s", SDL_GetError());
                }
            } else {
                LOG_WARN("SDL_LoadBMP_RW: %s", SDL_GetError());
            }
        } else {
            LOG_WARN("SDL_RWFromConstMem: %s", SDL_GetError());
        }
    }

    /* ------------------------------------------------------------------ */
    /* 4. Renderer                                                         */
    /* ------------------------------------------------------------------ */
    app->renderer = SDL_CreateRenderer(app->window, -1,
                                       SDL_RENDERER_ACCELERATED);
    if (!app->renderer) {
        LOG_ERROR("SDL_CreateRenderer: %s", SDL_GetError());
        SDL_DestroyWindow(app->window);
        TTF_Quit();
        SDL_Quit();
        return 1;
    }

    /* ------------------------------------------------------------------ */
    /* 5. Fuentes                                                          */
    /* ------------------------------------------------------------------ */
    app->font     = TTF_OpenFont("assets/fonts/DejaVuSans.ttf", 16);
    app->font_big = TTF_OpenFont("assets/fonts/DejaVuSans.ttf", 24);
    if (!app->font) {
        LOG_ERROR("TTF_OpenFont(font): %s", TTF_GetError());
        /* No abortamos: la UI comprueba !font y simplemente no dibuja texto. */
    }

    /* ------------------------------------------------------------------ */
    /* 6. Atomics de control                                               */
    /* ------------------------------------------------------------------ */
    atomic_store(&app->paused,        false);
    atomic_store(&app->running,       true);
    atomic_store(&app->calculating,   false);
    atomic_store(&app->calc_continue, false);
    atomic_store(&app->has_result,    false);

    /* ------------------------------------------------------------------ */
    /* 7. Escalares                                                        */
    /* ------------------------------------------------------------------ */
    app->progress         = 0.0;
    app->status_expire_ms = 0;
    app->loaded_phi_ops   = 0;
    app->loaded_log_x     = 0.0;
    app->loaded_resumable = 0;
    app->pending_load     = 0;
    app->elapsed_sec      = 0.0;
    app->last_backup_sec  = 0.0;
    app->last_tick_ms     = SDL_GetTicks();

    /* ------------------------------------------------------------------ */
    /* 8. Buffers de texto                                                 */
    /* ------------------------------------------------------------------ */
    app->input_str[0]     = '\0';
    app->session_file[0]  = '\0';
    app->result_str[0]    = '\0';
    app->result_x[0]      = '\0';
    app->status_str[0]    = '\0';

    /* ------------------------------------------------------------------ */
    /* 9. Ruta de sesion                                                   */
    /* ------------------------------------------------------------------ */
    if (session_file && session_file[0]) {
        snprintf(app->session_file, APP_SESSION_PATH_MAX, "%s", session_file);
    } else {
        snprintf(app->session_file, APP_SESSION_PATH_MAX,
                 "sessions/default.json");
    }

    /* ------------------------------------------------------------------ */
    /* 10. Cargar sesion previa (si existe)                                */
    /* ------------------------------------------------------------------ */
    /* session_load devuelve -1 si el archivo no existe; ignoramos el error:
     * es el caso normal de primer arranque. Si existe y es valido, restaura
     * input_str, progress, loaded_phi_ops, loaded_log_x y, si hay
     * checkpoint en el JSON, tambien gourdon_checkpoint_set_resume/live y
     * loaded_resumable=1. */
    session_load(app, app->session_file);

    return 0;
}

/* ============================================================================
 *  app_run
 * ============================================================================
 */
void app_run(AppState *app)
{
    if (!app) return;

    while (atomic_load(&app->running)) {
        ui_handle_events(app);

        /* Timing: dt desde el frame anterior, cap a 1s por si hubo suspend */
        Uint32 now = SDL_GetTicks();
        double dt = (double)(now - app->last_tick_ms) / 1000.0;
        app->last_tick_ms = now;
        if (dt > 1.0) dt = 1.0;

        int is_calc   = atomic_load(&app->calculating);
        int is_paused = atomic_load(&app->paused);

        if (is_calc && !is_paused) {
            app->elapsed_sec += dt;

            /* Backup horario */
            if (app->elapsed_sec >= app->last_backup_sec + 3600.0) {
                do_hourly_backup(app);
                app->last_backup_sec =
                    floor(app->elapsed_sec / 3600.0) * 3600.0;
            }
        }

        ui_render(app);
        SDL_Delay(16);
    }
}

/* ============================================================================
 *  app_shutdown
 * ============================================================================
 */
void app_shutdown(AppState *app)
{
    if (!app) return;
    session_save(app, app->session_file);
    if (app->font)     TTF_CloseFont(app->font);
    if (app->font_big) TTF_CloseFont(app->font_big);
    if (app->renderer) SDL_DestroyRenderer(app->renderer);
    if (app->window)   SDL_DestroyWindow(app->window);
    app->font = NULL; app->font_big = NULL;
    app->renderer = NULL; app->window = NULL;
    TTF_Quit();
    SDL_Quit();
}

/* ============================================================================
 *  Helpers de resultado / estado
 * ============================================================================
 */
void app_set_result(AppState *app, const char *result_str, const char *x_str)
{
    if (!app || !result_str) return;
    atomic_store(&app->has_result, false);
    snprintf(app->result_str, APP_RESULT_MAX, "%s", result_str);
    if (x_str) snprintf(app->result_x, APP_INPUT_MAX, "%s", x_str);
    else       app->result_x[0] = '\0';
    atomic_store(&app->has_result, true);
}

void app_clear_result(AppState *app)
{
    if (!app) return;
    atomic_store(&app->has_result, false);
    app->result_str[0] = '\0';
    app->result_x[0]   = '\0';
}

void app_set_status(AppState *app, const char *msg)
{
    if (!app) return;
    if (msg) {
        snprintf(app->status_str, APP_STATUS_MAX, "%s", msg);
        app->status_expire_ms = 0;
    } else {
        app->status_str[0]    = '\0';
        app->status_expire_ms = 0;
    }
}

void app_set_status_timed(AppState *app, const char *msg, Uint32 duration_ms)
{
    if (!app) return;
    if (msg) {
        snprintf(app->status_str, APP_STATUS_MAX, "%s", msg);
        app->status_expire_ms = SDL_GetTicks() + duration_ms;
    } else {
        app->status_str[0]    = '\0';
        app->status_expire_ms = 0;
    }
}
