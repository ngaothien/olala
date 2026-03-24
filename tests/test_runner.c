/*
 * test_runner.c — Olala Unit Test Suite
 *
 * Minimal test framework: no dependencies, plain C asserts.
 * Tests: JSON parser, registry CRUD, tool call grammar/parse, HTTP parse.
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <assert.h>

/* Include source-level headers (built with -Isrc -Iinclude) */
#include "util/json.h"
#include "registry/registry.h"
#include "tools/tool_call.h"
#include "util/strings.h"
#include "core/config.h"
#include "util/http_client.h"

/* --- Test framework macros --- */
static int tests_passed = 0;
static int tests_failed = 0;

#define TEST(name) \
    static void test_##name(void)

#define RUN(name) do { \
    printf("  %-48s ", #name); fflush(stdout); \
    test_##name(); \
    tests_passed++; \
    printf("✓\n"); \
} while (0)

#define ASSERT_EQ(a, b) do { \
    if ((a) != (b)) { \
        printf("✗\n    FAIL at %s:%d: %s != %s\n", __FILE__, __LINE__, #a, #b); \
        tests_failed++; return; \
    } \
} while (0)

#define ASSERT_STR_EQ(a, b) do { \
    if (strcmp((a), (b)) != 0) { \
        printf("✗\n    FAIL at %s:%d: \"%s\" != \"%s\"\n", __FILE__, __LINE__, (a), (b)); \
        tests_failed++; return; \
    } \
} while (0)

#define ASSERT_NOT_NULL(p) do { \
    if ((p) == NULL) { \
        printf("✗\n    FAIL at %s:%d: %s is NULL\n", __FILE__, __LINE__, #p); \
        tests_failed++; return; \
    } \
} while (0)

#define ASSERT_NULL(p) do { \
    if ((p) != NULL) { \
        printf("✗\n    FAIL at %s:%d: %s should be NULL\n", __FILE__, __LINE__, #p); \
        tests_failed++; return; \
    } \
} while (0)

#define ASSERT_TRUE(expr) do { \
    if (!(expr)) { \
        printf("✗\n    FAIL at %s:%d: %s is false\n", __FILE__, __LINE__, #expr); \
        tests_failed++; return; \
    } \
} while (0)

/* ============================================================================
 * JSON Parser Tests
 * ========================================================================= */

TEST(json_parse_string) {
    ol_json_value *v = ol_json_parse("{\"key\":\"hello world\"}", 0);
    ASSERT_NOT_NULL(v);
    ASSERT_EQ(v->type, OL_JSON_OBJECT);
    ASSERT_STR_EQ(ol_json_get_str(v, "key", ""), "hello world");
    ol_json_free(v);
}

TEST(json_parse_number) {
    ol_json_value *v = ol_json_parse("{\"n\":42, \"f\":3.14}", 0);
    ASSERT_NOT_NULL(v);
    ASSERT_EQ(ol_json_get_int(v, "n", 0), 42);
    ASSERT_TRUE(ol_json_get_num(v, "f", 0) > 3.13 && ol_json_get_num(v, "f", 0) < 3.15);
    ol_json_free(v);
}

TEST(json_parse_bool) {
    ol_json_value *v = ol_json_parse("{\"t\":true,\"f\":false}", 0);
    ASSERT_NOT_NULL(v);
    ASSERT_EQ(ol_json_get_bool(v, "t", false), true);
    ASSERT_EQ(ol_json_get_bool(v, "f", true), false);
    ol_json_free(v);
}

TEST(json_parse_null) {
    ol_json_value *v = ol_json_parse("{\"x\":null}", 0);
    ASSERT_NOT_NULL(v);
    ol_json_value *x = ol_json_get(v, "x");
    ASSERT_NOT_NULL(x);
    ASSERT_EQ(x->type, OL_JSON_NULL);
    ol_json_free(v);
}

TEST(json_parse_array) {
    ol_json_value *v = ol_json_parse("{\"arr\":[1,2,3]}", 0);
    ASSERT_NOT_NULL(v);
    ol_json_value *arr = ol_json_get(v, "arr");
    ASSERT_NOT_NULL(arr);
    ASSERT_EQ(arr->type, OL_JSON_ARRAY);
    ASSERT_EQ(arr->array.count, 3);
    ol_json_free(v);
}

