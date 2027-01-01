#ifndef VPT_UI_TABS_H
#define VPT_UI_TABS_H

/* Full redesigned implementations of Convert, Repair, Settings, and Info tabs.
 * All four tabs are permanently enabled with responsive 2-column card layouts,
 * auto-sized buttons (zero clipped labels), and full-height secondary panels. */

static inline bool ui_card_begin_ex(const char *id, ImVec2 size, ImGuiWindowFlags flags)
{
    igPushStyleVar_Vec2(ImGuiStyleVar_WindowPadding, (ImVec2){16.0f, 14.0f});
    igPushStyleVar_Float(ImGuiStyleVar_ChildRounding, 8.0f);
    bool open = igBeginChild_Str(id, size, ImGuiChildFlags_Borders | ImGuiChildFlags_AlwaysUseWindowPadding, flags);
    return open;
}

static inline bool ui_card_begin(const char *id, ImVec2 size)
{
    return ui_card_begin_ex(id, size, 0);
}

static inline void ui_card_end(void)
{
    igEndChild();
    igPopStyleVar(2);
}

static inline void ui_btn_pad_begin(void)
{
    igPushStyleVar_Vec2(ImGuiStyleVar_FramePadding, (ImVec2){14.0f, 7.0f});
}

static inline void ui_btn_pad_end(void)
{
    igPopStyleVar(1);
}

