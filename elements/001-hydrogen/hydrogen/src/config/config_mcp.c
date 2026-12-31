/*
 * MCP Configuration Implementation
 */

#include <src/hydrogen.h>

#include "config_mcp.h"
#include "config_utils.h"

void mcp_config_apply_defaults(MCPConfig *config) {
    if (!config) {
        return;
    }

    config->Enabled = false;
    config->Interface = strdup("127.0.0.1");
    config->Port = 3100;
    config->Path = strdup("/mcp");
    config->Protocol = NULL;
    config->RequireJWT = true;
    config->AcceptHydrogenJWT = true;
    config->AcceptOidcIdP = false;
    config->AcceptOidcRp = false;
    config->Resource = NULL;
    config->RequiredScopeCount = 0;
    config->Database = NULL;
    config->MaxBodyBytes = 1048576;
    config->MaxResultBytes = MCP_MAX_RESULT_BYTES_DEFAULT;
    config->RequestTimeoutSeconds = 30;
    config->ThreadPoolSize = 4;
    config->MaxConnections = 1000;
    config->MaxConnectionsPerIP = 1000;
    config->ConnectionTimeout = 300;
    config->AllowedOriginCount = 0;
    config->SessionIdleTimeoutSeconds = 900;
    config->MaxSessions = 256;
    config->StatelessSessions = false;
    config->MetadataUrl = NULL;
    config->MetadataPath = NULL;
    config->ScopesSupportedCount = 0;
    config->ChallengeScopeCount = 0;
    config->CorsEnabled = false;
    config->CorsAllowedOriginCount = 0;
    config->RequireAudience = false;
    config->OidcAccountQueryRef = 0;
    config->ConnectionPolicyQueryRef = 0;
    config->ConnectionMaxInFlight = 0;
    config->ConnectionRatePerMinute = 0;
    config->ConnectionRateBurst = 0;
    config->LimiterSlots = MCP_LIMITER_SLOTS_DEFAULT;
    config->ConnectionLimitScope = strdup("account_client");
    config->ConnectionReplaceUrl = strdup("");
    config->ExemptPatFromClaims = false;
    config->OidcProvisionOnFirstUse = false;
    config->OidcProvider = strdup("");
    config->OidcRequireEmailVerified = true;
    config->ConnectionPolicyAppliesToHydrogenJWT = false;
    config->OverloadStatus = 200;
    mcp_config_uploads_defaults(config);
}

bool mcp_config_http_url_ok(const char *url) {
    const char *p;

    if (!url || url[0] == '\0') {
        return true;
    }
    if (strncmp(url, "https://", 8) != 0 && strncmp(url, "http://", 7) != 0) {
        return false;
    }
    for (p = url; *p != '\0'; p++) {
        if (*p == ' ' || *p == '\t' || *p == '\n' || *p == '\r') {
            return false;
        }
    }
    return true;
}

bool mcp_config_scope_token_ok(const char *value) {
    const char *p;

    if (!value || value[0] == '\0') {
        return false;
    }
    for (p = value; *p != '\0'; p++) {
        if (*p == ' ' || *p == '\t' || *p == '\n' || *p == '\r') {
            return false;
        }
    }
    return true;
}

bool mcp_config_scope_list_ok(char *const *items, size_t count) {
    size_t i;

    if (count > MCP_MAX_REQUIRED_SCOPES) {
        return false;
    }
    for (i = 0; i < count; i++) {
        if (!items || !mcp_config_scope_token_ok(items[i])) {
            return false;
        }
    }
    return true;
}

