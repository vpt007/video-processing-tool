#ifndef VPT_VE_QUEUE_H
#define VPT_VE_QUEUE_H

#include <pthread.h>
#include <stdatomic.h>
#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define BQ_MAX_JOBS 64
#define VPT_QUEUE_FILE "vpt_queue.json"

typedef enum {
    BQ_PENDING = 0,
    BQ_RUNNING,
    BQ_DONE,
    BQ_FAILED,
    BQ_CANCELED
} BQStatus;

typedef struct {
    int id;
    char input[VE_PATH_MAX];
    char output_dir[VE_PATH_MAX];
    char output[VE_PATH_MAX];
    char temp_output[VE_PATH_MAX];
    ExportRequest req;
    atomic_int status;
    atomic_int cancel;
    _Atomic double fraction;
    _Atomic double start_time;
    _Atomic double elapsed;
    char err[256];
} BQJob;

typedef struct {
    pthread_mutex_t mu;
    pthread_t worker;
    int worker_running;
    atomic_int stop_all;
    atomic_int active_flag;
    int next_id;
    int count;
    BQJob jobs[BQ_MAX_JOBS];
} BatchQueue;

static BatchQueue g_bq = {0};
static int g_bq_inited = 0;

static void bq_save_unlocked(void)
{
    char qpath[OS_PATHMAX];
    FILE *f = fopen(vpt_data_path(qpath, sizeof(qpath), VPT_QUEUE_FILE), "w");
    if (!f) return;
    fprintf(f, "[\n");
    int first = 1;
    for (int i = 0; i < g_bq.count; i++) {
        int st = atomic_load(&g_bq.jobs[i].status);
        if (st == BQ_DONE) continue;
        if (!first) fprintf(f, ",\n");
        first = 0;
        /* Minimal escaped JSON lines for resume visibility */
        fprintf(f, "  {\"id\":%d,\"status\":%d,\"format\":\"%s\",\"vcodec\":\"%s\",\"acodec\":\"%s\",\"preset\":\"%s\",\"crf\":%d,\"vbr\":%d,\"abr\":%d,\"input\":\"",
                g_bq.jobs[i].id, st,
                g_bq.jobs[i].req.format, g_bq.jobs[i].req.vcodec,
                g_bq.jobs[i].req.acodec, g_bq.jobs[i].req.preset,
                g_bq.jobs[i].req.crf, g_bq.jobs[i].req.video_bitrate_kbps,
                g_bq.jobs[i].req.audio_bitrate_kbps);
        for (const char *c = g_bq.jobs[i].input; *c; c++) {
            if (*c == '\\' || *c == '"') fputc('\\', f);
            fputc(*c, f);
        }
        fprintf(f, "\",\"out_dir\":\"");
        for (const char *c = g_bq.jobs[i].output_dir; *c; c++) {
            if (*c == '\\' || *c == '"') fputc('\\', f);
            fputc(*c, f);
        }
        fprintf(f, "\"}");
    }
    fprintf(f, "\n]\n");
    fclose(f);
}

#include "vendor/cJSON.h"

