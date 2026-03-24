/*
 * http_client.c — HTTP Client (curl subprocess)
 *
 * Uses system curl as a subprocess for downloads.
 * URLs are validated and sanitized before passing to the shell.
 */

#include "util/http_client.h"
#include "olala.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <ctype.h>

/* ============================================================================
 * URL Sanitization — Prevent command injection
 * ========================================================================= */

/**
 * Validate that a URL is safe to pass to a shell command.
 * Rejects URLs containing shell metacharacters and requires http(s) scheme.
 * Returns OL_OK if safe, OL_ERR_INVALID_PARAM otherwise.
 */
static int sanitize_url(const char *url) {
    if (!url || !url[0]) return OL_ERR_INVALID_PARAM;

    /* Must start with http:// or https:// */
    if (strncmp(url, "http://", 7) != 0 && strncmp(url, "https://", 8) != 0) {
        ol_set_error_detail("URL must start with http:// or https://");
        return OL_ERR_INVALID_PARAM;
    }

    /* Reject shell metacharacters that could allow command injection */
    const char *dangerous = ";|&$`(){}!#\n\r\\";
    for (const char *p = url; *p; p++) {
        if (strchr(dangerous, *p)) {
            ol_set_error_detail("URL contains illegal character: '%c'", *p);
            return OL_ERR_INVALID_PARAM;
        }
        /* Reject non-printable characters */
        if (!isprint((unsigned char)*p)) {
            ol_set_error_detail("URL contains non-printable character at offset %d",
                                (int)(p - url));
            return OL_ERR_INVALID_PARAM;
        }
    }

    /* Reject single quotes (used in our shell command wrapping) */
    if (strchr(url, '\'')) {
        ol_set_error_detail("URL contains illegal character: single quote");
        return OL_ERR_INVALID_PARAM;
    }

    return OL_OK;
}

/* ============================================================================
 * HTTP GET
 * ========================================================================= */

int ol_http_get(const char *url, ol_http_response_data *resp) {
    if (!url || !resp) return OL_ERR_INVALID_PARAM;

    /* Validate URL before passing to shell */
    int san = sanitize_url(url);
    if (san != OL_OK) return san;

    memset(resp, 0, sizeof(*resp));

    /* Use popen + curl with sanitized URL */
    char cmd[2048];
    snprintf(cmd, sizeof(cmd),
             "curl -s -w '\\n%%{http_code}' '%s' 2>/dev/null", url);

    FILE *fp = popen(cmd, "r");
    if (!fp) return OL_ERR_NETWORK;

    size_t cap = 4096;
    resp->body = (char *)malloc(cap);
    if (!resp->body) { pclose(fp); return OL_ERR_OUT_OF_MEMORY; }
    resp->body_len = 0;

    char buf[4096];
    while (fgets(buf, sizeof(buf), fp)) {
        size_t n = strlen(buf);
        if (resp->body_len + n >= cap) {
            cap *= 2;
            char *newbuf = (char *)realloc(resp->body, cap);
            if (!newbuf) {
                free(resp->body);
                resp->body = NULL;
                pclose(fp);
                return OL_ERR_OUT_OF_MEMORY;
            }
            resp->body = newbuf;
        }
        memcpy(resp->body + resp->body_len, buf, n);
        resp->body_len += n;
    }

    int ret = pclose(fp);
    if (ret != 0) {
        free(resp->body);
        resp->body = NULL;
        return OL_ERR_NETWORK;
    }

    /* Extract status code from last line */
    if (resp->body_len >= 3) {
        char *last_newline = NULL;
        for (size_t i = resp->body_len - 1; i > 0; i--) {
            if (resp->body[i] == '\n' && i < resp->body_len - 1) {
                last_newline = resp->body + i;
                break;
            }
        }
        if (last_newline) {
            resp->status_code = atoi(last_newline + 1);
            *last_newline = '\0';
            resp->body_len = last_newline - resp->body;
        }
    }

    return OL_OK;
}

/* ============================================================================
 * HTTP Download
 * ========================================================================= */

/**
 * Sanitize a file path for shell safety.
 * Rejects shell metacharacters in the output path.
 */
static int sanitize_path(const char *path) {
    if (!path || !path[0]) return OL_ERR_INVALID_PARAM;

    /* Reject shell metacharacters */
    const char *dangerous = ";|&$`(){}!#\n\r";
    for (const char *p = path; *p; p++) {
        if (strchr(dangerous, *p)) {
            ol_set_error_detail("Path contains illegal character: '%c'", *p);
            return OL_ERR_INVALID_PARAM;
        }
    }

    /* Reject single quotes (used in our shell command wrapping) */
    if (strchr(path, '\'')) {
        ol_set_error_detail("Path contains illegal character: single quote");
        return OL_ERR_INVALID_PARAM;
    }

    return OL_OK;
}

int ol_http_download(const char *url, const char *output_path,
                     ol_download_progress_cb progress_cb, void *userdata) {
    if (!url || !output_path) return OL_ERR_INVALID_PARAM;

    /* Validate URL and path before passing to shell */
    int san = sanitize_url(url);
    if (san != OL_OK) return san;

    san = sanitize_path(output_path);
    if (san != OL_OK) return san;

    /* Use system curl with progress and sanitized arguments */
    char cmd[2048];
    snprintf(cmd, sizeof(cmd),
             "curl -L -o '%s' --progress-bar '%s' 2>&1", output_path, url);

    int ret = system(cmd);
    return (ret == 0) ? OL_OK : OL_ERR_DOWNLOAD;
}

void ol_http_response_free(ol_http_response_data *resp) {
    if (resp && resp->body) {
        free(resp->body);
        resp->body = NULL;
    }
}
