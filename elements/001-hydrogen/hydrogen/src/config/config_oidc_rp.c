/*
 * OIDC Relying Party (RP) Configuration Implementation
 *
 * Loads, dumps, and cleans up the OIDC_RP top-level config block. Distinct
 * from config_oidc.{c,h} (which is for Hydrogen-as-Provider).
 *
 * Validation is intentionally minimal here; it is performed at launch
 * readiness time, matching the convention of other sections.
 */

// Global includes
#include <src/hydrogen.h>

#include <string.h>

#include <src/utils/utils_crypto.h>

// Local includes
#include "config_oidc_rp.h"
#include "config_oidc_rp_guard.h"

// String tables for enum <-> name conversion. Using small static tables
// instead of macros because they are also referenced by the dump
// implementation.
static const char* k_link_strategy_names[] = {
    "match_email_then_provision",  // OIDC_RP_LINK_MATCH_EMAIL_THEN_PROVISION
    "match_sub_only",              // OIDC_RP_LINK_MATCH_SUB_ONLY
    "match_email_only",            // OIDC_RP_LINK_MATCH_EMAIL_ONLY
    "provision_only"               // OIDC_RP_LINK_PROVISION_ONLY
};

static const char* k_role_source_names[] = {
    "database",                    // OIDC_RP_ROLE_SRC_DATABASE
    "idp_realm_roles",             // OIDC_RP_ROLE_SRC_IDP_REALM_ROLES
    "idp_client_roles",            // OIDC_RP_ROLE_SRC_IDP_CLIENT_ROLES
    "merge"                        // OIDC_RP_ROLE_SRC_MERGE
};

static const char* k_auth_method_names[] = {
    "client_secret_basic",         // OIDC_RP_AUTH_METHOD_CLIENT_SECRET_BASIC
    "client_secret_post"           // OIDC_RP_AUTH_METHOD_CLIENT_SECRET_POST
};

OIDCRPLinkStrategy oidc_rp_parse_link_strategy(const char* str) {
    if (!str) return OIDC_RP_LINK_MATCH_EMAIL_THEN_PROVISION;
    for (size_t i = 0; i < sizeof(k_link_strategy_names) / sizeof(k_link_strategy_names[0]); i++) {
        if (strcmp(str, k_link_strategy_names[i]) == 0) {
            return (OIDCRPLinkStrategy)i;
        }
    }
    return OIDC_RP_LINK_MATCH_EMAIL_THEN_PROVISION;
}

OIDCRPRoleSource oidc_rp_parse_role_source(const char* str) {
    if (!str) return OIDC_RP_ROLE_SRC_DATABASE;
    for (size_t i = 0; i < sizeof(k_role_source_names) / sizeof(k_role_source_names[0]); i++) {
        if (strcmp(str, k_role_source_names[i]) == 0) {
            return (OIDCRPRoleSource)i;
        }
    }
    return OIDC_RP_ROLE_SRC_DATABASE;
}

const char* oidc_rp_link_strategy_name(OIDCRPLinkStrategy strategy) {
    size_t idx = (size_t)strategy;
    if (idx >= sizeof(k_link_strategy_names) / sizeof(k_link_strategy_names[0])) {
        return "unknown";
    }
    return k_link_strategy_names[idx];
}

const char* oidc_rp_role_source_name(OIDCRPRoleSource source) {
    size_t idx = (size_t)source;
    if (idx >= sizeof(k_role_source_names) / sizeof(k_role_source_names[0])) {
        return "unknown";
    }
    return k_role_source_names[idx];
}

OIDCRPAuthMethod oidc_rp_parse_auth_method(const char* str) {
    if (!str) return OIDC_RP_AUTH_METHOD_CLIENT_SECRET_BASIC;
    for (size_t i = 0; i < sizeof(k_auth_method_names) / sizeof(k_auth_method_names[0]); i++) {
        if (strcmp(str, k_auth_method_names[i]) == 0) {
            return (OIDCRPAuthMethod)i;
        }
    }
    return OIDC_RP_AUTH_METHOD_CLIENT_SECRET_BASIC;
}

const char* oidc_rp_auth_method_name(OIDCRPAuthMethod method) {
    size_t idx = (size_t)method;
    if (idx >= sizeof(k_auth_method_names) / sizeof(k_auth_method_names[0])) {
        return "unknown";
    }
    return k_auth_method_names[idx];
}

// Resolve a JSON string value (with ${env.X} substitution) into a freshly
// allocated heap string. Returns NULL if the JSON node is missing or not a
// string. The caller owns the returned pointer.
 char* config_oidc_rp_take_string_or_null(json_t* obj, const char* key) {
    if (!obj || !json_is_object(obj)) return NULL;
    json_t* node = json_object_get(obj, key);
    if (!node || !json_is_string(node)) return NULL;
    const char* raw = json_string_value(node);
    if (!raw) return NULL;
    char* resolved = process_env_variable_string(raw);
    if (resolved) return resolved;
    return strdup(raw);
}

