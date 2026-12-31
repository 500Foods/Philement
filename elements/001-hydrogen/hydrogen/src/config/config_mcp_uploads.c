/*
 * Optional MCP protocol list, URL elicitation, and files extension.
 *
 * Every key is inert when it is absent. An empty ProtocolVersions array
 * is rejected so a present list cannot mean "accept anything".
 */

#include <src/hydrogen.h>

#include <string.h>

#include "config_mcp.h"
#include "config_utils.h"

void mcp_config_uploads_defaults(MCPConfig *config) {
    if (!config) {
        return;
    }
    config->ProtocolVersionsPresent = false;
    config->ProtocolVersionCount = 0;
    config->ElicitationUrlEnabled = false;
    config->FilesEnabled = false;
    config->FilesMaxInlineBytes = MCP_FILES_INLINE_DEFAULT;
    config->FilesUploadOrigin = strdup("");
}

bool mcp_config_protocol_version_known(const char *version) {
    if (!version) {
        return false;
    }
    return strcmp(version, "2025-03-26") == 0 ||
           strcmp(version, "2025-06-18") == 0 ||
           strcmp(version, MCP_ELICIT_URL_VERSION) == 0;
}

bool mcp_config_upload_origin_ok(const char *origin) {
    const char *host;
    const char *colon;
    const char *p;

    if (!origin || origin[0] == '\0') {
        return true;
    }
    if (strlen(origin) > 200 || strncmp(origin, "https://", 8) != 0) {
        return false;
    }
    host = origin + 8;
    if (host[0] == '\0' || host[0] == ':' || host[0] == '/' || host[0] == '@') {
        return false;
    }
    for (p = host; *p != '\0'; p++) {
        if (*p == ' ' || *p == '\t' || *p == '\n' || *p == '\r' ||
            *p == '/' || *p == '?' || *p == '#' || *p == '@') {
            return false;
        }
    }
    colon = strchr(host, ':');
    if (!colon) {
        return true;
    }
    if (colon == host || strchr(colon + 1, ':') != NULL || colon[1] == '\0') {
        return false;
    }
    {
        unsigned int port = 0;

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
}

bool mcp_config_uploads_take_versions(json_t *root, MCPConfig *config) {
    json_t *section;
    json_t *list;
    size_t i;
    size_t n;

    if (!config) {
        return false;
    }
    config->ProtocolVersionsPresent = false;
    config->ProtocolVersionCount = 0;
    section = json_is_object(root) ? json_object_get(root, "MCP") : NULL;
    if (!json_is_object(section) || !json_object_get(section, "ProtocolVersions")) {
        return true;
    }
    list = json_object_get(section, "ProtocolVersions");
    if (json_is_null(list)) {
        return true;
    }
    if (!json_is_array(list)) {
        log_this(SR_CONFIG, "MCP.ProtocolVersions must be an array", LOG_LEVEL_ERROR, 0);
        return false;
    }
    n = json_array_size(list);
    if (n < 1 || n > MCP_MAX_PROTOCOL_VERSIONS) {
        log_this(SR_CONFIG, "MCP.ProtocolVersions must list 1–%d known versions",
                 LOG_LEVEL_ERROR, 1, MCP_MAX_PROTOCOL_VERSIONS);
        return false;
    }
    for (i = 0; i < n; i++) {
        const json_t *item = json_array_get(list, i);
        const char *text = json_is_string(item) ? json_string_value(item) : NULL;
        size_t prev;

        if (!mcp_config_protocol_version_known(text)) {
            log_this(SR_CONFIG, "MCP.ProtocolVersions has an unknown version",
                     LOG_LEVEL_ERROR, 0);
            return false;
        }
        for (prev = 0; prev < config->ProtocolVersionCount; prev++) {
            if (config->ProtocolVersions[prev] &&
                strcmp(config->ProtocolVersions[prev], text) == 0) {
                log_this(SR_CONFIG, "MCP.ProtocolVersions has a duplicate",
                         LOG_LEVEL_ERROR, 0);
                return false;
            }
        }
        config->ProtocolVersions[config->ProtocolVersionCount] = strdup(text);
        if (!config->ProtocolVersions[config->ProtocolVersionCount]) {
            return false;
        }
        config->ProtocolVersionCount++;
    }
    config->ProtocolVersionsPresent = true;
    return true;
}

bool mcp_config_uploads_load(json_t *root, MCPConfig *config) {
    if (!config) {
        return false;
    }
    if (!PROCESS_BOOL(root, config, ElicitationUrlEnabled,
                      "MCP.Elicitation.UrlMode.Enabled", "MCP") ||
        !PROCESS_BOOL(root, config, FilesEnabled,
                      "MCP.Extensions.Files.Enabled", "MCP") ||
        !PROCESS_INT(root, config, FilesMaxInlineBytes,
                     "MCP.Extensions.Files.MaxInlineBytes", "MCP") ||
        !PROCESS_STRING(root, config, FilesUploadOrigin,
                        "MCP.Extensions.Files.UploadOrigin", "MCP")) {
        return false;
    }
    if (config->FilesMaxInlineBytes < 0 ||
        config->FilesMaxInlineBytes > MCP_FILES_INLINE_MAX) {
        log_this(SR_CONFIG, "MCP.Extensions.Files.MaxInlineBytes must be 0–%d (got %d)",
                 LOG_LEVEL_ERROR, 2, MCP_FILES_INLINE_MAX, config->FilesMaxInlineBytes);
        return false;
    }
    if (!mcp_config_upload_origin_ok(config->FilesUploadOrigin)) {
        log_this(SR_CONFIG,
                 "MCP.Extensions.Files.UploadOrigin must be empty or https://host[:port]",
                 LOG_LEVEL_ERROR, 0);
        return false;
    }
    return mcp_config_uploads_take_versions(root, config);
}

void mcp_config_uploads_dump(const MCPConfig *config) {
    size_t i;

    if (!config) {
        return;
    }
    log_this(SR_CONFIG_CURRENT, "  ProtocolVersionsPresent: %s", LOG_LEVEL_DEBUG, 1,
             config->ProtocolVersionsPresent ? "true" : "false");
    log_this(SR_CONFIG_CURRENT, "  ProtocolVersionCount: %zu", LOG_LEVEL_DEBUG, 1,
             config->ProtocolVersionCount);
    for (i = 0; i < config->ProtocolVersionCount && i < MCP_MAX_PROTOCOL_VERSIONS; i++) {
        log_this(SR_CONFIG_CURRENT, "  ProtocolVersion: %s", LOG_LEVEL_DEBUG, 1,
                 config->ProtocolVersions[i] ? config->ProtocolVersions[i] : "(null)");
    }
    log_this(SR_CONFIG_CURRENT, "  ElicitationUrlEnabled: %s", LOG_LEVEL_DEBUG, 1,
             config->ElicitationUrlEnabled ? "true" : "false");
    log_this(SR_CONFIG_CURRENT, "  FilesEnabled: %s", LOG_LEVEL_DEBUG, 1,
             config->FilesEnabled ? "true" : "false");
    log_this(SR_CONFIG_CURRENT, "  FilesMaxInlineBytes: %d", LOG_LEVEL_DEBUG, 1,
             config->FilesMaxInlineBytes);
    log_this(SR_CONFIG_CURRENT, "  FilesUploadOrigin: %s", LOG_LEVEL_DEBUG, 1,
             config->FilesUploadOrigin && config->FilesUploadOrigin[0] != '\0'
                 ? config->FilesUploadOrigin : "(empty)");
}

void mcp_config_uploads_cleanup(MCPConfig *config) {
    size_t i;

    if (!config) {
        return;
    }
    for (i = 0; i < config->ProtocolVersionCount && i < MCP_MAX_PROTOCOL_VERSIONS; i++) {
        free(config->ProtocolVersions[i]);
        config->ProtocolVersions[i] = NULL;
    }
    config->ProtocolVersionCount = 0;
    config->ProtocolVersionsPresent = false;
    free(config->FilesUploadOrigin);
    config->FilesUploadOrigin = NULL;
}
