/*
 * http_client.h — HTTP Client (for HuggingFace downloads)
 */

#ifndef OL_HTTP_CLIENT_H
#define OL_HTTP_CLIENT_H

#include <stddef.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef struct ol_http_response_data {
    char   *body;
    size_t  body_len;
    int     status_code;
    char    content_type[128];
    size_t  content_length;
} ol_http_response_data;

/** Simple HTTP GET. Caller must free response body. */
int ol_http_get(const char *url, ol_http_response_data *resp);

/** HTTP GET streaming to file with progress callback. */
typedef void (*ol_download_progress_cb)(size_t downloaded, size_t total, void *userdata);

int ol_http_download(const char *url, const char *output_path,
                     ol_download_progress_cb progress_cb, void *userdata);

void ol_http_response_free(ol_http_response_data *resp);

#ifdef __cplusplus
}
#endif

#endif /* OL_HTTP_CLIENT_H */
