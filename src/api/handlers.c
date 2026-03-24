/*
 * handlers.c — API Route Handler Implementations
 *
 * OpenAI-compatible API handlers for chat completions, models, embeddings.
 */

#include "api/handlers.h"
#include "cli/cli.h"
#include "core/model_manager.h"
#include "tools/tool_call.h"
#include "rag/rag.h"
#include "util/json.h"
#include "util/strings.h"
#include "olala.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <unistd.h>

/* ============================================================================
 * Health
 * ========================================================================= */

void ol_handle_health(ol_http_request *req, ol_http_response *resp, void *ctx) {
    (void)req; (void)ctx;
    ol_resp_json(resp, 200, "{\"status\":\"ok\"}");
}

/* ============================================================================
 * Models
 * ========================================================================= */

void ol_handle_list_models(ol_http_request *req, ol_http_response *resp, void *ctx) {
    (void)req;
    ol_app *app = (ol_app *)ctx;

    ol_model_slot *slots;
    int n_slots;
    ol_mm_list(&app->model_manager, &slots, &n_slots);

    ol_json_writer w;
    ol_jw_init(&w);
    ol_jw_obj_start(&w);
    ol_jw_kv_str(&w, "object", "list");
    ol_jw_key(&w, "data");
    ol_jw_arr_start(&w);

    for (int i = 0; i < n_slots; i++) {
        if (slots[i].state == OL_MODEL_UNLOADED) continue;

        ol_jw_obj_start(&w);
        ol_jw_kv_str(&w, "id", slots[i].id);
        ol_jw_kv_str(&w, "object", "model");
        ol_jw_kv_int(&w, "created", (long long)slots[i].last_used);
        ol_jw_kv_str(&w, "owned_by", "local");

        /* Extra info */
        ol_jw_key(&w, "metadata");
        ol_jw_obj_start(&w);
        ol_jw_kv_str(&w, "arch", slots[i].info.arch);
        ol_jw_kv_str(&w, "quantization", slots[i].info.quantization);
        ol_jw_kv_int(&w, "parameters", (long long)slots[i].info.n_params);
        ol_jw_kv_int(&w, "context_length", slots[i].info.n_ctx_train);
        ol_jw_kv_int(&w, "embedding_dims", slots[i].info.n_embd);
        ol_jw_obj_end(&w);

        ol_jw_obj_end(&w);
    }

    ol_jw_arr_end(&w);
    ol_jw_obj_end(&w);

    ol_resp_json(resp, 200, ol_jw_result(&w));
    ol_jw_free(&w);
}

void ol_handle_load_model(ol_http_request *req, ol_http_response *resp, void *ctx) {
    ol_app *app = (ol_app *)ctx;

    if (!req->body || req->body_len == 0) {
        ol_resp_error(resp, 400, "Missing request body");
        return;
    }

    ol_json_value *json = ol_json_parse(req->body, req->body_len);
    if (!json) {
        ol_resp_error(resp, 400, "Invalid JSON");
        return;
    }

    const char *model = ol_json_get_str(json, "model", NULL);
    const char *path  = ol_json_get_str(json, "path", NULL);

    if (!model || !path) {
        ol_json_free(json);
        ol_resp_error(resp, 400, "Missing 'model' or 'path' field");
        return;
    }

    /* Path traversal prevention */
    if (strstr(path, "..") != NULL) {
        ol_json_free(json);
        ol_resp_error(resp, 400, "Path traversal not allowed");
        return;
    }

    olala_model_params mparams = olala_model_params_default();
    mparams.n_ctx        = ol_json_get_int(json, "n_ctx", app->config.default_ctx);
    mparams.n_gpu_layers = ol_json_get_int(json, "n_gpu_layers", app->config.default_gpu_layers);
    mparams.n_threads    = ol_json_get_int(json, "n_threads", app->config.default_threads);

    int err = ol_mm_load(&app->model_manager, model, path, &mparams);
    ol_json_free(json);

    if (err != OL_OK) {
        ol_resp_error(resp, 500, ol_error_message(err));
        return;
    }

    ol_json_writer w;
    ol_jw_init(&w);
    ol_jw_obj_start(&w);
    ol_jw_kv_str(&w, "status", "loaded");
    ol_jw_kv_str(&w, "model", model);
    ol_jw_obj_end(&w);

    ol_resp_json(resp, 200, ol_jw_result(&w));
    ol_jw_free(&w);
}

