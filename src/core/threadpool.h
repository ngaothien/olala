/*
 * threadpool.h — Thread Pool
 */

#ifndef OL_THREADPOOL_H
#define OL_THREADPOOL_H

#include <pthread.h>
#include <stdbool.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef void (*ol_task_fn)(void *arg);

typedef struct ol_task {
    ol_task_fn       fn;
    void            *arg;
    struct ol_task  *next;
} ol_task;

typedef struct ol_thread_pool {
    pthread_t      *threads;
    int             n_threads;
    ol_task        *queue_head;
    ol_task        *queue_tail;
    pthread_mutex_t queue_lock;
    pthread_cond_t  queue_cond;
    pthread_cond_t  done_cond;
    int             pending;
    bool            stop;

    /* Task freelist: reuse task structs to avoid malloc/free per submission */
    ol_task        *freelist;
} ol_thread_pool;

int  ol_pool_init(ol_thread_pool *pool, int n_threads);
void ol_pool_free(ol_thread_pool *pool);
int  ol_pool_submit(ol_thread_pool *pool, ol_task_fn fn, void *arg);
void ol_pool_wait(ol_thread_pool *pool);

#ifdef __cplusplus
}
#endif

#endif /* OL_THREADPOOL_H */
