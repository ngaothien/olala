/*
 * threadpool.c — Thread Pool Implementation
 */

#include "core/threadpool.h"
#include "olala.h"
#include <stdlib.h>

static void *worker_fn(void *arg) {
    ol_thread_pool *pool = (ol_thread_pool *)arg;

    while (1) {
        pthread_mutex_lock(&pool->queue_lock);

        while (!pool->queue_head && !pool->stop) {
            pthread_cond_wait(&pool->queue_cond, &pool->queue_lock);
        }

        if (pool->stop && !pool->queue_head) {
            pthread_mutex_unlock(&pool->queue_lock);
            break;
        }

        /* Dequeue task */
        ol_task *task = pool->queue_head;
        pool->queue_head = task->next;
        if (!pool->queue_head) pool->queue_tail = NULL;

        pthread_mutex_unlock(&pool->queue_lock);

        /* Execute */
        task->fn(task->arg);

        /* Return task struct to freelist instead of free() */
        pthread_mutex_lock(&pool->queue_lock);
        task->next = pool->freelist;
        pool->freelist = task;
        pool->pending--;
        if (pool->pending == 0) {
            pthread_cond_signal(&pool->done_cond);
        }
        pthread_mutex_unlock(&pool->queue_lock);
    }

    return NULL;
}

int ol_pool_init(ol_thread_pool *pool, int n_threads) {
    if (n_threads <= 0) {
#ifdef _SC_NPROCESSORS_ONLN
        n_threads = (int)sysconf(_SC_NPROCESSORS_ONLN);
#else
        n_threads = 4;
#endif
    }

    pool->n_threads  = n_threads;
    pool->queue_head = NULL;
    pool->queue_tail = NULL;
    pool->freelist   = NULL;
    pool->pending    = 0;
    pool->stop       = false;

    pthread_mutex_init(&pool->queue_lock, NULL);
    pthread_cond_init(&pool->queue_cond, NULL);
    pthread_cond_init(&pool->done_cond, NULL);

    pool->threads = (pthread_t *)calloc(n_threads, sizeof(pthread_t));
    if (!pool->threads) return OL_ERR_OUT_OF_MEMORY;

    for (int i = 0; i < n_threads; i++) {
        pthread_create(&pool->threads[i], NULL, worker_fn, pool);
    }

    return OL_OK;
}

void ol_pool_free(ol_thread_pool *pool) {
    pthread_mutex_lock(&pool->queue_lock);
    pool->stop = true;
    pthread_cond_broadcast(&pool->queue_cond);
    pthread_mutex_unlock(&pool->queue_lock);

    for (int i = 0; i < pool->n_threads; i++) {
        pthread_join(pool->threads[i], NULL);
    }

    /* Free remaining queued tasks */
    ol_task *t = pool->queue_head;
    while (t) {
        ol_task *next = t->next;
        free(t);
        t = next;
    }

    /* Free freelist tasks */
    t = pool->freelist;
    while (t) {
        ol_task *next = t->next;
        free(t);
        t = next;
    }

    free(pool->threads);
    pthread_mutex_destroy(&pool->queue_lock);
    pthread_cond_destroy(&pool->queue_cond);
    pthread_cond_destroy(&pool->done_cond);
}

int ol_pool_submit(ol_thread_pool *pool, ol_task_fn fn, void *arg) {
    ol_task *task;

    /* Try to reuse from freelist first */
    pthread_mutex_lock(&pool->queue_lock);
    if (pool->freelist) {
        task = pool->freelist;
        pool->freelist = task->next;
    } else {
        /* No freelist entry: must malloc a new task struct */
        task = (ol_task *)malloc(sizeof(ol_task));
        if (!task) {
            pthread_mutex_unlock(&pool->queue_lock);
            return OL_ERR_OUT_OF_MEMORY;
        }
    }

    task->fn   = fn;
    task->arg  = arg;
    task->next = NULL;

    if (pool->queue_tail) {
        pool->queue_tail->next = task;
    } else {
        pool->queue_head = task;
    }
    pool->queue_tail = task;
    pool->pending++;
    pthread_cond_signal(&pool->queue_cond);
    pthread_mutex_unlock(&pool->queue_lock);

    return OL_OK;
}

void ol_pool_wait(ol_thread_pool *pool) {
    pthread_mutex_lock(&pool->queue_lock);
    while (pool->pending > 0) {
        pthread_cond_wait(&pool->done_cond, &pool->queue_lock);
    }
    pthread_mutex_unlock(&pool->queue_lock);
}
