/*
 * MCP OAuth account binding, first-use provisioning, and connection policy.
 * Every step stays off unless MCP config asks for it.
 */

#include <src/hydrogen.h>

#include <src/mcp/mcp_bind.h>
#include <src/api/auth/auth_service_database.h>
#include <src/api/auth/auth_service_jwt.h>
#include <src/api/auth/oidc_rp/oidc_rp_callback.h>
#include <src/api/auth/oidc_rp/oidc_rp_link.h>
#include <src/config/config_databases.h>

#include <limits.h>
#include <string.h>

static const char *mcp_bind_reasons[] = {
    "account_not_found",
    "account_disabled",
    "email_unverified",
    "provisioning_failed",
    "session_claims_unavailable",
    "no_membership",
    "replace_required",
    "revoked",
    "policy_denied",
    NULL
};

bool mcp_bind_reason_ok(const char *reason) {
    int i;

    if (!reason || reason[0] == '\0') {
        return false;
    }
    for (i = 0; mcp_bind_reasons[i] != NULL; i++) {
        if (strcmp(reason, mcp_bind_reasons[i]) == 0) {
            return true;
        }
    }
    return false;
}

bool mcp_bind_deny(McpAuthResult *out, McpAuthRejectReason reason, const char *deny_reason) {
    if (out) {
        out->accepted = false;
        out->reject_reason = reason;
        free(out->deny_reason);
        out->deny_reason = NULL;
        if (deny_reason && deny_reason[0] != '\0') {
            out->deny_reason = strdup(deny_reason);
        }
    }
    mcp_stats_inc_auth_rejected(reason);
    return false;
}

const json_t *mcp_bind_field(const json_t *row, const char *lower, const char *upper) {
    const json_t *value;

    if (!json_is_object(row)) {
        return NULL;
    }
    value = json_object_get(row, lower);
    if (!value && upper) {
        value = json_object_get(row, upper);
    }
    return value;
}

bool mcp_bind_wanted(const MCPConfig *cfg, const AppConfig *app) {
    const DatabaseConnection *conn;

    if (!cfg || !cfg->Database || cfg->Database[0] == '\0') {
        return false;
    }
    if (cfg->OidcAccountQueryRef > 0 || cfg->OidcProvisionOnFirstUse ||
        cfg->ConnectionPolicyQueryRef > 0) {
        return true;
    }
    if (!app) {
        return false;
    }
    conn = find_database_connection(&app->databases, cfg->Database);
    return conn && conn->claim_param_count > 0;
}

char *mcp_bind_copy_field(const json_t *obj, const char *key) {
    const json_t *value = json_object_get(obj, key);
    const char *text;

    if (!json_is_string(value)) {
        return NULL;
    }
    text = json_string_value(value);
    if (!text || text[0] == '\0') {
        return NULL;
    }
    return strdup(text);
}

OidcRpIdTokenClaims *mcp_bind_profile(const OIDCTokenClaims *tok) {
    OidcRpIdTokenClaims *claims;
    json_t *root;
    const json_t *verified;

    if (!tok) {
        return NULL;
    }
    claims = calloc(1, sizeof(*claims));
    if (!claims) {
        return NULL;
    }
    if (tok->iss) {
        claims->iss = strdup(tok->iss);
    }
    if (tok->sub) {
        claims->sub = strdup(tok->sub);
    }
    if ((tok->iss && !claims->iss) || (tok->sub && !claims->sub)) {
        oidc_rp_idtoken_claims_free(claims);
        return NULL;
    }
    if (!tok->user_data || tok->user_data[0] == '\0') {
        return claims;
    }
    root = json_loads(tok->user_data, 0, NULL);
    if (!json_is_object(root)) {
        json_decref(root);
        return claims;
    }
    claims->email = mcp_bind_copy_field(root, "email");
    claims->preferred_username = mcp_bind_copy_field(root, "preferred_username");
    claims->name = mcp_bind_copy_field(root, "name");
    claims->given_name = mcp_bind_copy_field(root, "given_name");
    claims->family_name = mcp_bind_copy_field(root, "family_name");
    verified = json_object_get(root, "email_verified");
    if (json_is_true(verified) || (json_is_integer(verified) && json_integer_value(verified) == 1)) {
        claims->email_verified = true;
    }
    json_decref(root);
    return claims;
}