void ol_handle_model_info(ol_http_request *req, ol_http_response *resp, void *ctx) {
    ol_app *app = (ol_app *)ctx;

    if (req->n_path_params < 1) {
        ol_resp_error(resp, 400, "Missing model ID");
        return;
    }

    const char *model_id = req->path_params[0];
    ol_model_slot *slot = ol_mm_find(&app->model_manager, model_id);

    if (!slot) {
        ol_resp_error(resp, 404, "Model not found");
        return;
    }

    ol_json_writer w;
    ol_jw_init(&w);
    ol_jw_obj_start(&w);
    ol_jw_kv_str(&w, "id", slot->id);
    ol_jw_kv_str(&w, "object", "model");
    ol_jw_kv_int(&w, "created", (long long)slot->last_used);
    ol_jw_kv_str(&w, "owned_by", "local");
    ol_jw_kv_str(&w, "arch", slot->info.arch);
    ol_jw_kv_str(&w, "quantization", slot->info.quantization);
    ol_jw_kv_int(&w, "parameters", (long long)slot->info.n_params);
    ol_jw_kv_int(&w, "context_length", slot->info.n_ctx_train);
    ol_jw_obj_end(&w);

    ol_resp_json(resp, 200, ol_jw_result(&w));
    ol_jw_free(&w);
}

void ol_handle_unload_model(ol_http_request *req, ol_http_response *resp, void *ctx) {
    ol_app *app = (ol_app *)ctx;

    if (req->n_path_params < 1) {
        ol_resp_error(resp, 400, "Missing model ID");
        return;
    }

    int err = ol_mm_unload(&app->model_manager, req->path_params[0]);
    if (err != OL_OK) {
        ol_resp_error(resp, 500, ol_error_message(err));
        return;
    }

    ol_resp_json(resp, 200, "{\"deleted\":true}");
}

/* ============================================================================
 * Chat Completions
 * ========================================================================= */

typedef struct {
    ol_http_response *resp;
    ol_json_writer    w;
    const char       *model;
    const char       *req_id;
    int               n_tokens;
    bool              stream;
} chat_stream_ctx;

static bool chat_token_cb(const char *text, int token_id, void *userdata) {
    (void)token_id;
    chat_stream_ctx *sctx = (chat_stream_ctx *)userdata;
    sctx->n_tokens++;

    if (sctx->stream) {
        /* SSE chunk */
        ol_json_writer w;
        ol_jw_init(&w);
        ol_jw_obj_start(&w);
        ol_jw_kv_str(&w, "id", sctx->req_id);
        ol_jw_kv_str(&w, "object", "chat.completion.chunk");
        ol_jw_kv_int(&w, "created", (long long)time(NULL));
        ol_jw_kv_str(&w, "model", sctx->model);

        ol_jw_key(&w, "choices");
        ol_jw_arr_start(&w);
        ol_jw_obj_start(&w);
        ol_jw_kv_int(&w, "index", 0);

        ol_jw_key(&w, "delta");
        ol_jw_obj_start(&w);
        ol_jw_kv_str(&w, "content", text);
        ol_jw_obj_end(&w);

        ol_jw_kv_null(&w, "finish_reason");
        ol_jw_obj_end(&w);
        ol_jw_arr_end(&w);

        ol_jw_obj_end(&w);

        ol_resp_sse_event(sctx->resp, NULL, ol_jw_result(&w));
        ol_jw_free(&w);
    } else {
        /* Accumulate in writer for non-streaming */
        ol_jw_str(&sctx->w, text);
    }

    return true;
}

/* ---- Base64 decode helper (for image_url data:...) ---- */
static const unsigned char b64_table[256] = {
    ['A']=0,['B']=1,['C']=2,['D']=3,['E']=4,['F']=5,['G']=6,['H']=7,
    ['I']=8,['J']=9,['K']=10,['L']=11,['M']=12,['N']=13,['O']=14,['P']=15,
    ['Q']=16,['R']=17,['S']=18,['T']=19,['U']=20,['V']=21,['W']=22,['X']=23,
    ['Y']=24,['Z']=25,['a']=26,['b']=27,['c']=28,['d']=29,['e']=30,['f']=31,
    ['g']=32,['h']=33,['i']=34,['j']=35,['k']=36,['l']=37,['m']=38,['n']=39,
    ['o']=40,['p']=41,['q']=42,['r']=43,['s']=44,['t']=45,['u']=46,['v']=47,
    ['w']=48,['x']=49,['y']=50,['z']=51,['0']=52,['1']=53,['2']=54,['3']=55,
    ['4']=56,['5']=57,['6']=58,['7']=59,['8']=60,['9']=61,['+']=62,['/']=63
};

