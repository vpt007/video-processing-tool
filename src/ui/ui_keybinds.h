#ifndef VPT_UI_KEYBINDS_H
#define VPT_UI_KEYBINDS_H

#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define VPT_KEYBINDS_FILE "vpt_keybinds.ini"

typedef enum {
    ACT_PLAY_PAUSE = 0,
    ACT_MUTE,
    ACT_STEP_BACK,
    ACT_STEP_FWD,
    ACT_STEP_BACK_SEC,
    ACT_STEP_FWD_SEC,
    ACT_SHUTTLE_BACK,
    ACT_SHUTTLE_STOP,
    ACT_SHUTTLE_FWD,
    ACT_TRIM_IN,
    ACT_TRIM_OUT,
    ACT_TOGGLE_TRIM,
    ACT_TOGGLE_CROP,
    ACT_ROTATE_CW,
    ACT_OPEN,
    ACT_EXPORT,
    ACT_UNDO,
    ACT_REDO,
    ACT_COUNT
} VPTAction;

typedef struct {
    const char *id;
    const char *label;
    ImGuiKey    key;
    bool        ctrl;
    bool        shift;
    bool        alt;
    bool        allow_repeat;
} Keybind;

static Keybind g_kb[ACT_COUNT];
static int g_kb_capturing = -1; /* -1 = idle, >=0 = action waiting for key press */

static inline void kb_defaults(void)
{
    g_kb[ACT_PLAY_PAUSE]    = (Keybind){"play_pause",    "Play / Pause",            ImGuiKey_Space,      false, false, false, false};
    g_kb[ACT_MUTE]          = (Keybind){"mute",          "Mute / Unmute Audio",     ImGuiKey_M,          false, false, false, false};
    g_kb[ACT_STEP_BACK]     = (Keybind){"step_back",     "Step Back 1 Frame",       ImGuiKey_LeftArrow,  false, false, false, true};
    g_kb[ACT_STEP_FWD]      = (Keybind){"step_fwd",      "Step Forward 1 Frame",    ImGuiKey_RightArrow, false, false, false, true};
    g_kb[ACT_STEP_BACK_SEC] = (Keybind){"step_back_sec", "Jump Back 1 Second",      ImGuiKey_LeftArrow,  false, true,  false, true};
    g_kb[ACT_STEP_FWD_SEC]  = (Keybind){"step_fwd_sec",  "Jump Forward 1 Second",   ImGuiKey_RightArrow, false, true,  false, true};
    g_kb[ACT_SHUTTLE_BACK]  = (Keybind){"shuttle_back",  "Shuttle Slower (J)",      ImGuiKey_J,          false, false, false, false};
    g_kb[ACT_SHUTTLE_STOP]  = (Keybind){"shuttle_stop",  "Shuttle Pause (K)",       ImGuiKey_K,          false, false, false, false};
    g_kb[ACT_SHUTTLE_FWD]   = (Keybind){"shuttle_fwd",   "Shuttle Faster (L)",      ImGuiKey_L,          false, false, false, false};
    g_kb[ACT_TRIM_IN]       = (Keybind){"trim_in",       "Set Trim Start (In)",     ImGuiKey_I,          false, false, false, false};
    g_kb[ACT_TRIM_OUT]      = (Keybind){"trim_out",      "Set Trim End (Out)",      ImGuiKey_O,          false, false, false, false};
    g_kb[ACT_TOGGLE_TRIM]   = (Keybind){"toggle_trim",   "Toggle Trim Mode",        ImGuiKey_T,          false, false, false, false};
    g_kb[ACT_TOGGLE_CROP]   = (Keybind){"toggle_crop",   "Toggle Crop Overlay",     ImGuiKey_C,          false, false, false, false};
    g_kb[ACT_ROTATE_CW]     = (Keybind){"rotate_cw",     "Rotate +90° Clockwise",   ImGuiKey_R,          false, false, false, false};
    g_kb[ACT_OPEN]          = (Keybind){"open_video",    "Open Video File",         ImGuiKey_O,          true,  false, false, false};
    g_kb[ACT_EXPORT]        = (Keybind){"export",        "Export / Render Video",   ImGuiKey_Enter,      true,  false, false, false};
    g_kb[ACT_UNDO]          = (Keybind){"undo",          "Undo Edit",               ImGuiKey_Z,          true,  false, false, false};
    g_kb[ACT_REDO]          = (Keybind){"redo",          "Redo Edit",               ImGuiKey_Y,          true,  false, false, false};
}

static inline void kb_save(void)
{
    char path[OS_PATHMAX];
    FILE *f = fopen(vpt_data_path(path, sizeof(path), VPT_KEYBINDS_FILE), "w");
    if (!f) return;
    for (int i = 0; i < ACT_COUNT; i++) {
        fprintf(f, "%s=%d,%d,%d,%d\n", g_kb[i].id,
                (int)g_kb[i].key,
                g_kb[i].ctrl ? 1 : 0,
                g_kb[i].shift ? 1 : 0,
                g_kb[i].alt ? 1 : 0);
    }
    fclose(f);
}

