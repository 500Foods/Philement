/*
 * IdP access lifecycle. Capture at login, claim-before-refresh, and
 * best-effort RFC 7009 revoke on logout. Off unless IdpTokens.Store
 * is set. A refresh runs only after QueryRef #200 wins the row.
 */

#include <src/hydrogen.h>

#include <stdlib.h>
#include <string.h>

#include "oidc_rp_idp.h"
#include "oidc_rp_discovery.h"
#include "oidc_rp_http.h"

#define OIDC_RP_IDP_ACCESS_FALLBACK 3600L
#define OIDC_RP_IDP_REFRESH_FALLBACK 2592000L

void oidc_rp_idp_held_clear(OidcRpIdpHeld *held) {
    if (!held) return;
    token_scrub_free(&held->access_token);
    token_scrub_free(&held->refresh_token);
    free(held->sid);
    free(held->sub);
    memset(held, 0, sizeof(*held));
}

void oidc_rp_idp_capture(OidcRpIdpHeld *held, const OIDCRPProviderConfig *provider,
                         const OidcRpTokenResponse *tokens,
                         const OidcRpIdTokenClaims *claims) {
    if (!held) return;
    memset(held, 0, sizeof(*held));
    if (!provider || !tokens || !claims) return;
    if (!provider->idp_tokens_store && !provider->backchannel_logout_enabled) return;
    if (provider->idp_tokens_store) {
        if (tokens->access_token) held->access_token = strdup(tokens->access_token);
        if (tokens->refresh_token) held->refresh_token = strdup(tokens->refresh_token);
        held->expires_in = tokens->expires_in;
        held->refresh_expires_in = tokens->refresh_expires_in;
    } else {
        held->expires_in = tokens->expires_in;
    }
    if (claims->sid) held->sid = strdup(claims->sid);
    if (claims->sub) held->sub = strdup(claims->sub);
}

void oidc_rp_idp_save_login(const OIDCRPProviderConfig *provider, const char *jwt_hash,
                            int account_id, const OidcRpIdpHeld *held) {
    time_t now;
    long access_exp;
    long refresh_exp;
    char *payload;
    const char *name;

    if (!provider) return;
    if (!provider->idp_tokens_store) {
        oidc_rp_idp_save_sid_only(provider, jwt_hash, account_id, held);
        return;
    }
    name = provider->name ? provider->name : "";
    if (!jwt_hash || !jwt_hash[0] || !held || !held->sub || !held->sub[0]) return;
    if (!held->access_token || !held->access_token[0]) {
        log_this(SR_AUTH, "OIDC IdP login skipped: access token missing provider=%s",
                 LOG_LEVEL_ALERT, 1, name);
        return;
    }
    if (!oidc_rp_idp_db_ready() || !provider->idp_tokens_key_set) {
        log_this(SR_AUTH, "OIDC IdP login skipped: store not ready provider=%s",
                 LOG_LEVEL_ALERT, 1, name);
        return;
    }
    oidc_rp_idp_sweep();
    now = oidc_rp_idp_now();
    /* Missing expires_in must not force a refresh on every later call. */
    access_exp = held->expires_in > 0 ? (long)now + held->expires_in
                                      : (long)now + OIDC_RP_IDP_ACCESS_FALLBACK;
    if (held->refresh_token && held->refresh_token[0]) {
        /* A refresh with no expiry outlives the access token so sweep
         * does not drop a token the IdP may still accept. 30 days. */
        refresh_exp = held->refresh_expires_in > 0
                          ? (long)now + held->refresh_expires_in
                          : (long)now + OIDC_RP_IDP_REFRESH_FALLBACK;
    } else {
        refresh_exp = 0;
    }
    payload = oidc_rp_idp_seal_b64(provider, jwt_hash, held->access_token,
                                   held->refresh_token);
    if (!payload) {
        log_this(SR_AUTH, "OIDC IdP login seal failed provider=%s account_id=%d",
                 LOG_LEVEL_ALERT, 2, name, account_id);
        return;
    }
    if (!oidc_rp_idp_upsert(jwt_hash, account_id, name, held->sub, held->sid,
                            payload, access_exp, refresh_exp)) {
        log_this(SR_AUTH, "OIDC IdP login upsert failed provider=%s account_id=%d",
                 LOG_LEVEL_ALERT, 2, name, account_id);
    }
    free(payload);
}

