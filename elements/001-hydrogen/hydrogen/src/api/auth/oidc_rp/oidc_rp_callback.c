/*
 * OIDC RP /callback endpoint — Phase 22 update
 *
 * Composes Phases 7, 9, 10, 11, 12, 13 into the working chain that
 * turns an IdP authorization code into a Hydrogen JWT and a one-time
 * handoff record. See oidc_rp_callback.h for the step-by-step flow
 * and the typed-error vocabulary.
 *
 * Account linking (Phase 21): all four strategies are handled by
 * `oidc_rp_link_resolve` (the real linker). The Phase 14 stub linker
 * (`oidc_rp_link_stub`) has been deleted in Phase 21.
 *
 * Role mapping (Phase 22): after account resolution and before
 * `generate_jwt`, `oidc_rp_roles_apply` populates `account->roles`
 * according to `RoleMapping.Source` (database, idp_realm_roles,
 * idp_client_roles, or merge).
 *
 * Logging policy: NEVER logs `code`, `state`, `nonce`, `id_token`,
 * `access_token`, the minted Hydrogen JWT, or the handoff code.
 * Logs typed error names, truncated state prefixes, account_id,
 * and client_ip. This matches the discipline established in
 * oidc_rp_start.c (Phase 10 lesson #10) and the security plan
 * deny-list (`docs/H/plans/OIDC-PLAN.md` line 765).
 */

// Project includes
#include <src/hydrogen.h>
#include <src/api/api_utils.h>
#include <src/api/auth/auth_service.h>
#include <src/api/auth/auth_service_jwt.h>

// Local includes
#include "oidc_rp_callback.h"
#include "oidc_rp_service.h"
#include "oidc_rp_state.h"
#include "oidc_rp_store_db.h"
#include "oidc_rp_discovery.h"
#include "oidc_rp_token.h"
#include "oidc_rp_idtoken.h"
#include "oidc_rp_idp.h"
#include "oidc_rp_handoff_store.h"
#include "oidc_rp_pkce.h"
#include "oidc_rp_link.h"
#include "oidc_rp_roles.h"

#include <src/api/auth/auth_service_database.h>
#include <src/scripting/scripting_invoke.h>

#include <stdlib.h>
#include <string.h>
#include <time.h>

// Hydrogen JWT lifetime — matches login.c:356 and renew.c:19. A future
// local JWT claim helper (could share with auth_service_jwt.h)
// the existing constant verbatim so the contract is identical to
// password login.
#define OIDC_RP_CALLBACK_JWT_LIFETIME 3600

// Truncated state for logging — first 8 chars only. Same shape as the
// helper in oidc_rp_start.c.
void callback_truncated_state(const char *state, char out[16]) {
    if (!state) {
        snprintf(out, 16, "(null)");
        return;
    }
    size_t n = strlen(state);
    if (n > 8) {
        n = 8;
    }
    memcpy(out, state, n);
    out[n] = '\0';
}

// Build the SPA error redirect URL: <return_origin>/login?oidc_error=<code>
// (plus &return_to=<sanitized> when supplied). The return-origin is taken
// from the provider's redirect_uri minus the path, so the SPA's origin is
// reachable without additional config. NULL inputs degrade to a minimal URL.
char *build_spa_error_url(const char *redirect_uri,
                                 const char *error_code,
                                 const char *return_to) {
    if (!error_code) {
        error_code = "server_error";
    }

    // Derive the SPA origin from the redirect_uri scheme://authority.
    // E.g. "http://localhost:5243/api/auth/oidc/callback" → "http://localhost:5243".
    char origin[512];
    origin[0] = '\0';
    if (redirect_uri && *redirect_uri) {
        const char *scheme_end = strstr(redirect_uri, "://");
        if (scheme_end) {
            const char *path_start = strchr(scheme_end + 3, '/');
            size_t origin_len = path_start
                ? (size_t)(path_start - redirect_uri)
                : strlen(redirect_uri);
            if (origin_len < sizeof(origin)) {
                memcpy(origin, redirect_uri, origin_len);
                origin[origin_len] = '\0';
            }
        }
    }

    char *encoded_err = api_url_encode(error_code);
    if (!encoded_err) {
        return NULL;
    }

    char *encoded_return = NULL;
    if (return_to && *return_to) {
        encoded_return = api_url_encode(return_to);
        if (!encoded_return) {
            free(encoded_err);
            return NULL;
        }
    }

    size_t cap = 1024;
    char *url = malloc(cap);
    if (!url) {
        free(encoded_err);
        free(encoded_return);
        return NULL;
    }

    int n;
    if (encoded_return) {
        n = snprintf(url, cap, "%s/login?oidc=1&oidc_error=%s&return_to=%s",
                     origin, encoded_err, encoded_return);
    } else {
        n = snprintf(url, cap, "%s/login?oidc=1&oidc_error=%s",
                     origin, encoded_err);
    }
    free(encoded_err);
    free(encoded_return);

    if (n < 0 || (size_t)n >= cap) {
        free(url);
        return NULL;
    }
    return url;
}

