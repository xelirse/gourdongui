/* button.c */
#include "button.h"

void button_render(AppState *app, const char *label) {
    SDL_Color white = {200, 200, 200, 255};
    SDL_Surface *s = TTF_RenderText_Blended(app->font, label, white);
    if (s) {
        SDL_Texture *t = SDL_CreateTextureFromSurface(app->renderer, s);
        SDL_Rect dst = {50, APP_HEIGHT - 50, s->w, s->h};
        SDL_RenderCopy(app->renderer, t, NULL, &dst);
        SDL_DestroyTexture(t);
        SDL_FreeSurface(s);
    }
}
