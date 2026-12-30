#ifndef HYDROGEN_MCP_BIND_H
#define HYDROGEN_MCP_BIND_H

#include <stdbool.h>

#include <src/api/auth/auth_service.h>
#include <src/api/auth/oidc_rp/oidc_rp_idtoken.h>
#include <src/config/config_oidc_rp.h>
#include <src/mcp/mcp_auth.h>

bool mcp_bind_wanted(const MCPConfig *cfg, const AppConfig *app);
bool mcp_bind_reason_ok(const char *reason);
bool mcp_bind_deny(McpAuthResult *out, McpAuthRejectReason reason, const char *deny_reason);
OidcRpIdTokenClaims *mcp_bind_profile(const OIDCTokenClaims *tok);
const OIDCRPProviderConfig *mcp_bind_provider(const AppConfig *app, const MCPConfig *cfg,
                                              const char *iss);
bool mcp_bind_account_query(const MCPConfig *cfg, const OidcRpIdTokenClaims *profile,
                            const char *provider_name, McpAuthResult *out);
bool mcp_bind_link(const MCPConfig *cfg, const OIDCRPProviderConfig *provider,
                   const OidcRpIdTokenClaims *profile, McpAuthResult *out,
                   account_info_t **account_out);
bool mcp_bind_session(const MCPConfig *cfg, const OIDCRPProviderConfig *provider,
                      const OidcRpIdTokenClaims *profile, const account_info_t *account,
                      McpAuthResult *out);
bool mcp_bind_oidc(const MCPConfig *cfg, const AppConfig *app, const OIDCTokenClaims *tok,
                   McpAuthResult *out);
bool mcp_bind_run_policy(const MCPConfig *cfg, McpAuthResult *out, const char *token_kind);
char *mcp_auth_denied_body(const MCPConfig *cfg, const McpAuthResult *auth);
const json_t *mcp_bind_field(const json_t *row, const char *lower, const char *upper);
char *mcp_bind_copy_field(const json_t *obj, const char *key);
json_t *mcp_bind_row(const char *data_json, bool *empty);
bool mcp_bind_take_client(McpAuthResult *out, const OIDCTokenClaims *tok);
char *mcp_bind_session_json(const McpAuthResult *out);

#endif