static unsigned char *base64_decode(const char *src, size_t src_len, size_t *out_len) {
    if (!src || src_len == 0) return NULL;
    size_t alloc = (src_len / 4) * 3 + 4;
    unsigned char *out = (unsigned char *)malloc(alloc);
    if (!out) return NULL;

    size_t j = 0;
    uint32_t acc = 0;
    int bits = 0;
    for (size_t i = 0; i < src_len; i++) {
        unsigned char c = (unsigned char)src[i];
        if (c == '=' || c == '\n' || c == '\r' || c == ' ') continue;
        acc = (acc << 6) | b64_table[c];
        bits += 6;
        if (bits >= 8) {
            bits -= 8;
            out[j++] = (unsigned char)((acc >> bits) & 0xFF);
        }
    }
    *out_len = j;
    return out;
}

/* ---- Parse tools from JSON request ---- */
static int parse_tools_from_json(ol_json_value *tools_arr, ol_tool_def *tools, int *n_tools) {
    if (!tools_arr || tools_arr->type != OL_JSON_ARRAY) return 0;
    *n_tools = 0;

    for (int i = 0; i < tools_arr->array.count && *n_tools < OL_MAX_TOOLS; i++) {
        ol_json_value *tool_item = &tools_arr->array.items[i];
        ol_json_value *func = ol_json_get(tool_item, "function");
        if (!func) continue;

        ol_tool_def *def = &tools[*n_tools];
        memset(def, 0, sizeof(*def));

        const char *name = ol_json_get_str(func, "name", NULL);
        const char *desc = ol_json_get_str(func, "description", "");
        if (!name) continue;

        snprintf(def->name, sizeof(def->name), "%s", name);
        snprintf(def->description, sizeof(def->description), "%s", desc);

        /* Parse parameters.properties */
        ol_json_value *params = ol_json_get(func, "parameters");
        if (params) {
            ol_json_value *props = ol_json_get(params, "properties");
            if (props && props->type == OL_JSON_OBJECT) {
                for (int p = 0; p < props->object.count && def->n_params < OL_MAX_TOOL_PARAMS; p++) {
                    ol_tool_param *tp = &def->params[def->n_params];
                    snprintf(tp->name, sizeof(tp->name), "%s", props->object.pairs[p].key);
                    ol_json_value *pval = &props->object.pairs[p].value;
                    const char *ptype = ol_json_get_str(pval, "type", "string");
                    snprintf(tp->type, sizeof(tp->type), "%s", ptype);
                    tp->required = true;
                    def->n_params++;
                }
            }
        }
        (*n_tools)++;
    }
    return *n_tools;
}

