/*
 * main.c — Olala Entry Point
 */

#include "olala.h"
#include "cli/cli.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdarg.h>

/* ============================================================================
 * Error utilities (defined in olala.h)
 * ========================================================================= */

static _Thread_local char g_error_detail[512] = {0};

static const char *error_messages[] = {
    [OL_OK]                   = "Success",
    [OL_ERR_INVALID_PARAM]    = "Invalid parameter",
    [OL_ERR_OUT_OF_MEMORY]    = "Out of memory",
    [OL_ERR_IO]               = "I/O error",
    [OL_ERR_NOT_FOUND]        = "Not found",
    [OL_ERR_TIMEOUT]          = "Timeout",
    [OL_ERR_NOT_SUPPORTED]    = "Not supported",
    [OL_ERR_ALREADY_EXISTS]   = "Already exists",
};

const char *ol_error_message(ol_error err) {
    if (err >= 0 && err <= OL_ERR_ALREADY_EXISTS && error_messages[err])
        return error_messages[err];

    switch (err) {
    case OL_ERR_UNKNOWN_CMD:      return "Unknown command";
    case OL_ERR_MISSING_ARG:      return "Missing argument";
    case OL_ERR_INVALID_ARG:      return "Invalid argument";
    case OL_ERR_MODEL_LOAD:       return "Failed to load model";
    case OL_ERR_MODEL_INVALID:    return "Invalid model";
    case OL_ERR_INFERENCE:        return "Inference error";
    case OL_ERR_CONTEXT_EXCEEDED: return "Context length exceeded";
    case OL_ERR_ALL_SLOTS_BUSY:   return "All model slots busy";
    case OL_ERR_LORA_LOAD:        return "Failed to load LoRA adapter";
    case OL_ERR_DOWNLOAD:         return "Download failed";
    case OL_ERR_CHECKSUM:         return "Checksum mismatch";
    case OL_ERR_NETWORK:          return "Network error";
    default:                      return "Unknown error";
    }
}

void ol_set_error_detail(const char *fmt, ...) {
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(g_error_detail, sizeof(g_error_detail), fmt, ap);
    va_end(ap);
}

const char *ol_get_error_detail(void) {
    return g_error_detail[0] ? g_error_detail : NULL;
}

/* ============================================================================
 * Default parameters
 * ========================================================================= */

olala_model_params olala_model_params_default(void) {
    return (olala_model_params){
        .n_ctx        = 2048,
        .n_gpu_layers = -1,
        .n_threads    = 0,
        .use_mmap     = true,
        .use_mlock    = false,
        .n_batch      = 512,
        .flash_attn   = false,
    };
}

olala_generate_params olala_generate_params_default(void) {
    return (olala_generate_params){
        .prompt         = NULL,
        .max_tokens     = 2048,
        .temperature    = 0.7f,
        .top_p          = 0.9f,
        .top_k          = 40,
        .repeat_penalty = 1.1f,
        .stop           = NULL,
        .seed           = -1,
        .grammar        = NULL,
        .image_data     = NULL,
        .image_size     = 0,
    };
}

/* ============================================================================
 * Main
 * ========================================================================= */

int main(int argc, char **argv) {
    ol_app app;

    int err = ol_app_init(&app);
    if (err != OL_OK) {
        fprintf(stderr, "Failed to initialize olala: %s\n", ol_error_message(err));
        return 1;
    }

    int ret = ol_cli_run(&app, argc, argv);

    ol_app_free(&app);

    return (ret == OL_OK) ? 0 : 1;
}
