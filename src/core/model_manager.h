/*
 * model_manager.h — Multi-Model Lifecycle Manager
 */

#ifndef OL_MODEL_MANAGER_H
#define OL_MODEL_MANAGER_H

#include "olala.h"
#include "backend/backend.h"
#include "core/log.h"

#include <pthread.h>
#include <time.h>
#include <stdatomic.h>

#ifdef __cplusplus
extern "C" {
#endif

#define OL_MAX_MODELS 16

typedef enum ol_model_state {
    OL_MODEL_UNLOADED = 0,
    OL_MODEL_LOADING,
    OL_MODEL_READY,
    OL_MODEL_GENERATING,
    OL_MODEL_UNLOADING,
    OL_MODEL_ERROR,
} ol_model_state;

typedef struct ol_model_slot {
    char                id[64];
    char                path[512];
    olala_model_params  params;
    olala_model_info    info;
    void               *backend_handle;

    /* Resource tracking */
    size_t              ram_usage;
    size_t              vram_usage;
    _Atomic int         n_active_reqs;  /* Lock-free: atomic inc/dec */

    /* State — lock-free CAS transitions */
    _Atomic int         state;
    pthread_mutex_t     lock;           /* Only for heavyweight ops (load/unload) */

    /* Stats — lock-free atomic counters */
    _Atomic uint64_t    total_tokens;
    _Atomic uint64_t    total_requests;
    _Atomic time_t      last_used;
} ol_model_slot;

typedef struct ol_model_manager {
    ol_model_slot       slots[OL_MAX_MODELS];
    int                 n_loaded;

    /* Memory budget */
    size_t              max_ram;
    size_t              max_vram;
    size_t              used_ram;
    size_t              used_vram;

    /* Backend */
    olala_backend      *backend;

    /* Logger */
    ol_logger          *logger;

    /* Sync */
    pthread_rwlock_t    lock;
} ol_model_manager;

int  ol_mm_init(ol_model_manager *mm, olala_backend *be, ol_logger *logger);
void ol_mm_free(ol_model_manager *mm);

/** Load a model. Returns slot index or negative error code. */
int  ol_mm_load(ol_model_manager *mm, const char *id, const char *path,
                const olala_model_params *params);

/** Unload a model by ID. */
int  ol_mm_unload(ol_model_manager *mm, const char *id);

/** Find a loaded model slot by ID. Returns NULL if not found. */
ol_model_slot *ol_mm_find(ol_model_manager *mm, const char *id);

/** Generate text using a loaded model. */
int  ol_mm_generate(ol_model_manager *mm, const char *model_id,
                    const olala_generate_params *params,
                    olala_token_callback cb, void *userdata);

/** Generate embeddings using a loaded model. */
int  ol_mm_embed(ol_model_manager *mm, const char *model_id,
                 const char **texts, int n_texts,
                 float **out, int *out_dims);

/** List all model slots. */
int  ol_mm_list(ol_model_manager *mm, ol_model_slot **out, int *n_out);

/** Apply a LoRA adapter to a loaded model. */
int  ol_mm_apply_lora(ol_model_manager *mm, const char *model_id,
                      const char *lora_path, float scale);

/** Remove a LoRA adapter from a loaded model. */
int  ol_mm_remove_lora(ol_model_manager *mm, const char *model_id,
                       const char *lora_path);

/** Set memory budget. Pass 0 to disable limit. */
int  ol_mm_set_budget(ol_model_manager *mm, size_t max_ram, size_t max_vram);

/** Get memory usage stats. */
int  ol_mm_get_stats(ol_model_manager *mm, size_t *used_ram, size_t *used_vram,
                     int *n_loaded, int *n_generating);

#ifdef __cplusplus
}
#endif

#endif /* OL_MODEL_MANAGER_H */
