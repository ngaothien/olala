/*
 * progress.h — Progress Bar
 */

#ifndef OL_PROGRESS_H
#define OL_PROGRESS_H

#include <stddef.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef struct ol_progress {
    size_t  total;
    size_t  current;
    double  start_time;
    int     bar_width;
    int     last_percent;
    char    label[64];
} ol_progress;

void ol_progress_init(ol_progress *p, const char *label, size_t total);
void ol_progress_update(ol_progress *p, size_t current);
void ol_progress_finish(ol_progress *p);

#ifdef __cplusplus
}
#endif

#endif /* OL_PROGRESS_H */
