/*
 * model_manager.c — Multi-Model Lifecycle Manager Implementation
 */

#include "core/model_manager.h"
#include <string.h>
#include <stdlib.h>

int ol_mm_init(ol_model_manager *mm, olala_backend *be, ol_logger *logger) {
    memset(mm, 0, sizeof(*mm));
    mm->backend = be;
    mm->logger  = logger;

    pthread_rwlock_init(&mm->lock, NULL);

    for (int i = 0; i < OL_MAX_MODELS; i++) {
        atomic_store(&mm->slots[i].state, OL_MODEL_UNLOADED);
        atomic_store(&mm->slots[i].n_active_reqs, 0);
        atomic_store(&mm->slots[i].total_tokens, 0);
        atomic_store(&mm->slots[i].total_requests, 0);
        atomic_store(&mm->slots[i].last_used, 0);
        pthread_mutex_init(&mm->slots[i].lock, NULL);
    }

    return OL_OK;
}

void ol_mm_free(ol_model_manager *mm) {
    /* Unload all models */
    for (int i = 0; i < OL_MAX_MODELS; i++) {
        int s = atomic_load(&mm->slots[i].state);
        if (s == OL_MODEL_READY || s == OL_MODEL_GENERATING) {
            if (mm->backend && mm->backend->unload_model) {
                mm->backend->unload_model(mm->backend, mm->slots[i].backend_handle);
            }
            atomic_store(&mm->slots[i].state, OL_MODEL_UNLOADED);
        }
        pthread_mutex_destroy(&mm->slots[i].lock);
    }
    pthread_rwlock_destroy(&mm->lock);
}

static int find_free_slot(ol_model_manager *mm) {
    for (int i = 0; i < OL_MAX_MODELS; i++) {
        if (atomic_load(&mm->slots[i].state) == OL_MODEL_UNLOADED)
            return i;
    }
    return -1;
}

static int find_lru_slot(ol_model_manager *mm) {
    int oldest = -1;
    time_t oldest_time = 0;

    for (int i = 0; i < OL_MAX_MODELS; i++) {
        ol_model_slot *s = &mm->slots[i];
        if (atomic_load(&s->state) == OL_MODEL_READY &&
            atomic_load(&s->n_active_reqs) == 0) {
            time_t lu = atomic_load(&s->last_used);
            if (oldest < 0 || lu < oldest_time) {
                oldest = i;
                oldest_time = lu;
            }
        }
    }
    return oldest;
}

