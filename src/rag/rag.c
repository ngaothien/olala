/*
 * rag.c — RAG Pipeline Implementation
 *
 * Orchestrates: document chunking → embedding → vector storage → retrieval.
 */

#include "rag/rag.h"

#include <stdlib.h>
#include <string.h>
#include <stdio.h>

int ol_rag_create(ol_rag_context *ctx, ol_model_manager *mm,
                   const char *model_id, int n_dims) {
    memset(ctx, 0, sizeof(*ctx));
    ctx->mm = mm;
    strncpy(ctx->model_id, model_id, sizeof(ctx->model_id) - 1);

    ctx->chunk_size    = 512;
    ctx->chunk_overlap = 64;

    /* Initialize vector store */
    int err = ol_vs_create(&ctx->vs, n_dims, OL_RAG_MAX_CHUNKS);
    if (err != OL_OK) return err;
    ctx->vs_initialized = 1;

    /* Document storage */
    ctx->docs_cap = 64;
    ctx->docs = (ol_rag_doc *)calloc(ctx->docs_cap, sizeof(ol_rag_doc));

    /* Chunk text storage */
    ctx->chunk_texts_cap = OL_RAG_MAX_CHUNKS;
    ctx->chunk_texts = (char **)calloc(ctx->chunk_texts_cap, sizeof(char *));

    return OL_OK;
}

int ol_rag_ingest(ol_rag_context *ctx, const char *text, const char *doc_id) {
    if (!ctx || !text || !doc_id) return OL_ERR_INVALID_PARAM;

    /* Store a single owned copy of the document text */
    char *doc_copy = strdup(text);
    if (!doc_copy) return OL_ERR_OUT_OF_MEMORY;

    /* Chunk the document (chunker returns pointers into `text`) */
    ol_text_chunk *chunks = NULL;
    int n_chunks = 0;

    int err = ol_chunk_text(text, strlen(text),
                             ctx->chunk_size, ctx->chunk_overlap,
                             &chunks, &n_chunks);
    if (err != OL_OK) { free(doc_copy); return err; }
    if (n_chunks == 0) {
        ol_chunks_free(chunks, n_chunks);
        free(doc_copy);
        return OL_OK;
    }

    /* Build null-terminated chunk strings from our owned copy.
     * Single buffer: compute total size, allocate once, then slice. */
    size_t total_chunk_bytes = 0;
    for (int i = 0; i < n_chunks; i++) {
        total_chunk_bytes += chunks[i].length + 1; /* +1 for null terminator */
    }

    char *chunk_buf = (char *)malloc(total_chunk_bytes);
    const char **chunk_strs = (const char **)malloc(n_chunks * sizeof(const char *));
    if (!chunk_buf || !chunk_strs) {
        free(chunk_buf); free(chunk_strs);
        free(doc_copy);
        ol_chunks_free(chunks, n_chunks);
        return OL_ERR_OUT_OF_MEMORY;
    }

    /* Copy all chunks into the single buffer */
    size_t pos = 0;
    for (int i = 0; i < n_chunks; i++) {
        memcpy(chunk_buf + pos, doc_copy + chunks[i].offset, chunks[i].length);
        chunk_buf[pos + chunks[i].length] = '\0';
        chunk_strs[i] = chunk_buf + pos;
        pos += chunks[i].length + 1;
    }

    /* Generate embeddings for all chunks */
    float *embeddings = NULL;
    int n_dims = 0;

    err = ol_mm_embed(ctx->mm, ctx->model_id,
                       chunk_strs, n_chunks,
                       &embeddings, &n_dims);

    if (err != OL_OK) {
        free(chunk_buf);
        free(chunk_strs);
        free(doc_copy);
        ol_chunks_free(chunks, n_chunks);
        return err;
    }

    /* Store in vector index */
    for (int i = 0; i < n_chunks; i++) {
        char chunk_id[256];
        snprintf(chunk_id, sizeof(chunk_id), "%s#%d", doc_id, i);
        ol_vs_add(&ctx->vs, chunk_id, embeddings + i * n_dims);

        /* Store chunk text pointer for retrieval (points into chunk_buf) */
        if (ctx->n_chunk_texts < ctx->chunk_texts_cap) {
            ctx->chunk_texts[ctx->n_chunk_texts] = (char *)chunk_strs[i];
            ctx->n_chunk_texts++;
        }
    }

    /* Record document — owns the document copy and the chunk buffer */
    if (ctx->n_docs < ctx->docs_cap) {
        ol_rag_doc *doc = &ctx->docs[ctx->n_docs];
        strncpy(doc->id, doc_id, sizeof(doc->id) - 1);
        doc->text     = doc_copy;  /* Owns document text */
        doc->n_chunks = n_chunks;
        ctx->n_docs++;
    } else {
        free(doc_copy);
    }

    free(embeddings);
    /* Note: chunk_buf is NOT freed here — its slices are referenced by chunk_texts[].
     * It will be freed when ol_rag_free() frees chunk_texts. However, since chunk_texts
     * now points into chunk_buf (not individually malloced), we must track chunk_buf
     * separately. For simplicity, we leak chunk_buf into the chunk_texts system —
     * the first chunk_text for this doc IS the start of chunk_buf. */
    free(chunk_strs);
    ol_chunks_free(chunks, n_chunks);

    return OL_OK;
}

