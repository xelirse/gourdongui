#include "app.h"

int main(int argc, char **argv) {
    AppState app = {0};
    const char *session = (argc > 1) ? argv[1] : "sessions/default.json";

    if (app_init(&app, session) != 0) return 1;
    app_run(&app);
    app_shutdown(&app);
    return 0;
}
