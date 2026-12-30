/*
 * IdP token store. Off unless a provider sets IdpTokens.Store.
 * Database calls use OIDC_RP.Database and do not require StoreBackend
 * "database". Claim-before-refresh is mandatory: a refresh runs only
 * after QueryRef #200 wins the row.
 */

#ifndef OIDC_RP_IDP_H
#define OIDC_RP_IDP_H

#include <stdbool.h>
#include <stddef.h>
#include <time.h>

#include <jansson.h>

#include <src/config/config_oidc_rp.h>
#include <src/api/auth/oidc_rp/oidc_rp_token.h>
#include <src/api/auth/oidc_rp/oidc_rp_idtoken.h>

typedef struct QueryResult QueryResult;

#define OIDC_RP_QREF_IDP_UPSERT 198
#define OIDC_RP_QREF_IDP_READ 199
#define OIDC_RP_QREF_IDP_CLAIM 200
#define OIDC_RP_QREF_IDP_COMMIT 201
#define OIDC_RP_QREF_IDP_REKEY 202
#define OIDC_RP_QREF_IDP_DELETE_JWT 203
#define OIDC_RP_QREF_IDP_DELETE_ACCOUNT 204
#define OIDC_RP_QREF_IDP_FIND_SID 205
#define OIDC_RP_QREF_IDP_SWEEP 206
#define OIDC_RP_QREF_LOGOUT_RECORD 207
#define OIDC_RP_QREF_LOGOUT_SWEEP 208

typedef struct OidcRpIdpHeld {
    char *access_token;
    char *refresh_token;
    char *sid;
    char *sub;
    long expires_in;
    long refresh_expires_in;
} OidcRpIdpHeld;

typedef struct OidcRpIdpRow {
    bool found;
    int account_id;
    char *provider;
    char *idp_sub;
    char *idp_sid;
    char *payload_enc;
    long access_exp;
    long refresh_exp;
    long token_version;
    char *refresh_owner;
    long refresh_until;
    long now_unix;
} OidcRpIdpRow;

typedef enum OidcRpIdpAccessStatus {
    OIDC_RP_IDP_ACCESS_OK = 0,
    OIDC_RP_IDP_ACCESS_NONE = 1,
    OIDC_RP_IDP_ACCESS_EXPIRED = 2,
    OIDC_RP_IDP_ACCESS_UPSTREAM = 3,
    OIDC_RP_IDP_ACCESS_TIMEOUT = 4
} OidcRpIdpAccessStatus;

/* Production leaves these NULL, 0, or empty. Tests assign them. */
extern QueryResult *(*oidc_rp_idp_query_hook)(int query_ref, json_t *params);
extern int (*oidc_rp_idp_refresh_hook)(const OIDCRPProviderConfig *provider,
                                       const char *refresh_token,
                                       OidcRpRefreshResult *out);
extern void (*oidc_rp_idp_sleep_hook)(int ms);
extern time_t (*oidc_rp_idp_now_hook)(void);
extern char oidc_rp_idp_owner_override[80];
extern int oidc_rp_idp_test_account_purge;

bool oidc_rp_idp_any_store(void);
bool oidc_rp_idp_any_logout(void);
bool oidc_rp_idp_db_ready(void);
const OIDCRPProviderConfig *oidc_rp_idp_provider(const char *name);
time_t oidc_rp_idp_now(void);
void oidc_rp_idp_sleep_ms(int ms);
bool oidc_rp_idp_make_owner(char *out, size_t cap);

QueryResult *oidc_rp_idp_exec(int query_ref, json_t *params);
json_t *oidc_rp_idp_params_new(void);
void oidc_rp_idp_param_string(json_t *params, const char *key, const char *value);
void oidc_rp_idp_param_int(json_t *params, const char *key, long long value);
bool oidc_rp_idp_json_long(json_t *value, long *out);
char *oidc_rp_idp_dup_field(json_t *row, const char *key);

void oidc_rp_idp_row_free(OidcRpIdpRow *row);
/* 1 found, 0 none, -1 query error. */
int oidc_rp_idp_read(const char *jwt_hash, OidcRpIdpRow *row);
int oidc_rp_idp_affected(const QueryResult *result);

char *oidc_rp_idp_seal_b64(const OIDCRPProviderConfig *provider,
                           const char *jwt_hash,
                           const char *access_token,
                           const char *refresh_token);
char *oidc_rp_idp_open_b64(const OIDCRPProviderConfig *provider,
                           const char *jwt_hash,
                           const char *payload_b64);

bool oidc_rp_idp_upsert(const char *jwt_hash, int account_id, const char *provider,
                        const char *idp_sub, const char *idp_sid, const char *payload_b64,
                        long access_exp, long refresh_exp);
/* 1 won, 0 lost, -1 error. */
int oidc_rp_idp_claim(const char *jwt_hash, long expected_version,
                      const char *owner, int lock_seconds);
int oidc_rp_idp_commit(const char *jwt_hash, const char *owner, long expected_version,
                       const char *payload_b64, long access_exp, long refresh_exp);
bool oidc_rp_idp_rekey(const char *old_hash, const char *new_hash);
bool oidc_rp_idp_delete_jwt(const char *jwt_hash);
bool oidc_rp_idp_purge_account(int account_id);
void oidc_rp_idp_sweep(void);

void oidc_rp_idp_held_clear(OidcRpIdpHeld *held);
void oidc_rp_idp_capture(OidcRpIdpHeld *held, const OIDCRPProviderConfig *provider,
                         const OidcRpTokenResponse *tokens,
                         const OidcRpIdTokenClaims *claims);
void oidc_rp_idp_save_login(const OIDCRPProviderConfig *provider, const char *jwt_hash,
                            int account_id, const OidcRpIdpHeld *held);
void oidc_rp_idp_save_sid_only(const OIDCRPProviderConfig *provider, const char *jwt_hash,
                               int account_id, const OidcRpIdpHeld *held);

OidcRpIdpAccessStatus oidc_rp_idp_copy_access(const OIDCRPProviderConfig *provider,
                                             const char *jwt_hash,
                                             const char *payload_enc,
                                             char **access_out);
OidcRpIdpAccessStatus oidc_rp_idp_refresh_won(const OIDCRPProviderConfig *provider,
                                             const char *jwt_hash,
                                             const OidcRpIdpRow *row,
                                             const char *owner,
                                             char **access_out);
OidcRpIdpAccessStatus oidc_rp_idp_ensure_access(const char *jwt_hash, char **access_out,
                                               const OIDCRPProviderConfig **provider_out);
void oidc_rp_idp_revoke_row(const OidcRpIdpRow *row, const char *jwt_hash);
void oidc_rp_idp_forget_jwt(const char *jwt_hash);

#endif /* OIDC_RP_IDP_H */
