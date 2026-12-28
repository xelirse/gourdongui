#include "gourdon.h"
#include "sieve.h"

#include <math.h>
#include <pthread.h>
#include <stdarg.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#if defined(__has_include)
#  if __has_include("util/logger.h")
#    include "util/logger.h"
#    define GOURDON_HAS_LOGGER 1
#  endif
#endif

#ifndef GOURDON_HAS_LOGGER
static void gourdon_log_warn(const char *fmt, ...)
{ va_list a; fprintf(stderr,"[WARN] "); va_start(a,fmt); vfprintf(stderr,fmt,a); va_end(a); fputc('\n',stderr); }
static void gourdon_log_error(const char *fmt, ...)
{ va_list a; fprintf(stderr,"[ERROR] "); va_start(a,fmt); vfprintf(stderr,fmt,a); va_end(a); fputc('\n',stderr); }
static void gourdon_log_info(const char *fmt, ...)
{ va_list a; fprintf(stderr,"[INFO] "); va_start(a,fmt); vfprintf(stderr,fmt,a); va_end(a); fputc('\n',stderr); }
#  define LOG_WARN  gourdon_log_warn
#  define LOG_ERROR gourdon_log_error
#  define LOG_INFO  gourdon_log_info
#endif

#define WARN_X_SECONDS    100000000000ULL
#define WARN_X_MINUTES    1000000000000ULL
#define WARN_X_HOURS      100000000000000ULL
#define WARN_X_DAYS       10000000000000000ULL

#define LEHMER_CACHE_BITS 22u
#define LEHMER_CACHE_SIZE (1ULL << LEHMER_CACHE_BITS)
#define PHI_CACHE_BITS    23u
#define PHI_CACHE_SIZE    (1ULL << PHI_CACHE_BITS)
#define PHI_TABLE_X       100000u
#define PHI_TABLE_S       30u

typedef enum {
	PHASE_IDLE = 0, PHASE_SIEVE, PHASE_PHI_TABLE, PHASE_ABC,
	PHASE_PHI, PHASE_LOOP, PHASE_APPROX, PHASE_CANCEL, PHASE_DONE,
} GourdonPhase;

static _Atomic int      g_phase             = PHASE_IDLE;
static _Atomic uint64_t g_phi_ops           = 0;
static _Atomic uint64_t g_phi_ops_est       = 0;
static _Atomic uint64_t g_phi_ops_at_loop   = 0;
static _Atomic uint32_t g_loop_total        = 0;
static _Atomic uint32_t g_loop_done         = 0;
static _Atomic double   g_log_x             = 0.0;

static pthread_mutex_t   g_cp_mutex     = PTHREAD_MUTEX_INITIALIZER;
static GourdonCheckpoint g_cp           = {0};
static GourdonCheckpoint g_resume_cp    = {0};

static GourdonPhiCheckpoint *g_phi_cp        = NULL;
static GourdonPhiCheckpoint *g_phi_resume_cp = NULL;

static _Atomic int g_snap_requested = 0;
static _Atomic int g_snap_ready     = 0;

static const char *phase_names[] = {
	"idle", "tamiz", "tabla phi", "a, b, c", "phi(x,a)",
	"bucle principal", "aproximacion R(x)", "cancelado", "completado"
};

const char *gourdon_get_phase_name(void)
{
	int p = atomic_load_explicit(&g_phase, memory_order_relaxed);
	int n = (int)(sizeof(phase_names) / sizeof(phase_names[0]));
	return (p < 0 || p >= n) ? "?" : phase_names[p];
}

uint64_t gourdon_get_phi_ops(void)       { return atomic_load_explicit(&g_phi_ops, memory_order_relaxed); }
uint64_t gourdon_get_phi_ops_estimate(void){ return atomic_load_explicit(&g_phi_ops_est, memory_order_relaxed); }
uint32_t gourdon_get_main_loop_done(void) { return atomic_load_explicit(&g_loop_done, memory_order_relaxed); }
uint32_t gourdon_get_main_loop_total(void){ return atomic_load_explicit(&g_loop_total, memory_order_relaxed); }
double   gourdon_get_log_x(void)          { return atomic_load_explicit(&g_log_x, memory_order_relaxed); }
int      gourdon_is_in_top_phi(void)
{
	return atomic_load_explicit(&g_phase, memory_order_relaxed) == PHASE_PHI;
}

void gourdon_checkpoint_get(GourdonCheckpoint *out)
{ pthread_mutex_lock(&g_cp_mutex); *out = g_cp; pthread_mutex_unlock(&g_cp_mutex); }
void gourdon_checkpoint_set_resume(const GourdonCheckpoint *in)
{ pthread_mutex_lock(&g_cp_mutex); g_resume_cp = *in; pthread_mutex_unlock(&g_cp_mutex); }
void gourdon_checkpoint_set_live(const GourdonCheckpoint *in)
{ pthread_mutex_lock(&g_cp_mutex); g_cp = *in; pthread_mutex_unlock(&g_cp_mutex); }
void gourdon_checkpoint_clear_resume(void)
{ pthread_mutex_lock(&g_cp_mutex); memset(&g_resume_cp,0,sizeof(g_resume_cp)); pthread_mutex_unlock(&g_cp_mutex); }
void gourdon_checkpoint_clear_live(void)
{ pthread_mutex_lock(&g_cp_mutex); memset(&g_cp,0,sizeof(g_cp)); pthread_mutex_unlock(&g_cp_mutex); }