static void render_tab_convert(void)
{
    static char cv_input[OS_PATHMAX] = {0};
    static int cv_fmt_idx = 0;
    static int cv_vcodec_idx = 0;
    static int cv_acodec_idx = 0;
    static int cv_preset_idx = 1; /* Medium */
    static int cv_rate_mode = 0;  /* 0=CRF, 1=Bitrate */
    static int cv_crf = 20;
    static int cv_vbitrate = 4000;
    static int cv_abitrate = 192;

    const char *fmts[]     = {"mp4", "mkv", "mov", "webm", "avi"};
    const char *vcodecs[]  = {"auto", "libx264", "libx265", "libvpx-vp9", "h264_nvenc", "h264_qsv", "h264_amf"};
    const char *vlabels[]  = {"Auto (best GPU / CPU)", "H.264 (CPU / libx264)",
                              "H.265 / HEVC (libx265)", "VP9 (libvpx-vp9)",
                              "H.264 (NVIDIA NVENC)", "H.264 (Intel QSV)", "H.264 (AMD AMF)"};
    const char *acodecs[]  = {"aac", "libmp3lame", "libopus"};
    const char *alabels[]  = {"AAC", "MP3 (libmp3lame)", "Opus (libopus)"};
    const char *presets[]  = {"fast", "medium", "slow"};
    const char *plabels[]  = {"Fast", "Medium", "High Quality (Slow)"};

    if (!cv_input[0] && current_video_path[0])
        ve_copy(cv_input, sizeof(cv_input), current_video_path);

    const char *out_dir_use = g_prefs.quick_save ? "" : g_prefs.last_out_dir;
    const char *active_vc = (cv_vcodec_idx == 0)
        ? ve_hw_pick_video_codec(g_prefs.hw_accel, false)
        : vcodecs[cv_vcodec_idx];

    igBeginChild_Str("##convert_scroll", (ImVec2){0, 0}, ImGuiChildFlags_None, 0);

    /* Header */
    igTextUnformatted("Video Transcoding & Conversion", NULL);
    igSameLine(0, 14);
    igTextColored(g_theme.text_muted, "Convert containers, codecs, quality, or process multiple videos in a batch queue.");
    igSpacing();

    /* ── Card 1: Source Input ── */
    if (ui_card_begin_ex("##cv_src_card", (ImVec2){0, 108}, ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse)) {
        igTextColored(g_theme.text_muted, "INPUT VIDEO");
        float avail = igGetContentRegionAvail().x;
        bool has_active = current_video_path[0] != '\0';
        float btn_use_w = has_active ? 116.0f : 0.0f;
        float btn_brw_w = 112.0f;
        float gap = 8.0f;
        float input_w = avail - btn_brw_w - (has_active ? (btn_use_w + gap) : 0.0f) - gap;
        if (input_w < 160.0f) input_w = 160.0f;

        igSetNextItemWidth(input_w);
        igInputTextWithHint("##cv_in", "Choose a video file to convert...", cv_input, sizeof(cv_input), 0, NULL, NULL);
        igSameLine(0, gap);
        if (igButton(i_folder_open " Browse##cv", (ImVec2){btn_brw_w, 0})) {
            const char *f = tinyfd_openFileDialog("Select Video to Convert", "", 0, NULL, NULL, 0);
            if (f) ve_copy(cv_input, sizeof(cv_input), f);
        }
        if (has_active) {
            igSameLine(0, gap);
            if (igButton("Use Active##cv", (ImVec2){btn_use_w, 0}))
                ve_copy(cv_input, sizeof(cv_input), current_video_path);
        }
    }
    ui_card_end();
    igSpacing();

    /* ── Row 2: Two Balanced Encoding Cards ── */
    float row_w = igGetContentRegionAvail().x;
    float col_gap = 12.0f;
    float left_w = (row_w - col_gap) * 0.54f;
    float right_w = row_w - col_gap - left_w;
    float enc_h = 392.0f;

    /* Left Card: Video Settings (no internal scrollbar needed) */
    if (ui_card_begin_ex("##cv_vid_card", (ImVec2){left_w, enc_h},
                         ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse)) {
        igTextColored(g_theme.text_muted, "VIDEO ENCODING");
        igSpacing();
        float cw = igGetContentRegionAvail().x;
        float half = (cw - 12.0f) * 0.5f;

        /* Row: Container + Quality Preset */
        igBeginGroup();
        igTextUnformatted("Output Container", NULL);
        igSetNextItemWidth(half);
        igCombo_Str_arr("##cv_fmt", &cv_fmt_idx, fmts, 5, -1);
        igEndGroup();

        igSameLine(0, 12);
        igBeginGroup();
        igTextUnformatted("Quality Preset", NULL);
        igSetNextItemWidth(half);
        igCombo_Str_arr("##cv_preset", &cv_preset_idx, plabels, 3, -1);
        igEndGroup();

        igSpacing();
        igTextUnformatted("Video Codec", NULL);
        igSetNextItemWidth(-FLT_MIN);
        igCombo_Str_arr("##cv_vcodec", &cv_vcodec_idx, vlabels, 7, -1);
        if (cv_vcodec_idx >= 4 && !ve_hw_is_usable(vcodecs[cv_vcodec_idx])) {
            igTextColored(g_theme.warning, "Unavailable on this GPU/driver — will auto-fallback to libx264.");
        } else if (cv_vcodec_idx == 0) {
            igTextColored(g_theme.accent, "Active encoder: %s", active_vc);
        } else {
            igTextColored(g_theme.text_muted, "Using explicit encoder: %s", active_vc);
        }

        igSpacing();
        igRadioButton_IntPtr("Constant Quality (CRF)", &cv_rate_mode, 0);
        igSameLine(0, 20);
        igRadioButton_IntPtr("Target Bitrate (kbps)", &cv_rate_mode, 1);

        if (cv_rate_mode == 0) {
            igTextColored(g_theme.text_muted, "CRF Quality: %d  (lower = sharper, larger file)", cv_crf);
            igSetNextItemWidth(-FLT_MIN);
            igSliderInt("##cv_crf", &cv_crf, 14, 35, "", 0);
        } else {
            igTextColored(g_theme.text_muted, "Target Video Bitrate: %d kbps", cv_vbitrate);
            igSetNextItemWidth(-FLT_MIN);
            igSliderInt("##cv_vbr", &cv_vbitrate, 500, 25000, "", 0);
        }
    }
    ui_card_end();

    igSameLine(0, col_gap);

    /* Right Card: Audio + Summary + Actions */
    if (ui_card_begin_ex("##cv_aud_card", (ImVec2){right_w, enc_h},
                         ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse)) {
        igTextColored(g_theme.text_muted, "AUDIO & EXPORT");
        igSpacing();

        igTextUnformatted("Audio Codec", NULL);
        igSetNextItemWidth(-FLT_MIN);
        igCombo_Str_arr("##cv_acodec", &cv_acodec_idx, alabels, 3, -1);

        igSpacing();
        igTextColored(g_theme.text_muted, "Audio Bitrate: %d kbps", cv_abitrate);
        igSetNextItemWidth(-FLT_MIN);
        igSliderInt("##cv_abr", &cv_abitrate, 64, 320, "", 0);

        igSpacing();
        igSeparator();
        igSpacing();

        if (cv_rate_mode == 0)
            igTextColored(g_theme.text_muted, "Summary: .%s  •  %s  •  %s  •  CRF %d  •  %s %dk",
                          fmts[cv_fmt_idx], active_vc, presets[cv_preset_idx], cv_crf, acodecs[cv_acodec_idx], cv_abitrate);
        else
            igTextColored(g_theme.text_muted, "Summary: .%s  •  %s  •  %s  •  %dk  •  %s %dk",
                          fmts[cv_fmt_idx], active_vc, presets[cv_preset_idx], cv_vbitrate, acodecs[cv_acodec_idx], cv_abitrate);

        igTextColored(g_theme.text_muted, "Destination: %s",
                      g_prefs.quick_save ? "Same folder as input video"
                                         : (g_prefs.last_out_dir[0] ? g_prefs.last_out_dir : "Not set (defaults to input folder)"));

        igSpacing();
        if (export_active()) {
            double f = export_fraction();
            double el = export_elapsed_sec();
            double eta = export_eta_sec();
            char el_s[24], eta_s[24], pct_s[16], ov[96];
            format_mmss(el, el_s, sizeof(el_s));
            if (f < 0.10) snprintf(pct_s, sizeof(pct_s), "%.1f%%", f * 100.0);
            else          snprintf(pct_s, sizeof(pct_s), "%d%%", (int)(f * 100.0 + 0.5));
            if (eta >= 0.0) {
                format_mmss(eta, eta_s, sizeof(eta_s));
                snprintf(ov, sizeof(ov), "%s  |  %s elapsed  |  ETA %s", pct_s, el_s, eta_s);
            } else {
                snprintf(ov, sizeof(ov), "%s  |  %s elapsed", pct_s, el_s);
            }
            float bw = igGetContentRegionAvail().x - 104.0f;
            if (bw < 100.0f) bw = 100.0f;
            igProgressBar((float)f, (ImVec2){bw, 34.0f}, ov);
            igSameLine(0, 8);
            igPushStyleColor_Vec4(ImGuiCol_Button, g_theme.danger);
            if (igButton("Cancel##cv", (ImVec2){96, 34}))
                export_request_cancel();
            igPopStyleColor(1);
        } else {
            bool can = cv_input[0] != '\0' && os_exists(cv_input);
            igBeginDisabled(!can);
            ui_btn_pad_begin();
            igPushStyleColor_Vec4(ImGuiCol_Button, g_theme.accent);
            igPushStyleColor_Vec4(ImGuiCol_ButtonHovered, g_theme.accent_hover);
            if (igButton("Start Conversion", (ImVec2){0, 36})) {
                ExportRequest req;
                memset(&req, 0, sizeof(req));
                ve_copy(req.format, sizeof(req.format), fmts[cv_fmt_idx]);
                ve_copy(req.vcodec, sizeof(req.vcodec), active_vc);
                ve_copy(req.acodec, sizeof(req.acodec), acodecs[cv_acodec_idx]);
                ve_copy(req.preset, sizeof(req.preset), presets[cv_preset_idx]);
                req.crf = (cv_rate_mode == 0) ? cv_crf : -1;
                req.video_bitrate_kbps = (cv_rate_mode == 1) ? cv_vbitrate : 0;
                req.audio_bitrate_kbps = cv_abitrate;
                req.force_transcode = 1;
                export_start(cv_input, out_dir_use, &req);
            }
            igPopStyleColor(2);
            igSameLine(0, 8);
            if (igButton("+ Add to Batch Queue", (ImVec2){0, 36})) {
                ExportRequest req;
                memset(&req, 0, sizeof(req));
                ve_copy(req.format, sizeof(req.format), fmts[cv_fmt_idx]);
                ve_copy(req.vcodec, sizeof(req.vcodec), active_vc);
                ve_copy(req.acodec, sizeof(req.acodec), acodecs[cv_acodec_idx]);
                ve_copy(req.preset, sizeof(req.preset), presets[cv_preset_idx]);
                req.crf = (cv_rate_mode == 0) ? cv_crf : -1;
                req.video_bitrate_kbps = (cv_rate_mode == 1) ? cv_vbitrate : 0;
                req.audio_bitrate_kbps = cv_abitrate;
                req.force_transcode = 1;
                bq_add(cv_input, out_dir_use, &req);
            }
            ui_btn_pad_end();
            igEndDisabled();
            if (!can) {
                igSameLine(0, 10);
                igTextColored(g_theme.text_muted, "Select a valid video first.");
            }
        }
    }
    ui_card_end();
    igSpacing();

    /* ── Card 3: Full-Width Batch Processing Queue ── */
    float rem_h = igGetContentRegionAvail().y;
    if (rem_h < 220.0f) rem_h = 220.0f;
    if (ui_card_begin("##cv_bq_card", (ImVec2){0, rem_h})) {
        igTextColored(g_theme.text_muted, "BATCH PROCESSING QUEUE");
        igSameLine(0, 12);
        igTextColored(g_theme.accent, "%d items  (%d pending)", g_bq.count, bq_pending_count());
        igSpacing();

        /* Center the batch action buttons cleanly across the card */
        ui_btn_pad_begin();
        const char *bl_add = i_folder_open " Add Files...";
        const char *bl_start = "Start Batch";
        const char *bl_cancel = "Cancel Batch";
        const char *bl_retry = "Retry Failed";
        const char *bl_clear = "Clear Finished";
        float bpad_x = 14.0f * 2.0f;
        float bgap = 10.0f;
        float tot_bw = (igCalcTextSize(bl_add, NULL, false, -1.0f).x + bpad_x)
                     + (igCalcTextSize(bl_start, NULL, false, -1.0f).x + bpad_x)
                     + (igCalcTextSize(bl_cancel, NULL, false, -1.0f).x + bpad_x)
                     + (igCalcTextSize(bl_retry, NULL, false, -1.0f).x + bpad_x)
                     + (igCalcTextSize(bl_clear, NULL, false, -1.0f).x + bpad_x)
                     + bgap * 4.0f;
        float b_avail = igGetContentRegionAvail().x;
        if (b_avail > tot_bw)
            igSetCursorPosX(igGetCursorPosX() + (b_avail - tot_bw) * 0.5f);

        if (igButton(i_folder_open " Add Files...##bq", (ImVec2){0, 32})) {
            const char *sel = tinyfd_openFileDialog("Add Videos to Batch Queue", "", 0, NULL, NULL, 1);
            if (sel) {
                ExportRequest req;
                memset(&req, 0, sizeof(req));
                ve_copy(req.format, sizeof(req.format), fmts[cv_fmt_idx]);
                ve_copy(req.vcodec, sizeof(req.vcodec), active_vc);
                ve_copy(req.acodec, sizeof(req.acodec), acodecs[cv_acodec_idx]);
                ve_copy(req.preset, sizeof(req.preset), presets[cv_preset_idx]);
                req.crf = (cv_rate_mode == 0) ? cv_crf : -1;
                req.video_bitrate_kbps = (cv_rate_mode == 1) ? cv_vbitrate : 0;
                req.audio_bitrate_kbps = cv_abitrate;
                req.force_transcode = 1;
                size_t slen = strlen(sel);
                char *buf = (char *)malloc(slen + 1);
                if (buf) {
                    memcpy(buf, sel, slen + 1);
                    char *tok = strtok(buf, "|");
                    while (tok) {
                        if (tok[0] && os_exists(tok))
                            bq_add(tok, out_dir_use, &req);
                        tok = strtok(NULL, "|");
                    }
                    free(buf);
                }
            }
        }
        igSameLine(0, bgap);
        bool bq_run = bq_is_running();
        igBeginDisabled(bq_run || bq_pending_count() == 0);
        igPushStyleColor_Vec4(ImGuiCol_Button, g_theme.success);
        if (igButton("Start Batch", (ImVec2){0, 32}))
            bq_start();
        igPopStyleColor(1);
        igEndDisabled();
        igSameLine(0, bgap);
        igBeginDisabled(!bq_run);
        igPushStyleColor_Vec4(ImGuiCol_Button, g_theme.danger);
        if (igButton("Cancel Batch", (ImVec2){0, 32}))
            bq_cancel_all();
        igPopStyleColor(1);
        igEndDisabled();
        igSameLine(0, bgap);
        igBeginDisabled(bq_run);
        if (igButton("Retry Failed", (ImVec2){0, 32}))
            bq_retry_failed();
        igEndDisabled();
        igSameLine(0, bgap);
        igBeginDisabled(bq_run);
        if (igButton("Clear Finished", (ImVec2){0, 32}))
            bq_clear_finished();
        igEndDisabled();
        ui_btn_pad_end();

        igSpacing();
        if (g_bq.count > 0 && igBeginTable("##bq_tbl", 5,
            ImGuiTableFlags_Borders | ImGuiTableFlags_RowBg | ImGuiTableFlags_ScrollY,
            (ImVec2){0, 0}, 0)) {
            igTableSetupColumn("#", ImGuiTableColumnFlags_WidthFixed, 36.0f, 0);
            igTableSetupColumn("File", ImGuiTableColumnFlags_WidthStretch, 0.0f, 0);
            igTableSetupColumn("Format / Codec", ImGuiTableColumnFlags_WidthFixed, 170.0f, 0);
            igTableSetupColumn("Progress", ImGuiTableColumnFlags_WidthFixed, 210.0f, 0);
            igTableSetupColumn("Actions", ImGuiTableColumnFlags_WidthFixed, 120.0f, 0);
            igTableHeadersRow();
            for (int i = 0; i < g_bq.count; i++) {
                BQJob *jb = &g_bq.jobs[i];
                int st = atomic_load(&jb->status);
                igPushID_Int(jb->id);
                igTableNextRow(0, 0);
                igTableSetColumnIndex(0);
                igText("%d", i + 1);
                igTableSetColumnIndex(1);
                const char *bn = os_path_basename(jb->input);
                igTextUnformatted(bn ? bn : jb->input, NULL);
                igTableSetColumnIndex(2);
                igText("%s / %s", jb->req.format[0] ? jb->req.format : "auto",
                       jb->req.vcodec[0] ? jb->req.vcodec : "auto");
                igTableSetColumnIndex(3);
                if (st == BQ_RUNNING) {
                    double f = atomic_load(&jb->fraction);
                    double el = atomic_load(&jb->elapsed);
                    char ov[48];
                    snprintf(ov, sizeof(ov), "%.1f%% (%.0fs)", f * 100.0, el);
                    igProgressBar((float)f, (ImVec2){-FLT_MIN, 0}, ov);
                } else if (st == BQ_DONE) {
                    igTextColored(g_theme.success, "Done");
                } else if (st == BQ_FAILED) {
                    igTextColored(g_theme.danger, "Failed");
                    if (jb->err[0]) tooltip(jb->err);
                } else if (st == BQ_CANCELED) {
                    igTextColored(g_theme.warning, "Cancelled");
                } else {
                    igTextColored(g_theme.text_muted, "Pending");
                }
                igTableSetColumnIndex(4);
                if (st == BQ_DONE && jb->output[0]) {
                    if (igButton("Open", (ImVec2){58, 0}))
                        os_open_folder_for_file(jb->output);
                    igSameLine(0, 4);
                }
                igBeginDisabled(bq_run && st != BQ_RUNNING);
                if (igButton(st == BQ_RUNNING ? "Cancel" : "Remove", (ImVec2){0, 0}))
                    bq_remove(jb->id);
                igEndDisabled();
                igPopID();
            }
            igEndTable();
        } else if (g_bq.count == 0) {
            ImVec2 rem = igGetContentRegionAvail();
            ImVec2 p0 = igGetCursorScreenPos();
            ImDrawList *dl = igGetWindowDrawList();
            ImDrawList_AddRectFilled(dl, p0, (ImVec2){p0.x + rem.x, p0.y + rem.y},
                                     g_theme.tl_header_bg, 6.0f, 0);
            ImDrawList_AddRect(dl, p0, (ImVec2){p0.x + rem.x, p0.y + rem.y},
                               g_theme.border_col, 6.0f, 1.0f, 0);
            const char *m1 = "Queue is empty";
            const char *m2 = "Click \"Add Files...\" above or drag & drop multiple video files anywhere onto the window.";
            ImVec2 s1 = igCalcTextSize(m1, NULL, false, -1.0f);
            ImVec2 s2 = igCalcTextSize(m2, NULL, false, -1.0f);
            igSetCursorScreenPos((ImVec2){p0.x + (rem.x - s1.x) * 0.5f, p0.y + rem.y * 0.5f - 18.0f});
            igTextUnformatted(m1, NULL);
            igSetCursorScreenPos((ImVec2){p0.x + (rem.x - s2.x) * 0.5f, p0.y + rem.y * 0.5f + 8.0f});
            igTextColored(g_theme.text_muted, "%s", m2);
            igSetCursorScreenPos(p0);
            igDummy(rem);
        }
    }
    ui_card_end();
    igEndChild();
}