int ol_mm_load(ol_model_manager *mm, const char *id, const char *path,
               const olala_model_params *params) {

    /* Check if already loaded */
    ol_model_slot *existing = ol_mm_find(mm, id);
    if (existing && atomic_load(&existing->state) == OL_MODEL_READY) {
        OL_INFO(mm->logger, "Model '%s' already loaded", id);
        return OL_OK;
    }

    pthread_rwlock_wrlock(&mm->lock);

    int slot_idx = find_free_slot(mm);
    if (slot_idx < 0) {
        /* Try LRU eviction */
        slot_idx = find_lru_slot(mm);
        if (slot_idx < 0) {
            pthread_rwlock_unlock(&mm->lock);
            ol_set_error_detail("All %d model slots are in use", OL_MAX_MODELS);
            return OL_ERR_ALL_SLOTS_BUSY;
        }

        OL_INFO(mm->logger, "Evicting model '%s' (LRU)", mm->slots[slot_idx].id);
        if (mm->backend && mm->backend->unload_model) {
            mm->backend->unload_model(mm->backend, mm->slots[slot_idx].backend_handle);
        }
        mm->used_ram  -= mm->slots[slot_idx].ram_usage;
        mm->used_vram -= mm->slots[slot_idx].vram_usage;
        atomic_store(&mm->slots[slot_idx].state, OL_MODEL_UNLOADED);
        mm->n_loaded--;
    }

    ol_model_slot *slot = &mm->slots[slot_idx];
    atomic_store(&slot->state, OL_MODEL_LOADING);
    strncpy(slot->id, id, sizeof(slot->id) - 1);
    strncpy(slot->path, path, sizeof(slot->path) - 1);
    if (params) slot->params = *params;

    pthread_rwlock_unlock(&mm->lock);

    OL_INFO(mm->logger, "Loading model '%s' from %s...", id, path);

    /* Load via backend (with NULL guard) */
    if (!mm->backend || !mm->backend->load_model) {
        atomic_store(&slot->state, OL_MODEL_ERROR);
        ol_set_error_detail("No backend or load_model not implemented");
        return OL_ERR_NOT_SUPPORTED;
    }
    void *handle = mm->backend->load_model(mm->backend, path, &slot->params);
    if (!handle) {
        atomic_store(&slot->state, OL_MODEL_ERROR);
        ol_set_error_detail("Backend failed to load model '%s'", path);
        return OL_ERR_MODEL_LOAD;
    }

    /* Get model info */
    mm->backend->get_model_info(mm->backend, handle, &slot->info);

    /* Query actual memory usage from backend */
    size_t ram_used = 0, vram_used = 0;
    if (mm->backend->get_model_size) {
        mm->backend->get_model_size(mm->backend, handle, &ram_used, &vram_used);
    } else {
        /* Fallback: use model file size as RAM estimate */
        ram_used = slot->info.size_bytes;
    }

    /* Check memory budget before committing */
    pthread_rwlock_wrlock(&mm->lock);

    if ((mm->max_ram > 0 && mm->used_ram + ram_used > mm->max_ram) ||
        (mm->max_vram > 0 && mm->used_vram + vram_used > mm->max_vram)) {
        /* Try LRU eviction to free space */
        int evict_idx = find_lru_slot(mm);
        while (evict_idx >= 0 &&
               ((mm->max_ram > 0 && mm->used_ram + ram_used > mm->max_ram) ||
                (mm->max_vram > 0 && mm->used_vram + vram_used > mm->max_vram))) {
            OL_INFO(mm->logger, "Evicting model '%s' to free memory",
                    mm->slots[evict_idx].id);
            mm->backend->unload_model(mm->backend, mm->slots[evict_idx].backend_handle);
            mm->used_ram  -= mm->slots[evict_idx].ram_usage;
            mm->used_vram -= mm->slots[evict_idx].vram_usage;
            atomic_store(&mm->slots[evict_idx].state, OL_MODEL_UNLOADED);
            mm->slots[evict_idx].backend_handle = NULL;
            mm->n_loaded--;
            evict_idx = find_lru_slot(mm);
        }

        /* Still over budget after evicting all evictable models? */
        if ((mm->max_ram > 0 && mm->used_ram + ram_used > mm->max_ram) ||
            (mm->max_vram > 0 && mm->used_vram + vram_used > mm->max_vram)) {
            pthread_rwlock_unlock(&mm->lock);
            mm->backend->unload_model(mm->backend, handle);
            atomic_store(&slot->state, OL_MODEL_UNLOADED);
            ol_set_error_detail("Model requires %zuMB RAM + %zuMB VRAM, exceeds budget",
                                ram_used / (1024*1024), vram_used / (1024*1024));
            return OL_ERR_OOM;
        }
    }

    /* Commit: populate slot and update totals */
    slot->ram_usage  = ram_used;
    slot->vram_usage = vram_used;
    mm->used_ram    += ram_used;
    mm->used_vram   += vram_used;
    mm->n_loaded++;

    pthread_rwlock_unlock(&mm->lock);

    pthread_mutex_lock(&slot->lock);
    slot->backend_handle = handle;
    pthread_mutex_unlock(&slot->lock);
    atomic_store(&slot->state, OL_MODEL_READY);
    atomic_store(&slot->last_used, time(NULL));

    OL_INFO(mm->logger, "Model '%s' loaded (%s, %s, %lld params, RAM=%zuMB, VRAM=%zuMB)",
            id, slot->info.arch, slot->info.quantization,
            (long long)slot->info.n_params,
            ram_used / (1024*1024), vram_used / (1024*1024));

    return OL_OK;
}

