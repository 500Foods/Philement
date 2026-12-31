/*
 * Unity Test File: MCP URL elicitation and the files UploadTarget adapter.
 */

#include <src/hydrogen.h>
#include <unity.h>

#include <string.h>
#include <stdlib.h>

#include <lua.h>
#include <lauxlib.h>

#include <src/config/config_blobs.h>
#include <src/config/config_mcp.h>
#include <src/mcp/mcp_rpc.h>
#include <src/mcp/mcp_session.h>
#include <src/scripting/scripting_api_internal.h>

static AppConfig *g_saved_app = NULL;

void test_uploads_defaults_absent(void);
void test_uploads_good_config(void);
void test_uploads_reject_bad_values(void);
void test_uploads_negotiate(void);
void test_uploads_client_elicitation(void);
void test_uploads_client_files(void);
void test_uploads_adapt_identity(void);
void test_uploads_adapt_files_not_initialize(void);
void test_uploads_adapt_files_initialize(void);
void test_uploads_adapt_protocol(void);
void test_uploads_rewrite_ready(void);
void test_uploads_rewrite_strips(void);
void test_uploads_map_disabled(void);
void test_uploads_map_path_and_origin(void);
void test_lua_elicit_guards(void);
void test_lua_elicit_ready(void);
void test_lua_files_client(void);

static void cfg_begin(MCPConfig *cfg) {
    memset(cfg, 0, sizeof(*cfg));
    mcp_config_uploads_defaults(cfg);
}

static bool cfg_load(MCPConfig *cfg, const char *text) {
    json_t *root = json_loads(text, 0, NULL);
    bool ok;

    if (!json_is_object(root)) {
        json_decref(root);
        return false;
    }
    ok = mcp_config_uploads_load(root, cfg);
    json_decref(root);
    return ok;
}

static bool envelope_parse(McpRpcEnvelope *env, const char *body) {
    memset(env, 0, sizeof(*env));
    return mcp_rpc_parse(body, strlen(body), 8192, NULL, env) == MCP_RPC_OK;
}

static void fill_store(BlobStoreConfig *store) {
    static char name[] = "mail";

    memset(store, 0, sizeof(*store));
    store->Name = name;
    memset(store->Key, 'A', sizeof(store->Key));
    store->KeySet = true;
    store->MaxBytes = 1024;
    store->SignedUploads.Enabled = true;
    store->SignedUploads.DefaultTTLSeconds = 300;
    store->SignedUploads.MaxTTLSeconds = 900;
    store->SignedUploads.SingleUse = true;
}

static void assert_lua_fail(lua_State *L, int n, const char *message) {
    TEST_ASSERT_EQUAL_INT(2, n);
    TEST_ASSERT_TRUE(lua_isnil(L, -2));
    TEST_ASSERT_EQUAL_STRING(message, lua_tostring(L, -1));
}

void setUp(void) {
    g_saved_app = app_config;
    app_config = NULL;
    mcp_session_shutdown();
    mcp_session_init();
}

void tearDown(void) {
    app_config = g_saved_app;
    mcp_session_shutdown();
}

void test_uploads_defaults_absent(void) {
    MCPConfig cfg;
    const char *text = "{\"MCP\":{}}";

    cfg_begin(&cfg);
    TEST_ASSERT_FALSE(cfg.ProtocolVersionsPresent);
    TEST_ASSERT_EQUAL_UINT(0, cfg.ProtocolVersionCount);
    TEST_ASSERT_FALSE(cfg.ElicitationUrlEnabled);
    TEST_ASSERT_FALSE(cfg.FilesEnabled);
    TEST_ASSERT_EQUAL_INT(MCP_FILES_INLINE_DEFAULT, cfg.FilesMaxInlineBytes);
    TEST_ASSERT_EQUAL_STRING("", cfg.FilesUploadOrigin);
    TEST_ASSERT_TRUE(cfg_load(&cfg, text));
    TEST_ASSERT_FALSE(cfg.ProtocolVersionsPresent);
    TEST_ASSERT_FALSE(cfg.ElicitationUrlEnabled);
    TEST_ASSERT_FALSE(cfg.FilesEnabled);
    TEST_ASSERT_EQUAL_INT(524288, cfg.FilesMaxInlineBytes);
    TEST_ASSERT_EQUAL_STRING("", cfg.FilesUploadOrigin);
    mcp_config_uploads_cleanup(&cfg);
}