// Build the SPA success redirect URL with the one-time handoff code:
// <origin>/login?oidc=1&handoff=<code>[&return_to=<sanitized>]
char *build_spa_success_url(const char *redirect_uri,
                                   const char *handoff_code,
                                   const char *return_to) {
    if (!handoff_code || !*handoff_code) {
        return NULL;
    }

    char origin[512];
    origin[0] = '\0';
    if (redirect_uri && *redirect_uri) {
        const char *scheme_end = strstr(redirect_uri, "://");
        if (scheme_end) {
            const char *path_start = strchr(scheme_end + 3, '/');
            size_t origin_len = path_start
                ? (size_t)(path_start - redirect_uri)
                : strlen(redirect_uri);
            if (origin_len < sizeof(origin)) {
                memcpy(origin, redirect_uri, origin_len);
                origin[origin_len] = '\0';
            }
        }
    }

    char *encoded_handoff = api_url_encode(handoff_code);
    if (!encoded_handoff) {
        return NULL;
    }

    char *encoded_return = NULL;
    if (return_to && *return_to) {
        encoded_return = api_url_encode(return_to);
        if (!encoded_return) {
            free(encoded_handoff);
            return NULL;
        }
    }

    size_t cap = 1024;
    char *url = malloc(cap);
    if (!url) {
        free(encoded_handoff);
        free(encoded_return);
        return NULL;
    }

    int n;
    if (encoded_return) {
        n = snprintf(url, cap, "%s/login?oidc=1&handoff=%s&return_to=%s",
                     origin, encoded_handoff, encoded_return);
    } else {
        n = snprintf(url, cap, "%s/login?oidc=1&handoff=%s",
                     origin, encoded_handoff);
    }
    free(encoded_handoff);
    free(encoded_return);

    if (n < 0 || (size_t)n >= cap) {
        free(url);
        return NULL;
    }
    return url;
}

bool oidc_rp_is_silent_idp_error(const char *error_code) {
    if (!error_code || !*error_code) {
        return false;
    }
    return strcmp(error_code, "login_required") == 0
        || strcmp(error_code, "interaction_required") == 0
        || strcmp(error_code, "consent_required") == 0;
}

// Silent SSO miss: bounce to the SPA origin (plus safe return_to) with no
// oidc= / oidc_error= so the brochure site stays anonymous.
char *build_spa_cancel_url(const char *redirect_uri, const char *return_to) {
    char origin[512];
    origin[0] = '\0';
    if (redirect_uri && *redirect_uri) {
        const char *scheme_end = strstr(redirect_uri, "://");
        if (scheme_end) {
            const char *path_start = strchr(scheme_end + 3, '/');
            size_t origin_len = path_start
                ? (size_t)(path_start - redirect_uri)
                : strlen(redirect_uri);
            if (origin_len < sizeof(origin)) {
                memcpy(origin, redirect_uri, origin_len);
                origin[origin_len] = '\0';
            }
        }
    }

    const char *path = "/";
    if (return_to && return_to[0] == '/' && return_to[1] != '/' && return_to[1] != '\\') {
        path = return_to;
    }

    char *url = NULL;
    if (asprintf(&url, "%s%s", origin, path) == -1) {
        return NULL;
    }
    return url;
}

// Redirect to the SPA's login page with `?oidc_error=<code>`. Used by
// every failure branch below. Returns MHD_NO on allocation failure
// (the connection is then closed by MHD).
enum MHD_Result redirect_with_error(struct MHD_Connection *connection,
                                           const OIDCRPProviderConfig *provider,
                                           const char *error_code,
                                           const char *return_to) {
    const char *redirect_uri = provider ? provider->redirect_uri : NULL;
    char *url = build_spa_error_url(redirect_uri, error_code, return_to);
    if (!url) {
        log_this(SR_AUTH,
                 "OIDC RP /callback: failed to build SPA error URL (%s)",
                 LOG_LEVEL_ERROR, 1,
                 error_code ? error_code : "(unknown)");
        return MHD_NO;
    }
    enum MHD_Result ret = oidc_rp_send_redirect(connection, url);
    free(url);
    return ret;
}

// Scrub a sensitive heap string (volatile-ptr walk to defeat -O2
// dead-store elimination) and free it. Mirrors the discipline used
// in oidc_rp_state.c, oidc_rp_start.c, and oidc_rp_token.c.
void callback_scrub_free(char *s) {
    if (!s) {
        return;
    }
    volatile char *p = s;
    while (*p) {
        *p++ = 0;
    }
    free(s);
}

