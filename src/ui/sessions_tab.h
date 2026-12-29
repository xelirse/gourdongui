#ifndef SESSIONS_TAB_H
#define SESSIONS_TAB_H

#include "../app.h"
#include <SDL2/SDL.h>

void sessions_tab_enter(AppState *app);
void sessions_tab_handle_event(AppState *app, const SDL_Event *e);
void sessions_tab_render(AppState *app);

#endif /* SESSIONS_TAB_H */