void test_uploads_good_config(void) {
    MCPConfig cfg;
    const char *text =
        "{\"MCP\":{\"ProtocolVersions\":[\"2025-11-25\",\"2025-06-18\"],"
        "\"Elicitation\":{\"UrlMode\":{\"Enabled\":true}},"
        "\"Extensions\":{\"Files\":{\"Enabled\":true,\"MaxInlineBytes\":1024,"
        "\"UploadOrigin\":\"https://cdn.example\"}}}}";

    cfg_begin(&cfg);
    TEST_ASSERT_TRUE(cfg_load(&cfg, text));
    TEST_ASSERT_TRUE(cfg.ProtocolVersionsPresent);
    TEST_ASSERT_EQUAL_UINT(2, cfg.ProtocolVersionCount);
    TEST_ASSERT_EQUAL_STRING("2025-11-25", cfg.ProtocolVersions[0]);
    TEST_ASSERT_EQUAL_STRING("2025-06-18", cfg.ProtocolVersions[1]);
    TEST_ASSERT_TRUE(cfg.ElicitationUrlEnabled);
    TEST_ASSERT_TRUE(cfg.FilesEnabled);
    TEST_ASSERT_EQUAL_INT(1024, cfg.FilesMaxInlineBytes);
    TEST_ASSERT_EQUAL_STRING("https://cdn.example", cfg.FilesUploadOrigin);
    mcp_config_uploads_cleanup(&cfg);
}

void test_uploads_reject_bad_values(void) {
    MCPConfig cfg;

    cfg_begin(&cfg);
    TEST_ASSERT_FALSE(cfg_load(&cfg, "{\"MCP\":{\"ProtocolVersions\":[\"2099-01-01\"]}}"));
    mcp_config_uploads_cleanup(&cfg);

    cfg_begin(&cfg);
    TEST_ASSERT_FALSE(cfg_load(&cfg, "{\"MCP\":{\"ProtocolVersions\":[]}}"));
    mcp_config_uploads_cleanup(&cfg);

    cfg_begin(&cfg);
    TEST_ASSERT_FALSE(cfg_load(&cfg,
        "{\"MCP\":{\"Extensions\":{\"Files\":{\"UploadOrigin\":\"http://cdn.example\"}}}}"));
    mcp_config_uploads_cleanup(&cfg);

    cfg_begin(&cfg);
    TEST_ASSERT_FALSE(cfg_load(&cfg,
        "{\"MCP\":{\"Extensions\":{\"Files\":{\"Enabled\":false,\"MaxInlineBytes\":-1}}}}"));
    mcp_config_uploads_cleanup(&cfg);

    cfg_begin(&cfg);
    TEST_ASSERT_FALSE(cfg_load(&cfg,
        "{\"MCP\":{\"Extensions\":{\"Files\":{\"Enabled\":false,\"MaxInlineBytes\":1048577}}}}"));
    mcp_config_uploads_cleanup(&cfg);
}

void test_uploads_negotiate(void) {
    MCPConfig cfg;
    const char *text =
        "{\"MCP\":{\"ProtocolVersions\":[\"2025-11-25\",\"2025-06-18\"]}}";

    cfg_begin(&cfg);
    TEST_ASSERT_NULL(mcp_rpc_negotiate(&cfg, "2025-11-25"));
    TEST_ASSERT_TRUE(cfg_load(&cfg, text));
    TEST_ASSERT_EQUAL_STRING("2025-06-18", mcp_rpc_negotiate(&cfg, "2025-06-18"));
    TEST_ASSERT_EQUAL_STRING("2025-11-25", mcp_rpc_negotiate(&cfg, "1999-01-01"));
    TEST_ASSERT_EQUAL_STRING("2025-11-25", mcp_rpc_negotiate(&cfg, NULL));
    mcp_config_uploads_cleanup(&cfg);
}

