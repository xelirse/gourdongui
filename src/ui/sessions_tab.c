#include "sessions_tab.h"
#include "app.h"
#include "session/session.h"
#include "core/gourdon.h"

#include <SDL2/SDL.h>
#include <SDL2/SDL_ttf.h>
#include <stdatomic.h>
#include <stdio.h>
#include <string.h>
#include <time.h>

#define LIST_ROWS 12
#define ROW_H     34
#define LIST_Y0   90

static SessionEntry s_list[SESSION_MAX_LIST];
static int          s_count = 0;
static int          s_sel = -1;
static int          s_scroll = 0;
static int          s_confirm_idx = -1;
static Uint32       s_confirm_until = 0;

/* -------------------------------------------------------------------------- */
/*  Geometria                                                                 */
/* -------------------------------------------------------------------------- */
static SDL_Rect row_rect(int visible_idx)
{
    return (SDL_Rect){50, LIST_Y0 + visible_idx * ROW_H,
                      APP_WIDTH - 100, ROW_H - 4};
}
static SDL_Rect btn_cargar(void)   { return (SDL_Rect){50,  520, 140, 34}; }
static SDL_Rect btn_guardar(void)  { return (SDL_Rect){200, 520, 140, 34}; }
static SDL_Rect btn_liberar(void)  { return (SDL_Rect){350, 520, 140, 34}; }
static SDL_Rect btn_nueva(void)    { return (SDL_Rect){500, 520, 160, 34}; }
static SDL_Rect btn_refresh(void)  { return (SDL_Rect){APP_WIDTH - 170, 50, 120, 28}; }

static int pt_in_rect(int x, int y, SDL_Rect r)
{
    return x >= r.x && x < r.x + r.w && y >= r.y && y < r.y + r.h;
}

/* -------------------------------------------------------------------------- */
/*  Helpers                                                                   */
/* -------------------------------------------------------------------------- */
static void sessions_dir_of(AppState *app, char *out, size_t n)
{
    snprintf(out, n, "%s", app->session_file);
    char *slash = strrchr(out, '/');
    if (slash) *slash = '\0';
    else       snprintf(out, n, "sessions");
}

static void refresh_list(AppState *app)
{
    char dir[APP_SESSION_PATH_MAX];
    sessions_dir_of(app, dir, sizeof(dir));
    s_count = session_list_dir(dir, s_list, SESSION_MAX_LIST);

    if (s_sel >= s_count) s_sel = s_count - 1;
    if (s_sel < 0 && s_count > 0) s_sel = 0;

    int max_scroll = s_count - LIST_ROWS;
    if (max_scroll < 0) max_scroll = 0;
    if (s_scroll > max_scroll) s_scroll = max_scroll;
    if (s_scroll < 0) s_scroll = 0;
}

void sessions_tab_enter(AppState *app)
{
    (void)app;
    refresh_list(app);
    s_confirm_idx = -1;
}

/* -------------------------------------------------------------------------- */
/*  Acciones                                                                  */
/* -------------------------------------------------------------------------- */
static void action_cargar(AppState *app, int idx)
{
    if (idx < 0 || idx >= s_count) return;
    const char *path = s_list[idx].path;

    if (atomic_load(&app->calculating)) {
        atomic_store(&app->calc_continue, false);
        atomic_store(&app->paused, false);
        snprintf(app->session_file, APP_SESSION_PATH_MAX, "%s", path);
        app->pending_load = 1;
        app_set_status_timed(app, "Cancelando para cargar...", 2500);
        return;
    }

    snprintf(app->session_file, APP_SESSION_PATH_MAX, "%s", path);
    if (session_load(app, app->session_file) == 0) {
        /* session_load restores the saved result when one is available. */
        if (atomic_load(&app->has_result))
            app_set_status_timed(app,
                "Sesion completada: resultado restaurado", 3500);
        else if (app->loaded_resumable)
            app_set_status_timed(app,
                "Sesion cargada (reanudable): Enter o Space", 3500);
        else
            app_set_status_timed(app,
                "Sesion cargada (sin resultado guardado)", 3500);
        app->tab = 0;   /* volver a calculadora para ver la x cargada */
    } else {
        app_set_status_timed(app, "Error al cargar sesion", 2500);
    }
}

static void action_guardar(AppState *app)
{
    if (session_save(app, app->session_file) == 0) {
        app_set_status_timed(app, "Sesion guardada", 2500);
        refresh_list(app);
    } else {
        app_set_status_timed(app, "Error al guardar sesion", 2500);
    }
}