static void ensure_phi_buffers(void)
{
	pthread_mutex_lock(&g_cp_mutex);
	if (!g_phi_cp)        g_phi_cp        = calloc(1, sizeof(*g_phi_cp));
	if (!g_phi_resume_cp) g_phi_resume_cp = calloc(1, sizeof(*g_phi_resume_cp));
	pthread_mutex_unlock(&g_cp_mutex);
}

void gourdon_phi_checkpoint_get(GourdonPhiCheckpoint *out)
{
	if (!out) return;
	ensure_phi_buffers();
	pthread_mutex_lock(&g_cp_mutex);
	if (g_phi_cp) *out = *g_phi_cp;
	else          memset(out, 0, sizeof(*out));
	pthread_mutex_unlock(&g_cp_mutex);
}

void gourdon_phi_checkpoint_set_resume(const GourdonPhiCheckpoint *in)
{
	if (!in) return;
	ensure_phi_buffers();
	pthread_mutex_lock(&g_cp_mutex);
	if (g_phi_resume_cp) *g_phi_resume_cp = *in;
	pthread_mutex_unlock(&g_cp_mutex);
}

void gourdon_phi_checkpoint_clear_resume(void)
{
	ensure_phi_buffers();
	pthread_mutex_lock(&g_cp_mutex);
	if (g_phi_resume_cp) memset(g_phi_resume_cp, 0, sizeof(*g_phi_resume_cp));
	pthread_mutex_unlock(&g_cp_mutex);
}

void gourdon_phi_checkpoint_clear_live(void)
{
	ensure_phi_buffers();
	pthread_mutex_lock(&g_cp_mutex);
	if (g_phi_cp) memset(g_phi_cp, 0, sizeof(*g_phi_cp));
	pthread_mutex_unlock(&g_cp_mutex);
}

void gourdon_phi_snapshot_request(void)
{
	atomic_store_explicit(&g_snap_ready, 0, memory_order_release);
	atomic_store_explicit(&g_snap_requested, 1, memory_order_release);
}

int gourdon_phi_snapshot_ready(void)
{
	return atomic_load_explicit(&g_snap_ready, memory_order_acquire);
}

/* ============================================================================
 *  Contexto
 * ============================================================================
 */

typedef struct { uint64_t x; uint64_t val; int valid; } LehmerCacheEntry;
typedef struct { uint64_t x; uint32_t s; uint64_t val; int valid; } PhiCacheEntry;

typedef struct {
	uint64_t         *primes;
	size_t            nprimes;
	uint64_t          sieve_limit;

	LehmerCacheEntry *lehmer_cache;
	PhiCacheEntry    *phi_cache;

	uint32_t         *phi_table;
	size_t            phi_table_x;
	size_t            phi_table_s;

	atomic_bool      *paused;
	atomic_bool      *running;
	double           *progress;
	uint64_t          op_count;
	uint64_t          phi_ops;
	int               cancelled;

	/* Loop checkpoint consume */
	int               resume_active;
	uint64_t          resume_i;
	uint64_t          resume_sum;
	uint64_t          resume_phi_ops;

	/* Phi stack (iterativa) */
	GourdonPhiFrame  *phi_stack;
	int               phi_stack_cap;
	int               phi_stack_top;
	uint64_t          phi_reg;
	uint64_t          phi_x_top;
	uint32_t          phi_s_top;
	int               phi_in_progress;
	int               phi_is_top_level;
	int               resume_phi_active;
} LehmerCtx;

/* ============================================================================
 *  Utilidades
 * ============================================================================
 */

static int mul_overflow_u64(uint64_t a, uint64_t b, uint64_t *out)
{
	if (a == 0u || b == 0u) { *out = 0u; return 0; }
	if (a > UINT64_MAX / b) return 1;
	*out = a * b;
	return 0;
}

static uint64_t isqrt_u64(uint64_t n)
{
	if (n == 0u) return 0u;
	uint64_t x = n, y = (x + 1u) >> 1;
	while (y < x) { x = y; y = (x + n / x) >> 1; }
	return x;
}

static uint64_t icbrt_u64(uint64_t n)
{
	if (n == 0u) return 0u;
	uint64_t x = (uint64_t)cbrt((double)n);
	if (x == 0u) x = 1u;
	for (;;) {
		uint64_t x2, x3;
		if (mul_overflow_u64(x, x, &x2) || mul_overflow_u64(x2, x, &x3) || x3 > n) {
			if (x == 0u) return 0u;
			x--; continue;
		}
		break;
	}
	for (;;) {
		uint64_t y = x + 1u, y2, y3;
		if (mul_overflow_u64(y, y, &y2) || mul_overflow_u64(y2, y, &y3) || y3 > n) break;
		x = y;
	}
	return x;
}

/* Forward declaration (take_phi_snapshot se define más abajo) */
static void take_phi_snapshot(LehmerCtx *ctx);

