#include "session.h"
#include "cJSON.h"
#include "core/gourdon.h"
#include "util/logger.h"

#include <SDL2/SDL.h>
#include <dirent.h>
#include <errno.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>

static GourdonPhiCheckpoint s_phi_buf;
/* Only persist a result that belongs to the currently selected x. */
static int valid_decimal_result(const char *value)
{
    if (!value || !value[0]) return 0;
    for (const unsigned char *p = (const unsigned char *)value; *p; ++p) {
        if (*p < '0' || *p > '9') return 0;
    }
    return 1;
}


/* Estimacion PNT de progress a partir de (x, i) del checkpoint.
 * Solo para mostrar algo razonable mientras se hace el setup al reanudar
 * una sesion antigua que tiene progress=1 por el bug viejo. */
static double estimate_progress_pnt(uint64_t x, uint64_t i)
{
    double xd = (double)x;
    if (xd < 16.0 || i == 0) return 0.15;
    double r2 = sqrt(xd);
    double r4 = sqrt(r2);
    double b_e = (r2 > 2.0) ? r2 / log(r2) : 2.0;
    double a_e = (r4 > 2.0) ? r4 / log(r4) : 1.0;
    double den = b_e - a_e;
    if (den <= 1.0) return 0.20;
    double frac = ((double)i - a_e) / den;
    if (frac < 0.0) frac = 0.0;
    if (frac > 1.0) frac = 1.0;
    return 0.20 + 0.80 * frac;
}

static double clamp01(double v)
{
    if (v < 0.0) return 0.0;
    if (v > 1.0) return 1.0;
    return v;
}

static void ensure_parent_dir(const char *path)
{
    if (!path || !path[0]) return;

    char dir[APP_SESSION_PATH_MAX];
    int n = snprintf(dir, sizeof(dir), "%s", path);
    if (n < 0 || (size_t)n >= sizeof(dir)) return;

    char *sl = strrchr(dir, '/');
    if (!sl || sl == dir) return;
    *sl = '\0';

    if (mkdir(dir, 0755) != 0 && errno != EEXIST) {
        LOG_WARN("session_save: mkdir(%s) fallo: %s", dir, strerror(errno));
    }
}