static void bq_load_unlocked(void)
{
    char qpath[OS_PATHMAX];
    FILE *f = fopen(vpt_data_path(qpath, sizeof(qpath), VPT_QUEUE_FILE), "rb");
    if (!f) return;
    if (fseek(f, 0, SEEK_END) != 0) { fclose(f); return; }
    long sz = ftell(f);
    if (sz <= 0 || sz > 2 * 1024 * 1024) { fclose(f); return; }
    fseek(f, 0, SEEK_SET);
    char *txt = (char *)malloc((size_t)sz + 1);
    if (!txt) { fclose(f); return; }
    size_t got = fread(txt, 1, (size_t)sz, f);
    fclose(f);
    txt[got] = '\0';

    cJSON *arr = cJSON_Parse(txt);
    free(txt);
    if (!cJSON_IsArray(arr)) { cJSON_Delete(arr); return; }

    int n = cJSON_GetArraySize(arr);
    for (int i = 0; i < n && g_bq.count < BQ_MAX_JOBS; i++) {
        cJSON *it = cJSON_GetArrayItem(arr, i);
        cJSON *in_p = cJSON_GetObjectItemCaseSensitive(it, "input");
        if (!cJSON_IsString(in_p) || !in_p->valuestring || !in_p->valuestring[0]) continue;
        if (!os_exists(in_p->valuestring)) continue;

        BQJob *j = &g_bq.jobs[g_bq.count++];
        memset(j, 0, sizeof(*j));
        j->id = g_bq.next_id++;
        ve_copy(j->input, sizeof(j->input), in_p->valuestring);
        ve_copy(j->req.input, sizeof(j->req.input), in_p->valuestring);

        cJSON *od = cJSON_GetObjectItemCaseSensitive(it, "out_dir");
        if (cJSON_IsString(od) && od->valuestring)
            ve_copy(j->output_dir, sizeof(j->output_dir), od->valuestring);
        cJSON *fm = cJSON_GetObjectItemCaseSensitive(it, "format");
        if (cJSON_IsString(fm) && fm->valuestring)
            ve_copy(j->req.format, sizeof(j->req.format), fm->valuestring);
        cJSON *vc = cJSON_GetObjectItemCaseSensitive(it, "vcodec");
        if (cJSON_IsString(vc) && vc->valuestring)
            ve_copy(j->req.vcodec, sizeof(j->req.vcodec), vc->valuestring);
        cJSON *ac = cJSON_GetObjectItemCaseSensitive(it, "acodec");
        if (cJSON_IsString(ac) && ac->valuestring)
            ve_copy(j->req.acodec, sizeof(j->req.acodec), ac->valuestring);
        cJSON *pr = cJSON_GetObjectItemCaseSensitive(it, "preset");
        if (cJSON_IsString(pr) && pr->valuestring)
            ve_copy(j->req.preset, sizeof(j->req.preset), pr->valuestring);
        cJSON *crf = cJSON_GetObjectItemCaseSensitive(it, "crf");
        j->req.crf = cJSON_IsNumber(crf) ? crf->valueint : -1;
        cJSON *vbr = cJSON_GetObjectItemCaseSensitive(it, "vbr");
        j->req.video_bitrate_kbps = cJSON_IsNumber(vbr) ? vbr->valueint : 0;
        cJSON *abr = cJSON_GetObjectItemCaseSensitive(it, "abr");
        j->req.audio_bitrate_kbps = cJSON_IsNumber(abr) ? abr->valueint : 192;
        j->req.force_transcode = 1;
        /* Interrupted running jobs come back as Pending so user can resume */
        atomic_store(&j->status, BQ_PENDING);
        atomic_store(&j->cancel, 0);
        atomic_store(&j->fraction, 0.0);
        atomic_store(&j->elapsed, 0.0);
    }
    cJSON_Delete(arr);
}

static void bq_init(void)
{
    if (g_bq_inited) return;
    pthread_mutex_init(&g_bq.mu, NULL);
    g_bq.next_id = 1;
    g_bq.count = 0;
    g_bq.worker_running = 0;
    atomic_store(&g_bq.stop_all, 0);
    atomic_store(&g_bq.active_flag, 0);
    g_bq_inited = 1;
    pthread_mutex_lock(&g_bq.mu);
    bq_load_unlocked();
    pthread_mutex_unlock(&g_bq.mu);
}

static int bq_add(const char *input_path, const char *output_dir, const ExportRequest *req)
{
    if (!g_bq_inited) bq_init();
    if (!input_path || !input_path[0]) return -1;
    pthread_mutex_lock(&g_bq.mu);
    if (g_bq.count >= BQ_MAX_JOBS) {
        pthread_mutex_unlock(&g_bq.mu);
        return -1;
    }
    BQJob *j = &g_bq.jobs[g_bq.count++];
    memset(j, 0, sizeof(*j));
    j->id = g_bq.next_id++;
    ve_copy(j->input, sizeof(j->input), input_path);
    ve_copy(j->output_dir, sizeof(j->output_dir), output_dir ? output_dir : "");
    if (req) {
        j->req = *req;
    } else {
        j->req.crf = -1;
    }
    ve_copy(j->req.input, sizeof(j->req.input), input_path);
    atomic_store(&j->status, BQ_PENDING);
    atomic_store(&j->cancel, 0);
    atomic_store(&j->fraction, 0.0);
    atomic_store(&j->elapsed, 0.0);
    int id = j->id;
    bq_save_unlocked();
    pthread_mutex_unlock(&g_bq.mu);
    return id;
}