// Read a boolean field with a default if missing or wrong type.
 bool config_oidc_rp_take_bool_or_default(json_t* obj, const char* key, bool default_value) {
    if (!obj || !json_is_object(obj)) return default_value;
    json_t* node = json_object_get(obj, key);
    if (!node || !json_is_boolean(node)) return default_value;
    return json_boolean_value(node);
}

// Read an integer field with a default if missing or wrong type.
 int config_oidc_rp_take_int_or_default(json_t* obj, const char* key, int default_value) {
    if (!obj || !json_is_object(obj)) return default_value;
    json_t* node = json_object_get(obj, key);
    if (!node || !json_is_integer(node)) return default_value;
    return (int)json_integer_value(node);
}

// Populate a fixed-capacity string array from a JSON array. Each entry is
// trimmed via process_env_variable_string. Existing entries (if any) are
// freed before being overwritten. Returns the number of entries stored.
static size_t take_string_array(json_t* obj, const char* key,
                                char** out_array, size_t capacity) {
    if (!obj || !json_is_object(obj) || !out_array || capacity == 0) return 0;
    json_t* node = json_object_get(obj, key);
    if (!node || !json_is_array(node)) return 0;

    size_t n = json_array_size(node);
    if (n > capacity) n = capacity;

    size_t stored = 0;
    for (size_t i = 0; i < n; i++) {
        json_t* item = json_array_get(node, i);
        if (!item || !json_is_string(item)) continue;
        const char* raw = json_string_value(item);
        if (!raw || !*raw) continue;
        char* resolved = process_env_variable_string(raw);
        out_array[stored] = resolved ? resolved : strdup(raw);
        if (out_array[stored]) {
            stored++;
        }
    }
    return stored;
}

// Apply default scalar values to a provider before JSON overrides.
 void config_oidc_rp_provider_apply_defaults(OIDCRPProviderConfig* p) {
    p->scopes = strdup("openid profile email");
    p->verify_ssl = true;
    p->auth_method = OIDC_RP_AUTH_METHOD_CLIENT_SECRET_BASIC;
    p->discovery_cache_seconds = 3600;
    p->jwks_cache_seconds = 3600;
    p->state_ttl_seconds = 600;
    p->handoff_ttl_seconds = 60;
    p->bind_handoff_to_ip = true;

    // Default algorithm allow-list: RS256 only (Keycloak default).
    p->allowed_algorithms[0] = strdup("RS256");
    p->allowed_algorithm_count = 1;

    // Linking defaults: match_email_then_provision, email-verified required,
    // provisioning enabled with authorized=true. AllowedEmailDomains starts
    // empty; operators must set it explicitly when using provisioning.
    p->account_linking.strategy = OIDC_RP_LINK_MATCH_EMAIL_THEN_PROVISION;
    p->account_linking.require_email_verified = true;
    p->account_linking.provision_defaults.enabled = true;
    p->account_linking.provision_defaults.authorized = true;
    p->account_linking.provision_defaults.default_role_count = 0;
    p->account_linking.allowed_email_domain_count = 0;

    // Role mapping defaults: trust the database; ignore IdP role claims.
    p->role_mapping.source = OIDC_RP_ROLE_SRC_DATABASE;
    p->role_mapping.idp_role_claim = strdup("realm_access.roles");
    p->role_mapping.idp_role_prefix = strdup("");

    p->post_login_query_ref = 0;
    p->post_login_script = strdup("");
    p->post_login_require_email_verified = true;
    p->post_login_on_failure = strdup("deny");
    p->post_login_timeout_seconds = 10;
    p->idp_tokens_store = false;
    p->idp_refresh_skew_seconds = 30;
    p->idp_refresh_lock_seconds = 15;
    p->account_proxy_enabled = false;
    p->account_proxy_path = strdup("/api/auth/oidc/account");
    p->account_proxy_max_response_bytes = 65536;
    p->account_proxy_timeout_seconds = 5;
    p->backchannel_logout_enabled = false;
    p->backchannel_logout_path = strdup("/api/auth/oidc/backchannel-logout");
    p->backchannel_jti_ttl_seconds = 3600;
    p->backchannel_max_clock_skew_seconds = 60;
    config_oidc_rp_guard_defaults(p);
}

// Free everything inside a single provider. Does not touch the slot itself.
 void config_oidc_rp_provider_cleanup(OIDCRPProviderConfig* p) {
    if (!p) return;
    free(p->name);
    free(p->label);
    free(p->issuer);
    free(p->client_id);
    free(p->client_secret);
    free(p->redirect_uri);
    free(p->scopes);
    free(p->system_api_key);

    for (size_t i = 0; i < p->allowed_algorithm_count; i++) {
        free(p->allowed_algorithms[i]);
    }
    p->allowed_algorithm_count = 0;

    free(p->role_mapping.idp_role_claim);
    free(p->role_mapping.idp_role_prefix);

    for (size_t i = 0; i < p->account_linking.provision_defaults.default_role_count; i++) {
        free(p->account_linking.provision_defaults.default_role_names[i]);
    }
    p->account_linking.provision_defaults.default_role_count = 0;

    for (size_t i = 0; i < p->account_linking.allowed_email_domain_count; i++) {
        free(p->account_linking.allowed_email_domains[i]);
    }
    p->account_linking.allowed_email_domain_count = 0;

    free(p->post_login_script);
    free(p->post_login_on_failure);
    free(p->account_proxy_path);
    free(p->backchannel_logout_path);
    for (size_t i = 0; i < p->account_proxy_path_count && i < OIDC_RP_MAX_PROXY_PATHS; i++) {
        free(p->account_proxy_paths[i].method);
        free(p->account_proxy_paths[i].path);
    }
    explicit_bzero(p->idp_tokens_key, sizeof(p->idp_tokens_key));

    memset(p, 0, sizeof(*p));
}