void ol_handle_chat_completions(ol_http_request *req, ol_http_response *resp, void *ctx) {
    ol_app *app = (ol_app *)ctx;

    if (!req->body || req->body_len == 0) {
        ol_resp_error(resp, 400, "Missing request body");
        return;
    }

    ol_json_value *json = ol_json_parse(req->body, req->body_len);
    if (!json) {
        ol_resp_error(resp, 400, "Invalid JSON");
        return;
    }

    const char *model = ol_json_get_str(json, "model", NULL);
    if (!model) {
        ol_json_free(json);
        ol_resp_error(resp, 400, "Missing 'model' field");
        return;
    }

    bool stream = ol_json_get_bool(json, "stream", false);

    /* ---- Parse tools if provided ---- */
    ol_tool_def   tool_defs[OL_MAX_TOOLS];
    int           n_tool_defs = 0;
    char          tool_grammar[8192] = {0};
    bool          has_tools = false;

    ol_json_value *tools_arr = ol_json_get(json, "tools");
    if (tools_arr && tools_arr->type == OL_JSON_ARRAY && tools_arr->array.count > 0) {
        parse_tools_from_json(tools_arr, tool_defs, &n_tool_defs);
        if (n_tool_defs > 0) {
            ol_tools_build_grammar(tool_defs, n_tool_defs,
                                   tool_grammar, sizeof(tool_grammar));
            has_tools = true;
        }
    }

    /* ---- Extract messages → build prompt ---- */
    ol_json_value *msgs = ol_json_get(json, "messages");
    char prompt[16384] = {0};
    int plen = 0;

    /* Vision: image data from message content */
    unsigned char *image_bytes = NULL;
    size_t image_size = 0;

    if (msgs && msgs->type == OL_JSON_ARRAY) {
        for (int i = 0; i < msgs->array.count; i++) {
            ol_json_value *msg = &msgs->array.items[i];
            const char *role = ol_json_get_str(msg, "role", "user");
            const char *content_str = ol_json_get_str(msg, "content", NULL);

            if (content_str) {
                /* Simple string content */
                plen += snprintf(prompt + plen, sizeof(prompt) - plen,
                                 "<%s>\n%s\n</%s>\n", role, content_str, role);
            } else {
                /* Array content (vision: text + image_url) */
                ol_json_value *content_arr = ol_json_get(msg, "content");
                if (content_arr && content_arr->type == OL_JSON_ARRAY) {
                    plen += snprintf(prompt + plen, sizeof(prompt) - plen,
                                     "<%s>\n", role);

                    for (int j = 0; j < content_arr->array.count; j++) {
                        ol_json_value *part = &content_arr->array.items[j];
                        const char *ptype = ol_json_get_str(part, "type", "");

                        if (strcmp(ptype, "text") == 0) {
                            const char *text = ol_json_get_str(part, "text", "");
                            plen += snprintf(prompt + plen, sizeof(prompt) - plen,
                                             "%s\n", text);
                        } else if (strcmp(ptype, "image_url") == 0) {
                            ol_json_value *img = ol_json_get(part, "image_url");
                            if (img) {
                                const char *url = ol_json_get_str(img, "url", "");
                                /* Handle data:image/...;base64,... */
                                const char *b64 = strstr(url, "base64,");
                                if (b64) {
                                    b64 += 7; /* skip "base64," */
                                    image_bytes = base64_decode(b64, strlen(b64), &image_size);
                                }
                                /* Add image marker for multimodal */
                                plen += snprintf(prompt + plen, sizeof(prompt) - plen,
                                                 "<__media__>\n");
                            }
                        }
                    }
                    plen += snprintf(prompt + plen, sizeof(prompt) - plen,
                                     "</%s>\n", role);
                }
            }
        }

        /* Add tools system prompt if tools provided */
        if (has_tools) {
            plen += snprintf(prompt + plen, sizeof(prompt) - plen,
                "<system>\nYou have access to the following tools. "
                "When the user asks you to use a tool, respond ONLY with a JSON object "
                "in this format: {\"name\":\"function_name\",\"arguments\":{...}}\n"
                "Available tools:\n");
            for (int t = 0; t < n_tool_defs; t++) {
                plen += snprintf(prompt + plen, sizeof(prompt) - plen,
                    "- %s: %s\n", tool_defs[t].name, tool_defs[t].description);
            }
            plen += snprintf(prompt + plen, sizeof(prompt) - plen,
                "</system>\n");
        }

        plen += snprintf(prompt + plen, sizeof(prompt) - plen, "<assistant>\n");
    }

    /* Generate params with validation */
    olala_generate_params gparams = olala_generate_params_default();
    gparams.prompt      = prompt;
    gparams.temperature = (float)ol_json_get_num(json, "temperature", app->config.default_temp);
    gparams.top_p       = (float)ol_json_get_num(json, "top_p", app->config.default_top_p);
    gparams.max_tokens  = ol_json_get_int(json, "max_tokens", app->config.default_max_tokens);

    /* Clamp parameters to valid ranges */
    if (gparams.temperature < 0.0f) gparams.temperature = 0.0f;
    if (gparams.temperature > 2.0f) gparams.temperature = 2.0f;
    if (gparams.top_p <= 0.0f) gparams.top_p = 0.01f;
    if (gparams.top_p > 1.0f) gparams.top_p = 1.0f;
    if (gparams.max_tokens < 1) gparams.max_tokens = 1;
    if (gparams.max_tokens > 128000) gparams.max_tokens = 128000;

    /* Set grammar for tool calling */
    if (has_tools && tool_grammar[0] != '\0') {
        gparams.grammar = tool_grammar;
    }

    /* Set vision data */
    if (image_bytes && image_size > 0) {
        gparams.image_data = image_bytes;
        gparams.image_size = image_size;
    }

    /* Check model is loaded */
    ol_model_slot *slot = ol_mm_find(&app->model_manager, model);
    if (!slot) {
        ol_json_free(json);
        free(image_bytes);
        char errbuf[256];
        snprintf(errbuf, sizeof(errbuf), "Model '%s' not loaded. POST /v1/models/load first.", model);
        ol_resp_error(resp, 404, errbuf);
        return;
    }

    /* Generate request ID */
    char req_id[64];
    snprintf(req_id, sizeof(req_id), "chatcmpl-%lx", (long)time(NULL));

    /* Track prompt token count for usage stats */
    int prompt_token_count = plen; /* approximate: 1 char ~= 1/4 token */
    prompt_token_count = prompt_token_count > 0 ? prompt_token_count / 4 : 0;

    chat_stream_ctx sctx = {
        .resp     = resp,
        .model    = model,
        .req_id   = req_id,
        .n_tokens = 0,
        .stream   = stream,
    };

    if (stream) {
        ol_resp_sse_start(resp);
    } else {
        ol_jw_init(&sctx.w);
    }

    int err = ol_mm_generate(&app->model_manager, model, &gparams,
                              chat_token_cb, &sctx);

    if (stream) {
        /* Send final chunk with finish_reason */
        ol_json_writer fw;
        ol_jw_init(&fw);
        ol_jw_obj_start(&fw);
        ol_jw_kv_str(&fw, "id", req_id);
        ol_jw_kv_str(&fw, "object", "chat.completion.chunk");
        ol_jw_kv_int(&fw, "created", (long long)time(NULL));
        ol_jw_kv_str(&fw, "model", model);
        ol_jw_key(&fw, "choices");
        ol_jw_arr_start(&fw);
        ol_jw_obj_start(&fw);
        ol_jw_kv_int(&fw, "index", 0);
        ol_jw_key(&fw, "delta");
        ol_jw_obj_start(&fw);
        ol_jw_obj_end(&fw);
        ol_jw_kv_str(&fw, "finish_reason", has_tools ? "tool_calls" : "stop");
        ol_jw_obj_end(&fw);
        ol_jw_arr_end(&fw);
        ol_jw_obj_end(&fw);

        ol_resp_sse_event(resp, NULL, ol_jw_result(&fw));
        ol_jw_free(&fw);

        ol_resp_sse_end(resp);
        close(resp->fd);
    } else {
        /* Non-streaming: build full response */
        const char *gen_output = ol_jw_result(&sctx.w);

        /* Try to parse tool calls from output */
        ol_tool_call  tool_calls[OL_MAX_TOOL_CALLS];
        int n_tool_calls = 0;
        bool is_tool_call = false;

        if (has_tools && gen_output && gen_output[0] != '\0') {
            ol_tools_parse_output(gen_output, tool_calls,
                                  &n_tool_calls, OL_MAX_TOOL_CALLS);
            if (n_tool_calls > 0) is_tool_call = true;
        }

        ol_json_writer rw;
        ol_jw_init(&rw);
        ol_jw_obj_start(&rw);
        ol_jw_kv_str(&rw, "id", req_id);
        ol_jw_kv_str(&rw, "object", "chat.completion");
        ol_jw_kv_int(&rw, "created", (long long)time(NULL));
        ol_jw_kv_str(&rw, "model", model);

        ol_jw_key(&rw, "choices");
        ol_jw_arr_start(&rw);
        ol_jw_obj_start(&rw);
        ol_jw_kv_int(&rw, "index", 0);

        ol_jw_key(&rw, "message");
        ol_jw_obj_start(&rw);
        ol_jw_kv_str(&rw, "role", "assistant");

        if (is_tool_call) {
            ol_jw_kv_null(&rw, "content");

            /* tool_calls array */
            ol_jw_key(&rw, "tool_calls");
            ol_jw_arr_start(&rw);
            for (int tc = 0; tc < n_tool_calls; tc++) {
                ol_jw_obj_start(&rw);
                ol_jw_kv_str(&rw, "id", tool_calls[tc].id);
                ol_jw_kv_str(&rw, "type", "function");

                ol_jw_key(&rw, "function");
                ol_jw_obj_start(&rw);
                ol_jw_kv_str(&rw, "name", tool_calls[tc].name);
                ol_jw_kv_str(&rw, "arguments", tool_calls[tc].arguments);
                ol_jw_obj_end(&rw);

                ol_jw_obj_end(&rw);
            }
            ol_jw_arr_end(&rw);
        } else {
            ol_jw_kv_str(&rw, "content", gen_output);
        }

        ol_jw_obj_end(&rw); /* message */

        ol_jw_kv_str(&rw, "finish_reason",
                     is_tool_call ? "tool_calls" : "stop");
        ol_jw_obj_end(&rw); /* choice */
        ol_jw_arr_end(&rw);

        ol_jw_key(&rw, "usage");
        ol_jw_obj_start(&rw);
        ol_jw_kv_int(&rw, "prompt_tokens", prompt_token_count);
        ol_jw_kv_int(&rw, "completion_tokens", sctx.n_tokens);
        ol_jw_kv_int(&rw, "total_tokens", prompt_token_count + sctx.n_tokens);
        ol_jw_obj_end(&rw);

        ol_jw_obj_end(&rw);

        ol_resp_json(resp, err == OL_OK ? 200 : 500, ol_jw_result(&rw));
        ol_jw_free(&rw);
        ol_jw_free(&sctx.w);
    }

    free(image_bytes);
    ol_json_free(json);
}