const OIDCRPProviderConfig *mcp_bind_provider(const AppConfig *app, const MCPConfig *cfg,
                                              const char *iss) {
    size_t i;

    if (!app || !cfg) {
        return NULL;
    }
    if (cfg->OidcProvider && cfg->OidcProvider[0] != '\0') {
        for (i = 0; i < app->oidc_rp.provider_count; i++) {
            const OIDCRPProviderConfig *provider = &app->oidc_rp.providers[i];

            if (provider->name && strcmp(provider->name, cfg->OidcProvider) == 0) {
                return provider;
            }
        }
        return NULL;
    }
    if (!iss || iss[0] == '\0') {
        return NULL;
    }
    for (i = 0; i < app->oidc_rp.provider_count; i++) {
        const OIDCRPProviderConfig *provider = &app->oidc_rp.providers[i];

        if (provider->issuer && strcmp(provider->issuer, iss) == 0) {
            return provider;
        }
    }
    return NULL;
}

json_t *mcp_bind_row(const char *data_json, bool *empty) {
    json_t *root;

    if (empty) {
        *empty = true;
    }
    if (!data_json || data_json[0] == '\0') {
        return NULL;
    }
    root = json_loads(data_json, 0, NULL);
    if (!root) {
        return NULL;
    }
    if (json_is_array(root)) {
        json_t *row;

        if (json_array_size(root) == 0) {
            json_decref(root);
            return NULL;
        }
        row = json_array_get(root, 0);
        if (!json_is_object(row)) {
            json_decref(root);
            return NULL;
        }
        row = json_deep_copy(row);
        json_decref(root);
        if (empty) {
            *empty = false;
        }
        return row;
    }
    if (!json_is_object(root)) {
        json_decref(root);
        return NULL;
    }
    if (empty) {
        *empty = false;
    }
    return root;
}

bool mcp_bind_account_query(const MCPConfig *cfg, const OidcRpIdTokenClaims *profile,
                            const char *provider_name, McpAuthResult *out) {
    json_t *params = json_object();
    json_t *ints = json_object();
    json_t *strs = json_object();
    QueryResult *result;
    json_t *row;
    const json_t *id_value;
    const json_t *authorized;
    json_int_t account_id;
    bool empty = true;
    bool disabled;

    if (!params || !ints || !strs || !cfg || !out) {
        json_decref(params);
        json_decref(ints);
        json_decref(strs);
        return mcp_bind_deny(out, MCP_AUTH_REJECT_UNAVAILABLE, NULL);
    }
    json_object_set_new(ints, "EMAIL_VERIFIED",
                        json_integer(profile && profile->email_verified ? 1 : 0));
    json_object_set_new(strs, "PROVIDER", json_string(provider_name ? provider_name : ""));
    json_object_set_new(strs, "ISS",
                        json_string(profile ? oidc_rp_post_login_nz(profile->iss) : ""));
    json_object_set_new(strs, "SUB",
                        json_string(profile ? oidc_rp_post_login_nz(profile->sub) : ""));
    json_object_set_new(strs, "EMAIL",
                        json_string(profile ? oidc_rp_post_login_nz(profile->email) : ""));
    json_object_set_new(params, "INTEGER", ints);
    json_object_set_new(params, "STRING", strs);
    result = execute_auth_query_timeout(cfg->OidcAccountQueryRef, cfg->Database, params,
                                        AUTH_QUERY_TIMEOUT_SOFT);
    json_decref(params);
    if (!result || !result->success) {
        free_query_result(result);
        return mcp_bind_deny(out, MCP_AUTH_REJECT_BACKEND, NULL);
    }
    row = mcp_bind_row(result->data_json, &empty);
    free_query_result(result);
    if (!row || empty) {
        json_decref(row);
        return mcp_bind_deny(out, MCP_AUTH_REJECT_DENIED, "account_not_found");
    }
    id_value = mcp_bind_field(row, "account_id", "ACCOUNT_ID");
    authorized = mcp_bind_field(row, "authorized", "AUTHORIZED");
    account_id = json_is_integer(id_value) ? json_integer_value(id_value) : 0;
    disabled = authorized && (json_is_false(authorized) ||
                              (json_is_integer(authorized) && json_integer_value(authorized) == 0));
    json_decref(row);
    if (account_id <= 0 || account_id > INT_MAX) {
        return mcp_bind_deny(out, MCP_AUTH_REJECT_DENIED, "account_not_found");
    }
    if (disabled) {
        return mcp_bind_deny(out, MCP_AUTH_REJECT_DENIED, "account_disabled");
    }
    out->user_id = (int)account_id;
    return true;
}