void oidc_rp_idp_save_sid_only(const OIDCRPProviderConfig *provider, const char *jwt_hash,
                               int account_id, const OidcRpIdpHeld *held) {
    const char *database;
    const char *name;
    time_t now;
    long access_exp;

    if (!provider || !provider->backchannel_logout_enabled || !app_config) return;
    database = app_config->oidc_rp.database;
    if (!database || database[0] == '\0') return;
    name = provider->name ? provider->name : "";
    if (!jwt_hash || !jwt_hash[0] || !held || !held->sub || !held->sub[0]) return;
    oidc_rp_idp_sweep();
    now = oidc_rp_idp_now();
    access_exp = held->expires_in > 0 ? (long)now + held->expires_in
                                      : (long)now + OIDC_RP_IDP_ACCESS_FALLBACK;
    if (!oidc_rp_idp_upsert(jwt_hash, account_id, name, held->sub, held->sid,
                            "", access_exp, 0)) {
        log_this(SR_AUTH, "OIDC logout sid upsert failed provider=%s account_id=%d",
                 LOG_LEVEL_ALERT, 2, name, account_id);
    }
}

OidcRpIdpAccessStatus oidc_rp_idp_copy_access(const OIDCRPProviderConfig *provider,
                                             const char *jwt_hash,
                                             const char *payload_enc,
                                             char **access_out) {
    char *plain;
    json_t *root;
    json_t *access;
    const char *text;

    if (access_out) *access_out = NULL;
    if (!provider || !provider->idp_tokens_key_set || !jwt_hash || !payload_enc) {
        return OIDC_RP_IDP_ACCESS_EXPIRED;
    }
    plain = oidc_rp_idp_open_b64(provider, jwt_hash, payload_enc);
    if (!plain) return OIDC_RP_IDP_ACCESS_EXPIRED;
    root = json_loads(plain, 0, NULL);
    explicit_bzero(plain, strlen(plain));
    free(plain);
    if (!root || !json_is_object(root)) {
        json_decref(root);
        return OIDC_RP_IDP_ACCESS_EXPIRED;
    }
    access = json_object_get(root, "access_token");
    text = json_is_string(access) ? json_string_value(access) : NULL;
    if (!text || !text[0]) {
        json_decref(root);
        return OIDC_RP_IDP_ACCESS_EXPIRED;
    }
    if (access_out) *access_out = strdup(text);
    json_decref(root);
    if (access_out && !*access_out) return OIDC_RP_IDP_ACCESS_UPSTREAM;
    return OIDC_RP_IDP_ACCESS_OK;
}

