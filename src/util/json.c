/*
 * json.c — Minimal JSON Parser/Writer Implementation
 */

#include "util/json.h"
#include <stdlib.h>
#include <string.h>
#include <stdio.h>
#include <ctype.h>

/* ============================================================================
 * Parser
 * ========================================================================= */

typedef struct {
    const char *src;
    size_t      len;
    size_t      pos;
    int         depth;
} parser_t;

#define OL_JSON_MAX_DEPTH 64

/* Safe realloc: returns NULL on failure without leaking original */
static void *safe_realloc(void *ptr, size_t new_size) {
    void *newp = realloc(ptr, new_size);
    if (!newp) free(ptr);
    return newp;
}

static void skip_ws(parser_t *p) {
    while (p->pos < p->len && isspace((unsigned char)p->src[p->pos]))
        p->pos++;
}

static char peek(parser_t *p) {
    skip_ws(p);
    return (p->pos < p->len) ? p->src[p->pos] : '\0';
}

static char next(parser_t *p) {
    skip_ws(p);
    return (p->pos < p->len) ? p->src[p->pos++] : '\0';
}

static ol_json_value *parse_value(parser_t *p);

static char *parse_string_raw(parser_t *p) {
    if (next(p) != '"') return NULL;

    size_t cap = 64;
    char *buf = (char *)malloc(cap);
    if (!buf) return NULL;
    size_t len = 0;

    while (p->pos < p->len && p->src[p->pos] != '"') {
        char c = p->src[p->pos++];
        if (c == '\\' && p->pos < p->len) {
            char esc = p->src[p->pos++];
            switch (esc) {
                case '"':  c = '"';  break;
                case '\\': c = '\\'; break;
                case '/':  c = '/';  break;
                case 'n':  c = '\n'; break;
                case 't':  c = '\t'; break;
                case 'r':  c = '\r'; break;
                case 'b':  c = '\b'; break;
                case 'f':  c = '\f'; break;
                default:   c = esc;  break;
            }
        }
        if (len + 1 >= cap) {
            cap *= 2;
            buf = (char *)safe_realloc(buf, cap);
            if (!buf) return NULL;
        }
        buf[len++] = c;
    }
    p->pos++; /* skip closing quote */
    buf[len] = '\0';

    return buf;
}

static ol_json_value *parse_string(parser_t *p) {
    char *s = parse_string_raw(p);
    if (!s) return NULL;

    ol_json_value *v = (ol_json_value *)calloc(1, sizeof(*v));
    v->type = OL_JSON_STRING;
    v->string.data = s;
    v->string.len  = strlen(s);
    return v;
}

static ol_json_value *parse_number(parser_t *p) {
    skip_ws(p);
    size_t start = p->pos;

    if (p->src[p->pos] == '-') p->pos++;
    while (p->pos < p->len && isdigit((unsigned char)p->src[p->pos])) p->pos++;
    if (p->pos < p->len && p->src[p->pos] == '.') {
        p->pos++;
        while (p->pos < p->len && isdigit((unsigned char)p->src[p->pos])) p->pos++;
    }
    if (p->pos < p->len && (p->src[p->pos] == 'e' || p->src[p->pos] == 'E')) {
        p->pos++;
        if (p->pos < p->len && (p->src[p->pos] == '+' || p->src[p->pos] == '-')) p->pos++;
        while (p->pos < p->len && isdigit((unsigned char)p->src[p->pos])) p->pos++;
    }

    char tmp[64];
    size_t nlen = p->pos - start;
    if (nlen >= sizeof(tmp)) nlen = sizeof(tmp) - 1;
    memcpy(tmp, p->src + start, nlen);
    tmp[nlen] = '\0';

    ol_json_value *v = (ol_json_value *)calloc(1, sizeof(*v));
    v->type   = OL_JSON_NUMBER;
    v->number = atof(tmp);
    return v;
}

static ol_json_value *parse_array(parser_t *p) {
    next(p); /* skip [ */

    if (p->depth >= OL_JSON_MAX_DEPTH) return NULL;
    p->depth++;

    ol_json_value *v = (ol_json_value *)calloc(1, sizeof(*v));
    if (!v) return NULL;
    v->type = OL_JSON_ARRAY;

    int cap = 8;
    v->array.items = (ol_json_value *)calloc(cap, sizeof(ol_json_value));
    if (!v->array.items) { free(v); return NULL; }
    v->array.count = 0;

    while (peek(p) != ']' && peek(p) != '\0') {
        if (v->array.count > 0) next(p); /* skip comma */

        ol_json_value *item = parse_value(p);
        if (!item) break;

        if (v->array.count >= cap) {
            cap *= 2;
            ol_json_value *new_items = (ol_json_value *)realloc(v->array.items, cap * sizeof(ol_json_value));
            if (!new_items) break;
            v->array.items = new_items;
        }
        v->array.items[v->array.count++] = *item;
        free(item);
    }
    next(p); /* skip ] */
    p->depth--;
    return v;
}