bool mcp_bind_link(const MCPConfig *cfg, const OIDCRPProviderConfig *provider,
                   const OidcRpIdTokenClaims *profile, McpAuthResult *out,
                   account_info_t **account_out) {
    OIDCRPProviderConfig view;
    OidcRpLinkResult linked;
    const char *why;

    if (account_out) {
        *account_out = NULL;
    }
    if (!cfg || !provider || !profile || !out) {
        return mcp_bind_deny(out, MCP_AUTH_REJECT_DENIED, "account_not_found");
    }
    view = *provider;
    view.account_linking.require_email_verified = cfg->OidcRequireEmailVerified;
    if (!cfg->OidcProvisionOnFirstUse) {
        if (view.account_linking.strategy == OIDC_RP_LINK_MATCH_EMAIL_THEN_PROVISION ||
            view.account_linking.strategy == OIDC_RP_LINK_MATCH_EMAIL_ONLY) {
            view.account_linking.strategy = OIDC_RP_LINK_MATCH_EMAIL_ONLY;
        } else {
            view.account_linking.strategy = OIDC_RP_LINK_MATCH_SUB_ONLY;
        }
    }
    linked = oidc_rp_link_resolve(&view, profile, cfg->Database, account_out);
    if (linked == OIDC_RP_LINK_OK && account_out && *account_out && (*account_out)->id > 0) {
        if (!(*account_out)->enabled) {
            free_account_info(*account_out);
            *account_out = NULL;
            return mcp_bind_deny(out, MCP_AUTH_REJECT_DENIED, "account_disabled");
        }
        out->user_id = (*account_out)->id;
        return true;
    }
    if (account_out && *account_out) {
        free_account_info(*account_out);
        *account_out = NULL;
    }
    if (linked == OIDC_RP_LINK_ACCOUNT_DISABLED) {
        return mcp_bind_deny(out, MCP_AUTH_REJECT_DENIED, "account_disabled");
    }
    if (linked == OIDC_RP_LINK_DB_ERROR) {
        return mcp_bind_deny(out, MCP_AUTH_REJECT_BACKEND, NULL);
    }
    if (linked == OIDC_RP_LINK_SIGNUP_PAUSED) {
        int retry = provider->provision_retry_after_seconds;

        if (retry < 1) {
            retry = 900;
        }
        out->signup_retry_after = retry;
        return mcp_bind_deny(out, MCP_AUTH_REJECT_BACKEND, "signup_paused");
    }
    if (linked == OIDC_RP_LINK_LINK_FAILED) {
        return mcp_bind_deny(out, MCP_AUTH_REJECT_BACKEND, NULL);
    }
    why = "account_not_found";
    if (cfg->OidcRequireEmailVerified &&
        view.account_linking.strategy != OIDC_RP_LINK_MATCH_SUB_ONLY &&
        !profile->email_verified) {
        why = "email_unverified";
    }
    return mcp_bind_deny(out, MCP_AUTH_REJECT_DENIED, why);
}

