/*
 * OIDC RP post-login hook.
 *
 * Runs after account linking and before the Hydrogen JWT is minted.
 * Off when PostLoginHook.QueryRef is 0 and Script is empty.
 * QueryRef and Script together refuse the sign-in.
 */

#include <src/hydrogen.h>

#include <src/scripting/scripting_invoke.h>

#include "oidc_rp_callback.h"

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
