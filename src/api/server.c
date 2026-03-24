/*
 * server.c — Lightweight HTTP Server Implementation
 *
 * Uses kqueue (macOS/BSD) or epoll (Linux) for non-blocking I/O.
 * Parses HTTP/1.1 requests and dispatches to registered handlers.
 */

#include "api/server.h"
#include "core/log.h"
#include "core/threadpool.h"
#include "olala.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <errno.h>
#include <ctype.h>
#include <unistd.h>
#include <fcntl.h>
#include <signal.h>
#include <sys/socket.h>
#include <netinet/in.h>
#include <arpa/inet.h>
#include <netinet/tcp.h>

#ifdef OLALA_PLATFORM_MACOS
#include <sys/event.h>
#elif defined(OLALA_PLATFORM_LINUX)
#include <sys/epoll.h>
#endif

/* ============================================================================
 * Response helpers
 * ========================================================================= */

static void send_all(int fd, const char *buf, size_t len) {
    size_t sent = 0;
    while (sent < len) {
        ssize_t n = write(fd, buf + sent, len - sent);
        if (n <= 0) break;
        sent += n;
    }
}

static const char *http_status_text(int status) {
    switch (status) {
        case 200: return "OK";
        case 201: return "Created";
        case 204: return "No Content";
        case 400: return "Bad Request";
        case 404: return "Not Found";
        case 405: return "Method Not Allowed";
        case 413: return "Payload Too Large";
        case 500: return "Internal Server Error";
        case 501: return "Not Implemented";
        case 503: return "Service Unavailable";
        default:  return "Unknown";
    }
}

static void send_headers(ol_http_response *resp) {
    if (resp->headers_sent) return;
    resp->headers_sent = true;

    char buf[4096];
    int off = snprintf(buf, sizeof(buf), "HTTP/1.1 %d %s\r\n",
                       resp->status, http_status_text(resp->status));

    for (int i = 0; i < resp->n_headers; i++) {
        if (off >= (int)sizeof(buf) - 4) break; /* Prevent buffer overflow */
        off += snprintf(buf + off, sizeof(buf) - off, "%s: %s\r\n",
                        resp->headers[i].name, resp->headers[i].value);
    }
    if (off < (int)sizeof(buf) - 2) {
        off += snprintf(buf + off, sizeof(buf) - off, "\r\n");
    }
    send_all(resp->fd, buf, off);
}

void ol_resp_header(ol_http_response *resp, const char *name, const char *value) {
    if (resp->n_headers >= OL_MAX_HEADERS) return;
    strncpy(resp->headers[resp->n_headers].name, name, 127);
    resp->headers[resp->n_headers].name[127] = '\0';
    strncpy(resp->headers[resp->n_headers].value, value, 511);
    resp->headers[resp->n_headers].value[511] = '\0';
    resp->n_headers++;
}

void ol_resp_send(ol_http_response *resp, int status, const char *content_type,
                  const char *body, size_t body_len) {
    resp->status = status;
    ol_resp_header(resp, "Content-Type", content_type);

    char len_str[32];
    snprintf(len_str, sizeof(len_str), "%zu", body_len);
    ol_resp_header(resp, "Content-Length", len_str);
    ol_resp_header(resp, "Connection", "close");
    ol_resp_header(resp, "Access-Control-Allow-Origin", "*");

    send_headers(resp);
    if (body && body_len > 0) {
        send_all(resp->fd, body, body_len);
    }
}

void ol_resp_json(ol_http_response *resp, int status, const char *json) {
    ol_resp_send(resp, status, "application/json", json, strlen(json));
}

void ol_resp_error(ol_http_response *resp, int status, const char *message) {
    /* Sanitize message: escape quotes to prevent JSON injection */
    char safe_msg[256];
    int j = 0;
    for (int i = 0; message[i] && j < (int)sizeof(safe_msg) - 2; i++) {
        if (message[i] == '"' || message[i] == '\\') {
            safe_msg[j++] = '\\';
        }
        if (j < (int)sizeof(safe_msg) - 1) safe_msg[j++] = message[i];
    }
    safe_msg[j] = '\0';

    char buf[512];
    snprintf(buf, sizeof(buf),
             "{\"error\":{\"message\":\"%s\",\"type\":\"error\",\"code\":%d}}",
             safe_msg, status);
    ol_resp_json(resp, status, buf);
}

