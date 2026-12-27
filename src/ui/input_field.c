#include "input_field.h"
#include "app.h"
#include "primecount_gui.h"
#include "core/gourdon.h"

#include <SDL2/SDL.h>
#include <math.h>
#include <stdatomic.h>
#include <stdio.h>
#include <string.h>
#include <time.h>

static Uint32 g_last_blink     = 0;
static int    g_cursor_visible = 1;

static int      s_was_calc        = 0;
static Uint32   s_calc_start_ms   = 0;
static time_t   s_calc_start_wall = 0;
static Uint32   s_cycle_start_ms  = 0;
static int      s_sample_count    = 0;
static double   s_sample_t[3];
static double   s_sample_v[3];
static int      s_has_frozen      = 0;
static int      s_frozen_targets[4];
static double   s_frozen_pred_sec[4];
static int      s_frozen_ok[4];
static char     s_frozen_dates[4][32];

/* ============================================================================
 *  Helpers de texto
 * ============================================================================ */

static size_t input_max_digits(void)
{
    size_t cap_buf  = sizeof(((AppState *)0)->input_str) - 1;
    size_t cap_spec = (size_t)PCGUI_MAX_DECIMAL_DIGITS;
    return cap_spec < cap_buf ? cap_spec : cap_buf;
}

static void input_changed(AppState *app)
{
    g_last_blink          = SDL_GetTicks();
    g_cursor_visible      = 1;
    app->loaded_phi_ops   = 0;
    app->loaded_log_x     = 0.0;
    app->loaded_resumable = 0;
    app->elapsed_sec      = 0.0;
    app->last_backup_sec  = 0.0;
}

static size_t append_digits(AppState *app, const char *src)
{
    if (!src) return 0;
    size_t len = strlen(app->input_str);
    size_t max = input_max_digits();
    if (len >= max) return 0;
    size_t added = 0;
    for (const char *p = src; *p && len + added < max; ++p) {
        if (*p >= '0' && *p <= '9') {
            app->input_str[len + added] = *p;
            added++;
        }
    }
    app->input_str[len + added] = '\0';
    return added;
}

/* ============================================================================
 *  Helpers matematicos
 * ============================================================================ */

static int solve_quad_gt(double a, double b, double c,
                         double t_min, double *t_out)
{
    if (fabs(a) < 1e-12) {
        if (fabs(b) < 1e-12) return 0;
        double t = -c / b;
        if (t > t_min) { *t_out = t; return 1; }
        return 0;
    }
    double D = b * b - 4.0 * a * c;
    if (D < 0.0) return 0;
    double sq = sqrt(D);
    double r1 = (-b - sq) / (2.0 * a);
    double r2 = (-b + sq) / (2.0 * a);
    double best = 0.0;
    int found = 0;
    if (r1 > t_min) { best = r1; found = 1; }
    if (r2 > t_min && (!found || r2 < best)) { best = r2; found = 1; }
    if (found) { *t_out = best; return 1; }
    return 0;
}

static void fmt_wall_time(time_t t, char *buf, size_t n)
{
    struct tm tm;
    localtime_r(&t, &tm);
    strftime(buf, n, "%Y-%m-%d %H:%M:%S", &tm);
}

/* ============================================================================
 *  fmt_elapsed
 *  ---------------------------------------------------------------------------
 *  Formatea segundos como HH:MM:SS. Negativos -> 00:00:00.
 * ============================================================================
 */
static void fmt_elapsed(double sec, char *buf, size_t n)
{
    int total = (int)sec;
    if (total < 0) total = 0;
    int hh = total / 3600;
    int mm = (total % 3600) / 60;
    int ss = total % 60;
    snprintf(buf, n, "%02d:%02d:%02d", hh, mm, ss);
}