enum MHD_Result handle_get_auth_oidc_callback(
    struct MHD_Connection *connection,
    const char *url,
    const char *method,
    const char *version,
    const char *upload_data,
    size_t *upload_data_size,
    void **con_cls
) {
    (void)url;              // Unused parameter
    (void)version;          // Unused parameter
    (void)upload_data;      // Unused parameter
    (void)upload_data_size; // Unused parameter
    (void)con_cls;          // Unused parameter

    // ---- Method discrimination — /callback is GET-only ----
    if (!method || strcmp(method, "GET") != 0) {
        return oidc_rp_send_method_not_allowed(connection, method,
                                               "callback", "GET");
    }

    // ---- Feature gate — disabled is the production default ----
    if (!oidc_rp_is_enabled()) {
        return oidc_rp_send_disabled_response(connection, method, "callback");
    }

    // Default provider used only for error redirects before state is
    // taken (IdP error / missing params). After state take, the provider
    // comes from the state record so multi-provider flows stay consistent.
    const OIDCRPProviderConfig *default_provider = oidc_rp_get_active_provider();
    if (!default_provider) {
        log_this(SR_AUTH,
                 "OIDC RP /callback: enabled but no providers configured",
                 LOG_LEVEL_ERROR, 0);
        json_t *response = json_object();
        if (!response) {
            return MHD_NO;
        }
        json_object_set_new(response, "error",
                            json_string("oidc_no_provider"));
        return api_send_json_response(connection, response,
                                      MHD_HTTP_SERVICE_UNAVAILABLE);
    }

    // ---- Lazy runtime init (state + handoff + discovery) ----
    if (!oidc_rp_runtime_lazy_init()) {
        return redirect_with_error(connection, default_provider, "server_error", NULL);
    }

    // ---- Pull the IdP-supplied query parameters ----
    const char *idp_error = MHD_lookup_connection_value(
        connection, MHD_GET_ARGUMENT_KIND, "error");
    const char *idp_error_desc = MHD_lookup_connection_value(
        connection, MHD_GET_ARGUMENT_KIND, "error_description");
    const char *code = MHD_lookup_connection_value(
        connection, MHD_GET_ARGUMENT_KIND, "code");
    const char *state = MHD_lookup_connection_value(
        connection, MHD_GET_ARGUMENT_KIND, "state");

    // The IdP can short-circuit the flow with ?error=...; respect it
    // as a pass-through to the SPA. We never echo the IdP's
    // error_description into the URL — that would be an injection
    // surface — but we DO log it for operator diagnostics.
    if (idp_error && *idp_error) {
        log_this(SR_AUTH,
                 "OIDC RP /callback: IdP returned error=%s desc=%s",
                 LOG_LEVEL_ALERT, 2,
                 idp_error,
                 idp_error_desc ? idp_error_desc : "(none)");
        OidcRpStateRecord *rec = (state && *state) ? oidc_rp_state_take(state) : NULL;
        const char *return_to = rec ? rec->return_to : NULL;
        const OIDCRPProviderConfig *err_provider = default_provider;
        if (rec && rec->provider_name) {
            const OIDCRPProviderConfig *named =
                oidc_rp_find_provider(rec->provider_name);
            if (named) {
                err_provider = named;
            }
        }
        enum MHD_Result err_ret;
        if (oidc_rp_is_silent_idp_error(idp_error)) {
            char *cancel = build_spa_cancel_url(
                err_provider ? err_provider->redirect_uri : NULL, return_to);
            err_ret = cancel ? oidc_rp_send_redirect(connection, cancel) : MHD_NO;
            free(cancel);
        } else {
            err_ret = redirect_with_error(connection, err_provider,
                                          "idp_error", return_to);
        }
        if (rec) {
            oidc_rp_state_record_free(rec);
        }
        return err_ret;
    }

    if (!code || !*code || !state || !*state) {
        log_this(SR_AUTH,
                 "OIDC RP /callback: missing required code/state",
                 LOG_LEVEL_ALERT, 0);
        return redirect_with_error(connection, default_provider,
                                   "state_invalid", NULL);
    }

    // ---- Atomic state take ----
    OidcRpStateRecord *state_record = oidc_rp_state_take(state);
    if (!state_record) {
        if (oidc_rp_store_status(OIDC_RP_STORE_KIND_STATE) == OIDC_RP_STORE_UNAVAILABLE) {
            log_this(SR_AUTH,
                     "OIDC RP /callback: state store unavailable",
                     LOG_LEVEL_ERROR, 0);
            return redirect_with_error(connection, default_provider,
                                       "server_error", NULL);
        }
        // Unknown / expired / replay all collapse to one error so the
        // network-side observer cannot tell modes apart.
        char state_short[16];
        callback_truncated_state(state, state_short);
        log_this(SR_AUTH,
                 "OIDC RP /callback: state_invalid (state=%s...)",
                 LOG_LEVEL_ALERT, 1, state_short);
        return redirect_with_error(connection, default_provider,
                                   "state_invalid", NULL);
    }

    // Resolve the provider that started this flow (stored at /start).
    const OIDCRPProviderConfig *provider =
        oidc_rp_find_provider(state_record->provider_name);
    if (!provider) {
        log_this(SR_AUTH,
                 "OIDC RP /callback: state provider missing from config",
                 LOG_LEVEL_ERROR, 0);
        oidc_rp_state_record_free(state_record);
        return redirect_with_error(connection, default_provider,
                                   "server_error", NULL);
    }

    // Pull the return_to out of the state record now so we can use it
    // on every error path below. The state record owns the string;
    // we read it without dup'ing because we control its lifetime.
    const char *return_to = state_record->return_to;

    // ---- Resolve the discovery doc for the token endpoint ----
    const OidcRpDiscoveryDoc *doc = oidc_rp_discovery_get(
        provider->name,
        provider->issuer,
        provider->verify_ssl,
        provider->discovery_cache_seconds);
    if (!doc || !doc->token_endpoint || !doc->jwks_uri) {
        log_this(SR_AUTH,
                 "OIDC RP /callback: discovery resolution failed for provider %s",
                 LOG_LEVEL_ERROR, 1,
                 provider->name ? provider->name : "(unnamed)");
        enum MHD_Result ret = redirect_with_error(connection, provider,
                                                  "server_error", return_to);
        oidc_rp_state_record_free(state_record);
        return ret;
    }

    // Copy the URLs we need before any further mutating call on the
    // discovery cache (per discovery.h: const pointer valid only
    // until the next mutating call on this provider's slot).
    char *token_endpoint = strdup(doc->token_endpoint);
    char *jwks_uri       = strdup(doc->jwks_uri);
    if (!token_endpoint || !jwks_uri) {
        free(token_endpoint);
        free(jwks_uri);
        oidc_rp_state_record_free(state_record);
        return redirect_with_error(connection, provider, "server_error",
                                   return_to);
    }

    // ---- Token exchange (POST to IdP /token) ----
    OidcRpTokenResponse *token_response = NULL;
    OidcRpTokenError token_err = oidc_rp_exchange_code(
        provider,
        token_endpoint,
        code,
        provider->redirect_uri,
        state_record->code_verifier,
        &token_response);
    free(token_endpoint);

    if (token_err != OIDC_RP_TOKEN_OK || !token_response) {
        log_this(SR_AUTH,
                 "OIDC RP /callback: token exchange failed (%s)",
                 LOG_LEVEL_ALERT, 1,
                 oidc_rp_token_error_name(token_err));
        // Build a typed error string: token_<name> stays under the
        // length budget for typical error names (longest is
        // "invalid_grant" at 13).
        char err_code[48];
        snprintf(err_code, sizeof(err_code), "token_%s",
                 oidc_rp_token_error_name(token_err));
        enum MHD_Result ret = redirect_with_error(connection, provider,
                                                  err_code, return_to);
        free(jwks_uri);
        oidc_rp_state_record_free(state_record);
        oidc_rp_token_response_free(token_response);
        return ret;
    }

    // ---- ID token validation ----
    OidcRpIdTokenClaims *claims = NULL;
    OidcRpIdTokenError id_err = oidc_rp_validate_id_token(
        provider,
        jwks_uri,
        token_response->id_token,
        state_record->nonce,
        time(NULL),
        &claims);
    free(jwks_uri);

    if (id_err != OIDC_RP_IDTOKEN_OK || !claims) {
        log_this(SR_AUTH,
                 "OIDC RP /callback: id_token validation failed (%s)",
                 LOG_LEVEL_ALERT, 1,
                 oidc_rp_idtoken_error_name(id_err));
        char err_code[48];
        snprintf(err_code, sizeof(err_code), "id_token_%s",
                 oidc_rp_idtoken_error_name(id_err));
        enum MHD_Result ret = redirect_with_error(connection, provider,
                                                  err_code, return_to);
        oidc_rp_token_response_free(token_response);
        oidc_rp_state_record_free(state_record);
        oidc_rp_idtoken_claims_free(claims);
        return ret;
    }

    // Keep the validated id_token for the Hydrogen JWT so the client can
    // request RP-initiated logout later. Dup it now so we can free the
    // token response aggressively; the copy is freed after minting.
    char *id_token_copy = token_response->id_token ? strdup(token_response->id_token) : NULL;
    OidcRpIdpHeld held;
    memset(&held, 0, sizeof(held));
    oidc_rp_idp_capture(&held, provider, token_response, claims);

    // The token bundle is no longer needed once claims are extracted.
    // Free aggressively so the access/id token strings are scrubbed
    // from memory at the earliest opportunity.
    oidc_rp_token_response_free(token_response);
    token_response = NULL;

    if (!id_token_copy) {
        log_this(SR_AUTH,
                 "OIDC RP /callback: id_token missing from token response",
                 LOG_LEVEL_ERROR, 0);
        oidc_rp_idp_held_clear(&held);
        oidc_rp_state_record_free(state_record);
        oidc_rp_idtoken_claims_free(claims);
        return redirect_with_error(connection, provider, "server_error", return_to);
    }

    // ---- Resolve the OIDC identity to a Hydrogen account ----
    // Database resolution precedence: state record → top-level OIDC_RP.Database
    // → "Lithium" fallback. Matches the plan's contract for Phase 10/14.
    const char *database = state_record->database;
    if (!database || !*database) {
        database = (app_config && app_config->oidc_rp.database)
                       ? app_config->oidc_rp.database
                       : "Lithium";
    }

    account_info_t *account = NULL;
    OIDCRPLinkStrategy strategy = provider->account_linking.strategy;

    // Phase 21: all four strategies route through the real linker.
    OidcRpLinkResult link_result =
        oidc_rp_link_resolve(provider, claims, database, &account);
    if (link_result != OIDC_RP_LINK_OK || !account) {
        const char *err_code;
        switch (link_result) {
            case OIDC_RP_LINK_ACCOUNT_DISABLED:
                err_code = "account_disabled";
                break;
            case OIDC_RP_LINK_EMAIL_AMBIGUOUS:
                err_code = "email_ambiguous";
                break;
            case OIDC_RP_LINK_PROVISION_DISALLOWED_EMAIL:
                err_code = "provision_disallowed_email";
                break;
            case OIDC_RP_LINK_SIGNUP_PAUSED:
                err_code = "signup_paused";
                break;
            case OIDC_RP_LINK_LINK_FAILED:
                err_code = "link_failed";
                break;
            case OIDC_RP_LINK_OK:          /* should not reach here */
            case OIDC_RP_LINK_NO_ACCOUNT:
            case OIDC_RP_LINK_BAD_INPUT:
            case OIDC_RP_LINK_DB_ERROR:
            case OIDC_RP_LINK_DISABLED:
            default:
                err_code = "no_account";
                break;
        }
        log_this(SR_AUTH,
                 "OIDC RP /callback: linker returned %s (strategy=%s)",
                 LOG_LEVEL_ALERT, 2,
                 oidc_rp_link_result_name(link_result),
                 oidc_rp_link_strategy_name(strategy));
        enum MHD_Result ret =
            redirect_with_error(connection, provider, err_code, return_to);
        oidc_rp_idp_held_clear(&held);
        oidc_rp_idtoken_claims_free(claims);
        oidc_rp_state_record_free(state_record);
        return ret;
    }

    // ---- Role mapping (Phase 22) ----
    // Populate account->roles according to RoleMapping.Source before the JWT
    // is minted. Non-fatal: on DB error, account->roles stays as "" and the
    // user logs in with an empty roles list. The call site mirrors the
    // discipline from Phase 18 lesson #2 (QueryRef #084 touch is non-fatal).
    oidc_rp_roles_apply(provider, claims, database, account);

    /* Post-login hook runs before the JWT is minted so session claims
     * computed at mint time already see whatever the hook created.
     * Off unless this provider sets QueryRef or Script. */
    if (!oidc_rp_post_login_hook(provider, claims, account, database)) {
        log_this(SR_AUTH,
                 "OIDC RP /callback: post-login hook denied account_id=%d",
                 LOG_LEVEL_ALERT, 1, account->id);
        enum MHD_Result hook_ret =
            redirect_with_error(connection, provider, "post_login_failed",
                                return_to);
        oidc_rp_idp_held_clear(&held);
        free(id_token_copy);
        free_account_info(account);
        oidc_rp_idtoken_claims_free(claims);
        oidc_rp_state_record_free(state_record);
        return hook_ret;
    }

    // ---- API key + system info (server-side, never sent to browser) ----
    const char *system_api_key = provider->system_api_key;
    if (!system_api_key || !*system_api_key) {
        log_this(SR_AUTH,
                 "OIDC RP /callback: provider %s has no SystemApiKey configured",
                 LOG_LEVEL_ERROR, 1,
                 provider->name ? provider->name : "(unnamed)");
        oidc_rp_idp_held_clear(&held);
        free_account_info(account);
        oidc_rp_idtoken_claims_free(claims);
        oidc_rp_state_record_free(state_record);
        return redirect_with_error(connection, provider, "no_api_key",
                                   return_to);
    }

    system_info_t sys_info = {0};
    if (!verify_api_key(system_api_key, database, &sys_info)) {
        log_this(SR_AUTH,
                 "OIDC RP /callback: SystemApiKey rejected by verify_api_key",
                 LOG_LEVEL_ALERT, 0);
        oidc_rp_idp_held_clear(&held);
        free_account_info(account);
        oidc_rp_idtoken_claims_free(claims);
        oidc_rp_state_record_free(state_record);
        return redirect_with_error(connection, provider, "no_api_key",
                                   return_to);
    }

    // ---- Mint the Hydrogen JWT — same code path as password login ----
    // tz: Phase 14 doesn't surface a per-request timezone for OIDC
    // (the SPA's `/start` query param plumbing for tz is a future
    // refinement). Pass "UTC" so the JWT has a sane non-NULL tz claim.
    // Phase 26+ may extend `/start` to accept ?tz=... and propagate
    // it through the state record.
    const char *tz = "UTC";
    time_t issued_at = time(NULL);

    // Always resolve from this request so X-GeoIP2-* is captured for the
    // login/token audit (api_get_request_geo); prefer the state-record IP.
    char *callback_ip = api_get_client_ip(connection);
    char *client_ip = state_record->client_ip
        ? strdup(state_record->client_ip)
        : callback_ip;
    if (client_ip != callback_ip) free(callback_ip);

    char *jwt_token = generate_jwt_with_oidc(account, &sys_info, client_ip, tz,
                                             database, issued_at,
                                             id_token_copy, provider->name);
    if (!jwt_token) {
        log_this(SR_AUTH,
                 "OIDC RP /callback: generate_jwt failed for account_id=%d",
                 LOG_LEVEL_ERROR, 1, account->id);
        oidc_rp_idp_held_clear(&held);
        free(id_token_copy);
        free(client_ip);
        free_account_info(account);
        oidc_rp_idtoken_claims_free(claims);
        oidc_rp_state_record_free(state_record);
        return redirect_with_error(connection, provider, "server_error",
                                   return_to);
    }

    char *jwt_hash = compute_token_hash(jwt_token);
    if (!jwt_hash) {
        oidc_rp_idp_held_clear(&held);
        callback_scrub_free(jwt_token);
        free(id_token_copy);
        free(client_ip);
        free_account_info(account);
        oidc_rp_idtoken_claims_free(claims);
        oidc_rp_state_record_free(state_record);
        return redirect_with_error(connection, provider, "server_error",
                                   return_to);
    }

    time_t expires_at = issued_at + OIDC_RP_CALLBACK_JWT_LIFETIME;
    if (!store_jwt(account->id, jwt_hash, expires_at,
                   sys_info.system_id, sys_info.app_id, database, client_ip)) {
        oidc_rp_idp_held_clear(&held);
        free(jwt_hash);
        callback_scrub_free(jwt_token);
        free(id_token_copy);
        free(client_ip);
        free_account_info(account);
        oidc_rp_idtoken_claims_free(claims);
        oidc_rp_state_record_free(state_record);
        return redirect_with_error(connection, provider, "server_error",
                                   return_to);
    }
    oidc_rp_idp_save_login(provider, jwt_hash, account->id, &held);
    oidc_rp_idp_held_clear(&held);
    free(jwt_hash);

    // ---- Audit: record the login in actions (QueryRef 004), same as the
    // password path. Best-effort: never fails the callback. ----
    {
        const char *audit_login_id =
            (account->email && *account->email) ? account->email :
            (account->username && *account->username) ? account->username :
            NULL;
        if (audit_login_id) {
            const char *user_agent = MHD_lookup_connection_value(
                connection, MHD_HEADER_KIND, "User-Agent");
            log_login_attempt(audit_login_id, client_ip, user_agent,
                              time(NULL), database);
        }
    }

    // ---- Generate the handoff code and put the record ----
    char *handoff_code = oidc_rp_make_random_hex(32);
    if (!handoff_code) {
        callback_scrub_free(jwt_token);
        free(id_token_copy);
        free(client_ip);
        free_account_info(account);
        oidc_rp_idtoken_claims_free(claims);
        oidc_rp_state_record_free(state_record);
        return redirect_with_error(connection, provider, "server_error",
                                   return_to);
    }

    bool put_ok = oidc_rp_handoff_store_put(
        handoff_code,
        jwt_token,
        account->id,
        account->username,
        account->roles,
        client_ip,
        expires_at,
        provider->handoff_ttl_seconds);

    // The handoff store has copied everything it needs; we can free
    // our local references now. The JWT is scrubbed (sensitive); the
    // others are routine.
    callback_scrub_free(jwt_token);
    jwt_token = NULL;
    free(id_token_copy);
    id_token_copy = NULL;

    if (!put_ok) {
        log_this(SR_AUTH,
                 "OIDC RP /callback: handoff_store_put failed",
                 LOG_LEVEL_ERROR, 0);
        callback_scrub_free(handoff_code);
        free(client_ip);
        free_account_info(account);
        oidc_rp_idtoken_claims_free(claims);
        oidc_rp_state_record_free(state_record);
        return redirect_with_error(connection, provider, "server_error",
                                   return_to);
    }

    log_this(SR_AUTH,
             "OIDC RP /callback: success — account_id=%d, ip=%s -> 302 handoff",
             LOG_LEVEL_DEBUG, 2,
             account->id,
             client_ip ? client_ip : "(unknown)");

    // ---- Build the SPA success redirect URL and 302 ----
    char *spa_url = build_spa_success_url(provider->redirect_uri,
                                          handoff_code, return_to);
    // Scrub the local handoff-code string after building the URL
    // (the URL itself contains the encoded copy; that's fine — the
    // browser is the next hop and the handoff is single-use anyway).
    callback_scrub_free(handoff_code);
    free(client_ip);
    free_account_info(account);
    oidc_rp_idtoken_claims_free(claims);
    oidc_rp_state_record_free(state_record);

    if (!spa_url) {
        log_this(SR_AUTH,
                 "OIDC RP /callback: failed to build SPA success URL",
                 LOG_LEVEL_ERROR, 0);
        return MHD_NO;
    }

    enum MHD_Result ret = oidc_rp_send_redirect(connection, spa_url);
    free(spa_url);
    return ret;
}

