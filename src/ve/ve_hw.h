#ifndef VPT_VE_HW_H
#define VPT_VE_HW_H

#include <stdbool.h>
#include <stdio.h>
#include <string.h>

#ifdef VE_WITH_LIBAV
#include <libavcodec/avcodec.h>
#include <libavutil/hwcontext.h>
#include <libavutil/opt.h>

typedef struct {
    const char *name;
    const char *label;
    bool is_hw;
    bool is_hevc;
    bool registered;
    bool usable;      /* true only if a real dummy avcodec_open2() succeeded */
} VeHwEntry;

#define VE_HW_MAX_ENTRIES 12

typedef struct {
    VeHwEntry entries[VE_HW_MAX_ENTRIES];
    int count;
    bool probed;
    enum AVHWDeviceType decode_type;
    char decode_name[32];
} VeHwCaps;

static VeHwCaps g_hw_caps = {0};

static inline enum AVHWDeviceType ve_hw_pick_decode_type(void)
{
    static const enum AVHWDeviceType k_pref[] = {
#if defined(_WIN32)
        AV_HWDEVICE_TYPE_D3D11VA,
        AV_HWDEVICE_TYPE_CUDA,
#elif defined(__APPLE__)
        AV_HWDEVICE_TYPE_VIDEOTOOLBOX,
#else
        AV_HWDEVICE_TYPE_VAAPI,
        AV_HWDEVICE_TYPE_CUDA,
#endif
        AV_HWDEVICE_TYPE_NONE
    };
    for (int i = 0; k_pref[i] != AV_HWDEVICE_TYPE_NONE; i++) {
        AVBufferRef *dev = NULL;
        if (av_hwdevice_ctx_create(&dev, k_pref[i], NULL, NULL, 0) == 0 && dev) {
            av_buffer_unref(&dev);
            return k_pref[i];
        }
    }
    return AV_HWDEVICE_TYPE_NONE;
}

static inline enum AVPixelFormat ve_hw_get_format_cb(AVCodecContext *ctx,
                                                     const enum AVPixelFormat *fmts)
{
    enum AVPixelFormat want = ctx->opaque ? *(enum AVPixelFormat *)ctx->opaque : AV_PIX_FMT_NONE;
    for (const enum AVPixelFormat *p = fmts; *p != AV_PIX_FMT_NONE; p++) {
        if (*p == want)
            return *p;
    }
    return fmts[0];
}

/* Attempt to attach a hardware decode device to `dec`.
 * Returns true if attached (and writes the HW pix_fmt into *out_hw_fmt).
 * Safe no-op fallback to CPU decode on failure. */
static inline bool ve_hw_try_attach_decoder(AVCodecContext *dec, const AVCodec *codec,
                                            enum AVPixelFormat *out_hw_fmt,
                                            enum AVPixelFormat *storage_slot)
{
    if (out_hw_fmt) *out_hw_fmt = AV_PIX_FMT_NONE;
    if (!dec || !codec || !storage_slot) return false;
    *storage_slot = AV_PIX_FMT_NONE;

    static const enum AVHWDeviceType k_pref[] = {
#if defined(_WIN32)
        AV_HWDEVICE_TYPE_D3D11VA,
        AV_HWDEVICE_TYPE_CUDA,
#elif defined(__APPLE__)
        AV_HWDEVICE_TYPE_VIDEOTOOLBOX,
#else
        AV_HWDEVICE_TYPE_VAAPI,
        AV_HWDEVICE_TYPE_CUDA,
#endif
        AV_HWDEVICE_TYPE_NONE
    };

    for (int t = 0; k_pref[t] != AV_HWDEVICE_TYPE_NONE; t++) {
        enum AVPixelFormat hw_fmt = AV_PIX_FMT_NONE;
        for (int i = 0; ; i++) {
            const AVCodecHWConfig *cfg = avcodec_get_hw_config(codec, i);
            if (!cfg) break;
            if ((cfg->methods & AV_CODEC_HW_CONFIG_METHOD_HW_DEVICE_CTX) &&
                cfg->device_type == k_pref[t]) {
                hw_fmt = cfg->pix_fmt;
                break;
            }
        }
        if (hw_fmt == AV_PIX_FMT_NONE) continue;

        AVBufferRef *dev = NULL;
        if (av_hwdevice_ctx_create(&dev, k_pref[t], NULL, NULL, 0) == 0 && dev) {
            dec->hw_device_ctx = dev;
            *storage_slot = hw_fmt;
            dec->opaque = storage_slot;
            dec->get_format = ve_hw_get_format_cb;
            if (out_hw_fmt) *out_hw_fmt = hw_fmt;
            return true;
        }
    }
    return false;
}