OidcRpIdpAccessStatus oidc_rp_idp_refresh_won(const OIDCRPProviderConfig *provider,
                                             const char *jwt_hash,
                                             const OidcRpIdpRow *row,
                                             const char *owner,
                                             char **access_out) {
    char *plain;
    json_t *root;
    json_t *refresh;
    char *old_refresh = NULL;
    const OidcRpDiscoveryDoc *doc;
    OidcRpRefreshResult result;
    OidcRpTokenError err;
    const char *new_refresh;
    long new_refresh_exp;
    long new_access_exp;
    time_t now;
    char *sealed;
    int committed;
    const char *name;

    if (access_out) *access_out = NULL;
    if (!provider || !row || !jwt_hash || !owner) return OIDC_RP_IDP_ACCESS_UPSTREAM;
    name = provider->name ? provider->name : "";
    plain = oidc_rp_idp_open_b64(provider, jwt_hash, row->payload_enc);
    if (!plain) {
        oidc_rp_idp_delete_jwt(jwt_hash);
        return OIDC_RP_IDP_ACCESS_EXPIRED;
    }
    root = json_loads(plain, 0, NULL);
    explicit_bzero(plain, strlen(plain));
    free(plain);
    refresh = (root && json_is_object(root)) ? json_object_get(root, "refresh_token") : NULL;
    if (!json_is_string(refresh) || !json_string_value(refresh) ||
        !json_string_value(refresh)[0]) {
        json_decref(root);
        oidc_rp_idp_delete_jwt(jwt_hash);
        return OIDC_RP_IDP_ACCESS_EXPIRED;
    }
    old_refresh = strdup(json_string_value(refresh));
    json_decref(root);
    if (!old_refresh) return OIDC_RP_IDP_ACCESS_UPSTREAM;

    doc = oidc_rp_discovery_get(provider->name, provider->issuer, provider->verify_ssl,
                                provider->discovery_cache_seconds);
    if (!doc || !doc->token_endpoint || !doc->token_endpoint[0]) {
        token_scrub_free(&old_refresh);
        return OIDC_RP_IDP_ACCESS_UPSTREAM;
    }

    memset(&result, 0, sizeof(result));
    if (oidc_rp_idp_refresh_hook) {
        err = (OidcRpTokenError)oidc_rp_idp_refresh_hook(provider, old_refresh, &result);
    } else {
        err = oidc_rp_refresh_tokens(provider, doc->token_endpoint, old_refresh, &result);
    }
    log_this(SR_AUTH,
             "OIDC IdP refresh provider=%s account_id=%d version=%ld status=%d",
             LOG_LEVEL_DEBUG, 4, name, row->account_id, row->token_version, (int)err);
    if (err == OIDC_RP_TOKEN_ERR_INVALID_GRANT) {
        oidc_rp_refresh_result_clear(&result);
        token_scrub_free(&old_refresh);
        oidc_rp_idp_delete_jwt(jwt_hash);
        return OIDC_RP_IDP_ACCESS_EXPIRED;
    }
    if (err == OIDC_RP_TOKEN_ERR_OTHER) {
        oidc_rp_refresh_result_clear(&result);
        token_scrub_free(&old_refresh);
        return OIDC_RP_IDP_ACCESS_TIMEOUT;
    }
    if (err != OIDC_RP_TOKEN_OK || !result.access_token) {
        oidc_rp_refresh_result_clear(&result);
        token_scrub_free(&old_refresh);
        return OIDC_RP_IDP_ACCESS_UPSTREAM;
    }

    now = oidc_rp_idp_now();
    new_refresh = (result.refresh_token && result.refresh_token[0])
                      ? result.refresh_token : old_refresh;
    /* Omitted refresh_expires_in keeps the previous expiry. */
    new_refresh_exp = result.refresh_expires_in > 0
                          ? (long)now + result.refresh_expires_in
                          : row->refresh_exp;
    new_access_exp = result.expires_in > 0 ? (long)now + result.expires_in
                                           : (long)now + OIDC_RP_IDP_ACCESS_FALLBACK;
    sealed = oidc_rp_idp_seal_b64(provider, jwt_hash, result.access_token, new_refresh);
    if (!sealed) {
        oidc_rp_refresh_result_clear(&result);
        token_scrub_free(&old_refresh);
        return OIDC_RP_IDP_ACCESS_UPSTREAM;
    }
    committed = oidc_rp_idp_commit(jwt_hash, owner, row->token_version, sealed,
                                   new_access_exp, new_refresh_exp);
    free(sealed);
    if (committed > 0) {
        if (access_out) *access_out = strdup(result.access_token);
        oidc_rp_refresh_result_clear(&result);
        token_scrub_free(&old_refresh);
        if (access_out && !*access_out) return OIDC_RP_IDP_ACCESS_UPSTREAM;
        return OIDC_RP_IDP_ACCESS_OK;
    }
    oidc_rp_refresh_result_clear(&result);
    token_scrub_free(&old_refresh);
    if (committed == 0) {
        OidcRpIdpRow again;
        int rd;
        memset(&again, 0, sizeof(again));
        rd = oidc_rp_idp_read(jwt_hash, &again);
        if (rd == 1 && again.token_version > row->token_version &&
            again.access_exp > again.now_unix + provider->idp_refresh_skew_seconds) {
            OidcRpIdpAccessStatus st =
                oidc_rp_idp_copy_access(provider, jwt_hash, again.payload_enc, access_out);
            oidc_rp_idp_row_free(&again);
            return st;
        }
        oidc_rp_idp_row_free(&again);
        return OIDC_RP_IDP_ACCESS_EXPIRED;
    }
    return OIDC_RP_IDP_ACCESS_UPSTREAM;
}

