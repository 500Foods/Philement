/*
 * Provisioning brake and normalized-email claim. Both stay off until
 * the provider sets the QueryRefs. A counter or email-key failure
 * fails closed. An existing (iss, sub) never reaches this file.
 */

#include <src/hydrogen.h>

#include <ctype.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#include <jansson.h>

#include <src/api/auth/auth_service_database.h>
#include <src/utils/utils_uuid.h>

#include "oidc_rp_link_guard.h"
#include "oidc_rp_link_internal.h"

static time_t g_oidc_rp_provision_warned_at = 0;

int oidc_rp_link_guard_int_field(const json_t *row, const char *lower,
                                 const char *upper, bool *found) {
    const json_t *value;

    if (found) *found = false;
    if (!json_is_object(row)) return 0;
    value = json_object_get(row, lower);
    if (!value && upper) value = json_object_get(row, upper);
    if (!value || !json_is_integer(value)) return 0;
    if (found) *found = true;
    return (int)json_integer_value(value);
}

char *oidc_rp_link_guard_dup_string(const json_t *row, const char *lower,
                                    const char *upper) {
    const json_t *value;

    if (!json_is_object(row)) return NULL;
    value = json_object_get(row, lower);
    if (!value && upper) value = json_object_get(row, upper);
    if (!json_is_string(value)) return NULL;
    return strdup(json_string_value(value));
}

json_t *oidc_rp_link_guard_rows(QueryResult *result, bool *parse_ok) {
    json_t *rows;

    if (parse_ok) *parse_ok = false;
    if (!result || !result->success) return NULL;
    if (!result->data_json || result->data_json[0] == '\0') {
        if (parse_ok) *parse_ok = true;
        return json_array();
    }
    rows = json_loads(result->data_json, 0, NULL);
    if (!rows || !json_is_array(rows)) {
        json_decref(rows);
        return NULL;
    }
    if (parse_ok) *parse_ok = true;
    return rows;
}

QueryResult *oidc_rp_link_guard_query(int query_ref, const char *database, json_t *params) {
    QueryResult *result = oidc_rp_link_run_query(query_ref, database, params);
    json_decref(params);
    return result;
}

char *oidc_rp_normalize_email(const char *email) {
    char *buf;
    char *at;
    char *local;
    char *domain;
    char *plus;
    char *out;
    size_t len;
    size_t begin;
    size_t stop;
    size_t n;
    size_t i;

    if (!email) return NULL;
    len = strlen(email);
    begin = 0;
    while (begin < len) {
        char c = email[begin];
        if (c != ' ' && c != '\t' && c != '\n' && c != '\r') break;
        begin++;
    }
    stop = len;
    while (stop > begin) {
        char c = email[stop - 1u];
        if (c != ' ' && c != '\t' && c != '\n' && c != '\r') break;
        stop--;
    }
    if (begin >= stop) return NULL;
    n = stop - begin;
    buf = malloc(n + 1u);
    if (!buf) return NULL;
    for (i = 0; i < n; i++) {
        buf[i] = (char)tolower((unsigned char)email[begin + i]);
    }
    buf[n] = '\0';
    at = strrchr(buf, '@');
    if (!at || at == buf || at[1] == '\0') {
        free(buf);
        return NULL;
    }
    *at = '\0';
    local = buf;
    domain = at + 1;
    plus = strchr(local, '+');
    if (plus) *plus = '\0';
    if (strcmp(domain, "googlemail.com") == 0) {
        memcpy(domain, "gmail.com", 10);
    }
    if (strcmp(domain, "gmail.com") == 0) {
        size_t j = 0;

        for (i = 0; local[i] != '\0'; i++) {
            if (local[i] != '.') local[j++] = local[i];
        }
        local[j] = '\0';
    }
    if (local[0] == '\0') {
        free(buf);
        return NULL;
    }
    out = malloc(strlen(local) + strlen(domain) + 2u);
    if (!out) {
        free(buf);
        return NULL;
    }
    memcpy(out, local, strlen(local));
    out[strlen(local)] = '@';
    memcpy(out + strlen(local) + 1u, domain, strlen(domain) + 1u);
    free(buf);
    return out;
}

