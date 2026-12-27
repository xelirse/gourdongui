/* session.h */
#ifndef SESSION_H
#define SESSION_H
#include "../../src/app.h"
int  session_save(AppState *app, const char *path);
int  session_load(AppState *app, const char *path);
#endif
