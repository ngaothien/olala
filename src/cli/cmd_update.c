/*
 * cmd_update.c — `olala update` command
 *
 * Check for new versions via GitHub releases API.
 * Uses fork/execvp for safe subprocess execution (no shell injection).
 */

#include "cli/cli.h"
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
        freopen("/dev/null", "w", stderr);
        execlp("curl", "curl", "-sL", "-o", output_path,
               "--max-time", "10",
               "-H", "Accept: application/vnd.github.v3+json",
               url, (char *)NULL);
        _exit(127);
    }

    int status;
    waitpid(pid, &status, 0);
    return (WIFEXITED(status) && WEXITSTATUS(status) == 0) ? 0 : -1;
}

int ol_cmd_update(ol_app *app, int argc, char **argv) {
    (void)app; (void)argc; (void)argv;

    printf("  Checking for updates...\n\n");

    char tmp_path[512];
    snprintf(tmp_path, sizeof(tmp_path), "/tmp/olala_update_%d.json", (int)getpid());

    int ret = safe_curl_download(
        "https://api.github.com/repos/nicepkg/olala/releases/latest",
        tmp_path);

    if (ret != 0) {
        fprintf(stderr, "  ✗ Network error (could not reach GitHub)\n");
        return OL_ERR_NETWORK;
    }

    /* Read response */
    FILE *f = fopen(tmp_path, "rb");
    if (!f) {
        fprintf(stderr, "  ✗ Failed to read update info\n");
        return OL_ERR_DOWNLOAD;
    }

    fseek(f, 0, SEEK_END);
    long sz = ftell(f);
    fseek(f, 0, SEEK_SET);

    if (sz <= 0 || sz > 1024 * 1024) { /* Max 1MB */
        fclose(f);
        remove(tmp_path);
        fprintf(stderr, "  ✗ Invalid response\n");
        return OL_ERR_DOWNLOAD;
    }

    char *data = (char *)malloc((size_t)sz + 1);
    if (!data) { fclose(f); remove(tmp_path); return OL_ERR_OUT_OF_MEMORY; }
    size_t rd = fread(data, 1, (size_t)sz, f);
    data[rd] = '\0';
    fclose(f);
    remove(tmp_path);

    ol_json_value *root = ol_json_parse(data, rd);
    free(data);

    if (!root) {
        printf("  Current version: %s\n", OLALA_VERSION);
        printf("  ✗ Could not parse update information.\n");
        printf("  Visit https://github.com/nicepkg/olala/releases for updates.\n\n");
        return OL_OK;
    }

    const char *tag = ol_json_get_str(root, "tag_name", NULL);
    const char *body = ol_json_get_str(root, "body", "");
    const char *html_url = ol_json_get_str(root, "html_url", "");

    printf("  Current version:  %s\n", OLALA_VERSION);

    if (tag) {
        const char *latest = tag;
        if (latest[0] == 'v') latest++;

        if (strcmp(latest, OLALA_VERSION) == 0) {
            printf("  Latest version:   %s\n", latest);
            printf("  ✓ You are up to date!\n\n");
        } else {
            printf("  Latest version:   %s ← NEW\n", latest);
            printf("\n");
            if (body && body[0] != '\0') {
                char notes[512];
                snprintf(notes, sizeof(notes), "%s", body);
                int lines = 0;
                for (char *p = notes; *p && lines < 3; p++) {
                    if (*p == '\n') lines++;
                    if (lines >= 3) { *p = '\0'; break; }
                }
                printf("  Release notes:\n  %s\n\n", notes);
            }
            if (html_url && html_url[0] != '\0')
                printf("  Download: %s\n\n", html_url);
        }
    } else {
        printf("  ✗ No releases found.\n");
        printf("  Visit https://github.com/nicepkg/olala/releases\n\n");
    }

    ol_json_free(root);
    return OL_OK;
}