int ol_mm_unload(ol_model_manager *mm, const char *id) {
    ol_model_slot *slot = ol_mm_find(mm, id);
    if (!slot) {
        ol_set_error_detail("Model '%s' not found", id);
        return OL_ERR_NOT_FOUND;
    }

    /* Lock-free checks with CAS state transition */
    if (atomic_load(&slot->n_active_reqs) > 0) {
        ol_set_error_detail("Model '%s' has %d active requests",
                            id, atomic_load(&slot->n_active_reqs));
        return OL_ERR_ALL_SLOTS_BUSY;
    }

    /* CAS: READY → UNLOADING (prevents concurrent generate/embed) */
    int expected = OL_MODEL_READY;
    if (!atomic_compare_exchange_strong(&slot->state, &expected, OL_MODEL_UNLOADING)) {
        ol_set_error_detail("Model '%s' state changed concurrently (state=%d)", id, expected);
        return OL_ERR_ALL_SLOTS_BUSY;
    }

    OL_INFO(mm->logger, "Unloading model '%s'...", id);
    mm->backend->unload_model(mm->backend, slot->backend_handle);

    /* Finalize: update non-atomic fields under mutex, then set state atomically */
    pthread_mutex_lock(&slot->lock);
    slot->backend_handle = NULL;
    memset(slot->id, 0, sizeof(slot->id));
    pthread_mutex_unlock(&slot->lock);
    atomic_store(&slot->state, OL_MODEL_UNLOADED);

    pthread_rwlock_wrlock(&mm->lock);
    mm->used_ram  -= slot->ram_usage;
    mm->used_vram -= slot->vram_usage;
    mm->n_loaded--;
    pthread_rwlock_unlock(&mm->lock);

    return OL_OK;
}

/* Lock-free model lookup: no rwlock needed, state is read atomically */
ol_model_slot *ol_mm_find(ol_model_manager *mm, const char *id) {
    for (int i = 0; i < OL_MAX_MODELS; i++) {
        if (atomic_load(&mm->slots[i].state) != OL_MODEL_UNLOADED &&
            strcmp(mm->slots[i].id, id) == 0) {
            return &mm->slots[i];
        }
    }
    return NULL;
}

int ol_mm_generate(ol_model_manager *mm, const char *model_id,
                   const olala_generate_params *params,
                   olala_token_callback cb, void *userdata) {

    ol_model_slot *slot = ol_mm_find(mm, model_id);
    if (!slot) {
        ol_set_error_detail("Model '%s' not loaded", model_id);
        return OL_ERR_NOT_FOUND;
    }

    /*
     * Fix TOCTOU: increment FIRST, then check state.
     * If state is wrong, decrement and bail. This prevents a race where
     * ol_mm_unload CAS-transitions state between our check and increment.
     * ol_mm_unload checks n_active_reqs > 0 before proceeding, so the
     * increment acts as a "hold" preventing concurrent unload.
     */
    atomic_fetch_add(&slot->n_active_reqs, 1);
    if (atomic_load(&slot->state) != OL_MODEL_READY) {
        atomic_fetch_sub(&slot->n_active_reqs, 1);
        ol_set_error_detail("Model '%s' is not ready (state=%d)",
                            model_id, atomic_load(&slot->state));
        return OL_ERR_ALL_SLOTS_BUSY;
    }

    int err = mm->backend->generate(mm->backend, slot->backend_handle,
                                     params, cb, userdata);

    /* Lock-free stats update */
    atomic_fetch_sub(&slot->n_active_reqs, 1);
    atomic_fetch_add(&slot->total_requests, 1);
    atomic_store(&slot->last_used, time(NULL));

    return err;
}

int ol_mm_embed(ol_model_manager *mm, const char *model_id,
                const char **texts, int n_texts,
                float **out, int *out_dims) {

    ol_model_slot *slot = ol_mm_find(mm, model_id);
    if (!slot) {
        ol_set_error_detail("Model '%s' not loaded", model_id);
        return OL_ERR_NOT_FOUND;
    }

    /* Fix TOCTOU: increment first, then check state */
    atomic_fetch_add(&slot->n_active_reqs, 1);
    if (atomic_load(&slot->state) != OL_MODEL_READY) {
        atomic_fetch_sub(&slot->n_active_reqs, 1);
        return OL_ERR_ALL_SLOTS_BUSY;
    }

    int err = mm->backend->embed(mm->backend, slot->backend_handle,
                                  texts, n_texts, out, out_dims);

    atomic_fetch_sub(&slot->n_active_reqs, 1);
    atomic_store(&slot->last_used, time(NULL));

    return err;
}