int session_save(AppState *app, const char *path)
{
    if (!app || !path || !path[0]) return -1;

    int calc = atomic_load(&app->calculating);
    int tphi = gourdon_is_in_top_phi();

    LOG_INFO("session_save: calculating=%d in_top_phi=%d phase=%s",
             calc, tphi, gourdon_get_phase_name());

    cJSON *root = cJSON_CreateObject();
    if (!root) return -1;

    cJSON_AddStringToObject(root, "x", app->input_str);
    cJSON_AddNumberToObject(root, "progress", app->progress);
    /* A progress value of 1 alone is not proof of an exact result. */
    int has_completed_result =
        atomic_load_explicit(&app->has_result, memory_order_acquire) &&
        app->input_str[0] &&
        strcmp(app->result_x, app->input_str) == 0 &&
        valid_decimal_result(app->result_str);
    if (has_completed_result) {
        cJSON_AddBoolToObject(root, "completed", 1);
        cJSON_AddStringToObject(root, "result", app->result_str);
    }


    {
        char opsbuf[32];
        snprintf(opsbuf, sizeof(opsbuf), "%llu",
                 (unsigned long long)gourdon_get_phi_ops());
        cJSON_AddStringToObject(root, "phi_ops", opsbuf);
    }
    cJSON_AddNumberToObject(root, "log_x", gourdon_get_log_x());
    cJSON_AddNumberToObject(root, "elapsed_sec", app->elapsed_sec);
    cJSON_AddNumberToObject(root, "last_backup_sec", app->last_backup_sec);

    if (calc && tphi) {
        gourdon_phi_snapshot_request();
        int ready = 0;
        for (int i = 0; i < 200; ++i) {
            if (gourdon_phi_snapshot_ready()) { ready = 1; break; }
            SDL_Delay(1);
        }
        LOG_INFO("session_save: snapshot ready=%d (waited %dms)",
                 ready, ready ? 0 : 200);
    } else if (calc && !tphi) {
        LOG_INFO("session_save: not in top-level phi (phase=%s); "
                 "no phi snapshot",
                 gourdon_get_phase_name());
    }

    GourdonCheckpoint loop_cp;
    gourdon_checkpoint_get(&loop_cp);
    LOG_INFO("session_save: loop_cp.valid=%d (x=%llu i=%llu)",
             loop_cp.valid,
             (unsigned long long)loop_cp.x,
             (unsigned long long)loop_cp.i);

    if (loop_cp.valid) {
        cJSON *cpj = cJSON_CreateObject();
        if (cpj) {
            char xb[32], ib[32], sb[32], pb[32];
            snprintf(xb, sizeof(xb), "%llu", (unsigned long long)loop_cp.x);
            snprintf(ib, sizeof(ib), "%llu", (unsigned long long)loop_cp.i);
            snprintf(sb, sizeof(sb), "%llu", (unsigned long long)loop_cp.sum);
            snprintf(pb, sizeof(pb), "%llu",
                     (unsigned long long)loop_cp.phi_ops);

            cJSON_AddNumberToObject(cpj, "valid", 1);
            cJSON_AddStringToObject(cpj, "x", xb);
            cJSON_AddStringToObject(cpj, "i", ib);
            cJSON_AddStringToObject(cpj, "sum", sb);
            cJSON_AddStringToObject(cpj, "phi_ops", pb);
            cJSON_AddNumberToObject(cpj, "progress", loop_cp.progress);

            cJSON_AddItemToObject(root, "checkpoint", cpj);
        }
    }

    memset(&s_phi_buf, 0, sizeof(s_phi_buf));
    gourdon_phi_checkpoint_get(&s_phi_buf);
    LOG_INFO("session_save: phi_cp.valid=%d depth=%d x_top=%llu phi_ops=%llu",
             s_phi_buf.valid, s_phi_buf.depth,
             (unsigned long long)s_phi_buf.x_top,
             (unsigned long long)s_phi_buf.phi_ops);

    if (s_phi_buf.valid && s_phi_buf.depth > 0 &&
        s_phi_buf.depth <= GOURDON_PHI_STACK_MAX) {
        cJSON *pcp = cJSON_CreateObject();
        if (pcp) {
            char xb[32], rb[32], ob[32];
            snprintf(xb, sizeof(xb), "%llu",
                     (unsigned long long)s_phi_buf.x_top);
            snprintf(rb, sizeof(rb), "%llu",
                     (unsigned long long)s_phi_buf.reg);
            snprintf(ob, sizeof(ob), "%llu",
                     (unsigned long long)s_phi_buf.phi_ops);

            cJSON_AddNumberToObject(pcp, "valid", 1);
            cJSON_AddStringToObject(pcp, "x_top", xb);
            cJSON_AddNumberToObject(pcp, "a_top",
                                    (double)s_phi_buf.a_top);
            cJSON_AddNumberToObject(pcp, "depth",
                                    (double)s_phi_buf.depth);
            cJSON_AddStringToObject(pcp, "reg", rb);
            cJSON_AddStringToObject(pcp, "phi_ops", ob);

            cJSON *arr = cJSON_CreateArray();
            if (arr) {
                for (int i = 0; i < s_phi_buf.depth; ++i) {
                    GourdonPhiFrame *fr = &s_phi_buf.frames[i];
                    cJSON *fa = cJSON_CreateArray();
                    if (!fa) break;

                    char fx[32], fsum[32];
                    snprintf(fx, sizeof(fx), "%llu",
                             (unsigned long long)fr->x);
                    snprintf(fsum, sizeof(fsum), "%llu",
                             (unsigned long long)fr->sum);

                    cJSON_AddItemToArray(fa, cJSON_CreateString(fx));
                    cJSON_AddItemToArray(fa,
                        cJSON_CreateNumber((double)fr->s));
                    cJSON_AddItemToArray(fa,
                        cJSON_CreateNumber((double)fr->state));
                    cJSON_AddItemToArray(fa, cJSON_CreateString(fsum));
                    cJSON_AddItemToArray(arr, fa);
                }
                cJSON_AddItemToObject(pcp, "frames", arr);
            }

            cJSON_AddItemToObject(root, "phi_checkpoint", pcp);
        }
    }

    ensure_parent_dir(path);

    char tmp_path[APP_SESSION_PATH_MAX + 16];
    int tn = snprintf(tmp_path, sizeof(tmp_path), "%s.tmp", path);
    if (tn < 0 || (size_t)tn >= sizeof(tmp_path)) {
        cJSON_Delete(root);
        return -1;
    }

    FILE *f = fopen(tmp_path, "w");
    if (!f) {
        LOG_WARN("session_save: fopen(%s) fallo", tmp_path);
        cJSON_Delete(root);
        return -1;
    }

    char *txt = cJSON_Print(root);
    cJSON_Delete(root);
    if (!txt) { fclose(f); remove(tmp_path); return -1; }

    int wr_ok = (fputs(txt, f) != EOF);
    fputc('\n', f);
    if (fclose(f) != 0) wr_ok = 0;
    free(txt);

    if (!wr_ok) { remove(tmp_path); return -1; }

    if (rename(tmp_path, path) != 0) {
        remove(tmp_path);
        LOG_WARN("session_save: rename(%s -> %s) fallo", tmp_path, path);
        return -1;
    }

    LOG_INFO("session_save: OK -> %s", path);
    return 0;
}