static ol_json_value *parse_object(parser_t *p) {
    next(p); /* skip { */

    if (p->depth >= OL_JSON_MAX_DEPTH) return NULL;
    p->depth++;

    ol_json_value *v = (ol_json_value *)calloc(1, sizeof(*v));
    if (!v) return NULL;
    v->type = OL_JSON_OBJECT;

    int cap = 8;
    v->object.pairs = (ol_json_kv *)calloc(cap, sizeof(ol_json_kv));
    if (!v->object.pairs) { free(v); return NULL; }
    v->object.count = 0;

    while (peek(p) != '}' && peek(p) != '\0') {
        if (v->object.count > 0) next(p); /* skip comma */

        char *key = parse_string_raw(p);
        if (!key) break;

        next(p); /* skip : */

        ol_json_value *val = parse_value(p);
        if (!val) { free(key); break; }

        if (v->object.count >= cap) {
            cap *= 2;
            ol_json_kv *new_pairs = (ol_json_kv *)realloc(v->object.pairs, cap * sizeof(ol_json_kv));
            if (!new_pairs) { free(key); break; }
            v->object.pairs = new_pairs;
        }
        v->object.pairs[v->object.count].key   = key;
        v->object.pairs[v->object.count].value  = *val;
        v->object.count++;
        free(val);
    }
    next(p); /* skip } */
    p->depth--;
    return v;
}

static ol_json_value *parse_value(parser_t *p) {
    char c = peek(p);

    if (c == '"') return parse_string(p);
    if (c == '{') return parse_object(p);
    if (c == '[') return parse_array(p);
    if (c == '-' || isdigit((unsigned char)c)) return parse_number(p);

    /* true, false, null */
    if (strncmp(p->src + p->pos, "true", 4) == 0) {
        p->pos += 4;
        ol_json_value *v = (ol_json_value *)calloc(1, sizeof(*v));
        v->type    = OL_JSON_BOOL;
        v->boolean = true;
        return v;
    }
    if (strncmp(p->src + p->pos, "false", 5) == 0) {
        p->pos += 5;
        ol_json_value *v = (ol_json_value *)calloc(1, sizeof(*v));
        v->type    = OL_JSON_BOOL;
        v->boolean = false;
        return v;
    }
    if (strncmp(p->src + p->pos, "null", 4) == 0) {
        p->pos += 4;
        ol_json_value *v = (ol_json_value *)calloc(1, sizeof(*v));
        v->type = OL_JSON_NULL;
        return v;
    }

    return NULL;
}

ol_json_value *ol_json_parse(const char *json, size_t len) {
    if (!json) return NULL;
    if (len == 0) len = strlen(json);
    parser_t p = {json, len, 0, 0};
    return parse_value(&p);
}

void ol_json_free(ol_json_value *val) {
    if (!val) return;

    switch (val->type) {
    case OL_JSON_STRING:
        free(val->string.data);
        break;
    case OL_JSON_ARRAY:
        for (int i = 0; i < val->array.count; i++) {
            ol_json_value tmp = val->array.items[i];
            ol_json_free(&tmp);
        }
        free(val->array.items);
        break;
    case OL_JSON_OBJECT:
        for (int i = 0; i < val->object.count; i++) {
            free(val->object.pairs[i].key);
            ol_json_value tmp = val->object.pairs[i].value;
            ol_json_free(&tmp);
        }
        free(val->object.pairs);
        break;
    default:
        break;
    }
}

ol_json_value *ol_json_get(ol_json_value *obj, const char *key) {
    if (!obj || obj->type != OL_JSON_OBJECT) return NULL;
    for (int i = 0; i < obj->object.count; i++) {
        if (strcmp(obj->object.pairs[i].key, key) == 0)
            return &obj->object.pairs[i].value;
    }
    return NULL;
}

const char *ol_json_get_str(ol_json_value *obj, const char *key, const char *def) {
    ol_json_value *v = ol_json_get(obj, key);
    return (v && v->type == OL_JSON_STRING) ? v->string.data : def;
}

double ol_json_get_num(ol_json_value *obj, const char *key, double def) {
    ol_json_value *v = ol_json_get(obj, key);
    return (v && v->type == OL_JSON_NUMBER) ? v->number : def;
}

bool ol_json_get_bool(ol_json_value *obj, const char *key, bool def) {
    ol_json_value *v = ol_json_get(obj, key);
    return (v && v->type == OL_JSON_BOOL) ? v->boolean : def;
}

int ol_json_get_int(ol_json_value *obj, const char *key, int def) {
    ol_json_value *v = ol_json_get(obj, key);
    return (v && v->type == OL_JSON_NUMBER) ? (int)v->number : def;
}

/* ============================================================================
 * Writer
 * ========================================================================= */

