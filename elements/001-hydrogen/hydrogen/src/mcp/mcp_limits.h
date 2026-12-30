#ifndef HYDROGEN_MCP_LIMITS_H
#define HYDROGEN_MCP_LIMITS_H

#include <stdbool.h>

#include <src/mcp/mcp_auth.h>

/* Per-pod token bucket and in-flight cap. Not shared across processes. */
void mcp_limit_reset(void);
bool mcp_limit_applies(const MCPConfig *cfg, const McpAuthResult *auth);
bool mcp_limit_reserve(const MCPConfig *cfg, McpAuthResult *auth,
                       int *retry_after, const char **reason_out);
void mcp_limit_release(McpAuthResult *auth);
char *mcp_limit_rate_body(const char *reason, int retry_after);
const char *mcp_limit_kind(const McpAuthResult *auth);
long long mcp_limit_now_ms(void);
int mcp_limit_slot(int user_id, const char *kind, const char *client, bool create);

#endif
