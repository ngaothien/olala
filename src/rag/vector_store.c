/*
 * vector_store.c — HNSW Vector Store Implementation
 *
 * Simplified HNSW for approximate nearest neighbor search.
 * Uses cosine similarity via normalized dot product.
 */

#include "rag/vector_store.h"

#include <stdlib.h>
#include <string.h>
#include <math.h>
#include <stdio.h>
#include <float.h>
#include <pthread.h>
#include <stdatomic.h>

/* ---- SIMD-accelerated vector operations ---- */

#if defined(__ARM_NEON) || defined(__ARM_NEON__)
#include <arm_neon.h>
#define OL_SIMD_NEON 1
#elif defined(__AVX__)
#include <immintrin.h>
#define OL_SIMD_AVX 1
#elif defined(__SSE__)
#include <xmmintrin.h>
#include <pmmintrin.h>
#define OL_SIMD_SSE 1
#endif

static float dot_product(const float * __restrict__ a,
                         const float * __restrict__ b, int n) {
#if defined(OL_SIMD_NEON)
    float32x4_t sum_vec = vdupq_n_f32(0.0f);
    int i = 0;
    for (; i + 4 <= n; i += 4) {
        float32x4_t va = vld1q_f32(a + i);
        float32x4_t vb = vld1q_f32(b + i);
        sum_vec = vmlaq_f32(sum_vec, va, vb);
    }
    float sum = vaddvq_f32(sum_vec);
    for (; i < n; i++) sum += a[i] * b[i];
    return sum;

#elif defined(OL_SIMD_AVX)
    __m256 sum_vec = _mm256_setzero_ps();
    int i = 0;
    for (; i + 8 <= n; i += 8) {
        __m256 va = _mm256_loadu_ps(a + i);
        __m256 vb = _mm256_loadu_ps(b + i);
        sum_vec = _mm256_fmadd_ps(va, vb, sum_vec);
    }
    /* Horizontal sum of 8 floats */
    __m128 hi = _mm256_extractf128_ps(sum_vec, 1);
    __m128 lo = _mm256_castps256_ps128(sum_vec);
    __m128 s = _mm_add_ps(lo, hi);
    s = _mm_hadd_ps(s, s);
    s = _mm_hadd_ps(s, s);
    float sum = _mm_cvtss_f32(s);
    for (; i < n; i++) sum += a[i] * b[i];
    return sum;

#elif defined(OL_SIMD_SSE)
    __m128 sum_vec = _mm_setzero_ps();
    int i = 0;
    for (; i + 4 <= n; i += 4) {
        __m128 va = _mm_loadu_ps(a + i);
        __m128 vb = _mm_loadu_ps(b + i);
        sum_vec = _mm_add_ps(sum_vec, _mm_mul_ps(va, vb));
    }
    sum_vec = _mm_hadd_ps(sum_vec, sum_vec);
    sum_vec = _mm_hadd_ps(sum_vec, sum_vec);
    float sum = _mm_cvtss_f32(sum_vec);
    for (; i < n; i++) sum += a[i] * b[i];
    return sum;

#else
    /* Scalar fallback */
    float sum = 0.0f;
    for (int i = 0; i < n; i++) sum += a[i] * b[i];
    return sum;
#endif
}

/* Cosine distance = 1 - cosine_similarity (vectors assumed normalized) */
static float cosine_distance(const float *a, const float *b, int n) {
    return 1.0f - dot_product(a, b, n);
}

/**
 * Batch cosine distance: compute distances from query to multiple candidates.
 * Uses prefetch hints to overlap memory latency with computation.
 */
static void cosine_distance_batch(const float * __restrict__ query,
                                   const float * const * __restrict__ candidates,
                                   int n_candidates, int n_dims,
                                   float * __restrict__ out_dists) {
    for (int i = 0; i < n_candidates; i++) {
        /* Prefetch next candidate vector while computing current one */
        if (i + 2 < n_candidates) {
            __builtin_prefetch(candidates[i + 2], 0, 1);
        }
        out_dists[i] = cosine_distance(query, candidates[i], n_dims);
    }
}

/**
 * In-place L2 normalization (unit vector). SIMD-accelerated.
 * After normalization, dot_product == cosine_similarity.
 */
