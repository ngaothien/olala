/*
 * registry.h — Local Model Catalog / Registry
 */

#ifndef OL_REGISTRY_H
#define OL_REGISTRY_H

#include "olala.h"
#include <time.h>
#include <pthread.h>

#ifdef __cplusplus
extern "C" {
#endif

#define OL_MAX_CATALOG_ENTRIES 256

typedef struct ol_catalog_entry {
    char   id[128];
    char   name[128];
    char   source[256];       /* "huggingface:repo/model"       */
    char   quantization[16];
    char   blob_path[512];
    char   sha256[65];
    size_t size_bytes;
    int    context_length;
    char   capabilities[256]; /* "chat,embed,vision"            */
    time_t created_at;
    time_t last_used;
    int    use_count;
} ol_catalog_entry;

typedef struct ol_registry {
    char             db_path[512];     /* Path to catalog.json */
    ol_catalog_entry entries[OL_MAX_CATALOG_ENTRIES];
    int              n_entries;
    pthread_mutex_t  lock;             /* Thread-safe CRUD    */
} ol_registry;

int  ol_registry_init(ol_registry *reg, const char *data_dir);
void ol_registry_free(ol_registry *reg);

/** Load catalog from disk */
int  ol_registry_load(ol_registry *reg);

/** Save catalog to disk */
int  ol_registry_save(ol_registry *reg);

/** Add a model to the catalog */
int  ol_registry_add(ol_registry *reg, const ol_catalog_entry *entry);

/** Remove a model by ID */
int  ol_registry_remove(ol_registry *reg, const char *id);

/** Find a model by ID */
ol_catalog_entry *ol_registry_find(ol_registry *reg, const char *id);

/** Update last_used and use_count */
int  ol_registry_update_usage(ol_registry *reg, const char *id);

/** Get all entries */
int  ol_registry_list(ol_registry *reg, ol_catalog_entry **out, int *count);

#ifdef __cplusplus
}
#endif

#endif /* OL_REGISTRY_H */