TEST(json_parse_nested) {
    ol_json_value *v = ol_json_parse("{\"a\":{\"b\":{\"c\":\"deep\"}}}", 0);
    ASSERT_NOT_NULL(v);
    ol_json_value *a = ol_json_get(v, "a");
    ASSERT_NOT_NULL(a);
    ol_json_value *b = ol_json_get(a, "b");
    ASSERT_NOT_NULL(b);
    ASSERT_STR_EQ(ol_json_get_str(b, "c", ""), "deep");
    ol_json_free(v);
}

TEST(json_parse_escape) {
    ol_json_value *v = ol_json_parse("{\"s\":\"hello\\nworld\"}", 0);
    ASSERT_NOT_NULL(v);
    ASSERT_STR_EQ(ol_json_get_str(v, "s", ""), "hello\nworld");
    ol_json_free(v);
}

TEST(json_parse_empty_object) {
    ol_json_value *v = ol_json_parse("{}", 0);
    ASSERT_NOT_NULL(v);
    ASSERT_EQ(v->type, OL_JSON_OBJECT);
    ASSERT_EQ(v->object.count, 0);
    ol_json_free(v);
}

TEST(json_parse_empty_array) {
    ol_json_value *v = ol_json_parse("[]", 0);
    ASSERT_NOT_NULL(v);
    ASSERT_EQ(v->type, OL_JSON_ARRAY);
    ASSERT_EQ(v->array.count, 0);
    ol_json_free(v);
}

TEST(json_parse_invalid) {
    ol_json_value *v = ol_json_parse("not json at all", 0);
    ASSERT_NULL(v);
}

TEST(json_get_defaults) {
    ol_json_value *v = ol_json_parse("{}", 0);
    ASSERT_NOT_NULL(v);
    ASSERT_STR_EQ(ol_json_get_str(v, "missing", "default"), "default");
    ASSERT_EQ(ol_json_get_int(v, "missing", 42), 42);
    ASSERT_EQ(ol_json_get_bool(v, "missing", true), true);
    ol_json_free(v);
}

/* JSON Writer Tests */
TEST(json_writer) {
    ol_json_writer w;
    ol_jw_init(&w);
    ol_jw_obj_start(&w);
    ol_jw_kv_str(&w, "name", "olala");
    ol_jw_kv_int(&w, "version", 1);
    ol_jw_kv_bool(&w, "ok", true);
    ol_jw_kv_null(&w, "nothing");
    ol_jw_obj_end(&w);

    const char *result = ol_jw_result(&w);
    ASSERT_NOT_NULL(result);

    /* Verify it's valid JSON by re-parsing */
    ol_json_value *v = ol_json_parse(result, 0);
    ASSERT_NOT_NULL(v);
    ASSERT_STR_EQ(ol_json_get_str(v, "name", ""), "olala");
    ASSERT_EQ(ol_json_get_int(v, "version", 0), 1);
    ASSERT_EQ(ol_json_get_bool(v, "ok", false), true);
    ol_json_free(v);
    ol_jw_free(&w);
}

TEST(json_writer_array) {
    ol_json_writer w;
    ol_jw_init(&w);
    ol_jw_arr_start(&w);
    ol_jw_int(&w, 1);
    ol_jw_int(&w, 2);
    ol_jw_str(&w, "three");
    ol_jw_arr_end(&w);

    const char *result = ol_jw_result(&w);
    ol_json_value *v = ol_json_parse(result, 0);
    ASSERT_NOT_NULL(v);
    ASSERT_EQ(v->type, OL_JSON_ARRAY);
    ASSERT_EQ(v->array.count, 3);
    ol_json_free(v);
    ol_jw_free(&w);
}

/* ============================================================================
 * Registry Tests
 * ========================================================================= */

TEST(registry_init_and_free) {
    ol_registry reg;
    int err = ol_registry_init(&reg, "/tmp/olala_test");
    ASSERT_EQ(err, OL_OK);
    ASSERT_EQ(reg.n_entries, 0);
    ol_registry_free(&reg);
}

TEST(registry_add_and_find) {
    ol_registry reg;
    ol_registry_init(&reg, "/tmp/olala_test");

    ol_catalog_entry entry;
    memset(&entry, 0, sizeof(entry));
    snprintf(entry.id, sizeof(entry.id), "test-model");
    snprintf(entry.name, sizeof(entry.name), "Test Model");
    entry.size_bytes = 1024;

    int err = ol_registry_add(&reg, &entry);
    ASSERT_EQ(err, OL_OK);
    ASSERT_EQ(reg.n_entries, 1);

    ol_catalog_entry *found = ol_registry_find(&reg, "test-model");
    ASSERT_NOT_NULL(found);
    ASSERT_STR_EQ(found->name, "Test Model");
    ASSERT_EQ((int)found->size_bytes, 1024);

    ol_registry_free(&reg);
    remove("/tmp/olala_test/catalog.json");
}