int oidc_rp_link_lookup_email(const OIDCRPProviderConfig *provider,
                              const char *email,
                              const char *database,
                              int *out_account_id) {
    int ref;
    char *key;
    json_t *params;
    json_t *strings;
    QueryResult *result;
    json_t *rows;
    bool parse_ok = false;
    size_t i;
    int hits = 0;
    int found_id = -1;

    if (out_account_id) *out_account_id = -1;
    if (!provider || !email || !database || !out_account_id) return -1;
    ref = provider->account_linking.email_lookup_query_ref;
    if (ref <= 0) {
        return oidc_rp_link_query_082_lookup_by_email(email, database, out_account_id);
    }
    key = oidc_rp_normalize_email(email);
    if (!key) return 0;
    params = json_object();
    strings = json_object();
    json_object_set_new(strings, "EMAIL_KEY", json_string(key));
    json_object_set_new(params, "STRING", strings);
    free(key);
    result = oidc_rp_link_guard_query(ref, database, params);
    if (!result) return -2;
    rows = oidc_rp_link_guard_rows(result, &parse_ok);
    free_query_result(result);
    if (!parse_ok || !rows) {
        json_decref(rows);
        return -2;
    }
    for (i = 0; i < json_array_size(rows); i++) {
        bool found = false;
        int account_id = oidc_rp_link_guard_int_field(json_array_get(rows, i),
                                                      "account_id", "ACCOUNT_ID", &found);
        if (!found) {
            json_decref(rows);
            return -2;
        }
        if (account_id > 0) {
            hits++;
            found_id = account_id;
        }
    }
    json_decref(rows);
    if (hits == 0) return 0;
    if (hits > 1) return 2;
    *out_account_id = found_id;
    return 1;
}

void oidc_rp_link_guard_warn(const OIDCRPProviderConfig *provider,
                             int new_accounts, int limit) {
    time_t now;
    const char *name;

    now = time(NULL);
    if (g_oidc_rp_provision_warned_at != 0 &&
        now - g_oidc_rp_provision_warned_at < 60) {
        return;
    }
    g_oidc_rp_provision_warned_at = now;
    name = (provider && provider->name && provider->name[0] != '\0') ? provider->name : "";
    log_this(SR_AUTH, "OIDC provisioning paused: new_accounts=%d limit=%d provider=%s",
             LOG_LEVEL_ALERT, 3, new_accounts, limit, name);
}

OidcRpLinkResult oidc_rp_link_guard_brake(const OIDCRPProviderConfig *provider,
                                          const char *database) {
    int limit;
    int ref;
    json_t *params;
    json_t *ints;
    QueryResult *result;
    json_t *rows;
    bool parse_ok = false;
    bool found = false;
    int new_accounts;
    const char *name;

    if (!provider) return OIDC_RP_LINK_SIGNUP_PAUSED;
    limit = provider->provision_max_new_accounts_per_hour;
    if (limit <= 0) return OIDC_RP_LINK_OK;
    name = (provider->name && provider->name[0] != '\0') ? provider->name : "";
    ref = provider->provision_counter_query_ref;
    if (ref <= 0 || !database || database[0] == '\0') {
        log_this(SR_AUTH, "OIDC provisioning counter failed provider=%s",
                 LOG_LEVEL_ERROR, 1, name);
        return OIDC_RP_LINK_SIGNUP_PAUSED;
    }
    params = json_object();
    ints = json_object();
    json_object_set_new(ints, "WINDOW_SECONDS", json_integer(3600));
    json_object_set_new(params, "INTEGER", ints);
    result = oidc_rp_link_guard_query(ref, database, params);
    if (!result) {
        log_this(SR_AUTH, "OIDC provisioning counter failed provider=%s",
                 LOG_LEVEL_ERROR, 1, name);
        return OIDC_RP_LINK_SIGNUP_PAUSED;
    }
    rows = oidc_rp_link_guard_rows(result, &parse_ok);
    free_query_result(result);
    if (!parse_ok || !rows || json_array_size(rows) == 0) {
        json_decref(rows);
        log_this(SR_AUTH, "OIDC provisioning counter failed provider=%s",
                 LOG_LEVEL_ERROR, 1, name);
        return OIDC_RP_LINK_SIGNUP_PAUSED;
    }
    new_accounts = oidc_rp_link_guard_int_field(json_array_get(rows, 0),
                                                "new_accounts", "NEW_ACCOUNTS", &found);
    json_decref(rows);
    if (!found) {
        log_this(SR_AUTH, "OIDC provisioning counter failed provider=%s",
                 LOG_LEVEL_ERROR, 1, name);
        return OIDC_RP_LINK_SIGNUP_PAUSED;
    }
    if (new_accounts >= limit) {
        oidc_rp_link_guard_warn(provider, new_accounts, limit);
        return OIDC_RP_LINK_SIGNUP_PAUSED;
    }
    return OIDC_RP_LINK_OK;
}

