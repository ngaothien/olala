/*
 * cmd_rm.c — `olala rm` command
 */

#include "cli/cli.h"
#include <stdio.h>
#include <string.h>

int ol_cmd_rm(ol_app *app, int argc, char **argv) {
    if (argc < 2) {
        fprintf(stderr, "Usage: olala rm <model>\n");
        return OL_ERR_MISSING_ARG;
    }

    const char *name = argv[1];
    ol_model_slot *slot = ol_mm_find(&app->model_manager, name);

    if (!slot) {
        fprintf(stderr, "Model '%s' not loaded.\n", name);
        return OL_ERR_NOT_FOUND;
    }

    int err = ol_mm_unload(&app->model_manager, name);
    if (err != OL_OK) {
        fprintf(stderr, "Failed to unload '%s': %s\n", name, ol_error_message(err));
        return err;
    }

    printf("Removed %s\n", name);
    return OL_OK;
}
