/* checkpoint.c */
#include "checkpoint.h"
#include <stdio.h>

int checkpoint_save(const Checkpoint *cp, const char *path) {
    FILE *f = fopen(path, "w");
    if (!f) return -1;
    fprintf(f, "%d %lu\n", cp->phase, cp->idx);
    fclose(f);
    return 0;
}

int checkpoint_load(Checkpoint *cp, const char *path) {
    FILE *f = fopen(path, "r");
    if (!f) return -1;
    fscanf(f, "%d %lu", &cp->phase, &cp->idx);
    fclose(f);
    return 0;
}