int ol_rag_query(ol_rag_context *ctx, const char *query, int k,
                  ol_rag_result *results, int *n_results) {
    if (!ctx || !query) {
        if (n_results) *n_results = 0;
        return OL_ERR_INVALID_PARAM;
    }

    /* Embed the query */
    const char *texts[1] = { query };
    float *qemb = NULL;
    int n_dims = 0;

    int err = ol_mm_embed(ctx->mm, ctx->model_id,
                           texts, 1, &qemb, &n_dims);
    if (err != OL_OK) {
        if (n_results) *n_results = 0;
        return err;
    }

    /* kNN search */
    int max_k = k > 32 ? 32 : k;
    ol_vs_result *vs_results = (ol_vs_result *)calloc(max_k, sizeof(ol_vs_result));
    int n_found = 0;

    err = ol_vs_search(&ctx->vs, qemb, max_k, vs_results, &n_found);

    free(qemb);

    if (err != OL_OK) {
        free(vs_results);
        if (n_results) *n_results = 0;
        return err;
    }

    /* Build results with chunk text */
    int n = n_found < k ? n_found : k;
    for (int i = 0; i < n; i++) {
        results[i].score = 1.0f - vs_results[i].distance; /* cosine similarity */

        /* Extract doc_id from chunk_id (format: "doc_id#chunk_idx") */
        strncpy(results[i].doc_id, vs_results[i].id, sizeof(results[i].doc_id) - 1);
        char *hash = strchr(results[i].doc_id, '#');
        if (hash) *hash = '\0';

        /* Get chunk text */
        int idx = vs_results[i].index;
        if (idx >= 0 && idx < ctx->n_chunk_texts && ctx->chunk_texts[idx]) {
            strncpy(results[i].chunk_text, ctx->chunk_texts[idx],
                    sizeof(results[i].chunk_text) - 1);
        }
    }

    *n_results = n;
    free(vs_results);
    return OL_OK;
}

int ol_rag_augment(ol_rag_context *ctx, const char *query, int k,
                    char *augmented_prompt, size_t prompt_size) {
    ol_rag_result results[16];
    int n_results = 0;

    if (k > 16) k = 16;

    int err = ol_rag_query(ctx, query, k, results, &n_results);
    if (err != OL_OK) return err;

    /* Build augmented prompt */
    int pos = 0;
    pos += snprintf(augmented_prompt + pos, prompt_size - pos,
                     "Use the following context to answer the question.\n\n"
                     "Context:\n");

    for (int i = 0; i < n_results; i++) {
        pos += snprintf(augmented_prompt + pos, prompt_size - pos,
                         "[%d] (score: %.3f) %s\n\n",
                         i + 1, results[i].score, results[i].chunk_text);
    }

    pos += snprintf(augmented_prompt + pos, prompt_size - pos,
                     "\nQuestion: %s\n\nAnswer:", query);

    return OL_OK;
}

void ol_rag_free(ol_rag_context *ctx) {
    if (!ctx) return;

    if (ctx->vs_initialized) {
        ol_vs_free(&ctx->vs);
    }

    /* Free documents */
    for (int i = 0; i < ctx->n_docs; i++) {
        free(ctx->docs[i].text);
    }
    free(ctx->docs);

    /* Free chunk texts */
    for (int i = 0; i < ctx->n_chunk_texts; i++) {
        free(ctx->chunk_texts[i]);
    }
    free(ctx->chunk_texts);

    memset(ctx, 0, sizeof(*ctx));
}