// Load a single provider from its JSON object into slot `p`.
// `p` must already be zeroed by the caller (memset).
 void config_oidc_rp_provider_load_from_json(OIDCRPProviderConfig* p, json_t* obj) {
    config_oidc_rp_provider_apply_defaults(p);

    if (!obj || !json_is_object(obj)) return;

    // --- Identifiers ---
    char* v;
    if ((v = config_oidc_rp_take_string_or_null(obj, "Name"))) {
        free(p->name); p->name = v;
    }
    if ((v = config_oidc_rp_take_string_or_null(obj, "Label"))) {
        free(p->label); p->label = v;
    }
    if ((v = config_oidc_rp_take_string_or_null(obj, "Issuer"))) {
        free(p->issuer); p->issuer = v;
    }
    if ((v = config_oidc_rp_take_string_or_null(obj, "ClientId"))) {
        free(p->client_id); p->client_id = v;
    }
    if ((v = config_oidc_rp_take_string_or_null(obj, "ClientSecret"))) {
        free(p->client_secret); p->client_secret = v;
    }
    if ((v = config_oidc_rp_take_string_or_null(obj, "RedirectUri"))) {
        free(p->redirect_uri); p->redirect_uri = v;
    }
    if ((v = config_oidc_rp_take_string_or_null(obj, "SystemApiKey"))) {
        free(p->system_api_key); p->system_api_key = v;
    }

    // --- Scalars with defaults ---
    if ((v = config_oidc_rp_take_string_or_null(obj, "Scopes"))) {
        free(p->scopes); p->scopes = v;
    }
    p->verify_ssl = config_oidc_rp_take_bool_or_default(obj, "VerifySsl", p->verify_ssl);

    // AuthMethod: optional. Default is client_secret_basic.
    char* am_str = config_oidc_rp_take_string_or_null(obj, "AuthMethod");
    if (am_str) {
        p->auth_method = oidc_rp_parse_auth_method(am_str);
        free(am_str);
    }

    p->discovery_cache_seconds = config_oidc_rp_take_int_or_default(obj, "DiscoveryCacheSeconds", p->discovery_cache_seconds);
    p->jwks_cache_seconds = config_oidc_rp_take_int_or_default(obj, "JwksCacheSeconds", p->jwks_cache_seconds);
    p->state_ttl_seconds = config_oidc_rp_take_int_or_default(obj, "StateTtlSeconds", p->state_ttl_seconds);
    p->handoff_ttl_seconds = config_oidc_rp_take_int_or_default(obj, "HandoffTtlSeconds", p->handoff_ttl_seconds);
    p->bind_handoff_to_ip = config_oidc_rp_take_bool_or_default(obj, "BindHandoffToIp", p->bind_handoff_to_ip);

    // --- Allowed algorithms (replace defaults if specified) ---
    json_t* algos = json_object_get(obj, "AllowedAlgorithms");
    if (algos && json_is_array(algos)) {
        // Free the default RS256 entry first.
        for (size_t i = 0; i < p->allowed_algorithm_count; i++) {
            free(p->allowed_algorithms[i]);
            p->allowed_algorithms[i] = NULL;
        }
        p->allowed_algorithm_count = 0;

        size_t cap = sizeof(p->allowed_algorithms) / sizeof(p->allowed_algorithms[0]);
        p->allowed_algorithm_count = take_string_array(
            obj, "AllowedAlgorithms", p->allowed_algorithms, cap);

        // If operator passed an empty array, fall back to RS256 to avoid
        // the impossible state of "no algorithms allowed".
        if (p->allowed_algorithm_count == 0) {
            p->allowed_algorithms[0] = strdup("RS256");
            p->allowed_algorithm_count = 1;
        }
    }

    // --- AccountLinking ---
    json_t* linking = json_object_get(obj, "AccountLinking");
    if (linking && json_is_object(linking)) {
        char* strat_str = config_oidc_rp_take_string_or_null(linking, "Strategy");
        if (strat_str) {
            p->account_linking.strategy = oidc_rp_parse_link_strategy(strat_str);
            free(strat_str);
        }
        p->account_linking.require_email_verified = config_oidc_rp_take_bool_or_default(
            linking, "RequireEmailVerified", p->account_linking.require_email_verified);

        json_t* prov = json_object_get(linking, "ProvisionDefaults");
        if (prov && json_is_object(prov)) {
            p->account_linking.provision_defaults.enabled = config_oidc_rp_take_bool_or_default(
                prov, "Enabled", p->account_linking.provision_defaults.enabled);
            p->account_linking.provision_defaults.authorized = config_oidc_rp_take_bool_or_default(
                prov, "Authorized", p->account_linking.provision_defaults.authorized);

            // Free any pre-existing role names before reading new ones.
            for (size_t i = 0; i < p->account_linking.provision_defaults.default_role_count; i++) {
                free(p->account_linking.provision_defaults.default_role_names[i]);
                p->account_linking.provision_defaults.default_role_names[i] = NULL;
            }
            p->account_linking.provision_defaults.default_role_count = 0;
            p->account_linking.provision_defaults.default_role_count = take_string_array(
                prov, "DefaultRoleNames",
                p->account_linking.provision_defaults.default_role_names,
                OIDC_RP_MAX_DEFAULT_ROLES);
        }

        // Free any pre-existing domains before reading.
        for (size_t i = 0; i < p->account_linking.allowed_email_domain_count; i++) {
            free(p->account_linking.allowed_email_domains[i]);
            p->account_linking.allowed_email_domains[i] = NULL;
        }
        p->account_linking.allowed_email_domain_count = 0;
        p->account_linking.allowed_email_domain_count = take_string_array(
            linking, "AllowedEmailDomains",
            p->account_linking.allowed_email_domains,
            OIDC_RP_MAX_EMAIL_DOMAINS);
    }

    // --- RoleMapping ---
    json_t* roles = json_object_get(obj, "RoleMapping");
    if (roles && json_is_object(roles)) {
        char* src_str = config_oidc_rp_take_string_or_null(roles, "Source");
        if (src_str) {
            p->role_mapping.source = oidc_rp_parse_role_source(src_str);
            free(src_str);
        }
        if ((v = config_oidc_rp_take_string_or_null(roles, "IdpRoleClaim"))) {
            free(p->role_mapping.idp_role_claim);
            p->role_mapping.idp_role_claim = v;
        }
        // IdpRolePrefix is allowed to be the empty string explicitly.
        json_t* prefix_node = json_object_get(roles, "IdpRolePrefix");
        if (prefix_node && json_is_string(prefix_node)) {
            const char* raw = json_string_value(prefix_node);
            free(p->role_mapping.idp_role_prefix);
            char* resolved = process_env_variable_string(raw);
            p->role_mapping.idp_role_prefix = resolved ? resolved : strdup(raw ? raw : "");
        }
    }

    json_t* hook = json_object_get(obj, "PostLoginHook");
    if (hook && json_is_object(hook)) {
        p->post_login_query_ref = config_oidc_rp_take_int_or_default(hook, "QueryRef", 0);
        if ((v = config_oidc_rp_take_string_or_null(hook, "Script"))) {
            free(p->post_login_script);
            p->post_login_script = v;
        }
        p->post_login_require_email_verified = config_oidc_rp_take_bool_or_default(
            hook, "RequireEmailVerified", p->post_login_require_email_verified);
        if ((v = config_oidc_rp_take_string_or_null(hook, "OnFailure"))) {
            free(p->post_login_on_failure);
            p->post_login_on_failure = v;
        }
        p->post_login_timeout_seconds = config_oidc_rp_take_int_or_default(
            hook, "TimeoutSeconds", p->post_login_timeout_seconds);
    }

    {
        json_t* idp = json_object_get(obj, "IdpTokens");
        if (idp && json_is_object(idp)) {
            char* key_text;
            p->idp_tokens_store = config_oidc_rp_take_bool_or_default(idp, "Store", false);
            p->idp_refresh_skew_seconds = config_oidc_rp_take_int_or_default(
                idp, "RefreshSkewSeconds", p->idp_refresh_skew_seconds);
            p->idp_refresh_lock_seconds = config_oidc_rp_take_int_or_default(
                idp, "RefreshLockSeconds", p->idp_refresh_lock_seconds);
            key_text = config_oidc_rp_take_string_or_null(idp, "EncryptionKey");
            if (key_text && key_text[0] != '\0') {
                if (!oidc_rp_decode_store_key(key_text, p->idp_tokens_key)) {
                    log_this(SR_AUTH, "OIDC_RP IdpTokens.EncryptionKey is not 32 bytes",
                             LOG_LEVEL_ERROR, 0);
                    p->idp_tokens_key_rejected = true;
                } else {
                    p->idp_tokens_key_set = true;
                }
            }
            if (key_text) {
                explicit_bzero(key_text, strlen(key_text));
                free(key_text);
            }
        }
    }

    {
        json_t* proxy = json_object_get(obj, "AccountProxy");
        if (proxy && json_is_object(proxy)) {
            if ((v = config_oidc_rp_take_string_or_null(proxy, "Path"))) {
                free(p->account_proxy_path);
                p->account_proxy_path = v;
            }
            p->account_proxy_enabled = config_oidc_rp_take_bool_or_default(proxy, "Enabled", false);
            p->account_proxy_max_response_bytes = config_oidc_rp_take_int_or_default(
                proxy, "MaxResponseBytes", p->account_proxy_max_response_bytes);
            p->account_proxy_timeout_seconds = config_oidc_rp_take_int_or_default(
                proxy, "TimeoutSeconds", p->account_proxy_timeout_seconds);
            json_t* allows = json_object_get(proxy, "AllowedPaths");
            if (allows && json_is_array(allows)) {
                size_t n = json_array_size(allows);
                size_t ai;
                if (n > OIDC_RP_MAX_PROXY_PATHS) {
                    p->account_proxy_paths_rejected = true;
                    n = OIDC_RP_MAX_PROXY_PATHS;
                }
                for (ai = 0; ai < n; ai++) {
                    json_t* item = json_array_get(allows, ai);
                    json_t* method_node;
                    const char* method = "GET";
                    char* path;
                    size_t slot;
                    if (!json_is_object(item)) {
                        p->account_proxy_paths_rejected = true;
                        continue;
                    }
                    method_node = json_object_get(item, "Method");
                    if (json_is_string(method_node) && json_string_value(method_node) &&
                        json_string_value(method_node)[0] != '\0') {
                        method = json_string_value(method_node);
                    }
                    if (strcmp(method, "GET") != 0 && strcmp(method, "POST") != 0 &&
                        strcmp(method, "PUT") != 0 && strcmp(method, "DELETE") != 0) {
                        p->account_proxy_paths_rejected = true;
                        continue;
                    }
                    path = config_oidc_rp_take_string_or_null(item, "Path");
                    if (!oidc_rp_proxy_path_ok(path)) {
                        p->account_proxy_paths_rejected = true;
                        free(path);
                        continue;
                    }
                    slot = p->account_proxy_path_count;
                    p->account_proxy_paths[slot].method = strdup(method);
                    p->account_proxy_paths[slot].path = path;
                    p->account_proxy_paths[slot].allow_query =
                        config_oidc_rp_take_bool_or_default(item, "AllowQuery", false);
                    if (!p->account_proxy_paths[slot].method) {
                        p->account_proxy_paths_rejected = true;
                        free(path);
                        p->account_proxy_paths[slot].path = NULL;
                        continue;
                    }
                    p->account_proxy_path_count++;
                }
            }
        }
    }

    {
        json_t* logout = json_object_get(obj, "BackchannelLogout");
        if (logout && json_is_object(logout)) {
            char* path = config_oidc_rp_take_string_or_null(logout, "Path");
            p->backchannel_logout_enabled =
                config_oidc_rp_take_bool_or_default(logout, "Enabled", false);
            if (path) {
                free(p->backchannel_logout_path);
                p->backchannel_logout_path = path;
            }
            p->backchannel_jti_ttl_seconds = config_oidc_rp_take_int_or_default(
                logout, "JtiTtlSeconds", p->backchannel_jti_ttl_seconds);
            p->backchannel_max_clock_skew_seconds = config_oidc_rp_take_int_or_default(
                logout, "MaxClockSkewSeconds", p->backchannel_max_clock_skew_seconds);
        }
    }
    config_oidc_rp_guard_load(p, obj);
}

