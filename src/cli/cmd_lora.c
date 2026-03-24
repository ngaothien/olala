/*
 * cmd_lora.c — LoRA Adapter Management Command
 */

#include "cli/cli.h"
#include <stdio.h>
#include <string.h>
#include <stdlib.h>

static void lora_help(void) {
    printf(
        "\n"
        "  olala lora — LoRA Adapter Management\n"
        "  ════════════════════════════════════\n"
        "\n"
        "  Usage:\n"
        "    olala lora apply  <model-id> <lora-path> [--scale <float>]\n"
        "    olala lora remove <model-id> <lora-path>\n"
        "    olala lora list   <model-id>\n"
        "\n"
        "  Subcommands:\n"
        "    apply   Apply a LoRA adapter to a loaded model\n"
        "    remove  Remove a LoRA adapter from a loaded model\n"
        "    list    List active LoRA adapters for a model\n"
        "\n"
        "  Options:\n"
        "    --scale, -s <float>   LoRA scale factor (default: 1.0)\n"
        "\n"
        "  Examples:\n"
        "    olala lora apply my-model adapter.gguf --scale 0.8\n"
        "    olala lora remove my-model adapter.gguf\n"
        "    olala lora list my-model\n"
        "\n"
    );
}

static int cmd_lora_apply(ol_app *app, int argc, char **argv) {
    if (argc < 3) {
        fprintf(stderr, "Usage: olala lora apply <model-id> <lora-path> [--scale <float>]\n");
        return OL_ERR_MISSING_ARG;
    }

    const char *model_id  = argv[1];
    const char *lora_path = argv[2];
    float scale = 1.0f;

    /* Parse optional --scale */
    for (int i = 3; i < argc - 1; i++) {
        if (strcmp(argv[i], "--scale") == 0 || strcmp(argv[i], "-s") == 0) {
            scale = (float)atof(argv[i + 1]);
            break;
        }
    }

    printf("Applying LoRA adapter '%s' to model '%s' (scale=%.2f)...\n",
           lora_path, model_id, (double)scale);

    int err = ol_mm_apply_lora(&app->model_manager, model_id, lora_path, scale);
    if (err != OL_OK) {
        fprintf(stderr, "Error: %s\n", ol_error_message(err));
        return err;
    }

    printf("  ✓ LoRA adapter applied successfully\n");
    return OL_OK;
}

static int cmd_lora_remove(ol_app *app, int argc, char **argv) {
    if (argc < 3) {
        fprintf(stderr, "Usage: olala lora remove <model-id> <lora-path>\n");
        return OL_ERR_MISSING_ARG;
    }

    const char *model_id  = argv[1];
    const char *lora_path = argv[2];

    printf("Removing LoRA adapter '%s' from model '%s'...\n",
           lora_path, model_id);

    int err = ol_mm_remove_lora(&app->model_manager, model_id, lora_path);
    if (err != OL_OK) {
        fprintf(stderr, "Error: %s\n", ol_error_message(err));
        return err;
    }

    printf("  ✓ LoRA adapter removed\n");
    return OL_OK;
}

static int cmd_lora_list(ol_app *app, int argc, char **argv) {
    if (argc < 2) {
        fprintf(stderr, "Usage: olala lora list <model-id>\n");
        return OL_ERR_MISSING_ARG;
    }

    const char *model_id = argv[1];
    ol_model_slot *slot = ol_mm_find(&app->model_manager, model_id);
    if (!slot) {
        fprintf(stderr, "Error: Model '%s' not loaded\n", model_id);
        return OL_ERR_NOT_FOUND;
    }

    printf("Model: %s\n", model_id);
    printf("State: %s\n",
           slot->state == OL_MODEL_READY ? "ready" :
           slot->state == OL_MODEL_GENERATING ? "generating" : "other");
    printf("Active requests: %d\n", slot->n_active_reqs);
    printf("\nLoRA adapters are managed at the backend level.\n");
    printf("Use the API endpoint GET /v1/models to query model details.\n");

    return OL_OK;
}

int ol_cmd_lora(ol_app *app, int argc, char **argv) {
    if (argc < 2) {
        lora_help();
        return OL_OK;
    }

    const char *subcmd = argv[1];

    if (strcmp(subcmd, "--help") == 0 || strcmp(subcmd, "-h") == 0) {
        lora_help();
        return OL_OK;
    }

    if (strcmp(subcmd, "apply") == 0)
        return cmd_lora_apply(app, argc - 1, argv + 1);
    if (strcmp(subcmd, "remove") == 0)
        return cmd_lora_remove(app, argc - 1, argv + 1);
    if (strcmp(subcmd, "list") == 0)
        return cmd_lora_list(app, argc - 1, argv + 1);

    fprintf(stderr, "Unknown lora subcommand: %s\n", subcmd);
    lora_help();
    return OL_ERR_UNKNOWN_CMD;
}
