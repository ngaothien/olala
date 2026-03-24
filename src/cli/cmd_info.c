/*
 * cmd_info.c — `olala info` command
 */

#include "cli/cli.h"
#include "util/strings.h"
#include <stdio.h>
#include <string.h>

int ol_cmd_info(ol_app *app, int argc, char **argv) {
    if (argc < 2) {
        fprintf(stderr, "Usage: olala info <model>\n");
        return OL_ERR_MISSING_ARG;
    }

    const char *name = argv[1];
    ol_model_slot *slot = ol_mm_find(&app->model_manager, name);

    if (!slot) {
        fprintf(stderr, "Model '%s' not loaded.\n", name);
        return OL_ERR_NOT_FOUND;
    }

    char size_str[32];
    ol_format_size(slot->info.size_bytes, size_str, sizeof(size_str));

    printf("Model:          %s\n", slot->id);
    printf("Architecture:   %s\n", slot->info.arch);
    printf("Parameters:     %lld\n", (long long)slot->info.n_params);
    printf("Quantization:   %s\n", slot->info.quantization);
    printf("Context Length: %d (trained)\n", slot->info.n_ctx_train);
    printf("Embedding Dims: %d\n", slot->info.n_embd);
    printf("Layers:         %d\n", slot->info.n_layers);
    printf("Heads:          %d\n", slot->info.n_heads);
    printf("File Size:      %s\n", size_str);
    printf("Vision:         %s\n", slot->info.supports_vision ? "yes" : "no");
    printf("Embedding:      %s\n", slot->info.supports_embedding ? "yes" : "no");
    printf("Path:           %s\n", slot->path);
    printf("Requests:       %llu\n", (unsigned long long)slot->total_requests);
    printf("Tokens:         %llu\n", (unsigned long long)slot->total_tokens);

    return OL_OK;
}