static void render_tab_repair(void)
{
    static char rp_corrupt[OS_PATHMAX] = {0};
    static char rp_sample[OS_PATHMAX] = {0};
    static char rp_report[2048] = {0};
    static int rp_last_rc = 0;

    bool rp_busy = export_repair_active() != 0;
    export_repair_poll(rp_report, sizeof(rp_report), &rp_last_rc);

    igBeginChild_Str("##repair_scroll", (ImVec2){0, 0}, ImGuiChildFlags_None, 0);
    igTextUnformatted("Video File Repair & Structure Diagnostics", NULL);
    igSameLine(0, 14);
    igTextColored(g_theme.text_muted,
                  "Inspect damaged containers and attempt lossless background remux recovery.");
    igSpacing();

    ImVec2 total = igGetContentRegionAvail();
    float gap = 12.0f;
    float left_w = (total.x - gap) * 0.52f;
    float right_w = total.x - gap - left_w;
    float card_h = total.y - 2.0f;
    if (card_h < 340.0f) card_h = 340.0f;

    /* Left Card: Inputs + Actions + Guide */
    if (ui_card_begin("##rp_left_card", (ImVec2){left_w, card_h})) {
        igTextColored(g_theme.text_muted, "SOURCE FILE");
        igSpacing();

        float avail = igGetContentRegionAvail().x;
        bool has_active = current_video_path[0] != '\0';
        float use_w = has_active ? 110.0f : 0.0f;
        float brw_w = 108.0f;
        float igap = 8.0f;

        igTextUnformatted("Corrupted Video File", NULL);
        float in1_w = avail - brw_w - (has_active ? (use_w + igap) : 0.0f) - igap;
        if (in1_w < 120.0f) in1_w = 120.0f;
        igSetNextItemWidth(in1_w);
        igInputTextWithHint("##rp_in", "Select corrupted video...", rp_corrupt, sizeof(rp_corrupt), 0, NULL, NULL);
        igSameLine(0, igap);
        if (igButton(i_folder_open " Browse##rp1", (ImVec2){brw_w, 0})) {
            const char *f = tinyfd_openFileDialog("Select Corrupted Video", "", 0, NULL, NULL, 0);
            if (f) ve_copy(rp_corrupt, sizeof(rp_corrupt), f);
        }
        if (has_active) {
            igSameLine(0, igap);
            if (igButton("Use Active##rp", (ImVec2){use_w, 0}))
                ve_copy(rp_corrupt, sizeof(rp_corrupt), current_video_path);
        }

        igSpacing();
        igSeparator();
        igSpacing();

        bool has_file = rp_corrupt[0] != '\0' && os_exists(rp_corrupt);
        ui_btn_pad_begin();
        igBeginDisabled(!has_file || rp_busy);
        if (igButton("Analyze Structure", (ImVec2){0, 36})) {
            rp_last_rc = export_analyze_media(rp_corrupt, rp_report, sizeof(rp_report));
        }
        igSameLine(0, 10);
        igPushStyleColor_Vec4(ImGuiCol_Button, g_theme.accent);
        igPushStyleColor_Vec4(ImGuiCol_ButtonHovered, g_theme.accent_hover);
        if (igButton(rp_busy ? "Repairing..." : "Attempt Repair", (ImVec2){0, 36})) {
            const char *out_dir_use = g_prefs.quick_save ? "" : g_prefs.last_out_dir;
            rp_last_rc = export_repair_start(rp_corrupt, NULL, out_dir_use, rp_report, sizeof(rp_report));
        }
        igPopStyleColor(2);
        igEndDisabled();
        ui_btn_pad_end();

        if (rp_busy) {
            igSpacing();
            igTextColored(g_theme.accent, "Repair is running in the background — UI stays responsive.");
        } else if (!has_file) {
            igSpacing();
            igTextColored(g_theme.text_muted, "Select an existing video file to enable structure analysis and repair.");
        }

        igSpacing();
        igSeparator();
        igSpacing();
        igTextColored(g_theme.text_muted, "HOW REPAIR WORKS");
        igSpacing();
        igBulletText("Analyze Structure reads container headers, duration, bitrate, and every stream.");
        igBulletText("Attempt Repair tries to recover streams into a new container.");
        igBulletText("The original file is never overwritten — output is saved safely as *_Processed.");
        igBulletText("Deep moov-atom grafting from a healthy sample is reserved for a future update.");
    }
    ui_card_end();

    igSameLine(0, gap);

    /* Right Card: Diagnostic / Repair Report Console */
    if (ui_card_begin("##rp_right_card", (ImVec2){right_w, card_h})) {
        igTextColored(g_theme.text_muted, "DIAGNOSTIC & REPAIR REPORT");
        igSameLine(0, 12);
        if (rp_busy)
            igTextColored(g_theme.accent, "[RUNNING]");
        else if (!rp_report[0])
            igTextColored(g_theme.text_muted, "[READY]");
        else if (rp_last_rc == 0)
            igTextColored(g_theme.success, "[OK]");
        else
            igTextColored(g_theme.warning, "[WARNING]");
        igSpacing();

        float log_h = igGetContentRegionAvail().y - 52.0f;
        if (log_h < 120.0f) log_h = 120.0f;
        ImVec4 console_bg = g_prefs.dark_mode
            ? ui_rgba(16, 18, 22, 1.0f)
            : ui_rgba(241, 245, 249, 1.0f);
        igPushStyleColor_Vec4(ImGuiCol_ChildBg, console_bg);
        igPushStyleVar_Vec2(ImGuiStyleVar_WindowPadding, (ImVec2){14.0f, 12.0f});
        igBeginChild_Str("##rp_console", (ImVec2){0, log_h}, ImGuiChildFlags_Borders | ImGuiChildFlags_AlwaysUseWindowPadding, 0);
        if (rp_report[0]) {
            igPushTextWrapPos(0.0f);
            igTextColored(rp_busy ? g_theme.accent : (rp_last_rc == 0 ? g_theme.success : g_theme.warning),
                          "%s", rp_report);
            igPopTextWrapPos();
        } else {
            igPushTextWrapPos(0.0f);
            igTextColored(g_theme.text_muted,
                          "No report yet.\n\nChoose a file on the left and click \"Analyze Structure\" to inspect streams, or \"Attempt Repair\" to rebuild timestamps and container metadata.");
            igPopTextWrapPos();
        }
        igEndChild();
        igPopStyleVar(1);
        igPopStyleColor(1);

        igSpacing();
        ui_btn_pad_begin();
        igBeginDisabled(rp_busy || rp_last_rc != 0 || !export_last_output()[0]);
        if (igButton(i_folder_open " Open Output Folder##rp", (ImVec2){0, 32}))
            os_open_folder_for_file(export_last_output());
        igEndDisabled();
        igSameLine(0, 8);
        igBeginDisabled(!rp_report[0]);
        if (igButton("Clear Report##rp", (ImVec2){0, 32})) {
            rp_report[0] = '\0';
            rp_last_rc = 0;
        }
        igEndDisabled();
        ui_btn_pad_end();
    }
    ui_card_end();
    igEndChild();
}