void test_uploads_client_elicitation(void) {
    json_t *yes = json_loads(
        "{\"capabilities\":{\"elicitation\":{\"url\":{}}}}", 0, NULL);
    json_t *empty = json_loads(
        "{\"capabilities\":{\"elicitation\":{}}}", 0, NULL);
    json_t *flag = json_loads(
        "{\"capabilities\":{\"elicitation\":{\"url\":true}}}", 0, NULL);
    json_t *missing = json_loads("{\"capabilities\":{}}", 0, NULL);

    TEST_ASSERT_TRUE(mcp_rpc_client_elicitation_url(yes));
    TEST_ASSERT_FALSE(mcp_rpc_client_elicitation_url(empty));
    TEST_ASSERT_FALSE(mcp_rpc_client_elicitation_url(flag));
    TEST_ASSERT_FALSE(mcp_rpc_client_elicitation_url(missing));
    TEST_ASSERT_FALSE(mcp_rpc_client_elicitation_url(NULL));
    json_decref(yes);
    json_decref(empty);
    json_decref(flag);
    json_decref(missing);
}

void test_uploads_client_files(void) {
    json_t *yes = json_loads(
        "{\"_meta\":{\"io.modelcontextprotocol/clientCapabilities\":{"
        "\"io.modelcontextprotocol/files\":{\"upload\":{}}}}}", 0, NULL);
    json_t *flag = json_loads(
        "{\"_meta\":{\"io.modelcontextprotocol/clientCapabilities\":{"
        "\"io.modelcontextprotocol/files\":{\"upload\":true}}}}", 0, NULL);
    json_t *missing = json_loads("{\"_meta\":{}}", 0, NULL);

    TEST_ASSERT_TRUE(mcp_rpc_client_files_upload(yes));
    TEST_ASSERT_TRUE(mcp_rpc_client_files_upload(flag));
    TEST_ASSERT_FALSE(mcp_rpc_client_files_upload(missing));
    TEST_ASSERT_FALSE(mcp_rpc_client_files_upload(NULL));
    json_decref(yes);
    json_decref(flag);
    json_decref(missing);
}

void test_uploads_adapt_identity(void) {
    MCPConfig cfg;
    McpRpcEnvelope env;
    const char *request = "{\"jsonrpc\":\"2.0\",\"id\":1,\"method\":\"initialize\",\"params\":{}}";
    const char *body =
        "{\"jsonrpc\":\"2.0\",\"id\":1,\"result\":{\"_mcp_url_elicitation\":{"
        "\"message\":\"need a file\",\"url\":\"https://example.com/go\","
        "\"elicitationId\":\"up-1\"}}}";
    char *copy;
    char *out;

    cfg_begin(&cfg);
    TEST_ASSERT_TRUE(envelope_parse(&env, request));
    copy = strdup(body);
    TEST_ASSERT_NOT_NULL(copy);
    out = mcp_rpc_adapt_result(&cfg, &env, NULL, copy);
    TEST_ASSERT_EQUAL_PTR(copy, out);
    TEST_ASSERT_EQUAL_STRING(body, out);
    free(out);
    mcp_rpc_envelope_cleanup(&env);
    mcp_config_uploads_cleanup(&cfg);
}

void test_uploads_adapt_files_not_initialize(void) {
    MCPConfig cfg;
    McpRpcEnvelope env;
    const char *request = "{\"jsonrpc\":\"2.0\",\"id\":1,\"method\":\"tools/call\",\"params\":{}}";
    const char *body = "{\"jsonrpc\":\"2.0\",\"id\":1,\"result\":{\"ok\":true}}";
    char *copy;
    char *out;

    cfg_begin(&cfg);
    cfg.FilesEnabled = true;
    TEST_ASSERT_TRUE(envelope_parse(&env, request));
    copy = strdup(body);
    TEST_ASSERT_NOT_NULL(copy);
    out = mcp_rpc_adapt_result(&cfg, &env, NULL, copy);
    TEST_ASSERT_EQUAL_PTR(copy, out);
    free(out);
    mcp_rpc_envelope_cleanup(&env);
    mcp_config_uploads_cleanup(&cfg);
}

