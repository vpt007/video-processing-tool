#ifndef VPT_UTIL_C
#define VPT_UTIL_C

#include <stdlib.h>
#include <string.h>

static inline char *str_duplicate(const char *s)
{
    if (!s) return NULL;
    size_t len = strlen(s);
    char *copy = (char *)malloc(len + 1);
    if (!copy) return NULL;
    memcpy(copy, s, len + 1);
    return copy;
}

#endif /* VPT_UTIL_C */