int ol_mm_list(ol_model_manager *mm, ol_model_slot **out, int *n_out) {
    *out = mm->slots;
    *n_out = OL_MAX_MODELS;
    return OL_OK;
}

int ol_mm_apply_lora(ol_model_manager *mm, const char *model_id,
                      const char *lora_path, float scale) {
    ol_model_slot *slot = ol_mm_find(mm, model_id);
    if (!slot) {
        ol_set_error_detail("Model '%s' not loaded", model_id);
        return OL_ERR_NOT_FOUND;
    }

    /* TOCTOU prevention: increment first, then check state */
    atomic_fetch_add(&slot->n_active_reqs, 1);
    if (atomic_load(&slot->state) != OL_MODEL_READY) {
        atomic_fetch_sub(&slot->n_active_reqs, 1);
        return OL_ERR_ALL_SLOTS_BUSY;
    }

    if (!mm->backend || !mm->backend->apply_lora) {
        atomic_fetch_sub(&slot->n_active_reqs, 1);
        return OL_ERR_NOT_SUPPORTED;
    }

    OL_INFO(mm->logger, "Applying LoRA '%s' to model '%s' (scale=%.2f)",
            lora_path, model_id, (double)scale);

    int err = mm->backend->apply_lora(mm->backend, slot->backend_handle,
                                       lora_path, scale);
    if (err == OL_OK) {
        atomic_store(&slot->last_used, time(NULL));
        OL_INFO(mm->logger, "LoRA applied successfully");
    }

    atomic_fetch_sub(&slot->n_active_reqs, 1);
    return err;
}

int ol_mm_remove_lora(ol_model_manager *mm, const char *model_id,
                       const char *lora_path) {
    ol_model_slot *slot = ol_mm_find(mm, model_id);
    if (!slot) {
        ol_set_error_detail("Model '%s' not loaded", model_id);
        return OL_ERR_NOT_FOUND;
    }

    /* TOCTOU prevention: increment first, then check state */
    atomic_fetch_add(&slot->n_active_reqs, 1);
    if (atomic_load(&slot->state) != OL_MODEL_READY) {
        atomic_fetch_sub(&slot->n_active_reqs, 1);
        return OL_ERR_ALL_SLOTS_BUSY;
    }

    if (!mm->backend || !mm->backend->remove_lora) {
        atomic_fetch_sub(&slot->n_active_reqs, 1);
        return OL_ERR_NOT_SUPPORTED;
    }

    OL_INFO(mm->logger, "Removing LoRA '%s' from model '%s'",
            lora_path, model_id);

    int err = mm->backend->remove_lora(mm->backend, slot->backend_handle,
                                        lora_path);
    if (err == OL_OK) {
        atomic_store(&slot->last_used, time(NULL));
    }

    atomic_fetch_sub(&slot->n_active_reqs, 1);
    return err;
}

int ol_mm_set_budget(ol_model_manager *mm, size_t max_ram, size_t max_vram) {
    pthread_rwlock_wrlock(&mm->lock);
    mm->max_ram  = max_ram;
    mm->max_vram = max_vram;
    pthread_rwlock_unlock(&mm->lock);
    OL_INFO(mm->logger, "Memory budget: RAM=%zuMB, VRAM=%zuMB",
            max_ram / (1024*1024), max_vram / (1024*1024));
    return OL_OK;
}

int ol_mm_get_stats(ol_model_manager *mm, size_t *used_ram, size_t *used_vram,
                     int *n_loaded, int *n_generating) {
    pthread_rwlock_rdlock(&mm->lock);
    if (used_ram)  *used_ram  = mm->used_ram;
    if (used_vram) *used_vram = mm->used_vram;
    pthread_rwlock_unlock(&mm->lock);

    /* Slot state is _Atomic — read lock-free, no rwlock needed */
    int loaded = 0, generating = 0;
    for (int i = 0; i < OL_MAX_MODELS; i++) {
        int s = atomic_load(&mm->slots[i].state);
        if (s == OL_MODEL_READY || s == OL_MODEL_GENERATING) {
            loaded++;
        }
        if (s == OL_MODEL_GENERATING) {
            generating++;
        }
    }
    if (n_loaded)     *n_loaded     = loaded;
    if (n_generating) *n_generating = generating;
    return OL_OK;
}