bool load_oidc_rp_config(json_t* root, AppConfig* config) {
    if (!config) {
        log_this(SR_AUTH, "OIDC_RP: cannot load into NULL config", LOG_LEVEL_ERROR, 0);
        return false;
    }

    OIDCRelyingPartyConfig* rp = &config->oidc_rp;

    // Defaults: feature off, no providers, no default database.
    // (initialize_config_defaults_oidc_rp also handles this; we re-apply
    // here so load_oidc_rp_config remains correct even if invoked
    // independently.)
    if (rp->provider_count == 0 && !rp->database) {
        free(rp->store_backend);
        explicit_bzero(rp->store_encryption_key, sizeof(rp->store_encryption_key));
        memset(rp, 0, sizeof(*rp));
        rp->enabled = false;
        rp->database = NULL;
        rp->store_backend = strdup("memory");
        rp->store_encryption_key_set = false;
    }

    // Missing root or missing OIDC_RP section is not an error — just keep
    // the disabled defaults.
    if (!root || !json_is_object(root)) {
        return true;
    }

    json_t* section = json_object_get(root, "OIDC_RP");
    if (!section || !json_is_object(section)) {
        return true;
    }

    // Tell the section header logger about us, like the other loaders do.
    PROCESS_SECTION(root, "OIDC_RP");

    rp->enabled = config_oidc_rp_take_bool_or_default(section, "Enabled", false);

    char* db = config_oidc_rp_take_string_or_null(section, "Database");
    if (db) {
        free(rp->database);
        rp->database = db;
    }

    {
        char* backend = config_oidc_rp_take_string_or_null(section, "StoreBackend");
        char* key_text = NULL;
        if (backend) {
            if (strcmp(backend, "memory") != 0 && strcmp(backend, "database") != 0) {
                log_this(SR_AUTH, "OIDC_RP.StoreBackend must be memory or database",
                         LOG_LEVEL_ERROR, 0);
                free(backend);
                return false;
            }
            free(rp->store_backend);
            rp->store_backend = backend;
        }
        key_text = config_oidc_rp_take_string_or_null(section, "StoreEncryptionKey");
        if (key_text && key_text[0] != '\0') {
            if (!oidc_rp_decode_store_key(key_text, rp->store_encryption_key)) {
                log_this(SR_AUTH, "OIDC_RP.StoreEncryptionKey is not 32 bytes",
                         LOG_LEVEL_ERROR, 0);
                explicit_bzero(key_text, strlen(key_text));
                free(key_text);
                return false;
            }
            rp->store_encryption_key_set = true;
        }
        if (key_text) {
            explicit_bzero(key_text, strlen(key_text));
            free(key_text);
        }
    }

    json_t* providers = json_object_get(section, "Providers");
    if (providers && json_is_array(providers)) {
        size_t n = json_array_size(providers);
        if (n > OIDC_RP_MAX_PROVIDERS) {
            log_this(SR_AUTH,
                "OIDC_RP: %zu providers configured, truncating to %d",
                LOG_LEVEL_ALERT, 2, n, OIDC_RP_MAX_PROVIDERS);
            n = OIDC_RP_MAX_PROVIDERS;
        }

        // Free any previously-loaded providers (rare: e.g. config reload).
        for (size_t i = 0; i < rp->provider_count; i++) {
            config_oidc_rp_provider_cleanup(&rp->providers[i]);
        }
        rp->provider_count = 0;

        for (size_t i = 0; i < n; i++) {
            json_t* pobj = json_array_get(providers, i);
            if (!pobj || !json_is_object(pobj)) continue;
            memset(&rp->providers[rp->provider_count], 0,
                   sizeof(rp->providers[0]));
            config_oidc_rp_provider_load_from_json(&rp->providers[rp->provider_count], pobj);
            rp->provider_count++;
        }
    }

    for (size_t i = 0; i < rp->provider_count; i++) {
        OIDCRPProviderConfig* p = &rp->providers[i];
        if (p->idp_tokens_store && !p->idp_tokens_key_set && !p->idp_tokens_key_rejected &&
            rp->store_encryption_key_set) {
            memcpy(p->idp_tokens_key, rp->store_encryption_key, 32);
            p->idp_tokens_key_set = true;
        }
        if (!oidc_rp_provider_idp_ok(p) || !oidc_rp_provider_post_login_ok(p)) {
            return false;
        }
    }

    return true;
}