void test_uploads_adapt_files_initialize(void) {
    MCPConfig cfg;
    McpRpcEnvelope env;
    const char *request = "{\"jsonrpc\":\"2.0\",\"id\":1,\"method\":\"initialize\",\"params\":{}}";
    const char *body =
        "{\"jsonrpc\":\"2.0\",\"id\":1,\"result\":{\"capabilities\":{\"tools\":{}}}}";
    json_t *root;
    json_t *result;
    json_t *files;
    char *copy;
    char *out;

    cfg_begin(&cfg);
    cfg.FilesEnabled = true;
    TEST_ASSERT_TRUE(envelope_parse(&env, request));
    copy = strdup(body);
    TEST_ASSERT_NOT_NULL(copy);
    out = mcp_rpc_adapt_result(&cfg, &env, NULL, copy);
    TEST_ASSERT_TRUE(out != copy);
    root = json_loads(out, 0, NULL);
    result = json_object_get(json_object_get(root, "result"), "capabilities");
    files = json_object_get(json_object_get(result, "extensions"), MCP_FILES_EXTENSION_ID);
    TEST_ASSERT_TRUE(json_is_object(json_object_get(files, "upload")));
    TEST_ASSERT_EQUAL_INT(MCP_FILES_INLINE_DEFAULT,
                          (int)json_integer_value(json_object_get(files, "maxInlineBytes")));
    json_decref(root);
    free(out);
    mcp_rpc_envelope_cleanup(&env);
    mcp_config_uploads_cleanup(&cfg);
}

void test_uploads_adapt_protocol(void) {
    MCPConfig cfg;
    McpRpcEnvelope env;
    const char *request =
        "{\"jsonrpc\":\"2.0\",\"id\":1,\"method\":\"initialize\",\"params\":{"
        "\"protocolVersion\":\"1999-01-01\"}}";
    const char *body =
        "{\"jsonrpc\":\"2.0\",\"id\":1,\"result\":{\"protocolVersion\":\"1999-01-01\"}}";
    const char *versions =
        "{\"MCP\":{\"ProtocolVersions\":[\"2025-11-25\",\"2025-06-18\"]}}";
    json_t *root;
    char *copy;
    char *out;

    cfg_begin(&cfg);
    TEST_ASSERT_TRUE(cfg_load(&cfg, versions));
    TEST_ASSERT_TRUE(envelope_parse(&env, request));
    copy = strdup(body);
    TEST_ASSERT_NOT_NULL(copy);
    out = mcp_rpc_adapt_result(&cfg, &env, NULL, copy);
    root = json_loads(out, 0, NULL);
    TEST_ASSERT_EQUAL_STRING("2025-11-25",
        json_string_value(json_object_get(json_object_get(root, "result"), "protocolVersion")));
    json_decref(root);
    free(out);
    mcp_rpc_envelope_cleanup(&env);
    mcp_config_uploads_cleanup(&cfg);
}

