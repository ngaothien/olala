/*
 * chunker.c — Text Document Chunker Implementation
 *
 * Splits text at sentence boundaries with configurable size and overlap.
 */

#include "rag/chunker.h"
#include "olala.h"

#include <stdlib.h>
#include <string.h>

/* Find the nearest sentence boundary (. ! ? \n\n) before 'pos' */
static size_t find_sentence_boundary(const char *text, size_t start, size_t end) {
    /* Search backwards from end for sentence terminators */
    for (size_t i = end; i > start; i--) {
        char c = text[i];
        if (c == '.' || c == '!' || c == '?') {
            /* Check if followed by space or end of text */
            if (i + 1 >= end || text[i + 1] == ' ' || text[i + 1] == '\n') {
                return i + 1;
            }
        }
        /* Paragraph boundary */
        if (c == '\n' && i > 0 && text[i - 1] == '\n') {
            return i + 1;
        }
    }
    /* No sentence boundary found — use hard boundary */
    return end;
}

int ol_chunk_text(const char *text, size_t text_len,
                   int chunk_size, int overlap,
                   ol_text_chunk **chunks_out, int *n_chunks) {
    if (!text || text_len == 0 || chunk_size <= 0) {
        *chunks_out = NULL;
        *n_chunks   = 0;
        return OL_OK;
    }

    if (overlap < 0) overlap = 0;
    if (overlap >= chunk_size) overlap = chunk_size / 4;

    /* Estimate max chunks */
    int step = chunk_size - overlap;
    if (step <= 0) step = 1;
    int max_chunks = (int)(text_len / step) + 2;

    ol_text_chunk *chunks = (ol_text_chunk *)calloc(max_chunks, sizeof(ol_text_chunk));
    if (!chunks) return OL_ERR_OUT_OF_MEMORY;

    int count  = 0;
    size_t pos = 0;

    while (pos < text_len && count < max_chunks) {
        size_t end = pos + chunk_size;
        if (end > text_len) end = text_len;

        /* Try to split at sentence boundary */
        size_t split = end;
        if (end < text_len) {
            split = find_sentence_boundary(text, pos, end);
            if (split <= pos) split = end; /* Fallback to hard split */
        }

        chunks[count].text   = text + pos;
        chunks[count].length = split - pos;
        chunks[count].offset = pos;
        chunks[count].index  = count;
        count++;

        /* Advance with overlap */
        if (split >= text_len) break;
        pos = split > (size_t)overlap ? split - overlap : 0;
        if (pos <= chunks[count - 1].offset && count > 1) {
            pos = split; /* Avoid infinite loop */
        }
    }

    *chunks_out = chunks;
    *n_chunks   = count;
    return OL_OK;
}

void ol_chunks_free(ol_text_chunk *chunks, int n_chunks) {
    (void)n_chunks;
    free(chunks);
}
