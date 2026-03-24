/*
 * cmd_search.c — `olala search` command
 *
 * Search HuggingFace for GGUF models.
 * Uses fork/execvp for safe subprocess execution (no shell injection).
 */

#include "cli/cli.h"
#include "util/strings.h"
#include "util/json.h"
#include <stdio.h>
#include <string.h>
#include <stdlib.h>
#include <unistd.h>
#include <sys/wait.h>

/* Safe curl download using fork/execvp — no shell injection possible */
static int safe_curl_download(const char *url, const char *output_path) {
    pid_t pid = fork();
    if (pid < 0) return -1;

    if (pid == 0) {
        /* Child: redirect stdout/stderr to /dev/null */
        freopen("/dev/null", "w", stderr);
        execlp("curl", "curl", "-sL", "-o", output_path,
               "--max-time", "15", url, (char *)NULL);
        _exit(127); /* exec failed */
    }

    /* Parent: wait for child */
    int status;
    waitpid(pid, &status, 0);
    return (WIFEXITED(status) && WEXITSTATUS(status) == 0) ? 0 : -1;
}

int ol_cmd_search(ol_app *app, int argc, char **argv) {
    (void)app;

    if (argc < 2) {
        fprintf(stderr, "Usage: olala search <query>\n");
        fprintf(stderr, "  Searches HuggingFace for GGUF models.\n");
        return OL_ERR_MISSING_ARG;
    }

    /* Build query string */
    char query[512] = {0};
    int qlen = 0;
    for (int i = 1; i < argc; i++) {
        if (i > 1) qlen += snprintf(query + qlen, sizeof(query) - qlen, " ");
        qlen += snprintf(query + qlen, sizeof(query) - qlen, "%s", argv[i]);
    }

    /* URL-encode spaces */
    char url[1024];
    char encoded[512] = {0};
    int elen = 0;
    for (int i = 0; query[i] && elen < (int)sizeof(encoded) - 4; i++) {
        if (query[i] == ' ')
            elen += snprintf(encoded + elen, sizeof(encoded) - elen, "%%20");
        else
            encoded[elen++] = query[i];
    }
    encoded[elen] = '\0';

    snprintf(url, sizeof(url),
             "https://huggingface.co/api/models?search=%s+gguf&sort=downloads&direction=-1&limit=10",
             encoded);

    printf("  Searching HuggingFace for '%s'...\n\n", query);

    /* Download results via safe fork/exec */
    char tmp_path[512];
    snprintf(tmp_path, sizeof(tmp_path), "/tmp/olala_search_%d.json", (int)getpid());

    int ret = safe_curl_download(url, tmp_path);
    if (ret != 0) {
        fprintf(stderr, "  ✗ Network error (curl failed)\n");
        return OL_ERR_NETWORK;
    }

    /* Read and parse results */
    FILE *f = fopen(tmp_path, "rb");
    if (!f) {
        fprintf(stderr, "  ✗ Failed to read search results\n");
        return OL_ERR_DOWNLOAD;
    }

    fseek(f, 0, SEEK_END);
    long sz = ftell(f);
    fseek(f, 0, SEEK_SET);

    if (sz <= 0 || sz > 10 * 1024 * 1024) { /* Max 10MB response */
        fclose(f);
        remove(tmp_path);
        fprintf(stderr, "  ✗ Invalid response size\n");
        return OL_ERR_DOWNLOAD;
    }

    char *data = (char *)malloc((size_t)sz + 1);
    if (!data) { fclose(f); remove(tmp_path); return OL_ERR_OUT_OF_MEMORY; }
    size_t rd = fread(data, 1, (size_t)sz, f);
    data[rd] = '\0';
    fclose(f);
    remove(tmp_path);

    /* Parse JSON array */
    ol_json_value *root = ol_json_parse(data, rd);
    free(data);

    if (!root || root->type != OL_JSON_ARRAY) {
        if (root) ol_json_free(root);
        fprintf(stderr, "  ✗ Invalid search results\n");
        return OL_ERR_DOWNLOAD;
    }

    int n_results = root->array.count;
    if (n_results == 0) {
        printf("  No GGUF models found for '%s'.\n", query);
        ol_json_free(root);
        return OL_OK;
    }

    printf("  %-40s %-12s %s\n", "MODEL", "DOWNLOADS", "UPDATED");
    printf("  %-40s %-12s %s\n", "─────", "─────────", "───────");

    for (int i = 0; i < n_results && i < 10; i++) {
        ol_json_value *item = &root->array.items[i];
        const char *model_id = ol_json_get_str(item, "modelId", "unknown");
        if (strcmp(model_id, "unknown") == 0)
            model_id = ol_json_get_str(item, "id", "unknown");

        int downloads = ol_json_get_int(item, "downloads", 0);
        const char *updated = ol_json_get_str(item, "lastModified", "");

        char date[11] = {0};
        strncpy(date, updated, 10);

        char dl_str[16];
        if (downloads >= 1000000)
            snprintf(dl_str, sizeof(dl_str), "%.1fM", downloads / 1e6);
        else if (downloads >= 1000)
            snprintf(dl_str, sizeof(dl_str), "%.1fK", downloads / 1e3);
        else
            snprintf(dl_str, sizeof(dl_str), "%d", downloads);

        printf("  %-40s %-12s %s\n", model_id, dl_str, date);
    }

    printf("\n  Use 'olala pull <model>' to download.\n\n");
    ol_json_free(root);
    return OL_OK;
}