int session_load(AppState *app, const char *path)
{
    if (!app || !path || !path[0]) return -1;

    FILE *f = fopen(path, "r");
    if (!f) {
        app->loaded_phi_ops   = 0;
        app->loaded_log_x     = 0.0;
        app->loaded_resumable = 0;
        return -1;
    }

    if (fseek(f, 0, SEEK_END) != 0) { fclose(f); return -1; }
    long sz = ftell(f);
    if (sz < 0 || sz > 4 * 1024 * 1024) {
        LOG_WARN("session_load: tamano invalido (%ld bytes)", sz);
        fclose(f);
        return -1;
    }
    rewind(f);

    char *buf = malloc((size_t)sz + 1);
    if (!buf) { fclose(f); return -1; }

    size_t n = fread(buf, 1, (size_t)sz, f);
    fclose(f);
    buf[n] = '\0';

    cJSON *root = cJSON_Parse(buf);
    free(buf);
    if (!root) {
        LOG_WARN("session_load: JSON invalido en %s", path);
        return -1;
    }

    cJSON *xj = cJSON_GetObjectItem(root, "x");
    if (xj && cJSON_IsString(xj) && xj->valuestring) {
        snprintf(app->input_str, APP_INPUT_MAX, "%s", xj->valuestring);
    }

    /* Old sessions have no result. Clear any previous displayed result. */
    app_clear_result(app);
    cJSON *completed_j = cJSON_GetObjectItem(root, "completed");
    cJSON *result_j = cJSON_GetObjectItem(root, "result");
    if (completed_j && cJSON_IsTrue(completed_j) &&
        result_j && cJSON_IsString(result_j) && result_j->valuestring &&
        strlen(result_j->valuestring) < APP_RESULT_MAX &&
        valid_decimal_result(result_j->valuestring) &&
        app->input_str[0]) {
        app_set_result(app, result_j->valuestring, app->input_str);
    }
    cJSON *pj = cJSON_GetObjectItem(root, "progress");
    if (pj && cJSON_IsNumber(pj)) {
        app->progress = clamp01(pj->valuedouble);
    }

    cJSON *opsj = cJSON_GetObjectItem(root, "phi_ops");
    if (opsj && cJSON_IsString(opsj) && opsj->valuestring) {
        app->loaded_phi_ops = strtoull(opsj->valuestring, NULL, 10);
    } else {
        app->loaded_phi_ops = 0;
    }

    cJSON *lxj = cJSON_GetObjectItem(root, "log_x");
    if (lxj && cJSON_IsNumber(lxj)) app->loaded_log_x = lxj->valuedouble;
    else                             app->loaded_log_x = 0.0;

    cJSON *elj = cJSON_GetObjectItem(root, "elapsed_sec");
    if (elj && cJSON_IsNumber(elj)) app->elapsed_sec = elj->valuedouble;
    else                             app->elapsed_sec = 0.0;

    cJSON *lbj = cJSON_GetObjectItem(root, "last_backup_sec");
    if (lbj && cJSON_IsNumber(lbj)) app->last_backup_sec = lbj->valuedouble;
    else                             app->last_backup_sec = 0.0;

    int has_loop_cp = 0;
    int has_phi_cp  = 0;
    int loop_cp_has_progress = 0;
    double loop_cp_progress = 0.0;

    gourdon_checkpoint_clear_resume();
    gourdon_phi_checkpoint_clear_resume();

    cJSON *cpj = cJSON_GetObjectItem(root, "checkpoint");
    if (cpj && cJSON_IsObject(cpj)) {
        cJSON *vj = cJSON_GetObjectItem(cpj, "valid");
        if (vj && cJSON_IsNumber(vj) && vj->valuedouble != 0) {
            GourdonCheckpoint cp;
            memset(&cp, 0, sizeof(cp));
            cp.valid = 1;

            cJSON *cx = cJSON_GetObjectItem(cpj, "x");
            cJSON *ci = cJSON_GetObjectItem(cpj, "i");
            cJSON *cs = cJSON_GetObjectItem(cpj, "sum");
            cJSON *co = cJSON_GetObjectItem(cpj, "phi_ops");
            cJSON *cpr = cJSON_GetObjectItem(cpj, "progress");

            if (cx && cJSON_IsString(cx) && cx->valuestring)
                cp.x = strtoull(cx->valuestring, NULL, 10);
            if (ci && cJSON_IsString(ci) && ci->valuestring)
                cp.i = strtoull(ci->valuestring, NULL, 10);
            if (cs && cJSON_IsString(cs) && cs->valuestring)
                cp.sum = strtoull(cs->valuestring, NULL, 10);
            if (co && cJSON_IsString(co) && co->valuestring)
                cp.phi_ops = strtoull(co->valuestring, NULL, 10);
            if (cpr && cJSON_IsNumber(cpr)) {
                cp.progress = clamp01(cpr->valuedouble);
                loop_cp_has_progress = 1;
                loop_cp_progress = cp.progress;
            }

            if (cp.x != 0) {
                gourdon_checkpoint_set_resume(&cp);
                gourdon_checkpoint_set_live(&cp);
                has_loop_cp = 1;
            }
        }
    }

    cJSON *pcpj = cJSON_GetObjectItem(root, "phi_checkpoint");
    if (pcpj && cJSON_IsObject(pcpj)) {
        cJSON *vj = cJSON_GetObjectItem(pcpj, "valid");
        if (vj && cJSON_IsNumber(vj) && vj->valuedouble != 0) {
            memset(&s_phi_buf, 0, sizeof(s_phi_buf));
            s_phi_buf.valid = 1;

            cJSON *cx = cJSON_GetObjectItem(pcpj, "x_top");
            cJSON *ca = cJSON_GetObjectItem(pcpj, "a_top");
            cJSON *cd = cJSON_GetObjectItem(pcpj, "depth");
            cJSON *cr = cJSON_GetObjectItem(pcpj, "reg");
            cJSON *co = cJSON_GetObjectItem(pcpj, "phi_ops");

            if (cx && cJSON_IsString(cx) && cx->valuestring)
                s_phi_buf.x_top = strtoull(cx->valuestring, NULL, 10);
            if (ca && cJSON_IsNumber(ca))
                s_phi_buf.a_top = (uint32_t)ca->valuedouble;
            if (cd && cJSON_IsNumber(cd))
                s_phi_buf.depth = (int)cd->valuedouble;
            if (cr && cJSON_IsString(cr) && cr->valuestring)
                s_phi_buf.reg = strtoull(cr->valuestring, NULL, 10);
            if (co && cJSON_IsString(co) && co->valuestring)
                s_phi_buf.phi_ops = strtoull(co->valuestring, NULL, 10);

            cJSON *arr = cJSON_GetObjectItem(pcpj, "frames");
            if (arr && cJSON_IsArray(arr)) {
                int count = cJSON_GetArraySize(arr);
                if (count > GOURDON_PHI_STACK_MAX)
                    count = GOURDON_PHI_STACK_MAX;

                int parsed = 0;
                for (int i = 0; i < count; ++i) {
                    cJSON *fa = cJSON_GetArrayItem(arr, i);
                    if (!fa || !cJSON_IsArray(fa)) break;

                    cJSON *f_x   = cJSON_GetArrayItem(fa, 0);
                    cJSON *f_s   = cJSON_GetArrayItem(fa, 1);
                    cJSON *f_st  = cJSON_GetArrayItem(fa, 2);
                    cJSON *f_sum = cJSON_GetArrayItem(fa, 3);

                    GourdonPhiFrame *fr = &s_phi_buf.frames[parsed];
                    if (f_x && cJSON_IsString(f_x) && f_x->valuestring)
                        fr->x = strtoull(f_x->valuestring, NULL, 10);
                    if (f_s && cJSON_IsNumber(f_s))
                        fr->s = (uint32_t)f_s->valuedouble;
                    if (f_st && cJSON_IsNumber(f_st))
                        fr->state = (uint8_t)f_st->valuedouble;
                    if (f_sum && cJSON_IsString(f_sum) && f_sum->valuestring)
                        fr->sum = strtoull(f_sum->valuestring, NULL, 10);

                    parsed++;
                }
                s_phi_buf.depth = parsed;
            }

            if (s_phi_buf.x_top != 0 && s_phi_buf.depth > 0 &&
                s_phi_buf.depth <= GOURDON_PHI_STACK_MAX) {
                gourdon_phi_checkpoint_set_resume(&s_phi_buf);
                has_phi_cp = 1;
            }
        }
    }

    if (has_loop_cp) {
        gourdon_phi_checkpoint_clear_resume();
        has_phi_cp = 0;
    }

    app->loaded_resumable = (has_loop_cp || has_phi_cp) ? 1 : 0;

    if (has_loop_cp) {
        if (loop_cp_has_progress) {
            app->progress = loop_cp_progress;
        } else if (app->progress >= 0.999) {
            cJSON *ci = cJSON_GetObjectItem(cpj, "i");
            uint64_t icp = 0;
            if (ci && cJSON_IsString(ci) && ci->valuestring)
                icp = strtoull(ci->valuestring, NULL, 10);
            uint64_t xcp = strtoull(app->input_str, NULL, 10);
            app->progress = estimate_progress_pnt(xcp, icp);
            LOG_INFO("session_load: progress=1 sospechoso; estimado PNT -> %.5f",
                     app->progress);
        }
    }

    LOG_INFO("session_load: has_loop_cp=%d has_phi_cp=%d resumable=%d progress=%.5f",
             has_loop_cp, has_phi_cp, app->loaded_resumable, app->progress);

    cJSON_Delete(root);
    return 0;
}

