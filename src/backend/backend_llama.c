/*
 * backend_llama.c — llama.cpp Backend Implementation
 *
 * Wraps llama.cpp as a pluggable olala_backend.
 */

#include "backend/backend.h"
#include "core/log.h"

/* llama.cpp headers */
#include "llama.h"
#include "mtmd.h"

#include <stdlib.h>
#include <string.h>
#include <stdio.h>
#include <math.h>

/* Private state for the llama backend */
typedef struct {
    int initialized;
} llama_backend_state;

/* Per-model state */
#define OL_MAX_LORA 8

typedef struct {
    struct llama_model   *model;
    struct llama_context *ctx;
    const struct llama_vocab *vocab;
    olala_model_params    params;

    /* LoRA adapters */
    struct llama_adapter_lora *lora_adapters[OL_MAX_LORA];
    char   lora_paths[OL_MAX_LORA][512];
    float  lora_scales[OL_MAX_LORA];
    int    n_lora;

    /* Vision / Multimodal */
    mtmd_context *mtmd_ctx;     /* NULL if no mmproj loaded */
} llama_model_handle;

/* ---- Lifecycle ---- */

static int be_llama_init(olala_backend *self) {
    llama_backend_state *state = (llama_backend_state *)self->priv;
    llama_backend_init();
    state->initialized = 1;
    return OL_OK;
}

static void be_llama_shutdown(olala_backend *self) {
    llama_backend_state *state = (llama_backend_state *)self->priv;
    if (state->initialized) {
        llama_backend_free();
        state->initialized = 0;
    }
}

/* ---- Model management ---- */

static void *be_llama_load_model(olala_backend *self,
                                  const char *path,
                                  const olala_model_params *params) {
    (void)self;

    struct llama_model_params mparams = llama_model_default_params();
    if (params) {
        mparams.n_gpu_layers = params->n_gpu_layers;
        mparams.use_mmap     = params->use_mmap;
        mparams.use_mlock    = params->use_mlock;
    }

    struct llama_model *model = llama_model_load_from_file(path, mparams);
    if (!model) {
        ol_set_error_detail("llama_model_load_from_file failed for '%s'", path);
        return NULL;
    }

    struct llama_context_params cparams = llama_context_default_params();
    if (params) {
        cparams.n_ctx       = params->n_ctx > 0 ? (uint32_t)params->n_ctx : 2048;
        cparams.n_threads   = params->n_threads > 0 ? params->n_threads : 4;
        cparams.n_batch     = params->n_batch > 0 ? (uint32_t)params->n_batch : 512;
    }

    struct llama_context *ctx = llama_init_from_model(model, cparams);
    if (!ctx) {
        llama_model_free(model);
        ol_set_error_detail("llama_init_from_model failed");
        return NULL;
    }

    llama_model_handle *handle = (llama_model_handle *)calloc(1, sizeof(*handle));
    if (!handle) {
        llama_free(ctx);
        llama_model_free(model);
        ol_set_error_detail("Out of memory allocating model handle");
        return NULL;
    }
    handle->model  = model;
    handle->ctx    = ctx;
    handle->vocab  = llama_model_get_vocab(model);
    if (params) handle->params = *params;

    return handle;
}

static void be_llama_unload_model(olala_backend *self, void *model_handle) {
    (void)self;
    llama_model_handle *h = (llama_model_handle *)model_handle;
    if (!h) return;

    /* Free LoRA adapters */
    for (int i = 0; i < h->n_lora; i++) {
        if (h->lora_adapters[i]) {
            llama_adapter_lora_free(h->lora_adapters[i]);
            h->lora_adapters[i] = NULL;
        }
    }
    h->n_lora = 0;

    /* Free vision/multimodal context */
    if (h->mtmd_ctx) {
        mtmd_free(h->mtmd_ctx);
        h->mtmd_ctx = NULL;
    }

    if (h->ctx)   llama_free(h->ctx);
    if (h->model) llama_model_free(h->model);
    free(h);
}

/* ---- Helper: add token to batch ---- */
static void batch_add_token(struct llama_batch *batch, llama_token id,
                             llama_pos pos, llama_seq_id seq_id, bool logits) {
    int32_t i = batch->n_tokens;
    batch->token[i]    = id;
    batch->pos[i]      = pos;
    batch->n_seq_id[i] = 1;
    batch->seq_id[i][0] = seq_id;
    batch->logits[i]   = logits ? 1 : 0;
    batch->n_tokens++;
}

static void batch_clear(struct llama_batch *batch) {
    batch->n_tokens = 0;
}

