#ifndef HYDROGEN_MCP_RPC_H
#define HYDROGEN_MCP_RPC_H

#include <stdbool.h>
#include <stddef.h>
#include <time.h>

#include <jansson.h>

#define MCP_RPC_PARSE_ERROR -32700
#define MCP_RPC_INVALID_REQUEST -32600
#define MCP_RPC_SESSION_LIMIT -32001
#define MCP_RPC_OVERLOAD -32000
#define MCP_RPC_INTERNAL_ERROR -32603
#define MCP_DEFAULT_PROTOCOL_VERSION "2025-03-26"
#define MCP_URL_ELICITATION_REQUIRED -32042
#define MCP_UPLOAD_URL_MAX 832

typedef enum {
    MCP_RPC_OK = 0,
    MCP_RPC_ERR_PARSE,
    MCP_RPC_ERR_INVALID,
    MCP_RPC_ERR_OVERSIZE
} McpRpcStatus;

typedef struct McpRpcEnvelope {
    json_t *root;
    json_t *id;
    json_t *params;
    char *method;
    char *protocol_version;
    bool is_notification;
} McpRpcEnvelope;

void mcp_rpc_envelope_cleanup(McpRpcEnvelope *env);
McpRpcStatus mcp_rpc_parse(const char *body, size_t body_len, int max_body_bytes,
                           const char *protocol_version_header, McpRpcEnvelope *out);
char *mcp_rpc_make_error(const json_t *id, int code, const char *message);
bool mcp_rpc_is_initialize(const McpRpcEnvelope *env);
const char *mcp_rpc_status_message(McpRpcStatus status);
int mcp_rpc_status_code(McpRpcStatus status);

/* Signed-upload and URL-elicitation adaptation. Bodies are in mcp_uploads.c.
 * Both features stay off unless MCP config turns them on. */
struct BlobStoreConfig;
struct MCPConfig;

typedef struct McpUploadTargetIn {
    const char *file_id;
    const char *content_type;
    const char *sha256;
    int max_bytes;
    int ttl_seconds;
    int single_use;
    const struct BlobStoreConfig *store;
    const char *database;
    int cell;
} McpUploadTargetIn;

typedef struct McpUploadTargetOut {
    char file_id[129];
    char url[MCP_UPLOAD_URL_MAX];
    char path[640];
    char method[8];
    char content_type[128];
    char credentials[8];
    char expires_at[32];
    int max_bytes;
} McpUploadTargetOut;

const char *mcp_rpc_negotiate(const struct MCPConfig *cfg, const char *requested);
bool mcp_rpc_client_elicitation_url(const json_t *params);
bool mcp_rpc_client_files_upload(const json_t *params);
bool mcp_rpc_elicit_message_ok(const char *text);
bool mcp_rpc_elicit_url_ok(const char *text);
bool mcp_rpc_elicit_id_ok(const char *text);
bool mcp_rpc_file_id_ok(const char *text);
void mcp_rpc_note_initialize(const struct MCPConfig *cfg, const McpRpcEnvelope *env,
                             const char *session_id, const char *negotiated);
bool mcp_rpc_advertise_files(json_t *root, int max_inline);
bool mcp_rpc_rewrite_elicitation(json_t *root, const char *session_id);
char *mcp_rpc_adapt_result(const struct MCPConfig *cfg, const McpRpcEnvelope *env,
                           const char *session_id, char *body);
const char *mcp_rpc_map_upload_target(const struct MCPConfig *cfg,
                                      const McpUploadTargetIn *in, time_t now,
                                      McpUploadTargetOut *out);

#endif