bool mcp_bind_session(const MCPConfig *cfg, const OIDCRPProviderConfig *provider,
                      const OidcRpIdTokenClaims *profile, const account_info_t *account,
                      McpAuthResult *out) {
    bool hook_ran = false;
    jwt_session_status_t status;
    json_t *session = NULL;
    const char *database;

    if (!cfg || !out || out->user_id <= 0) {
        return mcp_bind_deny(out, MCP_AUTH_REJECT_DENIED, "account_not_found");
    }
    database = out->database ? out->database : cfg->Database;
    if (cfg->OidcProvisionOnFirstUse && account && provider &&
        (account->oidc_linked_now || account->oidc_provisioned_now)) {
        if (!oidc_rp_post_login_hook(provider, profile, account, database)) {
            log_this(SR_MCP, "MCP OIDC post-login hook denied account_id=%d",
                     LOG_LEVEL_ALERT, 1, out->user_id);
            return mcp_bind_deny(out, MCP_AUTH_REJECT_DENIED, "provisioning_failed");
        }
        hook_ran = true;
    }
    status = jwt_session_load(out->user_id, database, &session);
    if (status == JWT_SESSION_FAILED) {
        json_decref(session);
        log_this(SR_MCP, "MCP OIDC refused: account_id=%d database=%s reason=session_claims_unavailable",
                 LOG_LEVEL_ALERT, 2, out->user_id, database ? database : "");
        return mcp_bind_deny(out, MCP_AUTH_REJECT_CLAIMS, "session_claims_unavailable");
    }
    if (status == JWT_SESSION_READY) {
        out->session = session;
        session = NULL;
    }
    json_decref(session);
    if (cfg->OidcProvisionOnFirstUse && account && provider && !hook_ran &&
        out->session && json_is_object(out->session) && json_object_size(out->session) == 0) {
        if (!oidc_rp_post_login_hook(provider, profile, account, database)) {
            log_this(SR_MCP, "MCP OIDC post-login hook denied account_id=%d",
                     LOG_LEVEL_ALERT, 1, out->user_id);
            return mcp_bind_deny(out, MCP_AUTH_REJECT_DENIED, "provisioning_failed");
        }
        json_decref(out->session);
        out->session = NULL;
        status = jwt_session_load(out->user_id, database, &session);
        if (status == JWT_SESSION_FAILED) {
            json_decref(session);
            return mcp_bind_deny(out, MCP_AUTH_REJECT_CLAIMS, "session_claims_unavailable");
        }
        if (status == JWT_SESSION_READY) {
            out->session = session;
        } else {
            json_decref(session);
        }
    }
    return true;
}

bool mcp_bind_take_client(McpAuthResult *out, const OIDCTokenClaims *tok) {
    const char *client_id = NULL;

    if (!out || out->client_id) {
        return true;
    }
    if (tok && tok->azp && tok->azp[0] != '\0') {
        client_id = tok->azp;
    } else if (tok && tok->client_id && tok->client_id[0] != '\0') {
        client_id = tok->client_id;
    }
    if (!client_id) {
        return true;
    }
    out->client_id = strdup(client_id);
    if (!out->client_id) {
        mcp_auth_fail(out, MCP_AUTH_REJECT_UNAVAILABLE);
        return false;
    }
    return true;
}