void ol_handle_completions(ol_http_request *req, ol_http_response *resp, void *ctx) {
    /* Simple text completion — similar to chat but with "prompt" field */
    (void)req; (void)ctx;
    ol_resp_error(resp, 501, "Text completions not yet implemented. Use /v1/chat/completions.");
}

/* ============================================================================
 * Embeddings
 * ========================================================================= */

void ol_handle_embeddings(ol_http_request *req, ol_http_response *resp, void *ctx) {
    ol_app *app = (ol_app *)ctx;

    if (!req->body || req->body_len == 0) {
        ol_resp_error(resp, 400, "Missing request body");
        return;
    }

    ol_json_value *json = ol_json_parse(req->body, req->body_len);
    if (!json) {
        ol_resp_error(resp, 400, "Invalid JSON");
        return;
    }

    const char *model = ol_json_get_str(json, "model", NULL);
    if (!model) {
        ol_json_free(json);
        ol_resp_error(resp, 400, "Missing 'model' field");
        return;
    }

    /* Check model is loaded */
    ol_model_slot *slot = ol_mm_find(&app->model_manager, model);
    if (!slot) {
        ol_json_free(json);
        char err[256];
        snprintf(err, sizeof(err), "Model '%s' not loaded. POST /v1/models/load first.", model);
        ol_resp_error(resp, 404, err);
        return;
    }

    /* Parse input: can be a string or array of strings */
    ol_json_value *input_val = ol_json_get(json, "input");
    if (!input_val) {
        ol_json_free(json);
        ol_resp_error(resp, 400, "Missing 'input' field");
        return;
    }

    const char **texts = NULL;
    int n_texts = 0;

    if (input_val->type == OL_JSON_STRING) {
        texts = (const char **)malloc(sizeof(const char *));
        if (!texts) { ol_json_free(json); ol_resp_error(resp, 500, "Out of memory"); return; }
        texts[0] = input_val->string.data;
        n_texts = 1;
    } else if (input_val->type == OL_JSON_ARRAY) {
        n_texts = input_val->array.count;
        texts = (const char **)malloc(n_texts * sizeof(const char *));
        if (!texts) { ol_json_free(json); ol_resp_error(resp, 500, "Out of memory"); return; }
        for (int i = 0; i < n_texts; i++) {
            if (input_val->array.items[i].type == OL_JSON_STRING) {
                texts[i] = input_val->array.items[i].string.data;
            } else {
                texts[i] = "";
            }
        }
    } else {
        ol_json_free(json);
        ol_resp_error(resp, 400, "'input' must be a string or array of strings");
        return;
    }

    /* Generate embeddings */
    float *embeddings = NULL;
    int n_dims = 0;

    int err = ol_mm_embed(&app->model_manager, model,
                           texts, n_texts, &embeddings, &n_dims);

    free(texts);

    if (err != OL_OK) {
        ol_json_free(json);
        ol_resp_error(resp, 500, ol_error_message(err));
        return;
    }

    /* Build OpenAI-compatible response */
    ol_json_writer w;
    ol_jw_init(&w);
    ol_jw_obj_start(&w);
    ol_jw_kv_str(&w, "object", "list");

    ol_jw_key(&w, "data");
    ol_jw_arr_start(&w);

    for (int t = 0; t < n_texts; t++) {
        ol_jw_obj_start(&w);
        ol_jw_kv_str(&w, "object", "embedding");
        ol_jw_kv_int(&w, "index", t);
        ol_jw_key(&w, "embedding");
        ol_jw_arr_start(&w);
        for (int d = 0; d < n_dims; d++) {
            ol_jw_num(&w, (double)embeddings[t * n_dims + d]);
        }
        ol_jw_arr_end(&w);
        ol_jw_obj_end(&w);
    }

    ol_jw_arr_end(&w);

    ol_jw_kv_str(&w, "model", model);

    ol_jw_key(&w, "usage");
    ol_jw_obj_start(&w);
    ol_jw_kv_int(&w, "prompt_tokens", 0);
    ol_jw_kv_int(&w, "total_tokens", 0);
    ol_jw_obj_end(&w);

    ol_jw_obj_end(&w);

    ol_resp_json(resp, 200, ol_jw_result(&w));
    ol_jw_free(&w);

    free(embeddings);
    ol_json_free(json);
}

