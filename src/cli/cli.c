/*
 * cli.c — CLI Dispatcher & App Lifecycle
 */

#include "cli/cli.h"
#include "util/platform.h"
#include <stdio.h>
#include <string.h>
#include <signal.h>

static ol_app *g_app = NULL;

static void signal_handler(int sig) {
    (void)sig;
    if (g_app) g_app->running = 0;
    fprintf(stderr, "\nShutting down...\n");
}

int ol_app_init(ol_app *app) {
    memset(app, 0, sizeof(*app));
    app->running = 1;

    /* Config */
    ol_config_defaults(&app->config);
    ol_config_load(&app->config, NULL);
    ol_config_ensure_dirs(&app->config);

    /* Logger */
    ol_log_init(&app->logger, (ol_log_level)app->config.log_level,
                app->config.log_file);

    /* Backend */
    app->backend = olala_backend_llama_create();
    if (!app->backend) {
        OL_ERROR(&app->logger, "Failed to create backend");
        return OL_ERR_NOT_SUPPORTED;
    }

    int err = app->backend->init(app->backend);
    if (err != OL_OK) {
        OL_ERROR(&app->logger, "Failed to initialize backend");
        return err;
    }

    /* Model Manager */
    err = ol_mm_init(&app->model_manager, app->backend, &app->logger);
    if (err != OL_OK) return err;

    /* Signal handlers */
    g_app = app;
    signal(SIGINT,  signal_handler);
    signal(SIGTERM, signal_handler);

    OL_DEBUG(&app->logger, "olala v%s initialized (CPU cores: %d, RAM: %zuMB)",
             OLALA_VERSION, ol_cpu_count(), ol_total_ram() / (1024*1024));

    /* Registry */
    ol_registry_init(&app->registry, ol_config_dir());

    return OL_OK;
}

void ol_app_free(ol_app *app) {
    if (app->rag_initialized) {
        ol_rag_free(&app->rag);
        app->rag_initialized = 0;
    }
    ol_mm_free(&app->model_manager);

    if (app->backend) {
        app->backend->shutdown(app->backend);
        olala_backend_llama_destroy(app->backend);
        app->backend = NULL;
    }

    ol_log_free(&app->logger);
    g_app = NULL;
}

void ol_cli_help(void) {
    printf(
        "\n"
        "  olala — Local LLM Platform\n"
        "  ══════════════════════════\n"
        "\n"
        "  Usage:\n"
        "    olala <command> [options]\n"
        "\n"
        "  Commands:\n"
        "    run <model>    Run a model interactive chat\n"
        "    serve          Start the API server\n"
        "    pull <model>   Download a model from HuggingFace\n"
        "    list           List downloaded models\n"
        "    info <model>   Show model details\n"
        "    rm <model>     Remove a model\n"
        "    embed <model>  Generate embeddings\n"
        "    lora           Manage LoRA adapters\n"
        "    bench <model>  Benchmark a model\n"
        "    search <query> Search HuggingFace for models\n"
        "    update         Check for updates\n"
        "\n"
        "  Options:\n"
        "    --help         Show help\n"
        "    --version      Show version\n"
        "\n"
        "  Examples:\n"
        "    olala run llama3\n"
        "    olala serve --port 8080\n"
        "    olala pull meta-llama/Llama-3-8B-GGUF\n"
        "\n"
        "  Version: %s\n"
        "\n",
        OLALA_VERSION
    );
}

int ol_cli_run(ol_app *app, int argc, char **argv) {
    if (argc < 2) {
        ol_cli_help();
        return 0;
    }

    const char *cmd = argv[1];

    /* Global flags */
    if (strcmp(cmd, "--help") == 0 || strcmp(cmd, "-h") == 0) {
        ol_cli_help();
        return 0;
    }
    if (strcmp(cmd, "--version") == 0 || strcmp(cmd, "-v") == 0) {
        printf("olala version %s\n", OLALA_VERSION);
        return 0;
    }

    /* Subcommands */
    if (strcmp(cmd, "run") == 0)   return ol_cmd_run(app, argc - 1, argv + 1);
    if (strcmp(cmd, "serve") == 0) return ol_cmd_serve(app, argc - 1, argv + 1);
    if (strcmp(cmd, "pull") == 0)  return ol_cmd_pull(app, argc - 1, argv + 1);
    if (strcmp(cmd, "list") == 0)  return ol_cmd_list(app, argc - 1, argv + 1);
    if (strcmp(cmd, "ls") == 0)    return ol_cmd_list(app, argc - 1, argv + 1);
    if (strcmp(cmd, "info") == 0)  return ol_cmd_info(app, argc - 1, argv + 1);
    if (strcmp(cmd, "rm") == 0)    return ol_cmd_rm(app, argc - 1, argv + 1);
    if (strcmp(cmd, "embed") == 0) return ol_cmd_embed(app, argc - 1, argv + 1);
    if (strcmp(cmd, "lora") == 0)   return ol_cmd_lora(app, argc - 1, argv + 1);
    if (strcmp(cmd, "bench") == 0)  return ol_cmd_bench(app, argc - 1, argv + 1);
    if (strcmp(cmd, "search") == 0) return ol_cmd_search(app, argc - 1, argv + 1);
    if (strcmp(cmd, "update") == 0) return ol_cmd_update(app, argc - 1, argv + 1);

    fprintf(stderr, "Unknown command: %s\n", cmd);
    fprintf(stderr, "Run 'olala --help' for usage.\n");
    return OL_ERR_UNKNOWN_CMD;
}
