/*
 * cmd_bench.c — `olala bench` command
 *
 * Benchmark a loaded model: measures prompt processing and generation speed.
 */

#include "cli/cli.h"
#include "util/strings.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <sys/time.h>

/* Get high-resolution time in seconds */
static double get_time_sec(void) {
    struct timeval tv;
    gettimeofday(&tv, NULL);
    return (double)tv.tv_sec + (double)tv.tv_usec / 1e6;
}

/* Token counter callback */
typedef struct {
    int    n_tokens;
    double first_token_time;
    double start_time;
} bench_ctx;

static bool bench_token_cb(const char *text, int token_id, void *userdata) {
    (void)text; (void)token_id;
    bench_ctx *bctx = (bench_ctx *)userdata;
    if (bctx->n_tokens == 0) {
        bctx->first_token_time = get_time_sec();
    }
    bctx->n_tokens++;
    return true;
}

/* Standard benchmark prompts */
static const char *BENCH_PROMPTS[] = {
    "Explain the theory of general relativity in simple terms.",
    "Write a short story about a robot learning to paint.",
    "What are the key differences between TCP and UDP protocols?",
};
static const int N_BENCH_PROMPTS = 3;

int ol_cmd_bench(ol_app *app, int argc, char **argv) {
    if (argc < 2) {
        fprintf(stderr, "Usage: olala bench <model-path> [--tokens N]\n");
        return OL_ERR_MISSING_ARG;
    }

    const char *model_path = argv[1];
    int max_tokens = 128;

    /* Parse --tokens */
    for (int i = 2; i < argc; i++) {
        if (strcmp(argv[i], "--tokens") == 0 && i + 1 < argc) {
            max_tokens = atoi(argv[i + 1]);
            i++;
        }
    }

    /* Load model */
    printf("  Loading model: %s\n", model_path);
    olala_model_params mparams = olala_model_params_default();
    void *handle = app->backend->load_model(app->backend, model_path, &mparams);
    if (!handle) {
        fprintf(stderr, "  ✗ Failed to load model\n");
        return OL_ERR_MODEL_LOAD;
    }

    printf("  Running %d benchmark prompts (max_tokens=%d)...\n\n",
           N_BENCH_PROMPTS, max_tokens);

    double total_prompt_time = 0;
    double total_gen_time = 0;
    int    total_gen_tokens = 0;
    double latencies[3] = {0};

    for (int p = 0; p < N_BENCH_PROMPTS; p++) {
        printf("  [%d/%d] %s\n", p + 1, N_BENCH_PROMPTS,
               BENCH_PROMPTS[p]);

        bench_ctx bctx = { .n_tokens = 0, .first_token_time = 0, .start_time = 0 };

        olala_generate_params gparams = olala_generate_params_default();
        gparams.prompt     = BENCH_PROMPTS[p];
        gparams.max_tokens = max_tokens;
        gparams.temperature = 0.0f; /* Greedy for determinism */

        bctx.start_time = get_time_sec();

        app->backend->generate(app->backend, handle, &gparams,
                                bench_token_cb, &bctx);

        double end_time = get_time_sec();
        double prompt_time = bctx.first_token_time - bctx.start_time;
        double gen_time = end_time - bctx.first_token_time;

        if (prompt_time < 0) prompt_time = 0;
        if (gen_time < 0) gen_time = 0.001;

        double gen_tps = bctx.n_tokens > 1 ? (bctx.n_tokens - 1) / gen_time : 0;

        printf("        → %d tokens, TTFT=%.2fs, Gen=%.1f tok/s\n",
               bctx.n_tokens, prompt_time, gen_tps);

        total_prompt_time += prompt_time;
        total_gen_time += gen_time;
        total_gen_tokens += bctx.n_tokens;
        latencies[p] = end_time - bctx.start_time;
    }

    /* Sort latencies for p95 */
    for (int i = 0; i < N_BENCH_PROMPTS - 1; i++)
        for (int j = i + 1; j < N_BENCH_PROMPTS; j++)
            if (latencies[i] > latencies[j]) {
                double tmp = latencies[i];
                latencies[i] = latencies[j];
                latencies[j] = tmp;
            }

    printf("\n  ════════════════════════════════════════\n");
    printf("  Benchmark Results\n");
    printf("  ════════════════════════════════════════\n");
    printf("  Avg TTFT:          %.3f s\n", total_prompt_time / N_BENCH_PROMPTS);
    printf("  Avg Generation:    %.1f tok/s\n",
           total_gen_tokens > 0 ? total_gen_tokens / total_gen_time : 0);
    printf("  Total Tokens:      %d\n", total_gen_tokens);
    printf("  P95 Latency:       %.3f s\n", latencies[N_BENCH_PROMPTS - 1]);
    printf("  ════════════════════════════════════════\n\n");

    app->backend->unload_model(app->backend, handle);
    return OL_OK;
}