OidcRpPostLoginScriptFn oidc_rp_post_login_script_hook = NULL;

const char *oidc_rp_post_login_nz(const char *value) {
    if (!value || value[0] == '\0') {
        return "";
    }
    return value;
}

bool oidc_rp_post_login_row_ok(const json_t *row) {
    const json_t *ok;

    if (!json_is_object(row)) {
        return true;
    }
    ok = json_object_get(row, "ok");
    if (!ok) {
        return true;
    }
    if (json_is_false(ok)) {
        return false;
    }
    if (json_is_integer(ok) && json_integer_value(ok) == 0) {
        return false;
    }
    return true;
}

bool oidc_rp_post_login_body_ok(const char *data_json) {
    json_t *root;

    if (!data_json || data_json[0] == '\0') {
        return true;
    }
    root = json_loads(data_json, 0, NULL);
    if (!root) {
        return false;
    }
    if (json_is_array(root)) {
        bool ok = true;
        size_t n = json_array_size(root);
        size_t i;

        for (i = 0; i < n; i++) {
            if (!oidc_rp_post_login_row_ok(json_array_get(root, i))) {
                ok = false;
                break;
            }
        }
        json_decref(root);
        return ok;
    }
    if (json_is_object(root)) {
        bool ok = oidc_rp_post_login_row_ok(root);
        json_decref(root);
        return ok;
    }
    json_decref(root);
    return true;
}