/* ---- Inference ---- */

static int be_llama_generate(olala_backend *self,
                              void *model_handle,
                              const olala_generate_params *params,
                              olala_token_callback cb,
                              void *cb_userdata) {
    (void)self;
    llama_model_handle *h = (llama_model_handle *)model_handle;
    if (!h || !params || !params->prompt) return OL_ERR_INVALID_PARAM;

    const struct llama_vocab *vocab = h->vocab;
    struct llama_context *ctx = h->ctx;

    /* Tokenize prompt */
    int n_prompt_max = (int)strlen(params->prompt) + 256;
    llama_token *tokens = (llama_token *)malloc(n_prompt_max * sizeof(llama_token));
    if (!tokens) return OL_ERR_OUT_OF_MEMORY;

    int32_t n_tokens = llama_tokenize(vocab, params->prompt,
                                       (int32_t)strlen(params->prompt),
                                       tokens, n_prompt_max, true, true);
    if (n_tokens < 0) {
        free(tokens);
        ol_set_error_detail("Tokenization failed");
        return OL_ERR_INFERENCE;
    }

    /* Check context size */
    uint32_t n_ctx = llama_n_ctx(ctx);
    if ((uint32_t)n_tokens > n_ctx) {
        free(tokens);
        ol_set_error_detail("Prompt too long (%d tokens > %u ctx)", n_tokens, n_ctx);
        return OL_ERR_CONTEXT_EXCEEDED;
    }

    /* Clear KV cache */
    llama_memory_clear(llama_get_memory(ctx), true);

    /* Process prompt in batch */
    int32_t n_batch = h->params.n_batch > 0 ? h->params.n_batch : 512;
    struct llama_batch batch = llama_batch_init(n_batch, 0, 1);

    /* Evaluate prompt */
    for (int32_t i = 0; i < n_tokens; i++) {
        batch_add_token(&batch, tokens[i], i, 0, i == n_tokens - 1);
    }

    if (llama_decode(ctx, batch) != 0) {
        llama_batch_free(batch);
        free(tokens);
        ol_set_error_detail("Prompt decode failed");
        return OL_ERR_INFERENCE;
    }

    /* Setup sampler */
    struct llama_sampler *smpl = llama_sampler_chain_init(
        llama_sampler_chain_default_params());

    /* Grammar-constrained generation */
    if (params->grammar && params->grammar[0] != '\0') {
        llama_sampler_chain_add(smpl,
            llama_sampler_init_grammar(vocab, params->grammar, "root"));
    }

    if (params->temperature > 0.0f) {
        llama_sampler_chain_add(smpl,
            llama_sampler_init_top_k(params->top_k > 0 ? params->top_k : 40));
        llama_sampler_chain_add(smpl,
            llama_sampler_init_top_p(params->top_p > 0.0f ? params->top_p : 0.9f, 1));
        llama_sampler_chain_add(smpl,
            llama_sampler_init_temp(params->temperature));
        llama_sampler_chain_add(smpl,
            llama_sampler_init_dist(params->seed >= 0 ? (uint32_t)params->seed : 42));
    } else {
        llama_sampler_chain_add(smpl, llama_sampler_init_greedy());
    }

    /* Generate tokens */
    int max_tokens = params->max_tokens > 0 ? params->max_tokens : 2048;
    int n_cur = n_tokens;
    char token_buf[256];

    for (int i = 0; i < max_tokens; i++) {
        llama_token new_token = llama_sampler_sample(smpl, ctx, -1);

        /* Check EOS */
        if (llama_vocab_is_eog(vocab, new_token)) break;

        /* Convert token to text */
        int32_t n = llama_token_to_piece(vocab, new_token, token_buf,
                                          (int32_t)(sizeof(token_buf) - 1), 0, true);
        if (n > 0) {
            token_buf[n] = '\0';
            if (cb && !cb(token_buf, new_token, cb_userdata)) break;
        }

        /* Decode next */
        batch_clear(&batch);
        batch_add_token(&batch, new_token, n_cur, 0, true);
        n_cur++;

        if (llama_decode(ctx, batch) != 0) {
            ol_set_error_detail("Decode failed at token %d", i);
            break;
        }
    }

    llama_sampler_free(smpl);
    llama_batch_free(batch);
    free(tokens);

    return OL_OK;
}

/* ---- Embeddings ---- */

