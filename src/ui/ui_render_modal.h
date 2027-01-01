#ifndef VPT_UI_RENDER_MODAL_H
#define VPT_UI_RENDER_MODAL_H

/* Dedicated full-featured Render / Export modal dialog.
 * - Pre-export: choose output folder/name, resolution, container, codec,
 *   quality preset, CRF/bitrate, audio codec/bitrate, and review active edits.
 * - During export: wide unclipped progress bar, elapsed time, ETA, and Cancel.
 */

static bool g_render_modal_open = false;
static bool g_render_modal_should_open = false;
static char g_rm_outdir[OS_PATHMAX] = {0};
static int  g_rm_res_idx = 0;        /* 0=Original, 1=4K, 2=1080p, 3=720p, 4=480p, 5=Custom */
static int  g_rm_custom_w = 1280;
static int  g_rm_custom_h = 720;
static bool g_rm_keep_aspect = true;
static int  g_rm_fmt_idx = 0;        /* 0=Same, 1=mp4, 2=mkv, 3=mov, 4=webm, 5=avi */
static int  g_rm_vcodec_idx = 0;     /* 0=Auto, 1=libx264, 2=libx265, 3=vp9, 4=nvenc, 5=amf, 6=qsv */
static int  g_rm_preset_idx = 1;     /* 0=Fast, 1=Medium, 2=High Quality */
static int  g_rm_rate_mode = 0;      /* 0=CRF, 1=Bitrate */
static int  g_rm_crf = 20;
static int  g_rm_vbitrate = 4500;
static int  g_rm_acodec_idx = 0;     /* 0=Auto/Keep, 1=AAC, 2=MP3, 3=Opus */
static int  g_rm_abitrate = 192;

static void render_modal_open(void)
{
    if (!vp || !current_video_path[0]) return;
    if (g_prefs.quick_save || !g_rm_outdir[0]) {
        if (g_prefs.quick_save)
            os_path_dirname(g_rm_outdir, sizeof(g_rm_outdir), current_video_path);
        else
            ve_copy(g_rm_outdir, sizeof(g_rm_outdir), g_prefs.last_out_dir);
    }
    if (src_width > 0 && src_height > 0 && g_rm_custom_w <= 2) {
        g_rm_custom_w = src_width;
        g_rm_custom_h = src_height;
    }
    g_render_modal_should_open = true;
    g_render_modal_open = true;
}