bool oidc_rp_provider_post_login_ok(const OIDCRPProviderConfig* p) {
    bool script_set;

    if (!p) {
        return false;
    }
    script_set = p->post_login_script && p->post_login_script[0] != '\0';
    if (p->post_login_query_ref < 0) {
        log_this(SR_AUTH, "OIDC_RP PostLoginHook.QueryRef must be >= 0",
                 LOG_LEVEL_ERROR, 0);
        return false;
    }
    if (p->post_login_timeout_seconds < 1 || p->post_login_timeout_seconds > 30) {
        log_this(SR_AUTH, "OIDC_RP PostLoginHook.TimeoutSeconds must be 1..30",
                 LOG_LEVEL_ERROR, 0);
        return false;
    }
    if (!p->post_login_on_failure ||
        (strcmp(p->post_login_on_failure, "deny") != 0 &&
         strcmp(p->post_login_on_failure, "continue") != 0)) {
        log_this(SR_AUTH, "OIDC_RP PostLoginHook.OnFailure must be deny or continue",
                 LOG_LEVEL_ERROR, 0);
        return false;
    }
    if (p->post_login_query_ref > 0 && script_set) {
        log_this(SR_AUTH,
                 "OIDC_RP PostLoginHook QueryRef and Script are mutually exclusive",
                 LOG_LEVEL_ERROR, 0);
        return false;
    }
    return true;
}

