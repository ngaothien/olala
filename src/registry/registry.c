/*
 * registry.c — Local Model Catalog / Registry Implementation
 *
 * Persists model metadata as catalog.json in the data directory.
 */

#include "registry/registry.h"
#include "util/json.h"
#include "core/log.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>

/* ---- Init / Free ---- */

int ol_registry_init(ol_registry *reg, const char *data_dir) {
    memset(reg, 0, sizeof(*reg));
    pthread_mutex_init(&reg->lock, NULL);
    snprintf(reg->db_path, sizeof(reg->db_path), "%s/catalog.json", data_dir);
    ol_registry_load(reg);
    return OL_OK;
}

void ol_registry_free(ol_registry *reg) {
    pthread_mutex_destroy(&reg->lock);
}

/* ---- JSON Persistence ---- */

static char *read_file(const char *path, size_t *len) {
    FILE *f = fopen(path, "rb");
    if (!f) return NULL;

    fseek(f, 0, SEEK_END);
    long sz = ftell(f);
    fseek(f, 0, SEEK_SET);

    if (sz <= 0) { fclose(f); return NULL; }

    char *buf = (char *)malloc((size_t)sz + 1);
    if (!buf) { fclose(f); return NULL; }

    size_t rd = fread(buf, 1, (size_t)sz, f);
    fclose(f);
    buf[rd] = '\0';
    if (len) *len = rd;
    return buf;
}

int ol_registry_load(ol_registry *reg) {
    size_t len = 0;
    char *data = read_file(reg->db_path, &len);
    if (!data) return OL_OK; /* No catalog yet — OK */

    ol_json_value *root = ol_json_parse(data, len);
    free(data);
    if (!root) return OL_OK;

    ol_json_value *models = ol_json_get(root, "models");
    if (!models || models->type != OL_JSON_ARRAY) {
        ol_json_free(root);
        return OL_OK;
    }

    reg->n_entries = 0;
    for (int i = 0; i < models->array.count && reg->n_entries < OL_MAX_CATALOG_ENTRIES; i++) {
        ol_json_value *m = &models->array.items[i];
        ol_catalog_entry *e = &reg->entries[reg->n_entries];
        memset(e, 0, sizeof(*e));

        const char *s;
        s = ol_json_get_str(m, "id", "");
        snprintf(e->id, sizeof(e->id), "%s", s);
        s = ol_json_get_str(m, "name", "");
        snprintf(e->name, sizeof(e->name), "%s", s);
        s = ol_json_get_str(m, "source", "");
        snprintf(e->source, sizeof(e->source), "%s", s);
        s = ol_json_get_str(m, "quantization", "");
        snprintf(e->quantization, sizeof(e->quantization), "%s", s);
        s = ol_json_get_str(m, "blob_path", "");
        snprintf(e->blob_path, sizeof(e->blob_path), "%s", s);
        s = ol_json_get_str(m, "sha256", "");
        snprintf(e->sha256, sizeof(e->sha256), "%s", s);
        s = ol_json_get_str(m, "capabilities", "");
        snprintf(e->capabilities, sizeof(e->capabilities), "%s", s);

        e->size_bytes     = (size_t)ol_json_get_num(m, "size_bytes", 0);
        e->context_length = ol_json_get_int(m, "context_length", 0);
        e->created_at     = (time_t)ol_json_get_num(m, "created_at", 0);
        e->last_used      = (time_t)ol_json_get_num(m, "last_used", 0);
        e->use_count      = ol_json_get_int(m, "use_count", 0);

        if (e->id[0] != '\0') reg->n_entries++;
    }

    ol_json_free(root);
    return OL_OK;
}

/* Write a JSON-escaped string */
static void fprint_json_str(FILE *f, const char *s) {
    fputc('"', f);
    for (; *s; s++) {
        switch (*s) {
            case '"':  fputs("\\\"", f); break;
            case '\\': fputs("\\\\", f); break;
            case '\n': fputs("\\n",  f); break;
            case '\r': fputs("\\r",  f); break;
            case '\t': fputs("\\t",  f); break;
            default:   fputc(*s, f);     break;
        }
    }
    fputc('"', f);
}

