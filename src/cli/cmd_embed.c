/*
 * cmd_embed.c — `olala embed` command
 *
 * Generate embeddings for text input via CLI.
 */

#include "cli/cli.h"
#include "core/model_manager.h"
#include "util/json.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

int ol_cmd_embed(ol_app *app, int argc, char **argv) {
    const char *model_path = NULL;
    const char *input_text = NULL;
    const char *model_id   = NULL;

    /* Parse flags */
    for (int i = 0; i < argc; i++) {
        if (strcmp(argv[i], "--help") == 0) {
            fprintf(stderr,
                "\n  olala embed — Generate Embeddings\n"
                "  ═════════════════════════════════\n\n"
                "  Usage:\n"
                "    olala embed <model-path> [options]\n\n"
                "  Options:\n"
                "    --input, -i <text>     Input text to embed\n"
                "    --model-id <id>        Model ID (default: derived from path)\n\n"
                "  If --input is not provided, reads from stdin (one text per line).\n"
                "  Output is JSON array of embedding vectors.\n\n");
            return OL_OK;
        } else if ((strcmp(argv[i], "--input") == 0 || strcmp(argv[i], "-i") == 0) && i + 1 < argc) {
            input_text = argv[++i];
        } else if (strcmp(argv[i], "--model-id") == 0 && i + 1 < argc) {
            model_id = argv[++i];
        } else if (!model_path && argv[i][0] != '-') {
            model_path = argv[i];
        }
    }

    if (!model_path) {
        fprintf(stderr, "Error: model path required.\n");
        fprintf(stderr, "Usage: olala embed <model-path> [--input \"text\"]\n");
        return OL_ERR_MISSING_ARG;
    }

    /* Derive model ID from filename if not given */
    char auto_id[64] = {0};
    if (!model_id) {
        const char *base = strrchr(model_path, '/');
        base = base ? base + 1 : model_path;
        strncpy(auto_id, base, sizeof(auto_id) - 1);
        /* Strip .gguf extension */
        char *ext = strstr(auto_id, ".gguf");
        if (ext) *ext = '\0';
        model_id = auto_id;
    }

    /* Load model if not already loaded */
    ol_model_slot *slot = ol_mm_find(&app->model_manager, model_id);
    if (!slot) {
        fprintf(stderr, "Loading model '%s'...\n", model_id);
        olala_model_params mparams = olala_model_params_default();
        mparams.n_ctx        = app->config.default_ctx;
        mparams.n_gpu_layers = app->config.default_gpu_layers;
        mparams.n_threads    = app->config.default_threads;

        int err = ol_mm_load(&app->model_manager, model_id, model_path, &mparams);
        if (err != OL_OK) {
            fprintf(stderr, "Error: failed to load model: %s\n", ol_error_message(err));
            return err;
        }
    }

    /* Collect input texts */
    const char **texts = NULL;
    int n_texts = 0;

    if (input_text) {
        /* Single text from --input flag */
        texts = (const char **)malloc(sizeof(const char *));
        texts[0] = input_text;
        n_texts = 1;
    } else {
        /* Read from stdin, one text per line */
        char **lines = NULL;
        int lines_cap = 0;
        char line_buf[8192];

        while (fgets(line_buf, sizeof(line_buf), stdin)) {
            /* Strip trailing newline */
            size_t len = strlen(line_buf);
            if (len > 0 && line_buf[len - 1] == '\n') line_buf[--len] = '\0';
            if (len == 0) continue;

            if (n_texts >= lines_cap) {
                lines_cap = lines_cap == 0 ? 16 : lines_cap * 2;
                lines = (char **)realloc(lines, lines_cap * sizeof(char *));
            }
            lines[n_texts] = strdup(line_buf);
            n_texts++;
        }

        if (n_texts == 0) {
            fprintf(stderr, "Error: no input text provided.\n");
            return OL_ERR_MISSING_ARG;
        }

        texts = (const char **)lines;
    }

    /* Generate embeddings */
    float *embeddings = NULL;
    int n_dims = 0;

    int err = ol_mm_embed(&app->model_manager, model_id,
                           texts, n_texts, &embeddings, &n_dims);

    if (err != OL_OK) {
        fprintf(stderr, "Error: embedding failed: %s\n", ol_error_message(err));
        if (!input_text) {
            for (int i = 0; i < n_texts; i++) free((void *)texts[i]);
        }
        free(texts);
        return err;
    }

    /* Output as JSON */
    ol_json_writer w;
    ol_jw_init(&w);
    ol_jw_obj_start(&w);
    ol_jw_kv_str(&w, "object", "list");
    ol_jw_kv_str(&w, "model", model_id);
    ol_jw_kv_int(&w, "dimensions", n_dims);

    ol_jw_key(&w, "data");
    ol_jw_arr_start(&w);

    for (int t = 0; t < n_texts; t++) {
        ol_jw_obj_start(&w);
        ol_jw_kv_str(&w, "object", "embedding");
        ol_jw_kv_int(&w, "index", t);
        ol_jw_key(&w, "embedding");
        ol_jw_arr_start(&w);
        for (int d = 0; d < n_dims; d++) {
            ol_jw_num(&w, (double)embeddings[t * n_dims + d]);
        }
        ol_jw_arr_end(&w);
        ol_jw_obj_end(&w);
    }

    ol_jw_arr_end(&w);
    ol_jw_obj_end(&w);

    printf("%s\n", ol_jw_result(&w));
    ol_jw_free(&w);

    /* Cleanup */
    free(embeddings);
    if (!input_text) {
        for (int i = 0; i < n_texts; i++) free((void *)texts[i]);
    }
    free(texts);

    return OL_OK;
}