static void bq_remove(int id)
{
    if (!g_bq_inited) return;
    pthread_mutex_lock(&g_bq.mu);
    /* The worker retains a pointer into jobs until its export completes. */
    if (atomic_load(&g_bq.active_flag)) {
        for (int i = 0; i < g_bq.count; i++)
            if (g_bq.jobs[i].id == id && atomic_load(&g_bq.jobs[i].status) == BQ_RUNNING)
                atomic_store(&g_bq.jobs[i].cancel, 1);
        pthread_mutex_unlock(&g_bq.mu);
        return;
    }
    for (int i = 0; i < g_bq.count; i++) {
        if (g_bq.jobs[i].id == id) {
            if (atomic_load(&g_bq.jobs[i].status) == BQ_RUNNING) {
                atomic_store(&g_bq.jobs[i].cancel, 1);
            } else {
                for (int k = i; k + 1 < g_bq.count; k++)
                    g_bq.jobs[k] = g_bq.jobs[k + 1];
                g_bq.count--;
                bq_save_unlocked();
            }
            break;
        }
    }
    pthread_mutex_unlock(&g_bq.mu);
}

static void bq_clear_finished(void)
{
    if (!g_bq_inited) return;
    pthread_mutex_lock(&g_bq.mu);
    if (atomic_load(&g_bq.active_flag)) {
        pthread_mutex_unlock(&g_bq.mu);
        return;
    }
    int w = 0;
    for (int i = 0; i < g_bq.count; i++) {
        int st = atomic_load(&g_bq.jobs[i].status);
        if (st == BQ_DONE || st == BQ_CANCELED)
            continue;
        if (w != i) g_bq.jobs[w] = g_bq.jobs[i];
        w++;
    }
    g_bq.count = w;
    bq_save_unlocked();
    pthread_mutex_unlock(&g_bq.mu);
}

static void bq_retry_failed(void)
{
    if (!g_bq_inited) return;
    pthread_mutex_lock(&g_bq.mu);
    if (atomic_load(&g_bq.active_flag)) {
        pthread_mutex_unlock(&g_bq.mu);
        return;
    }
    for (int i = 0; i < g_bq.count; i++) {
        int st = atomic_load(&g_bq.jobs[i].status);
        if (st == BQ_FAILED || st == BQ_CANCELED) {
            atomic_store(&g_bq.jobs[i].status, BQ_PENDING);
            atomic_store(&g_bq.jobs[i].cancel, 0);
            atomic_store(&g_bq.jobs[i].fraction, 0.0);
            g_bq.jobs[i].err[0] = '\0';
        }
    }
    bq_save_unlocked();
    pthread_mutex_unlock(&g_bq.mu);
}

static int bq_progress_cb(void *user, double frac, double cur, double total)
{
    BQJob *j = (BQJob *)user;
    (void)cur; (void)total;
    if (frac < 0.0) frac = 0.0;
    if (frac > 1.0) frac = 1.0;
    atomic_store(&j->fraction, frac);
    double st = atomic_load(&j->start_time);
    if (st > 0.0) atomic_store(&j->elapsed, export_now_sec() - st);
    return atomic_load(&j->cancel) || atomic_load(&g_bq.stop_all);
}

