/*
 * GET /api/cors/fetch.
 *
 * JWT with a database claim. The url query parameter is an HTTPS target.
 * Success is the raw image or PDF. Errors are JSON and do not echo the URL.
 */

#ifndef CORS_FETCH_API_H
#define CORS_FETCH_API_H

#include <microhttpd.h>

#include <src/api/cors/cors_fetch.h>

//@ swagger:path /api/cors/fetch
//@ swagger:method GET
//@ swagger:operationId corsFetch
//@ swagger:tags "CORS Service"
//@ swagger:summary Fetch an HTTPS image or PDF
//@ swagger:description Fetches one HTTPS URL and returns the body when it is an image or application/pdf. Requires a valid JWT Bearer token with a database claim. SVG is refused. Redirects are not followed. Private, loopback, and metadata addresses are refused. The body is capped at 25 MB.
//@ swagger:security bearerAuth
//@ swagger:parameter url query string true "HTTPS URL to fetch"
//@ swagger:response 200 application/octet-stream {"type":"string","format":"binary"}
//@ swagger:response 400 application/json {"type":"object","properties":{"success":{"type":"boolean","example":false},"error":{"type":"string","example":"Bad URL"},"message":{"type":"string","example":"The url parameter must be an https URL"}}}
//@ swagger:response 401 application/json {"type":"object","properties":{"success":{"type":"boolean","example":false},"error":{"type":"string","example":"Invalid or expired JWT token"}}}
//@ swagger:response 403 application/json {"type":"object","properties":{"success":{"type":"boolean","example":false},"error":{"type":"string","example":"Blocked target"},"message":{"type":"string","example":"The target address is not allowed"}}}
//@ swagger:response 405 application/json {"type":"object","required":["success","error","message"],"properties":{"success":{"type":"boolean","example":false},"error":{"type":"string","example":"Method not allowed"},"message":{"type":"string","example":"Only GET requests are supported"}}}
//@ swagger:response 413 application/json {"type":"object","properties":{"success":{"type":"boolean","example":false},"error":{"type":"string","example":"Response too large"},"message":{"type":"string","example":"The target response exceeds 25 MB"}}}
//@ swagger:response 415 application/json {"type":"object","properties":{"success":{"type":"boolean","example":false},"error":{"type":"string","example":"Unsupported media type"},"message":{"type":"string","example":"Only images and PDF are allowed"}}}
//@ swagger:response 500 application/json {"type":"object","properties":{"success":{"type":"boolean","example":false},"error":{"type":"string","example":"Fetch failed"},"message":{"type":"string","example":"Fetch could not start"}}}
//@ swagger:response 502 application/json {"type":"object","properties":{"success":{"type":"boolean","example":false},"error":{"type":"string","example":"Bad gateway"},"message":{"type":"string","example":"The target request failed"}}}
//@ swagger:response 504 application/json {"type":"object","properties":{"success":{"type":"boolean","example":false},"error":{"type":"string","example":"Gateway timeout"},"message":{"type":"string","example":"The target did not respond in time"}}}
enum MHD_Result handle_cors_fetch_request(
    struct MHD_Connection *connection,
    const char *url,
    const char *method,
    const char *upload_data,
    size_t *upload_data_size,
    void **con_cls);

enum MHD_Result cors_proxy_send_error(struct MHD_Connection *connection, unsigned int status,
                                      const char *error, const char *message);

enum MHD_Result cors_proxy_send_body(struct MHD_Connection *connection,
                                     const CorsFetchResult *result);

#endif /* CORS_FETCH_API_H */