static int check_controls(LehmerCtx *ctx)
{
	ctx->op_count++;
	if ((ctx->op_count & 0xFFFu) != 0u) return ctx->cancelled ? 1 : 0;

	while (ctx->paused && ctx->running &&
		   atomic_load_explicit(ctx->paused, memory_order_acquire) &&
		   atomic_load_explicit(ctx->running, memory_order_acquire)
	){
		if (atomic_load_explicit(&g_snap_requested, memory_order_acquire)) {
			// Servir snapshot aunque estemos pausados
			take_phi_snapshot(ctx);
		}
		volatile uint64_t spin = 0u;
		for (uint32_t i = 0u; i < 50000u; ++i) spin += i;
		(void)spin;
	}
	if (ctx->running && !atomic_load_explicit(ctx->running, memory_order_acquire)) {
		ctx->cancelled = 1;
		return 1;
	}
	return 0;
}

static uint64_t pi_bsearch(const LehmerCtx *ctx, uint64_t x)
{
	if (x < 2u || ctx->nprimes == 0u) return 0u;
	size_t lo = 0u, hi = ctx->nprimes;
	while (lo < hi) {
		size_t mid = lo + (hi - lo) / 2u;
		if (ctx->primes[mid] <= x) lo = mid + 1u; else hi = mid;
	}
	return (uint64_t)lo;
}

/* ============================================================================
 *  Caches
 * ============================================================================
 */

static uint64_t mix_u64(uint64_t x)
{
	x ^= x >> 33; x *= 0xff51afd7ed558ccdULL;
	x ^= x >> 33; x *= 0xc4ceb9fe1a85ec53ULL;
	x ^= x >> 33; return x;
}

static int lehmer_cache_get(const LehmerCtx *ctx, uint64_t x, uint64_t *out)
{
	size_t h = (size_t)(mix_u64(x) & (LEHMER_CACHE_SIZE - 1ULL));
	for (size_t i = 0u; i < 8u; ++i) {
		size_t idx = (h + i) & (size_t)(LEHMER_CACHE_SIZE - 1ULL);
		const LehmerCacheEntry *e = &ctx->lehmer_cache[idx];
		if (!e->valid) return 0;
		if (e->x == x) { *out = e->val; return 1; }
	}
	return 0;
}

static void lehmer_cache_put(LehmerCtx *ctx, uint64_t x, uint64_t val)
{
	size_t h = (size_t)(mix_u64(x) & (LEHMER_CACHE_SIZE - 1ULL));
	for (size_t i = 0u; i < 8u; ++i) {
		size_t idx = (h + i) & (size_t)(LEHMER_CACHE_SIZE - 1ULL);
		LehmerCacheEntry *e = &ctx->lehmer_cache[idx];
		if (!e->valid || e->x == x) { e->x = x; e->val = val; e->valid = 1; return; }
	}
	ctx->lehmer_cache[h].x = x; ctx->lehmer_cache[h].val = val; ctx->lehmer_cache[h].valid = 1;
}

static int phi_cache_get(const LehmerCtx *ctx, uint64_t x, uint32_t s, uint64_t *out)
{
	uint64_t key = mix_u64(x ^ ((uint64_t)s * 0x9E3779B97F4A7C15ULL));
	size_t h = (size_t)(key & (PHI_CACHE_SIZE - 1ULL));
	for (size_t i = 0u; i < 8u; ++i) {
		size_t idx = (h + i) & (size_t)(PHI_CACHE_SIZE - 1ULL);
		const PhiCacheEntry *e = &ctx->phi_cache[idx];
		if (!e->valid) return 0;
		if (e->x == x && e->s == s) { *out = e->val; return 1; }
	}
	return 0;
}

static void phi_cache_put(LehmerCtx *ctx, uint64_t x, uint32_t s, uint64_t val)
{
	uint64_t key = mix_u64(x ^ ((uint64_t)s * 0x9E3779B97F4A7C15ULL));
	size_t h = (size_t)(key & (PHI_CACHE_SIZE - 1ULL));
	for (size_t i = 0u; i < 8u; ++i) {
		size_t idx = (h + i) & (size_t)(PHI_CACHE_SIZE - 1ULL);
		PhiCacheEntry *e = &ctx->phi_cache[idx];
		if (!e->valid || (e->x == x && e->s == s)) {
			e->x = x; e->s = s; e->val = val; e->valid = 1; return;
		}
	}
	ctx->phi_cache[h].x = x; ctx->phi_cache[h].s = s;
	ctx->phi_cache[h].val = val; ctx->phi_cache[h].valid = 1;
}

static int phi_table_build(LehmerCtx *ctx, size_t x_limit, size_t s_limit)
{
	size_t max_s = ctx->nprimes + 1u;
	if (s_limit > max_s) s_limit = max_s;
	if (x_limit == 0u || s_limit == 0u) return 0;
	uint32_t *table = (uint32_t *)malloc(x_limit * s_limit * sizeof(uint32_t));
	if (!table) return 0;
	ctx->phi_table = table;
	ctx->phi_table_x = x_limit;
	ctx->phi_table_s = s_limit;
	for (size_t x = 0u; x < x_limit; ++x) table[x] = (uint32_t)x;
	for (size_t s = 1u; s < s_limit; ++s) {
		uint64_t p = ctx->primes[s - 1u];
		for (size_t x = 0u; x < x_limit; ++x) {
			uint32_t prev = table[(s - 1u) * x_limit + x];
			uint32_t sub  = table[(s - 1u) * x_limit + (x / (size_t)p)];
			table[s * x_limit + x] = prev - sub;
		}
	}
	return 1;
}