bool oidc_rp_proxy_path_ok(const char* path) {
    const char* s;
    if (!path || path[0] != '/') return false;
    if (strstr(path, "..") || strstr(path, "://")) return false;
    for (s = path; *s != '\0'; s++) {
        if (*s == ' ' || *s == '\t' || *s == '\r' || *s == '\n') return false;
    }
    return true;
}

bool oidc_rp_provider_idp_ok(const OIDCRPProviderConfig* p) {
    if (!p) return false;
    if (p->idp_tokens_key_rejected || p->account_proxy_paths_rejected) {
        log_this(SR_AUTH, "OIDC_RP IdP token or account proxy config was rejected",
                 LOG_LEVEL_ERROR, 0);
        return false;
    }
    if (p->idp_refresh_skew_seconds < 0 || p->idp_refresh_skew_seconds > 3600) {
        log_this(SR_AUTH, "OIDC_RP IdpTokens.RefreshSkewSeconds must be 0..3600",
                 LOG_LEVEL_ERROR, 0);
        return false;
    }
    if (p->idp_refresh_lock_seconds < 5 || p->idp_refresh_lock_seconds > 120) {
        log_this(SR_AUTH, "OIDC_RP IdpTokens.RefreshLockSeconds must be 5..120",
                 LOG_LEVEL_ERROR, 0);
        return false;
    }
    if (p->account_proxy_max_response_bytes < 1024 ||
        p->account_proxy_max_response_bytes > 1048576) {
        log_this(SR_AUTH, "OIDC_RP AccountProxy.MaxResponseBytes must be 1024..1048576",
                 LOG_LEVEL_ERROR, 0);
        return false;
    }
    if (p->account_proxy_timeout_seconds < 1 || p->account_proxy_timeout_seconds > 30) {
        log_this(SR_AUTH, "OIDC_RP AccountProxy.TimeoutSeconds must be 1..30",
                 LOG_LEVEL_ERROR, 0);
        return false;
    }
    if (p->account_proxy_path && p->account_proxy_path[0] != '\0' &&
        !oidc_rp_proxy_path_ok(p->account_proxy_path)) {
        log_this(SR_AUTH, "OIDC_RP AccountProxy.Path must start with / and contain no ..",
                 LOG_LEVEL_ERROR, 0);
        return false;
    }
    if (p->account_proxy_enabled &&
        (!p->account_proxy_path || p->account_proxy_path[0] == '\0')) {
        log_this(SR_AUTH, "OIDC_RP AccountProxy.Path is required when Enabled",
                 LOG_LEVEL_ERROR, 0);
        return false;
    }
    if (p->backchannel_jti_ttl_seconds < 60 || p->backchannel_jti_ttl_seconds > 86400) {
        log_this(SR_AUTH, "OIDC_RP BackchannelLogout.JtiTtlSeconds must be 60..86400",
                 LOG_LEVEL_ERROR, 0);
        return false;
    }
    if (p->backchannel_max_clock_skew_seconds < 0 ||
        p->backchannel_max_clock_skew_seconds > 300) {
        log_this(SR_AUTH, "OIDC_RP BackchannelLogout.MaxClockSkewSeconds must be 0..300",
                 LOG_LEVEL_ERROR, 0);
        return false;
    }
    if (p->backchannel_logout_enabled && !oidc_rp_proxy_path_ok(p->backchannel_logout_path)) {
        log_this(SR_AUTH, "OIDC_RP BackchannelLogout.Path must start with / when Enabled",
                 LOG_LEVEL_ERROR, 0);
        return false;
    }
    return config_oidc_rp_guard_ok(p);
}