bool oidc_rp_post_login_run_query(const OIDCRPProviderConfig *provider,
                                  const OidcRpIdTokenClaims *claims,
                                  const account_info_t *account,
                                  const char *database) {
    json_t *params = json_object();
    json_t *ints = json_object();
    json_t *strs = json_object();
    QueryResult *result;
    bool ok;

    if (!params || !ints || !strs) {
        json_decref(params);
        json_decref(ints);
        json_decref(strs);
        return false;
    }
    json_object_set_new(ints, "ACCOUNTID", json_integer(account->id));
    json_object_set_new(ints, "EMAIL_VERIFIED",
                        json_integer(claims && claims->email_verified ? 1 : 0));
    json_object_set_new(ints, "LINKED_NOW",
                        json_integer(account->oidc_linked_now ? 1 : 0));
    json_object_set_new(ints, "PROVISIONED_NOW",
                        json_integer(account->oidc_provisioned_now ? 1 : 0));
    json_object_set_new(strs, "PROVIDER",
                        json_string(oidc_rp_post_login_nz(provider->name)));
    json_object_set_new(strs, "ISS",
                        json_string(claims ? oidc_rp_post_login_nz(claims->iss) : ""));
    json_object_set_new(strs, "SUB",
                        json_string(claims ? oidc_rp_post_login_nz(claims->sub) : ""));
    json_object_set_new(strs, "EMAIL",
                        json_string(claims ? oidc_rp_post_login_nz(claims->email) : ""));
    json_object_set_new(strs, "PREFERRED_USERNAME",
                        json_string(claims ? oidc_rp_post_login_nz(claims->preferred_username) : ""));
    json_object_set_new(strs, "NAME",
                        json_string(claims ? oidc_rp_post_login_nz(claims->name) : ""));
    json_object_set_new(strs, "GIVEN_NAME",
                        json_string(claims ? oidc_rp_post_login_nz(claims->given_name) : ""));
    json_object_set_new(strs, "FAMILY_NAME",
                        json_string(claims ? oidc_rp_post_login_nz(claims->family_name) : ""));
    json_object_set_new(params, "INTEGER", ints);
    json_object_set_new(params, "STRING", strs);

    result = execute_auth_query_timeout(provider->post_login_query_ref, database,
                                        params, provider->post_login_timeout_seconds);
    json_decref(params);
    if (!result || !result->success) {
        free_query_result(result);
        return false;
    }
    ok = oidc_rp_post_login_body_ok(result->data_json);
    free_query_result(result);
    return ok;
}

