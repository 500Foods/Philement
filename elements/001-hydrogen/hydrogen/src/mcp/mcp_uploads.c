/*
 * MCP URL elicitation and the files UploadTarget adapter.
 *
 * Declared in mcp_rpc.h. Both features are off unless config turns them on.
 * An inert call leaves the protocol script's JSON bytes unchanged.
 */

#include <src/hydrogen.h>

#include <stdio.h>
#include <string.h>

#include <src/api/blob/blob_signed.h>
#include <src/blob/blob.h>
#include <src/config/config_mcp.h>
#include <src/mcp/mcp_rpc.h>
#include <src/mcp/mcp_session.h>

const char *mcp_rpc_negotiate(const MCPConfig *cfg, const char *requested) {
    if (!cfg || !cfg->ProtocolVersionsPresent || cfg->ProtocolVersionCount == 0) {
        return NULL;
    }
    if (requested && requested[0] != '\0') {
        size_t i;

        for (i = 0; i < cfg->ProtocolVersionCount && i < MCP_MAX_PROTOCOL_VERSIONS; i++) {
            if (cfg->ProtocolVersions[i] && strcmp(cfg->ProtocolVersions[i], requested) == 0) {
                return cfg->ProtocolVersions[i];
            }
        }
    }
    return cfg->ProtocolVersions[0];
}

bool mcp_rpc_client_elicitation_url(const json_t *params) {
    const json_t *caps;
    const json_t *elicitation;
    const json_t *url;

    if (!json_is_object(params)) {
        return false;
    }
    caps = json_object_get(params, "capabilities");
    if (!json_is_object(caps)) {
        return false;
    }
    elicitation = json_object_get(caps, "elicitation");
    if (!json_is_object(elicitation)) {
        return false;
    }
    url = json_object_get(elicitation, "url");
    return json_is_object(url);
}

bool mcp_rpc_client_files_upload(const json_t *params) {
    const json_t *meta;
    const json_t *caps;
    const json_t *files;
    const json_t *upload;

    if (!json_is_object(params)) {
        return false;
    }
    meta = json_object_get(params, "_meta");
    if (!json_is_object(meta)) {
        return false;
    }
    caps = json_object_get(meta, "io.modelcontextprotocol/clientCapabilities");
    if (!json_is_object(caps)) {
        return false;
    }
    files = json_object_get(caps, MCP_FILES_EXTENSION_ID);
    if (!json_is_object(files)) {
        return false;
    }
    upload = json_object_get(files, "upload");
    return json_is_object(upload) || json_is_true(upload);
}

bool mcp_rpc_elicit_message_ok(const char *text) {
    size_t n;
    size_t i;

    if (!text) {
        return false;
    }
    n = strlen(text);
    if (n < 1 || n > 1024) {
        return false;
    }
    for (i = 0; i < n; i++) {
        if ((unsigned char)text[i] < 0x20 && text[i] != '\t') {
            return false;
        }
    }
    return true;
}

bool mcp_rpc_elicit_url_ok(const char *text) {
    const char *host;
    size_t n;

    if (!text) {
        return false;
    }
    n = strlen(text);
    if (n < 12 || n > 2048 || strncmp(text, "https://", 8) != 0) {
        return false;
    }
    host = text + 8;
    if (host[0] == '\0' || host[0] == '/' || host[0] == '?' || host[0] == '#') {
        return false;
    }
    if (strchr(text, '@') != NULL || strchr(text, ' ') != NULL ||
        strchr(text, '\t') != NULL || strchr(text, '\n') != NULL ||
        strchr(text, '\r') != NULL) {
        return false;
    }
    return true;
}