/* ============================================================================
 *  Snapshot de la pila phi
 * ============================================================================
 */

static void take_phi_snapshot(LehmerCtx *ctx)
{
    LOG_INFO("take_phi_snapshot: in_prog=%d top=%d stack_top=%d",
             ctx->phi_in_progress, ctx->phi_is_top_level, ctx->phi_stack_top);

    if (ctx->phi_in_progress && ctx->phi_is_top_level) {
        ensure_phi_buffers();
        pthread_mutex_lock(&g_cp_mutex);
        if (g_phi_cp && ctx->phi_stack_top > 0 &&
            ctx->phi_stack_top <= GOURDON_PHI_STACK_MAX) {
            g_phi_cp->valid   = 1;
            g_phi_cp->x_top   = ctx->phi_x_top;
            g_phi_cp->a_top   = ctx->phi_s_top;
            g_phi_cp->depth   = ctx->phi_stack_top;
            g_phi_cp->reg     = ctx->phi_reg;
            g_phi_cp->phi_ops = ctx->phi_ops;   /* <-- NUEVO */
            memcpy(g_phi_cp->frames, ctx->phi_stack,
                   (size_t)ctx->phi_stack_top * sizeof(GourdonPhiFrame));
            LOG_INFO("phi snapshot taken: depth=%d x_top=%llu phi_ops=%llu",
                     ctx->phi_stack_top,
                     (unsigned long long)ctx->phi_x_top,
                     (unsigned long long)ctx->phi_ops);
        }
        pthread_mutex_unlock(&g_cp_mutex);
    }
    atomic_store_explicit(&g_snap_requested, 0, memory_order_release);
    atomic_store_explicit(&g_snap_ready, 1, memory_order_release);
}

/* ============================================================================
 *  phi_compute_iter: version iterativa con pila explicita
 * ============================================================================
 */

static uint64_t phi_compute_iter(LehmerCtx *ctx, uint64_t x_top, uint32_t s_top)
{
	GourdonPhiFrame *stack = ctx->phi_stack;
	int       top;
	uint64_t  reg;

	if (!stack || ctx->phi_stack_cap <= 1) return 0u;

	if (ctx->resume_phi_active) {
		top = ctx->phi_stack_top;
		reg = ctx->phi_reg;
		if (top <= 0 || top > ctx->phi_stack_cap) {
			/* Checkpoint corrupto: reiniciar */
			stack[0].x = x_top; stack[0].s = s_top;
			stack[0].state = 0; stack[0].sum = 0;
			top = 1; reg = 0;
		}
		ctx->resume_phi_active = 0;
	} else {
		stack[0].x = x_top; stack[0].s = s_top;
		stack[0].state = 0; stack[0].sum = 0;
		top = 1; reg = 0;
	}

	ctx->phi_x_top       = x_top;
	ctx->phi_s_top       = s_top;
	ctx->phi_in_progress = 1;
	ctx->phi_stack_top   = top;
	ctx->phi_reg         = reg;

	while (top > 0) {
		if (check_controls(ctx)) {
			ctx->phi_stack_top = top;
			ctx->phi_reg       = reg;
			ctx->phi_in_progress = 0;
			return 0u;
		}

		ctx->phi_stack_top = top;
		ctx->phi_reg       = reg;

		if (atomic_load_explicit(&g_snap_requested, memory_order_acquire)) {
			take_phi_snapshot(ctx);
		}

		GourdonPhiFrame *f = &stack[top - 1];

		if (f->state == 0) {
			ctx->phi_ops++;
			if ((ctx->phi_ops & 0xFFFu) == 0u) {
				atomic_store_explicit(&g_phi_ops, ctx->phi_ops, memory_order_relaxed);
			}

			if (f->s == 0u) { reg = f->x; top--; continue; }
			if (f->x == 0u) { reg = 0u;   top--; continue; }
			if (f->s == 1u) { reg = f->x - f->x / 2u; top--; continue; }

			if ((size_t)f->s < ctx->phi_table_s &&
				(size_t)f->x < ctx->phi_table_x) {
				reg = ctx->phi_table[(size_t)f->s * ctx->phi_table_x + (size_t)f->x];
				top--;
				continue;
			}

			uint64_t cached = 0u;
			if (phi_cache_get(ctx, f->x, f->s, &cached)) {
				reg = cached;
				top--;
				continue;
			}

			if ((size_t)f->s > ctx->nprimes) { reg = 0u; top--; continue; }

			uint64_t ps = ctx->primes[f->s - 1u];
			if (ps > f->x / ps) {
				uint64_t pix = pi_bsearch(ctx, f->x);
				reg = (pix >= f->s) ? pix - f->s + 1u : 0u;
				phi_cache_put(ctx, f->x, f->s, reg);
				top--;
				continue;
			}

			if (top >= ctx->phi_stack_cap) {
				/* Stack overflow (no deberia ocurrir con cap = a+2) */
				ctx->phi_in_progress = 0;
				return 0u;
			}

			f->state = 1;
			stack[top].x = f->x;
			stack[top].s = f->s - 1u;
			stack[top].state = 0;
			stack[top].sum = 0;
			top++;
			continue;
		}
		else if (f->state == 1) {
			f->sum = reg;
			f->state = 2;
			uint64_t ps = ctx->primes[f->s - 1u];
			if (top >= ctx->phi_stack_cap) {
				ctx->phi_in_progress = 0;
				return 0u;
			}
			stack[top].x = f->x / ps;
			stack[top].s = f->s - 1u;
			stack[top].state = 0;
			stack[top].sum = 0;
			top++;
			continue;
		}
		else { /* state == 2 */
			uint64_t val = f->sum - reg;
			phi_cache_put(ctx, f->x, f->s, val);
			reg = val;
			top--;
			continue;
		}
	}

	ctx->phi_in_progress = 0;
	return reg;
}

