/*
 * tool_call.c — Function Calling / Tool Call Support Implementation
 */

#include "tools/tool_call.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdarg.h>
#include <ctype.h>
#include <time.h>

/*
 * GBNF Grammar Builder
 *
 * Generates a grammar that constrains the model to produce valid JSON like:
 * {"name":"function_name","arguments":{"param1":"value1",...}}
 *
 * Or for multiple tool calls:
 * [{"name":"func1","arguments":{...}},...]
 */

/* Helper: append to buffer with bounds checking */
static int buf_append(char *buf, size_t *pos, size_t cap, const char *fmt, ...) {
    va_list ap;
    va_start(ap, fmt);
    int n = vsnprintf(buf + *pos, cap - *pos, fmt, ap);
    va_end(ap);
    if (n < 0 || (size_t)n >= cap - *pos) return -1;
    *pos += (size_t)n;
    return 0;
}

/* GBNF primitives */
static const char *GBNF_PREAMBLE =
    "# Tool call grammar\n"
    "ws ::= [ \\t\\n]*\n"
    "string ::= \"\\\"\" [^\"\\\\]* \"\\\"\" \n"
    "number ::= [\"-\"]? [0-9]+ (\".\" [0-9]+)?\n"
    "boolean ::= \"true\" | \"false\"\n"
    "null ::= \"null\"\n"
    "value ::= string | number | boolean | null\n"
    "\n";

int ol_tools_build_grammar(const ol_tool_def *tools, int n_tools,
                           char *grammar_out, size_t grammar_size) {
    if (!tools || n_tools <= 0 || !grammar_out || grammar_size == 0)
        return OL_ERR_INVALID_PARAM;

    size_t pos = 0;

    /* Preamble */
    if (buf_append(grammar_out, &pos, grammar_size, "%s", GBNF_PREAMBLE) < 0)
        return OL_ERR_OUT_OF_MEMORY;

    /* Root: a tool_call or array of tool_calls */
    if (buf_append(grammar_out, &pos, grammar_size,
                   "root ::= tool-call\n\n") < 0)
        return OL_ERR_OUT_OF_MEMORY;

    /* Tool call: select one of the function patterns */
    if (buf_append(grammar_out, &pos, grammar_size,
                   "tool-call ::= \"{\" ws "
                   "\"\\\"name\\\"\" ws \":\" ws tool-name ws \",\" ws "
                   "\"\\\"arguments\\\"\" ws \":\" ws \"{\" ws tool-args ws \"}\" ws "
                   "\"}\"\n\n") < 0)
        return OL_ERR_OUT_OF_MEMORY;

    /* Tool name: one of the defined functions */
    if (buf_append(grammar_out, &pos, grammar_size, "tool-name ::= ") < 0)
        return OL_ERR_OUT_OF_MEMORY;

    for (int i = 0; i < n_tools; i++) {
        if (i > 0) {
            if (buf_append(grammar_out, &pos, grammar_size, " | ") < 0)
                return OL_ERR_OUT_OF_MEMORY;
        }
        if (buf_append(grammar_out, &pos, grammar_size,
                       "\"\\\"%s\\\"\"", tools[i].name) < 0)
            return OL_ERR_OUT_OF_MEMORY;
    }
    if (buf_append(grammar_out, &pos, grammar_size, "\n\n") < 0)
        return OL_ERR_OUT_OF_MEMORY;

    /* Tool args: generate parameter rules per function */
    if (n_tools == 1) {
        /* Single tool: inline params */
        if (buf_append(grammar_out, &pos, grammar_size,
                       "tool-args ::= %s-params\n\n", tools[0].name) < 0)
            return OL_ERR_OUT_OF_MEMORY;
    } else {
        /* Multiple tools: any function params */
        if (buf_append(grammar_out, &pos, grammar_size, "tool-args ::= ") < 0)
            return OL_ERR_OUT_OF_MEMORY;
        for (int i = 0; i < n_tools; i++) {
            if (i > 0) {
                if (buf_append(grammar_out, &pos, grammar_size, " | ") < 0)
                    return OL_ERR_OUT_OF_MEMORY;
            }
            if (buf_append(grammar_out, &pos, grammar_size,
                           "%s-params", tools[i].name) < 0)
                return OL_ERR_OUT_OF_MEMORY;
        }
        if (buf_append(grammar_out, &pos, grammar_size, "\n\n") < 0)
            return OL_ERR_OUT_OF_MEMORY;
    }

    /* Per-function parameter rules */
    for (int t = 0; t < n_tools; t++) {
        const ol_tool_def *tool = &tools[t];
        if (tool->n_params == 0) {
            /* No params */
            if (buf_append(grammar_out, &pos, grammar_size,
                           "%s-params ::= \"\"\n\n", tool->name) < 0)
                return OL_ERR_OUT_OF_MEMORY;
            continue;
        }

        if (buf_append(grammar_out, &pos, grammar_size,
                       "%s-params ::= ", tool->name) < 0)
            return OL_ERR_OUT_OF_MEMORY;

        for (int p = 0; p < tool->n_params; p++) {
            if (p > 0) {
                if (buf_append(grammar_out, &pos, grammar_size,
                               " \",\" ws ") < 0)
                    return OL_ERR_OUT_OF_MEMORY;
            }

            const char *type_rule = "value";
            if (strcmp(tool->params[p].type, "string") == 0)
                type_rule = "string";
            else if (strcmp(tool->params[p].type, "number") == 0)
                type_rule = "number";
            else if (strcmp(tool->params[p].type, "boolean") == 0)
                type_rule = "boolean";

            if (buf_append(grammar_out, &pos, grammar_size,
                           "\"\\\"%s\\\"\" ws \":\" ws %s",
                           tool->params[p].name, type_rule) < 0)
                return OL_ERR_OUT_OF_MEMORY;
        }

        if (buf_append(grammar_out, &pos, grammar_size, "\n\n") < 0)
            return OL_ERR_OUT_OF_MEMORY;
    }

    return OL_OK;
}

