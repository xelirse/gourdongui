/* checkpoint.h */
#ifndef CHECKPOINT_H
#define CHECKPOINT_H
#include <gmp.h>
typedef struct {
    int phase;          /* 1=A, 2=B, 3=C, 4=D */
    unsigned long idx;  /* índice dentro de la fase */
} Checkpoint;

int  checkpoint_save(const Checkpoint *cp, const char *path);
int  checkpoint_load(Checkpoint *cp, const char *path);
#endif