/* ============================================================================
 *  lehmer_pi + checkpoint del bucle principal
 * ============================================================================
 */

static uint64_t lehmer_pi(LehmerCtx *ctx, uint64_t x, int top_level);

static uint64_t pi_rec(LehmerCtx *ctx, uint64_t x)
{
	if (x <= ctx->sieve_limit) return pi_bsearch(ctx, x);
	uint64_t cached = 0u;
	if (lehmer_cache_get(ctx, x, &cached)) return cached;
	uint64_t val = lehmer_pi(ctx, x, 0);
	lehmer_cache_put(ctx, x, val);
	return val;
}

static uint64_t lehmer_pi(LehmerCtx *ctx, uint64_t x, int top_level)
{
    if (x <= ctx->sieve_limit) return pi_bsearch(ctx, x);
    if (check_controls(ctx)) return 0u;

    uint64_t root2 = isqrt_u64(x);
    uint64_t root3 = icbrt_u64(x);
    uint64_t root4 = isqrt_u64(root2);

    uint64_t a = pi_rec(ctx, root4);
    uint64_t b = pi_rec(ctx, root2);
    uint64_t c = pi_rec(ctx, root3);

    uint64_t sum;
    uint64_t i_start = a;
    int      resumed = 0;

    if (top_level && ctx->resume_active) {
        int ok = (ctx->resume_i >= a && ctx->resume_i < b);
        if (ok) {
            sum          = ctx->resume_sum;
            i_start      = ctx->resume_i;
            ctx->phi_ops = ctx->resume_phi_ops;
            atomic_store(&g_phi_ops, ctx->resume_phi_ops);
            resumed      = 1;

            /* Fijar *progress inmediatamente segun la posicion del resume */
            uint64_t r = (b > a) ? (b - a) : 0u;
            if (ctx->progress && r > 0 && i_start >= a) {
                double frac = (double)(i_start - a) / (double)r;
                *(ctx->progress) = 0.20 + 0.80 * frac;
            }

            LOG_INFO("Resumiendo bucle en i=%llu (phi_ops=%llu)",
                     (unsigned long long)i_start,
                     (unsigned long long)ctx->phi_ops);
        }
        ctx->resume_active = 0;
    }

    if (!resumed) {
        if (top_level) atomic_store(&g_phase, PHASE_PHI);

        ctx->phi_is_top_level = top_level;
        sum = phi_compute_iter(ctx, x, (uint32_t)a);
        ctx->phi_is_top_level = 0;

        if (ctx->cancelled) return 0u;

        if (top_level) atomic_store(&g_phase, PHASE_LOOP);

        if (b >= a) {
            if (b + a >= 2u) sum += ((b + a - 2u) * (b - a + 1u)) / 2u;
            else if (sum >= 1u) sum -= 1u;
        }
    } else {
        if (top_level) atomic_store(&g_phase, PHASE_LOOP);
    }

    uint64_t range = (b > a) ? (b - a) : 0u;
    uint64_t phi_at_loop_start = ctx->phi_ops;

    if (top_level) {
        atomic_store(&g_phi_ops_at_loop, phi_at_loop_start);
        atomic_store(&g_loop_total, (uint32_t)range);
        atomic_store(&g_loop_done, (uint32_t)(i_start - a));
    }

    for (uint64_t i = i_start; i < b; ++i) {
        if (check_controls(ctx)) return 0u;

        if (top_level) {
            pthread_mutex_lock(&g_cp_mutex);
            g_cp.valid    = 1;
            g_cp.x        = x;
            g_cp.i        = i;
            g_cp.sum      = sum;
            g_cp.phi_ops  = ctx->phi_ops;
            if (range > 0)
                g_cp.progress = 0.20 + 0.80 *
                    ((double)(i - a) / (double)range);
            pthread_mutex_unlock(&g_cp_mutex);
        }

        uint64_t w = x / ctx->primes[i];
        sum -= pi_rec(ctx, w);

        if (i < c) {
            uint64_t lim = pi_rec(ctx, isqrt_u64(w));
            for (uint64_t j = i; j < lim; ++j) {
                if (check_controls(ctx)) return 0u;
                sum -= pi_rec(ctx, w / ctx->primes[j]) - j;
            }
        }

        if (top_level) {
            uint32_t done = (uint32_t)(i - a + 1u);
            atomic_store(&g_loop_done, done);

            uint64_t cur   = ctx->phi_ops;
            uint64_t delta = cur - phi_at_loop_start;
            if (done > 0 && range > 0 && delta <= UINT64_MAX / range) {
                uint64_t est = phi_at_loop_start + (delta / done) * range;
                atomic_store(&g_phi_ops_est, est);
            }

            if (ctx->progress && ((i - a) & 0x3Fu) == 0u && range > 0u) {
                double frac = (double)(i - a) / (double)range;
                *(ctx->progress) = 0.20 + 0.80 * frac;
            }
        }
    }

    if (top_level) atomic_store(&g_phi_ops, ctx->phi_ops);
    return sum;
}