bool oidc_rp_idp_launch_ready(const OIDCRelyingPartyConfig* config) {
    size_t i;
    if (!config) return true;
    for (i = 0; i < config->provider_count && i < OIDC_RP_MAX_PROVIDERS; i++) {
        const OIDCRPProviderConfig* p = &config->providers[i];
        if (p->idp_tokens_store &&
            (!config->database || config->database[0] == '\0' || !p->idp_tokens_key_set)) {
            log_this(SR_AUTH, "OIDC IdP token store needs Database and a 32-byte key",
                     LOG_LEVEL_ERROR, 0);
            return false;
        }
        if (p->account_proxy_enabled &&
            (!p->idp_tokens_store || p->account_proxy_path_count == 0)) {
            log_this(SR_AUTH, "OIDC account proxy needs IdpTokens.Store and AllowedPaths",
                     LOG_LEVEL_ERROR, 0);
            return false;
        }
        if (p->backchannel_logout_enabled &&
            (!config->database || config->database[0] == '\0')) {
            log_this(SR_AUTH, "OIDC back-channel logout needs Database",
                     LOG_LEVEL_ERROR, 0);
            return false;
        }
    }
    return true;
}

void cleanup_oidc_rp_config(OIDCRelyingPartyConfig* config) {
    if (!config) return;

    for (size_t i = 0; i < config->provider_count; i++) {
        config_oidc_rp_provider_cleanup(&config->providers[i]);
    }
    config->provider_count = 0;

    free(config->database);
    config->database = NULL;
    free(config->store_backend);
    config->store_backend = NULL;
    explicit_bzero(config->store_encryption_key, sizeof(config->store_encryption_key));
    config->store_encryption_key_set = false;

    config->enabled = false;
    memset(config, 0, sizeof(*config));
}

