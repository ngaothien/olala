/*
 * cmd_list.c — `olala list` command
 *
 * Shows both downloaded models (from catalog) and loaded models.
 */

#include "cli/cli.h"
#include "registry/registry.h"
#include "util/strings.h"
#include <stdio.h>
#include <string.h>
#include <time.h>

int ol_cmd_list(ol_app *app, int argc, char **argv) {
    (void)argc; (void)argv;

    /* Show catalog models first */
    ol_catalog_entry *entries;
    int n_entries;
    ol_registry_list(&app->registry, &entries, &n_entries);

    if (n_entries > 0) {
        printf("\n  Downloaded models:\n");
        printf("  %-28s %-10s %-10s %-6s %s\n",
               "NAME", "QUANT", "SIZE", "USES", "ADDED");
        printf("  %-28s %-10s %-10s %-6s %s\n",
               "────", "─────", "────", "────", "─────");

        for (int i = 0; i < n_entries; i++) {
            ol_catalog_entry *e = &entries[i];
            char size_str[32];
            ol_format_size(e->size_bytes, size_str, sizeof(size_str));

            char date_str[16] = {0};
            struct tm *tm = localtime(&e->created_at);
            if (tm) strftime(date_str, sizeof(date_str), "%Y-%m-%d", tm);

            printf("  %-28s %-10s %-10s %-6d %s\n",
                   e->name, e->quantization, size_str, e->use_count, date_str);
        }
        printf("\n");
    }

    /* Show loaded models */
    ol_model_slot *slots;
    int n_slots;
    ol_mm_list(&app->model_manager, &slots, &n_slots);

    int any_loaded = 0;
    for (int i = 0; i < n_slots; i++) {
        if (slots[i].state != OL_MODEL_UNLOADED) { any_loaded = 1; break; }
    }

    if (any_loaded) {
        printf("  Loaded models:\n");
        printf("  %-24s %-10s %-10s %-10s %s\n",
               "NAME", "QUANT", "SIZE", "STATE", "MODIFIED");
        printf("  %-24s %-10s %-10s %-10s %s\n",
               "────", "─────", "────", "─────", "────────");

        for (int i = 0; i < n_slots; i++) {
            ol_model_slot *s = &slots[i];
            if (s->state == OL_MODEL_UNLOADED) continue;

            const char *state_str = "unknown";
            switch (s->state) {
                case OL_MODEL_LOADING:    state_str = "loading";    break;
                case OL_MODEL_READY:      state_str = "ready";      break;
                case OL_MODEL_GENERATING: state_str = "busy";       break;
                case OL_MODEL_UNLOADING:  state_str = "unloading";  break;
                case OL_MODEL_ERROR:      state_str = "error";      break;
                default: break;
            }

            char size_str[32];
            ol_format_size(s->info.size_bytes, size_str, sizeof(size_str));

            char time_str[64];
            long ago = (long)(time(NULL) - s->last_used);
            ol_format_time_ago(ago, time_str, sizeof(time_str));

            printf("  %-24s %-10s %-10s %-10s %s\n",
                   s->id, s->info.quantization, size_str, state_str, time_str);
        }
        printf("\n");
    }

    if (n_entries == 0 && !any_loaded) {
        printf("  No models found.\n");
        printf("  Use 'olala pull <model>' to download a model.\n");
        printf("  Use 'olala search <query>' to find models.\n\n");
    }

    return OL_OK;
}