static void jw_grow(ol_json_writer *w, size_t needed) {
    while (w->len + needed >= w->cap) {
        w->cap = w->cap ? w->cap * 2 : 256;
        char *newbuf = (char *)realloc(w->buf, w->cap);
        if (!newbuf) return; /* Best-effort: stop growing */
        w->buf = newbuf;
    }
}

static void jw_append(ol_json_writer *w, const char *s, size_t n) {
    jw_grow(w, n + 1);
    memcpy(w->buf + w->len, s, n);
    w->len += n;
    w->buf[w->len] = '\0';
}

static void jw_char(ol_json_writer *w, char c) {
    jw_grow(w, 2);
    w->buf[w->len++] = c;
    w->buf[w->len]   = '\0';
}

static void jw_comma(ol_json_writer *w) {
    if (w->needs_comma) jw_char(w, ',');
    w->needs_comma = false;
}

void ol_jw_init(ol_json_writer *w) {
    memset(w, 0, sizeof(*w));
    /* Pre-allocate 4KB to reduce realloc pressure during SSE streaming */
    w->cap = 4096;
    w->buf = (char *)malloc(w->cap);
    if (w->buf) w->buf[0] = '\0';
}

void ol_jw_free(ol_json_writer *w) {
    free(w->buf);
    memset(w, 0, sizeof(*w));
}

void ol_jw_obj_start(ol_json_writer *w) {
    jw_comma(w);
    jw_char(w, '{');
    w->depth++;
    w->needs_comma = false;
}

void ol_jw_obj_end(ol_json_writer *w) {
    jw_char(w, '}');
    w->depth--;
    w->needs_comma = true;
}

void ol_jw_arr_start(ol_json_writer *w) {
    jw_comma(w);
    jw_char(w, '[');
    w->depth++;
    w->needs_comma = false;
}

void ol_jw_arr_end(ol_json_writer *w) {
    jw_char(w, ']');
    w->depth--;
    w->needs_comma = true;
}

void ol_jw_key(ol_json_writer *w, const char *key) {
    jw_comma(w);
    jw_char(w, '"');
    jw_append(w, key, strlen(key));
    jw_char(w, '"');
    jw_char(w, ':');
    w->needs_comma = false;
}

static void jw_escape_str(ol_json_writer *w, const char *s) {
    jw_char(w, '"');
    if (s) {
        for (; *s; s++) {
            switch (*s) {
                case '"':  jw_append(w, "\\\"", 2); break;
                case '\\': jw_append(w, "\\\\", 2); break;
                case '\n': jw_append(w, "\\n", 2);  break;
                case '\r': jw_append(w, "\\r", 2);  break;
                case '\t': jw_append(w, "\\t", 2);  break;
                case '\b': jw_append(w, "\\b", 2);  break;
                case '\f': jw_append(w, "\\f", 2);  break;
                default:   jw_char(w, *s);           break;
            }
        }
    }
    jw_char(w, '"');
}

void ol_jw_str(ol_json_writer *w, const char *val) {
    jw_comma(w);
    jw_escape_str(w, val);
    w->needs_comma = true;
}

void ol_jw_int(ol_json_writer *w, long long val) {
    jw_comma(w);
    char tmp[32];
    snprintf(tmp, sizeof(tmp), "%lld", val);
    jw_append(w, tmp, strlen(tmp));
    w->needs_comma = true;
}

void ol_jw_num(ol_json_writer *w, double val) {
    jw_comma(w);
    char tmp[64];
    snprintf(tmp, sizeof(tmp), "%.6g", val);
    jw_append(w, tmp, strlen(tmp));
    w->needs_comma = true;
}

void ol_jw_bool(ol_json_writer *w, bool val) {
    jw_comma(w);
    const char *s = val ? "true" : "false";
    jw_append(w, s, strlen(s));
    w->needs_comma = true;
}

void ol_jw_null(ol_json_writer *w) {
    jw_comma(w);
    jw_append(w, "null", 4);
    w->needs_comma = true;
}

void ol_jw_kv_str(ol_json_writer *w, const char *key, const char *val) {
    ol_jw_key(w, key);
    jw_escape_str(w, val);
    w->needs_comma = true;
}

void ol_jw_kv_int(ol_json_writer *w, const char *key, long long val) {
    ol_jw_key(w, key);
    ol_jw_int(w, val);
}

void ol_jw_kv_num(ol_json_writer *w, const char *key, double val) {
    ol_jw_key(w, key);
    ol_jw_num(w, val);
}

void ol_jw_kv_bool(ol_json_writer *w, const char *key, bool val) {
    ol_jw_key(w, key);
    ol_jw_bool(w, val);
}

void ol_jw_kv_null(ol_json_writer *w, const char *key) {
    ol_jw_key(w, key);
    ol_jw_null(w);
}

const char *ol_jw_result(ol_json_writer *w) {
    return w->buf ? w->buf : "";
}