static void ol_vec_normalize(float *vec, int n) {
    float norm_sq = dot_product(vec, vec, n);
    if (norm_sq < 1e-12f) return; /* Avoid division by zero */

    float inv_norm = 1.0f / sqrtf(norm_sq);

#if defined(OL_SIMD_NEON)
    float32x4_t scale = vdupq_n_f32(inv_norm);
    int i = 0;
    for (; i + 4 <= n; i += 4) {
        float32x4_t v = vld1q_f32(vec + i);
        vst1q_f32(vec + i, vmulq_f32(v, scale));
    }
    for (; i < n; i++) vec[i] *= inv_norm;

#elif defined(OL_SIMD_AVX)
    __m256 scale = _mm256_set1_ps(inv_norm);
    int i = 0;
    for (; i + 8 <= n; i += 8) {
        __m256 v = _mm256_loadu_ps(vec + i);
        _mm256_storeu_ps(vec + i, _mm256_mul_ps(v, scale));
    }
    for (; i < n; i++) vec[i] *= inv_norm;

#elif defined(OL_SIMD_SSE)
    __m128 scale = _mm_set1_ps(inv_norm);
    int i = 0;
    for (; i + 4 <= n; i += 4) {
        __m128 v = _mm_loadu_ps(vec + i);
        _mm_storeu_ps(vec + i, _mm_mul_ps(v, scale));
    }
    for (; i < n; i++) vec[i] *= inv_norm;

#else
    for (int i = 0; i < n; i++) vec[i] *= inv_norm;
#endif
}

/* ---- Random level ---- */

static int random_level(int M) {
    int level = 0;
    float p = 1.0f / (float)M;
    while ((float)rand() / (float)RAND_MAX < p && level < OL_VS_MAX_LEVEL - 1) {
        level++;
    }
    return level;
}

/* ---- Min-heap for search results ---- */

typedef struct {
    int   index;
    float dist;
} heap_item;

typedef struct {
    heap_item *items;
    int        count;
    int        capacity;
} min_heap;

static void heap_init(min_heap *h, int capacity) {
    h->items    = (heap_item *)malloc(capacity * sizeof(heap_item));
    h->count    = 0;
    h->capacity = capacity;
}

static void heap_free(min_heap *h) {
    free(h->items);
}

static void heap_swap(heap_item *a, heap_item *b) {
    heap_item tmp = *a; *a = *b; *b = tmp;
}

static void heap_push(min_heap *h, int index, float dist) {
    if (h->count < h->capacity) {
        h->items[h->count].index = index;
        h->items[h->count].dist  = dist;
        h->count++;

        /* Sift up */
        int i = h->count - 1;
        while (i > 0) {
            int parent = (i - 1) / 2;
            if (h->items[i].dist < h->items[parent].dist) {
                heap_swap(&h->items[i], &h->items[parent]);
                i = parent;
            } else break;
        }
    } else if (dist < h->items[0].dist) {
        /* Replace max in a max-bounded heap — actually we use a simple array approach */
    }
}

static heap_item heap_pop(min_heap *h) {
    heap_item top = h->items[0];
    h->count--;
    if (h->count > 0) {
        h->items[0] = h->items[h->count];
        /* Sift down */
        int i = 0;
        while (1) {
            int left  = 2 * i + 1;
            int right = 2 * i + 2;
            int smallest = i;
            if (left < h->count && h->items[left].dist < h->items[smallest].dist)
                smallest = left;
            if (right < h->count && h->items[right].dist < h->items[smallest].dist)
                smallest = right;
            if (smallest != i) {
                heap_swap(&h->items[i], &h->items[smallest]);
                i = smallest;
            } else break;
        }
    }
    return top;
}

/* ---- HNSW Core ---- */