bool mcp_bind_oidc(const MCPConfig *cfg, const AppConfig *app, const OIDCTokenClaims *tok,
                   McpAuthResult *out) {
    OidcRpIdTokenClaims *profile;
    const OIDCRPProviderConfig *provider;
    account_info_t *account = NULL;
    const char *policy_kind;

    if (!cfg || !out || !out->accepted) {
        return true;
    }
    if (!mcp_bind_wanted(cfg, app)) {
        if ((cfg->OidcAccountQueryRef > 0 || cfg->OidcProvisionOnFirstUse ||
             cfg->ConnectionPolicyQueryRef > 0) &&
            (!cfg->Database || cfg->Database[0] == '\0')) {
            return mcp_bind_deny(out, MCP_AUTH_REJECT_BACKEND, NULL);
        }
        return true;
    }
    if (!out->database || out->database[0] == '\0') {
        free(out->database);
        out->database = strdup(cfg->Database);
        if (!out->database) {
            mcp_auth_fail(out, MCP_AUTH_REJECT_UNAVAILABLE);
            return false;
        }
    }
    if (!mcp_bind_take_client(out, tok)) {
        return false;
    }
    profile = mcp_bind_profile(tok);
    if (!profile) {
        mcp_auth_fail(out, MCP_AUTH_REJECT_UNAVAILABLE);
        return false;
    }
    provider = mcp_bind_provider(app, cfg, out->iss);
    if (cfg->OidcAccountQueryRef > 0) {
        const char *provider_name = "";

        if (out->kind == MCP_AUTH_KIND_OIDC_IDP) {
            provider_name = (cfg->OidcProvider && cfg->OidcProvider[0] != '\0')
                ? cfg->OidcProvider : "idp";
        } else if (provider && provider->name) {
            provider_name = provider->name;
        }
        if (!mcp_bind_account_query(cfg, profile, provider_name, out)) {
            oidc_rp_idtoken_claims_free(profile);
            return false;
        }
    } else if (out->kind == MCP_AUTH_KIND_OIDC_RP) {
        if (!provider || !mcp_bind_link(cfg, provider, profile, out, &account)) {
            if (provider) {
                oidc_rp_idtoken_claims_free(profile);
                return false;
            }
            oidc_rp_idtoken_claims_free(profile);
            return mcp_bind_deny(out, MCP_AUTH_REJECT_DENIED, "account_not_found");
        }
    } else if (!mcp_pat_note_account(out)) {
        oidc_rp_idtoken_claims_free(profile);
        return mcp_bind_deny(out, MCP_AUTH_REJECT_DENIED, "account_not_found");
    }
    if (!mcp_bind_session(cfg, provider, profile, account, out)) {
        free_account_info(account);
        oidc_rp_idtoken_claims_free(profile);
        return false;
    }
    free_account_info(account);
    oidc_rp_idtoken_claims_free(profile);
    if (cfg->ConnectionPolicyQueryRef <= 0) {
        return true;
    }
    policy_kind = out->kind == MCP_AUTH_KIND_OIDC_IDP ? "oidc_idp" : "oidc_rp";
    return mcp_bind_run_policy(cfg, out, policy_kind);
}

char *mcp_bind_session_json(const McpAuthResult *out) {
    char *text;

    if (!out || !json_is_object(out->session)) {
        return strdup("{}");
    }
    text = json_dumps(out->session, JSON_COMPACT);
    if (!text) {
        return strdup("{}");
    }
    return text;
}

