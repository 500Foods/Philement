#ifndef HYDROGEN_MCP_PRM_H
#define HYDROGEN_MCP_PRM_H

#include <src/config/config.h>
#include <src/config/config_mcp.h>

char *mcp_prm_build(const MCPConfig *cfg, const AppConfig *app);
size_t mcp_prm_authorization_server_count(const MCPConfig *cfg, const AppConfig *app);
void mcp_prm_warn_if_no_authorization_server(const MCPConfig *cfg, const AppConfig *app);

#endif