OidcRpIdpAccessStatus oidc_rp_idp_ensure_access(const char *jwt_hash, char **access_out,
                                               const OIDCRPProviderConfig **provider_out) {
    int attempt;
    int spins = 0;
    time_t started;

    if (access_out) *access_out = NULL;
    if (provider_out) *provider_out = NULL;
    if (!jwt_hash || !jwt_hash[0] || !oidc_rp_idp_any_store() || !oidc_rp_idp_db_ready()) {
        return OIDC_RP_IDP_ACCESS_NONE;
    }
    oidc_rp_idp_sweep();
    started = oidc_rp_idp_now();

    for (attempt = 0; attempt < 2; attempt++) {
        OidcRpIdpRow row;
        int rd;
        const OIDCRPProviderConfig *provider;
        int budget;
        char owner[80];
        int claim;
        long seen;
        OidcRpIdpAccessStatus st;

        memset(&row, 0, sizeof(row));
        rd = oidc_rp_idp_read(jwt_hash, &row);
        if (rd < 0) return OIDC_RP_IDP_ACCESS_UPSTREAM;
        if (rd == 0) {
            return (attempt == 0 && spins == 0) ? OIDC_RP_IDP_ACCESS_NONE
                                                : OIDC_RP_IDP_ACCESS_EXPIRED;
        }
        provider = oidc_rp_idp_provider(row.provider);
        if (!provider || !provider->idp_tokens_store) {
            oidc_rp_idp_row_free(&row);
            return OIDC_RP_IDP_ACCESS_NONE;
        }
        if (provider_out) *provider_out = provider;
        budget = provider->account_proxy_timeout_seconds;
        if (budget <= 0 || budget > 3) budget = 3;
        if (row.access_exp > row.now_unix + provider->idp_refresh_skew_seconds) {
            st = oidc_rp_idp_copy_access(provider, jwt_hash, row.payload_enc, access_out);
            oidc_rp_idp_row_free(&row);
            return st;
        }
        if (row.refresh_exp == 0) {
            oidc_rp_idp_delete_jwt(jwt_hash);
            oidc_rp_idp_row_free(&row);
            return OIDC_RP_IDP_ACCESS_EXPIRED;
        }
        if (!oidc_rp_idp_make_owner(owner, sizeof(owner))) {
            oidc_rp_idp_row_free(&row);
            return OIDC_RP_IDP_ACCESS_UPSTREAM;
        }
        seen = row.token_version;
        claim = oidc_rp_idp_claim(jwt_hash, seen, owner, provider->idp_refresh_lock_seconds);
        log_this(SR_AUTH, "OIDC IdP claim %s provider=%s account_id=%d version=%ld",
                 LOG_LEVEL_DEBUG, 4, claim == 1 ? "won" : "lost",
                 provider->name ? provider->name : "", row.account_id, seen);
        if (claim < 0) {
            oidc_rp_idp_row_free(&row);
            return OIDC_RP_IDP_ACCESS_UPSTREAM;
        }
        if (claim == 1) {
            st = oidc_rp_idp_refresh_won(provider, jwt_hash, &row, owner, access_out);
            oidc_rp_idp_row_free(&row);
            return st;
        }
        oidc_rp_idp_row_free(&row);

        for (;;) {
            OidcRpIdpRow again;
            int delay;
            int again_rd;
            if (spins >= 8 || (oidc_rp_idp_now() - started) >= budget) {
                return OIDC_RP_IDP_ACCESS_TIMEOUT;
            }
            delay = spins < 4 ? (50 << spins) : 400;
            spins++;
            oidc_rp_idp_sleep_ms(delay);
            memset(&again, 0, sizeof(again));
            again_rd = oidc_rp_idp_read(jwt_hash, &again);
            if (again_rd < 0) return OIDC_RP_IDP_ACCESS_UPSTREAM;
            if (again_rd == 0) return OIDC_RP_IDP_ACCESS_EXPIRED;
            if (again.token_version > seen &&
                again.access_exp > again.now_unix + provider->idp_refresh_skew_seconds) {
                st = oidc_rp_idp_copy_access(provider, jwt_hash, again.payload_enc, access_out);
                oidc_rp_idp_row_free(&again);
                return st;
            }
            if (!again.refresh_owner || !again.refresh_owner[0] ||
                again.refresh_until <= again.now_unix) {
                oidc_rp_idp_row_free(&again);
                break;
            }
            oidc_rp_idp_row_free(&again);
        }
    }
    return OIDC_RP_IDP_ACCESS_TIMEOUT;
}