/* ============================================================================
 *  Aproximacion R(x)
 * ============================================================================
 */

static double li_approx(double x)
{
	if (x <= 1.5) return 0.0;
	double lnx = log(x);
	if (lnx <= 0.0) return 0.0;
	double lnlnx = log(lnx);
	if (!isfinite(lnlnx)) return 0.0;
	double sum = 0.5772156649015328606 + lnlnx;
	double term = 1.0;
	for (int k = 1; k < 1000; ++k) {
		term *= lnx / (double)k;
		double delta = term / (double)k;
		if (!isfinite(delta)) break;
		sum += delta;
		if (fabs(delta) < 1e-15 * fabs(sum)) break;
	}
	return sum;
}

static void approximate_pi_gmp(const mpz_t x, mpz_t result)
{
	double xd = mpz_get_d(x);
	if (!isfinite(xd) || xd < 2.0) { mpz_set_ui(result, 0); return; }
	double r = li_approx(xd);
	double sq = sqrt(xd);
	if (sq > 1.5) r -= 0.5 * li_approx(sq);
	if (r < 0.0 || !isfinite(r)) { mpz_set_ui(result, 0); return; }
	mpz_set_d(result, r);
}

static int mpz_to_u64(const mpz_t x, uint64_t *out)
{
	if (mpz_sgn(x) < 0 || mpz_sizeinbase(x, 2) > 64u) return 0;
	uint64_t buf[2] = {0u, 0u};
	size_t count = 0u;
	mpz_export(buf, &count, -1, sizeof(uint64_t), 0, 0, x);
	if (count > 1u) return 0;
	*out = (count == 0u) ? 0u : buf[0];
	return 1;
}

/* ============================================================================
 *  API publica
 * ============================================================================
 */

/* ============================================================================
 *  gourdon_pi_bigint
 *  ---------------------------------------------------------------------------
 *  Punto de entrada publico del modulo de conteo.
 *
 *  Flujo:
 *    1. Reset de globals atomicos (fase, phi_ops, log_x, snapshot flags).
 *    2. Fast-paths: x=0/1 -> 0; x no cabe en uint64_t -> R(x) aproximada.
 *    3. Avisos graduales por tamano de x.
 *    4. Tamiz hasta sqrt(x).
 *    5. Pila de phi dimensionada a pi(x^(1/4)) + 2.
 *    6. Caches Lehmer y phi + tabla phi precomputada.
 *    7. Consumo de checkpoints: primero el del bucle (mas reciente),
 *       luego el de phi.
 *    8. lehmer_pi(x, top_level=1) -> resuelve phi (reanudando si aplica)
 *       y el bucle principal.
 *    9. Publicar resultado; si no fue cancelado, limpiar checkpoints live
 *       (ya no sirven: el calculo termino).
 *   10. Liberar todo.
 *
 *  Si el usuario cancela (calc_continue == false), NO se limpian los
 *  checkpoints live, para que S pueda guardar el estado al que se llego.
 * ============================================================================
 */
