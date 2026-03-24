/*
 * tool_call.h — Function Calling / Tool Call Support
 */

#ifndef OL_TOOL_CALL_H
#define OL_TOOL_CALL_H

#include "olala.h"

#ifdef __cplusplus
extern "C" {
#endif

#define OL_MAX_TOOLS       16
#define OL_MAX_TOOL_PARAMS 16
#define OL_MAX_TOOL_CALLS  8

typedef struct ol_tool_param {
    char name[64];
    char type[32];          /* "string", "number", "boolean", "object", "array" */
    char description[256];
    bool required;
} ol_tool_param;

typedef struct ol_tool_def {
    char name[64];
    char description[256];
    ol_tool_param params[OL_MAX_TOOL_PARAMS];
    int n_params;
} ol_tool_def;

typedef struct ol_tool_call {
    char id[64];
    char name[64];
    char arguments[4096];   /* Raw JSON string */
} ol_tool_call;

/**
 * Build a GBNF grammar from tool definitions.
 * The grammar constrains generation to produce valid JSON tool call output.
 * Returns OL_OK on success, or error code.
 */
int ol_tools_build_grammar(const ol_tool_def *tools, int n_tools,
                           char *grammar_out, size_t grammar_size);

/**
 * Parse model output to extract tool calls.
 * Returns OL_OK on success. Sets *n_calls to number of calls found.
 */
int ol_tools_parse_output(const char *output, ol_tool_call *calls,
                          int *n_calls, int max_calls);

#ifdef __cplusplus
}
#endif

#endif /* OL_TOOL_CALL_H */