void ol_resp_sse_start(ol_http_response *resp) {
    resp->status = 200;
    resp->streaming = true;
    ol_resp_header(resp, "Content-Type", "text/event-stream");
    ol_resp_header(resp, "Cache-Control", "no-cache");
    ol_resp_header(resp, "Connection", "keep-alive");
    ol_resp_header(resp, "Access-Control-Allow-Origin", "*");
    ol_resp_header(resp, "X-Accel-Buffering", "no");
    send_headers(resp);
}

void ol_resp_sse_event(ol_http_response *resp, const char *event, const char *data) {
    char buf[8192];
    int n;
    if (event) {
        n = snprintf(buf, sizeof(buf), "event: %s\ndata: %s\n\n", event, data);
    } else {
        n = snprintf(buf, sizeof(buf), "data: %s\n\n", data);
    }
    send_all(resp->fd, buf, n);
}

void ol_resp_sse_end(ol_http_response *resp) {
    send_all(resp->fd, "data: [DONE]\n\n", 14);
}

/* ============================================================================
 * HTTP Parser (minimal)
 * ========================================================================= */

static int parse_method(const char *s) {
    if (strncmp(s, "GET", 3) == 0)     return OL_HTTP_GET;
    if (strncmp(s, "POST", 4) == 0)    return OL_HTTP_POST;
    if (strncmp(s, "PUT", 3) == 0)     return OL_HTTP_PUT;
    if (strncmp(s, "DELETE", 6) == 0)  return OL_HTTP_DELETE;
    if (strncmp(s, "OPTIONS", 7) == 0) return OL_HTTP_OPTIONS;
    if (strncmp(s, "HEAD", 4) == 0)    return OL_HTTP_HEAD;
    return -1; /* Unknown method */
}

static int parse_request(const char *raw, size_t raw_len, ol_http_request *req) {
    memset(req, 0, sizeof(*req));

    /* Request line: METHOD PATH HTTP/1.1 */
    const char *eol = strstr(raw, "\r\n");
    if (!eol) return -1;

    /* Method — reject unknown methods */
    int method = parse_method(raw);
    if (method < 0) return -1;
    req->method = (ol_http_method)method;

    /* Path */
    const char *path_start = strchr(raw, ' ');
    if (!path_start) return -1;
    path_start++;

    const char *path_end = strchr(path_start, ' ');
    if (!path_end) return -1;

    /* Split path and query */
    const char *q = memchr(path_start, '?', path_end - path_start);
    if (q) {
        size_t plen = q - path_start;
        if (plen >= sizeof(req->path)) plen = sizeof(req->path) - 1;
        memcpy(req->path, path_start, plen);

        size_t qlen = path_end - q - 1;
        if (qlen >= sizeof(req->query)) qlen = sizeof(req->query) - 1;
        memcpy(req->query, q + 1, qlen);
    } else {
        size_t plen = path_end - path_start;
        if (plen >= sizeof(req->path)) plen = sizeof(req->path) - 1;
        memcpy(req->path, path_start, plen);
    }

    /* Headers */
    const char *p = eol + 2;
    while (p < raw + raw_len) {
        eol = strstr(p, "\r\n");
        if (!eol || eol == p) break;

        if (req->n_headers >= OL_MAX_HEADERS) break;

        const char *colon = memchr(p, ':', eol - p);
        if (!colon) { p = eol + 2; continue; }

        size_t nlen = colon - p;
        if (nlen >= 128) nlen = 127;
        memcpy(req->headers[req->n_headers].name, p, nlen);

        const char *val = colon + 1;
        while (val < eol && *val == ' ') val++;
        size_t vlen = eol - val;
        if (vlen >= 512) vlen = 511;
        memcpy(req->headers[req->n_headers].value, val, vlen);

        /* Track content-length (validated) */
        if (strncasecmp(req->headers[req->n_headers].name, "content-length", 14) == 0) {
            char *endptr = NULL;
            unsigned long cl = strtoul(req->headers[req->n_headers].value, &endptr, 10);
            /* Reject non-numeric or empty content-length */
            if (endptr && endptr != req->headers[req->n_headers].value) {
                req->content_length = (size_t)cl;
            }
        }

        req->n_headers++;
        p = eol + 2;
    }

    /* Body */
    const char *body_start = strstr(raw, "\r\n\r\n");
    if (body_start) {
        body_start += 4;
        req->body = (char *)body_start;
        req->body_len = raw_len - (body_start - raw);
    }

    return 0;
}

