/*
 * platform.h — OS-specific Abstractions
 */

#ifndef OL_PLATFORM_H
#define OL_PLATFORM_H

#include <stddef.h>

#ifdef __cplusplus
extern "C" {
#endif

/** Get number of CPU cores */
int ol_cpu_count(void);

/** Get total system RAM in bytes */
size_t ol_total_ram(void);

/** Get available system RAM in bytes */
size_t ol_available_ram(void);

/** Get the home directory path */
const char *ol_home_dir(void);

/** Check if a file exists */
int ol_file_exists(const char *path);

/** Get file size in bytes, returns -1 on error */
long long ol_file_size(const char *path);

/** Check if path is a GGUF file (by extension) */
int ol_is_gguf(const char *path);

/** Get terminal width */
int ol_term_width(void);

/** Create directory and parents (like mkdir -p) */
int ol_mkdirs(const char *path);

#ifdef __cplusplus
}
#endif

#endif /* OL_PLATFORM_H */