/*
 * Output Parser
 *
 * Parse JSON like: {"name":"func","arguments":{"key":"val"}}
 * Extract tool call name and arguments.
 */

/* Simple JSON string extraction */
static const char *find_json_str(const char *json, const char *key,
                                  char *out, size_t out_size) {
    char pattern[128];
    snprintf(pattern, sizeof(pattern), "\"%s\"", key);

    const char *p = strstr(json, pattern);
    if (!p) return NULL;

    p += strlen(pattern);
    while (*p && (*p == ' ' || *p == ':' || *p == '\t' || *p == '\n')) p++;

    if (*p != '"') return NULL;
    p++; /* skip opening quote */

    size_t i = 0;
    while (*p && *p != '"' && i < out_size - 1) {
        if (*p == '\\' && *(p + 1)) {
            p++; /* skip escape */
        }
        out[i++] = *p++;
    }
    out[i] = '\0';

    return *p == '"' ? p + 1 : p;
}

/* Extract JSON object as raw string */
static const char *find_json_obj(const char *json, const char *key,
                                  char *out, size_t out_size) {
    char pattern[128];
    snprintf(pattern, sizeof(pattern), "\"%s\"", key);

    const char *p = strstr(json, pattern);
    if (!p) return NULL;

    p += strlen(pattern);
    while (*p && (*p == ' ' || *p == ':' || *p == '\t' || *p == '\n')) p++;

    if (*p != '{') return NULL;

    /* Find matching closing brace */
    int depth = 0;
    const char *start = p;
    while (*p) {
        if (*p == '{') depth++;
        else if (*p == '}') {
            depth--;
            if (depth == 0) {
                p++;
                size_t len = (size_t)(p - start);
                if (len >= out_size) len = out_size - 1;
                memcpy(out, start, len);
                out[len] = '\0';
                return p;
            }
        }
        p++;
    }
    return NULL;
}

int ol_tools_parse_output(const char *output, ol_tool_call *calls,
                          int *n_calls, int max_calls) {
    if (!output || !calls || !n_calls) return OL_ERR_INVALID_PARAM;
    *n_calls = 0;

    /* Skip whitespace */
    const char *p = output;
    while (*p && isspace((unsigned char)*p)) p++;

    /* Handle single tool call (starts with '{') */
    if (*p == '{') {
        if (*n_calls >= max_calls) return OL_OK;

        ol_tool_call *call = &calls[*n_calls];
        memset(call, 0, sizeof(*call));

        /* Generate call ID */
        snprintf(call->id, sizeof(call->id), "call_%lx", (long)time(NULL));

        /* Extract name */
        find_json_str(p, "name", call->name, sizeof(call->name));

        /* Extract arguments as raw JSON */
        find_json_obj(p, "arguments", call->arguments, sizeof(call->arguments));

        if (call->name[0] != '\0') {
            (*n_calls)++;
        }
    }
    /* Handle array of tool calls */
    else if (*p == '[') {
        p++; /* skip '[' */
        while (*p && *n_calls < max_calls) {
            while (*p && isspace((unsigned char)*p)) p++;
            if (*p == ']') break;
            if (*p == ',') { p++; continue; }

            if (*p == '{') {
                ol_tool_call *call = &calls[*n_calls];
                memset(call, 0, sizeof(*call));

                snprintf(call->id, sizeof(call->id), "call_%lx_%d",
                         (long)time(NULL), *n_calls);

                find_json_str(p, "name", call->name, sizeof(call->name));
                find_json_obj(p, "arguments", call->arguments,
                              sizeof(call->arguments));

                /* Skip past this object */
                int depth = 0;
                while (*p) {
                    if (*p == '{') depth++;
                    else if (*p == '}') {
                        depth--;
                        if (depth == 0) { p++; break; }
                    }
                    p++;
                }

                if (call->name[0] != '\0') {
                    (*n_calls)++;
                }
            } else {
                p++;
            }
        }
    }

    return OL_OK;
}