static void normalize_vec(float *vec, int n) {
    float sum = 0.0f;
    for (int i = 0; i < n; i++) sum += vec[i] * vec[i];
    float norm = sqrtf(sum);
    if (norm > 0.0f) {
        for (int i = 0; i < n; i++) vec[i] /= norm;
    }
}

static int be_llama_embed(olala_backend *self,
                           void *model_handle,
                           const char **texts,
                           int n_texts,
                           float **out_embeddings,
                           int *out_n_dims) {
    (void)self;
    llama_model_handle *h = (llama_model_handle *)model_handle;
    if (!h || !texts || n_texts <= 0 || !out_embeddings || !out_n_dims)
        return OL_ERR_INVALID_PARAM;

    struct llama_context *ctx = h->ctx;
    const struct llama_vocab *vocab = h->vocab;
    int n_embd = llama_model_n_embd(h->model);

    *out_n_dims = n_embd;

    /* Allocate output: n_texts * n_embd floats */
    float *output = (float *)calloc((size_t)n_texts * n_embd, sizeof(float));
    if (!output) return OL_ERR_OUT_OF_MEMORY;

    /* Enable embedding mode */
    llama_set_embeddings(ctx, true);
    llama_set_causal_attn(ctx, false);

    int32_t n_batch = h->params.n_batch > 0 ? h->params.n_batch : 512;

    for (int t = 0; t < n_texts; t++) {
        const char *text = texts[t];
        if (!text) { text = ""; }

        int text_len = (int)strlen(text);
        int n_prompt_max = text_len + 256;
        llama_token *tokens = (llama_token *)malloc(n_prompt_max * sizeof(llama_token));
        if (!tokens) {
            free(output);
            llama_set_embeddings(ctx, false);
            llama_set_causal_attn(ctx, true);
            return OL_ERR_OUT_OF_MEMORY;
        }

        int32_t n_tokens = llama_tokenize(vocab, text, text_len,
                                           tokens, n_prompt_max, true, true);
        if (n_tokens < 0) {
            free(tokens);
            free(output);
            llama_set_embeddings(ctx, false);
            llama_set_causal_attn(ctx, true);
            ol_set_error_detail("Tokenization failed for text %d", t);
            return OL_ERR_EMBEDDING_FAILED;
        }

        /* Clear KV cache */
        llama_memory_clear(llama_get_memory(ctx), true);

        /* Build batch — mark all tokens for output (embeddings) */
        struct llama_batch batch = llama_batch_init(n_batch > n_tokens ? n_batch : n_tokens, 0, 1);
        batch_clear(&batch);

        for (int32_t i = 0; i < n_tokens; i++) {
            batch_add_token(&batch, tokens[i], i, 0, true);
        }

        free(tokens);

        /* Decode */
        if (llama_decode(ctx, batch) != 0) {
            llama_batch_free(batch);
            free(output);
            llama_set_embeddings(ctx, false);
            llama_set_causal_attn(ctx, true);
            ol_set_error_detail("Embedding decode failed for text %d", t);
            return OL_ERR_EMBEDDING_FAILED;
        }

        /* Extract embeddings */
        float *emb = NULL;
        enum llama_pooling_type ptype = llama_pooling_type(ctx);

        if (ptype == LLAMA_POOLING_TYPE_NONE) {
            /* No pooling: use last token embedding */
            emb = llama_get_embeddings_ith(ctx, n_tokens - 1);
        } else {
            /* Pooled (mean/cls/last): use sequence embedding */
            emb = llama_get_embeddings_seq(ctx, 0);
        }

        if (!emb) {
            /* Fallback: try ith with -1 (last output) */
            emb = llama_get_embeddings_ith(ctx, -1);
        }

        if (!emb) {
            llama_batch_free(batch);
            free(output);
            llama_set_embeddings(ctx, false);
            llama_set_causal_attn(ctx, true);
            ol_set_error_detail("Failed to get embeddings for text %d", t);
            return OL_ERR_EMBEDDING_FAILED;
        }

        /* Copy and normalize */
        memcpy(output + (size_t)t * n_embd, emb, n_embd * sizeof(float));
        normalize_vec(output + (size_t)t * n_embd, n_embd);

        llama_batch_free(batch);
    }

    /* Restore generation mode */
    llama_set_embeddings(ctx, false);
    llama_set_causal_attn(ctx, true);

    *out_embeddings = output;
    return OL_OK;
}

/* ---- LoRA ---- */

