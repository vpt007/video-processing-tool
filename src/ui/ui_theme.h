#ifndef VPT_UI_THEME_H
#define VPT_UI_THEME_H

#include <stdbool.h>

#ifndef IM_COL32
#define IM_COL32(R, G, B, A) \
    (((ImU32)(A) << 24) | ((ImU32)(B) << 16) | ((ImU32)(G) << 8) | ((ImU32)(R)))
#endif

typedef struct {
    ImVec4 accent;
    ImVec4 accent_hover;
    ImVec4 accent_active;
    ImVec4 success;
    ImVec4 warning;
    ImVec4 danger;
    ImVec4 danger_hover;
    ImVec4 text_muted;
    ImVec4 clear_color;
    ImU32  tl_header_bg;
    ImU32  tl_track_bg;
    ImU32  border_col;
} UITheme;

static UITheme g_theme = {0};

static inline ImVec4 ui_rgba(int r, int g, int b, float a)
{
    return (ImVec4){r / 255.0f, g / 255.0f, b / 255.0f, a};
}

static inline void ui_apply_theme(bool dark, GLFWwindow *win)
{
    ImGuiStyle *st = igGetStyle();
    ImVec4 *c = st->Colors;

    if (dark) {
        igStyleColorsDark(st);
        g_theme.accent        = ui_rgba(66, 138, 245, 1.0f);
        g_theme.accent_hover  = ui_rgba(92, 158, 252, 1.0f);
        g_theme.accent_active = ui_rgba(46, 114, 218, 1.0f);
        g_theme.success       = ui_rgba(46, 184, 114, 1.0f);
        g_theme.warning       = ui_rgba(242, 182, 50, 1.0f);
        g_theme.danger        = ui_rgba(214, 72, 72, 1.0f);
        g_theme.danger_hover  = ui_rgba(232, 92, 92, 1.0f);
        g_theme.text_muted    = ui_rgba(160, 168, 182, 1.0f);
        g_theme.clear_color   = ui_rgba(22, 24, 29, 1.0f);
        g_theme.tl_header_bg  = IM_COL32(28, 31, 38, 255);
        g_theme.tl_track_bg   = IM_COL32(42, 46, 56, 255);
        g_theme.border_col    = IM_COL32(72, 78, 92, 255);

        c[ImGuiCol_WindowBg]         = ui_rgba(24, 26, 32, 1.0f);
        c[ImGuiCol_ChildBg]          = ui_rgba(30, 33, 40, 1.0f);
        c[ImGuiCol_PopupBg]          = ui_rgba(32, 35, 43, 0.98f);
        c[ImGuiCol_Border]           = ui_rgba(62, 68, 80, 0.85f);
        c[ImGuiCol_FrameBg]          = ui_rgba(42, 46, 56, 1.0f);
        c[ImGuiCol_FrameBgHovered]   = ui_rgba(56, 62, 74, 1.0f);
        c[ImGuiCol_FrameBgActive]    = ui_rgba(68, 76, 92, 1.0f);
        c[ImGuiCol_Button]           = ui_rgba(48, 53, 64, 1.0f);
        c[ImGuiCol_ButtonHovered]    = ui_rgba(66, 73, 88, 1.0f);
        c[ImGuiCol_ButtonActive]     = g_theme.accent_active;
        c[ImGuiCol_Tab]              = ui_rgba(34, 37, 45, 1.0f);
        c[ImGuiCol_TabHovered]       = ui_rgba(58, 66, 82, 1.0f);
        c[ImGuiCol_TabSelected]      = g_theme.accent;
        c[ImGuiCol_SliderGrab]       = g_theme.accent;
        c[ImGuiCol_SliderGrabActive] = g_theme.accent_hover;
        c[ImGuiCol_PlotHistogram]    = g_theme.accent;
        c[ImGuiCol_Text]             = ui_rgba(235, 239, 246, 1.0f);
    } else {
        igStyleColorsLight(st);
        g_theme.accent        = ui_rgba(37, 109, 219, 1.0f);
        g_theme.accent_hover  = ui_rgba(59, 130, 246, 1.0f);
        g_theme.accent_active = ui_rgba(29, 86, 179, 1.0f);
        g_theme.success       = ui_rgba(22, 152, 92, 1.0f);
        g_theme.warning       = ui_rgba(198, 128, 12, 1.0f);
        g_theme.danger        = ui_rgba(204, 58, 58, 1.0f);
        g_theme.danger_hover  = ui_rgba(222, 74, 74, 1.0f);
        g_theme.text_muted    = ui_rgba(95, 104, 118, 1.0f);
        g_theme.clear_color   = ui_rgba(236, 239, 244, 1.0f);
        g_theme.tl_header_bg  = IM_COL32(224, 229, 238, 255);
        g_theme.tl_track_bg   = IM_COL32(210, 216, 228, 255);
        g_theme.border_col    = IM_COL32(180, 188, 202, 255);

        c[ImGuiCol_WindowBg]         = ui_rgba(242, 244, 248, 1.0f);
        c[ImGuiCol_ChildBg]          = ui_rgba(255, 255, 255, 1.0f);
        c[ImGuiCol_PopupBg]          = ui_rgba(255, 255, 255, 0.99f);
        c[ImGuiCol_Border]           = ui_rgba(198, 205, 218, 1.0f);
        c[ImGuiCol_FrameBg]          = ui_rgba(229, 233, 240, 1.0f);
        c[ImGuiCol_FrameBgHovered]   = ui_rgba(216, 222, 233, 1.0f);
        c[ImGuiCol_FrameBgActive]    = ui_rgba(202, 210, 224, 1.0f);
        c[ImGuiCol_Button]           = ui_rgba(224, 229, 238, 1.0f);
        c[ImGuiCol_ButtonHovered]    = ui_rgba(208, 216, 228, 1.0f);
        c[ImGuiCol_ButtonActive]     = g_theme.accent_active;
        c[ImGuiCol_Tab]              = ui_rgba(226, 231, 239, 1.0f);
        c[ImGuiCol_TabHovered]       = ui_rgba(204, 214, 230, 1.0f);
        c[ImGuiCol_TabSelected]      = g_theme.accent;
        c[ImGuiCol_SliderGrab]       = g_theme.accent;
        c[ImGuiCol_SliderGrabActive] = g_theme.accent_hover;
        c[ImGuiCol_PlotHistogram]    = g_theme.accent;
        c[ImGuiCol_Text]             = ui_rgba(26, 32, 44, 1.0f);
    }

    st->WindowRounding    = 0.0f;
    st->ChildRounding     = 8.0f;
    st->FrameRounding     = 7.0f;
    st->PopupRounding     = 8.0f;
    st->GrabRounding      = 7.0f;
    st->TabRounding       = 6.0f;
    st->WindowPadding     = (ImVec2){12.0f, 10.0f};
    st->FramePadding      = (ImVec2){10.0f, 6.0f};
    st->ItemSpacing       = (ImVec2){8.0f, 8.0f};

#if defined(_WIN32)
#ifndef DWMWA_USE_IMMERSIVE_DARK_MODE
#define DWMWA_USE_IMMERSIVE_DARK_MODE 20
#endif
    if (win) {
        BOOL d = dark ? TRUE : FALSE;
        HWND hwnd = glfwGetWin32Window(win);
        if (FAILED(DwmSetWindowAttribute(hwnd, DWMWA_USE_IMMERSIVE_DARK_MODE, &d, sizeof(d)))) {
            DwmSetWindowAttribute(hwnd, 19, &d, sizeof(d));
        }
    }
#else
    (void)win;
#endif
}

#endif /* VPT_UI_THEME_H */
