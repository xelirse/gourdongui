/* ============================================================================
 *  src/ui/progress_bar.c
 *  ---------------------------------------------------------------------------
 *  Barra de progreso con porcentaje a 4 decimales.
 * ============================================================================
 */

#include "progress_bar.h"
#include "app.h"
#include <SDL2/SDL.h>
#include <stdio.h>

void progress_bar_render(AppState *app)
{
    if (!app || !app->renderer) return;

    SDL_Rect bg = {50, 150, APP_WIDTH - 100, 30};
    SDL_SetRenderDrawColor(app->renderer, 80, 80, 80, 255);
    SDL_RenderFillRect(app->renderer, &bg);

    SDL_Rect fg = bg;
    double p = app->progress;
    if (p < 0.0) p = 0.0;
    if (p > 1.0) p = 1.0;
    fg.w = (int)((double)bg.w * p);
    SDL_SetRenderDrawColor(app->renderer, 0, 200, 100, 255);
    SDL_RenderFillRect(app->renderer, &fg);

    if (!app->font) return;

    char txt[64];
    snprintf(txt, sizeof(txt), "Progreso: %.4f%%", p * 100.0);

    SDL_Color white = {255, 255, 255, 255};
    SDL_Surface *s = TTF_RenderUTF8_Blended(app->font, txt, white);
    if (s) {
        SDL_Texture *t = SDL_CreateTextureFromSurface(app->renderer, s);
        if (t) {
            SDL_Rect dst = {60, 155, s->w, s->h};
            SDL_RenderCopy(app->renderer, t, NULL, &dst);
            SDL_DestroyTexture(t);
        }
        SDL_FreeSurface(s);
    }
}
