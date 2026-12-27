/* ============================================================================
 *  src/session/session.c
 *  ---------------------------------------------------------------------------
 *  Persistencia de sesiones en JSON.
 *
 *  Formato de disco:
 *
 *  {
 *    "x": "1234567890123456",
 *    "progress": 0.15,
 *    "phi_ops": "4186112",
 *    "log_x": 34.84756,
 *    "checkpoint": {
 *      "valid": 1,
 *      "x": "1234567890123456",
 *      "i": "15678",
 *      "sum": "9876543210",
 *      "phi_ops": "4186112"
 *    },
 *    "phi_checkpoint": {
 *      "valid": 1,
 *      "x_top": "1234567890123456",
 *      "a_top": 1229,
 *      "depth": 487,
 *      "reg": "...",
 *      "phi_ops": "4186112",
 *      "frames": [
 *        [ "<x>", <s>, <state>, "<sum>" ],
 *        ...
 *      ]
 *    }
 *  }
 *
 *  - "checkpoint"      : checkpoint del bucle principal de Lehmer.
 *                        Si esta presente, es mas reciente que el de phi.
 *  - "phi_checkpoint"  : pila de recursion de phi_compute (fase phi).
 *                        Solo se incluye si se guardo durante phi.
 *
 *  Reglas de prioridad al cargar:
 *    1. Si existe checkpoint de bucle valido para x -> se usa ese y se
 *       descarta el de phi.
 *    2. Si solo existe phi_checkpoint valido para x -> se usa ese.
 *    3. Si ninguno -> app->loaded_resumable = 0 ("no reanudable").
 *
 *  Escritura atomica-ish: se escribe a "<path>.tmp" y luego se hace rename
 *  a "<path>". Si hay un crash a mitad de write, el JSON original no se
 *  corrompe.
 * ============================================================================
 */

#include "session.h"
#include "cJSON.h"
#include "core/gourdon.h"
#include "util/logger.h"

#include <SDL2/SDL.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* ============================================================================
 *  Buffer estatico para el checkpoint de phi
 *  ---------------------------------------------------------------------------
 *  GourdonPhiCheckpoint pesa ~196 KB (8192 * 24 B + cabecera). No puede ir
 *  en el stack de una funcion; se usa un buffer estatico de archivo.
 *  session_save y session_load solo se llaman desde el hilo principal,
 *  asi que no hace falta mutex adicional.
 * ============================================================================
 */
static GourdonPhiCheckpoint s_phi_buf;

/* ============================================================================
 *  session_save
 * ============================================================================
 */
int session_save(AppState *app, const char *path)
{
    if (!app || !path || !path[0]) return -1;

    int calc = atomic_load(&app->calculating);
    int tphi = gourdon_is_in_top_phi();

    LOG_INFO("session_save: calculating=%d in_top_phi=%d phase=%s",
             calc, tphi, gourdon_get_phase_name());

    cJSON *root = cJSON_CreateObject();
    if (!root) return -1;

    /* --- Estado base ---------------------------------------------------- */
    cJSON_AddStringToObject(root, "x", app->input_str);
    cJSON_AddNumberToObject(root, "progress", app->progress);

    {
        char opsbuf[32];
        snprintf(opsbuf, sizeof(opsbuf), "%llu",
                 (unsigned long long)gourdon_get_phi_ops());
        cJSON_AddStringToObject(root, "phi_ops", opsbuf);
    }
    cJSON_AddNumberToObject(root, "log_x", gourdon_get_log_x());
    cJSON_AddNumberToObject(root, "elapsed_sec", app->elapsed_sec);
    cJSON_AddNumberToObject(root, "last_backup_sec", app->last_backup_sec);

    /* --- Snapshot de phi si estamos en phi top-level -------------------- */
    /* El hilo de calculo sirve g_snap_requested desde check_controls(),
     * incluso si esta pausado (fix A). Si no esta en phi top-level, no
     * pedimos snapshot: no habria nada util que capturar. */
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

    /* --- Checkpoint del bucle principal --------------------------------- */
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

            cJSON_AddItemToObject(root, "checkpoint", cpj);
        }
    }

    /* --- Checkpoint de phi ---------------------------------------------- */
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

    /* --- Escritura atomica-ish (tmp + rename) --------------------------- */
    char tmp_path[APP_SESSION_PATH_MAX + 8];
    snprintf(tmp_path, sizeof(tmp_path), "%s.tmp", path);

    FILE *f = fopen(tmp_path, "w");
    if (!f) {
        LOG_WARN("session_save: fopen(%s) fallo", tmp_path);
        cJSON_Delete(root);
        return -1;
    }

    char *txt = cJSON_Print(root);
    cJSON_Delete(root);
    if (!txt) {
        fclose(f);
        remove(tmp_path);
        return -1;
    }

    int wr_ok = (fputs(txt, f) != EOF);
    fputc('\n', f);
    if (fclose(f) != 0) wr_ok = 0;
    free(txt);

    if (!wr_ok) {
        remove(tmp_path);
        return -1;
    }

    if (rename(tmp_path, path) != 0) {
        remove(tmp_path);
        LOG_WARN("session_save: rename(%s -> %s) fallo", tmp_path, path);
        return -1;
    }

    LOG_INFO("session_save: OK -> %s", path);
    return 0;
}