static void action_liberar(AppState *app, int idx)
{
    if (idx < 0 || idx >= s_count) return;

    Uint32 now = SDL_GetTicks();
    int armed = (s_confirm_idx == idx) &&
                !SDL_TICKS_PASSED(now, s_confirm_until);

    if (armed) {
        if (session_delete_file(s_list[idx].path) == 0) {
            app_set_status_timed(app, "Sesion liberada", 2500);
            s_confirm_idx = -1;
            refresh_list(app);
        } else {
            app_set_status_timed(app, "Error al liberar sesion", 2500);
        }
    } else {
        s_confirm_idx   = idx;
        s_confirm_until = now + 3000;
        app_set_status_timed(app,
            "Pulsa Liberar de nuevo para confirmar", 3000);
    }
}

static void action_nueva(AppState *app)
{
    if (atomic_load(&app->calculating)) {
        atomic_store(&app->calc_continue, false);
        atomic_store(&app->paused, false);
        app->pending_new = 1;
        app_set_status_timed(app,
            "Cancelando para nueva sesion...", 2500);
        return;
    }
    app_reset_for_new_session(app);
    app_set_status_timed(app, "Nueva sesion creada", 2500);
    refresh_list(app);
}

/* -------------------------------------------------------------------------- */
/*  Eventos                                                                   */
/* -------------------------------------------------------------------------- */
void sessions_tab_handle_event(AppState *app, const SDL_Event *e)
{
    if (!app || !e) return;

    if (e->type == SDL_MOUSEWHEEL) {
        s_scroll -= e->wheel.y;
        int max_scroll = s_count - LIST_ROWS;
        if (max_scroll < 0) max_scroll = 0;
        if (s_scroll < 0) s_scroll = 0;
        if (s_scroll > max_scroll) s_scroll = max_scroll;
        return;
    }

    if (e->type == SDL_MOUSEBUTTONDOWN && e->button.button == SDL_BUTTON_LEFT) {
        int mx = e->button.x;
        int my = e->button.y;

        for (int i = 0; i < LIST_ROWS; ++i) {
            int idx = s_scroll + i;
            if (idx >= s_count) break;
            if (pt_in_rect(mx, my, row_rect(i))) {
                s_sel = idx;
                s_confirm_idx = -1;
                return;
            }
        }
        if (pt_in_rect(mx, my, btn_cargar()))  { action_cargar(app, s_sel); return; }
        if (pt_in_rect(mx, my, btn_guardar())) { action_guardar(app);      return; }
        if (pt_in_rect(mx, my, btn_liberar())) { action_liberar(app, s_sel); return; }
        if (pt_in_rect(mx, my, btn_nueva()))   { action_nueva(app);        return; }
        if (pt_in_rect(mx, my, btn_refresh())) { refresh_list(app);        return; }
        return;
    }

    if (e->type == SDL_KEYDOWN) {
        SDL_Keycode k = e->key.keysym.sym;
        switch (k) {
            case SDLK_UP:
                if (s_sel > 0) {
                    s_sel--;
                    if (s_sel < s_scroll) s_scroll = s_sel;
                }
                break;
            case SDLK_DOWN:
                if (s_sel < s_count - 1) {
                    s_sel++;
                    if (s_sel >= s_scroll + LIST_ROWS)
                        s_scroll = s_sel - LIST_ROWS + 1;
                }
                break;
            case SDLK_RETURN:
                action_cargar(app, s_sel);
                break;
            case SDLK_DELETE:
                action_liberar(app, s_sel);
                break;
            case SDLK_g:
                action_guardar(app);
                break;
            case SDLK_n:
                action_nueva(app);
                break;
            case SDLK_F5:
                refresh_list(app);
                break;
            default:
                break;
        }
    }
}

/* -------------------------------------------------------------------------- */
/*  Render                                                                    */
/* -------------------------------------------------------------------------- */
static void fill_rect(SDL_Renderer *r, SDL_Rect rc,
                      Uint8 R, Uint8 G, Uint8 B, Uint8 A)
{
    SDL_SetRenderDrawColor(r, R, G, B, A);
    SDL_RenderFillRect(r, &rc);
}
static void draw_rect(SDL_Renderer *r, SDL_Rect rc,
                      Uint8 R, Uint8 G, Uint8 B, Uint8 A)
{
    SDL_SetRenderDrawColor(r, R, G, B, A);
    SDL_RenderDrawRect(r, &rc);
}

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

static void fmt_elapsed(double sec, char *buf, size_t n)
{
    int total = (int)sec;
    if (total < 0) total = 0;
    int hh = total / 3600;
    int mm = (total % 3600) / 60;
    int ss = total % 60;
    snprintf(buf, n, "%02d:%02d:%02d", hh, mm, ss);
}