bool mcp_bind_run_policy(const MCPConfig *cfg, McpAuthResult *out, const char *token_kind) {
    const char *database;
    const char *client_id;
    char *session_json;
    json_t *params;
    json_t *ints;
    json_t *strs;
    QueryResult *result;
    json_t *row;
    const json_t *allowed;
    const json_t *reason_value;
    const char *reason;
    char reason_copy[64];
    bool empty = true;
    bool permit;

    if (!cfg || cfg->ConnectionPolicyQueryRef <= 0 || !out) {
        return true;
    }
    database = (cfg->Database && cfg->Database[0] != '\0') ? cfg->Database : out->database;
    if (!database || database[0] == '\0') {
        return mcp_bind_deny(out, MCP_AUTH_REJECT_BACKEND, NULL);
    }
    client_id = out->client_id ? out->client_id : "";
    session_json = mcp_bind_session_json(out);
    params = json_object();
    ints = json_object();
    strs = json_object();
    if (!session_json || !params || !ints || !strs) {
        free(session_json);
        json_decref(params);
        json_decref(ints);
        json_decref(strs);
        return mcp_bind_deny(out, MCP_AUTH_REJECT_UNAVAILABLE, NULL);
    }
    json_object_set_new(ints, "ACCOUNT_ID", json_integer(out->user_id));
    json_object_set_new(strs, "TOKEN_KIND", json_string(token_kind ? token_kind : ""));
    json_object_set_new(strs, "CLIENT_ID", json_string(client_id));
    json_object_set_new(strs, "SESSION_JSON", json_string(session_json));
    free(session_json);
    json_object_set_new(params, "INTEGER", ints);
    json_object_set_new(params, "STRING", strs);
    result = execute_auth_query_timeout(cfg->ConnectionPolicyQueryRef, database, params,
                                        AUTH_QUERY_TIMEOUT_SOFT);
    json_decref(params);
    if (!result || !result->success) {
        free_query_result(result);
        return mcp_bind_deny(out, MCP_AUTH_REJECT_BACKEND, NULL);
    }
    row = mcp_bind_row(result->data_json, &empty);
    free_query_result(result);
    if (!row || empty) {
        json_decref(row);
        return mcp_bind_deny(out, MCP_AUTH_REJECT_DENIED, "policy_denied");
    }
    allowed = mcp_bind_field(row, "allowed", "ALLOWED");
    reason_value = mcp_bind_field(row, "reason", "REASON");
    permit = json_is_true(allowed) || (json_is_integer(allowed) && json_integer_value(allowed) == 1);
    reason = json_is_string(reason_value) ? json_string_value(reason_value) : NULL;
    if (!mcp_bind_reason_ok(reason)) {
        reason = "policy_denied";
    }
    snprintf(reason_copy, sizeof(reason_copy), "%s", reason);
    if (permit) {
        json_decref(row);
        return true;
    }
    if (strcmp(reason_copy, "replace_required") == 0) {
        const json_t *limit = mcp_bind_field(row, "limit_count", "LIMIT_COUNT");
        const json_t *active = mcp_bind_field(row, "active_json", "ACTIVE_JSON");
        const char *active_text = json_is_string(active) ? json_string_value(active) : NULL;
        json_t *parsed = active_text ? json_loads(active_text, 0, NULL) : NULL;

        if (json_is_integer(limit)) {
            out->deny_limit = (int)json_integer_value(limit);
        }
        free(out->deny_active_json);
        if (json_is_array(parsed)) {
            out->deny_active_json = strdup(active_text);
        } else {
            out->deny_active_json = strdup("[]");
        }
        json_decref(parsed);
    }
    json_decref(row);
    return mcp_bind_deny(out, MCP_AUTH_REJECT_DENIED, reason_copy);
}

char *mcp_auth_denied_body(const MCPConfig *cfg, const McpAuthResult *auth) {
    json_t *root = json_object();
    const char *reason;
    char *out;

    if (!root) {
        return NULL;
    }
    reason = (auth && auth->deny_reason && auth->deny_reason[0] != '\0')
        ? auth->deny_reason : "policy_denied";
    json_object_set_new(root, "error", json_string("connection_denied"));
    json_object_set_new(root, "reason", json_string(reason));
    if (strcmp(reason, "replace_required") == 0) {
        json_t *active = NULL;

        json_object_set_new(root, "limit", json_integer(auth ? auth->deny_limit : 0));
        if (auth && auth->deny_active_json) {
            active = json_loads(auth->deny_active_json, 0, NULL);
        }
        if (!json_is_array(active)) {
            json_decref(active);
            active = json_array();
        }
        json_object_set_new(root, "active", active ? active : json_array());
        if (cfg && cfg->ConnectionReplaceUrl && cfg->ConnectionReplaceUrl[0] != '\0') {
            json_object_set_new(root, "replace_url", json_string(cfg->ConnectionReplaceUrl));
        }
    }
    out = json_dumps(root, JSON_COMPACT);
    json_decref(root);
    return out;
}