/* ============================================================================
 * RAG
 * ========================================================================= */

/* Helper: lazy-init RAG context */
static int ensure_rag(ol_app *app, const char *model_id) {
    if (app->rag_initialized) return OL_OK;

    ol_model_slot *slot = ol_mm_find(&app->model_manager, model_id);
    if (!slot) return OL_ERR_NOT_FOUND;

    int n_dims = slot->info.n_embd > 0 ? slot->info.n_embd : 4096;
    int err = ol_rag_create(&app->rag, &app->model_manager, model_id, n_dims);
    if (err != OL_OK) return err;
    app->rag_initialized = 1;
    return OL_OK;
}

void ol_handle_rag_ingest(ol_http_request *req, ol_http_response *resp, void *ctx) {
    ol_app *app = (ol_app *)ctx;

    if (!req->body || req->body_len == 0) {
        ol_resp_error(resp, 400, "Missing request body");
        return;
    }

    ol_json_value *json = ol_json_parse(req->body, req->body_len);
    if (!json) {
        ol_resp_error(resp, 400, "Invalid JSON");
        return;
    }

    const char *model = ol_json_get_str(json, "model", NULL);
    if (!model) {
        ol_json_free(json);
        ol_resp_error(resp, 400, "Missing 'model' field");
        return;
    }

    /* Lazy init RAG */
    int err = ensure_rag(app, model);
    if (err != OL_OK) {
        ol_json_free(json);
        ol_resp_error(resp, 500, ol_error_message(err));
        return;
    }

    /* Optional config overrides */
    int chunk_size = ol_json_get_int(json, "chunk_size", 512);
    int overlap    = ol_json_get_int(json, "overlap", 64);
    app->rag.chunk_size    = chunk_size;
    app->rag.chunk_overlap = overlap;

    /* Parse documents array */
    ol_json_value *docs = ol_json_get(json, "documents");
    if (!docs || docs->type != OL_JSON_ARRAY || docs->array.count == 0) {
        ol_json_free(json);
        ol_resp_error(resp, 400, "Missing or empty 'documents' array");
        return;
    }

    int n_ingested = 0;
    for (int i = 0; i < docs->array.count; i++) {
        ol_json_value *doc = &docs->array.items[i];
        const char *text   = ol_json_get_str(doc, "text", NULL);
        const char *doc_id = ol_json_get_str(doc, "id", NULL);

        if (!text || !doc_id) continue;

        err = ol_rag_ingest(&app->rag, text, doc_id);
        if (err == OL_OK) n_ingested++;
    }

    ol_json_free(json);

    ol_json_writer w;
    ol_jw_init(&w);
    ol_jw_obj_start(&w);
    ol_jw_kv_str(&w, "status", "ok");
    ol_jw_kv_int(&w, "documents_ingested", n_ingested);
    ol_jw_kv_int(&w, "total_chunks", ol_vs_count(&app->rag.vs));
    ol_jw_obj_end(&w);

    ol_resp_json(resp, 200, ol_jw_result(&w));
    ol_jw_free(&w);
}

