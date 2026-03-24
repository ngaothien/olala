/*
 * progress.c — Progress Bar Implementation
 */

#include "util/progress.h"
#include "util/strings.h"
#include "util/platform.h"
#include <stdio.h>
#include <string.h>
#include <time.h>

static double get_time_sec(void) {
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return ts.tv_sec + ts.tv_nsec / 1e9;
}

void ol_progress_init(ol_progress *p, const char *label, size_t total) {
    memset(p, 0, sizeof(*p));
    p->total = total;
    p->start_time = get_time_sec();
    p->bar_width = ol_term_width() - 50;
    if (p->bar_width < 20) p->bar_width = 20;
    if (p->bar_width > 60) p->bar_width = 60;
    if (label) strncpy(p->label, label, sizeof(p->label) - 1);
    p->last_percent = -1;
}

void ol_progress_update(ol_progress *p, size_t current) {
    p->current = current;
    if (p->total == 0) return;

    int percent = (int)((current * 100) / p->total);
    if (percent == p->last_percent && percent < 100) return;
    p->last_percent = percent;

    double elapsed = get_time_sec() - p->start_time;
    double speed = (elapsed > 0.01) ? (double)current / elapsed : 0;
    double eta = (speed > 0 && current < p->total)
                 ? (double)(p->total - current) / speed : 0;

    /* Build progress bar */
    int filled = (p->bar_width * percent) / 100;
    char bar[128];
    int bi = 0;
    bar[bi++] = '[';
    for (int i = 0; i < p->bar_width; i++) {
        bar[bi++] = (i < filled) ? '#' : '.';
    }
    bar[bi++] = ']';
    bar[bi] = '\0';

    char current_str[32], total_str[32], speed_str[32];
    ol_format_size(current, current_str, sizeof(current_str));
    ol_format_size(p->total, total_str, sizeof(total_str));
    ol_format_size((size_t)speed, speed_str, sizeof(speed_str));

    fprintf(stderr, "\r%s %s %3d%% | %s/%s | %s/s | ETA %ds  ",
            p->label, bar, percent,
            current_str, total_str, speed_str, (int)eta);
    fflush(stderr);
}

void ol_progress_finish(ol_progress *p) {
    p->current = p->total;
    ol_progress_update(p, p->total);
    fprintf(stderr, "\n");
}