/* ============================================================================
 *  session_load
 * ============================================================================
 */
int session_load(AppState *app, const char *path)
{
    if (!app || !path || !path[0]) return -1;

    FILE *f = fopen(path, "r");
    if (!f) {
        /* Primer arranque: sin archivo, todo a default. */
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

    /* --- Campos base ---------------------------------------------------- */
    cJSON *xj = cJSON_GetObjectItem(root, "x");
    if (xj && cJSON_IsString(xj) && xj->valuestring) {
        snprintf(app->input_str, APP_INPUT_MAX, "%s", xj->valuestring);
    }

    cJSON *pj = cJSON_GetObjectItem(root, "progress");
    if (pj && cJSON_IsNumber(pj)) {
        double p = pj->valuedouble;
        if (p < 0.0) p = 0.0;
        if (p > 1.0) p = 1.0;
        app->progress = p;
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

    /* --- Reset checkpoints previos -------------------------------------- */
    int has_loop_cp = 0;
    int has_phi_cp  = 0;

    gourdon_checkpoint_clear_resume();
    gourdon_phi_checkpoint_clear_resume();

    /* --- Loop checkpoint ------------------------------------------------ */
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

            if (cx && cJSON_IsString(cx) && cx->valuestring)
                cp.x = strtoull(cx->valuestring, NULL, 10);
            if (ci && cJSON_IsString(ci) && ci->valuestring)
                cp.i = strtoull(ci->valuestring, NULL, 10);
            if (cs && cJSON_IsString(cs) && cs->valuestring)
                cp.sum = strtoull(cs->valuestring, NULL, 10);
            if (co && cJSON_IsString(co) && co->valuestring)
                cp.phi_ops = strtoull(co->valuestring, NULL, 10);

            if (cp.x != 0) {
                gourdon_checkpoint_set_resume(&cp);
                gourdon_checkpoint_set_live(&cp);
                has_loop_cp = 1;
            }
        }
    }

    /* --- Phi checkpoint ------------------------------------------------- */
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

    /* --- Prioridad: loop sobre phi -------------------------------------- */
    /* Si existe checkpoint de bucle, es mas reciente (phi ya termino).
     * Descartamos el de phi para que no interfiera en la reanudacion. */
    if (has_loop_cp) {
        gourdon_phi_checkpoint_clear_resume();
        has_phi_cp = 0;
    }

    app->loaded_resumable = (has_loop_cp || has_phi_cp) ? 1 : 0;

    LOG_INFO("session_load: has_loop_cp=%d has_phi_cp=%d resumable=%d",
             has_loop_cp, has_phi_cp, app->loaded_resumable);

    cJSON_Delete(root);
    return 0;
}