bool mcp_config_cors_origin_ok(const char *value) {
    const char *host;
    const char *colon;
    const char *p;
    unsigned int port;

    if (!value || value[0] == '\0') {
        return false;
    }
    if (strcmp(value, "*") == 0) {
        return true;
    }
    if (strncmp(value, "https://", 8) != 0) {
        return false;
    }
    host = value + 8;
    if (host[0] == '\0' || host[0] == ':' || host[0] == '/') {
        return false;
    }
    for (p = host; *p != '\0'; p++) {
        if (*p == ' ' || *p == '\t' || *p == '\n' || *p == '\r' || *p == '/') {
            return false;
        }
    }
    colon = strchr(host, ':');
    if (!colon) {
        return true;
    }
    if (strchr(colon + 1, ':') != NULL || colon[1] == '\0') {
        return false;
    }
    port = 0;
    for (p = colon + 1; *p != '\0'; p++) {
        if (*p < '0' || *p > '9') {
            return false;
        }
        port = (port * 10u) + (unsigned int)(*p - '0');
        if (port > 65535u) {
            return false;
        }
    }
    return port >= 1u;
}

bool mcp_config_cors_origin_list_ok(char *const *items, size_t count) {
    size_t i;

    if (count > MCP_MAX_ALLOWED_ORIGINS) {
        return false;
    }
    for (i = 0; i < count; i++) {
        if (!items || !mcp_config_cors_origin_ok(items[i])) {
            return false;
        }
    }
    return true;
}

bool mcp_config_https_url_ok(const char *url) {
    const char *host;
    const char *p;

    if (!url || url[0] == '\0') {
        return true;
    }
    if (strncmp(url, "https://", 8) != 0) {
        return false;
    }
    host = url + 8;
    if (host[0] == '\0' || host[0] == '/' || host[0] == '?' || host[0] == '#') {
        return false;
    }
    for (p = host; *p != '\0'; p++) {
        if (*p == ' ' || *p == '\t' || *p == '\n' || *p == '\r') {
            return false;
        }
    }
    return true;
}

bool mcp_config_limit_scope_ok(const char *value) {
    if (!value) {
        return false;
    }
    return strcmp(value, "account_client") == 0 || strcmp(value, "account") == 0;
}

bool mcp_config_provider_named(const json_t *root, const char *name) {
    const json_t *section;
    const json_t *providers;
    size_t i;

    if (!name || name[0] == '\0') {
        return true;
    }
    if (!json_is_object(root)) {
        return false;
    }
    section = json_object_get(root, "OIDC_RP");
    if (!json_is_object(section)) {
        return false;
    }
    providers = json_object_get(section, "Providers");
    if (!json_is_array(providers)) {
        return false;
    }
    for (i = 0; i < json_array_size(providers); i++) {
        const json_t *item = json_array_get(providers, i);
        const json_t *named = json_is_object(item) ? json_object_get(item, "Name") : NULL;

        if (json_is_string(named) && json_string_value(named) &&
            strcmp(json_string_value(named), name) == 0) {
            return true;
        }
    }
    return false;
}