/* ============================================================================
 * Route matching
 * ========================================================================= */

static int match_route(const ol_route *route, const ol_http_request *req) {
    if (route->method != req->method) return 0;

    const char *pat = route->pattern;
    const char *path = req->path;

    /* Simple matching with wildcard segments */
    while (*pat && *path) {
        if (*pat == '{') {
            /* Skip to end of param name */
            while (*pat && *pat != '}') pat++;
            if (*pat) pat++;

            /* Consume path segment */
            while (*path && *path != '/') path++;
        } else {
            if (*pat != *path) return 0;
            pat++;
            path++;
        }
    }

    return (*pat == '\0' && *path == '\0');
}

static void extract_path_params(const char *pattern, ol_http_request *req) {
    const char *pat = pattern;
    const char *path = req->path;
    req->n_path_params = 0;

    while (*pat && *path) {
        if (*pat == '{') {
            while (*pat && *pat != '}') pat++;
            if (*pat) pat++;

            /* Extract value */
            int idx = req->n_path_params;
            if (idx < 4) {
                int i = 0;
                while (*path && *path != '/' && i < 127) {
                    req->path_params[idx][i++] = *path++;
                }
                req->path_params[idx][i] = '\0';
                req->n_path_params++;
            }
        } else {
            pat++;
            path++;
        }
    }
}

/* ============================================================================
 * Server
 * ========================================================================= */

static int __attribute__((unused)) set_nonblocking(int fd) {
    int flags = fcntl(fd, F_GETFL, 0);
    return fcntl(fd, F_SETFL, flags | O_NONBLOCK);
}

int ol_server_init(ol_server *srv, const char *host, int port, void *app_ctx) {
    memset(srv, 0, sizeof(*srv));
    strncpy(srv->host, host, sizeof(srv->host) - 1);
    srv->port = port;
    srv->max_clients = OL_MAX_CLIENTS;
    srv->app_ctx = app_ctx;
    srv->running = 1;

    /* Create thread pool for concurrent request handling */
    ol_thread_pool *pool = (ol_thread_pool *)calloc(1, sizeof(ol_thread_pool));
    if (pool) {
        ol_pool_init(pool, 0); /* 0 = auto-detect CPU count */
        srv->pool = pool;
    }

    return OL_OK;
}

int ol_server_route(ol_server *srv, ol_http_method method,
                    const char *pattern, ol_route_handler handler, void *ctx) {
    if (srv->n_routes >= OL_MAX_ROUTES) return OL_ERR_INVALID_PARAM;

    ol_route *r = &srv->routes[srv->n_routes++];
    r->method  = method;
    r->handler = handler;
    r->ctx     = ctx ? ctx : srv->app_ctx;
    strncpy(r->pattern, pattern, sizeof(r->pattern) - 1);

    return OL_OK;
}

static void handle_client(ol_server *srv, int client_fd) {
    /* Set read timeout to prevent slow-client DoS */
    struct timeval tv = { .tv_sec = 30, .tv_usec = 0 };
    setsockopt(client_fd, SOL_SOCKET, SO_RCVTIMEO, &tv, sizeof(tv));

    char buf[OL_READ_BUF_SIZE];
    size_t total = 0;

    /* Read request (simple: read until we have headers + body) */
    while (total < sizeof(buf) - 1) {
        ssize_t n = read(client_fd, buf + total, sizeof(buf) - 1 - total);
        if (n <= 0) break;
        total += n;
        buf[total] = '\0';

        /* Check if we have complete headers */
        char *hdr_end = strstr(buf, "\r\n\r\n");
        if (hdr_end) {
            /* Check content-length */
            char *cl = strcasestr(buf, "content-length:");
            if (cl) {
                size_t content_len = (size_t)atol(cl + 15);
                /* Reject oversized requests (max 10MB) */
                if (content_len > 10 * 1024 * 1024) {
                    ol_http_response resp = {.fd = client_fd};
                    ol_resp_error(&resp, 413, "Request body too large (max 10MB)");
                    close(client_fd);
                    return;
                }
                size_t body_start = (hdr_end + 4) - buf;
                size_t body_received = total - body_start;
                if (body_received >= content_len) break;
            } else {
                break;
            }
        }
    }

    if (total == 0) {
        close(client_fd);
        return;
    }

    /* Parse request */
    ol_http_request req;
    if (parse_request(buf, total, &req) < 0) {
        close(client_fd);
        return;
    }

    /* CORS preflight */
    if (req.method == OL_HTTP_OPTIONS) {
        ol_http_response resp = {.fd = client_fd};
        ol_resp_header(&resp, "Access-Control-Allow-Origin", "*");
        ol_resp_header(&resp, "Access-Control-Allow-Methods", "GET,POST,PUT,DELETE,OPTIONS");
        ol_resp_header(&resp, "Access-Control-Allow-Headers", "Content-Type,Authorization");
        ol_resp_send(&resp, 204, "text/plain", "", 0);
        close(client_fd);
        return;
    }

    /* Find matching route */
    ol_http_response resp = {.fd = client_fd};

    for (int i = 0; i < srv->n_routes; i++) {
        if (match_route(&srv->routes[i], &req)) {
            extract_path_params(srv->routes[i].pattern, &req);
            srv->routes[i].handler(&req, &resp, srv->routes[i].ctx);

            if (!resp.streaming) {
                close(client_fd);
            }
            return;
        }
    }

    /* 404 */
    ol_resp_error(&resp, 404, "Not found");
    close(client_fd);
}

