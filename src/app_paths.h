#ifndef VPT_APP_PATHS_H
#define VPT_APP_PATHS_H

#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#if defined(_WIN32)
#include <windows.h>
#include <direct.h>
#else
#include <unistd.h>
#include <sys/stat.h>
#endif

static char g_vpt_exe_dir[OS_PATHMAX] = {0};
static char g_vpt_data_dir[OS_PATHMAX] = {0};
static int  g_vpt_paths_inited = 0;
static bool g_vpt_is_portable = true;

static inline bool vpt_path_exists(const char *p)
{
    if (!p || !p[0]) return false;
#if defined(_WIN32)
    DWORD a = GetFileAttributesA(p);
    return a != INVALID_FILE_ATTRIBUTES;
#else
    return access(p, F_OK) == 0;
#endif
}

static inline bool vpt_dir_writable(const char *dir)
{
    char probe[OS_PATHMAX];
    snprintf(probe, sizeof(probe), "%s" OS_SEP ".vpt_wtest.tmp", dir);
    FILE *f = fopen(probe, "wb");
    if (!f) return false;
    fclose(f);
    remove(probe);
    return true;
}

static inline void vpt_paths_init(void)
{
    if (g_vpt_paths_inited) return;
    g_vpt_paths_inited = 1;

#if defined(_WIN32)
    DWORD n = GetModuleFileNameA(NULL, g_vpt_exe_dir, (DWORD)sizeof(g_vpt_exe_dir));
    if (n > 0 && n < sizeof(g_vpt_exe_dir)) {
        char *sl = strrchr(g_vpt_exe_dir, '\\');
        if (!sl) sl = strrchr(g_vpt_exe_dir, '/');
        if (sl) *sl = '\0';
    } else {
        snprintf(g_vpt_exe_dir, sizeof(g_vpt_exe_dir), ".");
    }

    char flag_path[OS_PATHMAX];
    snprintf(flag_path, sizeof(flag_path), "%s\\portable.flag", g_vpt_exe_dir);
    bool has_flag = vpt_path_exists(flag_path);

    /* Detect standard Windows Program Files install locations */
    bool in_prog_files = false;
    const char *pf = getenv("ProgramFiles");
    const char *pf86 = getenv("ProgramFiles(x86)");
    if (pf && _strnicmp(g_vpt_exe_dir, pf, strlen(pf)) == 0) in_prog_files = true;
    if (pf86 && _strnicmp(g_vpt_exe_dir, pf86, strlen(pf86)) == 0) in_prog_files = true;

    if (has_flag || (!in_prog_files && vpt_dir_writable(g_vpt_exe_dir))) {
        g_vpt_is_portable = true;
        snprintf(g_vpt_data_dir, sizeof(g_vpt_data_dir), "%s", g_vpt_exe_dir);
    } else {
        g_vpt_is_portable = false;
        const char *ad = getenv("APPDATA");
        if (ad && ad[0]) {
            snprintf(g_vpt_data_dir, sizeof(g_vpt_data_dir), "%s\\VideoProcessingTool", ad);
            CreateDirectoryA(g_vpt_data_dir, NULL);
        } else {
            snprintf(g_vpt_data_dir, sizeof(g_vpt_data_dir), "%s", g_vpt_exe_dir);
        }
    }
#else
    ssize_t rl = readlink("/proc/self/exe", g_vpt_exe_dir, sizeof(g_vpt_exe_dir) - 1);
    if (rl > 0) {
        g_vpt_exe_dir[rl] = '\0';
        char *sl = strrchr(g_vpt_exe_dir, '/');
        if (sl) *sl = '\0';
    } else {
        snprintf(g_vpt_exe_dir, sizeof(g_vpt_exe_dir), ".");
    }
    char flag_path[OS_PATHMAX];
    snprintf(flag_path, sizeof(flag_path), "%s/portable.flag", g_vpt_exe_dir);
    if (vpt_path_exists(flag_path) || vpt_dir_writable(g_vpt_exe_dir)) {
        g_vpt_is_portable = true;
        snprintf(g_vpt_data_dir, sizeof(g_vpt_data_dir), "%s", g_vpt_exe_dir);
    } else {
        g_vpt_is_portable = false;
        const char *xdg = getenv("XDG_CONFIG_HOME");
        const char *home = getenv("HOME");
        if (xdg && xdg[0]) {
            snprintf(g_vpt_data_dir, sizeof(g_vpt_data_dir), "%s/video-processing-tool", xdg);
        } else if (home && home[0]) {
            snprintf(g_vpt_data_dir, sizeof(g_vpt_data_dir), "%s/.config/video-processing-tool", home);
        } else {
            snprintf(g_vpt_data_dir, sizeof(g_vpt_data_dir), "%s", g_vpt_exe_dir);
        }
        mkdir(g_vpt_data_dir, 0755);
    }
#endif
}

static inline const char *vpt_exe_dir(void)
{
    vpt_paths_init();
    return g_vpt_exe_dir;
}

static inline const char *vpt_data_dir(void)
{
    vpt_paths_init();
    return g_vpt_data_dir;
}

static inline bool vpt_is_portable(void)
{
    vpt_paths_init();
    return g_vpt_is_portable;
}

static inline const char *vpt_data_path(char *out, size_t cap, const char *filename)
{
    vpt_paths_init();
    if (!out || cap == 0) return "";
    snprintf(out, cap, "%s" OS_SEP "%s", g_vpt_data_dir, filename ? filename : "");
    return out;
}

#endif /* VPT_APP_PATHS_H */
