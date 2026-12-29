#include "input_field.h"
#include "app.h"
#include "primecount_gui.h"
#include "core/gourdon.h"

#include <SDL2/SDL.h>
#include <math.h>
#include <stdlib.h>
#include <stdatomic.h>
#include <stdio.h>
#include <string.h>
#include <time.h>

static Uint32 g_last_blink     = 0;
static int    g_cursor_visible = 1;
static size_t g_cursor_pos = 0; /* ASCII digit offset in input_str */
static void cursor_wake(void)
{
    g_last_blink = SDL_GetTicks();
    g_cursor_visible = 1;
}
static int input_start_x(const AppState *app)
{
    int w = 0, h = 0;
    if (app->font) TTF_SizeUTF8(app->font, "x =", &w, &h);
    return 60 + w + 8;
}
static int digit_prefix_width(const AppState *app, size_t pos)
{
    char prefix[APP_INPUT_MAX];
    size_t n = strlen(app->input_str);
    if (pos > n) pos = n;
    memcpy(prefix, app->input_str, pos);
    prefix[pos] = '\0';
    int w = 0, h = 0;
    if (app->font && pos) TTF_SizeUTF8(app->font, prefix, &w, &h);
    return w;
}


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
 *  Arrays de promediado para prediccion polinomica
 *  ---------------------------------------------------------------------------
 *  Solo en memoria (no se guardan en sesiones JSON).
 *
 *  Al inicio del segundo 4 de cada ciclo se almacenan:
 *    Array 1: poly_t[0] - now      (tiempo restante a T0 = floor(v))
 *    Array 2: poly_t[1] - poly_t[0] (intervalo T0 -> T1)
 *    Array 3: poly_t[2] - poly_t[1] (intervalo T1 -> T2)
 *    Array 4: poly_t[3] - poly_t[2] (intervalo T2 -> T3 = 4)
 *
 *  Se promedian los ultimos PRED_AVG_WIN (15) elementos de cada array.
 *  La prediccion final ancla en poly_t[0] (dinamico) y usa los promedios
 *  para los intervalos sucesivos. Si hay < 3 muestras, cae a polinomio puro.
 * ============================================================================
 */
#define PRED_AVG_WIN 15

static double s_arr1[PRED_AVG_WIN];
static double s_arr2[PRED_AVG_WIN];
static double s_arr3[PRED_AVG_WIN];
static double s_arr4[PRED_AVG_WIN];
static int    s_arr_count = 0;
static int    s_arr_pos   = 0;

static void arr_push4(double v1, double v2, double v3, double v4)
{
    s_arr1[s_arr_pos] = v1;
    s_arr2[s_arr_pos] = v2;
    s_arr3[s_arr_pos] = v3;
    s_arr4[s_arr_pos] = v4;
    s_arr_pos = (s_arr_pos + 1) % PRED_AVG_WIN;
    if (s_arr_count < PRED_AVG_WIN) s_arr_count++;
}

static double arr_avg(const double *arr, int count)
{
    if (count <= 0) return 0.0;
    double s = 0.0;
    for (int i = 0; i < count; ++i) s += arr[i];
    return s / (double)count;
}

static void arr_reset(void)
{
    memset(s_arr1, 0, sizeof(s_arr1));
    memset(s_arr2, 0, sizeof(s_arr2));
    memset(s_arr3, 0, sizeof(s_arr3));
    memset(s_arr4, 0, sizeof(s_arr4));
    s_arr_count = 0;
    s_arr_pos   = 0;
}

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
    arr_reset();  /* nueva x -> historial de prediccion no sirve */
}