/* ============================================================================
 *  session_list_dir
 * ============================================================================
 */
int session_list_dir(const char *dir, SessionEntry *out, int max)
{
    if (!dir || !out || max <= 0) return 0;

    DIR *d = opendir(dir);
    if (!d) return 0;

    int n = 0;
    struct dirent *de;

    while ((de = readdir(d)) != NULL && n < max) {
        if (de->d_name[0] == '.') continue;
        size_t len = strlen(de->d_name);
        if (len < 5) continue;
        if (strcmp(de->d_name + len - 5, ".json") != 0) continue;

        char path[APP_SESSION_PATH_MAX];
        int pn = snprintf(path, sizeof(path), "%s/%s", dir, de->d_name);
        if (pn < 0 || (size_t)pn >= sizeof(path)) continue;

        struct stat st;
        if (stat(path, &st) != 0) continue;
        if (!S_ISREG(st.st_mode)) continue;

        SessionEntry *e = &out[n];
        memset(e, 0, sizeof(*e));
        snprintf(e->name, sizeof(e->name), "%s", de->d_name);
        snprintf(e->path, sizeof(e->path), "%s", path);
        e->mtime = st.st_mtime;
        e->size  = (long)st.st_size;

        FILE *f = fopen(path, "r");
        if (!f) continue;
        if (fseek(f, 0, SEEK_END) != 0) { fclose(f); continue; }
        long sz = ftell(f);
        if (sz <= 0 || sz > 4 * 1024 * 1024) { fclose(f); continue; }
        rewind(f);
        char *buf = malloc((size_t)sz + 1);
        if (!buf) { fclose(f); continue; }
        size_t rd = fread(buf, 1, (size_t)sz, f);
        fclose(f);
        buf[rd] = '\0';

        cJSON *root = cJSON_Parse(buf);
        free(buf);
        if (!root) continue;

        cJSON *xj = cJSON_GetObjectItem(root, "x");
        if (xj && cJSON_IsString(xj) && xj->valuestring)
            snprintf(e->x, sizeof(e->x), "%s", xj->valuestring);

        cJSON *pj = cJSON_GetObjectItem(root, "progress");
        if (pj && cJSON_IsNumber(pj)) e->progress = clamp01(pj->valuedouble);

        cJSON *ej = cJSON_GetObjectItem(root, "elapsed_sec");
        if (ej && cJSON_IsNumber(ej)) e->elapsed_sec = ej->valuedouble;

        int has_cp = 0;
        cJSON *cpj = cJSON_GetObjectItem(root, "checkpoint");
        if (cpj && cJSON_IsObject(cpj)) {
            cJSON *v = cJSON_GetObjectItem(cpj, "valid");
            if (v && cJSON_IsNumber(v) && v->valuedouble != 0) has_cp = 1;
        }
        cJSON *pcpj = cJSON_GetObjectItem(root, "phi_checkpoint");
        if (pcpj && cJSON_IsObject(pcpj)) {
            cJSON *v = cJSON_GetObjectItem(pcpj, "valid");
            if (v && cJSON_IsNumber(v) && v->valuedouble != 0) has_cp = 1;
        }
        e->resumable = has_cp;

        cJSON_Delete(root);
        n++;
    }
    closedir(d);

    /* insertion sort por mtime descendente */
    for (int i = 1; i < n; ++i) {
        SessionEntry key = out[i];
        int j = i - 1;
        while (j >= 0 && out[j].mtime < key.mtime) {
            out[j + 1] = out[j];
            j--;
        }
        out[j + 1] = key;
    }

    return n;
}

/* ============================================================================
 *  session_delete_file
 * ============================================================================
 */
int session_delete_file(const char *path)
{
    if (!path || !path[0]) return -1;
    return remove(path) == 0 ? 0 : -1;
}
