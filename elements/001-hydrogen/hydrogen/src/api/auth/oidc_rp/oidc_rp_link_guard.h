/*
 * Optional account-create guards. Off unless the provider sets them.
 * ProvisioningLimit counts new accounts. AccountLinking email keys
 * replace #082 and claim a normalized email before #083.
 */

#ifndef OIDC_RP_LINK_GUARD_H
#define OIDC_RP_LINK_GUARD_H

#include <stdbool.h>
#include <jansson.h>

#include <src/api/auth/auth_service.h>
#include "oidc_rp_link.h"

char *oidc_rp_normalize_email(const char *email);

int oidc_rp_link_lookup_email(const OIDCRPProviderConfig *provider,
                              const char *email,
                              const char *database,
                              int *out_account_id);

OidcRpLinkResult oidc_rp_link_create_account(const OIDCRPProviderConfig *provider,
                                             const OidcRpIdTokenClaims *claims,
                                             const char *database,
                                             account_info_t **out_account);

int oidc_rp_link_guard_int_field(const json_t *row, const char *lower,
                                 const char *upper, bool *found);
char *oidc_rp_link_guard_dup_string(const json_t *row, const char *lower,
                                    const char *upper);
json_t *oidc_rp_link_guard_rows(QueryResult *result, bool *parse_ok);
QueryResult *oidc_rp_link_guard_query(int query_ref, const char *database,
                                      json_t *params);
bool oidc_rp_link_guard_finish(const OIDCRPProviderConfig *provider,
                               const char *database, const char *email_key,
                               const char *claim_token, int account_id);
OidcRpLinkResult oidc_rp_link_guard_brake(const OIDCRPProviderConfig *provider,
                                          const char *database);
bool oidc_rp_link_guard_attach(const OidcRpIdTokenClaims *claims,
                               const char *database, int account_id,
                               bool provisioned, account_info_t **out_account);
bool oidc_rp_link_guard_contact(const OIDCRPProviderConfig *provider,
                                const char *database, int account_id,
                                const char *email);
int oidc_rp_link_guard_claim(const OIDCRPProviderConfig *provider,
                             const OidcRpIdTokenClaims *claims,
                             const char *database, const char *email_key,
                             const char *claim_token,
                             account_info_t **out_account);
void oidc_rp_link_guard_warn(const OIDCRPProviderConfig *provider,
                             int new_accounts, int limit);

#endif /* OIDC_RP_LINK_GUARD_H */