void test_uploads_rewrite_ready(void) {
    MCPConfig cfg;
    McpRpcEnvelope env;
    char *id = NULL;
    const char *request = "{\"jsonrpc\":\"2.0\",\"id\":9,\"method\":\"tools/call\",\"params\":{}}";
    const char *body =
        "{\"jsonrpc\":\"2.0\",\"id\":9,\"result\":{\"content\":[{\"type\":\"text\","
        "\"text\":\"need a file\"}],\"_mcp_url_elicitation\":{\"mode\":\"url\","
        "\"elicitationId\":\"up-1\",\"url\":\"https://example.com/go\","
        "\"message\":\"need a file\"}}}";
    json_t *root;
    json_t *error;
    json_t *one;
    char *copy;
    char *out;

    TEST_ASSERT_EQUAL(MCP_SESSION_CREATED, mcp_session_resolve(NULL, "user-a", true, 8, 900, &id));
    mcp_session_note_client(id, "2025-11-25", true);
    cfg_begin(&cfg);
    cfg.ElicitationUrlEnabled = true;
    TEST_ASSERT_TRUE(envelope_parse(&env, request));
    copy = strdup(body);
    TEST_ASSERT_NOT_NULL(copy);
    out = mcp_rpc_adapt_result(&cfg, &env, id, copy);
    root = json_loads(out, 0, NULL);
    error = json_object_get(root, "error");
    TEST_ASSERT_EQUAL_INT(9, (int)json_integer_value(json_object_get(root, "id")));
    TEST_ASSERT_EQUAL_INT(MCP_URL_ELICITATION_REQUIRED,
                          (int)json_integer_value(json_object_get(error, "code")));
    TEST_ASSERT_EQUAL_STRING("need a file", json_string_value(json_object_get(error, "message")));
    one = json_array_get(json_object_get(json_object_get(error, "data"), "elicitations"), 0);
    TEST_ASSERT_EQUAL_STRING("url", json_string_value(json_object_get(one, "mode")));
    TEST_ASSERT_EQUAL_STRING("up-1", json_string_value(json_object_get(one, "elicitationId")));
    TEST_ASSERT_EQUAL_STRING("https://example.com/go", json_string_value(json_object_get(one, "url")));
    TEST_ASSERT_NULL(json_object_get(root, "result"));
    json_decref(root);
    free(out);
    free(id);
    mcp_rpc_envelope_cleanup(&env);
    mcp_config_uploads_cleanup(&cfg);
}

void test_uploads_rewrite_strips(void) {
    MCPConfig cfg;
    McpRpcEnvelope env;
    char *id = NULL;
    const char *request = "{\"jsonrpc\":\"2.0\",\"id\":9,\"method\":\"tools/call\",\"params\":{}}";
    const char *body =
        "{\"jsonrpc\":\"2.0\",\"id\":9,\"result\":{\"content\":[{\"type\":\"text\","
        "\"text\":\"need a file\"}],\"_mcp_url_elicitation\":{\"mode\":\"url\","
        "\"elicitationId\":\"up-1\",\"url\":\"https://example.com/go\","
        "\"message\":\"need a file\"}}}";
    json_t *root;
    json_t *result;
    char *copy;
    char *out;

    TEST_ASSERT_EQUAL(MCP_SESSION_CREATED, mcp_session_resolve(NULL, "user-a", true, 8, 900, &id));
    mcp_session_note_client(id, "2025-11-25", false);
    cfg_begin(&cfg);
    cfg.ElicitationUrlEnabled = true;
    TEST_ASSERT_TRUE(envelope_parse(&env, request));
    copy = strdup(body);
    TEST_ASSERT_NOT_NULL(copy);
    out = mcp_rpc_adapt_result(&cfg, &env, id, copy);
    root = json_loads(out, 0, NULL);
    result = json_object_get(root, "result");
    TEST_ASSERT_NULL(json_object_get(root, "error"));
    TEST_ASSERT_TRUE(json_is_object(result));
    TEST_ASSERT_NULL(json_object_get(result, "_mcp_url_elicitation"));
    TEST_ASSERT_TRUE(json_is_array(json_object_get(result, "content")));
    json_decref(root);
    free(out);
    free(id);
    mcp_rpc_envelope_cleanup(&env);
    mcp_config_uploads_cleanup(&cfg);
}

void test_uploads_map_disabled(void) {
    MCPConfig cfg;
    McpUploadTargetIn in;
    McpUploadTargetOut out;

    cfg_begin(&cfg);
    memset(&in, 0, sizeof(in));
    TEST_ASSERT_EQUAL_STRING("files_disabled", mcp_rpc_map_upload_target(&cfg, &in, 1700000000, &out));
    mcp_config_uploads_cleanup(&cfg);
}