/* Helper: re-apply all active LoRA adapters to context */
static int lora_sync_to_ctx(llama_model_handle *h) {
    if (h->n_lora == 0) {
        /* Clear all adapters */
        llama_set_adapters_lora(h->ctx, NULL, 0, NULL);
        return OL_OK;
    }

    struct llama_adapter_lora *ptrs[OL_MAX_LORA];
    float scales[OL_MAX_LORA];
    for (int i = 0; i < h->n_lora; i++) {
        ptrs[i]   = h->lora_adapters[i];
        scales[i] = h->lora_scales[i];
    }

    int32_t ret = llama_set_adapters_lora(h->ctx, ptrs, h->n_lora, scales);
    if (ret != 0) {
        ol_set_error_detail("Failed to set LoRA adapters on context");
        return OL_ERR_LORA_LOAD;
    }
    return OL_OK;
}

static int be_llama_apply_lora(olala_backend *self, void *model_handle,
                                const char *lora_path, float scale) {
    (void)self;
    llama_model_handle *h = (llama_model_handle *)model_handle;
    if (!h || !lora_path) return OL_ERR_INVALID_PARAM;

    /* Check if already applied */
    for (int i = 0; i < h->n_lora; i++) {
        if (strcmp(h->lora_paths[i], lora_path) == 0) {
            /* Update scale */
            h->lora_scales[i] = scale;
            return lora_sync_to_ctx(h);
        }
    }

    if (h->n_lora >= OL_MAX_LORA) {
        ol_set_error_detail("Maximum %d LoRA adapters reached", OL_MAX_LORA);
        return OL_ERR_OUT_OF_MEMORY;
    }

    /* Load LoRA adapter */
    struct llama_adapter_lora *adapter = llama_adapter_lora_init(h->model, lora_path);
    if (!adapter) {
        ol_set_error_detail("Failed to load LoRA adapter: %s", lora_path);
        return OL_ERR_LORA_LOAD;
    }

    /* Store */
    int idx = h->n_lora;
    h->lora_adapters[idx] = adapter;
    strncpy(h->lora_paths[idx], lora_path, sizeof(h->lora_paths[idx]) - 1);
    h->lora_scales[idx] = scale;
    h->n_lora++;

    /* Apply to context */
    return lora_sync_to_ctx(h);
}

static int be_llama_remove_lora(olala_backend *self, void *model_handle,
                                 const char *lora_path) {
    (void)self;
    llama_model_handle *h = (llama_model_handle *)model_handle;
    if (!h || !lora_path) return OL_ERR_INVALID_PARAM;

    /* Find adapter */
    int found = -1;
    for (int i = 0; i < h->n_lora; i++) {
        if (strcmp(h->lora_paths[i], lora_path) == 0) {
            found = i;
            break;
        }
    }

    if (found < 0) {
        ol_set_error_detail("LoRA adapter not found: %s", lora_path);
        return OL_ERR_NOT_FOUND;
    }

    /* Free the adapter */
    llama_adapter_lora_free(h->lora_adapters[found]);

    /* Compact array */
    for (int i = found; i < h->n_lora - 1; i++) {
        h->lora_adapters[i] = h->lora_adapters[i + 1];
        memcpy(h->lora_paths[i], h->lora_paths[i + 1], sizeof(h->lora_paths[i]));
        h->lora_scales[i] = h->lora_scales[i + 1];
    }
    h->n_lora--;

    /* Clear last slot */
    h->lora_adapters[h->n_lora] = NULL;
    memset(h->lora_paths[h->n_lora], 0, sizeof(h->lora_paths[h->n_lora]));
    h->lora_scales[h->n_lora] = 0.0f;

    /* Re-sync remaining adapters */
    return lora_sync_to_ctx(h);
}

/* ---- Model Info ---- */

static int be_llama_get_model_info(olala_backend *self,
                                    void *model_handle,
                                    olala_model_info *out) {
    (void)self;
    llama_model_handle *h = (llama_model_handle *)model_handle;
    if (!h || !out) return OL_ERR_INVALID_PARAM;

    memset(out, 0, sizeof(*out));

    /* Get description */
    char desc[256];
    llama_model_desc(h->model, desc, sizeof(desc));
    strncpy(out->name, desc, sizeof(out->name) - 1);

    /* Architecture from description */
    strncpy(out->arch, "llama", sizeof(out->arch) - 1);

    /* Params */
    out->n_params    = (int64_t)llama_model_n_params(h->model);
    out->n_ctx_train = llama_model_n_ctx_train(h->model);
    out->n_embd      = llama_model_n_embd(h->model);
    out->n_layers    = llama_model_n_layer(h->model);
    out->n_heads     = llama_model_n_head(h->model);
    out->size_bytes  = llama_model_size(h->model);

    /* Quantization from description */
    const char *q = strstr(desc, "Q");
    if (!q) q = strstr(desc, "F");
    if (q) {
        strncpy(out->quantization, q, sizeof(out->quantization) - 1);
        char *sp = strchr(out->quantization, ' ');
        if (sp) *sp = '\0';
    }

    out->supports_vision    = (h->mtmd_ctx != NULL);
    out->supports_embedding = true;

    return OL_OK;
}

