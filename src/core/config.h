/*
 * config.h — Configuration Manager
 */

#ifndef OL_CONFIG_H
#define OL_CONFIG_H

#include <stdbool.h>
#include <stddef.h>

#ifdef __cplusplus
extern "C" {
#endif

#define OL_DEFAULT_PORT        11434
#define OL_DEFAULT_HOST        "127.0.0.1"
#define OL_DEFAULT_CTX         2048
#define OL_DEFAULT_THREADS     0       /* 0 = auto */
#define OL_DEFAULT_GPU_LAYERS  (-1)    /* -1 = auto */
#define OL_DEFAULT_TEMP        0.7f
#define OL_DEFAULT_TOP_P       0.9f
#define OL_DEFAULT_TOP_K       40
#define OL_DEFAULT_BATCH       512
#define OL_DEFAULT_MAX_TOKENS  2048
#define OL_DEFAULT_MAX_CONN    256

typedef struct ol_config {
    /* General */
    char    models_dir[512];
    char    log_file[512];
    char    log_level_str[16];
    int     log_level;

    /* Server */
    char    host[64];
    int     port;
    int     max_connections;
    int     request_timeout_ms;

    /* Inference defaults */
    int     default_ctx;
    int     default_threads;
    int     default_gpu_layers;
    float   default_temp;
    float   default_top_p;
    int     default_top_k;
    int     default_batch;
    int     default_max_tokens;

    /* Memory */
    size_t  max_ram_bytes;
    size_t  max_vram_bytes;

    /* Registry */
    char    hf_mirror[256];
    char    marketplace_url[256];
} ol_config;

/** Initialize config with defaults */
void ol_config_defaults(ol_config *cfg);

/** Load config from file. Returns OL_OK or error. */
int  ol_config_load(ol_config *cfg, const char *filepath);

/** Get the default config directory (~/.olala) */
const char *ol_config_dir(void);

/** Ensure data directories exist */
int  ol_config_ensure_dirs(const ol_config *cfg);

#ifdef __cplusplus
}
#endif

#endif /* OL_CONFIG_H */