static void *bq_worker_thread(void *arg)
{
    (void)arg;
    for (;;) {
        if (atomic_load(&g_bq.stop_all)) break;

        int idx = -1;
        pthread_mutex_lock(&g_bq.mu);
        for (int i = 0; i < g_bq.count; i++) {
            if (atomic_load(&g_bq.jobs[i].status) == BQ_PENDING) {
                idx = i;
                atomic_store(&g_bq.jobs[i].status, BQ_RUNNING);
                atomic_store(&g_bq.jobs[i].cancel, 0);
                atomic_store(&g_bq.jobs[i].fraction, 0.0);
                atomic_store(&g_bq.jobs[i].start_time, export_now_sec());
                atomic_store(&g_bq.jobs[i].elapsed, 0.0);
                break;
            }
        }
        pthread_mutex_unlock(&g_bq.mu);

        if (idx < 0) break;

        BQJob *j = &g_bq.jobs[idx];
        int renamed = 0;
        export_build_output_path(j->input, j->output_dir, j->output,
                                 (int)sizeof(j->output), &renamed);
        const char *ext = os_path_ext(j->output);
        if (ext && ext[0]) {
            size_t bl = (size_t)(ext - j->output);
            if (bl + 6 + strlen(ext) < sizeof(j->temp_output)) {
                memcpy(j->temp_output, j->output, bl);
                snprintf(j->temp_output + bl, sizeof(j->temp_output) - bl, ".part%s", ext);
            } else {
                ve_copy(j->temp_output, sizeof(j->temp_output), j->output);
            }
        } else {
            snprintf(j->temp_output, sizeof(j->temp_output), "%s.part", j->output);
        }

        VeScript s;
        memset(&s, 0, sizeof(s));
        VePlan *p = (VePlan *)calloc(1, sizeof(VePlan));
        char err[512] = {0};
        int rc = -1;

        if (!p) {
            snprintf(j->err, sizeof(j->err), "Out of memory");
        } else if (!export_build_script_struct(&j->req, j->temp_output, &s, err, (int)sizeof(err))) {
            snprintf(j->err, sizeof(j->err), "%s", err);
        } else if (!ve_plan(&s, p, err, (int)sizeof(err))) {
            snprintf(j->err, sizeof(j->err), "%s", err);
        } else {
            if (j->req.format[0]) ve_copy(p->format, sizeof(p->format), j->req.format);
            if (j->req.vcodec[0]) ve_copy(p->vcodec, sizeof(p->vcodec), j->req.vcodec);
            if (j->req.acodec[0]) ve_copy(p->acodec, sizeof(p->acodec), j->req.acodec);
            if (j->req.preset[0]) ve_copy(p->preset, sizeof(p->preset), j->req.preset);
            p->crf = j->req.crf;
            p->video_bitrate_kbps = j->req.video_bitrate_kbps;
            p->audio_bitrate_kbps = j->req.audio_bitrate_kbps;
            if (j->req.force_transcode) {
                p->force_transcode = true;
                p->lossless = false;
                if (p->video == VE_COPY) p->video = VE_TRANSCODE;
                if (p->audio == VE_COPY && !p->drop_all_audio) p->audio = VE_TRANSCODE;
            }
            rc = ve_execute(p, bq_progress_cb, j, err, (int)sizeof(err));
            if (rc != 0) snprintf(j->err, sizeof(j->err), "%s", err);
        }

        ve_script_free(&s);
        free(p);

        if (rc == VE_ECANCELED || atomic_load(&j->cancel) || atomic_load(&g_bq.stop_all)) {
            remove(j->temp_output);
            ve_copy(j->err, sizeof(j->err), "Cancelled");
            atomic_store(&j->status, BQ_CANCELED);
        } else if (rc == 0) {
            if (os_atomic_rename(j->temp_output, j->output) == 0) {
                atomic_store(&j->fraction, 1.0);
                j->err[0] = '\0';
                atomic_store(&j->status, BQ_DONE);
            } else {
                remove(j->temp_output);
                ve_copy(j->err, sizeof(j->err), "Could not move output file");
                atomic_store(&j->status, BQ_FAILED);
            }
        } else {
            remove(j->temp_output);
            atomic_store(&j->status, BQ_FAILED);
        }
        pthread_mutex_lock(&g_bq.mu);
        bq_save_unlocked();
        pthread_mutex_unlock(&g_bq.mu);
    }
    atomic_store(&g_bq.active_flag, 0);
    return NULL;
}

static bool bq_is_running(void)
{
    bool running = atomic_load(&g_bq.active_flag) != 0;
    /* Called by the UI thread. Publish the last output only after the worker exits. */
    if (!running && g_bq.worker_running) {
        pthread_join(g_bq.worker, NULL);
        g_bq.worker_running = 0;
        for (int i = 0; i < g_bq.count; i++)
            if (atomic_load(&g_bq.jobs[i].status) == BQ_DONE && g_bq.jobs[i].output[0])
                ve_copy(g_ui_last_output, sizeof(g_ui_last_output), g_bq.jobs[i].output);
    }
    return running;
}

static void bq_start(void)
{
    if (!g_bq_inited) bq_init();
    if (bq_is_running()) return;
    if (g_bq.worker_running) {
        pthread_join(g_bq.worker, NULL);
        g_bq.worker_running = 0;
    }
    atomic_store(&g_bq.stop_all, 0);
    atomic_store(&g_bq.active_flag, 1);
    if (pthread_create(&g_bq.worker, NULL, bq_worker_thread, NULL) == 0) {
        g_bq.worker_running = 1;
    } else {
        atomic_store(&g_bq.active_flag, 0);
    }
}

static void bq_cancel_all(void)
{
    atomic_store(&g_bq.stop_all, 1);
}

static void bq_shutdown(void)
{
    if (!g_bq_inited) return;
    atomic_store(&g_bq.stop_all, 1);
    if (g_bq.worker_running) {
        pthread_join(g_bq.worker, NULL);
        g_bq.worker_running = 0;
    }
    pthread_mutex_destroy(&g_bq.mu);
    g_bq_inited = 0;
}

static int bq_pending_count(void)
{
    int n = 0;
    for (int i = 0; i < g_bq.count; i++)
        if (atomic_load(&g_bq.jobs[i].status) == BQ_PENDING) n++;
    return n;
}

#endif /* VPT_VE_QUEUE_H */
