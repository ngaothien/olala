/*
 * rag.h — RAG Pipeline Orchestration
 *
 * Retrieval-Augmented Generation: ingest documents, query with context.
 */

#ifndef OL_RAG_H
#define OL_RAG_H

#include "olala.h"
#include "rag/vector_store.h"
#include "rag/chunker.h"
#include "core/model_manager.h"

#ifdef __cplusplus
extern "C" {
#endif

#define OL_RAG_MAX_CHUNKS 4096

typedef struct ol_rag_doc {
    char    id[128];
    char   *text;             /* Owned copy of document text */
    int     n_chunks;
} ol_rag_doc;

typedef struct ol_rag_context {
    ol_model_manager *mm;
    char              model_id[64];

    /* Vector index */
    ol_vector_store   vs;
    int               vs_initialized;

    /* Document storage */
    ol_rag_doc       *docs;
    int               n_docs;
    int               docs_cap;

    /* Chunk texts (owned copies for retrieval) */
    char            **chunk_texts;
    int               n_chunk_texts;
    int               chunk_texts_cap;

    /* Config */
    int               chunk_size;
    int               chunk_overlap;
} ol_rag_context;

/** Create RAG context tied to a model */
int  ol_rag_create(ol_rag_context *ctx, ol_model_manager *mm,
                    const char *model_id, int n_dims);

/** Ingest a document: chunk → embed → store */
int  ol_rag_ingest(ol_rag_context *ctx, const char *text, const char *doc_id);

/** Query: embed query → kNN search → return relevant chunks */
typedef struct ol_rag_result {
    char    chunk_text[2048];
    char    doc_id[128];
    float   score;
} ol_rag_result;

int  ol_rag_query(ol_rag_context *ctx, const char *query, int k,
                   ol_rag_result *results, int *n_results);

/** Build augmented prompt: query + retrieved context */
int  ol_rag_augment(ol_rag_context *ctx, const char *query, int k,
                     char *augmented_prompt, size_t prompt_size);

/** Free RAG context */
void ol_rag_free(ol_rag_context *ctx);

#ifdef __cplusplus
}
#endif

#endif /* OL_RAG_H */
