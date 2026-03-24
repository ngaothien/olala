/*
 * server.h — Lightweight HTTP Server
 *
 * Multi-threaded: dispatches client requests to a thread pool.
 * Uses kqueue (macOS/BSD) or epoll (Linux) for non-blocking accept.
 */

#ifndef OL_SERVER_H
#define OL_SERVER_H

#include <stdbool.h>
#include <stddef.h>

#ifdef __cplusplus
extern "C" {
#endif

#define OL_MAX_HEADERS   64
#define OL_MAX_ROUTES    64
#define OL_MAX_CLIENTS   256
#define OL_READ_BUF_SIZE 65536

/* ---- HTTP types ---- */

typedef enum ol_http_method {
    OL_HTTP_GET = 0,
    OL_HTTP_POST,
    OL_HTTP_PUT,
    OL_HTTP_DELETE,
    OL_HTTP_OPTIONS,
    OL_HTTP_HEAD,
} ol_http_method;

typedef struct ol_header {
    char name[128];
    char value[512];
} ol_header;

typedef struct ol_http_request {
    ol_http_method  method;
    char            path[512];
    char            query[512];
    ol_header       headers[OL_MAX_HEADERS];
    int             n_headers;
    char           *body;
    size_t          body_len;
    size_t          content_length;
    /* Path parameters (e.g., /v1/models/{id}) */
    char            path_params[4][128];
    int             n_path_params;
} ol_http_request;

typedef struct ol_http_response {
    int             fd;
    int             status;
    ol_header       headers[OL_MAX_HEADERS];
    int             n_headers;
    bool            headers_sent;
    bool            streaming;
} ol_http_response;

/* ---- Handler signature ---- */
typedef void (*ol_route_handler)(ol_http_request *req, ol_http_response *resp, void *ctx);

typedef struct ol_route {
    ol_http_method   method;
    char             pattern[128];
    ol_route_handler handler;
    void            *ctx;
} ol_route;

/* ---- Server ---- */

typedef struct ol_server {
    int             listen_fd;
    char            host[64];
    int             port;
    volatile int    running;

    /* Routes */
    ol_route        routes[OL_MAX_ROUTES];
    int             n_routes;

    /* Client tracking */
    int             n_clients;
    int             max_clients;

    /* Thread pool for concurrent request handling */
    void           *pool;              /* ol_thread_pool* (forward ref) */

    /* Context for handlers */
    void           *app_ctx;
} ol_server;

/** Initialize server */
int  ol_server_init(ol_server *srv, const char *host, int port, void *app_ctx);

/** Register a route handler */
int  ol_server_route(ol_server *srv, ol_http_method method,
                     const char *pattern, ol_route_handler handler, void *ctx);

/** Start the event loop (blocking) */
int  ol_server_run(ol_server *srv);

/** Stop the server */
void ol_server_stop(ol_server *srv);

/** Free server resources */
void ol_server_free(ol_server *srv);

/* ---- Response helpers ---- */

/** Set response header */
void ol_resp_header(ol_http_response *resp, const char *name, const char *value);

/** Send full response */
void ol_resp_send(ol_http_response *resp, int status, const char *content_type,
                  const char *body, size_t body_len);

/** Send JSON response */
void ol_resp_json(ol_http_response *resp, int status, const char *json);

/** Send error response */
void ol_resp_error(ol_http_response *resp, int status, const char *message);

/** Begin SSE streaming */
void ol_resp_sse_start(ol_http_response *resp);

/** Send SSE event */
void ol_resp_sse_event(ol_http_response *resp, const char *event, const char *data);

/** End SSE stream */
void ol_resp_sse_end(ol_http_response *resp);

#ifdef __cplusplus
}
#endif

#endif /* OL_SERVER_H */
