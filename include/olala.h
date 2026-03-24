/*
 * olala.h — Olala Public API
 *
 * Copyright (c) 2026 Olala Contributors
 * Licensed under the MIT License
 */

#ifndef OLALA_H
#define OLALA_H

#include <stddef.h>
#include <stdbool.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/* ============================================================================
 * Version
 * ========================================================================= */

#ifndef OLALA_VERSION
#define OLALA_VERSION "0.1.0"
#endif

#define OLALA_VERSION_MAJOR 0
#define OLALA_VERSION_MINOR 1
#define OLALA_VERSION_PATCH 0

/* ============================================================================
 * Error Codes
 * ========================================================================= */

typedef enum ol_error {
    OL_OK                    = 0,

    /* General (1-99) */
    OL_ERR_INVALID_PARAM     = 1,
    OL_ERR_OUT_OF_MEMORY     = 2,
    OL_ERR_IO                = 3,
    OL_ERR_NOT_FOUND         = 4,
    OL_ERR_TIMEOUT           = 5,
    OL_ERR_NOT_SUPPORTED     = 6,
    OL_ERR_ALREADY_EXISTS    = 7,

    /* CLI (100-199) */
    OL_ERR_UNKNOWN_CMD       = 100,
    OL_ERR_MISSING_ARG       = 101,
    OL_ERR_INVALID_ARG       = 102,

    /* API/HTTP (200-299) */
    OL_ERR_BIND_FAILED       = 200,
    OL_ERR_ACCEPT_FAILED     = 201,
    OL_ERR_INVALID_HTTP      = 202,
    OL_ERR_BODY_TOO_LARGE    = 203,

    /* Backend (300-399) */
    OL_ERR_MODEL_LOAD        = 300,
    OL_ERR_MODEL_INVALID     = 301,
    OL_ERR_INFERENCE         = 302,
    OL_ERR_CONTEXT_EXCEEDED  = 303,
    OL_ERR_ALL_SLOTS_BUSY    = 304,
    OL_ERR_LORA_LOAD         = 305,

    /* Registry (400-499) */
    OL_ERR_DOWNLOAD          = 400,
    OL_ERR_CHECKSUM          = 401,
    OL_ERR_NETWORK           = 402,
    OL_ERR_MODEL_EXISTS      = 403,

    /* RAG (500-599) */
    OL_ERR_INDEX_NOT_FOUND   = 500,
    OL_ERR_CHUNK_TOO_LARGE   = 501,
    OL_ERR_EMBEDDING_FAILED  = 502,
    OL_ERR_INDEX_CORRUPT     = 503,

    /* Memory (600-699) */
    OL_ERR_OOM               = 600,
    OL_ERR_MMAP_FAILED       = 601,
} ol_error;

const char *ol_error_message(ol_error err);
void        ol_set_error_detail(const char *fmt, ...);
const char *ol_get_error_detail(void);

/* ============================================================================
 * Forward declarations (opaque types)
 * ========================================================================= */

typedef struct olala_ctx     olala_ctx;
typedef struct olala_backend olala_backend;

/* ============================================================================
 * Callback types
 * ========================================================================= */

/** Called for each generated token during inference */
typedef bool (*olala_token_callback)(const char *token_text,
                                     int         token_id,
                                     void       *userdata);

/* ============================================================================
 * Model parameters
 * ========================================================================= */

typedef struct olala_model_params {
    int     n_ctx;              /* Context window size (default: 2048)       */
    int     n_gpu_layers;       /* GPU layers, -1=auto, 0=CPU (default: -1) */
    int     n_threads;          /* CPU threads, 0=auto (default: 0)         */
    bool    use_mmap;           /* Memory-map model file (default: true)    */
    bool    use_mlock;          /* Lock model in RAM (default: false)       */
    int     n_batch;            /* Prompt processing batch (default: 512)   */
    bool    flash_attn;         /* Flash attention (default: false)         */
} olala_model_params;

olala_model_params olala_model_params_default(void);

/* ============================================================================
 * Generation parameters
 * ========================================================================= */

typedef struct olala_generate_params {
    const char    *prompt;           /* Input prompt text                    */
    int            max_tokens;       /* Max tokens to generate (default: 2048) */
    float          temperature;      /* Sampling temperature (default: 0.7) */
    float          top_p;            /* Nucleus sampling (default: 0.9)     */
    int            top_k;            /* Top-k sampling (default: 40)        */
    float          repeat_penalty;   /* Repetition penalty (default: 1.1)   */
    const char   **stop;             /* Stop sequences (NULL-terminated)    */
    int            seed;             /* RNG seed, -1=random (default: -1)   */
    const char    *grammar;          /* GBNF grammar for constrained gen    */
    /* Vision */
    const unsigned char *image_data; /* Image bytes (NULL if text-only)     */
    size_t         image_size;       /* Image size in bytes                 */
} olala_generate_params;

olala_generate_params olala_generate_params_default(void);

/* ============================================================================
 * Model info
 * ========================================================================= */

typedef struct olala_model_info {
    char    name[128];
    char    arch[64];
    int64_t n_params;
    int     n_ctx_train;
    int     n_embd;
    int     n_layers;
    int     n_heads;
    char    quantization[16];
    size_t  size_bytes;
    bool    supports_vision;
    bool    supports_embedding;
} olala_model_info;

/* ============================================================================
 * Context lifecycle
 * ========================================================================= */

olala_ctx *olala_init(void);
void       olala_free(olala_ctx *ctx);

#ifdef __cplusplus
}
#endif

#endif /* OLALA_H */
