#ifndef VPT_UI_UNDO_H
#define VPT_UI_UNDO_H

/* Modular Undo / Redo snapshot stack for editor state (up to 32 entries). */
#define UNDO_MAX 32

typedef struct {
    VideoConfig cfg;
    int crop_enabled;
    float crop_l, crop_t, crop_r, crop_b;
    int scale_enabled, scale_w, scale_h, scale_keep_aspect;
    bool should_trim;
    float trim_start, trim_end;
} EditSnapshot;

static EditSnapshot g_undo_buf[UNDO_MAX];
static int g_undo_pos = -1;
static int g_undo_count = 0;

static EditSnapshot capture_snapshot(void)
{
    EditSnapshot s;
    s.cfg = video_config;
    s.crop_enabled = crop_enabled;
    s.crop_l = crop_l; s.crop_t = crop_t; s.crop_r = crop_r; s.crop_b = crop_b;
    s.scale_enabled = scale_enabled;
    s.scale_w = scale_w; s.scale_h = scale_h; s.scale_keep_aspect = scale_keep_aspect;
    s.should_trim = should_trim;
    s.trim_start = g_trim_start;
    s.trim_end = g_trim_end;
    return s;
}

static void apply_snapshot(const EditSnapshot *s)
{
    video_config = s->cfg;
    crop_enabled = s->crop_enabled;
    crop_l = s->crop_l; crop_t = s->crop_t; crop_r = s->crop_r; crop_b = s->crop_b;
    scale_enabled = s->scale_enabled;
    scale_w = s->scale_w; scale_h = s->scale_h; scale_keep_aspect = s->scale_keep_aspect;
    should_trim = s->should_trim;
    g_trim_start = s->trim_start;
    g_trim_end = s->trim_end;
    preview_dirty = 1;
}

static void undo_push_state(void)
{
    EditSnapshot cur = capture_snapshot();
    if (g_undo_pos >= 0 && memcmp(&g_undo_buf[g_undo_pos], &cur, sizeof(cur)) == 0)
        return;
    if (g_undo_pos + 1 < UNDO_MAX) {
        g_undo_pos++;
        g_undo_buf[g_undo_pos] = cur;
        g_undo_count = g_undo_pos + 1;
    } else {
        memmove(g_undo_buf, g_undo_buf + 1, sizeof(EditSnapshot) * (UNDO_MAX - 1));
        g_undo_buf[UNDO_MAX - 1] = cur;
        g_undo_pos = UNDO_MAX - 1;
        g_undo_count = UNDO_MAX;
    }
}

static bool undo_can(void) { return g_undo_pos > 0; }
static bool redo_can(void) { return g_undo_pos >= 0 && g_undo_pos + 1 < g_undo_count; }

static void undo_step(void)
{
    if (undo_can()) {
        g_undo_pos--;
        apply_snapshot(&g_undo_buf[g_undo_pos]);
    }
}

static void redo_step(void)
{
    if (redo_can()) {
        g_undo_pos++;
        apply_snapshot(&g_undo_buf[g_undo_pos]);
    }
}

#endif /* VPT_UI_UNDO_H */
