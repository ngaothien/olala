/*
 * json.h — Minimal JSON Parser/Writer
 */

#ifndef OL_JSON_H
#define OL_JSON_H

#include <stddef.h>
#include <stdbool.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef enum ol_json_type {
    OL_JSON_NULL = 0,
    OL_JSON_BOOL,
    OL_JSON_NUMBER,
    OL_JSON_STRING,
    OL_JSON_ARRAY,
    OL_JSON_OBJECT,
} ol_json_type;

typedef struct ol_json_value {
    ol_json_type  type;
    union {
        bool        boolean;
        double      number;
        struct { char *data; size_t len; } string;
        struct { struct ol_json_value *items; int count; } array;
        struct { struct ol_json_kv *pairs;    int count; } object;
    };
} ol_json_value;

typedef struct ol_json_kv {
    char          *key;
    ol_json_value  value;
} ol_json_kv;

/** Parse JSON string. Returns root value. Caller must call ol_json_free(). */
ol_json_value *ol_json_parse(const char *json, size_t len);

/** Free parsed JSON tree */
void ol_json_free(ol_json_value *val);

/** Get value from object by key. Returns NULL if not found. */
ol_json_value *ol_json_get(ol_json_value *obj, const char *key);

/** Get string value or default */
const char *ol_json_get_str(ol_json_value *obj, const char *key, const char *def);

/** Get number value or default */
double ol_json_get_num(ol_json_value *obj, const char *key, double def);

/** Get bool value or default */
bool ol_json_get_bool(ol_json_value *obj, const char *key, bool def);

/** Get int value or default */
int ol_json_get_int(ol_json_value *obj, const char *key, int def);

/* ---- Writer ---- */

typedef struct ol_json_writer {
    char   *buf;
    size_t  len;
    size_t  cap;
    int     depth;
    bool    needs_comma;
} ol_json_writer;

void ol_jw_init(ol_json_writer *w);
void ol_jw_free(ol_json_writer *w);

void ol_jw_obj_start(ol_json_writer *w);
void ol_jw_obj_end(ol_json_writer *w);
void ol_jw_arr_start(ol_json_writer *w);
void ol_jw_arr_end(ol_json_writer *w);
void ol_jw_key(ol_json_writer *w, const char *key);

void ol_jw_str(ol_json_writer *w, const char *val);
void ol_jw_int(ol_json_writer *w, long long val);
void ol_jw_num(ol_json_writer *w, double val);
void ol_jw_bool(ol_json_writer *w, bool val);
void ol_jw_null(ol_json_writer *w);

/** Convenience: write "key": "value" */
void ol_jw_kv_str(ol_json_writer *w, const char *key, const char *val);
void ol_jw_kv_int(ol_json_writer *w, const char *key, long long val);
void ol_jw_kv_num(ol_json_writer *w, const char *key, double val);
void ol_jw_kv_bool(ol_json_writer *w, const char *key, bool val);
void ol_jw_kv_null(ol_json_writer *w, const char *key);

/** Get the resulting JSON string (null-terminated) */
const char *ol_jw_result(ol_json_writer *w);

#ifdef __cplusplus
}
#endif

#endif /* OL_JSON_H */