bool oidc_rp_post_login_run_script(const OIDCRPProviderConfig *provider,
                                   const OidcRpIdTokenClaims *claims,
                                   const account_info_t *account,
                                   const char *database) {
    json_t *root = json_object();
    json_t *hydrogen = json_object();
    char *params_json;
    bool ok;

    if (!root || !hydrogen) {
        json_decref(root);
        json_decref(hydrogen);
        return false;
    }
    json_object_set_new(hydrogen, "user_id", json_integer(account->id));
    json_object_set_new(hydrogen, "database", json_string(database));
    json_object_set_new(hydrogen, "hook", json_string("post_login"));
    json_object_set_new(root, "_hydrogen", hydrogen);
    json_object_set_new(root, "account_id", json_integer(account->id));
    json_object_set_new(root, "provider",
                        json_string(oidc_rp_post_login_nz(provider->name)));
    json_object_set_new(root, "iss",
                        json_string(claims ? oidc_rp_post_login_nz(claims->iss) : ""));
    json_object_set_new(root, "sub",
                        json_string(claims ? oidc_rp_post_login_nz(claims->sub) : ""));
    json_object_set_new(root, "email",
                        json_string(claims ? oidc_rp_post_login_nz(claims->email) : ""));
    json_object_set_new(root, "email_verified",
                        (claims && claims->email_verified) ? json_true() : json_false());
    json_object_set_new(root, "preferred_username",
                        json_string(claims ? oidc_rp_post_login_nz(claims->preferred_username) : ""));
    json_object_set_new(root, "name",
                        json_string(claims ? oidc_rp_post_login_nz(claims->name) : ""));
    json_object_set_new(root, "given_name",
                        json_string(claims ? oidc_rp_post_login_nz(claims->given_name) : ""));
    json_object_set_new(root, "family_name",
                        json_string(claims ? oidc_rp_post_login_nz(claims->family_name) : ""));
    json_object_set_new(root, "linked_now",
                        account->oidc_linked_now ? json_true() : json_false());
    json_object_set_new(root, "provisioned_now",
                        account->oidc_provisioned_now ? json_true() : json_false());
    params_json = json_dumps(root, JSON_COMPACT);
    json_decref(root);
    if (!params_json) {
        return false;
    }

    if (oidc_rp_post_login_script_hook) {
        ok = oidc_rp_post_login_script_hook(provider->post_login_script, params_json,
                                            provider->post_login_timeout_seconds,
                                            account->id, database);
        free(params_json);
        return ok;
    }

    {
        jwt_claims_t session;
        char sub_buf[32];
        char *job_id = NULL;
        ScriptingInvokeError inv;
        ScoreboardEntry *entry = NULL;
        ScriptingWaitResult wait;

        memset(&session, 0, sizeof(session));
        snprintf(sub_buf, sizeof(sub_buf), "%d", account->id);
        session.sub = sub_buf;
        session.user_id = account->id;
        session.database = (char *)database;
        inv = scripting_submit_session_job_from_db(provider->post_login_script,
                                                   params_json, NULL,
                                                   provider->post_login_timeout_seconds,
                                                   &session, &job_id, NULL);
        free(params_json);
        if (inv != SCRIPTING_INVOKE_OK || !job_id) {
            free(job_id);
            return false;
        }
        wait = scripting_wait_job(job_id, provider->post_login_timeout_seconds, &entry);
        free(job_id);
        ok = false;
        if (wait == SCRIPTING_WAIT_COMPLETED) {
            ok = oidc_rp_post_login_body_ok(entry ? entry->result_json : NULL);
        }
        if (entry) {
            scoreboard_entry_free(entry);
        }
        return ok;
    }
}