bool load_mcp_config(json_t *root, AppConfig *config) {
    bool success = true;
    MCPConfig *mcp;

    if (!config) {
        return false;
    }

    mcp = &config->mcp;
    cleanup_mcp_config(mcp);
    mcp_config_apply_defaults(mcp);

    success = PROCESS_SECTION(root, "MCP");
    success = success && PROCESS_BOOL(root, mcp, Enabled, "MCP.Enabled", "MCP");
    success = success && PROCESS_STRING(root, mcp, Interface, "MCP.Interface", "MCP");
    success = success && PROCESS_INT(root, mcp, Port, "MCP.Port", "MCP");
    success = success && PROCESS_STRING(root, mcp, Path, "MCP.Path", "MCP");
    success = success && PROCESS_STRING(root, mcp, Protocol, "MCP.Protocol", "MCP");
    success = success && PROCESS_BOOL(root, mcp, RequireJWT, "MCP.RequireJWT", "MCP");
    success = success && PROCESS_BOOL(root, mcp, AcceptHydrogenJWT, "MCP.AcceptHydrogenJWT", "MCP");
    success = success && PROCESS_BOOL(root, mcp, AcceptOidcIdP, "MCP.AcceptOidcIdP", "MCP");
    success = success && PROCESS_BOOL(root, mcp, AcceptOidcRp, "MCP.AcceptOidcRp", "MCP");
    success = success && PROCESS_STRING(root, mcp, Resource, "MCP.Resource", "MCP");
    success = success && process_string_array_config(root,
        (ConfigStringArray){
            .array = mcp->RequiredScopes,
            .count = &mcp->RequiredScopeCount,
            .capacity = MCP_MAX_REQUIRED_SCOPES
        }, "MCP.RequiredScopes", "MCP");
    success = success && PROCESS_STRING(root, mcp, Database, "MCP.Database", "MCP");
    success = success && PROCESS_INT(root, mcp, MaxBodyBytes, "MCP.MaxBodyBytes", "MCP");
    success = success && PROCESS_INT(root, mcp, MaxResultBytes, "MCP.MaxResultBytes", "MCP");
    success = success && PROCESS_INT(root, mcp, RequestTimeoutSeconds, "MCP.RequestTimeoutSeconds", "MCP");
    success = success && PROCESS_INT(root, mcp, ThreadPoolSize, "MCP.ThreadPoolSize", "MCP");
    {
        const char *keys[] = { "MaxConnections", "MaxConnectionsPerIP", "ConnectionTimeout" };
        json_t *mcp_section = json_is_object(root) ? json_object_get(root, "MCP") : NULL;
        size_t i;

        for (i = 0; success && json_is_object(mcp_section) && i < sizeof(keys) / sizeof(keys[0]); i++) {
            json_t *value = json_object_get(mcp_section, keys[i]);

            if (!value) {
                continue;
            }
            if (!json_is_integer(value)) {
                log_this(SR_CONFIG, "MCP.%s must be a non-negative integer in range", LOG_LEVEL_ERROR, 1, keys[i]);
                success = false;
                break;
            }
            json_int_t number = json_integer_value(value);
            if (number < 0 || number > MAX_CONNECTIONS) {
                log_this(SR_CONFIG, "MCP.%s must be a non-negative integer in range", LOG_LEVEL_ERROR, 1, keys[i]);
                success = false;
                break;
            }
        }
    }
    success = success && PROCESS_INT(root, mcp, MaxConnections, "MCP.MaxConnections", "MCP");
    success = success && PROCESS_INT(root, mcp, MaxConnectionsPerIP, "MCP.MaxConnectionsPerIP", "MCP");
    success = success && PROCESS_INT(root, mcp, ConnectionTimeout, "MCP.ConnectionTimeout", "MCP");
    success = success && process_string_array_config(root,
        (ConfigStringArray){
            .array = mcp->AllowedOrigins,
            .count = &mcp->AllowedOriginCount,
            .capacity = MCP_MAX_ALLOWED_ORIGINS
        }, "MCP.AllowedOrigins", "MCP");
    success = success && PROCESS_INT(root, mcp, SessionIdleTimeoutSeconds, "MCP.SessionIdleTimeoutSeconds", "MCP");
    success = success && PROCESS_INT(root, mcp, MaxSessions, "MCP.MaxSessions", "MCP");
    success = success && PROCESS_BOOL(root, mcp, StatelessSessions, "MCP.StatelessSessions", "MCP");
    success = success && PROCESS_STRING(root, mcp, MetadataUrl, "MCP.MetadataUrl", "MCP");
    success = success && PROCESS_STRING(root, mcp, MetadataPath, "MCP.MetadataPath", "MCP");
    success = success && process_string_array_config(root,
        (ConfigStringArray){
            .array = mcp->ScopesSupported,
            .count = &mcp->ScopesSupportedCount,
            .capacity = MCP_MAX_REQUIRED_SCOPES
        }, "MCP.ScopesSupported", "MCP");
    success = success && process_string_array_config(root,
        (ConfigStringArray){
            .array = mcp->ChallengeScopes,
            .count = &mcp->ChallengeScopeCount,
            .capacity = MCP_MAX_REQUIRED_SCOPES
        }, "MCP.ChallengeScopes", "MCP");
    success = success && PROCESS_BOOL(root, mcp, CorsEnabled, "MCP.CorsEnabled", "MCP");
    success = success && process_string_array_config(root,
        (ConfigStringArray){
            .array = mcp->CorsAllowedOrigins,
            .count = &mcp->CorsAllowedOriginCount,
            .capacity = MCP_MAX_ALLOWED_ORIGINS
        }, "MCP.CorsAllowedOrigins", "MCP");
    success = success && PROCESS_BOOL(root, mcp, RequireAudience, "MCP.RequireAudience", "MCP");
    success = success && PROCESS_INT(root, mcp, OidcAccountQueryRef, "MCP.OidcAccountQueryRef", "MCP");
    success = success && PROCESS_INT(root, mcp, ConnectionPolicyQueryRef, "MCP.ConnectionPolicyQueryRef", "MCP");
    success = success && PROCESS_INT(root, mcp, ConnectionMaxInFlight, "MCP.ConnectionMaxInFlight", "MCP");
    success = success && PROCESS_INT(root, mcp, ConnectionRatePerMinute, "MCP.ConnectionRatePerMinute", "MCP");
    success = success && PROCESS_INT(root, mcp, ConnectionRateBurst, "MCP.ConnectionRateBurst", "MCP");
    success = success && PROCESS_STRING(root, mcp, ConnectionLimitScope, "MCP.ConnectionLimitScope", "MCP");
    success = success && PROCESS_STRING(root, mcp, ConnectionReplaceUrl, "MCP.ConnectionReplaceUrl", "MCP");
    success = success && PROCESS_BOOL(root, mcp, ExemptPatFromClaims, "MCP.ExemptPatFromClaims", "MCP");
    success = success && PROCESS_BOOL(root, mcp, OidcProvisionOnFirstUse, "MCP.OidcProvisionOnFirstUse", "MCP");
    success = success && PROCESS_STRING(root, mcp, OidcProvider, "MCP.OidcProvider", "MCP");
    success = success && PROCESS_BOOL(root, mcp, OidcRequireEmailVerified, "MCP.OidcRequireEmailVerified", "MCP");
    success = success && PROCESS_BOOL(root, mcp, ConnectionPolicyAppliesToHydrogenJWT,
                                      "MCP.ConnectionPolicyAppliesToHydrogenJWT", "MCP");
    success = success && PROCESS_INT(root, mcp, OverloadStatus, "MCP.OverloadStatus", "MCP");
    success = success && config_process_bounded_int(root, "MCP", "LimiterSlots",
                                                    MCP_LIMITER_SLOTS_MIN, MCP_LIMITER_SLOTS_MAX,
                                                    &mcp->LimiterSlots);

    if (success) {
        json_t *section = json_is_object(root) ? json_object_get(root, "MCP") : NULL;
        json_t *flag = json_is_object(section) ? json_object_get(section, "RequireAudience") : NULL;

        if (!json_is_boolean(flag)) {
            bool oidc_on = mcp->AcceptOidcIdP || mcp->AcceptOidcRp;
            bool resource_set = mcp->Resource && mcp->Resource[0] != '\0';

            mcp->RequireAudience = oidc_on && resource_set;
        }
    }

    if (success && (mcp->Port < 1 || mcp->Port > 65535)) {
        log_this(SR_CONFIG, "MCP.Port must be 1–65535 (got %d)", LOG_LEVEL_ERROR, 1, mcp->Port);
        success = false;
    }
    if (success && !mcp_config_http_url_ok(mcp->MetadataUrl)) {
        log_this(SR_CONFIG, "MCP.MetadataUrl must start with http:// or https:// and contain no whitespace",
                 LOG_LEVEL_ERROR, 0);
        success = false;
    }
    if (success && mcp->MetadataPath && mcp->MetadataPath[0] != '\0' && mcp->MetadataPath[0] != '/') {
        log_this(SR_CONFIG, "MCP.MetadataPath must start with /", LOG_LEVEL_ERROR, 0);
        success = false;
    }
    if (success && !mcp_config_scope_list_ok(mcp->ScopesSupported, mcp->ScopesSupportedCount)) {
        log_this(SR_CONFIG, "MCP.ScopesSupported entries must be non-empty and contain no whitespace",
                 LOG_LEVEL_ERROR, 0);
        success = false;
    }
    if (success && !mcp_config_scope_list_ok(mcp->ChallengeScopes, mcp->ChallengeScopeCount)) {
        log_this(SR_CONFIG, "MCP.ChallengeScopes entries must be non-empty and contain no whitespace",
                 LOG_LEVEL_ERROR, 0);
        success = false;
    }
    if (success && !mcp_config_cors_origin_list_ok(mcp->CorsAllowedOrigins, mcp->CorsAllowedOriginCount)) {
        log_this(SR_CONFIG, "MCP.CorsAllowedOrigins entries must be * or an https origin",
                 LOG_LEVEL_ERROR, 0);
        success = false;
    }
    if (success && mcp->OidcAccountQueryRef < 0) {
        log_this(SR_CONFIG, "MCP.OidcAccountQueryRef must be >= 0 (got %d)", LOG_LEVEL_ERROR, 1,
                 mcp->OidcAccountQueryRef);
        success = false;
    }
    if (success && mcp->ConnectionPolicyQueryRef < 0) {
        log_this(SR_CONFIG, "MCP.ConnectionPolicyQueryRef must be >= 0 (got %d)", LOG_LEVEL_ERROR, 1,
                 mcp->ConnectionPolicyQueryRef);
        success = false;
    }
    if (success && (mcp->ConnectionMaxInFlight < 0 || mcp->ConnectionMaxInFlight > 64)) {
        log_this(SR_CONFIG, "MCP.ConnectionMaxInFlight must be 0–64 (got %d)", LOG_LEVEL_ERROR, 1,
                 mcp->ConnectionMaxInFlight);
        success = false;
    }
    if (success && (mcp->ConnectionRatePerMinute < 0 || mcp->ConnectionRatePerMinute > 10000)) {
        log_this(SR_CONFIG, "MCP.ConnectionRatePerMinute must be 0–10000 (got %d)", LOG_LEVEL_ERROR, 1,
                 mcp->ConnectionRatePerMinute);
        success = false;
    }
    if (success && (mcp->ConnectionRateBurst < 0 || mcp->ConnectionRateBurst > 10000)) {
        log_this(SR_CONFIG, "MCP.ConnectionRateBurst must be 0–10000 (got %d)", LOG_LEVEL_ERROR, 1,
                 mcp->ConnectionRateBurst);
        success = false;
    }
    if (success && !mcp_config_limit_scope_ok(mcp->ConnectionLimitScope)) {
        log_this(SR_CONFIG, "MCP.ConnectionLimitScope must be account_client or account",
                 LOG_LEVEL_ERROR, 0);
        success = false;
    }
    if (success && !mcp_config_https_url_ok(mcp->ConnectionReplaceUrl)) {
        log_this(SR_CONFIG, "MCP.ConnectionReplaceUrl must be empty or an https URL with a host",
                 LOG_LEVEL_ERROR, 0);
        success = false;
    }
    if (success &&
        (mcp->OidcAccountQueryRef > 0 || mcp->ConnectionPolicyQueryRef > 0 ||
         mcp->OidcProvisionOnFirstUse) &&
        (!mcp->Database || mcp->Database[0] == '\0')) {
        log_this(SR_CONFIG, "MCP.Database is required when OAuth binding or connection policy is set",
                 LOG_LEVEL_ERROR, 0);
        success = false;
    }
    if (success && mcp->OidcProvisionOnFirstUse && !mcp->AcceptOidcRp) {
        log_this(SR_CONFIG, "MCP.OidcProvisionOnFirstUse requires MCP.AcceptOidcRp",
                 LOG_LEVEL_ERROR, 0);
        success = false;
    }
    if (success && mcp->OidcProvisionOnFirstUse &&
        mcp->OidcProvider && mcp->OidcProvider[0] != '\0' &&
        !mcp_config_provider_named(root, mcp->OidcProvider)) {
        log_this(SR_CONFIG, "MCP.OidcProvider must name an OIDC_RP provider",
                 LOG_LEVEL_ERROR, 0);
        success = false;
    }
    if (success && mcp->OverloadStatus != 200 && mcp->OverloadStatus != 429) {
        log_this(SR_CONFIG, "MCP.OverloadStatus must be 200 or 429 (got %d)", LOG_LEVEL_ERROR, 1,
                 mcp->OverloadStatus);
        success = false;
    }
    if (success && (mcp->MaxConnections < MIN_CONNECTIONS || mcp->MaxConnections > MAX_CONNECTIONS)) {
        log_this(SR_CONFIG, "MCP.MaxConnections must be between %d and %d (got %d)", LOG_LEVEL_ERROR, 3,
                 MIN_CONNECTIONS, MAX_CONNECTIONS, mcp->MaxConnections);
        success = false;
    }
    if (success && (mcp->MaxConnectionsPerIP < MIN_CONNECTIONS_PER_IP ||
                    mcp->MaxConnectionsPerIP > MAX_CONNECTIONS_PER_IP)) {
        log_this(SR_CONFIG, "MCP.MaxConnectionsPerIP must be between %d and %d (got %d)", LOG_LEVEL_ERROR, 3,
                 MIN_CONNECTIONS_PER_IP, MAX_CONNECTIONS_PER_IP, mcp->MaxConnectionsPerIP);
        success = false;
    }
    if (success && (mcp->ConnectionTimeout < 0 || mcp->ConnectionTimeout > MAX_CONNECTION_TIMEOUT)) {
        log_this(SR_CONFIG, "MCP.ConnectionTimeout must be between 0 and %d seconds (got %d)", LOG_LEVEL_ERROR, 2,
                 MAX_CONNECTION_TIMEOUT, mcp->ConnectionTimeout);
        success = false;
    }
    if (success && !mcp_config_uploads_load(root, mcp)) {
        success = false;
    }

    if (success) {
        log_this(SR_CONFIG, "― MCP configuration loaded successfully", LOG_LEVEL_DEBUG, 0);
    }

    return success;
}

