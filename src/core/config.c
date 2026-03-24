/*
 * config.c — Configuration Manager Implementation
 */

#include "core/config.h"
#include "olala.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>

#ifdef OLALA_PLATFORM_WINDOWS
#include <direct.h>
#include <shlobj.h>
#define mkdir_p(path) _mkdir(path)
#else
#include <unistd.h>
#include <pwd.h>
#define mkdir_p(path) mkdir(path, 0755)
#endif

static char g_config_dir[512] = {0};

const char *ol_config_dir(void) {
    if (g_config_dir[0]) return g_config_dir;

    /* Check OLALA_HOME env first */
    const char *env = getenv("OLALA_HOME");
    if (env && env[0]) {
        snprintf(g_config_dir, sizeof(g_config_dir), "%s", env);
        return g_config_dir;
    }

    /* Default: ~/.olala */
    const char *home = getenv("HOME");
#ifdef OLALA_PLATFORM_WINDOWS
    if (!home) home = getenv("USERPROFILE");
#else
    if (!home) {
        struct passwd *pw = getpwuid(getuid());
        if (pw) home = pw->pw_dir;
    }
#endif
    if (!home) home = "/tmp";

    snprintf(g_config_dir, sizeof(g_config_dir), "%s/.olala", home);
    return g_config_dir;
}

void ol_config_defaults(ol_config *cfg) {
    memset(cfg, 0, sizeof(*cfg));

    snprintf(cfg->models_dir, sizeof(cfg->models_dir),
             "%s/models", ol_config_dir());
    snprintf(cfg->log_file, sizeof(cfg->log_file),
             "%s/logs/olala.log", ol_config_dir());

    strncpy(cfg->log_level_str, "info", sizeof(cfg->log_level_str));
    cfg->log_level = 1; /* OL_LOG_INFO */

    strncpy(cfg->host, OL_DEFAULT_HOST, sizeof(cfg->host));
    cfg->port               = OL_DEFAULT_PORT;
    cfg->max_connections     = OL_DEFAULT_MAX_CONN;
    cfg->request_timeout_ms  = 300000; /* 5 minutes */

    cfg->default_ctx        = OL_DEFAULT_CTX;
    cfg->default_threads    = OL_DEFAULT_THREADS;
    cfg->default_gpu_layers = OL_DEFAULT_GPU_LAYERS;
    cfg->default_temp       = OL_DEFAULT_TEMP;
    cfg->default_top_p      = OL_DEFAULT_TOP_P;
    cfg->default_top_k      = OL_DEFAULT_TOP_K;
    cfg->default_batch      = OL_DEFAULT_BATCH;
    cfg->default_max_tokens = OL_DEFAULT_MAX_TOKENS;

    cfg->max_ram_bytes  = 0; /* no limit */
    cfg->max_vram_bytes = 0;
}

int ol_config_load(ol_config *cfg, const char *filepath) {
    /* Start with defaults */
    ol_config_defaults(cfg);

    if (!filepath || !filepath[0]) {
        /* Use default config path */
        char default_path[600];
        snprintf(default_path, sizeof(default_path),
                 "%s/config.toml", ol_config_dir());
        filepath = default_path;
    }

    FILE *fp = fopen(filepath, "r");
    if (!fp) {
        /* Config file not found is OK — use defaults */
        return OL_OK;
    }

    /* Simple key=value parser (handles basic TOML without sections for now) */
    char line[1024];
    while (fgets(line, sizeof(line), fp)) {
        /* Skip comments and empty lines */
        char *p = line;
        while (*p == ' ' || *p == '\t') p++;
        if (*p == '#' || *p == '\n' || *p == '\0' || *p == '[') continue;

        /* Parse key = value */
        char key[128], val[512];
        if (sscanf(p, "%127[^= ] = %511[^\n]", key, val) == 2) {
            /* Strip quotes */
            size_t vlen = strlen(val);
            if (vlen >= 2 && val[0] == '"' && val[vlen-1] == '"') {
                memmove(val, val+1, vlen-2);
                val[vlen-2] = '\0';
            }

            if (strcmp(key, "host") == 0)
                strncpy(cfg->host, val, sizeof(cfg->host)-1);
            else if (strcmp(key, "port") == 0)
                cfg->port = atoi(val);
            else if (strcmp(key, "log_level") == 0)
                strncpy(cfg->log_level_str, val, sizeof(cfg->log_level_str)-1);
            else if (strcmp(key, "models_dir") == 0)
                strncpy(cfg->models_dir, val, sizeof(cfg->models_dir)-1);
            else if (strcmp(key, "default_ctx") == 0)
                cfg->default_ctx = atoi(val);
            else if (strcmp(key, "default_threads") == 0)
                cfg->default_threads = atoi(val);
            else if (strcmp(key, "default_gpu_layers") == 0)
                cfg->default_gpu_layers = atoi(val);
        }
    }

    fclose(fp);
    return OL_OK;
}

static int mkdirs(const char *path) {
    char tmp[512];
    snprintf(tmp, sizeof(tmp), "%s", path);

    for (char *p = tmp + 1; *p; p++) {
        if (*p == '/') {
            *p = '\0';
            mkdir_p(tmp);
            *p = '/';
        }
    }
    return mkdir_p(tmp);
}

int ol_config_ensure_dirs(const ol_config *cfg) {
    mkdirs(ol_config_dir());

    char path[600];

    /* models/blobs */
    snprintf(path, sizeof(path), "%s/blobs", cfg->models_dir);
    mkdirs(path);

    /* models/manifests */
    snprintf(path, sizeof(path), "%s/manifests", cfg->models_dir);
    mkdirs(path);

    /* vectors */
    snprintf(path, sizeof(path), "%s/vectors", ol_config_dir());
    mkdirs(path);

    /* lora */
    snprintf(path, sizeof(path), "%s/lora", ol_config_dir());
    mkdirs(path);

    /* logs */
    snprintf(path, sizeof(path), "%s/logs", ol_config_dir());
    mkdirs(path);

    return OL_OK;
}
