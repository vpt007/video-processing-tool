#ifndef VPT_AUDIO_WAVE_C
#define VPT_AUDIO_WAVE_C

#include <math.h>
#include <pthread.h>
#include <stdatomic.h>
#include <stdlib.h>
#include <string.h>

#include <libavcodec/avcodec.h>
#include <libavformat/avformat.h>
#include <libavutil/channel_layout.h>
#include <libswresample/swresample.h>

#include "vp_engine.h"

#define AW_MAX_TRACKS 32
#define AW_BINS 512

typedef struct {
    atomic_int ready; /* 0=pending, 1=ready, -1=failed */
    int stream_index;
    float peaks[AW_BINS];
} AWTrack;

static AWTrack g_aw_tracks[AW_MAX_TRACKS];
static int g_aw_count = 0;
static pthread_t g_aw_thread;
static int g_aw_running = 0;
static atomic_int g_aw_cancel = 0;
static char g_aw_path[OS_PATHMAX] = {0};

static void aw_stop(void)
{
    if (g_aw_running) {
        atomic_store(&g_aw_cancel, 1);
        pthread_join(g_aw_thread, NULL);
        g_aw_running = 0;
    }
    for (int i = 0; i < AW_MAX_TRACKS; i++) {
        atomic_store(&g_aw_tracks[i].ready, 0);
        g_aw_tracks[i].stream_index = -1;
        memset(g_aw_tracks[i].peaks, 0, sizeof(g_aw_tracks[i].peaks));
    }
    g_aw_count = 0;
}

static void aw_decode_track(AVFormatContext *fmt, int ti)
{
    int sidx = g_aw_tracks[ti].stream_index;
    if (sidx < 0 || (unsigned)sidx >= fmt->nb_streams) {
        atomic_store(&g_aw_tracks[ti].ready, -1);
        return;
    }
    AVStream *st = fmt->streams[sidx];
    const AVCodec *codec = avcodec_find_decoder(st->codecpar->codec_id);
    if (!codec) { atomic_store(&g_aw_tracks[ti].ready, -1); return; }
    AVCodecContext *dec = avcodec_alloc_context3(codec);
    if (!dec) { atomic_store(&g_aw_tracks[ti].ready, -1); return; }
    if (avcodec_parameters_to_context(dec, st->codecpar) < 0 ||
        avcodec_open2(dec, codec, NULL) < 0) {
        avcodec_free_context(&dec);
        atomic_store(&g_aw_tracks[ti].ready, -1);
        return;
    }
    if (dec->sample_rate <= 0 || dec->ch_layout.nb_channels <= 0 ||
        dec->sample_fmt == AV_SAMPLE_FMT_NONE) {
        avcodec_free_context(&dec);
        atomic_store(&g_aw_tracks[ti].ready, -1);
        return;
    }

    AVChannelLayout mono = AV_CHANNEL_LAYOUT_MONO;
    SwrContext *swr = NULL;
    int dst_sr = 8000;
    if (swr_alloc_set_opts2(&swr, &mono, AV_SAMPLE_FMT_FLT, dst_sr,
                            &dec->ch_layout, dec->sample_fmt, dec->sample_rate,
                            0, NULL) < 0 || swr_init(swr) < 0) {
        swr_free(&swr);
        avcodec_free_context(&dec);
        atomic_store(&g_aw_tracks[ti].ready, -1);
        return;
    }

    double dur = (fmt->duration > 0) ? (double)fmt->duration / AV_TIME_BASE : 0.0;
    if (dur <= 0.0) dur = 1.0;

    AVPacket *pkt = av_packet_alloc();
    AVFrame *frm = av_frame_alloc();
    float *out_buf = NULL;
    int out_cap = 0;
    float max_peak = 0.0f;

    /* High-detail waveform extraction:
       - Short files (<= 120s): full sequential decode into 512 bins.
       - Long files (> 120s): 128 smart-seeked bursts, subdivided into 4 sub-peaks
         each (= 512 distinct bars) for crisp authentic NLE waveform texture! */
    if (dur > 120.0) {
        const int n_slots = 128;
        const int sub = AW_BINS / n_slots; /* 4 */
        const int max_pkts_per_slot = 24;
        for (int sl = 0; sl < n_slots && !atomic_load(&g_aw_cancel) && pkt && frm; sl++) {
            double t = dur * ((double)sl + 0.5) / (double)n_slots;
            vp_smart_seek(fmt, -1, t, dur);
            avcodec_flush_buffers(dec);

            float sub_pk[4] = {0};
            int sub_cnt[4] = {0};
            int total_s = 0;
            int got_pkts = 0;
            int reads = 0;
            /* Roughly cap sample collection to 4 equal buckets per burst */
            const int bucket_samples = 960; /* 120ms @ 8kHz */
            while (got_pkts < max_pkts_per_slot && reads < 220 &&
                   total_s < bucket_samples * sub && !atomic_load(&g_aw_cancel)) {
                if (av_read_frame(fmt, pkt) < 0) break;
                reads++;
                if (pkt->stream_index == sidx) {
                    got_pkts++;
                    if (avcodec_send_packet(dec, pkt) == 0) {
                        while (avcodec_receive_frame(dec, frm) == 0) {
                            int max_out = swr_get_out_samples(swr, frm->nb_samples);
                            if (max_out > out_cap) {
                                float *nb = (float *)realloc(out_buf, (size_t)max_out * sizeof(float));
                                if (!nb) { av_frame_unref(frm); break; }
                                out_buf = nb;
                                out_cap = max_out;
                            }
                            uint8_t *dst_ptr = (uint8_t *)out_buf;
                            int got = swr_convert(swr, &dst_ptr, max_out,
                                                  (const uint8_t *const *)frm->data,
                                                  frm->nb_samples);
                            for (int s = 0; s < got && total_s < bucket_samples * sub; s++) {
                                int bi = total_s / bucket_samples;
                                float v = fabsf(out_buf[s]);
                                if (v > sub_pk[bi]) sub_pk[bi] = v;
                                sub_cnt[bi]++;
                                total_s++;
                            }
                            av_frame_unref(frm);
                        }
                    }
                }
                av_packet_unref(pkt);
            }
            for (int j = 0; j < sub; j++) {
                float p = (sub_cnt[j] > 0) ? sub_pk[j] : sub_pk[0];
                int idx = sl * sub + j;
                if (idx < AW_BINS) {
                    g_aw_tracks[ti].peaks[idx] = p;
                    if (p > max_peak) max_peak = p;
                }
            }
        }
    } else {
        int64_t total_est = (int64_t)(dur * dst_sr);
        if (total_est < AW_BINS) total_est = AW_BINS;
        av_seek_frame(fmt, -1, 0, AVSEEK_FLAG_BACKWARD);
        avcodec_flush_buffers(dec);
        int64_t sample_pos = 0;
        while (!atomic_load(&g_aw_cancel) && pkt && frm && av_read_frame(fmt, pkt) >= 0) {
            if (pkt->stream_index == sidx) {
                if (avcodec_send_packet(dec, pkt) == 0) {
                    while (avcodec_receive_frame(dec, frm) == 0) {
                        int max_out = swr_get_out_samples(swr, frm->nb_samples);
                        if (max_out > out_cap) {
                            float *nb = (float *)realloc(out_buf, (size_t)max_out * sizeof(float));
                            if (!nb) { av_frame_unref(frm); break; }
                            out_buf = nb;
                            out_cap = max_out;
                        }
                        uint8_t *dst_ptr = (uint8_t *)out_buf;
                        int got = swr_convert(swr, &dst_ptr, max_out,
                                              (const uint8_t *const *)frm->data,
                                              frm->nb_samples);
                        for (int s = 0; s < got; s++) {
                            int bin = (int)((sample_pos * AW_BINS) / total_est);
                            if (bin >= AW_BINS) bin = AW_BINS - 1;
                            if (bin >= 0) {
                                float v = fabsf(out_buf[s]);
                                if (v > g_aw_tracks[ti].peaks[bin])
                                    g_aw_tracks[ti].peaks[bin] = v;
                                if (v > max_peak) max_peak = v;
                            }
                            sample_pos++;
                        }
                        av_frame_unref(frm);
                    }
                }
            }
            av_packet_unref(pkt);
        }
    }

    if (max_peak > 1e-4f) {
        float inv = 1.0f / max_peak;
        for (int b = 0; b < AW_BINS; b++) {
            float n = g_aw_tracks[ti].peaks[b] * inv;
            g_aw_tracks[ti].peaks[b] = powf(n, 0.70f);
        }
    }

    free(out_buf);
    av_frame_free(&frm);
    av_packet_free(&pkt);
    swr_free(&swr);
    avcodec_free_context(&dec);
    atomic_store(&g_aw_tracks[ti].ready, atomic_load(&g_aw_cancel) ? 0 : 1);
}

