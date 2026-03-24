/*
 * cmd_serve.c — `olala serve` Command
 *
 * Starts the local HTTP API server with OpenAI-compatible endpoints.
 */

#include "cli/cli.h"
#include "api/server.h"
#include "api/handlers.h"
#include "core/log.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <signal.h>

static ol_server *g_server = NULL;

static void serve_signal_handler(int sig) {
    (void)sig;
    if (g_server) {
        ol_server_stop(g_server);
    }
}

int ol_cmd_serve(ol_app *app, int argc, char **argv) {
    const char *host = app->config.host;
    int port = app->config.port;

    /* Parse flags */
    for (int i = 0; i < argc; i++) {
        if ((strcmp(argv[i], "--port") == 0 || strcmp(argv[i], "-p") == 0) && i + 1 < argc) {
            port = atoi(argv[++i]);
        } else if ((strcmp(argv[i], "--host") == 0 || strcmp(argv[i], "-H") == 0) && i + 1 < argc) {
            host = argv[++i];
        } else if (strcmp(argv[i], "--help") == 0) {
            fprintf(stderr,
                "\n  olala serve — API Server\n"
                "  ═══════════════════════\n\n"
                "  Usage:\n"
                "    olala serve [options]\n\n"
                "  Options:\n"
                "    --host, -H <host>    Bind address (default: %s)\n"
                "    --port, -p <port>    Listen port  (default: %d)\n\n"
                "  Endpoints:\n"
                "    GET  /health                  Health check\n"
                "    GET  /v1/models               List models\n"
                "    POST /v1/models/load          Load a model\n"
                "    GET  /v1/models/{id}          Model info\n"
                "    DELETE /v1/models/{id}        Unload model\n"
                "    POST /v1/chat/completions     Chat (streaming SSE)\n"
                "    POST /v1/completions          Text completion\n"
                "    POST /v1/embeddings           Embeddings\n"
                "\n",
                app->config.host, app->config.port);
            return OL_OK;
        }
    }

    /* Init server */
    ol_server srv;
    int err = ol_server_init(&srv, host, port, app);
    if (err != OL_OK) {
        fprintf(stderr, "Error: failed to init server\n");
        return err;
    }

    /* Register routes */
    ol_server_route(&srv, OL_HTTP_GET,  "/health",              ol_handle_health, app);
    ol_server_route(&srv, OL_HTTP_GET,  "/v1/models",           ol_handle_list_models, app);
    ol_server_route(&srv, OL_HTTP_POST, "/v1/models/load",      ol_handle_load_model, app);
    ol_server_route(&srv, OL_HTTP_GET,  "/v1/models/{id}",      ol_handle_model_info, app);
    ol_server_route(&srv, OL_HTTP_DELETE, "/v1/models/{id}",    ol_handle_unload_model, app);
    ol_server_route(&srv, OL_HTTP_POST, "/v1/chat/completions", ol_handle_chat_completions, app);
    ol_server_route(&srv, OL_HTTP_POST, "/v1/completions",      ol_handle_completions, app);
    ol_server_route(&srv, OL_HTTP_POST, "/v1/embeddings",       ol_handle_embeddings, app);
    ol_server_route(&srv, OL_HTTP_POST, "/v1/rag/ingest",      ol_handle_rag_ingest, app);
    ol_server_route(&srv, OL_HTTP_POST, "/v1/rag/query",       ol_handle_rag_query, app);
    ol_server_route(&srv, OL_HTTP_POST, "/v1/lora/apply",      ol_handle_lora_apply, app);
    ol_server_route(&srv, OL_HTTP_POST, "/v1/lora/remove",     ol_handle_lora_remove, app);

    /* Setup signal handler */
    g_server = &srv;
    signal(SIGINT, serve_signal_handler);
    signal(SIGTERM, serve_signal_handler);

    /* Banner */
    fprintf(stderr,
        "\n"
        "  ┌─────────────────────────────────────────────┐\n"
        "  │  olala API Server v%s                    │\n"
        "  │  ─ ─ ─ ─ ─ ─ ─ ─ ─ ─ ─ ─ ─ ─ ─ ─ ─ ─ ─  │\n"
        "  │  Listening: http://%s:%-5d              │\n"
        "  │  Ctrl+C to stop                             │\n"
        "  └─────────────────────────────────────────────┘\n\n",
        OLALA_VERSION, host, port);

    /* Run server (blocking) */
    err = ol_server_run(&srv);

    fprintf(stderr, "\n  Server stopped.\n");

    ol_server_free(&srv);
    g_server = NULL;

    return err;
}
