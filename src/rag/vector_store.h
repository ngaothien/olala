/*
 * vector_store.h — HNSW Vector Store
 *
 * In-memory Hierarchical Navigable Small World graph
 * for approximate nearest neighbor search.
 */

#ifndef OL_VECTOR_STORE_H
#define OL_VECTOR_STORE_H

#include "olala.h"
#include <stddef.h>

#ifdef __cplusplus
extern "C" {
#endif

#define OL_VS_MAX_LEVEL    6
#define OL_VS_M            16    /* Max connections per node per layer   */
#define OL_VS_EF_CONSTRUCT 200   /* Search width during construction     */
#define OL_VS_EF_SEARCH    64    /* Search width during query            */

typedef struct ol_vs_node {
    char        id[128];             /* Document/chunk identifier        */
    float      *vector;              /* Embedding vector (owned)         */
    int         level;               /* Max level for this node          */
    int        *neighbors[OL_VS_MAX_LEVEL]; /* Neighbor indices per level */
    int         n_neighbors[OL_VS_MAX_LEVEL];
} ol_vs_node;

typedef struct ol_vs_result {
    char    id[128];
    float   distance;
    int     index;
} ol_vs_result;

typedef struct ol_vector_store {
    ol_vs_node *nodes;
    int         n_nodes;
    int         capacity;
    int         n_dims;
    int         max_level;
    int         entry_point;         /* Index of entry node              */

    /* HNSW parameters */
    int         M;
    int         ef_construct;
    int         ef_search;

    /* Contiguous memory pools */
    float      *all_vectors;         /* capacity * n_dims floats         */
    int        *neighbor_pool;       /* Pooled neighbor arrays           */
    size_t      neighbor_pool_size;  /* Total ints in neighbor_pool      */

    /* Pre-allocated visited set (generation counter avoids clearing) */
    uint32_t   *visited;             /* capacity elements                */
    uint32_t    visit_gen;           /* Current generation counter       */

    /* Thread safety */
    void       *lock;                /* pthread_rwlock_t */
} ol_vector_store;

/** Create a new vector store */
int  ol_vs_create(ol_vector_store *vs, int n_dims, int max_elements);

/** Add a vector with an ID */
int  ol_vs_add(ol_vector_store *vs, const char *id, const float *vector);

/** Search for k nearest neighbors */
int  ol_vs_search(ol_vector_store *vs, const float *query, int k,
                   ol_vs_result *results, int *n_results);

/** Get number of stored vectors */
int  ol_vs_count(ol_vector_store *vs);

/** Save index to file */
int  ol_vs_save(ol_vector_store *vs, const char *path);

/** Load index from file */
int  ol_vs_load(ol_vector_store *vs, const char *path);

/** Free vector store */
void ol_vs_free(ol_vector_store *vs);

#ifdef __cplusplus
}
#endif

#endif /* OL_VECTOR_STORE_H */