TEST(registry_remove) {
    ol_registry reg;
    ol_registry_init(&reg, "/tmp/olala_test");

    ol_catalog_entry e1 = {0}, e2 = {0};
    snprintf(e1.id, sizeof(e1.id), "model-a");
    snprintf(e2.id, sizeof(e2.id), "model-b");
    ol_registry_add(&reg, &e1);
    ol_registry_add(&reg, &e2);
    ASSERT_EQ(reg.n_entries, 2);

    int err = ol_registry_remove(&reg, "model-a");
    ASSERT_EQ(err, OL_OK);
    ASSERT_EQ(reg.n_entries, 1);
    ASSERT_NULL(ol_registry_find(&reg, "model-a"));
    ASSERT_NOT_NULL(ol_registry_find(&reg, "model-b"));

    ol_registry_free(&reg);
    remove("/tmp/olala_test/catalog.json");
}

TEST(registry_update_usage) {
    ol_registry reg;
    ol_registry_init(&reg, "/tmp/olala_test");

    ol_catalog_entry entry = {0};
    snprintf(entry.id, sizeof(entry.id), "usage-model");
    ol_registry_add(&reg, &entry);

    ol_registry_update_usage(&reg, "usage-model");
    ol_catalog_entry *found = ol_registry_find(&reg, "usage-model");
    ASSERT_NOT_NULL(found);
    ASSERT_EQ(found->use_count, 1);
    ASSERT_TRUE(found->last_used > 0);

    ol_registry_free(&reg);
    remove("/tmp/olala_test/catalog.json");
}

TEST(registry_persistence) {
    /* Write */
    {
        ol_registry reg;
        ol_registry_init(&reg, "/tmp/olala_test");

        ol_catalog_entry entry = {0};
        snprintf(entry.id, sizeof(entry.id), "persist-model");
        snprintf(entry.name, sizeof(entry.name), "Persistent");
        entry.size_bytes = 999;
        ol_registry_add(&reg, &entry);
        ol_registry_free(&reg);
    }
    /* Read back */
    {
        ol_registry reg;
        ol_registry_init(&reg, "/tmp/olala_test");
        ASSERT_EQ(reg.n_entries, 1);

        ol_catalog_entry *found = ol_registry_find(&reg, "persist-model");
        ASSERT_NOT_NULL(found);
        ASSERT_STR_EQ(found->name, "Persistent");
        ASSERT_EQ((int)found->size_bytes, 999);

        ol_registry_free(&reg);
    }
    remove("/tmp/olala_test/catalog.json");
}

TEST(registry_find_not_found) {
    ol_registry reg;
    ol_registry_init(&reg, "/tmp/olala_test");
    ASSERT_NULL(ol_registry_find(&reg, "nonexistent"));
    ol_registry_free(&reg);
}

/* ============================================================================
 * Tool Call Tests
 * ========================================================================= */

TEST(tool_grammar_single) {
    ol_tool_def tool;
    memset(&tool, 0, sizeof(tool));
    snprintf(tool.name, sizeof(tool.name), "get_weather");
    snprintf(tool.description, sizeof(tool.description), "Get weather");
    tool.n_params = 2;
    snprintf(tool.params[0].name, sizeof(tool.params[0].name), "location");
    snprintf(tool.params[0].type, sizeof(tool.params[0].type), "string");
    tool.params[0].required = true;
    snprintf(tool.params[1].name, sizeof(tool.params[1].name), "unit");
    snprintf(tool.params[1].type, sizeof(tool.params[1].type), "string");
    tool.params[1].required = false;

    char grammar[4096];
    int err = ol_tools_build_grammar(&tool, 1, grammar, sizeof(grammar));
    ASSERT_EQ(err, OL_OK);
    ASSERT_TRUE(strlen(grammar) > 50);
    ASSERT_TRUE(strstr(grammar, "get_weather") != NULL);
    ASSERT_TRUE(strstr(grammar, "tool-call") != NULL);
}