void ol_handle_rag_query(ol_http_request *req, ol_http_response *resp, void *ctx) {
    ol_app *app = (ol_app *)ctx;

    if (!req->body || req->body_len == 0) {
        ol_resp_error(resp, 400, "Missing request body");
        return;
    }

    ol_json_value *json = ol_json_parse(req->body, req->body_len);
    if (!json) {
        ol_resp_error(resp, 400, "Invalid JSON");
        return;
    }

    const char *model = ol_json_get_str(json, "model", NULL);
    const char *query = ol_json_get_str(json, "query", NULL);
    int k = ol_json_get_int(json, "k", 5);

    if (!model || !query) {
        ol_json_free(json);
        ol_resp_error(resp, 400, "Missing 'model' or 'query' field");
        return;
    }

    if (!app->rag_initialized) {
        ol_json_free(json);
        ol_resp_error(resp, 400, "No documents ingested. POST /v1/rag/ingest first.");
        return;
    }

    if (k > 32) k = 32;
    ol_rag_result results[32];
    int n_results = 0;

    int err = ol_rag_query(&app->rag, query, k, results, &n_results);

    ol_json_free(json);

    if (err != OL_OK) {
        ol_resp_error(resp, 500, ol_error_message(err));
        return;
    }

    ol_json_writer w;
    ol_jw_init(&w);
    ol_jw_obj_start(&w);
    ol_jw_kv_str(&w, "object", "list");
    ol_jw_kv_int(&w, "total_results", n_results);

    ol_jw_key(&w, "results");
    ol_jw_arr_start(&w);

    for (int i = 0; i < n_results; i++) {
        ol_jw_obj_start(&w);
        ol_jw_kv_str(&w, "doc_id", results[i].doc_id);
        ol_jw_kv_num(&w, "score",  (double)results[i].score);
        ol_jw_kv_str(&w, "text",   results[i].chunk_text);
        ol_jw_obj_end(&w);
    }

    ol_jw_arr_end(&w);
    ol_jw_obj_end(&w);

    ol_resp_json(resp, 200, ol_jw_result(&w));
    ol_jw_free(&w);
}

