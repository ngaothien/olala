/*
 * backend.h — Pluggable Backend Interface
 */

#ifndef OL_BACKEND_H
#define OL_BACKEND_H

#include "olala.h"

#ifdef __cplusplus
extern "C" {
#endif

/* ============================================================================
 * Backend interface — function pointer table
 * ========================================================================= */

struct olala_backend {
    const char *name;       /* "llama", "custom", etc. */
    const char *version;
    void       *priv;       /* Backend-private state   */

    /* Lifecycle */
    int   (*init)(olala_backend *self);
    void  (*shutdown)(olala_backend *self);

    /* Model management */
    void *(*load_model)(olala_backend *self,
                        const char *path,
                        const olala_model_params *params);
    void  (*unload_model)(olala_backend *self, void *model);

    /* Inference */
    int   (*generate)(olala_backend *self,
                      void *model,
                      const olala_generate_params *params,
                      olala_token_callback cb,
                      void *cb_userdata);

    /* Embeddings */
    int   (*embed)(olala_backend *self,
                   void *model,
                   const char **texts,
                   int n_texts,
                   float **out_embeddings,
                   int *out_n_dims);

    /* LoRA */
    int   (*apply_lora)(olala_backend *self,
                        void *model,
                        const char *lora_path,
                        float scale);
    int   (*remove_lora)(olala_backend *self,
                         void *model,
                         const char *lora_path);

    /* Vision / Multimodal */
    int   (*init_vision)(olala_backend *self,
                         void *model,
                         const char *mmproj_path);

    /* Info */
    int   (*get_model_info)(olala_backend *self,
                            void *model,
                            olala_model_info *out);

    /** Query model memory usage. Returns OL_OK on success. */
    int   (*get_model_size)(olala_backend *self,
                            void *model,
                            size_t *ram_bytes,
                            size_t *vram_bytes);
};

/* Factory: create the default llama.cpp backend */
olala_backend *olala_backend_llama_create(void);
void           olala_backend_llama_destroy(olala_backend *be);

#ifdef __cplusplus
}
#endif

#endif /* OL_BACKEND_H */
