/*
 * Account proxy. POST on a provider AccountProxy.Path forwards an
 * allowlisted method and path to that provider's issuer, using the
 * stored IdP access token. Off unless AccountProxy.Enabled is set.
 * The Hydrogen JWT never leaves this module as a Lua value.
 */

#ifndef OIDC_RP_ACCOUNT_H
#define OIDC_RP_ACCOUNT_H

#include <stdbool.h>
#include <stddef.h>

#include <jansson.h>
#include <microhttpd.h>

#include <src/config/config_oidc_rp.h>
#include <src/api/auth/oidc_rp/oidc_rp_http.h>

typedef enum OidcRpProxyStatus {
    OIDC_RP_PROXY_OK = 0,
    OIDC_RP_PROXY_BAD_REQUEST,
    OIDC_RP_PROXY_UNAUTHORIZED,
    OIDC_RP_PROXY_FORBIDDEN,
    OIDC_RP_PROXY_NOT_FOUND,
    OIDC_RP_PROXY_EXPIRED,
    OIDC_RP_PROXY_UPSTREAM,
    OIDC_RP_PROXY_TOO_LARGE,
    OIDC_RP_PROXY_TIMEOUT,
    OIDC_RP_PROXY_NOT_CONFIGURED,
    OIDC_RP_PROXY_UNBOUND
} OidcRpProxyStatus;

typedef struct OidcRpProxyResult {
    OidcRpProxyStatus status;
    long http_status;
    json_t *json;
} OidcRpProxyResult;

bool oidc_rp_account_any_enabled(void);
bool oidc_rp_account_text_rejected(const char *text, bool reject_query_mark);
bool oidc_rp_account_claims_post(const char *method, const char *router_path);

OidcRpProxyStatus oidc_rp_account_status_from_http(const OidcRpHttpResponse *http,
                                                  size_t max_bytes);
void oidc_rp_account_result_clear(OidcRpProxyResult *result);

/* timeout_seconds <= 0 uses the provider timeout. query may be NULL. */
OidcRpProxyStatus oidc_rp_account_request(const char *jwt_hash, const char *method,
                                         const char *path, const char *query,
                                         int timeout_seconds, OidcRpProxyResult *out);

enum MHD_Result oidc_rp_account_handle_post(struct MHD_Connection *connection,
                                           const char *url, const char *method,
                                           const char *version,
                                           const char *upload_data,
                                           size_t *upload_data_size,
                                           void **con_cls);

#endif /* OIDC_RP_ACCOUNT_H */
