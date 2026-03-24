/*
 * strings.c — String Utilities Implementation
 */

#include "util/strings.h"
#include <string.h>
#include <stdlib.h>
#include <stdio.h>
#include <stdarg.h>
#include <ctype.h>

ol_str ol_str_from(const char *s) {
    if (!s) return OL_STR_NULL;
    return (ol_str){s, strlen(s)};
}

int ol_str_eq(ol_str a, ol_str b) {
    if (a.len != b.len) return 0;
    return memcmp(a.data, b.data, a.len) == 0;
}

int ol_str_eqi(ol_str a, ol_str b) {
    if (a.len != b.len) return 0;
    for (size_t i = 0; i < a.len; i++) {
        if (tolower((unsigned char)a.data[i]) !=
            tolower((unsigned char)b.data[i]))
            return 0;
    }
    return 1;
}

ol_str ol_str_trim(ol_str s) {
    while (s.len > 0 && isspace((unsigned char)*s.data)) {
        s.data++;
        s.len--;
    }
    while (s.len > 0 && isspace((unsigned char)s.data[s.len-1])) {
        s.len--;
    }
    return s;
}

ol_str ol_str_substr(ol_str s, size_t start, size_t len) {
    if (start >= s.len) return OL_STR_NULL;
    if (start + len > s.len) len = s.len - start;
    return (ol_str){s.data + start, len};
}

void ol_strlcpy(char *dst, const char *src, size_t size) {
    if (size == 0) return;
    size_t i;
    for (i = 0; i < size - 1 && src[i]; i++) {
        dst[i] = src[i];
    }
    dst[i] = '\0';
}

char *ol_sprintf(const char *fmt, ...) {
    va_list ap;
    va_start(ap, fmt);
    int n = vsnprintf(NULL, 0, fmt, ap);
    va_end(ap);

    if (n < 0) return NULL;

    char *buf = (char *)malloc(n + 1);
    if (!buf) return NULL;

    va_start(ap, fmt);
    vsnprintf(buf, n + 1, fmt, ap);
    va_end(ap);

    return buf;
}

void ol_format_size(size_t bytes, char *buf, size_t buflen) {
    const char *units[] = {"B", "KB", "MB", "GB", "TB"};
    int unit = 0;
    double size = (double)bytes;

    while (size >= 1024.0 && unit < 4) {
        size /= 1024.0;
        unit++;
    }

    if (unit == 0) {
        snprintf(buf, buflen, "%zu B", bytes);
    } else {
        snprintf(buf, buflen, "%.2f %s", size, units[unit]);
    }
}

void ol_format_time_ago(long seconds_ago, char *buf, size_t buflen) {
    if (seconds_ago < 60) {
        snprintf(buf, buflen, "just now");
    } else if (seconds_ago < 3600) {
        long m = seconds_ago / 60;
        snprintf(buf, buflen, "%ld minute%s ago", m, m > 1 ? "s" : "");
    } else if (seconds_ago < 86400) {
        long h = seconds_ago / 3600;
        snprintf(buf, buflen, "%ld hour%s ago", h, h > 1 ? "s" : "");
    } else {
        long d = seconds_ago / 86400;
        snprintf(buf, buflen, "%ld day%s ago", d, d > 1 ? "s" : "");
    }
}
