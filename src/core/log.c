/*
 * log.c — Structured Logger Implementation
 */

#include "core/log.h"
#include <stdarg.h>
#include <string.h>
#include <time.h>

#ifdef OLALA_PLATFORM_WINDOWS
#include <io.h>
#define isatty _isatty
#define fileno _fileno
#else
#include <unistd.h>
#endif

static const char *level_names[] = {
    "DEBUG", "INFO", "WARN", "ERROR", "FATAL"
};

static const char *level_colors[] = {
    "\033[36m",   /* DEBUG: cyan   */
    "\033[32m",   /* INFO:  green  */
    "\033[33m",   /* WARN:  yellow */
    "\033[31m",   /* ERROR: red    */
    "\033[35m",   /* FATAL: magenta */
};

static const char *color_reset = "\033[0m";

void ol_log_init(ol_logger *logger, ol_log_level level, const char *filepath) {
    logger->level = level;
    logger->fp = NULL;
    logger->use_color = isatty(fileno(stderr));

    if (filepath && filepath[0]) {
        logger->fp = fopen(filepath, "a");
    }
}

void ol_log_free(ol_logger *logger) {
    if (logger->fp) {
        fclose(logger->fp);
        logger->fp = NULL;
    }
}

void ol_log(ol_logger *logger, ol_log_level level, const char *file,
            int line, const char *fmt, ...) {

    if (!logger || level < logger->level) return;

    /* Timestamp */
    time_t now = time(NULL);
    struct tm tm;
#ifdef OLALA_PLATFORM_WINDOWS
    localtime_s(&tm, &now);
#else
    localtime_r(&now, &tm);
#endif
    char timestamp[32];
    strftime(timestamp, sizeof(timestamp), "%Y-%m-%d %H:%M:%S", &tm);

    /* Extract filename from path */
    const char *basename = strrchr(file, '/');
    if (!basename) basename = strrchr(file, '\\');
    basename = basename ? basename + 1 : file;

    /* Format message */
    va_list ap;

    /* Write to stderr */
    if (logger->use_color) {
        fprintf(stderr, "%s[%s]%s %s %s:%d: ",
                level_colors[level], level_names[level], color_reset,
                timestamp, basename, line);
    } else {
        fprintf(stderr, "[%s] %s %s:%d: ",
                level_names[level], timestamp, basename, line);
    }
    va_start(ap, fmt);
    vfprintf(stderr, fmt, ap);
    va_end(ap);
    fprintf(stderr, "\n");

    /* Write to log file */
    if (logger->fp) {
        fprintf(logger->fp, "[%s] %s %s:%d: ",
                level_names[level], timestamp, basename, line);
        va_start(ap, fmt);
        vfprintf(logger->fp, fmt, ap);
        va_end(ap);
        fprintf(logger->fp, "\n");
        fflush(logger->fp);
    }

    /* Fatal = abort */
    if (level == OL_LOG_FATAL) {
        fflush(stderr);
        if (logger->fp) fflush(logger->fp);
        _Exit(1);
    }
}