static void *aw_worker(void *arg)
{
    (void)arg;
    AVFormatContext *fmt = NULL;
    if (avformat_open_input(&fmt, g_aw_path, NULL, NULL) < 0) return NULL;
    if (avformat_find_stream_info(fmt, NULL) < 0) {
        avformat_close_input(&fmt);
        return NULL;
    }
    for (int i = 0; i < g_aw_count && !atomic_load(&g_aw_cancel); i++) {
        aw_decode_track(fmt, i);
    }
    avformat_close_input(&fmt);
    return NULL;
}

static void aw_begin(const char *path, const VPStreamInfo *tracks, int count)
{
    aw_stop();
    if (!path || !path[0] || !tracks || count <= 0) return;
    snprintf(g_aw_path, sizeof(g_aw_path), "%s", path);
    if (count > AW_MAX_TRACKS) count = AW_MAX_TRACKS;
    g_aw_count = count;
    for (int i = 0; i < count; i++) {
        g_aw_tracks[i].stream_index = tracks[i].index;
        atomic_store(&g_aw_tracks[i].ready, 0);
        memset(g_aw_tracks[i].peaks, 0, sizeof(g_aw_tracks[i].peaks));
    }
    atomic_store(&g_aw_cancel, 0);
    if (pthread_create(&g_aw_thread, NULL, aw_worker, NULL) == 0)
        g_aw_running = 1;
}

static int aw_ready(int track_idx)
{
    if (track_idx < 0 || track_idx >= g_aw_count) return 0;
    return atomic_load(&g_aw_tracks[track_idx].ready);
}

static const float *aw_peaks(int track_idx, int *out_count)
{
    if (track_idx < 0 || track_idx >= g_aw_count ||
        atomic_load(&g_aw_tracks[track_idx].ready) != 1) {
        if (out_count) *out_count = 0;
        return NULL;
    }
    if (out_count) *out_count = AW_BINS;
    return g_aw_tracks[track_idx].peaks;
}

#endif /* VPT_AUDIO_WAVE_C */