static void render_modal_draw(void)
{
    if (g_render_modal_should_open) {
        igOpenPopup_Str("Export / Render Video", 0);
        g_render_modal_should_open = false;
    }
    ImGuiViewport *mv = igGetMainViewport();
    ImVec2 center = {mv->WorkPos.x + mv->WorkSize.x * 0.5f,
                     mv->WorkPos.y + mv->WorkSize.y * 0.5f};
    igSetNextWindowPos(center, ImGuiCond_Always, (ImVec2){0.5f, 0.5f});
    igSetNextWindowSize((ImVec2){580.0f, 0.0f}, ImGuiCond_Always);

    if (!igBeginPopupModal("Export / Render Video", &g_render_modal_open,
                           ImGuiWindowFlags_AlwaysAutoResize | ImGuiWindowFlags_NoMove)) {
        return;
    }

    const char *res_labels[]    = {"Original", "4K (3840 x 2160)", "1080p (1920 x 1080)",
                                   "720p (1280 x 720)", "480p (854 x 480)", "Custom"};
    const int   res_w[]         = {0, 3840, 1920, 1280, 854, 0};
    const int   res_h[]         = {0, 2160, 1080, 720,  480, 0};
    const char *fmts[]          = {"", "mp4", "mkv", "mov", "webm", "avi"};
    const char *fmt_labels[]    = {"Same as source", "MP4 (.mp4)", "MKV (.mkv)",
                                   "MOV (.mov)", "WebM (.webm)", "AVI (.avi)"};
    const char *vcodecs[]       = {"auto", "libx264", "libx265", "libvpx-vp9",
                                   "h264_nvenc", "h264_amf", "h264_qsv"};
    const char *vcodec_labels[] = {"Auto (best GPU/CPU)", "H.264 (libx264)",
                                   "H.265 / HEVC (libx265)", "VP9 (libvpx-vp9)",
                                   "H.264 (NVIDIA NVENC)", "H.264 (AMD AMF)",
                                   "H.264 (Intel QSV)"};
    const char *presets[]       = {"fast", "medium", "slow"};
    const char *preset_labels[] = {"Fast (smaller wait)", "Medium (balanced)", "High Quality (slower)"};
    const char *acodecs[]       = {"", "aac", "libmp3lame", "libopus"};
    const char *acodec_labels[] = {"Auto / AAC", "AAC", "MP3 (libmp3lame)", "Opus (libopus)"};

    /* ── Live Export Progress View ── */
    if (export_active()) {
        double f = export_fraction();
        double el = export_elapsed_sec();
        double eta = export_eta_sec();
        char el_s[24], eta_s[24], bar_txt[32];
        format_mmss(el, el_s, sizeof(el_s));
        if (f < 0.10)
            snprintf(bar_txt, sizeof(bar_txt), "%.1f%%", f * 100.0);
        else
            snprintf(bar_txt, sizeof(bar_txt), "%d%%", (int)(f * 100.0 + 0.5));

        igTextUnformatted("Rendering your video...", NULL);
        igSpacing();
        igProgressBar((float)f, (ImVec2){-FLT_MIN, 28.0f}, bar_txt);
        igSpacing();

        igTextColored(g_theme.text_muted, "Elapsed: %s", el_s);
        igSameLine(0, 24);
        if (eta >= 0.0) {
            format_mmss(eta, eta_s, sizeof(eta_s));
            double spx = export_speed_x();
            if (spx > 0.05)
                igTextColored(g_theme.accent, "Estimated Remaining: %s  (%.1fx speed)", eta_s, spx);
            else
                igTextColored(g_theme.accent, "Estimated Remaining: %s", eta_s);
        } else {
            igTextColored(g_theme.text_muted, "Estimated Remaining: Measuring real encode speed...");
        }

        const char *dest_p = export_active_output();
        if (dest_p && dest_p[0]) {
            igSpacing();
            igPushTextWrapPos(igGetCursorPosX() + 540.0f);
            igTextColored(g_theme.text_muted, "Destination: %s", dest_p);
            igPopTextWrapPos();
        }
        igSpacing();
        igSeparator();
        igSpacing();
        igPushStyleColor_Vec4(ImGuiCol_Button, g_theme.danger);
        igPushStyleColor_Vec4(ImGuiCol_ButtonHovered, g_theme.danger_hover);
        if (igButton("Cancel Export", (ImVec2){150, 34}))
            export_request_cancel();
        igPopStyleColor(2);
        igSameLine(0, 10);
        if (igButton("Hide Window", (ImVec2){130, 34})) {
            g_render_modal_open = false;
            igCloseCurrentPopup();
        }
        igEndPopup();
        return;
    }

    /* Auto-close modal once export finishes so result/error dialog shows cleanly */
    if (!export_active() && error_message != NULL) {
        g_render_modal_open = false;
        igCloseCurrentPopup();
        igEndPopup();
        return;
    }

    /* ── Pre-Export Settings View ── */
    igTextUnformatted("Output Location", NULL);
    float avail = igGetContentRegionAvail().x;
    igSetNextItemWidth(avail - 118.0f);
    igInputTextWithHint("##rm_outdir", "Choose output folder...", g_rm_outdir, sizeof(g_rm_outdir), 0, NULL, NULL);
    igSameLine(0, 8);
    if (igButton(i_folder_open " Browse", (ImVec2){110, 0})) {
        const char *f = tinyfd_selectFolderDialog("Select Output Folder", g_rm_outdir);
        if (f) {
            ve_copy(g_rm_outdir, sizeof(g_rm_outdir), f);
            ve_copy(g_prefs.last_out_dir, sizeof(g_prefs.last_out_dir), f);
        }
    }

    char prev_out[OS_PATHMAX];
    int auto_num = 0;
    export_preview_output_path(current_video_path, g_rm_outdir, prev_out, sizeof(prev_out), &auto_num);
    const char *bn = os_path_basename(prev_out);
    if (auto_num)
        igTextColored(g_theme.warning, "Will save as: %s (auto-numbered)", bn ? bn : prev_out);
    else
        igTextColored(g_theme.text_muted, "Will save as: %s", bn ? bn : prev_out);

    igSpacing();
    igSeparator();
    igSpacing();

    igTextUnformatted("Video Settings", NULL);
    igSetNextItemWidth(260);
    igCombo_Str_arr("Resolution", &g_rm_res_idx, res_labels, 6, -1);

    if (g_rm_res_idx == 5) {
        igCheckbox("Keep aspect ratio", &g_rm_keep_aspect);
        igSetNextItemWidth(115);
        igInputInt("Width", &g_rm_custom_w, 0, 0, 0);
        if (g_rm_custom_w < 16) g_rm_custom_w = 16;
        if (!g_rm_keep_aspect) {
            igSameLine(0, 12);
            igSetNextItemWidth(115);
            igInputInt("Height", &g_rm_custom_h, 0, 0, 0);
            if (g_rm_custom_h < 16) g_rm_custom_h = 16;
        }
    }
    int target_w = (g_rm_res_idx == 5) ? g_rm_custom_w : res_w[g_rm_res_idx];
    if (target_w > 0 && src_width > 0 && target_w > src_width)
        igTextColored(g_theme.warning, "Note: upscaling from %dx%d may reduce sharpness.", src_width, src_height);

    igSetNextItemWidth(260);
    igCombo_Str_arr("Container", &g_rm_fmt_idx, fmt_labels, 6, -1);
    igSetNextItemWidth(260);
    igCombo_Str_arr("Video Codec", &g_rm_vcodec_idx, vcodec_labels, 7, -1);
    if (g_rm_vcodec_idx >= 4 && !ve_hw_is_usable(vcodecs[g_rm_vcodec_idx]))
        igTextColored(g_theme.warning, "Encoder unavailable on this GPU/driver — will auto-fallback to libx264.");

    igSetNextItemWidth(260);
    igCombo_Str_arr("Quality Preset", &g_rm_preset_idx, preset_labels, 3, -1);

    igRadioButton_IntPtr("Constant Quality (CRF)", &g_rm_rate_mode, 0);
    igSameLine(0, 18);
    igRadioButton_IntPtr("Target Bitrate (kbps)", &g_rm_rate_mode, 1);
    igSetNextItemWidth(260);
    if (g_rm_rate_mode == 0)
        igSliderInt("CRF (lower = sharper)", &g_rm_crf, 14, 35, "%d", 0);
    else
        igSliderInt("Bitrate (kbps)", &g_rm_vbitrate, 500, 30000, "%d kbps", 0);

    igSpacing();
    igSeparator();
    igSpacing();
    igTextUnformatted("Audio Settings", NULL);
    igSetNextItemWidth(260);
    igCombo_Str_arr("Audio Codec", &g_rm_acodec_idx, acodec_labels, 4, -1);
    igSetNextItemWidth(260);
    igSliderInt("Audio Bitrate", &g_rm_abitrate, 64, 320, "%d kbps", 0);

    igSpacing();
    igSeparator();
    igSpacing();

    igPushStyleColor_Vec4(ImGuiCol_Button, g_theme.accent);
    igPushStyleColor_Vec4(ImGuiCol_ButtonHovered, g_theme.accent_hover);
    if (igButton("Start Export", (ImVec2){160, 36})) {
        float dur = vp ? (float)vp_engine_duration(vp->eng) : 0.0f;
        float te = (g_trim_end > 0.0f) ? g_trim_end : dur;
        int has_trim = (g_trim_start > 0.0f) || (g_trim_end > 0.0f && g_trim_end < dur);
        ExportRequest req;
        memset(&req, 0, sizeof(req));
        req.cfg = video_config;
        req.trim_start = g_trim_start;
        req.trim_end = te;
        req.duration = dur;
        req.has_trim = has_trim && should_trim;
        req.crop_enabled = crop_enabled;
        if (crop_enabled && src_width > 0 && src_height > 0) {
            float sl, st, sr, sb;
            crop_disp_to_src(crop_l, crop_t, crop_r, crop_b,
                             video_config.rotate, video_config.flip_h, video_config.flip_v,
                             &sl, &st, &sr, &sb);
            req.crop_x = (int)(sl * src_width);
            req.crop_y = (int)(st * src_height);
            req.crop_w = (int)((sr - sl) * src_width) & ~1;
            req.crop_h = (int)((sb - st) * src_height) & ~1;
        }
        if (g_rm_res_idx > 0) {
            req.scale_enabled = 1;
            if (g_rm_res_idx == 5) {
                req.scale_w = g_rm_custom_w & ~1;
                req.scale_h = g_rm_keep_aspect ? -1 : (g_rm_custom_h & ~1);
                req.scale_keep_aspect = g_rm_keep_aspect ? 1 : 0;
            } else {
                req.scale_w = res_w[g_rm_res_idx];
                req.scale_h = res_h[g_rm_res_idx];
                req.scale_keep_aspect = 1;
            }
        }
        if (g_rm_fmt_idx > 0)
            ve_copy(req.format, sizeof(req.format), fmts[g_rm_fmt_idx]);
        const char *chosen_vc = (g_rm_vcodec_idx == 0)
            ? ve_hw_pick_video_codec(g_prefs.hw_accel, false)
            : vcodecs[g_rm_vcodec_idx];
        ve_copy(req.vcodec, sizeof(req.vcodec), chosen_vc);
        if (g_rm_acodec_idx > 0)
            ve_copy(req.acodec, sizeof(req.acodec), acodecs[g_rm_acodec_idx]);
        ve_copy(req.preset, sizeof(req.preset), presets[g_rm_preset_idx]);
        req.crf = (g_rm_rate_mode == 0) ? g_rm_crf : -1;
        req.video_bitrate_kbps = (g_rm_rate_mode == 1) ? g_rm_vbitrate : 0;
        req.audio_bitrate_kbps = g_rm_abitrate;
        if (g_rm_fmt_idx > 0 || g_rm_res_idx > 0 || g_rm_acodec_idx > 0)
            req.force_transcode = 1;

        ve_copy(req.thumbnail, sizeof(req.thumbnail), add_thumbnail_path);
        ve_copy(req.subtitle, sizeof(req.subtitle), add_subtitle_path);
        ve_copy(req.subtitle_lang, sizeof(req.subtitle_lang), add_subtitle_lang);
        req.remove_sub_enabled = remove_sub_enabled;
        req.remove_sub_index = remove_sub_index;
        req.n_drop_audio = 0;
        for (int i = 0; i < audio_track_count && req.n_drop_audio < 16; i++)
            if (audio_removed[i])
                req.drop_audio_index[req.n_drop_audio++] = audio_tracks[i].index;

        jh_generate_log();
        export_start(current_video_path, g_rm_outdir, &req);
    }
    igPopStyleColor(2);
    igSameLine(0, 10);
    if (igButton("Close", (ImVec2){110, 36})) {
        g_render_modal_open = false;
        igCloseCurrentPopup();
    }
    igEndPopup();
}

#endif /* VPT_UI_RENDER_MODAL_H */
