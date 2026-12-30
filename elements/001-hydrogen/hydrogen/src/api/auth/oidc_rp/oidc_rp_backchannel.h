/*
 * Back-channel logout. POST of a logout_token on a provider
 * BackchannelLogout.Path ends the matching Hydrogen sessions.
 * Off unless BackchannelLogout.Enabled is set. No Bearer token.
 */

#ifndef OIDC_RP_BACKCHANNEL_H
#define OIDC_RP_BACKCHANNEL_H

#include <stdbool.h>
#include <stddef.h>
#include <time.h>

#include <jansson.h>
#include <microhttpd.h>

#include <src/config/config_oidc_rp.h>
#include "oidc_rp_account.h"

#define OIDC_RP_BACKCHANNEL_EVENT "http://schemas.openid.net/event/backchannel-logout"
#define OIDC_RP_LOGOUT_TOKEN_MAX 16384

typedef struct OidcRpLogoutClaims {
    char *iss;
    char *sub;
    char *sid;
    char *jti;
} OidcRpLogoutClaims;

typedef struct OidcRpLogoutScratch {
    char *buf;
    char *alg;
    char *kid;
    unsigned char *sig;
    unsigned char *signing;
    json_t *root;
    char *aud;
} OidcRpLogoutScratch;

bool oidc_rp_backchannel_claims(const char *method, const char *router_path);
bool oidc_rp_ingress_claims(const char *method, const char *router_path);
const char *oidc_rp_backchannel_router_path(const char *url);

enum MHD_Result oidc_rp_backchannel_handle(struct MHD_Connection *connection,
                                          const char *url, const char *method,
                                          const char *version,
                                          const char *upload_data,
                                          size_t *upload_data_size,
                                          void **con_cls);
enum MHD_Result oidc_rp_ingress_handle(struct MHD_Connection *connection,
                                      const char *url, const char *method,
                                      const char *version,
                                      const char *upload_data,
                                      size_t *upload_data_size,
                                      void **con_cls);

bool oidc_rp_backchannel_form_type(const char *ctype);
char *oidc_rp_backchannel_percent_decode(const char *in, size_t in_len, size_t cap);
char *oidc_rp_backchannel_form_token(const char *body, size_t len);
enum MHD_Result oidc_rp_backchannel_send_empty(struct MHD_Connection *connection);
enum MHD_Result oidc_rp_backchannel_send_error(struct MHD_Connection *connection,
                                              unsigned int status,
                                              const char *error,
                                              const char *description);

json_t *oidc_rp_backchannel_payload(const char *token);
bool oidc_rp_backchannel_peek_iss(const char *token, char **iss_out);
const OIDCRPProviderConfig *oidc_rp_backchannel_provider(const char *iss);
void oidc_rp_backchannel_scratch_clear(OidcRpLogoutScratch *scratch);
void oidc_rp_backchannel_claims_free(OidcRpLogoutClaims *claims);

/* 0 accepted, 1 rejected. error_out receives a stable description. */
int oidc_rp_backchannel_accept(const OIDCRPProviderConfig *provider,
                              const char *jwks_uri, const char *logout_token,
                              time_t now, OidcRpLogoutClaims *out,
                              const char **error_out);

bool oidc_rp_backchannel_jti_hash(const char *jti, char out[65]);
/* 1 fresh, 0 replay, -1 query error. */
int oidc_rp_backchannel_record(const OIDCRPProviderConfig *provider,
                              const char *jti_hash);
void oidc_rp_backchannel_sweep(void);
bool oidc_rp_backchannel_revoke_jwt(const char *jwt_hash);
bool oidc_rp_backchannel_revoke_account(int account_id);
int oidc_rp_backchannel_end_sid(const char *provider_name, const char *sid);
int oidc_rp_backchannel_end_sub(const char *iss, const char *sub);

/* HTTP 200, 400, or 503. error_out is NULL on 200. */
int oidc_rp_backchannel_process(const char *logout_token, time_t now,
                               const char **error_out);

#endif /* OIDC_RP_BACKCHANNEL_H */