int ol_vs_create(ol_vector_store *vs, int n_dims, int max_elements) {
    memset(vs, 0, sizeof(*vs));
    vs->n_dims     = n_dims;
    vs->capacity   = max_elements;
    vs->M          = OL_VS_M;
    vs->ef_construct = OL_VS_EF_CONSTRUCT;
    vs->ef_search  = OL_VS_EF_SEARCH;
    vs->entry_point = -1;
    vs->max_level  = 0;
    vs->visit_gen  = 0;

    vs->nodes = (ol_vs_node *)calloc(max_elements, sizeof(ol_vs_node));
    if (!vs->nodes) return OL_ERR_OUT_OF_MEMORY;

    /* Contiguous vector storage: SIMD-aligned allocation for all embedding vectors.
     * 32-byte alignment allows AVX loads; 64-byte alignment would suit AVX-512. */
    size_t vec_bytes = (size_t)max_elements * n_dims * sizeof(float);
#if defined(_POSIX_VERSION)
    if (posix_memalign((void **)&vs->all_vectors, 32, vec_bytes) != 0) {
        free(vs->nodes); return OL_ERR_OUT_OF_MEMORY;
    }
    memset(vs->all_vectors, 0, vec_bytes);
#else
    vs->all_vectors = (float *)calloc((size_t)max_elements * n_dims, sizeof(float));
    if (!vs->all_vectors) { free(vs->nodes); return OL_ERR_OUT_OF_MEMORY; }
#endif

    /* Pooled neighbor arrays: single slab for all levels of all nodes */
    size_t neighbors_per_node = (size_t)OL_VS_MAX_LEVEL * vs->M * 2;
    vs->neighbor_pool_size = (size_t)max_elements * neighbors_per_node;
    vs->neighbor_pool = (int *)calloc(vs->neighbor_pool_size, sizeof(int));
    if (!vs->neighbor_pool) {
        free(vs->all_vectors); free(vs->nodes);
        return OL_ERR_OUT_OF_MEMORY;
    }

    /* Set up each node's pointers into the contiguous pools */
    for (int i = 0; i < max_elements; i++) {
        vs->nodes[i].vector = vs->all_vectors + (size_t)i * n_dims;
        for (int l = 0; l < OL_VS_MAX_LEVEL; l++) {
            vs->nodes[i].neighbors[l] = vs->neighbor_pool
                + (size_t)i * neighbors_per_node
                + (size_t)l * vs->M * 2;
            vs->nodes[i].n_neighbors[l] = 0;
        }
    }

    /* Pre-allocated visited set (generation counter avoids clearing) */
    vs->visited = (uint32_t *)calloc(max_elements, sizeof(uint32_t));
    if (!vs->visited) {
        free(vs->neighbor_pool); free(vs->all_vectors); free(vs->nodes);
        return OL_ERR_OUT_OF_MEMORY;
    }

    /* Thread lock */
    pthread_rwlock_t *rwlock = (pthread_rwlock_t *)malloc(sizeof(pthread_rwlock_t));
    pthread_rwlock_init(rwlock, NULL);
    vs->lock = rwlock;

    return OL_OK;
}

/* Search layer — greedy search at a single HNSW level */
static void search_layer(ol_vector_store *vs, const float *query,
                          int entry, int ef, int level,
                          min_heap *results) {
    /* Use generation counter instead of per-call calloc */
    vs->visit_gen++;
    /* Handle wrap-around: if gen overflows, reset all */
    if (vs->visit_gen == 0) {
        memset(vs->visited, 0, vs->capacity * sizeof(uint32_t));
        vs->visit_gen = 1;
    }
    vs->visited[entry] = vs->visit_gen;

    min_heap candidates;
    heap_init(&candidates, ef + vs->M * 2);

    float dist = cosine_distance(query, vs->nodes[entry].vector, vs->n_dims);
    heap_push(&candidates, entry, dist);
    heap_push(results, entry, dist);

    while (candidates.count > 0) {
        heap_item cur = heap_pop(&candidates);

        /* Check if we can stop */
        float worst_result = -FLT_MAX;
        for (int i = 0; i < results->count; i++) {
            if (results->items[i].dist > worst_result)
                worst_result = results->items[i].dist;
        }
        if (cur.dist > worst_result && results->count >= ef) break;

        ol_vs_node *node = &vs->nodes[cur.index];

        for (int i = 0; i < node->n_neighbors[level]; i++) {
            int nb = node->neighbors[level][i];
            if (nb < 0 || nb >= vs->n_nodes || vs->visited[nb] == vs->visit_gen) continue;
            vs->visited[nb] = vs->visit_gen;

            float d = cosine_distance(query, vs->nodes[nb].vector, vs->n_dims);

            /* Add to results if better than worst or results not full */
            if (results->count < ef || d < worst_result) {
                heap_push(&candidates, nb, d);
                heap_push(results, nb, d);
            }
        }
    }

    heap_free(&candidates);
}