void dump_mcp_config(const MCPConfig *config) {
    if (!config) {
        return;
    }

    log_this(SR_CONFIG_CURRENT, "MCP Configuration:", LOG_LEVEL_DEBUG, 0);
    log_this(SR_CONFIG_CURRENT, "  Enabled: %s", LOG_LEVEL_DEBUG, 1, config->Enabled ? "true" : "false");
    log_this(SR_CONFIG_CURRENT, "  Interface: %s", LOG_LEVEL_DEBUG, 1,
             config->Interface ? config->Interface : "(null)");
    log_this(SR_CONFIG_CURRENT, "  Port: %d", LOG_LEVEL_DEBUG, 1, config->Port);
    log_this(SR_CONFIG_CURRENT, "  Path: %s", LOG_LEVEL_DEBUG, 1, config->Path ? config->Path : "(null)");
    log_this(SR_CONFIG_CURRENT, "  Protocol: %s", LOG_LEVEL_DEBUG, 1,
             config->Protocol ? config->Protocol : "(null)");
    log_this(SR_CONFIG_CURRENT, "  RequireJWT: %s", LOG_LEVEL_DEBUG, 1, config->RequireJWT ? "true" : "false");
    log_this(SR_CONFIG_CURRENT, "  AcceptHydrogenJWT: %s", LOG_LEVEL_DEBUG, 1,
             config->AcceptHydrogenJWT ? "true" : "false");
    log_this(SR_CONFIG_CURRENT, "  AcceptOidcIdP: %s", LOG_LEVEL_DEBUG, 1,
             config->AcceptOidcIdP ? "true" : "false");
    log_this(SR_CONFIG_CURRENT, "  AcceptOidcRp: %s", LOG_LEVEL_DEBUG, 1,
             config->AcceptOidcRp ? "true" : "false");
    log_this(SR_CONFIG_CURRENT, "  Resource: %s", LOG_LEVEL_DEBUG, 1,
             config->Resource ? config->Resource : "(null)");
    log_this(SR_CONFIG_CURRENT, "  Database: %s", LOG_LEVEL_DEBUG, 1,
             config->Database ? config->Database : "(null)");
    log_this(SR_CONFIG_CURRENT, "  MaxBodyBytes: %d", LOG_LEVEL_DEBUG, 1, config->MaxBodyBytes);
    log_this(SR_CONFIG_CURRENT, "  MaxResultBytes: %d", LOG_LEVEL_DEBUG, 1, config->MaxResultBytes);
    log_this(SR_CONFIG_CURRENT, "  RequestTimeoutSeconds: %d", LOG_LEVEL_DEBUG, 1, config->RequestTimeoutSeconds);
    log_this(SR_CONFIG_CURRENT, "  ThreadPoolSize: %d", LOG_LEVEL_DEBUG, 1, config->ThreadPoolSize);
    log_this(SR_CONFIG_CURRENT, "  MaxConnections: %d", LOG_LEVEL_DEBUG, 1, config->MaxConnections);
    log_this(SR_CONFIG_CURRENT, "  MaxConnectionsPerIP: %d", LOG_LEVEL_DEBUG, 1, config->MaxConnectionsPerIP);
    log_this(SR_CONFIG_CURRENT, "  ConnectionTimeout: %d", LOG_LEVEL_DEBUG, 1, config->ConnectionTimeout);
    log_this(SR_CONFIG_CURRENT, "  AllowedOriginCount: %zu", LOG_LEVEL_DEBUG, 1, config->AllowedOriginCount);
    log_this(SR_CONFIG_CURRENT, "  RequiredScopeCount: %zu", LOG_LEVEL_DEBUG, 1, config->RequiredScopeCount);
    log_this(SR_CONFIG_CURRENT, "  SessionIdleTimeoutSeconds: %d", LOG_LEVEL_DEBUG, 1,
             config->SessionIdleTimeoutSeconds);
    log_this(SR_CONFIG_CURRENT, "  MaxSessions: %d", LOG_LEVEL_DEBUG, 1, config->MaxSessions);
    log_this(SR_CONFIG_CURRENT, "  StatelessSessions: %s", LOG_LEVEL_DEBUG, 1,
             config->StatelessSessions ? "true" : "false");
    log_this(SR_CONFIG_CURRENT, "  MetadataUrl: %s", LOG_LEVEL_DEBUG, 1,
             config->MetadataUrl ? config->MetadataUrl : "(null)");
    log_this(SR_CONFIG_CURRENT, "  MetadataPath: %s", LOG_LEVEL_DEBUG, 1,
             config->MetadataPath ? config->MetadataPath : "(null)");
    log_this(SR_CONFIG_CURRENT, "  ScopesSupportedCount: %zu", LOG_LEVEL_DEBUG, 1, config->ScopesSupportedCount);
    log_this(SR_CONFIG_CURRENT, "  ChallengeScopeCount: %zu", LOG_LEVEL_DEBUG, 1, config->ChallengeScopeCount);
    log_this(SR_CONFIG_CURRENT, "  CorsEnabled: %s", LOG_LEVEL_DEBUG, 1,
             config->CorsEnabled ? "true" : "false");
    log_this(SR_CONFIG_CURRENT, "  CorsAllowedOriginCount: %zu", LOG_LEVEL_DEBUG, 1,
             config->CorsAllowedOriginCount);
    log_this(SR_CONFIG_CURRENT, "  RequireAudience: %s", LOG_LEVEL_DEBUG, 1,
             config->RequireAudience ? "true" : "false");
    log_this(SR_CONFIG_CURRENT, "  OidcAccountQueryRef: %d", LOG_LEVEL_DEBUG, 1, config->OidcAccountQueryRef);
    log_this(SR_CONFIG_CURRENT, "  ConnectionPolicyQueryRef: %d", LOG_LEVEL_DEBUG, 1,
             config->ConnectionPolicyQueryRef);
    log_this(SR_CONFIG_CURRENT, "  ConnectionMaxInFlight: %d", LOG_LEVEL_DEBUG, 1, config->ConnectionMaxInFlight);
    log_this(SR_CONFIG_CURRENT, "  ConnectionRatePerMinute: %d", LOG_LEVEL_DEBUG, 1,
             config->ConnectionRatePerMinute);
    log_this(SR_CONFIG_CURRENT, "  ConnectionRateBurst: %d", LOG_LEVEL_DEBUG, 1, config->ConnectionRateBurst);
    log_this(SR_CONFIG_CURRENT, "  LimiterSlots: %d", LOG_LEVEL_DEBUG, 1, config->LimiterSlots);
    log_this(SR_CONFIG_CURRENT, "  ConnectionLimitScope: %s", LOG_LEVEL_DEBUG, 1,
             config->ConnectionLimitScope ? config->ConnectionLimitScope : "(null)");
    log_this(SR_CONFIG_CURRENT, "  ConnectionReplaceUrl: %s", LOG_LEVEL_DEBUG, 1,
             config->ConnectionReplaceUrl ? config->ConnectionReplaceUrl : "(null)");
    log_this(SR_CONFIG_CURRENT, "  ExemptPatFromClaims: %s", LOG_LEVEL_DEBUG, 1,
             config->ExemptPatFromClaims ? "true" : "false");
    log_this(SR_CONFIG_CURRENT, "  OidcProvisionOnFirstUse: %s", LOG_LEVEL_DEBUG, 1,
             config->OidcProvisionOnFirstUse ? "true" : "false");
    log_this(SR_CONFIG_CURRENT, "  OidcProvider: %s", LOG_LEVEL_DEBUG, 1,
             config->OidcProvider ? config->OidcProvider : "(null)");
    log_this(SR_CONFIG_CURRENT, "  OidcRequireEmailVerified: %s", LOG_LEVEL_DEBUG, 1,
             config->OidcRequireEmailVerified ? "true" : "false");
    log_this(SR_CONFIG_CURRENT, "  ConnectionPolicyAppliesToHydrogenJWT: %s", LOG_LEVEL_DEBUG, 1,
             config->ConnectionPolicyAppliesToHydrogenJWT ? "true" : "false");
    log_this(SR_CONFIG_CURRENT, "  OverloadStatus: %d", LOG_LEVEL_DEBUG, 1, config->OverloadStatus);
    mcp_config_uploads_dump(config);
}

