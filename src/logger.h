#ifndef VPT_LOGGER_H
#define VPT_LOGGER_H

#include <stdarg.h>
#include <stdio.h>
#include <time.h>

typedef struct {
    FILE *fp;
    int min_level; /* 0=DEBUG, 1=INFO, 2=WARN, 3=ERROR */
} Logger;

static inline int logger_init(Logger *lg, const char *path)
{
    if (!lg) return 0;
    lg->fp = path ? fopen(path, "a") : NULL;
    lg->min_level = 1;
    return lg->fp != NULL;
}

static inline void logger_close(Logger *lg)
{
    if (!lg) return;
    if (lg->fp) {
        fclose(lg->fp);
        lg->fp = NULL;
    }
}

static inline void logger_logv(Logger *lg, int level, const char *tag,
                               const char *fmt, va_list ap)
{
    if (!lg || level < lg->min_level) return;
    FILE *out = lg->fp ? lg->fp : stderr;
    time_t now = time(NULL);
    struct tm *tm = localtime(&now);
    char ts[32] = "0000-00-00 00:00:00";
    if (tm) strftime(ts, sizeof(ts), "%Y-%m-%d %H:%M:%S", tm);
    fprintf(out, "[%s] [%s] ", ts, tag);
    vfprintf(out, fmt, ap);
    fputc('\n', out);
    fflush(out);
}

static inline void log_debug(Logger *lg, const char *fmt, ...)
{
    va_list ap;
    va_start(ap, fmt);
    logger_logv(lg, 0, "DEBUG", fmt, ap);
    va_end(ap);
}

static inline void log_info(Logger *lg, const char *fmt, ...)
{
    va_list ap;
    va_start(ap, fmt);
    logger_logv(lg, 1, "INFO", fmt, ap);
    va_end(ap);
}

static inline void log_warn(Logger *lg, const char *fmt, ...)
{
    va_list ap;
    va_start(ap, fmt);
    logger_logv(lg, 2, "WARN", fmt, ap);
    va_end(ap);
}

static inline void log_error(Logger *lg, const char *fmt, ...)
{
    va_list ap;
    va_start(ap, fmt);
    logger_logv(lg, 3, "ERROR", fmt, ap);
    va_end(ap);
}

#endif /* VPT_LOGGER_H */