static void render_tab_settings(void)
{
    const char *hw_labels[] = {"Auto (prefer GPU, fallback CPU)", "CPU only (libx264)",
                               "NVIDIA NVENC", "Intel Quick Sync (QSV)", "AMD AMF"};
    const char *log_labels[] = {"DEBUG", "INFO", "WARN", "ERROR"};

    igBeginChild_Str("##settings_scroll", (ImVec2){0, 0}, ImGuiChildFlags_None, 0);
    igTextUnformatted("Application Settings", NULL);
    igSameLine(0, 14);
    igTextColored(g_theme.text_muted, "Changes are automatically saved to vpt_prefs.ini on exit.");
    igSpacing();

    float row_w = igGetContentRegionAvail().x;
    float gap = 12.0f;
    float lw = (row_w - gap) * 0.52f;
    float rw = row_w - gap - lw;
    float top_h = 365.0f;

    /* Left Card: General & Defaults */
    if (ui_card_begin("##set_gen_card", (ImVec2){lw, top_h})) {
        igTextColored(g_theme.text_muted, "GENERAL & EXPORT DEFAULTS");
        igSpacing();
        bool dark = g_prefs.dark_mode;
        if (igCheckbox("Dark mode", &dark)) {
            g_prefs.dark_mode = dark;
            ui_apply_theme(g_prefs.dark_mode, window);
        }
        igCheckbox("Quick Save (save output next to source video)", &g_prefs.quick_save);
        igBeginDisabled(g_prefs.quick_save);
        float fw = igGetContentRegionAvail().x - 116.0f;
        if (fw < 140.0f) fw = 140.0f;
        igSetNextItemWidth(fw);
        igInputTextWithHint("##set_out_dir", "Default output folder...",
                            g_prefs.last_out_dir, sizeof(g_prefs.last_out_dir), 0, NULL, NULL);
        igSameLine(0, 8);
        if (igButton(i_folder_open " Browse##set", (ImVec2){108, 0})) {
            const char *f = tinyfd_selectFolderDialog("Default Output Folder", g_prefs.last_out_dir);
            if (f) ve_copy(g_prefs.last_out_dir, sizeof(g_prefs.last_out_dir), f);
        }
        igEndDisabled();

        igSpacing();
        igTextUnformatted("Log Level", NULL);
        igSetNextItemWidth(200);
        if (igCombo_Str_arr("##set_log", &g_prefs.log_level, log_labels, 4, -1))
            logger.min_level = g_prefs.log_level;

        igSpacing();
        ui_btn_pad_begin();
        if (igButton("Open Log File", (ImVec2){0, 32})) {
            char lp[OS_PATHMAX];
            vpt_data_path(lp, sizeof(lp), "vpt_log.txt");
            if (os_exists(lp))
                os_open_folder_for_file(lp);
        }
        igSameLine(0, 8);
        if (igButton("Open Data Folder", (ImVec2){0, 32})) {
            char dummy[OS_PATHMAX];
            vpt_data_path(dummy, sizeof(dummy), "vpt_prefs.ini");
            os_open_folder_for_file(dummy);
        }
        igSameLine(0, 8);
        if (igButton("Save Now", (ImVec2){0, 32}))
            ui_prefs_save(&g_prefs);
        igSameLine(0, 8);
        if (igButton("Reset Defaults", (ImVec2){0, 32})) {
            ui_prefs_defaults(&g_prefs);
            logger.min_level = g_prefs.log_level;
            ui_apply_theme(g_prefs.dark_mode, window);
            ui_prefs_save(&g_prefs);
        }
        ui_btn_pad_end();
        igTextColored(g_theme.text_muted, "Storage mode: %s  (%s)",
                      vpt_is_portable() ? "Portable" : "Installed",
                      vpt_data_dir());
    }
    ui_card_end();

    igSameLine(0, gap);

    /* Right Card: Hardware Acceleration */
    if (ui_card_begin("##set_hw_card", (ImVec2){rw, top_h})) {
        igTextColored(g_theme.text_muted, "HARDWARE ACCELERATION");
        igSpacing();
        igTextUnformatted("Preferred Encoder", NULL);
        igSetNextItemWidth(-FLT_MIN);
        igCombo_Str_arr("##set_hw", &g_prefs.hw_accel, hw_labels, 5, -1);
        igTextColored(g_theme.accent, "Active encoder: %s  |  HW Decode: %s",
                      ve_hw_pick_video_codec(g_prefs.hw_accel, false),
                      ve_hw_decode_backend_name());
        igSpacing();
        igSeparator();
        igSpacing();
        ve_hw_probe_all();
        for (int hi = 0; hi < g_hw_caps.count; hi++) {
            if (!g_hw_caps.entries[hi].is_hw) continue;
            igBulletText("%s: ", g_hw_caps.entries[hi].label);
            igSameLine(0, 0);
            igTextColored(g_hw_caps.entries[hi].usable ? g_theme.success : g_theme.text_muted,
                          "%s", g_hw_caps.entries[hi].usable ? "Ready" : "Unavailable");
        }
    }
    ui_card_end();
    igSpacing();

    /* Bottom Card: Custom Shortcuts */
    float kb_h = igGetContentRegionAvail().y;
    if (kb_h < 280.0f) kb_h = 280.0f;
    if (ui_card_begin("##set_kb_card", (ImVec2){0, kb_h})) {
        igTextColored(g_theme.text_muted, "CUSTOM KEYBOARD SHORTCUTS & CONTROL CONSOLES");
        igSameLine(0, 12);
        igTextColored(g_theme.text_muted, "(Stream Deck, TourBox, ShuttlePRO & macro pads — saved to vpt_keybinds.ini)");
        igSpacing();

        ui_btn_pad_begin();
        if (igButton("Reset Shortcuts to Defaults", (ImVec2){0, 32})) {
            g_kb_capturing = -1;
            kb_defaults();
            kb_save();
        }
        ui_btn_pad_end();
        if (g_kb_capturing >= 0) {
            igSameLine(0, 12);
            igTextColored(g_theme.accent, "Listening for key for \"%s\" (press Esc to cancel)...",
                          g_kb[g_kb_capturing].label);
        }
        igSpacing();

        if (igBeginTable("##kb_editor_tbl", 4,
                         ImGuiTableFlags_Borders | ImGuiTableFlags_RowBg | ImGuiTableFlags_ScrollY,
                         (ImVec2){0, 0}, 0)) {
            igTableSetupColumn("Action", ImGuiTableColumnFlags_WidthStretch, 0.0f, 0);
            igTableSetupColumn("Shortcut", ImGuiTableColumnFlags_WidthFixed, 180.0f, 0);
            igTableSetupColumn("Status", ImGuiTableColumnFlags_WidthFixed, 100.0f, 0);
            igTableSetupColumn("Bind", ImGuiTableColumnFlags_WidthFixed, 160.0f, 0);
            igTableHeadersRow();
            for (int ki = 0; ki < ACT_COUNT; ki++) {
                igPushID_Int(ki);
                igTableNextRow(0, 0);
                igTableSetColumnIndex(0);
                igTextUnformatted(g_kb[ki].label, NULL);
                igTableSetColumnIndex(1);
                char ks[64];
                if (g_kb_capturing == ki) {
                    igTextColored(g_theme.accent, "Press any key...");
                } else {
                    kb_format(&g_kb[ki], ks, sizeof(ks));
                    igTextUnformatted(ks, NULL);
                }
                igTableSetColumnIndex(2);
                if (kb_has_conflict(ki))
                    igTextColored(g_theme.warning, "Conflict!");
                else if (g_kb[ki].key == ImGuiKey_None)
                    igTextColored(g_theme.text_muted, "Unbound");
                else
                    igTextColored(g_theme.success, "Active");
                igTableSetColumnIndex(3);
                if (g_kb_capturing == ki) {
                    if (igButton("Cancel", (ImVec2){74, 0})) g_kb_capturing = -1;
                } else {
                    if (igButton("Rebind", (ImVec2){74, 0})) g_kb_capturing = ki;
                }
                igSameLine(0, 6);
                if (igButton("Clear", (ImVec2){64, 0})) {
                    g_kb[ki].key = ImGuiKey_None;
                    g_kb[ki].ctrl = g_kb[ki].shift = g_kb[ki].alt = false;
                    if (g_kb_capturing == ki) g_kb_capturing = -1;
                    kb_save();
                }
                igPopID();
            }
            igEndTable();
        }
    }
    ui_card_end();
    igEndChild();
}