static void compute_and_freeze(void)
{
    double t0 = s_sample_t[0], t1 = s_sample_t[1], t2 = s_sample_t[2];
    double v0 = s_sample_v[0], v1 = s_sample_v[1], v2 = s_sample_v[2];

    double d01 = (v1 - v0) / (t1 - t0);
    double d12 = (v2 - v1) / (t2 - t1);
    double dd  = (d12 - d01) / (t2 - t0);
    double qa  = dd;
    double qb  = d01 - dd * (t0 + t1);
    double qc  = v0 - d01 * t0 + dd * t0 * t1;

    int base = (int)floor(v2);
    s_frozen_targets[0] = base;
    s_frozen_targets[1] = base - 1;
    s_frozen_targets[2] = base - 2;
    s_frozen_targets[3] = 4;

    for (int i = 0; i < 4; ++i) {
        s_frozen_ok[i]       = 0;
        s_frozen_pred_sec[i] = 0.0;
        s_frozen_dates[i][0] = '\0';
        int target = s_frozen_targets[i];
        if (target < 0) continue;
        double tpred = 0.0;
        int found = solve_quad_gt(qa, qb, qc - (double)target, t2, &tpred);
        if (!found) {
            double m = (v2 - v1) / (t2 - t1);
            if (fabs(m) > 1e-12) {
                double tt = t2 + ((double)target - v2) / m;
                if (tt > t2) { tpred = tt; found = 1; }
            }
        }
        if (found && tpred > 0.0) {
            s_frozen_ok[i]       = 1;
            s_frozen_pred_sec[i] = tpred;
            time_t wall = s_calc_start_wall + (time_t)llround(tpred);
            fmt_wall_time(wall, s_frozen_dates[i], sizeof(s_frozen_dates[i]));
        }
    }
    s_has_frozen = 1;
}

static int status_is_expired(const AppState *app)
{
    if (app->status_expire_ms == 0) return 0;
    return SDL_TICKS_PASSED(SDL_GetTicks(), app->status_expire_ms) ? 1 : 0;
}

static int draw_text(AppState *app, TTF_Font *f, const char *txt,
                     SDL_Color col, int x, int y);

static void render_status_message(AppState *app, int y)
{
    if (!app->status_str[0]) return;
    if (status_is_expired(app)) {
        app->status_str[0]    = '\0';
        app->status_expire_ms = 0;
        return;
    }
    SDL_Color yellow = {255, 200, 100, 255};
    draw_text(app, app->font, app->status_str, yellow, 60, y);
}

/* ============================================================================
 *  Eventos
 * ============================================================================ */

void input_field_handle_event(AppState *app, const SDL_Event *e)
{
    if (!app || !e) return;
    if (atomic_load(&app->calculating)) return;

    if (e->type == SDL_TEXTINPUT) {
        if (append_digits(app, e->text.text) > 0) input_changed(app);
        return;
    }
    if (e->type != SDL_KEYDOWN) return;

    SDL_Keycode k   = e->key.keysym.sym;
    SDL_Keymod  mod = SDL_GetModState();

    switch (k) {
        case SDLK_BACKSPACE: {
            size_t len = strlen(app->input_str);
            if (len > 0) { app->input_str[len - 1] = '\0'; input_changed(app); }
            break;
        }
        case SDLK_DELETE:
            app->input_str[0] = '\0'; input_changed(app); break;
        case SDLK_a:
            if (mod & KMOD_CTRL) { app->input_str[0] = '\0'; input_changed(app); }
            break;
        case SDLK_c:
            if (mod & KMOD_CTRL) SDL_SetClipboardText(app->input_str);
            break;
        case SDLK_v:
            if (mod & KMOD_CTRL) {
                char *clip = SDL_GetClipboardText();
                if (clip) {
                    if (append_digits(app, clip) > 0) input_changed(app);
                    SDL_free(clip);
                }
            }
            break;
        default: break;
    }
}

/* ============================================================================
 *  Render helpers
 * ============================================================================ */

static int draw_text(AppState *app, TTF_Font *f, const char *txt,
                     SDL_Color col, int x, int y)
{
    if (!f || !txt) return 0;
    SDL_Surface *surf = TTF_RenderUTF8_Blended(f, txt, col);
    if (!surf) return 0;
    SDL_Texture *tex = SDL_CreateTextureFromSurface(app->renderer, surf);
    if (!tex) { SDL_FreeSurface(surf); return 0; }
    SDL_Rect dst = {x, y, surf->w, surf->h};
    SDL_RenderCopy(app->renderer, tex, NULL, &dst);
    int w = surf->w;
    SDL_DestroyTexture(tex);
    SDL_FreeSurface(surf);
    return w;
}