/* Context for thread-pool dispatched client handling */
typedef struct {
    ol_server *srv;
    int        client_fd;
} client_task_ctx;

static void handle_client_task(void *arg) {
    client_task_ctx *ctx = (client_task_ctx *)arg;
    handle_client(ctx->srv, ctx->client_fd);
    free(ctx);
}

int ol_server_run(ol_server *srv) {
    /* Create socket */
    srv->listen_fd = socket(AF_INET, SOCK_STREAM, 0);
    if (srv->listen_fd < 0) {
        return OL_ERR_IO;
    }

    int opt = 1;
    setsockopt(srv->listen_fd, SOL_SOCKET, SO_REUSEADDR, &opt, sizeof(opt));
    setsockopt(srv->listen_fd, SOL_SOCKET, SO_REUSEPORT, &opt, sizeof(opt));

    struct sockaddr_in addr = {
        .sin_family = AF_INET,
        .sin_port   = htons(srv->port),
    };
    inet_pton(AF_INET, srv->host, &addr.sin_addr);

    if (bind(srv->listen_fd, (struct sockaddr *)&addr, sizeof(addr)) < 0) {
        close(srv->listen_fd);
        return OL_ERR_IO;
    }

    if (listen(srv->listen_fd, 128) < 0) {
        close(srv->listen_fd);
        return OL_ERR_IO;
    }

    fprintf(stderr, "olala server listening on http://%s:%d (multi-threaded)\n",
            srv->host, srv->port);

    /* Accept loop: dispatch clients to thread pool */
    while (srv->running) {
        struct sockaddr_in client_addr;
        socklen_t client_len = sizeof(client_addr);
        int client_fd = accept(srv->listen_fd, (struct sockaddr *)&client_addr, &client_len);

        if (client_fd < 0) {
            if (errno == EINTR) continue;
            break;
        }

        /* Disable Nagle for low-latency streaming */
        int flag = 1;
        setsockopt(client_fd, IPPROTO_TCP, TCP_NODELAY, &flag, sizeof(flag));

        /* Dispatch to thread pool */
        if (srv->pool) {
            client_task_ctx *ctx = (client_task_ctx *)malloc(sizeof(client_task_ctx));
            if (ctx) {
                ctx->srv = srv;
                ctx->client_fd = client_fd;
                ol_pool_submit((ol_thread_pool *)srv->pool, handle_client_task, ctx);
            } else {
                /* Fallback: handle inline if OOM */
                handle_client(srv, client_fd);
            }
        } else {
            /* No pool: handle inline (backwards compat) */
            handle_client(srv, client_fd);
        }
    }

    return OL_OK;
}

void ol_server_stop(ol_server *srv) {
    srv->running = 0;
    if (srv->listen_fd > 0) {
        shutdown(srv->listen_fd, SHUT_RDWR);
    }
}

void ol_server_free(ol_server *srv) {
    /* Drain and free thread pool */
    if (srv->pool) {
        ol_pool_free((ol_thread_pool *)srv->pool);
        free(srv->pool);
        srv->pool = NULL;
    }

    if (srv->listen_fd > 0) {
        close(srv->listen_fd);
        srv->listen_fd = -1;
    }
}