bool oidc_rp_link_guard_finish(const OIDCRPProviderConfig *provider,
                               const char *database, const char *email_key,
                               const char *claim_token, int account_id) {
    int ref;
    json_t *params;
    json_t *strings;
    json_t *ints;
    QueryResult *result;
    bool ok;

    if (!provider || !database || !email_key || !claim_token) return false;
    ref = provider->account_linking.email_finish_query_ref;
    if (ref <= 0) return false;
    params = json_object();
    strings = json_object();
    ints = json_object();
    json_object_set_new(strings, "EMAIL_KEY", json_string(email_key));
    json_object_set_new(strings, "CLAIM_TOKEN", json_string(claim_token));
    json_object_set_new(ints, "ACCOUNTID", json_integer(account_id));
    json_object_set_new(params, "STRING", strings);
    json_object_set_new(params, "INTEGER", ints);
    result = oidc_rp_link_guard_query(ref, database, params);
    ok = result && result->success;
    if (result) free_query_result(result);
    return ok;
}

bool oidc_rp_link_guard_attach(const OidcRpIdTokenClaims *claims,
                               const char *database, int account_id,
                               bool provisioned, account_info_t **out_account) {
    int identity_id = -1;
    bool created;
    account_info_t *account;

    if (!claims || !database || !out_account || account_id < 0) return false;
    if (!oidc_rp_link_query_081_link_identity(account_id, claims->iss, claims->sub,
                                              claims->email, claims->email_verified,
                                              database, &identity_id)) {
        return false;
    }
    created = identity_id >= 0;
    if (identity_id < 0) {
        int refetch_identity = -1;
        int refetch_account = -1;
        bool db_error = false;

        oidc_rp_link_query_080_lookup(claims->iss, claims->sub, database,
                                      &refetch_identity, &refetch_account, &db_error);
        if (!db_error && refetch_identity >= 0) identity_id = refetch_identity;
    }
    if (!provisioned && identity_id >= 0) {
        oidc_rp_link_query_084_touch(identity_id, claims->email,
                                     claims->email_verified, database);
    }
    if (provisioned) {
        oidc_rp_link_query_143_insert_registration_meta(account_id, claims, database);
        if (identity_id >= 0) {
            oidc_rp_link_query_084_touch(identity_id, claims->email,
                                         claims->email_verified, database);
        }
    }
    account = oidc_rp_link_build_account_info(account_id, claims);
    if (!account) return false;
    account->oidc_linked_now = created;
    account->oidc_provisioned_now = provisioned;
    *out_account = account;
    return true;
}

int oidc_rp_link_guard_claim(const OIDCRPProviderConfig *provider,
                             const OidcRpIdTokenClaims *claims,
                             const char *database, const char *email_key,
                             const char *claim_token,
                             account_info_t **out_account) {
    const int waits_ms[] = {50, 100, 200, 400, 800};
    int step = 0;
    int elapsed = 0;
    int ref;

    if (!provider || !claims || !database || !email_key || !claim_token || !out_account) return 0;
    ref = provider->account_linking.email_claim_query_ref;
    if (ref <= 0) return 0;
    for (;;) {
        json_t *params = json_object();
        json_t *strings = json_object();
        QueryResult *result;
        json_t *rows;
        bool parse_ok = false;
        bool found_id = false;
        bool found_inserted = false;
        int account_id;
        int inserted;
        char *held;
        struct timespec delay;

        json_object_set_new(strings, "EMAIL_KEY", json_string(email_key));
        json_object_set_new(strings, "CLAIM_TOKEN", json_string(claim_token));
        json_object_set_new(params, "STRING", strings);
        result = oidc_rp_link_guard_query(ref, database, params);
        if (!result) return 0;
        rows = oidc_rp_link_guard_rows(result, &parse_ok);
        free_query_result(result);
        if (!parse_ok || !rows || json_array_size(rows) == 0) {
            json_decref(rows);
            return 0;
        }
        account_id = oidc_rp_link_guard_int_field(json_array_get(rows, 0),
                                                  "account_id", "ACCOUNT_ID", &found_id);
        inserted = oidc_rp_link_guard_int_field(json_array_get(rows, 0),
                                                "inserted", "INSERTED", &found_inserted);
        held = oidc_rp_link_guard_dup_string(json_array_get(rows, 0),
                                             "claim_token", "CLAIM_TOKEN");
        json_decref(rows);
        if (!found_id || !found_inserted) {
            free(held);
            return 0;
        }
        if (inserted == 1 || (account_id <= 0 && held && strcmp(held, claim_token) == 0)) {
            free(held);
            return 1;
        }
        if (account_id > 0) {
            bool linked;

            free(held);
            linked = oidc_rp_link_guard_attach(claims, database, account_id, false, out_account);
            return linked ? 2 : 0;
        }
        free(held);
        if (step >= 5 || elapsed + waits_ms[step] > 2000) return 0;
        delay.tv_sec = waits_ms[step] / 1000;
        delay.tv_nsec = (long)(waits_ms[step] % 1000) * 1000000L;
        (void)nanosleep(&delay, NULL);
        elapsed += waits_ms[step];
        step++;
    }
}

