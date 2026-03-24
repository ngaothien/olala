/*
 * cmd_run.c — `olala run` command: Interactive chat with a model
 */

#include "cli/cli.h"
#include "util/platform.h"
#include "util/strings.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

typedef struct run_ctx {
    ol_app *app;
    int     n_tokens;
    double  start_time;
} run_ctx;

static double time_now(void) {
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return ts.tv_sec + ts.tv_nsec / 1e9;
}

static bool run_token_cb(const char *text, int token_id, void *userdata) {
    (void)token_id;
    run_ctx *ctx = (run_ctx *)userdata;
    if (!ctx->app->running) return false;
    printf("%s", text);
    fflush(stdout);
    ctx->n_tokens++;
    return true;
}

int ol_cmd_run(ol_app *app, int argc, char **argv) {
    if (argc < 2) {
        fprintf(stderr, "Usage: olala run <model> [options]\n");
        fprintf(stderr, "\n  model: Model name or path to GGUF file\n");
        fprintf(stderr, "\nOptions:\n");
        fprintf(stderr, "  --ctx <N>       Context size (default: %d)\n", app->config.default_ctx);
        fprintf(stderr, "  --temp <F>      Temperature (default: %.1f)\n", app->config.default_temp);
        fprintf(stderr, "  --gpu <N>       GPU layers (-1=auto, 0=CPU)\n");
        fprintf(stderr, "  --threads <N>   CPU threads (default: auto)\n");
        fprintf(stderr, "  --system <S>    System prompt\n");
        fprintf(stderr, "  --verbose       Show performance stats\n");
        return OL_ERR_MISSING_ARG;
    }

    const char *model_name = argv[1];
    const char *system_prompt = NULL;
    int verbose = 0;

    olala_model_params mparams = olala_model_params_default();
    mparams.n_ctx        = app->config.default_ctx;
    mparams.n_gpu_layers = app->config.default_gpu_layers;
    mparams.n_threads    = app->config.default_threads;

    olala_generate_params gparams = olala_generate_params_default();
    gparams.temperature  = app->config.default_temp;
    gparams.top_p        = app->config.default_top_p;
    gparams.top_k        = app->config.default_top_k;
    gparams.max_tokens   = app->config.default_max_tokens;

    for (int i = 2; i < argc; i++) {
        if (strcmp(argv[i], "--ctx") == 0 && i+1 < argc)
            mparams.n_ctx = atoi(argv[++i]);
        else if (strcmp(argv[i], "--temp") == 0 && i+1 < argc)
            gparams.temperature = (float)atof(argv[++i]);
        else if (strcmp(argv[i], "--top-p") == 0 && i+1 < argc)
            gparams.top_p = (float)atof(argv[++i]);
        else if (strcmp(argv[i], "--top-k") == 0 && i+1 < argc)
            gparams.top_k = atoi(argv[++i]);
        else if (strcmp(argv[i], "--gpu") == 0 && i+1 < argc)
            mparams.n_gpu_layers = atoi(argv[++i]);
        else if (strcmp(argv[i], "--threads") == 0 && i+1 < argc)
            mparams.n_threads = atoi(argv[++i]);
        else if (strcmp(argv[i], "--system") == 0 && i+1 < argc)
            system_prompt = argv[++i];
        else if (strcmp(argv[i], "--verbose") == 0)
            verbose = 1;
    }

    /* Determine model path */
    const char *model_path = model_name;
    if (!ol_file_exists(model_path)) {
        fprintf(stderr, "Model '%s' not found.\n", model_name);
        fprintf(stderr, "Provide a path to a GGUF file or use 'olala pull' first.\n");
        return OL_ERR_NOT_FOUND;
    }

    /* Load model */
    fprintf(stderr, "Loading %s... ", model_name);
    fflush(stderr);

    double t0 = time_now();
    int err = ol_mm_load(&app->model_manager, model_name, model_path, &mparams);
    if (err != OL_OK) {
        fprintf(stderr, "failed!\nError: %s\n", ol_error_message(err));
        return err;
    }
    double load_time = time_now() - t0;

    ol_model_slot *slot = ol_mm_find(&app->model_manager, model_name);
    char size_str[32];
    ol_format_size(slot ? slot->info.size_bytes : 0, size_str, sizeof(size_str));
    fprintf(stderr, "done (%.1fs, %s)\n\n", load_time, size_str);

    /* Interactive loop */
    char input[8192];
    run_ctx rctx = {app, 0, 0};

    while (app->running) {
        printf(">>> ");
        fflush(stdout);

        if (!fgets(input, sizeof(input), stdin)) break;

        size_t len = strlen(input);
        if (len > 0 && input[len-1] == '\n') input[--len] = '\0';
        if (len == 0) continue;

        if (strcmp(input, "/exit") == 0 || strcmp(input, "/quit") == 0) {
            printf("Bye!\n");
            break;
        }
        if (strcmp(input, "/help") == 0) {
            printf("Commands: /exit /quit /help /clear\n");
            continue;
        }
        if (strcmp(input, "/clear") == 0) {
            printf("\033[2J\033[H");
            continue;
        }

        gparams.prompt = input;

        /* Prepend system prompt if set */
        char full_prompt[16384];
        if (system_prompt) {
            snprintf(full_prompt, sizeof(full_prompt),
                     "[INST] <<SYS>>\n%s\n<</SYS>>\n\n%s [/INST]",
                     system_prompt, input);
            gparams.prompt = full_prompt;
        }

        rctx.n_tokens = 0;
        rctx.start_time = time_now();

        int err = ol_mm_generate(&app->model_manager, model_name,
                                  &gparams, run_token_cb, &rctx);
        printf("\n");

        if (err != OL_OK) {
            fprintf(stderr, "Generation error: %s\n", ol_error_message(err));
        }

        if (verbose) {
            double elapsed = time_now() - rctx.start_time;
            double tps = (elapsed > 0.001) ? rctx.n_tokens / elapsed : 0;
            printf("[%d tokens | %.1f t/s | %.2fs]\n",
                   rctx.n_tokens, tps, elapsed);
        }
        printf("\n");
    }

    return OL_OK;
}