void sessions_tab_render(AppState *app)
{
    if (!app || !app->renderer) return;
    SDL_Renderer *r = app->renderer;

    SDL_Color white  = {255, 255, 255, 255};
    SDL_Color grey   = {160, 160, 160, 255};
    SDL_Color cyan   = {100, 200, 255, 255};
    SDL_Color yellow = {255, 200, 100, 255};

    /* Cabecera */
    char dir[APP_SESSION_PATH_MAX];
    sessions_dir_of(app, dir, sizeof(dir));
    char hdr[512];
    snprintf(hdr, sizeof(hdr), "Sesiones en %s/  (%d)", dir, s_count);
    draw_text(app, app->font, hdr, white, 60, 56);

    /* Boton Refrescar */
    SDL_Rect rr = btn_refresh();
    fill_rect(r, rr, 70, 70, 70, 255);
    draw_rect(r, rr, 200, 200, 200, 255);
    draw_text(app, app->font, "Refrescar", white, rr.x + 12, rr.y + 4);

    /* Lista */
    if (s_count == 0) {
        draw_text(app, app->font, "(no hay sesiones)", grey,
                  60, LIST_Y0 + 20);
    } else {
        for (int i = 0; i < LIST_ROWS; ++i) {
            int idx = s_scroll + i;
            if (idx >= s_count) break;

            SessionEntry *e = &s_list[idx];
            SDL_Rect rc = row_rect(i);
            if (idx == s_sel)
                fill_rect(r, rc, 50, 80, 120, 255);
            else
                fill_rect(r, rc, 50, 50, 50, 255);
            draw_rect(r, rc, 100, 100, 100, 255);

            char timebuf[16];
            fmt_elapsed(e->elapsed_sec, timebuf, sizeof(timebuf));

            /* x truncada a 20 chars para no romper el layout */
            char xbuf[24];
            if (e->x[0]) {
                if (strlen(e->x) > 20)
                    snprintf(xbuf, sizeof(xbuf), "%.17s...", e->x);
                else
                    snprintf(xbuf, sizeof(xbuf), "%s", e->x);
            } else {
                snprintf(xbuf, sizeof(xbuf), "-");
            }

            char line[512];
            snprintf(line, sizeof(line),
                     "%s %-26s  x=%-20s  %6.2f%%  %s",
                     e->resumable ? "[R]" : "   ",
                     e->name, xbuf,
                     e->progress * 100.0, timebuf);

            draw_text(app, app->font, line,
                      idx == s_sel ? white : cyan,
                      rc.x + 8, rc.y + 6);
        }

        if (s_count > LIST_ROWS) {
            char sc[64];
            snprintf(sc, sizeof(sc), "scroll %d-%d / %d",
                     s_scroll + 1,
                     s_scroll + LIST_ROWS <= s_count
                        ? s_scroll + LIST_ROWS : s_count,
                     s_count);
			draw_text(app, app->font, sc, grey,
					  APP_WIDTH - 350, LIST_Y0 - 20);
        }
    }

    /* Botones */
    SDL_Rect bc = btn_cargar();
    fill_rect(r, bc, s_sel >= 0 ? 60 : 40,
                     s_sel >= 0 ? 100 : 40,
                     s_sel >= 0 ? 60 : 40, 255);
    draw_rect(r, bc, 200, 200, 200, 255);
    draw_text(app, app->font, "Cargar", white,
              bc.x + 40, bc.y + 7);

    SDL_Rect bg = btn_guardar();
    fill_rect(r, bg, 60, 60, 90, 255);
    draw_rect(r, bg, 200, 200, 200, 255);
    draw_text(app, app->font, "Guardar", white,
              bg.x + 38, bg.y + 7);

    SDL_Rect bl = btn_liberar();
    int armed = (s_confirm_idx == s_sel) &&
                !SDL_TICKS_PASSED(SDL_GetTicks(), s_confirm_until);
    if (armed) fill_rect(r, bl, 140, 40, 40, 255);
    else       fill_rect(r, bl, 80, 60, 60, 255);
    draw_rect(r, bl, 200, 200, 200, 255);
    draw_text(app, app->font, armed ? "Confirmar" : "Liberar",
              white, bl.x + 30, bl.y + 7);

    SDL_Rect bn = btn_nueva();
    fill_rect(r, bn, 60, 90, 60, 255);
    draw_rect(r, bn, 200, 200, 200, 255);
    draw_text(app, app->font, "Nueva sesion", white,
              bn.x + 22, bn.y + 7);

    /* Mensaje temporal */
    if (app->status_str[0]) {
        if (app->status_expire_ms != 0 &&
            SDL_TICKS_PASSED(SDL_GetTicks(), app->status_expire_ms)) {
            app->status_str[0]    = '\0';
            app->status_expire_ms = 0;
        } else {
            draw_text(app, app->font, app->status_str,
                      yellow, 60, 570);
        }
    }
}
