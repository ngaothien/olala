/*
 * chunker.h — Text Document Chunker
 *
 * Splits documents into overlapping chunks for embedding.
 */

#ifndef OL_CHUNKER_H
#define OL_CHUNKER_H

#include <stddef.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef struct ol_text_chunk {
    const char *text;      /* Pointer into original document (not owned) */
    size_t      length;    /* Length of chunk text                        */
    size_t      offset;    /* Byte offset in original document            */
    int         index;     /* Chunk index                                 */
} ol_text_chunk;

/**
 * Split text into chunks with overlap.
 *
 * @param text        Input text
 * @param text_len    Length of input text
 * @param chunk_size  Target chunk size in characters
 * @param overlap     Overlap between consecutive chunks
 * @param chunks_out  Output array (caller must free)
 * @param n_chunks    Number of chunks produced
 * @return OL_OK or error
 */
int ol_chunk_text(const char *text, size_t text_len,
                   int chunk_size, int overlap,
                   ol_text_chunk **chunks_out, int *n_chunks);

/**
 * Free a chunks array (frees the array and strdup'd text within).
 * Note: the chunks returned by ol_chunk_text point into the original text,
 * so this just frees the array itself.
 */
void ol_chunks_free(ol_text_chunk *chunks, int n_chunks);

#ifdef __cplusplus
}
#endif

#endif /* OL_CHUNKER_H */