static inline const char *ve_hw_decode_backend_name(void)
{
    if (!g_hw_caps.probed) {
        g_hw_caps.decode_type = ve_hw_pick_decode_type();
        if (g_hw_caps.decode_type != AV_HWDEVICE_TYPE_NONE) {
            const char *n = av_hwdevice_get_type_name(g_hw_caps.decode_type);
            snprintf(g_hw_caps.decode_name, sizeof(g_hw_caps.decode_name), "%s", n ? n : "hw");
        } else {
            snprintf(g_hw_caps.decode_name, sizeof(g_hw_caps.decode_name), "CPU");
        }
    }
    return g_hw_caps.decode_name;
}

static inline bool ve_hw_test_encoder_open(const char *name)
{
    const AVCodec *enc = avcodec_find_encoder_by_name(name);
    if (!enc) return false;
    AVCodecContext *ctx = avcodec_alloc_context3(enc);
    if (!ctx) return false;

    ctx->width = 256;
    ctx->height = 144;
    ctx->time_base = (AVRational){1, 30};
    ctx->framerate = (AVRational){30, 1};
    ctx->gop_size = 30;
    ctx->max_b_frames = 0;
    if (strstr(name, "nvenc") || strstr(name, "qsv") || strstr(name, "amf"))
        ctx->pix_fmt = AV_PIX_FMT_NV12;
    else
        ctx->pix_fmt = AV_PIX_FMT_YUV420P;

    bool ok = (avcodec_open2(ctx, enc, NULL) == 0);
    avcodec_free_context(&ctx);
    return ok;
}

static inline void ve_hw_probe_all(void)
{
    if (g_hw_caps.probed) return;
    static const struct { const char *name; const char *label; bool hw; bool hevc; } k_cands[] = {
        {"h264_nvenc",        "H.264 (NVIDIA NVENC)",     true,  false},
        {"hevc_nvenc",        "H.265 (NVIDIA NVENC)",     true,  true},
        {"h264_amf",          "H.264 (AMD AMF)",          true,  false},
        {"hevc_amf",          "H.265 (AMD AMF)",          true,  true},
        {"h264_qsv",          "H.264 (Intel QSV)",        true,  false},
        {"hevc_qsv",          "H.265 (Intel QSV)",        true,  true},
        {"h264_videotoolbox", "H.264 (VideoToolbox)",     true,  false},
        {"h264_vaapi",        "H.264 (VAAPI)",            true,  false},
        {"libx264",           "H.264 (CPU / libx264)",    false, false},
        {"libx265",           "H.265 (CPU / libx265)",    false, true},
        {"libvpx-vp9",        "VP9 (CPU / libvpx-vp9)",   false, false},
    };
    int n = (int)(sizeof(k_cands) / sizeof(k_cands[0]));
    if (n > VE_HW_MAX_ENTRIES) n = VE_HW_MAX_ENTRIES;
    g_hw_caps.count = n;
    for (int i = 0; i < n; i++) {
        g_hw_caps.entries[i].name = k_cands[i].name;
        g_hw_caps.entries[i].label = k_cands[i].label;
        g_hw_caps.entries[i].is_hw = k_cands[i].hw;
        g_hw_caps.entries[i].is_hevc = k_cands[i].hevc;
        g_hw_caps.entries[i].registered = (avcodec_find_encoder_by_name(k_cands[i].name) != NULL);
        /* Only active-open HW encoders (CPU libx264/x265 are reliable if registered) */
        if (k_cands[i].hw && g_hw_caps.entries[i].registered)
            g_hw_caps.entries[i].usable = ve_hw_test_encoder_open(k_cands[i].name);
        else
            g_hw_caps.entries[i].usable = g_hw_caps.entries[i].registered;
    }
    g_hw_caps.decode_type = ve_hw_pick_decode_type();
    if (g_hw_caps.decode_type != AV_HWDEVICE_TYPE_NONE) {
        const char *dn = av_hwdevice_get_type_name(g_hw_caps.decode_type);
        snprintf(g_hw_caps.decode_name, sizeof(g_hw_caps.decode_name), "%s", dn ? dn : "hw");
    } else {
        snprintf(g_hw_caps.decode_name, sizeof(g_hw_caps.decode_name), "CPU");
    }
    g_hw_caps.probed = true;
}

static inline bool ve_hw_is_usable(const char *name)
{
    ve_hw_probe_all();
    for (int i = 0; i < g_hw_caps.count; i++) {
        if (strcmp(g_hw_caps.entries[i].name, name) == 0)
            return g_hw_caps.entries[i].usable;
    }
    return false;
}

