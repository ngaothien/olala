/*
 * log.h — Structured Logger
 */

#ifndef OL_LOG_H
#define OL_LOG_H

#include <stdio.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef enum ol_log_level {
    OL_LOG_DEBUG = 0,
    OL_LOG_INFO  = 1,
    OL_LOG_WARN  = 2,
    OL_LOG_ERROR = 3,
    OL_LOG_FATAL = 4,
    OL_LOG_NONE  = 5,
} ol_log_level;

typedef struct ol_logger {
    ol_log_level  level;
    FILE         *fp;          /* Log file (NULL = stderr only) */
    int           use_color;   /* ANSI colors on stderr         */
} ol_logger;

void ol_log_init(ol_logger *logger, ol_log_level level, const char *filepath);
void ol_log_free(ol_logger *logger);
void ol_log(ol_logger *logger, ol_log_level level, const char *file,
            int line, const char *fmt, ...);

/* Convenience macros */
#define OL_DEBUG(logger, ...) ol_log(logger, OL_LOG_DEBUG, __FILE__, __LINE__, __VA_ARGS__)
#define OL_INFO(logger, ...)  ol_log(logger, OL_LOG_INFO,  __FILE__, __LINE__, __VA_ARGS__)
#define OL_WARN(logger, ...)  ol_log(logger, OL_LOG_WARN,  __FILE__, __LINE__, __VA_ARGS__)
#define OL_ERROR(logger, ...) ol_log(logger, OL_LOG_ERROR, __FILE__, __LINE__, __VA_ARGS__)
#define OL_FATAL(logger, ...) ol_log(logger, OL_LOG_FATAL, __FILE__, __LINE__, __VA_ARGS__)

#ifdef __cplusplus
}
#endif

#endif /* OL_LOG_H */
