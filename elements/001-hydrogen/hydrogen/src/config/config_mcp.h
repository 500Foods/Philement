/*
 * MCP Configuration
 *
 * JSON section "MCP" (AppConfig letter T). Disabled by default. No tool
 * names live here — only listen surface and the protocol script name.
 */

#ifndef HYDROGEN_CONFIG_MCP_H
#define HYDROGEN_CONFIG_MCP_H

#include <src/globals.h>

#include <stddef.h>
#include <stdbool.h>

#include <jansson.h>

#include "config_forward.h"

#define MCP_MAX_ALLOWED_ORIGINS 32
#define MCP_MAX_REQUIRED_SCOPES 16
#define MCP_MAX_PROTOCOL_VERSIONS 4
#define MCP_FILES_INLINE_DEFAULT 524288
#define MCP_FILES_INLINE_MAX 1048576
#define MCP_ELICIT_URL_VERSION "2025-11-25"
#define MCP_FILES_EXTENSION_ID "io.modelcontextprotocol/files"

/* 100 MiB. Mcp.Server reads this through params._hydrogen.max_result_bytes.
 * A smaller MCP.MaxResultBytes lowers the cap. Zero means unset. */
#define MCP_MAX_RESULT_BYTES_DEFAULT (100 * 1024 * 1024)

/* Per-process caller table. 0 passed to mcp_limit_init selects the default. */
#define MCP_LIMITER_SLOTS_DEFAULT 32768
#define MCP_LIMITER_SLOTS_MIN 128
#define MCP_LIMITER_SLOTS_MAX 65536

typedef struct MCPConfig {
    bool Enabled;
    char *Interface;
    int Port;
    char *Path;
    char *Protocol;
    bool RequireJWT;
    bool AcceptHydrogenJWT;
    bool AcceptOidcIdP;
    bool AcceptOidcRp;
    char *Resource;
    char *RequiredScopes[MCP_MAX_REQUIRED_SCOPES];
    size_t RequiredScopeCount;
    char *Database;
    int MaxBodyBytes;
    int MaxResultBytes;
    int RequestTimeoutSeconds;
    int ThreadPoolSize;
    /* Per-pod MHD limits. MaxConnectionsPerIP counts the direct TCP peer. */
    int MaxConnections;
    int MaxConnectionsPerIP;
    int ConnectionTimeout; /* seconds of inactivity; 0 disables */
    char *AllowedOrigins[MCP_MAX_ALLOWED_ORIGINS];
    size_t AllowedOriginCount;
    int SessionIdleTimeoutSeconds;
    int MaxSessions;
    bool StatelessSessions;
    char *MetadataUrl;
    char *MetadataPath;
    char *ScopesSupported[MCP_MAX_REQUIRED_SCOPES];
    size_t ScopesSupportedCount;
    char *ChallengeScopes[MCP_MAX_REQUIRED_SCOPES];
    size_t ChallengeScopeCount;
    bool CorsEnabled;
    char *CorsAllowedOrigins[MCP_MAX_ALLOWED_ORIGINS];
    size_t CorsAllowedOriginCount;
    /* OAuth binding and per-pod connection limits. All inert unless set.
     * RequireAudience is derived after load when the JSON key is absent. */
    bool RequireAudience;
    int OidcAccountQueryRef;
    int ConnectionPolicyQueryRef;
    int ConnectionMaxInFlight;
    int ConnectionRatePerMinute;
    int ConnectionRateBurst;
    int LimiterSlots;
    char *ConnectionLimitScope;
    char *ConnectionReplaceUrl;
    bool ExemptPatFromClaims;
    bool OidcProvisionOnFirstUse;
    char *OidcProvider;
    bool OidcRequireEmailVerified;
    bool ConnectionPolicyAppliesToHydrogenJWT;
    /* 200 keeps today's JSON-RPC "Overloaded". 429 is Retry-After 1. */
    int OverloadStatus;
    /* Optional protocol and upload flags. Absent keys stay inert. */
    bool ProtocolVersionsPresent;
    char *ProtocolVersions[MCP_MAX_PROTOCOL_VERSIONS];
    size_t ProtocolVersionCount;
    bool ElicitationUrlEnabled;
    bool FilesEnabled;
    int FilesMaxInlineBytes;
    char *FilesUploadOrigin;
} MCPConfig;

bool load_mcp_config(json_t *root, AppConfig *config);
void dump_mcp_config(const MCPConfig *config);
void cleanup_mcp_config(MCPConfig *config);
void mcp_config_apply_defaults(MCPConfig *config);
bool mcp_config_http_url_ok(const char *url);
bool mcp_config_scope_token_ok(const char *value);
bool mcp_config_scope_list_ok(char *const *items, size_t count);
bool mcp_config_cors_origin_ok(const char *value);
bool mcp_config_cors_origin_list_ok(char *const *items, size_t count);
bool mcp_config_https_url_ok(const char *url);
bool mcp_config_limit_scope_ok(const char *value);
bool mcp_config_provider_named(const json_t *root, const char *name);
void mcp_config_uploads_defaults(MCPConfig *config);
bool mcp_config_uploads_load(json_t *root, MCPConfig *config);
bool mcp_config_uploads_take_versions(json_t *root, MCPConfig *config);
void mcp_config_uploads_dump(const MCPConfig *config);
void mcp_config_uploads_cleanup(MCPConfig *config);
bool mcp_config_protocol_version_known(const char *version);
bool mcp_config_upload_origin_ok(const char *origin);

#endif /* HYDROGEN_CONFIG_MCP_H */