bool oidc_rp_link_guard_contact(const OIDCRPProviderConfig *provider,
                                const char *database, int account_id,
                                const char *email) {
    int ref;
    json_t *params;
    json_t *strings;
    json_t *ints;
    QueryResult *result;
    bool ok;

    if (!provider) return false;
    ref = provider->account_linking.email_contact_query_ref;
    if (ref <= 0) return true;
    if (!database || !email || account_id < 0) return false;
    params = json_object();
    strings = json_object();
    ints = json_object();
    json_object_set_new(strings, "EMAIL", json_string(email));
    json_object_set_new(ints, "ACCOUNTID", json_integer(account_id));
    json_object_set_new(params, "STRING", strings);
    json_object_set_new(params, "INTEGER", ints);
    result = oidc_rp_link_guard_query(ref, database, params);
    ok = result && result->success;
    if (result) free_query_result(result);
    return ok;
}

OidcRpLinkResult oidc_rp_link_create_account(const OIDCRPProviderConfig *provider,
                                             const OidcRpIdTokenClaims *claims,
                                             const char *database,
                                             account_info_t **out_account) {
    char *email_key = NULL;
    char claim_token[UUID_STR_LEN];
    bool claimed = false;
    int new_account_id = -1;
    OidcRpLinkResult brake;

    claim_token[0] = '\0';
    if (!provider || !claims || !database || !out_account) return OIDC_RP_LINK_BAD_INPUT;
    *out_account = NULL;
    if (provider->account_linking.email_claim_query_ref > 0) {
        int claim;

        email_key = oidc_rp_normalize_email(claims->email);
        if (!email_key) return OIDC_RP_LINK_LINK_FAILED;
        generate_uuid(claim_token);
        claim = oidc_rp_link_guard_claim(provider, claims, database, email_key,
                                         claim_token, out_account);
        if (claim == 2) {
            free(email_key);
            return OIDC_RP_LINK_OK;
        }
        if (claim != 1) {
            free(email_key);
            return OIDC_RP_LINK_LINK_FAILED;
        }
        claimed = true;
    }
    brake = oidc_rp_link_guard_brake(provider, database);
    if (brake != OIDC_RP_LINK_OK) {
        if (claimed) {
            (void)oidc_rp_link_guard_finish(provider, database, email_key, claim_token, 0);
        }
        free(email_key);
        return brake;
    }
    new_account_id = oidc_rp_link_query_083_provision(claims, database);
    if (new_account_id < 0) {
        if (claimed) {
            (void)oidc_rp_link_guard_finish(provider, database, email_key, claim_token, 0);
        }
        free(email_key);
        log_this(SR_AUTH, "OIDC RP linker: #083 provision failed", LOG_LEVEL_ERROR, 0);
        return OIDC_RP_LINK_DB_ERROR;
    }
    if (claimed &&
        !oidc_rp_link_guard_finish(provider, database, email_key, claim_token, new_account_id)) {
        (void)oidc_rp_link_guard_finish(provider, database, email_key, claim_token, 0);
        free(email_key);
        return OIDC_RP_LINK_LINK_FAILED;
    }
    free(email_key);
    if (!oidc_rp_link_guard_attach(claims, database, new_account_id, true, out_account)) {
        return OIDC_RP_LINK_DB_ERROR;
    }
    if (!oidc_rp_link_guard_contact(provider, database, new_account_id, claims->email)) {
        free_account_info(*out_account);
        *out_account = NULL;
        return OIDC_RP_LINK_LINK_FAILED;
    }
    if (provider->account_linking.provision_defaults.default_role_count > 0) {
        log_this(SR_AUTH,
                 "OIDC RP linker: %zu default roles configured for account_id=%d "
                 "(account_roles insert not implemented)",
                 LOG_LEVEL_STATE, 2,
                 provider->account_linking.provision_defaults.default_role_count,
                 new_account_id);
    }
    return OIDC_RP_LINK_OK;
}