void test_uploads_map_path_and_origin(void) {
    MCPConfig cfg;
    BlobStoreConfig store;
    McpUploadTargetIn in;
    McpUploadTargetOut out;
    const char *err;

    fill_store(&store);
    cfg_begin(&cfg);
    cfg.FilesEnabled = true;
    memset(&in, 0, sizeof(in));
    in.file_id = "photo.jpg";
    in.store = &store;
    in.database = "demo";
    in.cell = 0;
    in.single_use = -1;
    err = mcp_rpc_map_upload_target(&cfg, &in, 1700000000, &out);
    TEST_ASSERT_NULL(err);
    TEST_ASSERT_EQUAL_STRING("photo.jpg", out.file_id);
    TEST_ASSERT_EQUAL_STRING("PUT", out.method);
    TEST_ASSERT_EQUAL_STRING("omit", out.credentials);
    TEST_ASSERT_NOT_NULL(strstr(out.path, "/blob/upload/v1."));
    TEST_ASSERT_EQUAL_STRING(out.path, out.url);
    TEST_ASSERT_EQUAL_INT(1024, out.max_bytes);

    free(cfg.FilesUploadOrigin);
    cfg.FilesUploadOrigin = strdup("https://cdn.example");
    TEST_ASSERT_NOT_NULL(cfg.FilesUploadOrigin);
    err = mcp_rpc_map_upload_target(&cfg, &in, 1700000000, &out);
    TEST_ASSERT_NULL(err);
    TEST_ASSERT_TRUE(strncmp(out.url, "https://cdn.example", 19) == 0);
    TEST_ASSERT_NOT_NULL(strstr(out.url, "/blob/upload/v1."));
    TEST_ASSERT_NOT_NULL(strstr(out.path, "/blob/upload/v1."));
    mcp_config_uploads_cleanup(&cfg);
}

void test_lua_elicit_guards(void) {
    lua_State *L = luaL_newstate();
    int n;

    TEST_ASSERT_NOT_NULL(L);
    lua_newtable(L);
    lua_pushstring(L, "need a file");
    lua_setfield(L, -2, "message");
    lua_pushstring(L, "http://example.com/go");
    lua_setfield(L, -2, "url");
    lua_pushstring(L, "up-1");
    lua_setfield(L, -2, "elicitation_id");
    n = H_lua_mcp_elicit_url(L);
    assert_lua_fail(L, n, "error");
    lua_settop(L, 0);

    lua_newtable(L);
    lua_pushstring(L, "need a file");
    lua_setfield(L, -2, "message");
    lua_pushstring(L, "https://example.com/go");
    lua_setfield(L, -2, "url");
    lua_pushstring(L, "up-1");
    lua_setfield(L, -2, "elicitation_id");
    n = H_lua_mcp_elicit_url(L);
    assert_lua_fail(L, n, "elicitation_unavailable");
    lua_close(L);

    TEST_ASSERT_EQUAL_INT(0, H_lua_mcp_elicit_url(NULL));
}

