/*
 * cmd_pull.c — `olala pull` Command
 *
 * Downloads GGUF models from HuggingFace Hub.
 * Supports:
 *   olala pull <repo>/<model>           — download from HuggingFace
 *   olala pull <repo>/<model> -f <file> — download specific GGUF file
 */

#include "cli/cli.h"
#include "util/http_client.h"
#include "util/progress.h"
#include "util/platform.h"
#include "util/json.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

/* Build HuggingFace download URL */
static int build_hf_url(const char *repo, const char *filename,
                         char *url, size_t url_size) {
    /* Format: https://huggingface.co/{repo}/resolve/main/{filename} */
    int n = snprintf(url, url_size,
                     "https://huggingface.co/%s/resolve/main/%s",
                     repo, filename);
    return (n > 0 && (size_t)n < url_size) ? OL_OK : OL_ERR_INVALID_PARAM;
}

/* Find the first GGUF file from an HF repo listing */
static int find_gguf_file(const char *repo, char *out, size_t out_size) {
    /*
     * Simple approach: try known common GGUF filenames in order of preference
     * (Q4_K_M is a good default balance of quality/size)
     */
    const char *preferred_quants[] = {
        "Q4_K_M",  "Q5_K_M", "Q4_K_S", "Q8_0",
        "Q6_K",    "Q5_K_S", "Q3_K_M", "Q2_K",
        NULL
    };

    /* Extract model name from repo (e.g., "TheBloke/Llama-2-7B-Chat-GGUF" → "llama-2-7b-chat") */
    const char *slash = strrchr(repo, '/');
    const char *model_name = slash ? slash + 1 : repo;

    /* Try each quantization */
    for (int i = 0; preferred_quants[i]; i++) {
        snprintf(out, out_size, "%s.%s.gguf",
                 model_name, preferred_quants[i]);

        /* Lowercase first part */
        for (char *p = out; *p && *p != '.'; p++) {
            if (*p >= 'A' && *p <= 'Z') *p = *p + 32;
        }

        /* Check if URL is valid (we'll try downloading) */
        return OL_OK;
    }

    return OL_ERR_NOT_FOUND;
}

static void download_progress_cb(size_t downloaded, size_t total, void *ud) {
    ol_progress *prog = (ol_progress *)ud;
    if (total > 0 && prog->total == 0) {
        prog->total = total;
    }
    ol_progress_update(prog, downloaded);
}

int ol_cmd_pull(ol_app *app, int argc, char **argv) {
    if (argc < 1) {
        fprintf(stderr,
            "\n  olala pull — Download Models\n"
            "  ═══════════════════════════\n\n"
            "  Usage:\n"
            "    olala pull <repo/model>              Download GGUF model\n"
            "    olala pull <repo/model> -f <file>    Download specific file\n\n"
            "  Examples:\n"
            "    olala pull TheBloke/Llama-2-7B-Chat-GGUF\n"
            "    olala pull bartowski/Meta-Llama-3-8B-Instruct-GGUF -f Meta-Llama-3-8B-Instruct-Q4_K_M.gguf\n"
            "\n");
        return OL_ERR_INVALID_PARAM;
    }

    const char *repo = argv[0];
    const char *filename = NULL;

    for (int i = 1; i < argc; i++) {
        if ((strcmp(argv[i], "-f") == 0 || strcmp(argv[i], "--file") == 0) && i + 1 < argc) {
            filename = argv[++i];
        }
    }

    /* Determine filename */
    char fn_buf[256];
    if (!filename) {
        if (find_gguf_file(repo, fn_buf, sizeof(fn_buf)) != OL_OK) {
            fprintf(stderr, "Error: could not determine GGUF filename.\n"
                            "Use -f <filename> to specify.\n");
            return OL_ERR_NOT_FOUND;
        }
        filename = fn_buf;
    }

    /* Build URL */
    char url[1024];
    if (build_hf_url(repo, filename, url, sizeof(url)) != OL_OK) {
        fprintf(stderr, "Error: failed to build download URL\n");
        return OL_ERR_INVALID_PARAM;
    }

    /* Output path */
    char out_path[1024];
    snprintf(out_path, sizeof(out_path), "%s/%s",
             app->config.models_dir, filename);

    /* Check if already exists */
    struct stat st;
    if (stat(out_path, &st) == 0 && st.st_size > 0) {
        fprintf(stderr, "  Model already exists: %s (%.1f GB)\n",
                out_path, (double)st.st_size / (1024.0*1024.0*1024.0));
        fprintf(stderr, "  Use 'olala run %s' to start.\n", out_path);
        return OL_OK;
    }

    /* Create model directory */
    ol_mkdirs(app->config.models_dir);

    fprintf(stderr, "\n  Pulling %s/%s\n", repo, filename);
    fprintf(stderr, "  URL: %s\n", url);
    fprintf(stderr, "  Destination: %s\n\n", out_path);

    /* Download */
    ol_progress progress;
    ol_progress_init(&progress, filename, 0);

    int err = ol_http_download(url, out_path, download_progress_cb, &progress);

    ol_progress_finish(&progress);

    if (err != OL_OK) {
        fprintf(stderr, "\n  ✗ Download failed: %s\n", ol_error_message(err));
        /* Clean up partial download */
        unlink(out_path);
        return err;
    }

    /* Verify file */
    if (stat(out_path, &st) != 0 || st.st_size == 0) {
        fprintf(stderr, "\n  ✗ Downloaded file is empty or missing\n");
        unlink(out_path);
        return OL_ERR_IO;
    }

    fprintf(stderr, "\n  ✓ Downloaded: %s (%.1f GB)\n",
            filename, (double)st.st_size / (1024.0*1024.0*1024.0));
    fprintf(stderr, "  Run: olala run %s\n\n", out_path);

    return OL_OK;
}
