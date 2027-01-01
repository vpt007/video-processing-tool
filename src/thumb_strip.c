#ifndef VPT_THUMB_STRIP_C
#define VPT_THUMB_STRIP_C

#include <pthread.h>
#include <stdatomic.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>

#include <libavcodec/avcodec.h>
#include <libavformat/avformat.h>
#include <libavutil/imgutils.h>
#include <libswscale/swscale.h>

#define TS_CELLS 12
#define TS_CELL_W 128
#define TS_CELL_H 72

typedef struct {
    atomic_int ready; /* 0=pending, 1=ready, -1=failed */
    int w, h;
    uint8_t *rgb;
} TSCell;

static TSCell g_ts_cells[TS_CELLS];
static pthread_t g_ts_thread;
static int g_ts_running = 0;
static atomic_int g_ts_cancel = 0;
static atomic_int g_ts_count_val = 0;
static char g_ts_path[OS_PATHMAX] = {0};

static void ts_free_cells(void)
{
    for (int i = 0; i < TS_CELLS; i++) {
        free(g_ts_cells[i].rgb);
        g_ts_cells[i].rgb = NULL;
        g_ts_cells[i].w = g_ts_cells[i].h = 0;
        atomic_store(&g_ts_cells[i].ready, 0);
    }
}

static void ts_stop(void)
{
    if (g_ts_running) {
        atomic_store(&g_ts_cancel, 1);
        pthread_join(g_ts_thread, NULL);
        g_ts_running = 0;
    }
    ts_free_cells();
    atomic_store(&g_ts_count_val, 0);
}

static void *ts_worker(void *arg)
{
    (void)arg;
    AVFormatContext *fmt = NULL;
    AVCodecContext *dec = NULL;
    struct SwsContext *sws = NULL;
    AVPacket *pkt = NULL;
    AVFrame *frm = NULL;

    if (avformat_open_input(&fmt, g_ts_path, NULL, NULL) < 0) goto out;
    if (avformat_find_stream_info(fmt, NULL) < 0) goto out;

    int vidx = av_find_best_stream(fmt, AVMEDIA_TYPE_VIDEO, -1, -1, NULL, 0);
    if (vidx < 0) goto out;
    AVStream *st = fmt->streams[vidx];
    const AVCodec *codec = avcodec_find_decoder(st->codecpar->codec_id);
    if (!codec) goto out;
    dec = avcodec_alloc_context3(codec);
    if (!dec) goto out;
    if (avcodec_parameters_to_context(dec, st->codecpar) < 0) goto out;
    dec->thread_count = 2;
    if (avcodec_open2(dec, codec, NULL) < 0) goto out;
    if (dec->width <= 0 || dec->height <= 0 || dec->pix_fmt == AV_PIX_FMT_NONE) goto out;

    double dur = (fmt->duration > 0) ? (double)fmt->duration / AV_TIME_BASE : 0.0;
    if (dur <= 0.0) dur = 1.0;

    int out_w = TS_CELL_W;
    int out_h = TS_CELL_H;
    if (dec->width > 0 && dec->height > 0) {
        double ar = (double)dec->width / (double)dec->height;
        out_h = TS_CELL_H;
        out_w = (int)(out_h * ar + 0.5);
        if (out_w < 32) out_w = 32;
        if (out_w > 256) out_w = 256;
    }

    sws = sws_getContext(dec->width, dec->height, dec->pix_fmt,
                         out_w, out_h, AV_PIX_FMT_RGB24,
                         SWS_BILINEAR, NULL, NULL, NULL);
    if (!sws) goto out;

    pkt = av_packet_alloc();
    frm = av_frame_alloc();
    if (!pkt || !frm) goto out;

    for (int ci = 0; ci < TS_CELLS; ci++) {
        if (atomic_load(&g_ts_cancel)) break;
        double t = dur * ((double)ci + 0.5) / (double)TS_CELLS;
        vp_smart_seek(fmt, vidx, t, dur);
        avcodec_flush_buffers(dec);

        int got_frame = 0;
        int tries = 0;
        while (!got_frame && tries < 120 && !atomic_load(&g_ts_cancel)) {
            if (av_read_frame(fmt, pkt) < 0) break;
            if (pkt->stream_index == vidx) {
                if (avcodec_send_packet(dec, pkt) == 0) {
                    if (avcodec_receive_frame(dec, frm) == 0)
                        got_frame = 1;
                }
                tries++;
            }
            av_packet_unref(pkt);
        }

        if (got_frame) {
            size_t nbytes = (size_t)out_w * (size_t)out_h * 3;
            uint8_t *rgb = (uint8_t *)malloc(nbytes);
            if (rgb) {
                uint8_t *dst[4] = {rgb, NULL, NULL, NULL};
                int dst_stride[4] = {out_w * 3, 0, 0, 0};
                sws_scale(sws, (const uint8_t *const *)frm->data, frm->linesize,
                          0, dec->height, dst, dst_stride);
                g_ts_cells[ci].rgb = rgb;
                g_ts_cells[ci].w = out_w;
                g_ts_cells[ci].h = out_h;
                atomic_store(&g_ts_cells[ci].ready, 1);
            } else {
                atomic_store(&g_ts_cells[ci].ready, -1);
            }
            av_frame_unref(frm);
        } else {
            atomic_store(&g_ts_cells[ci].ready, -1);
        }
    }

out:
    av_frame_free(&frm);
    av_packet_free(&pkt);
    sws_freeContext(sws);
    avcodec_free_context(&dec);
    avformat_close_input(&fmt);
    return NULL;
}

static void ts_begin(const char *path)
{
    ts_stop();
    if (!path || !path[0]) return;
    snprintf(g_ts_path, sizeof(g_ts_path), "%s", path);
    atomic_store(&g_ts_cancel, 0);
    atomic_store(&g_ts_count_val, TS_CELLS);
    if (pthread_create(&g_ts_thread, NULL, ts_worker, NULL) == 0)
        g_ts_running = 1;
    else
        atomic_store(&g_ts_count_val, 0);
}

static int ts_count(void)
{
    return atomic_load(&g_ts_count_val);
}

static int ts_cell_ready(int idx)
{
    if (idx < 0 || idx >= TS_CELLS) return 0;
    return atomic_load(&g_ts_cells[idx].ready);
}

static const uint8_t *ts_cell_rgb(int idx, int *w, int *h)
{
    if (idx < 0 || idx >= TS_CELLS) return NULL;
    if (atomic_load(&g_ts_cells[idx].ready) != 1) return NULL;
    if (w) *w = g_ts_cells[idx].w;
    if (h) *h = g_ts_cells[idx].h;
    return g_ts_cells[idx].rgb;
}

#endif /* VPT_THUMB_STRIP_C */