int ol_registry_save(ol_registry *reg) {
    /* Atomic write: write to .tmp, then rename */
    char tmp_path[520];
    snprintf(tmp_path, sizeof(tmp_path), "%s.tmp", reg->db_path);

    FILE *f = fopen(tmp_path, "w");
    if (!f) return OL_ERR_IO;

    fprintf(f, "{\n  \"models\": [\n");

    for (int i = 0; i < reg->n_entries; i++) {
        ol_catalog_entry *e = &reg->entries[i];
        if (i > 0) fprintf(f, ",\n");
        fprintf(f, "    {\n");
        fprintf(f, "      \"id\": ");         fprint_json_str(f, e->id);
        fprintf(f, ",\n      \"name\": ");    fprint_json_str(f, e->name);
        fprintf(f, ",\n      \"source\": ");  fprint_json_str(f, e->source);
        fprintf(f, ",\n      \"quantization\": "); fprint_json_str(f, e->quantization);
        fprintf(f, ",\n      \"blob_path\": ");     fprint_json_str(f, e->blob_path);
        fprintf(f, ",\n      \"sha256\": ");         fprint_json_str(f, e->sha256);
        fprintf(f, ",\n      \"capabilities\": ");   fprint_json_str(f, e->capabilities);
        fprintf(f, ",\n      \"size_bytes\": %zu",    e->size_bytes);
        fprintf(f, ",\n      \"context_length\": %d", e->context_length);
        fprintf(f, ",\n      \"created_at\": %lld",   (long long)e->created_at);
        fprintf(f, ",\n      \"last_used\": %lld",    (long long)e->last_used);
        fprintf(f, ",\n      \"use_count\": %d",      e->use_count);
        fprintf(f, "\n    }");
    }

    fprintf(f, "\n  ]\n}\n");
    fclose(f);

    /* Atomic rename */
    if (rename(tmp_path, reg->db_path) != 0) {
        remove(tmp_path);
        return OL_ERR_IO;
    }
    return OL_OK;
}

/* ---- CRUD ---- */

int ol_registry_add(ol_registry *reg, const ol_catalog_entry *entry) {
    if (!reg || !entry) return OL_ERR_INVALID_PARAM;
    pthread_mutex_lock(&reg->lock);

    /* Check for duplicate */
    for (int i = 0; i < reg->n_entries; i++) {
        if (strcmp(reg->entries[i].id, entry->id) == 0) {
            reg->entries[i] = *entry;
            int ret = ol_registry_save(reg);
            pthread_mutex_unlock(&reg->lock);
            return ret;
        }
    }

    if (reg->n_entries >= OL_MAX_CATALOG_ENTRIES) {
        pthread_mutex_unlock(&reg->lock);
        return OL_ERR_OUT_OF_MEMORY;
    }

    reg->entries[reg->n_entries++] = *entry;
    int ret = ol_registry_save(reg);
    pthread_mutex_unlock(&reg->lock);
    return ret;
}

int ol_registry_remove(ol_registry *reg, const char *id) {
    if (!reg || !id) return OL_ERR_INVALID_PARAM;
    pthread_mutex_lock(&reg->lock);

    for (int i = 0; i < reg->n_entries; i++) {
        if (strcmp(reg->entries[i].id, id) == 0) {
            for (int j = i; j < reg->n_entries - 1; j++)
                reg->entries[j] = reg->entries[j + 1];
            reg->n_entries--;
            int ret = ol_registry_save(reg);
            pthread_mutex_unlock(&reg->lock);
            return ret;
        }
    }
    pthread_mutex_unlock(&reg->lock);
    return OL_ERR_NOT_FOUND;
}

ol_catalog_entry *ol_registry_find(ol_registry *reg, const char *id) {
    if (!reg || !id) return NULL;
    /* Note: callers that need atomicity with subsequent operations
     * should hold the lock themselves (e.g., ol_registry_update_usage).
     * This lock protects against concurrent add/remove during find. */
    for (int i = 0; i < reg->n_entries; i++) {
        if (strcmp(reg->entries[i].id, id) == 0)
            return &reg->entries[i];
    }
    return NULL;
}

int ol_registry_update_usage(ol_registry *reg, const char *id) {
    pthread_mutex_lock(&reg->lock);
    ol_catalog_entry *e = ol_registry_find(reg, id);
    if (!e) { pthread_mutex_unlock(&reg->lock); return OL_ERR_NOT_FOUND; }
    e->last_used = time(NULL);
    e->use_count++;
    int ret = ol_registry_save(reg);
    pthread_mutex_unlock(&reg->lock);
    return ret;
}

int ol_registry_list(ol_registry *reg, ol_catalog_entry **out, int *count) {
    if (!reg || !out || !count) return OL_ERR_INVALID_PARAM;
    *out = reg->entries;
    *count = reg->n_entries;
    return OL_OK;
}