static void render_tab_info(void)
{
    static char enc_list[256] = {0};
    if (!enc_list[0])
        export_probe_encoders(enc_list, sizeof(enc_list));

    igBeginChild_Str("##info_scroll", (ImVec2){0, 0}, ImGuiChildFlags_None, 0);
    igText("%s  v%s", APP_TITLE, APP_VERSION);
    igSameLine(0, 14);
    igTextColored(g_theme.text_muted, "Open-source lightweight desktop video processing tool (GPL-3.0)");
    igSpacing();

    float row_w = igGetContentRegionAvail().x;
    float gap = 12.0f;
    float lw = (row_w - gap) * 0.56f;
    float rw = row_w - gap - lw;
    float top_h = 232.0f;

    if (ui_card_begin("##info_rt_card", (ImVec2){lw, top_h})) {
        igTextColored(g_theme.text_muted, "RUNTIME COMPONENTS");
        igSpacing();
        igBulletText("FFmpeg: %s", av_version_info());
        igBulletText("GLFW: %s", glfwGetVersionString());
        igBulletText("Dear ImGui: %s", igGetVersion());
        igBulletText("Detected Video Encoders: %s", enc_list);
        igBulletText("Hardware Decode Backend: %s", ve_hw_decode_backend_name());
    }
    ui_card_end();

    igSameLine(0, gap);

    if (ui_card_begin("##info_lic_card", (ImVec2){rw, top_h})) {
        igTextColored(g_theme.text_muted, "LICENSE & THIRD-PARTY NOTICES");
        igSpacing();
        igPushTextWrapPos(0.0f);
        igTextColored(g_theme.text_muted,
                      "Distributed under GNU GPL-3.0 (see LICENSE and THIRD_PARTY_NOTICES.md).\n\n"
                      "Built with FFmpeg (GPL), Dear ImGui (MIT), cimgui (MIT), GLFW (zlib), "
                      "miniaudio (Public Domain / MIT-0), stb_image, tinyfiledialogs, cJSON, "
                      "subprocess.h, and GLAD.");
        igPopTextWrapPos();
    }
    ui_card_end();
    igSpacing();

    float sc_h = igGetContentRegionAvail().y;
    if (sc_h < 80.0f) sc_h = 80.0f;
    if (ui_card_begin("##info_sc_card", (ImVec2){0, sc_h})) {
        if (igCollapsingHeader_TreeNodeFlags("KEYBOARD SHORTCUTS REFERENCE (CUSTOMIZABLE IN SETTINGS)", 0)) {
            igSpacing();
            if (igBeginTable("##shortcuts_tbl", 2,
                             ImGuiTableFlags_Borders | ImGuiTableFlags_RowBg | ImGuiTableFlags_ScrollY,
                             (ImVec2){0, 0}, 0)) {
                igTableSetupColumn("Shortcut", ImGuiTableColumnFlags_WidthFixed, 200.0f, 0);
                igTableSetupColumn("Action", ImGuiTableColumnFlags_WidthStretch, 0.0f, 0);
                igTableHeadersRow();
                for (int i = 0; i < ACT_COUNT; i++) {
                    char ks[64];
                    kb_format(&g_kb[i], ks, sizeof(ks));
                    igTableNextRow(0, 0);
                    igTableSetColumnIndex(0); igTextUnformatted(ks, NULL);
                    igTableSetColumnIndex(1); igTextUnformatted(g_kb[i].label, NULL);
                }
                igEndTable();
            }
        }
    }
    ui_card_end();
    igEndChild();
}

#endif /* VPT_UI_TABS_H */