TEST(tool_grammar_multiple) {
    ol_tool_def tools[2];
    memset(tools, 0, sizeof(tools));

    snprintf(tools[0].name, sizeof(tools[0].name), "search");
    snprintf(tools[0].description, sizeof(tools[0].description), "Search");
    tools[0].n_params = 1;
    snprintf(tools[0].params[0].name, sizeof(tools[0].params[0].name), "query");
    snprintf(tools[0].params[0].type, sizeof(tools[0].params[0].type), "string");
    tools[0].params[0].required = true;

    snprintf(tools[1].name, sizeof(tools[1].name), "count");
    snprintf(tools[1].description, sizeof(tools[1].description), "Count");
    tools[1].n_params = 1;
    snprintf(tools[1].params[0].name, sizeof(tools[1].params[0].name), "n");
    snprintf(tools[1].params[0].type, sizeof(tools[1].params[0].type), "number");
    tools[1].params[0].required = true;

    char grammar[4096];
    int err = ol_tools_build_grammar(tools, 2, grammar, sizeof(grammar));
    ASSERT_EQ(err, OL_OK);
    ASSERT_TRUE(strstr(grammar, "search") != NULL);
    ASSERT_TRUE(strstr(grammar, "count") != NULL);
}

TEST(tool_parse_single) {
    const char *output = "{\"name\":\"get_weather\",\"arguments\":{\"location\":\"Tokyo\"}}";

    ol_tool_call calls[4];
    int n_calls = 0;
    int err = ol_tools_parse_output(output, calls, &n_calls, 4);
    ASSERT_EQ(err, OL_OK);
    ASSERT_EQ(n_calls, 1);
    ASSERT_STR_EQ(calls[0].name, "get_weather");
    ASSERT_TRUE(strstr(calls[0].arguments, "Tokyo") != NULL);
}

TEST(tool_parse_array) {
    const char *output = "[{\"name\":\"func1\",\"arguments\":{\"a\":\"1\"}},"
                          "{\"name\":\"func2\",\"arguments\":{\"b\":\"2\"}}]";

    ol_tool_call calls[4];
    int n_calls = 0;
    int err = ol_tools_parse_output(output, calls, &n_calls, 4);
    ASSERT_EQ(err, OL_OK);
    ASSERT_EQ(n_calls, 2);
    ASSERT_STR_EQ(calls[0].name, "func1");
    ASSERT_STR_EQ(calls[1].name, "func2");
}

TEST(tool_parse_invalid) {
    ol_tool_call calls[4];
    int n_calls = 0;
    int err = ol_tools_parse_output("not json", calls, &n_calls, 4);
    ASSERT_EQ(err, OL_OK);
    ASSERT_EQ(n_calls, 0);
}

TEST(tool_grammar_no_params) {
    ol_tool_def tool;
    memset(&tool, 0, sizeof(tool));
    snprintf(tool.name, sizeof(tool.name), "ping");
    snprintf(tool.description, sizeof(tool.description), "Ping");
    tool.n_params = 0;
    char grammar[4096];
    int err = ol_tools_build_grammar(&tool, 1, grammar, sizeof(grammar));
    ASSERT_EQ(err, OL_OK);
    ASSERT_TRUE(strstr(grammar, "ping") != NULL);
}

/* ============================================================================
 * String Utility Tests
 * ========================================================================= */

TEST(str_from) {
    ol_str s = ol_str_from("hello");
    ASSERT_EQ((int)s.len, 5);
    ASSERT_TRUE(strncmp(s.data, "hello", 5) == 0);
}

TEST(str_from_null) {
    ol_str s = ol_str_from(NULL);
    ASSERT_NULL(s.data);
    ASSERT_EQ((int)s.len, 0);
}

TEST(str_trim) {
    ol_str s = ol_str_from("  hello  ");
    ol_str t = ol_str_trim(s);
    ASSERT_EQ((int)t.len, 5);
    ASSERT_TRUE(strncmp(t.data, "hello", 5) == 0);
}

TEST(str_trim_empty) {
    ol_str s = ol_str_from("   ");
    ol_str t = ol_str_trim(s);
    ASSERT_EQ((int)t.len, 0);
}

TEST(str_eq) {
    ol_str a = ol_str_from("abc");
    ol_str b = ol_str_from("abc");
    ol_str c = ol_str_from("xyz");
    ASSERT_TRUE(ol_str_eq(a, b));
    ASSERT_TRUE(!ol_str_eq(a, c));
}