void test_lua_elicit_ready(void) {
    AppConfig local;
    lua_State *L = luaL_newstate();
    char *id = NULL;
    int n;

    TEST_ASSERT_NOT_NULL(L);
    memset(&local, 0, sizeof(local));
    local.mcp.ElicitationUrlEnabled = true;
    app_config = &local;
    TEST_ASSERT_EQUAL(MCP_SESSION_CREATED, mcp_session_resolve(NULL, "user-a", true, 8, 900, &id));
    mcp_session_note_client(id, MCP_ELICIT_URL_VERSION, true);
    lua_newtable(L);
    lua_newtable(L);
    lua_pushstring(L, id);
    lua_setfield(L, -2, "session_id");
    lua_setfield(L, -2, "_hydrogen");
    lua_setglobal(L, "params");
    lua_newtable(L);
    lua_pushstring(L, "need a file");
    lua_setfield(L, -2, "message");
    lua_pushstring(L, "https://example.com/go");
    lua_setfield(L, -2, "url");
    lua_pushstring(L, "up-1");
    lua_setfield(L, -2, "elicitation_id");
    n = H_lua_mcp_elicit_url(L);
    TEST_ASSERT_EQUAL_INT(1, n);
    TEST_ASSERT_TRUE(lua_istable(L, -1));
    lua_getfield(L, -1, "content");
    TEST_ASSERT_TRUE(lua_istable(L, -1));
    lua_rawgeti(L, -1, 1);
    lua_getfield(L, -1, "type");
    TEST_ASSERT_EQUAL_STRING("text", lua_tostring(L, -1));
    lua_pop(L, 1);
    lua_getfield(L, -1, "text");
    TEST_ASSERT_EQUAL_STRING("need a file", lua_tostring(L, -1));
    lua_pop(L, 3);
    lua_getfield(L, -1, "_mcp_url_elicitation");
    lua_getfield(L, -1, "mode");
    TEST_ASSERT_EQUAL_STRING("url", lua_tostring(L, -1));
    lua_pop(L, 1);
    lua_getfield(L, -1, "elicitationId");
    TEST_ASSERT_EQUAL_STRING("up-1", lua_tostring(L, -1));
    lua_pop(L, 1);
    lua_getfield(L, -1, "url");
    TEST_ASSERT_EQUAL_STRING("https://example.com/go", lua_tostring(L, -1));
    lua_pop(L, 2);
    free(id);
    lua_close(L);
}

void test_lua_files_client(void) {
    AppConfig local;
    lua_State *L = luaL_newstate();
    int n;

    TEST_ASSERT_NOT_NULL(L);
    n = H_lua_mcp_upload_target(L);
    assert_lua_fail(L, n, "files_disabled");
    lua_pop(L, 2);
    n = H_lua_mcp_files_client(L);
    TEST_ASSERT_EQUAL_INT(1, n);
    TEST_ASSERT_FALSE(lua_toboolean(L, -1));
    lua_pop(L, 1);

    memset(&local, 0, sizeof(local));
    local.mcp.FilesEnabled = true;
    app_config = &local;
    lua_newtable(L);
    lua_newtable(L);
    lua_pushboolean(L, 1);
    lua_setfield(L, -2, "files_client_upload");
    lua_setfield(L, -2, "_hydrogen");
    lua_setglobal(L, "params");
    n = H_lua_mcp_files_client(L);
    TEST_ASSERT_EQUAL_INT(1, n);
    TEST_ASSERT_TRUE(lua_toboolean(L, -1));
    lua_close(L);
    TEST_ASSERT_EQUAL_INT(0, H_lua_mcp_files_client(NULL));
    TEST_ASSERT_EQUAL_INT(0, H_lua_mcp_upload_target(NULL));
}

int main(void) {
    UNITY_BEGIN();
    RUN_TEST(test_uploads_defaults_absent);
    RUN_TEST(test_uploads_good_config);
    RUN_TEST(test_uploads_reject_bad_values);
    RUN_TEST(test_uploads_negotiate);
    RUN_TEST(test_uploads_client_elicitation);
    RUN_TEST(test_uploads_client_files);
    RUN_TEST(test_uploads_adapt_identity);
    RUN_TEST(test_uploads_adapt_files_not_initialize);
    RUN_TEST(test_uploads_adapt_files_initialize);
    RUN_TEST(test_uploads_adapt_protocol);
    RUN_TEST(test_uploads_rewrite_ready);
    RUN_TEST(test_uploads_rewrite_strips);
    RUN_TEST(test_uploads_map_disabled);
    RUN_TEST(test_uploads_map_path_and_origin);
    RUN_TEST(test_lua_elicit_guards);
    RUN_TEST(test_lua_elicit_ready);
    RUN_TEST(test_lua_files_client);
    return UNITY_END();
}