static void render_input_box(AppState *app)
{
    SDL_Rect r = {50, 50, APP_WIDTH - 100, 40};
    SDL_SetRenderDrawColor(app->renderer, 60, 60, 60, 255);
    SDL_RenderFillRect(app->renderer, &r);

    int busy = atomic_load(&app->calculating);
    if (busy) SDL_SetRenderDrawColor(app->renderer, 100, 100, 100, 255);
    else      SDL_SetRenderDrawColor(app->renderer, 200, 200, 200, 255);
    SDL_RenderDrawRect(app->renderer, &r);

    SDL_Color white = {255, 255, 255, 255};
    SDL_Color grey  = {150, 150, 150, 255};
    int text_x = 60, text_y = 58, line_h = 20;

    if (app->font) {
        SDL_Surface *s = TTF_RenderUTF8_Blended(app->font, "x =", white);
        if (s) {
            SDL_Texture *t = SDL_CreateTextureFromSurface(app->renderer, s);
            SDL_Rect dst = {text_x, text_y, s->w, s->h};
            SDL_RenderCopy(app->renderer, t, NULL, &dst);
            text_x += s->w + 8;
            line_h  = s->h;
            SDL_DestroyTexture(t);
            SDL_FreeSurface(s);
        }
    }

    int has_input = (app->input_str[0] != '\0');
    const char *display = has_input ? app->input_str
                                    : "Introduce x (hasta 47 digitos)";
    SDL_Color col = has_input ? white : grey;
    int text_w = draw_text(app, app->font, display, col, text_x, text_y);

    if (!busy && app->font) {
        Uint32 now = SDL_GetTicks();
        if (now - g_last_blink > 500) {
            g_last_blink     = now;
            g_cursor_visible = !g_cursor_visible;
        }
        if (g_cursor_visible) {
            int cx = text_x + text_w + 2;
            SDL_SetRenderDrawColor(app->renderer, 255, 255, 255, 255);
            SDL_Rect cr = {cx, text_y + 2, 2, line_h - 4};
            SDL_RenderFillRect(app->renderer, &cr);
        }
    }
}

static void render_result(AppState *app)
{
    if (!atomic_load_explicit(&app->has_result, memory_order_acquire))
        return;

    char local_result[APP_RESULT_MAX];
    char local_x[APP_INPUT_MAX];
    memcpy(local_result, app->result_str, sizeof(local_result));
    memcpy(local_x,      app->result_x,   sizeof(local_x));
    local_result[APP_RESULT_MAX - 1] = '\0';
    local_x[APP_INPUT_MAX - 1]       = '\0';

    SDL_Color cyan  = {100, 200, 255, 255};
    SDL_Color white = {255, 255, 255, 255};
    int y = 200;
    char label[APP_INPUT_MAX + 32];
    snprintf(label, sizeof(label), "pi(%s) =", local_x);
    int lh = draw_text(app, app->font, label, cyan, 60, y);
    if (lh > 0) y += lh + 8;
    TTF_Font *fbig = app->font_big ? app->font_big : app->font;
    draw_text(app, fbig, local_result, white, 60, y);
    
    /* Tiempo total debajo del resultado */
    char timebuf[16];
    fmt_elapsed(app->elapsed_sec, timebuf, sizeof(timebuf));
    char tbuf[64];
    snprintf(tbuf, sizeof(tbuf), "Tiempo total: %s", timebuf);
    draw_text(app, app->font, tbuf, white, 60, y + 32);
}

/* ============================================================================
 *  Status
 * ============================================================================ */

/* ============================================================================
 *  render_status
 *  ---------------------------------------------------------------------------
 *  Linea 1 (siempre): "Segundo N | ln(x) - ln(phi) = <live> | Tiempo: HH:MM:SS"
 *  Lineas 2-5:
 *    - Ciclo 0 (primeros 4s): "Recolectando muestras (N/3)..."
 *    - Ciclo k>=1: 4 fechas congeladas + dln entre consecutivas
 *  Debajo: mensaje temporal de estado (guardar/cargar/pausa/backup).
 *
 *  Si !calculating:
 *    - Si hay valores restaurados de sesion (loaded_phi_ops > 0):
 *        "Sesion cargada | ln(x) - ln(phi) = <saved> | Tiempo: HH:MM:SS"
 *      + mensaje temporal debajo
 *    - Si no: solo el mensaje temporal (o nada)
 * ============================================================================
 */