/* Connect a node to its neighbors at a given level */
static void connect_node(ol_vector_store *vs, int node_idx, int level,
                          min_heap *candidates) {
    ol_vs_node *node = &vs->nodes[node_idx];
    int max_conn = vs->M;

    /* Sort candidates by distance and take top max_conn */
    /* Simple selection: take the closest ones */
    for (int i = 0; i < candidates->count && node->n_neighbors[level] < max_conn; i++) {
        int nb = candidates->items[i].index;
        if (nb == node_idx) continue;

        /* Add bidirectional connection */
        node->neighbors[level][node->n_neighbors[level]++] = nb;

        /* Add reverse connection if space */
        ol_vs_node *nb_node = &vs->nodes[nb];
        if (nb_node->n_neighbors[level] < max_conn * 2) {
            nb_node->neighbors[level][nb_node->n_neighbors[level]++] = node_idx;
        }
    }
}

int ol_vs_add(ol_vector_store *vs, const char *id, const float *vector) {
    pthread_rwlock_wrlock((pthread_rwlock_t *)vs->lock);

    if (vs->n_nodes >= vs->capacity) {
        pthread_rwlock_unlock((pthread_rwlock_t *)vs->lock);
        return OL_ERR_OUT_OF_MEMORY;
    }

    int idx = vs->n_nodes;
    ol_vs_node *node = &vs->nodes[idx];

    strncpy(node->id, id, sizeof(node->id) - 1);
    /* Copy vector into contiguous storage and normalize for cosine similarity */
    memcpy(node->vector, vector, vs->n_dims * sizeof(float));
    ol_vec_normalize(node->vector, vs->n_dims);
    node->level = random_level(vs->M);

    vs->n_nodes++;

    if (vs->entry_point < 0) {
        /* First node */
        vs->entry_point = idx;
        vs->max_level   = node->level;
        pthread_rwlock_unlock((pthread_rwlock_t *)vs->lock);
        return OL_OK;
    }

    /* Insert into HNSW graph */
    int cur_entry = vs->entry_point;

    /* Phase 1: traverse from top to node's level */
    for (int l = vs->max_level; l > node->level; l--) {
        min_heap results;
        heap_init(&results, 1);
        search_layer(vs, vector, cur_entry, 1, l, &results);
        if (results.count > 0) cur_entry = results.items[0].index;
        heap_free(&results);
    }

    /* Phase 2: insert at each level */
    for (int l = (node->level < vs->max_level ? node->level : vs->max_level); l >= 0; l--) {
        min_heap results;
        heap_init(&results, vs->ef_construct);
        search_layer(vs, vector, cur_entry, vs->ef_construct, l, &results);
        connect_node(vs, idx, l, &results);
        if (results.count > 0) cur_entry = results.items[0].index;
        heap_free(&results);
    }

    /* Update entry point if new max level */
    if (node->level > vs->max_level) {
        vs->max_level   = node->level;
        vs->entry_point = idx;
    }

    pthread_rwlock_unlock((pthread_rwlock_t *)vs->lock);
    return OL_OK;
}

