#ifndef GOURDON_H
#define GOURDON_H

#include <gmp.h>
#include <stdatomic.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define GOURDON_PHI_STACK_MAX 8192

typedef struct {
    uint64_t x;
    uint32_t s;
    uint8_t  state;   /* 0 = enter, 1 = left child done, 2 = right child done */
    uint64_t sum;
} GourdonPhiFrame;

typedef struct {
    int      valid;
    uint64_t x_top;
    uint32_t a_top;
    int      depth;
    uint64_t reg;
    uint64_t phi_ops; /* ops al momento del snapshot */
    GourdonPhiFrame frames[GOURDON_PHI_STACK_MAX];
} GourdonPhiCheckpoint;

typedef struct {
    int      valid;
    uint64_t x;
    uint64_t i;
    uint64_t sum;
    uint64_t phi_ops;
    double   progress;   /* 0.20 + 0.80*(i-a)/(b-a) al momento del checkpoint */
} GourdonCheckpoint;

void gourdon_pi_bigint(const mpz_t x, mpz_t result,
                       double *progress, atomic_bool *paused,
                       atomic_bool *running);

const char *gourdon_get_phase_name(void);
uint64_t    gourdon_get_phi_ops(void);
uint64_t    gourdon_get_phi_ops_estimate(void);
uint32_t    gourdon_get_main_loop_done(void);
uint32_t    gourdon_get_main_loop_total(void);
double      gourdon_get_log_x(void);
int         gourdon_is_in_top_phi(void);

void gourdon_checkpoint_get(GourdonCheckpoint *out);
void gourdon_checkpoint_set_resume(const GourdonCheckpoint *in);
void gourdon_checkpoint_set_live(const GourdonCheckpoint *in);
void gourdon_checkpoint_clear_resume(void);
void gourdon_checkpoint_clear_live(void);

void gourdon_phi_checkpoint_get(GourdonPhiCheckpoint *out);
void gourdon_phi_checkpoint_set_resume(const GourdonPhiCheckpoint *in);
void gourdon_phi_checkpoint_clear_resume(void);
void gourdon_phi_checkpoint_clear_live(void);

void gourdon_phi_snapshot_request(void);
int  gourdon_phi_snapshot_ready(void);

/* Devuelve 1 si hay un checkpoint valido (loop o phi) para esta x. */
int gourdon_has_resume_for_x(const mpz_t x);

#ifdef __cplusplus
}
#endif

#endif /* GOURDON_H */