void oidc_rp_idp_revoke_row(const OidcRpIdpRow *row, const char *jwt_hash) {
    const OIDCRPProviderConfig *provider;
    char *plain;
    json_t *root;
    json_t *refresh;
    char *refresh_token = NULL;
    const OidcRpDiscoveryDoc *doc;
    char *body = NULL;
    size_t len = 0;
    size_t cap = 0;
    char *auth_header = NULL;

    if (!row || !row->payload_enc || !jwt_hash) return;
    provider = oidc_rp_idp_provider(row->provider);
    if (!provider || !provider->idp_tokens_key_set) return;
    plain = oidc_rp_idp_open_b64(provider, jwt_hash, row->payload_enc);
    if (!plain) return;
    root = json_loads(plain, 0, NULL);
    explicit_bzero(plain, strlen(plain));
    free(plain);
    refresh = (root && json_is_object(root)) ? json_object_get(root, "refresh_token") : NULL;
    if (json_is_string(refresh) && json_string_value(refresh) && json_string_value(refresh)[0]) {
        refresh_token = strdup(json_string_value(refresh));
    }
    json_decref(root);
    if (!refresh_token) return;

    doc = oidc_rp_discovery_get(provider->name, provider->issuer, provider->verify_ssl,
                                provider->discovery_cache_seconds);
    if (!doc || !doc->revocation_endpoint || !doc->revocation_endpoint[0]) {
        token_scrub_free(&refresh_token);
        return;
    }
    body = append_form_param(body, &len, &cap, "token", refresh_token);
    if (body) body = append_form_param(body, &len, &cap, "token_type_hint", "refresh_token");
    if (body && provider->auth_method == OIDC_RP_AUTH_METHOD_CLIENT_SECRET_POST) {
        body = append_form_param(body, &len, &cap, "client_id",
                                provider->client_id ? provider->client_id : "");
        if (body) {
            body = append_form_param(body, &len, &cap, "client_secret",
                                    provider->client_secret ? provider->client_secret : "");
        }
    } else if (body && provider->client_id && provider->client_secret) {
        auth_header = build_basic_auth_header(provider->client_id, provider->client_secret);
    }
    if (body) {
        OidcRpHttpResponse *http = oidc_rp_http_post_with_cap_and_timeout(
            doc->revocation_endpoint, provider->verify_ssl, body,
            "application/x-www-form-urlencoded", "application/json",
            auth_header, 65536, 3);
        oidc_rp_http_response_free(http);
    }
    token_scrub_free(&body);
    if (auth_header) token_scrub_free(&auth_header);
    token_scrub_free(&refresh_token);
}

void oidc_rp_idp_forget_jwt(const char *jwt_hash) {
    OidcRpIdpRow row;
    int rd;

    if (!jwt_hash || !jwt_hash[0] || !oidc_rp_idp_db_ready()) return;
    memset(&row, 0, sizeof(row));
    rd = oidc_rp_idp_read(jwt_hash, &row);
    if (rd == 1) {
        oidc_rp_idp_revoke_row(&row, jwt_hash);
        if (oidc_rp_idp_test_account_purge > 0) {
            (void)oidc_rp_idp_purge_account(row.account_id);
        }
    }
    (void)oidc_rp_idp_delete_jwt(jwt_hash);
    oidc_rp_idp_row_free(&row);
}
