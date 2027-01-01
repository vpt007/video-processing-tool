#ifndef VPT_UI_PREFS_H
#define VPT_UI_PREFS_H

#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

typedef struct {
    bool dark_mode;
    bool quick_save;
    int  win_w;
    int  win_h;
    int  hw_accel;   /* 0=Auto, 1=CPU, 2=NVENC, 3=QSV, 4=AMF */
    int  log_level;  /* 0=DEBUG, 1=INFO, 2=WARN, 3=ERROR */
    char last_out_dir[OS_PATHMAX];
} UIPrefs;

#define VPT_PREFS_FILE "vpt_prefs.ini"

static inline void ui_prefs_defaults(UIPrefs *p)
{
    memset(p, 0, sizeof(*p));
    p->dark_mode = true;
    p->quick_save = true;
    p->win_w = 1280;
    p->win_h = 760;
    p->hw_accel = 0;
    p->log_level = 1;
}

static inline void ui_prefs_load(UIPrefs *p)
{
    ui_prefs_defaults(p);
    char path[OS_PATHMAX];
    FILE *f = fopen(vpt_data_path(path, sizeof(path), VPT_PREFS_FILE), "r");
    if (!f) return;
    char line[OS_PATHMAX + 64];
    while (fgets(line, sizeof(line), f)) {
        size_t len = strlen(line);
        while (len > 0 && (line[len - 1] == '\n' || line[len - 1] == '\r'))
            line[--len] = '\0';
        if (strncmp(line, "dark_mode=", 10) == 0) {
            p->dark_mode = atoi(line + 10) != 0;
        } else if (strncmp(line, "quick_save=", 11) == 0) {
            p->quick_save = atoi(line + 11) != 0;
        } else if (strncmp(line, "win_w=", 6) == 0) {
            int v = atoi(line + 6);
            if (v >= 800 && v <= 7680) p->win_w = v;
        } else if (strncmp(line, "win_h=", 6) == 0) {
            int v = atoi(line + 6);
            if (v >= 560 && v <= 4320) p->win_h = v;
        } else if (strncmp(line, "hw_accel=", 9) == 0) {
            int v = atoi(line + 9);
            if (v >= 0 && v <= 4) p->hw_accel = v;
        } else if (strncmp(line, "log_level=", 10) == 0) {
            int v = atoi(line + 10);
            if (v >= 0 && v <= 3) p->log_level = v;
        } else if (strncmp(line, "last_out_dir=", 13) == 0) {
            size_t n = strlen(line + 13);
            if (n >= sizeof(p->last_out_dir)) n = sizeof(p->last_out_dir) - 1;
            memcpy(p->last_out_dir, line + 13, n);
            p->last_out_dir[n] = '\0';
        }
    }
    fclose(f);
}

static inline void ui_prefs_save(const UIPrefs *p)
{
    char path[OS_PATHMAX];
    FILE *f = fopen(vpt_data_path(path, sizeof(path), VPT_PREFS_FILE), "w");
    if (!f) return;
    fprintf(f, "dark_mode=%d\n", p->dark_mode ? 1 : 0);
    fprintf(f, "quick_save=%d\n", p->quick_save ? 1 : 0);
    fprintf(f, "win_w=%d\n", p->win_w);
    fprintf(f, "win_h=%d\n", p->win_h);
    fprintf(f, "hw_accel=%d\n", p->hw_accel);
    fprintf(f, "log_level=%d\n", p->log_level);
    fprintf(f, "last_out_dir=%s\n", p->last_out_dir);
    fclose(f);
}

#endif /* VPT_UI_PREFS_H */