void cleanup_mcp_config(MCPConfig *config) {
    size_t i;

    if (!config) {
        return;
    }

    mcp_config_uploads_cleanup(config);
    free(config->Interface);
    free(config->Path);
    free(config->Protocol);
    free(config->Resource);
    free(config->Database);
    for (i = 0; i < config->AllowedOriginCount && i < MCP_MAX_ALLOWED_ORIGINS; i++) {
        free(config->AllowedOrigins[i]);
        config->AllowedOrigins[i] = NULL;
    }
    for (i = 0; i < config->RequiredScopeCount && i < MCP_MAX_REQUIRED_SCOPES; i++) {
        free(config->RequiredScopes[i]);
        config->RequiredScopes[i] = NULL;
    }
    free(config->MetadataUrl);
    free(config->MetadataPath);
    for (i = 0; i < config->ScopesSupportedCount && i < MCP_MAX_REQUIRED_SCOPES; i++) {
        free(config->ScopesSupported[i]);
        config->ScopesSupported[i] = NULL;
    }
    for (i = 0; i < config->ChallengeScopeCount && i < MCP_MAX_REQUIRED_SCOPES; i++) {
        free(config->ChallengeScopes[i]);
        config->ChallengeScopes[i] = NULL;
    }
    for (i = 0; i < config->CorsAllowedOriginCount && i < MCP_MAX_ALLOWED_ORIGINS; i++) {
        free(config->CorsAllowedOrigins[i]);
        config->CorsAllowedOrigins[i] = NULL;
    }
    free(config->ConnectionLimitScope);
    free(config->ConnectionReplaceUrl);
    free(config->OidcProvider);

    memset(config, 0, sizeof(MCPConfig));
}
