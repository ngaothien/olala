/*
 * strings.h — String Utilities
 */

#ifndef OL_STRINGS_H
#define OL_STRINGS_H

#include <stddef.h>

#ifdef __cplusplus
extern "C" {
#endif

/** String view — non-owning reference */
typedef struct ol_str {
    const char *data;
    size_t      len;
} ol_str;

#define OL_STR(s)    ((ol_str){(s), sizeof(s)-1})
#define OL_STR_NULL  ((ol_str){NULL, 0})

ol_str  ol_str_from(const char *s);
int     ol_str_eq(ol_str a, ol_str b);
int     ol_str_eqi(ol_str a, ol_str b);  /* case-insensitive */
ol_str  ol_str_trim(ol_str s);
ol_str  ol_str_substr(ol_str s, size_t start, size_t len);

/** Safe string copy */
void    ol_strlcpy(char *dst, const char *src, size_t size);

/** Format into allocated string (caller must free) */
char   *ol_sprintf(const char *fmt, ...);

/** Format file size (e.g., "4.92 GB") */
void    ol_format_size(size_t bytes, char *buf, size_t buflen);

/** Format relative time (e.g., "2 hours ago") */
void    ol_format_time_ago(long seconds_ago, char *buf, size_t buflen);

#ifdef __cplusplus
}
#endif

#endif /* OL_STRINGS_H */
