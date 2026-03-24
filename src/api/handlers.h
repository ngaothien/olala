/*
 * handlers.h — API Route Handlers
 */

#ifndef OL_HANDLERS_H
#define OL_HANDLERS_H

#include "api/server.h"

#ifdef __cplusplus
extern "C" {
#endif

/* Health check */
void ol_handle_health(ol_http_request *req, ol_http_response *resp, void *ctx);

/* Models */
void ol_handle_list_models(ol_http_request *req, ol_http_response *resp, void *ctx);
void ol_handle_model_info(ol_http_request *req, ol_http_response *resp, void *ctx);
void ol_handle_load_model(ol_http_request *req, ol_http_response *resp, void *ctx);
void ol_handle_unload_model(ol_http_request *req, ol_http_response *resp, void *ctx);

/* Chat / Completions */
void ol_handle_chat_completions(ol_http_request *req, ol_http_response *resp, void *ctx);
void ol_handle_completions(ol_http_request *req, ol_http_response *resp, void *ctx);

/* Embeddings */
void ol_handle_embeddings(ol_http_request *req, ol_http_response *resp, void *ctx);

/* RAG */
void ol_handle_rag_ingest(ol_http_request *req, ol_http_response *resp, void *ctx);
void ol_handle_rag_query(ol_http_request *req, ol_http_response *resp, void *ctx);

/* LoRA */
void ol_handle_lora_apply(ol_http_request *req, ol_http_response *resp, void *ctx);
void ol_handle_lora_remove(ol_http_request *req, ol_http_response *resp, void *ctx);

#ifdef __cplusplus
}
#endif

#endif /* OL_HANDLERS_H */