void dump_oidc_rp_config(const OIDCRelyingPartyConfig* config) {
    if (!config) {
        DUMP_TEXT("", "Cannot dump NULL OIDC_RP config");
        return;
    }

    DUMP_BOOL("Enabled", config->enabled);
    DUMP_STRING("Database", config->database);
    DUMP_STRING("Store Backend", config->store_backend);
    DUMP_BOOL("Store Encryption Key Set", config->store_encryption_key_set);
    DUMP_SIZE("Provider Count", config->provider_count);

    for (size_t i = 0; i < config->provider_count; i++) {
        const OIDCRPProviderConfig* p = &config->providers[i];

        DUMP_TEXT("――", "Provider");
        DUMP_STRING("――――Name", p->name);
        DUMP_STRING("――――Label", p->label);
        DUMP_STRING("――――Issuer", p->issuer);
        DUMP_STRING("――――Client ID", p->client_id);
        DUMP_SECRET("――――Client Secret", p->client_secret);
        DUMP_STRING("――――Redirect URI", p->redirect_uri);
        DUMP_STRING("――――Scopes", p->scopes);
        DUMP_SECRET("――――System API Key", p->system_api_key);
        DUMP_BOOL("――――Verify SSL", p->verify_ssl);
        DUMP_STRING("――――Auth Method", oidc_rp_auth_method_name(p->auth_method));
        DUMP_INT("――――Discovery Cache Seconds", p->discovery_cache_seconds);
        DUMP_INT("――――JWKS Cache Seconds", p->jwks_cache_seconds);
        DUMP_INT("――――State TTL Seconds", p->state_ttl_seconds);
        DUMP_INT("――――Handoff TTL Seconds", p->handoff_ttl_seconds);
        DUMP_BOOL("――――Bind Handoff To IP", p->bind_handoff_to_ip);

        DUMP_TEXT("――――", "Allowed Algorithms");
        for (size_t j = 0; j < p->allowed_algorithm_count; j++) {
            DUMP_STRING("――――――Algorithm", p->allowed_algorithms[j]);
        }

        DUMP_TEXT("――――", "Account Linking");
        DUMP_STRING("――――――Strategy", oidc_rp_link_strategy_name(p->account_linking.strategy));
        DUMP_BOOL("――――――Require Email Verified", p->account_linking.require_email_verified);
        DUMP_BOOL("――――――Provisioning Enabled", p->account_linking.provision_defaults.enabled);
        DUMP_BOOL("――――――Provisioning Authorized", p->account_linking.provision_defaults.authorized);
        for (size_t j = 0; j < p->account_linking.provision_defaults.default_role_count; j++) {
            DUMP_STRING("――――――Default Role", p->account_linking.provision_defaults.default_role_names[j]);
        }
        for (size_t j = 0; j < p->account_linking.allowed_email_domain_count; j++) {
            DUMP_STRING("――――――Allowed Email Domain", p->account_linking.allowed_email_domains[j]);
        }

        DUMP_TEXT("――――", "Role Mapping");
        DUMP_STRING("――――――Source", oidc_rp_role_source_name(p->role_mapping.source));
        DUMP_STRING("――――――IdP Role Claim", p->role_mapping.idp_role_claim);
        DUMP_STRING("――――――IdP Role Prefix", p->role_mapping.idp_role_prefix);

        DUMP_TEXT("――――", "Post Login Hook");
        DUMP_INT("――――――Query Ref", p->post_login_query_ref);
        DUMP_STRING("――――――Script", p->post_login_script);
        DUMP_BOOL("――――――Require Email Verified", p->post_login_require_email_verified);
        DUMP_STRING("――――――On Failure", p->post_login_on_failure);
        DUMP_INT("――――――Timeout Seconds", p->post_login_timeout_seconds);

        DUMP_BOOL("――――IdP Tokens Store", p->idp_tokens_store);
        DUMP_BOOL("――――IdP Tokens Key Set", p->idp_tokens_key_set);
        DUMP_INT("――――Refresh Skew Seconds", p->idp_refresh_skew_seconds);
        DUMP_INT("――――Refresh Lock Seconds", p->idp_refresh_lock_seconds);
        DUMP_BOOL("――――Account Proxy", p->account_proxy_enabled);
        DUMP_STRING("――――Account Proxy Path", p->account_proxy_path);
        DUMP_INT("――――Account Proxy Max Bytes", p->account_proxy_max_response_bytes);
        DUMP_INT("――――Account Proxy Timeout", p->account_proxy_timeout_seconds);
        DUMP_BOOL("――――Backchannel Logout", p->backchannel_logout_enabled);
        DUMP_STRING("――――Backchannel Logout Path", p->backchannel_logout_path);
        DUMP_INT("――――Backchannel JTI TTL", p->backchannel_jti_ttl_seconds);
        DUMP_INT("――――Backchannel Clock Skew", p->backchannel_max_clock_skew_seconds);
        config_oidc_rp_guard_dump(p);
    }
}

int oidc_rp_store_key_nibble(char c) {
    if (c >= '0' && c <= '9') {
        return c - '0';
    }
    if (c >= 'a' && c <= 'f') {
        return c - 'a' + 10;
    }
    if (c >= 'A' && c <= 'F') {
        return c - 'A' + 10;
    }
    return -1;
}

bool oidc_rp_decode_store_key(const char* text, unsigned char out[32]) {
    size_t length;

    if (!text || !out) {
        return false;
    }
    length = strlen(text);
    if (length == 64) {
        bool hex = true;
        size_t i;

        for (i = 0; i < 64; i++) {
            if (oidc_rp_store_key_nibble(text[i]) < 0) {
                hex = false;
                break;
            }
        }
        if (hex) {
            for (i = 0; i < 32; i++) {
                int high = oidc_rp_store_key_nibble(text[i * 2u]);
                int low = oidc_rp_store_key_nibble(text[(i * 2u) + 1u]);
                out[i] = (unsigned char)((high << 4) | low);
            }
            return true;
        }
    }

    {
        size_t decoded_len = 0;
        unsigned char* decoded = utils_base64_decode(text, &decoded_len);
        if (!decoded || decoded_len != 32) {
            if (decoded) {
                explicit_bzero(decoded, decoded_len);
                free(decoded);
            }
            return false;
        }
        memcpy(out, decoded, 32);
        explicit_bzero(decoded, decoded_len);
        free(decoded);
        return true;
    }
}

bool oidc_rp_store_launch_ready(const OIDCRelyingPartyConfig* config) {
    if (!config || !config->store_backend || strcmp(config->store_backend, "database") != 0) {
        return true;
    }
    if (!config->database || config->database[0] == '\0' || !config->store_encryption_key_set) {
        return false;
    }
    return true;
}