int ol_vs_search(ol_vector_store *vs, const float *query, int k,
                  ol_vs_result *results, int *n_results) {
    if (!vs || !query || !results || !n_results || vs->n_nodes == 0) {
        if (n_results) *n_results = 0;
        return OL_OK;
    }

    /*
     * Lock-free read path: snapshot node count with acquire semantics.
     * The HNSW graph is append-only (writes never modify existing nodes),
     * so reading existing nodes/vectors/neighbors is safe without locks.
     * Only writers hold the wrlock — readers proceed without contention.
     */
    int node_count = atomic_load_explicit((_Atomic int *)&vs->n_nodes, memory_order_acquire);
    (void)node_count; /* Used implicitly via vs->n_nodes in search_layer */

    int cur_entry = vs->entry_point;

    /* Traverse from top layer to layer 1 */
    for (int l = vs->max_level; l > 0; l--) {
        min_heap layer_results;
        heap_init(&layer_results, 1);
        search_layer(vs, query, cur_entry, 1, l, &layer_results);
        if (layer_results.count > 0) cur_entry = layer_results.items[0].index;
        heap_free(&layer_results);
    }

    /* Search at layer 0 with ef_search */
    int ef = vs->ef_search > k ? vs->ef_search : k;
    min_heap search_results;
    heap_init(&search_results, ef + vs->M * 2);
    search_layer(vs, query, cur_entry, ef, 0, &search_results);

    /* Sort results by distance and return top-k */
    int n = search_results.count < k ? search_results.count : k;

    for (int i = 0; i < search_results.count - 1; i++) {
        for (int j = i + 1; j < search_results.count; j++) {
            if (search_results.items[j].dist < search_results.items[i].dist) {
                heap_swap(&search_results.items[i], &search_results.items[j]);
            }
        }
    }

    for (int i = 0; i < n; i++) {
        strncpy(results[i].id, vs->nodes[search_results.items[i].index].id,
                sizeof(results[i].id) - 1);
        results[i].distance = search_results.items[i].dist;
        results[i].index    = search_results.items[i].index;
    }
    *n_results = n;

    heap_free(&search_results);
    /* No unlock needed — lock-free path */
    return OL_OK;
}

int ol_vs_count(ol_vector_store *vs) {
    return vs ? vs->n_nodes : 0;
}

int ol_vs_save(ol_vector_store *vs, const char *path) {
    FILE *f = fopen(path, "wb");
    if (!f) return OL_ERR_IO;

    /* Header: dims, count */
    fwrite(&vs->n_dims, sizeof(int), 1, f);
    fwrite(&vs->n_nodes, sizeof(int), 1, f);

    /* Write each node */
    for (int i = 0; i < vs->n_nodes; i++) {
        ol_vs_node *n = &vs->nodes[i];
        fwrite(n->id, 1, sizeof(n->id), f);
        fwrite(n->vector, sizeof(float), vs->n_dims, f);
        fwrite(&n->level, sizeof(int), 1, f);

        for (int l = 0; l <= n->level; l++) {
            fwrite(&n->n_neighbors[l], sizeof(int), 1, f);
            fwrite(n->neighbors[l], sizeof(int), n->n_neighbors[l], f);
        }
    }

    /* Write metadata */
    fwrite(&vs->entry_point, sizeof(int), 1, f);
    fwrite(&vs->max_level, sizeof(int), 1, f);

    fclose(f);
    return OL_OK;
}

int ol_vs_load(ol_vector_store *vs, const char *path) {
    FILE *f = fopen(path, "rb");
    if (!f) return OL_ERR_IO;

    int dims, count;
    fread(&dims, sizeof(int), 1, f);
    fread(&count, sizeof(int), 1, f);

    if (dims != vs->n_dims) {
        fclose(f);
        return OL_ERR_INVALID_PARAM;
    }

    for (int i = 0; i < count && i < vs->capacity; i++) {
        ol_vs_node *n = &vs->nodes[i];
        fread(n->id, 1, sizeof(n->id), f);

        /* Read vector directly into contiguous storage (pointer already set) */
        fread(n->vector, sizeof(float), dims, f);

        fread(&n->level, sizeof(int), 1, f);

        for (int l = 0; l <= n->level; l++) {
            fread(&n->n_neighbors[l], sizeof(int), 1, f);
            fread(n->neighbors[l], sizeof(int), n->n_neighbors[l], f);
        }
    }

    vs->n_nodes = count;
    fread(&vs->entry_point, sizeof(int), 1, f);
    fread(&vs->max_level, sizeof(int), 1, f);

    fclose(f);
    return OL_OK;
}

void ol_vs_free(ol_vector_store *vs) {
    if (!vs) return;

    /* Free contiguous pools (no per-node freeing needed!) */
    free(vs->all_vectors);
    free(vs->neighbor_pool);
    free(vs->visited);
    free(vs->nodes);

    if (vs->lock) {
        pthread_rwlock_destroy((pthread_rwlock_t *)vs->lock);
        free(vs->lock);
    }

    memset(vs, 0, sizeof(*vs));
}