static inline void kb_load(void)
{
    kb_defaults();
    char path[OS_PATHMAX];
    FILE *f = fopen(vpt_data_path(path, sizeof(path), VPT_KEYBINDS_FILE), "r");
    if (!f) return;
    char line[256];
    while (fgets(line, sizeof(line), f)) {
        char *eq = strchr(line, '=');
        if (!eq) continue;
        *eq = '\0';
        int k = 0, c = 0, s = 0, a = 0;
        if (sscanf(eq + 1, "%d,%d,%d,%d", &k, &c, &s, &a) == 4 && k > 0) {
            for (int i = 0; i < ACT_COUNT; i++) {
                if (strcmp(g_kb[i].id, line) == 0) {
                    g_kb[i].key   = (ImGuiKey)k;
                    g_kb[i].ctrl  = c != 0;
                    g_kb[i].shift = s != 0;
                    g_kb[i].alt   = a != 0;
                    break;
                }
            }
        }
    }
    fclose(f);
}

static inline void kb_format(const Keybind *b, char *out, size_t cap)
{
    if (!out || cap == 0) return;
    out[0] = '\0';
    if (!b || b->key == ImGuiKey_None) {
        snprintf(out, cap, "Unbound");
        return;
    }
    const char *kname = igGetKeyName(b->key);
    if (!kname || !kname[0]) kname = "?";
    size_t n = 0;
    if (b->ctrl)  n += (size_t)snprintf(out + n, cap - n, "Ctrl + ");
    if (b->shift) n += (size_t)snprintf(out + n, cap - n, "Shift + ");
    if (b->alt)   n += (size_t)snprintf(out + n, cap - n, "Alt + ");
    snprintf(out + n, cap - n, "%s", kname);
}

static inline bool kb_is_modifier_key(ImGuiKey k)
{
    return k == ImGuiKey_LeftCtrl  || k == ImGuiKey_RightCtrl  ||
           k == ImGuiKey_LeftShift || k == ImGuiKey_RightShift ||
           k == ImGuiKey_LeftAlt   || k == ImGuiKey_RightAlt   ||
           k == ImGuiKey_LeftSuper || k == ImGuiKey_RightSuper ||
           k == ImGuiKey_ReservedForModCtrl  || k == ImGuiKey_ReservedForModShift ||
           k == ImGuiKey_ReservedForModAlt   || k == ImGuiKey_ReservedForModSuper;
}

static inline bool kb_pressed(VPTAction act)
{
    if (act < 0 || act >= ACT_COUNT) return false;
    const Keybind *b = &g_kb[act];
    if (b->key == ImGuiKey_None) return false;
    ImGuiIO *io = igGetIO_Nil();
    if (io->NavVisible && !b->ctrl && !b->alt &&
        (b->key == ImGuiKey_Space || b->key == ImGuiKey_LeftArrow ||
         b->key == ImGuiKey_RightArrow || b->key == ImGuiKey_Enter)) return false;
    if (io->KeyCtrl  != b->ctrl)  return false;
    if (io->KeyShift != b->shift) return false;
    if (io->KeyAlt   != b->alt)   return false;
    return igIsKeyPressed_Bool(b->key, b->allow_repeat);
}

static inline bool kb_has_conflict(int idx)
{
    if (idx < 0 || idx >= ACT_COUNT || g_kb[idx].key == ImGuiKey_None) return false;
    for (int i = 0; i < ACT_COUNT; i++) {
        if (i == idx) continue;
        if (g_kb[i].key   == g_kb[idx].key   &&
            g_kb[i].ctrl  == g_kb[idx].ctrl  &&
            g_kb[i].shift == g_kb[idx].shift &&
            g_kb[i].alt   == g_kb[idx].alt)
            return true;
    }
    return false;
}

/* Poll live key capture while the user is rebinding an action in Settings. */
static inline void kb_poll_capture(void)
{
    if (g_kb_capturing < 0 || g_kb_capturing >= ACT_COUNT) return;
    if (igIsKeyPressed_Bool(ImGuiKey_Escape, false)) {
        g_kb_capturing = -1;
        return;
    }
    ImGuiIO *io = igGetIO_Nil();
    for (int k = ImGuiKey_NamedKey_BEGIN; k < ImGuiKey_NamedKey_END; k++) {
        ImGuiKey key = (ImGuiKey)k;
        if (kb_is_modifier_key(key) || key == ImGuiKey_MouseLeft ||
            key == ImGuiKey_MouseRight || key == ImGuiKey_MouseMiddle ||
            key == ImGuiKey_MouseX1 || key == ImGuiKey_MouseX2 ||
            key == ImGuiKey_MouseWheelX || key == ImGuiKey_MouseWheelY)
            continue;
        if (igIsKeyPressed_Bool(key, false)) {
            g_kb[g_kb_capturing].key   = key;
            g_kb[g_kb_capturing].ctrl  = io->KeyCtrl;
            g_kb[g_kb_capturing].shift = io->KeyShift;
            g_kb[g_kb_capturing].alt   = io->KeyAlt;
            kb_save();
            g_kb_capturing = -1;
            break;
        }
    }
}

#endif /* VPT_UI_KEYBINDS_H */