void gourdon_pi_bigint(const mpz_t x, mpz_t result,
                       double *progress, atomic_bool *paused,
                       atomic_bool *running)
{
    if (!x || !result) return;

    /* ------------------------------------------------------------------ */
    /* 1. Reset de globals que NO dependen de resume                       */
    /* ------------------------------------------------------------------ */
    atomic_store(&g_phase, PHASE_IDLE);
    atomic_store(&g_phi_ops_est, 0u);
    atomic_store(&g_phi_ops_at_loop, 0u);
    atomic_store(&g_loop_total, 0u);
    atomic_store(&g_loop_done, 0u);
    atomic_store(&g_snap_requested, 0);
    atomic_store(&g_snap_ready, 0);

    mpz_set_ui(result, 0u);

    if (running && !atomic_load_explicit(running, memory_order_acquire)) {
        atomic_store(&g_phase, PHASE_CANCEL);
        if (progress) *progress = 1.0;
        return;
    }

    /* ------------------------------------------------------------------ */
    /* 2. Convertir x a uint64_t                                           */
    /* ------------------------------------------------------------------ */
    uint64_t x64 = 0u;
    if (!mpz_to_u64(x, &x64)) {
        LOG_WARN("%s",
            "x excede uint64_t; usando aproximacion R(x)");
        atomic_store(&g_phase, PHASE_APPROX);
        atomic_store(&g_phi_ops, 0u);
        atomic_store(&g_log_x, 0.0);
        approximate_pi_gmp(x, result);
        atomic_store(&g_phase, PHASE_DONE);
        if (progress) *progress = 1.0;
        return;
    }

    if (x64 < 2u) {
        atomic_store(&g_phi_ops, 0u);
        atomic_store(&g_log_x, 0.0);
        atomic_store(&g_phase, PHASE_DONE);
        if (progress) *progress = 1.0;
        return;
    }

    atomic_store_explicit(&g_log_x, log((double)x64), memory_order_relaxed);

    /* ------------------------------------------------------------------ */
    /* 3. PEEK: detectar resume antes de resetear nada                     */
    /* ------------------------------------------------------------------ */
    int      peek_resume  = 0;
    int      peek_is_phi  = 0;
    uint64_t peek_phi_ops = 0;
    uint64_t peek_i       = 0;

    {
        ensure_phi_buffers();
        pthread_mutex_lock(&g_cp_mutex);
        if (g_resume_cp.valid && g_resume_cp.x == x64) {
            peek_resume  = 1;
            peek_phi_ops = g_resume_cp.phi_ops;
            peek_i       = g_resume_cp.i;
        } else if (g_phi_resume_cp && g_phi_resume_cp->valid &&
                   g_phi_resume_cp->x_top == x64) {
            peek_resume  = 1;
            peek_is_phi  = 1;
            peek_phi_ops = g_phi_resume_cp->phi_ops;
        }
        pthread_mutex_unlock(&g_cp_mutex);
    }

    if (!peek_resume) {
        if (progress) *progress = 0.0;
    } else if (progress) {
        /* Si el progress que trae la sesion es sospechosamente 1.0
         * (bug viejo: se guardaba 1.0 al cancelar), estimar con PNT
         * para no mostrar 100% durante los 4s de setup. */
        double cur = *progress;
        if (cur >= 0.999 || cur <= 0.0) {
            if (peek_is_phi) {
                *progress = 0.15;
            } else if (peek_i > 0) {
                double xd = (double)x64;
                double r2 = sqrt(xd);
                double r4 = sqrt(r2);
                double b_e = (r2 > 2.0) ? r2 / log(r2) : 2.0;
                double a_e = (r4 > 2.0) ? r4 / log(r4) : 1.0;
                double den = b_e - a_e;
                double frac = (den > 1.0)
                    ? ((double)peek_i - a_e) / den : 0.0;
                if (frac < 0.0) frac = 0.0;
                if (frac > 1.0) frac = 1.0;
                *progress = 0.20 + 0.80 * frac;
            }
        }
    }
    atomic_store(&g_phi_ops, peek_phi_ops);

    /* ------------------------------------------------------------------ */
    /* 4. Avisos graduales                                                 */
    /* ------------------------------------------------------------------ */
    if (x64 > WARN_X_DAYS) {
        LOG_WARN("x = %llu > 10^16: puede tardar dias o fallar por memoria",
                 (unsigned long long)x64);
    } else if (x64 > WARN_X_HOURS) {
        LOG_WARN("x = %llu > 10^14: puede tardar horas",
                 (unsigned long long)x64);
    } else if (x64 > WARN_X_MINUTES) {
        LOG_WARN("x = %llu > 10^12: puede tardar minutos",
                 (unsigned long long)x64);
    } else if (x64 > WARN_X_SECONDS) {
        LOG_WARN("x = %llu > 10^11: puede tardar segundos",
                 (unsigned long long)x64);
    }

    /* ------------------------------------------------------------------ */
    /* 5. Tamiz                                                            */
    /* ------------------------------------------------------------------ */
    atomic_store(&g_phase, PHASE_SIEVE);

    LehmerCtx ctx;
    memset(&ctx, 0, sizeof(ctx));
    ctx.paused   = paused;
    ctx.running  = running;
    ctx.progress = progress;

    uint64_t sqrtx = isqrt_u64(x64);
    ctx.primes = sieve_primes(sqrtx, &ctx.nprimes);
    if (!ctx.primes) {
        LOG_WARN("%s", "sieve_primes fallo; usando aproximacion R(x)");
        atomic_store(&g_phase, PHASE_APPROX);
        approximate_pi_gmp(x, result);
        atomic_store(&g_phase, PHASE_DONE);
        if (progress) *progress = 1.0;
        goto cleanup;
    }
    ctx.sieve_limit = sqrtx;

    /* ------------------------------------------------------------------ */
    /* 6. Pila de phi dimensionada a a_est + 2                             */
    /* ------------------------------------------------------------------ */
    {
        uint64_t r2 = isqrt_u64(x64);
        uint64_t r4 = isqrt_u64(r2);
        uint64_t a_est = pi_bsearch(&ctx, r4);
        size_t cap = (size_t)a_est + 2u;
        if (cap > GOURDON_PHI_STACK_MAX) cap = GOURDON_PHI_STACK_MAX;
        if (cap < 4u) cap = 4u;

        ctx.phi_stack = (GourdonPhiFrame *)calloc(cap,
                                                  sizeof(GourdonPhiFrame));
        ctx.phi_stack_cap = (int)cap;
        if (!ctx.phi_stack) {
            LOG_WARN("%s",
                "calloc phi_stack fallo; usando aproximacion R(x)");
            atomic_store(&g_phase, PHASE_APPROX);
            approximate_pi_gmp(x, result);
            atomic_store(&g_phase, PHASE_DONE);
            if (progress) *progress = 1.0;
            goto cleanup;
        }
    }

    /* ------------------------------------------------------------------ */
    /* 7. Caches + tabla phi                                               */
    /* ------------------------------------------------------------------ */
    atomic_store(&g_phase, PHASE_PHI_TABLE);

    ctx.lehmer_cache = (LehmerCacheEntry *)calloc(LEHMER_CACHE_SIZE,
                                                  sizeof(LehmerCacheEntry));
    ctx.phi_cache    = (PhiCacheEntry *)calloc(PHI_CACHE_SIZE,
                                               sizeof(PhiCacheEntry));
    if (!ctx.lehmer_cache || !ctx.phi_cache) {
        LOG_WARN("%s", "calloc caches fallo; usando aproximacion R(x)");
        atomic_store(&g_phase, PHASE_APPROX);
        approximate_pi_gmp(x, result);
        atomic_store(&g_phase, PHASE_DONE);
        if (progress) *progress = 1.0;
        goto cleanup;
    }

    if (!phi_table_build(&ctx, PHI_TABLE_X, PHI_TABLE_S)) {
        LOG_WARN("%s", "phi_table_build fallo; continuamos sin tabla");
    }

    /* Solo marcar 15% si es un calculo nuevo. En resume, mantener el
     * progress que traia la sesion (o la estimacion PNT de arriba). */
    if (!peek_resume && progress) *progress = 0.15;

    /* ------------------------------------------------------------------ */
    /* 8. Consumir checkpoints                                             */
    /* ------------------------------------------------------------------ */
    {
        int resume_from_loop = 0;

        pthread_mutex_lock(&g_cp_mutex);
        if (g_resume_cp.valid && g_resume_cp.x == x64) {
            ctx.resume_active  = 1;
            ctx.resume_i       = g_resume_cp.i;
            ctx.resume_sum     = g_resume_cp.sum;
            ctx.resume_phi_ops = g_resume_cp.phi_ops;
            g_resume_cp.valid  = 0;
            resume_from_loop   = 1;
            LOG_INFO("Resumiendo bucle en i=%llu (phi_ops=%llu)",
                     (unsigned long long)ctx.resume_i,
                     (unsigned long long)ctx.resume_phi_ops);
        }
        pthread_mutex_unlock(&g_cp_mutex);

        if (!resume_from_loop) {
            ensure_phi_buffers();
            pthread_mutex_lock(&g_cp_mutex);
            if (g_phi_resume_cp &&
                g_phi_resume_cp->valid &&
                g_phi_resume_cp->x_top == x64 &&
                g_phi_resume_cp->depth > 0 &&
                g_phi_resume_cp->depth <= ctx.phi_stack_cap) {

                memcpy(ctx.phi_stack, g_phi_resume_cp->frames,
                       (size_t)g_phi_resume_cp->depth *
                       sizeof(GourdonPhiFrame));
                ctx.phi_stack_top     = g_phi_resume_cp->depth;
                ctx.phi_reg           = g_phi_resume_cp->reg;
                ctx.phi_ops           = g_phi_resume_cp->phi_ops;
                ctx.resume_phi_active = 1;
                g_phi_resume_cp->valid = 0;

                atomic_store(&g_phi_ops, ctx.phi_ops);

                LOG_INFO("Resumiendo phi(x,a) desde depth=%d phi_ops=%llu",
                         g_phi_resume_cp->depth,
                         (unsigned long long)ctx.phi_ops);
            }
            pthread_mutex_unlock(&g_cp_mutex);
        }
    }

    /* ------------------------------------------------------------------ */
    /* 9. Ejecutar Lehmer                                                  */
    /* ------------------------------------------------------------------ */
    atomic_store(&g_phase, PHASE_ABC);

    uint64_t val = lehmer_pi(&ctx, x64, 1);

    /* ------------------------------------------------------------------ */
    /* 10. Publicar resultado                                              */
    /* ------------------------------------------------------------------ */
    if (!ctx.cancelled) {
        mpz_import(result, 1u, -1, sizeof(uint64_t), 0, 0, &val);
        gourdon_checkpoint_clear_live();
        gourdon_phi_checkpoint_clear_live();

        /* FIX: solo marcar 100% si el calculo NO fue cancelado.
         * Antes se hacia incondicionalmente y guardaba progress=1 al
         * cancelar (con checkpoint a medias). */
        if (progress) *progress = 1.0;
    }

    atomic_store(&g_phi_ops, ctx.phi_ops);
    atomic_store(&g_phase, ctx.cancelled ? PHASE_CANCEL : PHASE_DONE);

cleanup:
    free(ctx.primes);
    free(ctx.lehmer_cache);
    free(ctx.phi_cache);
    free(ctx.phi_table);
    free(ctx.phi_stack);
    atomic_store(&g_snap_requested, 0);
}
int gourdon_has_resume_for_x(const mpz_t x)
{
    uint64_t x64 = 0u;
    if (!mpz_to_u64(x, &x64)) return 0;

    int has = 0;
    pthread_mutex_lock(&g_cp_mutex);
    if (g_resume_cp.valid && g_resume_cp.x == x64) has = 1;
    pthread_mutex_unlock(&g_cp_mutex);

    if (!has) {
        ensure_phi_buffers();
        pthread_mutex_lock(&g_cp_mutex);
        if (g_phi_resume_cp && g_phi_resume_cp->valid &&
            g_phi_resume_cp->x_top == x64) has = 1;
        pthread_mutex_unlock(&g_cp_mutex);
    }
    return has;
}