static void render_status(AppState *app)
{
    SDL_Color yellow = {255, 200, 100, 255};

    int calc = atomic_load(&app->calculating);

    /* Transicion false -> true: resetear estado del ciclo */
    if (calc && !s_was_calc) {
        s_calc_start_ms   = SDL_GetTicks();
        s_calc_start_wall = time(NULL);
        s_cycle_start_ms  = s_calc_start_ms;
        s_sample_count    = 0;
        s_has_frozen      = 0;
    }
    s_was_calc = calc;

    /* ------------------------------------------------------------------ */
    /* Sin calculo: mostrar sesion cargada (si hay) + mensaje temporal     */
    /* ------------------------------------------------------------------ */
    if (!calc) {
        char timebuf[16];
        fmt_elapsed(app->elapsed_sec, timebuf, sizeof(timebuf));

        if (app->loaded_phi_ops > 0 && app->loaded_log_x > 0.0) {
            double saved = app->loaded_log_x
                         - log((double)app->loaded_phi_ops);
            char buf[192];
            snprintf(buf, sizeof(buf),
                     "Sesion cargada | ln(x) - ln(phi) = %.5f | Tiempo: %s",
                     saved, timebuf);
            draw_text(app, app->font, buf, yellow, 60, 290);
            render_status_message(app, 312);
            return;
        }

        render_status_message(app, 290);
        return;
    }

    /* ------------------------------------------------------------------ */
    /* Con calculo: manejo del ciclo de 4s                                 */
    /* ------------------------------------------------------------------ */
    Uint32 now = SDL_GetTicks();
    double e   = (double)(now - s_cycle_start_ms) / 1000.0;

    if (e >= 4.0) {
        if (s_sample_count >= 3) {
            compute_and_freeze();
        }
        s_cycle_start_ms = now;
        s_sample_count   = 0;
        e                = 0.0;
    }

    double lx    = gourdon_get_log_x();
    uint64_t cur = gourdon_get_phi_ops();
    double live_val = (lx > 0.0 && cur > 0)
        ? lx - log((double)cur)
        : 0.0;

    double cycle_start_global =
        (double)(s_cycle_start_ms - s_calc_start_ms) / 1000.0;

    /* Muestras cuando e cruza 1, 2, 3. Solo si cur > 0 (fase phi ya activa). */
    if (s_sample_count < 3 && cur > 0 &&
        e >= (double)(s_sample_count + 1)) {
        int idx = s_sample_count;
        s_sample_t[idx] = cycle_start_global + e;
        s_sample_v[idx] = live_val;
        s_sample_count++;
    }

    int segundo = (int)floor(e) + 1;
    if (segundo < 1) segundo = 1;
    if (segundo > 4) segundo = 4;

    /* Linea 1: live + tiempo total activo */
    char timebuf[16];
    fmt_elapsed(app->elapsed_sec, timebuf, sizeof(timebuf));

    char line1[192];
    snprintf(line1, sizeof(line1),
             "Segundo %d | ln(x) - ln(phi) = %.5f | Tiempo: %s",
             segundo, live_val, timebuf);
    draw_text(app, app->font, line1, yellow, 60, 290);

    /* Lineas 2-5: fechas congeladas o mensaje de recoleccion */
    const int y_dates = 312;
    const int y_step  = 22;
    int y_after;

    if (!s_has_frozen) {
        char msg[96];
        snprintf(msg, sizeof(msg),
                 "Recolectando muestras (%d/3)...", s_sample_count);
        draw_text(app, app->font, msg, yellow, 60, y_dates);
        y_after = y_dates + y_step;
    } else {
        for (int i = 0; i < 4; ++i) {
            char line[256];
            const char *dateptr = s_frozen_ok[i]
                ? s_frozen_dates[i]
                : "n/a";

            if (i == 0) {
                snprintf(line, sizeof(line), "T=%2d  %s",
                         s_frozen_targets[i], dateptr);
            } else {
                char diffbuf[32];
                snprintf(diffbuf, sizeof(diffbuf), "n/a");
                if (s_frozen_ok[i] && s_frozen_ok[i - 1] &&
                    s_frozen_pred_sec[i] > 0.0 &&
                    s_frozen_pred_sec[i - 1] > 0.0) {
                    double d = log(s_frozen_pred_sec[i - 1])
                             - log(s_frozen_pred_sec[i]);
                    snprintf(diffbuf, sizeof(diffbuf), "%.5f", d);
                }
                snprintf(line, sizeof(line), "T=%2d  %s  dln=%s",
                         s_frozen_targets[i], dateptr, diffbuf);
            }
            draw_text(app, app->font, line, yellow,
                      60, y_dates + i * y_step);
        }
        y_after = y_dates + 4 * y_step;
    }

    /* Mensaje temporal de estado debajo de todo (guardar/cargar/pausa/backup) */
    render_status_message(app, y_after + 6);
}

void input_field_render(AppState *app)
{
    if (!app || !app->renderer) return;
    render_input_box(app);
    render_result(app);
    render_status(app);
}
