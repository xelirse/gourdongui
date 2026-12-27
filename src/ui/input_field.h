/* ============================================================================
 *  src/ui/input_field.h
 *  ---------------------------------------------------------------------------
 *  Campo de texto para x + área de resultado debajo.
 *
 *  - input_field_handle_event(): procesa SDL_TEXTINPUT y SDL_KEYDOWN.
 *  - input_field_render():       dibuja el campo y el resultado de π(x).
 * ============================================================================
 */

#ifndef INPUT_FIELD_H
#define INPUT_FIELD_H

#include "../app.h"
#include <SDL2/SDL.h>

#ifdef __cplusplus
extern "C" {
#endif

void input_field_handle_event(AppState *app, const SDL_Event *e);
void input_field_render(AppState *app);

#ifdef __cplusplus
}
#endif

#endif /* INPUT_FIELD_H */