bool oidc_rp_post_login_hook(const OIDCRPProviderConfig *provider,
                             const OidcRpIdTokenClaims *claims,
                             const account_info_t *account,
                             const char *database) {
    bool script_set;
    bool ran_ok;
    bool allow_continue;

    if (!provider) {
        return true;
    }
    if (provider->post_login_query_ref < 0) {
        log_this(SR_AUTH, "OIDC RP post-login hook QueryRef is negative",
                 LOG_LEVEL_ALERT, 0);
        return false;
    }
    script_set = provider->post_login_script && provider->post_login_script[0] != '\0';
    if (provider->post_login_query_ref == 0 && !script_set) {
        return true;
    }
    if (provider->post_login_query_ref > 0 && script_set) {
        log_this(SR_AUTH, "OIDC RP post-login hook has both QueryRef and Script",
                 LOG_LEVEL_ALERT, 0);
        return false;
    }
    if (provider->post_login_timeout_seconds < 1 ||
        provider->post_login_timeout_seconds > 30) {
        log_this(SR_AUTH, "OIDC RP post-login hook timeout is outside 1..30",
                 LOG_LEVEL_ALERT, 0);
        return false;
    }
    if (provider->post_login_require_email_verified &&
        (!claims || !claims->email_verified)) {
        log_this(SR_AUTH, "OIDC RP post-login hook skipped: email not verified",
                 LOG_LEVEL_DEBUG, 0);
        return true;
    }
    if (!account || !database || database[0] == '\0') {
        log_this(SR_AUTH, "OIDC RP post-login hook missing account or database",
                 LOG_LEVEL_ALERT, 0);
        return false;
    }
    if (provider->post_login_query_ref > 0) {
        ran_ok = oidc_rp_post_login_run_query(provider, claims, account, database);
    } else {
        ran_ok = oidc_rp_post_login_run_script(provider, claims, account, database);
    }
    if (ran_ok) {
        return true;
    }
    allow_continue = provider->post_login_on_failure &&
        strcmp(provider->post_login_on_failure, "continue") == 0;
    if (allow_continue) {
        log_this(SR_AUTH,
                 "OIDC RP post-login hook failed for account_id=%d; continuing",
                 LOG_LEVEL_ERROR, 1, account->id);
        return true;
    }
    log_this(SR_AUTH,
             "OIDC RP post-login hook failed for account_id=%d; denying",
             LOG_LEVEL_ALERT, 1, account->id);
    return false;
}