bool mcp_rpc_elicit_id_ok(const char *text) {
    size_t n;
    size_t i;

    if (!text) {
        return false;
    }
    n = strlen(text);
    if (n < 1 || n > 64) {
        return false;
    }
    for (i = 0; i < n; i++) {
        char c = text[i];

        if (!((c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') ||
              (c >= '0' && c <= '9') || c == '.' || c == '_' || c == '-')) {
            return false;
        }
    }
    return true;
}

bool mcp_rpc_file_id_ok(const char *text) {
    size_t n;
    size_t i;

    if (!text) {
        return false;
    }
    n = strlen(text);
    if (n < 1 || n > 128) {
        return false;
    }
    for (i = 0; i < n; i++) {
        unsigned char c = (unsigned char)text[i];

        if (c < 0x20 || c == '"' || c == '\\') {
            return false;
        }
    }
    return true;
}

bool mcp_rpc_advertise_files(json_t *root, int max_inline) {
    json_t *result;
    json_t *caps;
    json_t *extensions;
    json_t *files;
    json_t *upload;

    if (!json_is_object(root)) {
        return false;
    }
    result = json_object_get(root, "result");
    if (!json_is_object(result)) {
        return false;
    }
    caps = json_object_get(result, "capabilities");
    if (!json_is_object(caps)) {
        caps = json_object();
        if (!caps) {
            return false;
        }
        if (json_object_set_new(result, "capabilities", caps) != 0) {
            return false;
        }
    }
    extensions = json_object_get(caps, "extensions");
    if (!json_is_object(extensions)) {
        extensions = json_object();
        if (!extensions) {
            return false;
        }
        if (json_object_set_new(caps, "extensions", extensions) != 0) {
            return false;
        }
    }
    upload = json_object();
    files = json_object();
    if (!upload || !files) {
        json_decref(upload);
        json_decref(files);
        return false;
    }
    if (json_object_set_new(files, "upload", upload) != 0) {
        json_decref(files);
        return false;
    }
    if (json_object_set_new(files, "maxInlineBytes", json_integer(max_inline)) != 0) {
        json_decref(files);
        return false;
    }
    if (json_object_set_new(extensions, MCP_FILES_EXTENSION_ID, files) != 0) {
        return false;
    }
    return true;
}

bool mcp_rpc_rewrite_elicitation(json_t *root, const char *session_id) {
    json_t *result;
    json_t *marker;
    const char *message;
    const char *url;
    const char *elicitation_id;
    char message_buf[1025];
    char url_buf[2049];
    char id_buf[65];
    char version[16];
    bool allowed = false;
    json_t *id_ref;
    json_t *error;

    if (!json_is_object(root)) {
        return false;
    }
    result = json_object_get(root, "result");
    if (!json_is_object(result)) {
        return false;
    }
    marker = json_object_get(result, "_mcp_url_elicitation");
    if (!json_is_object(marker)) {
        return false;
    }
    message = json_string_value(json_object_get(marker, "message"));
    url = json_string_value(json_object_get(marker, "url"));
    elicitation_id = json_string_value(json_object_get(marker, "elicitationId"));
    version[0] = '\0';
    if (mcp_session_read_client(session_id, version, sizeof(version), &allowed)) {
        allowed = allowed && strcmp(version, MCP_ELICIT_URL_VERSION) == 0;
    } else {
        allowed = false;
    }
    if (!allowed || !mcp_rpc_elicit_message_ok(message) || !mcp_rpc_elicit_url_ok(url) ||
        !mcp_rpc_elicit_id_ok(elicitation_id) ||
        !blob_copy_text(message_buf, sizeof(message_buf), message) ||
        !blob_copy_text(url_buf, sizeof(url_buf), url) ||
        !blob_copy_text(id_buf, sizeof(id_buf), elicitation_id)) {
        json_object_del(result, "_mcp_url_elicitation");
        return true;
    }
    error = json_pack("{s:i, s:s, s:{s:[{s:s, s:s, s:s, s:s}]}}",
                      "code", MCP_URL_ELICITATION_REQUIRED,
                      "message", message_buf,
                      "data",
                      "elicitations",
                      "mode", "url",
                      "elicitationId", id_buf,
                      "url", url_buf,
                      "message", message_buf);
    if (!error) {
        json_object_del(result, "_mcp_url_elicitation");
        return true;
    }
    id_ref = json_object_get(root, "id");
    if (id_ref) {
        json_incref(id_ref);
    }
    if (json_object_clear(root) != 0) {
        json_decref(id_ref);
        json_decref(error);
        json_object_del(result, "_mcp_url_elicitation");
        return true;
    }
    if (json_object_set_new(root, "jsonrpc", json_string("2.0")) != 0) {
        json_decref(error);
        json_decref(id_ref);
        return true;
    }
    if (json_object_set_new(root, "error", error) != 0) {
        json_decref(id_ref);
        return true;
    }
    if (id_ref) {
        json_object_set(root, "id", id_ref);
        json_decref(id_ref);
    } else {
        json_object_set_new(root, "id", json_null());
    }
    return true;
}

void mcp_rpc_note_initialize(const MCPConfig *cfg, const McpRpcEnvelope *env,
                             const char *session_id, const char *negotiated) {
    bool declared;

    if (!cfg || !cfg->ElicitationUrlEnabled) {
        if (negotiated) {
            mcp_session_note_client(session_id, negotiated, false);
        }
        return;
    }
    declared = mcp_rpc_client_elicitation_url(env ? env->params : NULL);
    if (negotiated) {
        mcp_session_note_client(session_id, negotiated, declared);
        return;
    }
    {
        const json_t *requested_json = json_is_object(env ? env->params : NULL)
                                           ? json_object_get(env->params, "protocolVersion")
                                           : NULL;
        const char *requested = json_is_string(requested_json)
                                    ? json_string_value(requested_json)
                                    : NULL;
        const char *recorded = requested && requested[0] != '\0' ? requested : NULL;

        if (!recorded) {
            recorded = env && env->protocol_version ? env->protocol_version
                                                    : MCP_DEFAULT_PROTOCOL_VERSION;
        }
        mcp_session_note_client(session_id, recorded, declared);
    }
}

char *mcp_rpc_adapt_result(const MCPConfig *cfg, const McpRpcEnvelope *env,
                           const char *session_id, char *body) {
    json_error_t jerr;
    json_t *root;
    bool changed = false;
    char *out;

    if (!body) {
        return NULL;
    }
    if (!cfg || !env ||
        (!cfg->ElicitationUrlEnabled && !cfg->FilesEnabled && !cfg->ProtocolVersionsPresent)) {
        return body;
    }
    root = json_loads(body, 0, &jerr);
    if (!json_is_object(root)) {
        json_decref(root);
        return body;
    }
    if (mcp_rpc_is_initialize(env)) {
        const json_t *requested_json = json_is_object(env->params)
                                           ? json_object_get(env->params, "protocolVersion")
                                           : NULL;
        const char *requested = json_is_string(requested_json)
                                    ? json_string_value(requested_json)
                                    : NULL;
        const char *negotiated = mcp_rpc_negotiate(cfg, requested);
        json_t *result = json_object_get(root, "result");

        if (negotiated && json_is_object(result)) {
            const char *current = json_string_value(json_object_get(result, "protocolVersion"));

            if (!current || strcmp(current, negotiated) != 0) {
                json_object_set_new(result, "protocolVersion", json_string(negotiated));
                changed = true;
            }
        }
        mcp_rpc_note_initialize(cfg, env, session_id, negotiated);
        if (cfg->FilesEnabled && mcp_rpc_advertise_files(root, cfg->FilesMaxInlineBytes)) {
            changed = true;
        }
    }
    if (cfg->ElicitationUrlEnabled && mcp_rpc_rewrite_elicitation(root, session_id)) {
        changed = true;
    }
    if (!changed) {
        json_decref(root);
        return body;
    }
    out = json_dumps(root, JSON_COMPACT);
    json_decref(root);
    if (!out) {
        return body;
    }
    free(body);
    return out;
}

const char *mcp_rpc_map_upload_target(const MCPConfig *cfg, const McpUploadTargetIn *in,
                                      time_t now, McpUploadTargetOut *out) {
    if (out) {
        memset(out, 0, sizeof(*out));
    }
    if (!cfg || !cfg->FilesEnabled) {
        return "files_disabled";
    }
    if (!out || !in || !in->store || !mcp_rpc_file_id_ok(in->file_id)) {
        return "error";
    }

    BlobSignedMintOpts opts;
    BlobSignedMintOut minted;
    char normalized[128];
    const char *err;
    const char *prefix = NULL;
    const char *origin;
    int wrote;

    memset(&opts, 0, sizeof(opts));
    opts.ttl_seconds = in->ttl_seconds;
    opts.max_bytes = in->max_bytes;
    opts.single_use = in->single_use;
    opts.sha256 = in->sha256;
    normalized[0] = '\0';
    if (in->content_type && in->content_type[0] != '\0') {
        if (!blob_signed_normalize_type(in->content_type, normalized, sizeof(normalized))) {
            return "error";
        }
        opts.content_type = normalized;
    }
    if (app_config && app_config->api.prefix) {
        prefix = app_config->api.prefix;
    }
    err = blob_signed_mint(in->store, in->database, (int32_t)in->cell, &opts, now, prefix,
                           &minted);
    if (err) {
        blob_signed_mint_clear(&minted);
        return err;
    }
    if (!blob_copy_text(out->file_id, sizeof(out->file_id), in->file_id) ||
        !blob_copy_text(out->path, sizeof(out->path), minted.path) ||
        !blob_copy_text(out->expires_at, sizeof(out->expires_at), minted.expires_at) ||
        !blob_copy_text(out->method, sizeof(out->method), "PUT") ||
        !blob_copy_text(out->credentials, sizeof(out->credentials), "omit")) {
        blob_signed_mint_clear(&minted);
        return "error";
    }
    if (normalized[0] != '\0' &&
        !blob_copy_text(out->content_type, sizeof(out->content_type), normalized)) {
        blob_signed_mint_clear(&minted);
        return "error";
    }
    out->max_bytes = minted.max_bytes;
    origin = cfg->FilesUploadOrigin;
    if (origin && origin[0] != '\0') {
        wrote = snprintf(out->url, sizeof(out->url), "%s%s", origin, minted.path);
    } else {
        wrote = snprintf(out->url, sizeof(out->url), "%s", minted.path);
    }
    blob_signed_mint_clear(&minted);
    if (wrote < 1 || (size_t)wrote >= sizeof(out->url)) {
        return "error";
    }
    return NULL;
}
