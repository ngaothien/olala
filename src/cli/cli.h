/*
 * cli.h — CLI Command Parser & Dispatcher
 */

#ifndef OL_CLI_H
#define OL_CLI_H

#include "olala.h"
#include "core/config.h"
#include "core/log.h"
#include "core/model_manager.h"
#include "backend/backend.h"
#include "registry/registry.h"
#include "rag/rag.h"

#ifdef __cplusplus
extern "C" {
#endif

/** Application context passed to all CLI command handlers */
typedef struct ol_app {
    ol_config        config;
    ol_logger        logger;
    ol_model_manager model_manager;
    olala_backend   *backend;
    ol_registry      registry;
    ol_rag_context   rag;
    int              rag_initialized;
    volatile int     running;
} ol_app;

int ol_app_init(ol_app *app);
void ol_app_free(ol_app *app);

/** Main CLI entry point. Parse argv and dispatch to subcommand. */
int ol_cli_run(ol_app *app, int argc, char **argv);

/** Print main help */
void ol_cli_help(void);

/* Command handlers */
int ol_cmd_run(ol_app *app, int argc, char **argv);
int ol_cmd_serve(ol_app *app, int argc, char **argv);
int ol_cmd_pull(ol_app *app, int argc, char **argv);
int ol_cmd_list(ol_app *app, int argc, char **argv);
int ol_cmd_info(ol_app *app, int argc, char **argv);
int ol_cmd_rm(ol_app *app, int argc, char **argv);
int ol_cmd_embed(ol_app *app, int argc, char **argv);
int ol_cmd_lora(ol_app *app, int argc, char **argv);
int ol_cmd_bench(ol_app *app, int argc, char **argv);
int ol_cmd_search(ol_app *app, int argc, char **argv);
int ol_cmd_update(ol_app *app, int argc, char **argv);

#ifdef __cplusplus
}
#endif

#endif /* OL_CLI_H */