/* ---- Vision init ---- */

static int be_llama_init_vision(olala_backend *self, void *model_handle,
                                 const char *mmproj_path) {
    (void)self;
    llama_model_handle *h = (llama_model_handle *)model_handle;
    if (!h || !mmproj_path) return OL_ERR_INVALID_PARAM;

    struct mtmd_context_params mparams = mtmd_context_params_default();
    mparams.use_gpu = true;
    mparams.n_threads = h->params.n_threads > 0 ? h->params.n_threads : 4;

    h->mtmd_ctx = mtmd_init_from_file(mmproj_path, h->model, mparams);
    if (!h->mtmd_ctx) {
        ol_set_error_detail("Failed to load vision projector: %s", mmproj_path);
        return OL_ERR_LORA_LOAD;
    }

    return OL_OK;
}

/* ---- Model Size ---- */

static int be_llama_get_model_size(olala_backend *self, void *model_handle,
                                    size_t *ram_bytes, size_t *vram_bytes) {
    (void)self;
    llama_model_handle *h = (llama_model_handle *)model_handle;
    if (!h || !h->model) return OL_ERR_INVALID_PARAM;

    /* Model file size (weights) */
    size_t model_size = llama_model_size(h->model);

    /* Estimate context memory: roughly n_ctx * n_embd * 2 * sizeof(float) for KV cache */
    size_t ctx_size = 0;
    if (h->ctx) {
        uint32_t n_ctx = llama_n_ctx(h->ctx);
        int n_embd = llama_model_n_embd(h->model);
        int n_layer = llama_model_n_layer(h->model);
        /* KV cache: 2 (K+V) * n_layer * n_ctx * n_embd * sizeof(float16) */
        ctx_size = (size_t)2 * n_layer * n_ctx * n_embd * sizeof(uint16_t);
    }

    /*
     * If GPU layers are used, model weights go to VRAM.
     * Otherwise, everything is in RAM (with mmap, only touched pages count).
     */
    int n_gpu = h->params.n_gpu_layers;
    int n_layer = llama_model_n_layer(h->model);

    if (n_gpu < 0 || n_gpu >= n_layer) {
        /* Fully offloaded to GPU */
        if (ram_bytes)  *ram_bytes  = ctx_size / 4; /* Small CPU-side overhead */
        if (vram_bytes) *vram_bytes = model_size + ctx_size;
    } else if (n_gpu == 0) {
        /* CPU only */
        if (ram_bytes)  *ram_bytes  = model_size + ctx_size;
        if (vram_bytes) *vram_bytes = 0;
    } else {
        /* Partial offload: proportional split */
        float gpu_frac = (float)n_gpu / (float)n_layer;
        if (ram_bytes)  *ram_bytes  = (size_t)((1.0f - gpu_frac) * model_size) + ctx_size / 2;
        if (vram_bytes) *vram_bytes = (size_t)(gpu_frac * model_size) + ctx_size / 2;
    }

    return OL_OK;
}

/* ---- Factory ---- */

olala_backend *olala_backend_llama_create(void) {
    olala_backend *be = (olala_backend *)calloc(1, sizeof(olala_backend));
    if (!be) return NULL;

    llama_backend_state *state = (llama_backend_state *)calloc(1, sizeof(*state));
    if (!state) { free(be); return NULL; }

    be->name     = "llama";
    be->version  = "1.0";
    be->priv     = state;

    be->init           = be_llama_init;
    be->shutdown       = be_llama_shutdown;
    be->load_model     = be_llama_load_model;
    be->unload_model   = be_llama_unload_model;
    be->generate       = be_llama_generate;
    be->embed          = be_llama_embed;
    be->apply_lora     = be_llama_apply_lora;
    be->remove_lora    = be_llama_remove_lora;
    be->init_vision    = be_llama_init_vision;
    be->get_model_info = be_llama_get_model_info;
    be->get_model_size = be_llama_get_model_size;

    return be;
}

void olala_backend_llama_destroy(olala_backend *be) {
    if (!be) return;
    free(be->priv);
    free(be);
}