/* hw_pref: 0=Auto, 1=CPU, 2=NVENC, 3=QSV, 4=AMF */
static inline const char *ve_hw_pick_video_codec(int hw_pref, bool want_hevc)
{
    ve_hw_probe_all();
    if (hw_pref == 2 && ve_hw_is_usable(want_hevc ? "hevc_nvenc" : "h264_nvenc"))
        return want_hevc ? "hevc_nvenc" : "h264_nvenc";
    if (hw_pref == 3 && ve_hw_is_usable(want_hevc ? "hevc_qsv" : "h264_qsv"))
        return want_hevc ? "hevc_qsv" : "h264_qsv";
    if (hw_pref == 4 && ve_hw_is_usable(want_hevc ? "hevc_amf" : "h264_amf"))
        return want_hevc ? "hevc_amf" : "h264_amf";
    if (hw_pref == 0) {
        const char *order_h264[] = {"h264_nvenc", "h264_amf", "h264_qsv", "h264_videotoolbox", "libx264", NULL};
        const char *order_hevc[] = {"hevc_nvenc", "hevc_amf", "hevc_qsv", "libx265", "libx264", NULL};
        const char **order = want_hevc ? order_hevc : order_h264;
        for (int i = 0; order[i]; i++) {
            if (ve_hw_is_usable(order[i]))
                return order[i];
        }
    }
    return want_hevc && ve_hw_is_usable("libx265") ? "libx265" : "libx264";
}

/* Apply native per-encoder quality and preset AVOptions instead of assuming x264 flags. */
static inline void ve_hw_apply_opts(AVCodecContext *ctx, const AVCodec *enc,
                                    const char *preset_in, int crf, int bitrate_kbps)
{
    const char *name = enc ? enc->name : "";
    const char *preset = (preset_in && preset_in[0]) ? preset_in : "medium";
    bool is_fast = (strcmp(preset, "fast") == 0 || strcmp(preset, "ultrafast") == 0);
    bool is_slow = (strcmp(preset, "slow") == 0);

    if (strstr(name, "nvenc")) {
        av_opt_set(ctx->priv_data, "preset", is_fast ? "p2" : (is_slow ? "p6" : "p4"), 0);
        if (bitrate_kbps > 0) {
            ctx->bit_rate = (int64_t)bitrate_kbps * 1000LL;
        } else {
            char cq[16];
            snprintf(cq, sizeof(cq), "%d", (crf >= 0 && crf <= 51) ? crf : 22);
            av_opt_set(ctx->priv_data, "rc", "vbr", 0);
            av_opt_set(ctx->priv_data, "cq", cq, 0);
        }
    } else if (strstr(name, "qsv")) {
        av_opt_set(ctx->priv_data, "preset", is_fast ? "veryfast" : (is_slow ? "slow" : "medium"), 0);
        if (bitrate_kbps > 0) {
            ctx->bit_rate = (int64_t)bitrate_kbps * 1000LL;
        } else {
            char q[16];
            snprintf(q, sizeof(q), "%d", (crf >= 1 && crf <= 51) ? crf : 22);
            av_opt_set(ctx->priv_data, "global_quality", q, 0);
        }
    } else if (strstr(name, "amf")) {
        av_opt_set(ctx->priv_data, "quality", is_fast ? "speed" : (is_slow ? "quality" : "balanced"), 0);
        if (bitrate_kbps > 0) {
            ctx->bit_rate = (int64_t)bitrate_kbps * 1000LL;
        } else {
            char qp[16];
            snprintf(qp, sizeof(qp), "%d", (crf >= 0 && crf <= 51) ? crf : 22);
            av_opt_set(ctx->priv_data, "rc", "cqp", 0);
            av_opt_set(ctx->priv_data, "qp_i", qp, 0);
            av_opt_set(ctx->priv_data, "qp_p", qp, 0);
        }
    } else {
        /* libx264 / libx265 / software encoders */
        av_opt_set(ctx->priv_data, "preset", preset, 0);
        if (bitrate_kbps > 0) {
            ctx->bit_rate = (int64_t)bitrate_kbps * 1000LL;
        } else if (crf >= 0 && crf <= 51) {
            char crf_s[16];
            snprintf(crf_s, sizeof(crf_s), "%d", crf);
            av_opt_set(ctx->priv_data, "crf", crf_s, 0);
        } else {
            av_opt_set(ctx->priv_data, "crf", "20", 0);
        }
    }
}

#endif /* VE_WITH_LIBAV */
#endif /* VPT_VE_HW_H */