/* ============================================================================
 * LoRA
 * ========================================================================= */

void ol_handle_lora_apply(ol_http_request *req, ol_http_response *resp, void *ctx) {
    ol_app *app = (ol_app *)ctx;

    if (!req->body || req->body_len == 0) {
        ol_resp_error(resp, 400, "Missing request body");
        return;
    }

    ol_json_value *json = ol_json_parse(req->body, req->body_len);
    if (!json) {
        ol_resp_error(resp, 400, "Invalid JSON");
        return;
    }

    const char *model     = ol_json_get_str(json, "model", NULL);
    const char *lora_path = ol_json_get_str(json, "lora_path", NULL);
    double scale          = ol_json_get_num(json, "scale", 1.0);

    if (!model || !lora_path) {
        ol_json_free(json);
        ol_resp_error(resp, 400, "Missing 'model' or 'lora_path' field");
        return;
    }

    int err = ol_mm_apply_lora(&app->model_manager, model, lora_path, (float)scale);

    ol_json_free(json);

    if (err != OL_OK) {
        ol_resp_error(resp, 500, ol_error_message(err));
        return;
    }

    ol_json_writer w;
    ol_jw_init(&w);
    ol_jw_obj_start(&w);
    ol_jw_kv_str(&w, "status", "ok");
    ol_jw_kv_str(&w, "model", model);
    ol_jw_kv_str(&w, "lora_path", lora_path);
    ol_jw_kv_num(&w, "scale", scale);
    ol_jw_obj_end(&w);

    ol_resp_json(resp, 200, ol_jw_result(&w));
    ol_jw_free(&w);
}

void ol_handle_lora_remove(ol_http_request *req, ol_http_response *resp, void *ctx) {
    ol_app *app = (ol_app *)ctx;

    if (!req->body || req->body_len == 0) {
        ol_resp_error(resp, 400, "Missing request body");
        return;
    }

    ol_json_value *json = ol_json_parse(req->body, req->body_len);
    if (!json) {
        ol_resp_error(resp, 400, "Invalid JSON");
        return;
    }

    const char *model     = ol_json_get_str(json, "model", NULL);
    const char *lora_path = ol_json_get_str(json, "lora_path", NULL);

    if (!model || !lora_path) {
        ol_json_free(json);
        ol_resp_error(resp, 400, "Missing 'model' or 'lora_path' field");
        return;
    }

    int err = ol_mm_remove_lora(&app->model_manager, model, lora_path);

    ol_json_free(json);

    if (err != OL_OK) {
        ol_resp_error(resp, 500, ol_error_message(err));
        return;
    }

    ol_json_writer w;
    ol_jw_init(&w);
    ol_jw_obj_start(&w);
    ol_jw_kv_str(&w, "status", "ok");
    ol_jw_kv_str(&w, "model", model);
    ol_jw_kv_str(&w, "message", "LoRA adapter removed");
    ol_jw_obj_end(&w);

    ol_resp_json(resp, 200, ol_jw_result(&w));
    ol_jw_free(&w);
}