TEST(strlcpy_basic) {
    char dst[8];
    ol_strlcpy(dst, "hello world", sizeof(dst));
    ASSERT_STR_EQ(dst, "hello w");
    ASSERT_EQ((int)strlen(dst), 7);
}

TEST(strlcpy_short) {
    char dst[32];
    ol_strlcpy(dst, "hi", sizeof(dst));
    ASSERT_STR_EQ(dst, "hi");
}

TEST(format_size) {
    char buf[32];
    ol_format_size(1024, buf, sizeof(buf));
    ASSERT_TRUE(strlen(buf) > 0);
    ol_format_size(1024ULL * 1024 * 1024 * 5, buf, sizeof(buf));
    ASSERT_TRUE(strstr(buf, "GB") != NULL || strstr(buf, "5") != NULL);
}

/* ============================================================================
 * Config Tests
 * ========================================================================= */

TEST(config_defaults) {
    ol_config cfg;
    ol_config_defaults(&cfg);
    ASSERT_EQ(cfg.port, OL_DEFAULT_PORT);
    ASSERT_EQ(cfg.default_ctx, OL_DEFAULT_CTX);
    ASSERT_TRUE(cfg.default_temp > 0.0);
    ASSERT_TRUE(cfg.default_top_p > 0.0);
}

TEST(config_load_missing_file) {
    ol_config cfg;
    int err = ol_config_load(&cfg, "/tmp/olala_nonexistent_config.toml");
    ASSERT_EQ(err, OL_OK); /* Missing config is OK — defaults used */
    ASSERT_EQ(cfg.port, OL_DEFAULT_PORT);
}

TEST(config_dir) {
    const char *dir = ol_config_dir();
    ASSERT_NOT_NULL(dir);
    ASSERT_TRUE(strlen(dir) > 0);
}

/* ============================================================================
 * Main
 * ========================================================================= */

int main(void) {
    /* Ensure test directory exists */
    (void)system("mkdir -p /tmp/olala_test");

    printf("\n");
    printf("  ╔══════════════════════════════════════════════════╗\n");
    printf("  ║           Olala Test Suite v0.1.0                ║\n");
    printf("  ╚══════════════════════════════════════════════════╝\n");
    printf("\n");

    printf("  JSON Parser\n");
    printf("  ──────────────────────────────────────────────────\n");
    RUN(json_parse_string);
    RUN(json_parse_number);
    RUN(json_parse_bool);
    RUN(json_parse_null);
    RUN(json_parse_array);
    RUN(json_parse_nested);
    RUN(json_parse_escape);
    RUN(json_parse_empty_object);
    RUN(json_parse_empty_array);
    RUN(json_parse_invalid);
    RUN(json_get_defaults);

    printf("\n  JSON Writer\n");
    printf("  ──────────────────────────────────────────────────\n");
    RUN(json_writer);
    RUN(json_writer_array);

    printf("\n  Registry\n");
    printf("  ──────────────────────────────────────────────────\n");
    RUN(registry_init_and_free);
    RUN(registry_add_and_find);
    RUN(registry_remove);
    RUN(registry_update_usage);
    RUN(registry_persistence);
    RUN(registry_find_not_found);

    printf("\n  Tool Calling\n");
    printf("  ──────────────────────────────────────────────────\n");
    RUN(tool_grammar_single);
    RUN(tool_grammar_multiple);
    RUN(tool_parse_single);
    RUN(tool_parse_array);
    RUN(tool_parse_invalid);
    RUN(tool_grammar_no_params);

    printf("\n  String Utilities\n");
    printf("  ──────────────────────────────────────────────────\n");
    RUN(str_from);
    RUN(str_from_null);
    RUN(str_trim);
    RUN(str_trim_empty);
    RUN(str_eq);
    RUN(strlcpy_basic);
    RUN(strlcpy_short);
    RUN(format_size);

    printf("\n  Config\n");
    printf("  ──────────────────────────────────────────────────\n");
    RUN(config_defaults);
    RUN(config_load_missing_file);
    RUN(config_dir);

    printf("\n  ──────────────────────────────────────────────────\n");
    printf("  Results: %d passed, %d failed\n\n", tests_passed, tests_failed);

    /* Cleanup */
    (void)system("rm -rf /tmp/olala_test");

    return tests_failed > 0 ? 1 : 0;
}