static size_t insert_digits(AppState *app, const char *src)
{
    if (!src) return 0;
    size_t len = strlen(app->input_str);
    size_t max = input_max_digits();
    if (g_cursor_pos > len) g_cursor_pos = len;
    size_t added = 0;
    for (const char *p = src; *p && len < max; ++p) {
        if (*p >= '0' && *p <= '9') {
            memmove(app->input_str + g_cursor_pos + 1,
                    app->input_str + g_cursor_pos,
                    len - g_cursor_pos + 1);
            app->input_str[g_cursor_pos++] = *p;
            ++len;
            ++added;
        }
    }
    if (added) cursor_wake();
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

static void fmt_elapsed(double sec, char *buf, size_t n)
{
    int total = (int)sec;
    if (total < 0) total = 0;
    int hh = total / 3600;
    int mm = (total % 3600) / 60;
    int ss = total % 60;
    snprintf(buf, n, "%02d:%02d:%02d", hh, mm, ss);
}

/* ============================================================================
 *  compute_and_freeze
 *  ---------------------------------------------------------------------------
 *  Ajusta parabola por las 3 muestras (diferencias divididas), calcula
 *  poly_t[0..3], empuja los 4 deltas a los arrays de promediado, y
 *  construye las fechas finales:
 *      T0 = poly_t[0]                   (dinamico, ancla)
 *      T1 = T0 + avg(arr2)
 *      T2 = T1 + avg(arr3)
 *      T3 = T2 + avg(arr4)
 *  Fallback a polinomio puro si < 3 muestras en los arrays.
 * ============================================================================
 */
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

    /* 1) Prediccion polinomica pura de los 4 targets */
    double poly_t[4];
    int    poly_ok[4];
    for (int i = 0; i < 4; ++i) {
        poly_ok[i] = 0;
        poly_t[i]  = 0.0;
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
            poly_ok[i] = 1;
            poly_t[i]  = tpred;
        }
    }

    /* 2) Empujar los 4 deltas a los arrays (si los 4 poly son validos) */
    if (poly_ok[0] && poly_ok[1] && poly_ok[2] && poly_ok[3]) {
        double d1 = poly_t[0] - t2;          /* restante a T0 */
        double d2 = poly_t[1] - poly_t[0];   /* T0 -> T1 */
        double d3 = poly_t[2] - poly_t[1];   /* T1 -> T2 */
        double d4 = poly_t[3] - poly_t[2];   /* T2 -> T3 */

        if (d2 > 0.0 && d3 > 0.0 && d4 > 0.0) {
            if (d1 < 0.0) d1 = 0.0;  /* ruido numerico: clamp */
            arr_push4(d1, d2, d3, d4);
        }
    }

    /* 3) Promedios */
    double avg1 = arr_avg(s_arr1, s_arr_count);
    double avg2 = arr_avg(s_arr2, s_arr_count);
    double avg3 = arr_avg(s_arr3, s_arr_count);
    double avg4 = arr_avg(s_arr4, s_arr_count);
    (void)avg1;  /* arr1 se almacena como referencia; el ancla es poly_t[0] */

    /* 4) Prediccion final */
    double final_t[4];
    int    final_ok[4];

    if (s_arr_count >= 3 && poly_ok[0] && avg2 > 0.0 && avg3 > 0.0 && avg4 > 0.0) {
        final_t[0]  = poly_t[0];        final_ok[0] = 1;
        final_t[1]  = final_t[0] + avg2; final_ok[1] = 1;
        final_t[2]  = final_t[1] + avg3; final_ok[2] = 1;
        final_t[3]  = final_t[2] + avg4; final_ok[3] = 1;
    } else {
        for (int i = 0; i < 4; ++i) {
            final_t[i]  = poly_t[i];
            final_ok[i] = poly_ok[i];
        }
    }

    /* 5) Guardar */
    for (int i = 0; i < 4; ++i) {
        s_frozen_ok[i]       = final_ok[i];
        s_frozen_pred_sec[i] = final_t[i];
        s_frozen_dates[i][0] = '\0';
        if (final_ok[i] && final_t[i] > 0.0) {
            time_t wall = s_calc_start_wall + (time_t)llround(final_t[i]);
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
    size_t len = strlen(app->input_str);
    if (g_cursor_pos > len) g_cursor_pos = len;

    if (e->type == SDL_MOUSEBUTTONDOWN && e->button.button == SDL_BUTTON_LEFT) {
        int mx = e->button.x, my = e->button.y;
        if (mx >= 50 && mx < APP_WIDTH - 50 && my >= 50 && my < 90) {
            int x = input_start_x(app);
            size_t best = 0;
            int best_dist = abs(mx - x);
            for (size_t i = 1; i <= len; ++i) {
                int px = x + digit_prefix_width(app, i);
                int dist = abs(mx - px);
                if (dist < best_dist) { best_dist = dist; best = i; }
            }
            g_cursor_pos = best;
            cursor_wake();
        }
        return;
    }
    if (e->type == SDL_TEXTINPUT) {
        if (insert_digits(app, e->text.text) > 0) input_changed(app);
        return;
    }
    if (e->type != SDL_KEYDOWN) return;
    SDL_Keycode k = e->key.keysym.sym;
    SDL_Keymod mod = SDL_GetModState();
    switch (k) {
        case SDLK_LEFT:
            if (g_cursor_pos > 0) --g_cursor_pos;
            cursor_wake();
            break;
        case SDLK_RIGHT:
            if (g_cursor_pos < len) ++g_cursor_pos;
            cursor_wake();
            break;
        case SDLK_HOME:
            g_cursor_pos = 0; cursor_wake(); break;
        case SDLK_END:
            g_cursor_pos = len; cursor_wake(); break;
        case SDLK_BACKSPACE:
            if (g_cursor_pos > 0) {
                memmove(app->input_str + g_cursor_pos - 1,
                        app->input_str + g_cursor_pos,
                        len - g_cursor_pos + 1);
                --g_cursor_pos;
                input_changed(app);
            }
            break;
        case SDLK_DELETE:
            if (g_cursor_pos < len) {
                memmove(app->input_str + g_cursor_pos,
                        app->input_str + g_cursor_pos + 1,
                        len - g_cursor_pos);
                input_changed(app);
            }
            break;
        case SDLK_a:
            if (mod & KMOD_CTRL) {
                app->input_str[0] = '\0'; g_cursor_pos = 0; input_changed(app);
            }
            break;
        case SDLK_c:
            if (mod & KMOD_CTRL) SDL_SetClipboardText(app->input_str);
            break;
        case SDLK_v:
            if (mod & KMOD_CTRL) {
                char *clip = SDL_GetClipboardText();
                if (clip) {
                    if (insert_digits(app, clip) > 0) input_changed(app);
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
    draw_text(app, app->font, display, col, text_x + (has_input ? 0 : 10), text_y);

    if (!busy && app->font) {
        Uint32 now = SDL_GetTicks();
        if (now - g_last_blink > 500) {
            g_last_blink     = now;
            g_cursor_visible = !g_cursor_visible;
        }
        if (g_cursor_visible) {
            size_t len = strlen(app->input_str);
            if (g_cursor_pos > len) g_cursor_pos = len;
            int cx = text_x + digit_prefix_width(app, g_cursor_pos) + 2;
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
    /* Fixed vertical positions: draw_text returns width, not height. */
    char label[APP_INPUT_MAX + 32];
    snprintf(label, sizeof(label), "pi(%s) =", local_x);
    draw_text(app, app->font, label, cyan, 60, 218);
    TTF_Font *fbig = app->font_big ? app->font_big : app->font;
    /* Long decimal results fit better with the regular font. */
    if (strlen(local_result) > 35) fbig = app->font;
    draw_text(app, fbig, local_result, white, 60, 247);

    char timebuf[16];
    fmt_elapsed(app->elapsed_sec, timebuf, sizeof(timebuf));
    char tbuf[64];
    snprintf(tbuf, sizeof(tbuf), "Tiempo total: %s", timebuf);
    draw_text(app, app->font, tbuf, white, 60, 288);
}

/* ============================================================================
 *  fmt_faltan
 *  ---------------------------------------------------------------------------
 *  Formatea una duracion como "Faltan X A Y M Z D HH:MM:SS".
 *  Convenciones: 1 anio = 365 dias, 1 mes = 30 dias.
 *  Negativos -> todos los campos a cero.
 *  Clamp superior a 9999 anios para acotar la salida y evitar warnings
 *  de truncation y valores absurdos si llegara un sec enorme.
 * ============================================================================
 */
static void fmt_faltan(double sec, char *buf, size_t n)
{
    const double MAX_SEC = 9999.0 * 365.0 * 86400.0; /* ~9999 anios */

    if (sec < 0.0)     sec = 0.0;
    if (sec > MAX_SEC) sec = MAX_SEC;

    long total = (long)sec;

    long anios = total / (365L * 86400L);
    total -= anios * 365L * 86400L;

    long meses = total / (30L * 86400L);
    total -= meses * 30L * 86400L;

    long dias  = total / 86400L;
    total -= dias * 86400L;

    long horas = total / 3600L;
    long mins  = (total % 3600L) / 60L;
    long segs  = total % 60L;

    /* Clamps defensivos: cada if en su propia linea para evitar
     * -Wmisleading-indentation. */
    if (horas < 0) horas = 0;
    if (horas > 23) horas = 23;
    if (mins  < 0) mins  = 0;
    if (mins  > 59) mins  = 59;
    if (segs  < 0) segs  = 0;
    if (segs  > 59) segs  = 59;

    snprintf(buf, n, "Faltan %ld A %ld M %ld D %02ld:%02ld:%02ld",
             anios, meses, dias, horas, mins, segs);
}

/* ============================================================================
 *  render_status
 *  ---------------------------------------------------------------------------
 *  Linea 1 (siempre):
 *    "Segundo N | ln(x) - ln(phi) = <live> | Tiempo: HH:MM:SS"
 *
 *  Lineas 2-5 (fechas):
 *    - Ciclo 0, e in [0, 3): "Recolectando muestras (N/3)..."
 *    - Al tomar la 3a muestra (e ~ 3.0, inicio del segundo 4):
 *        compute_and_freeze() -> ajuste cuadratico + push a arrays +
 *        promedio de ultimos 15 -> 4 fechas congeladas.
 *    - Cada fila:
 *        "T=<target>  <YYYY-MM-DD HH:MM:SS>  Faltan X A Y M Z D HH:MM:SS"
 *
 *  Al cruzar e >= 4.0: solo se resetea el reloj del ciclo y el contador
 *  de muestras. Las fechas NO se recomputan aqui (ya se actualizaron al
 *  inicio del segundo 4).
 *
 *  Debajo de todo: mensaje temporal de estado (guardar/cargar/pausa/backup).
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
    /* Sin calculo: sesion cargada (si hay) + mensaje temporal             */
    /* ------------------------------------------------------------------ */
    if (!calc) {
        char timebuf[16];
        fmt_elapsed(app->elapsed_sec, timebuf, sizeof(timebuf));

        if (app->loaded_phi_ops > 0 && app->loaded_log_x > 0.0) {
            double saved = app->loaded_log_x
                         - log((double)app->loaded_phi_ops);
            char buf[192];
            snprintf(buf, sizeof(buf),
                     "Sesion cargada | ln(x) - ln(phi) = %.7f | Tiempo: %s",
                     saved, timebuf);
            draw_text(app, app->font, buf, yellow, 60, 345);
            render_status_message(app, 372);
            return;
        }

        render_status_message(app, 345);
        return;
    }

    /* ------------------------------------------------------------------ */
    /* Con calculo: manejo del ciclo de 4s                                 */
    /* ------------------------------------------------------------------ */
    Uint32 now = SDL_GetTicks();
    double e   = (double)(now - s_cycle_start_ms) / 1000.0;

    /* Fin del ciclo: solo resetear reloj y contador. Las fechas ya se
     * actualizaron al inicio del segundo 4 (e ~ 3.0). */
    if (e >= 4.0) {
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

    /* Muestras al cruzar e = 1, 2, 3. Al tomar la 3a (inicio del segundo 4),
     * computar y congelar fechas inmediatamente. */
    if (s_sample_count < 3 && cur > 0 &&
        e >= (double)(s_sample_count + 1)) {
        int idx = s_sample_count;
        s_sample_t[idx] = cycle_start_global + e;
        s_sample_v[idx] = live_val;
        s_sample_count++;

        if (s_sample_count == 3) {
            compute_and_freeze();
        }
    }

    int segundo = (int)floor(e) + 1;
    if (segundo < 1) segundo = 1;
    if (segundo > 4) segundo = 4;

    /* Linea 1: live + tiempo total activo */
    char timebuf[16];
    fmt_elapsed(app->elapsed_sec, timebuf, sizeof(timebuf));

    char line1[192];
    snprintf(line1, sizeof(line1),
             "Segundo %d | ln(x) - ln(phi) = %.7f | Tiempo: %s",
             segundo, live_val, timebuf);
    draw_text(app, app->font, line1, yellow, 60, 345);

    /* Lineas 2-5: fechas congeladas o mensaje de recoleccion */
    const int y_dates = 372;
    const int y_step  = 22;
    int y_after;

    if (!s_has_frozen) {
        char msg[96];
        snprintf(msg, sizeof(msg),
                 "Recolectando muestras (%d/3)...", s_sample_count);
        draw_text(app, app->font, msg, yellow, 60, y_dates);
        y_after = y_dates + y_step;
    } else {
        /* cur_elapsed en coordenada global (segundos desde s_calc_start_ms) */
        double cur_elapsed = (double)(now - s_calc_start_ms) / 1000.0;

        for (int i = 0; i < 4; ++i) {
            /* line[512]: GCC no puede trazar que dateptr viene de un buffer
             * de 32 bytes, asi que asume peor caso ~271 bytes. 512 sobra. */
            char line[512];
            const char *dateptr = s_frozen_ok[i]
                ? s_frozen_dates[i]
                : "n/a";

            char restbuf[128];
            snprintf(restbuf, sizeof(restbuf), "n/a");
            if (s_frozen_ok[i] && s_frozen_pred_sec[i] > 0.0) {
                double rest = s_frozen_pred_sec[i] - cur_elapsed;
                if (rest < 0.0) rest = 0.0;
                fmt_faltan(rest, restbuf, sizeof(restbuf));
            }

            snprintf(line, sizeof(line), "T=%2d  %s  %s",
                     s_frozen_targets[i], dateptr, restbuf);
            draw_text(app, app->font, line, yellow,
                      60, y_dates + i * y_step);
        }
        y_after = y_dates + 4 * y_step;
    }

    render_status_message(app, y_after + 6);
}

void input_field_render(AppState *app)
{
    if (!app || !app->renderer) return;
    render_input_box(app);
    render_result(app);
    render_status(app);
}
