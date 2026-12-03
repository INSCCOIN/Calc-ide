/* http.h - a small HTTP/1.1 client (GET), plain or HTTPS. */
#ifndef HTTP_H
#define HTTP_H

#include <stdint.h>

/* body bytes as they arrive; return < 0 to stop */
typedef int (*http_sink)(void *ctx, const void *data, int n);
/* called about 5 times a second; total is -1 when the server did not say */
typedef void (*http_progress)(void *ctx, uint32_t got, int32_t total, uint32_t ms);

/* gh:user/repo/path[@branch] -> https://raw.githubusercontent.com/...;
 * a bare host/path gets http://. 0 if it does not fit or is not a URL. */
int http_expand_url(const char *in, char *out, int cap);

/* GET url, following up to 5 redirects. Returns the HTTP status (the body
 * of a non-2xx answer is not passed to sink) or a NET_* error with err set.
 * limit_kbs caps the speed (0 = none). */
int http_get(const char *url, http_sink sink, void *ctx, http_progress prog, void *pctx,
             int limit_kbs, char *err, int errlen);

#endif
