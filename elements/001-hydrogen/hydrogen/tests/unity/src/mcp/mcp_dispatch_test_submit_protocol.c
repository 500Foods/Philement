#include <unity/mocks/mock_libmicrohttpd.h>
#include <src/hydrogen.h>
#include <unity.h>
#include <src/mcp/mcp_dispatch.h>
#include <src/mcp/mcp_limits.h>
#include <src/mcp/mcp_rpc.h>
#include <src/mcp/mcp_stats.h>
#include <src/config/config_mcp.h>
#include <unity/mocks/mock_logging.h>
#include <src/scripting/scoreboard.h>
#include <src/scripting/scripting.h>
#include <src/scripting/worker_pool.h>
#include <jansson.h>
#include <string.h>

static AppConfig test_cfg;
static struct { int dummy; } mock_conn;
static McpRpcEnvelope env;
static McpAuthResult auth;
static int submit_calls;
static int wait_calls;
static ScriptingWaitResult wait_result;
static const char *wait_body;
static char last_params[4096];

void test_mcp_dispatch_build_params_injects_hydrogen(void);
void test_mcp_dispatch_build_params_result_caps(void);
void test_mcp_dispatch_overload_does_not_enqueue(void);
void test_mcp_dispatch_overload_429_releases_limit(void);
void test_mcp_dispatch_overload_log_once_per_ten_seconds(void);
void test_mcp_dispatch_timeout_32603(void);
void test_mcp_dispatch_lua_error_32603(void);
void test_mcp_dispatch_shutdown_32603(void);
void test_mcp_dispatch_success_suspends_and_resumes(void);
void test_mcp_dispatch_in_flight_restored(void);
void test_mcp_dispatch_not_found_404(void);
void test_mcp_dispatch_not_allowed_404(void);
void test_mcp_dispatch_allowed_loads(void);
void test_mcp_dispatch_auth_kind_names(void);
void test_mcp_dispatch_worker_cap_default(void);
void test_mcp_dispatch_missing_protocol(void);
void test_mcp_dispatch_build_params_oidc(void);
void test_mcp_dispatch_null_connection(void);
void test_mcp_dispatch_protocol_source_and_empty_name(void);
void test_mcp_dispatch_pat_session_binds_scoreboard(void);

static int load_calls;
static char last_load_name[128];
static bool g_bind_pool_on;
static ScriptingWorkerPool g_bind_pool;
static char g_bound_job[32];

static ScriptingWaitResult bind_session_wait(const char *job_id, int timeout_seconds,
                                             char **result_json_out) {
    (void)timeout_seconds;
    g_bound_job[0] = '\0';
    if (job_id) {
        snprintf(g_bound_job, sizeof(g_bound_job), "%s", job_id);
    }
    if (result_json_out) {
        *result_json_out = strdup("{\"jsonrpc\":\"2.0\",\"id\":1,\"result\":{\"ok\":true}}");
    }
    return SCRIPTING_WAIT_COMPLETED;
}

static void release_bind_pool(void) {
    Queue *job_queue;
    ScriptRegistry *registry;

    if (!g_bind_pool_on) {
        return;
    }
    job_queue = g_bind_pool.job_queue;
    registry = g_bind_pool.registry;
    scripting_workers = NULL;
    if (job_queue) {
        queue_clear(job_queue);
        queue_release(job_queue);
        queue_destroy(job_queue);
    }
    if (registry) {
        script_registry_destroy(registry);
    }
    memset(&g_bind_pool, 0, sizeof(g_bind_pool));
    g_bind_pool_on = false;
    scripting_cleanup_state();
    scripting_system_shutdown = 0;
}

static char *fake_submit(const char *script_name, const char *params_json);
static ScriptingWaitResult fake_wait(const char *job_id, int timeout_seconds,
                                     char **result_json_out);
static void parse_ok(const char *body);
static char *load_mcp_allowlist(const char *script_name);

static char *fake_submit(const char *script_name, const char *params_json) {
    submit_calls++;
    TEST_ASSERT_EQUAL_STRING("Mcp.Server", script_name);
    if (params_json) {
        snprintf(last_params, sizeof(last_params), "%s", params_json);
    } else {
        last_params[0] = '\0';
    }
    return strdup("job-1");
}

static ScriptingWaitResult fake_wait(const char *job_id, int timeout_seconds,
                                     char **result_json_out) {
    wait_calls++;
    TEST_ASSERT_EQUAL_STRING("job-1", job_id);
    TEST_ASSERT_TRUE(timeout_seconds > 0);
    if (result_json_out) {
        *result_json_out = wait_body ? strdup(wait_body) : NULL;
    }
    return wait_result;
}

static void parse_ok(const char *body) {
    TEST_ASSERT_EQUAL(MCP_RPC_OK, mcp_rpc_parse(body, strlen(body), 65536, "2025-06-18", &env));
}

/* QueryRef #153 seam: only Mcp.Server is mcp_access. Api.Echo is invokable-only. */
static char *load_mcp_allowlist(const char *script_name) {
    load_calls++;
    if (script_name) {
        snprintf(last_load_name, sizeof(last_load_name), "%s", script_name);
    } else {
        last_load_name[0] = '\0';
    }
    if (script_name && strcmp(script_name, "Mcp.Server") == 0) {
        return strdup("-- protocol\nreturn 0\n");
    }
    return NULL;
}

void setUp(void) {
    mock_mhd_reset_all();
    mcp_stats_reset();
    mcp_dispatch_clear_hooks();
    memset(&test_cfg, 0, sizeof(test_cfg));
    mcp_config_apply_defaults(&test_cfg.mcp);
    test_cfg.mcp.Enabled = true;
    test_cfg.mcp.Protocol = strdup("Mcp.Server");
    test_cfg.scripting.WorkerCount = 2;
    app_config = &test_cfg;
    memset(&env, 0, sizeof(env));
    memset(&auth, 0, sizeof(auth));
    auth.accepted = true;
    auth.kind = MCP_AUTH_KIND_HYDROGEN_JWT;
    auth.sub = strdup("user-1");
    auth.roles = strdup("user");
    submit_calls = 0;
    wait_calls = 0;
    wait_result = SCRIPTING_WAIT_COMPLETED;
    wait_body = "{\"jsonrpc\":\"2.0\",\"id\":1,\"result\":{\"ok\":true}}";
    last_params[0] = '\0';
    load_calls = 0;
    last_load_name[0] = '\0';
    mcp_dispatch_set_submit_hook(fake_submit);
    mcp_dispatch_set_wait_hook(fake_wait);
}

void tearDown(void) {
    release_bind_pool();
    mcp_rpc_envelope_cleanup(&env);
    mcp_auth_result_cleanup(&auth);
    mcp_dispatch_clear_hooks();
    cleanup_mcp_config(&test_cfg.mcp);
    app_config = NULL;
    mock_mhd_reset_all();
    mcp_stats_reset();
}

void test_mcp_dispatch_build_params_injects_hydrogen(void) {
    char *params;
    json_t *root;
    json_t *h;
    json_error_t err;

    parse_ok("{\"jsonrpc\":\"2.0\",\"id\":1,\"method\":\"ping\"}");
    params = mcp_dispatch_build_params(&env, &auth, "sess-1");
    TEST_ASSERT_NOT_NULL(params);
    root = json_loads(params, 0, &err);
    TEST_ASSERT_NOT_NULL(root);
    TEST_ASSERT_EQUAL_STRING("ping", json_string_value(json_object_get(root, "method")));
    h = json_object_get(root, "_hydrogen");
    TEST_ASSERT_NOT_NULL(h);
    TEST_ASSERT_EQUAL_STRING("user-1", json_string_value(json_object_get(h, "sub")));
    TEST_ASSERT_EQUAL_STRING("sess-1", json_string_value(json_object_get(h, "session_id")));
    TEST_ASSERT_EQUAL_STRING("hydrogen_jwt", json_string_value(json_object_get(h, "auth_kind")));
    TEST_ASSERT_EQUAL_STRING("2025-06-18", json_string_value(json_object_get(h, "protocol_version")));
    TEST_ASSERT_EQUAL_INT(MCP_MAX_RESULT_BYTES_DEFAULT,
                          (int)json_integer_value(json_object_get(h, "max_result_bytes")));
    TEST_ASSERT_EQUAL_INT(SCOREBOARD_RESULT_JSON_MAX,
                          (int)json_integer_value(json_object_get(h, "client_invoke_max_result_bytes")));
    TEST_ASSERT_NULL(json_object_get(h, "session"));
    json_decref(root);
    free(params);

    auth.session = json_object();
    TEST_ASSERT_NOT_NULL(auth.session);
    json_object_set_new(auth.session, "tree_id", json_integer(9));
    params = mcp_dispatch_build_params(&env, &auth, "sess-1");
    TEST_ASSERT_NOT_NULL(params);
    root = json_loads(params, 0, &err);
    TEST_ASSERT_NOT_NULL(root);
    h = json_object_get(root, "_hydrogen");
    TEST_ASSERT_EQUAL(9, json_integer_value(
        json_object_get(json_object_get(h, "session"), "tree_id")));
    json_decref(root);
    free(params);
}

void test_mcp_dispatch_build_params_result_caps(void) {
    char *params;
    json_t *root;
    json_t *h;
    json_error_t err;

    test_cfg.mcp.MaxResultBytes = 4096;
    test_cfg.scripting.ClientInvokeMaxResultBytes = 8192;
    parse_ok("{\"jsonrpc\":\"2.0\",\"id\":1,\"method\":\"ping\"}");
    params = mcp_dispatch_build_params(&env, &auth, "sess-1");
    TEST_ASSERT_NOT_NULL(params);
    root = json_loads(params, 0, &err);
    TEST_ASSERT_NOT_NULL(root);
    h = json_object_get(root, "_hydrogen");
    TEST_ASSERT_EQUAL_INT(4096, (int)json_integer_value(json_object_get(h, "max_result_bytes")));
    TEST_ASSERT_EQUAL_INT(8192,
                          (int)json_integer_value(json_object_get(h, "client_invoke_max_result_bytes")));
    json_decref(root);
    free(params);

    mcp_rpc_envelope_cleanup(&env);
    test_cfg.mcp.MaxResultBytes = MCP_MAX_RESULT_BYTES_DEFAULT;
    test_cfg.scripting.ClientInvokeMaxResultBytes = SCOREBOARD_RESULT_JSON_MAX + 1000;
    parse_ok("{\"jsonrpc\":\"2.0\",\"id\":2,\"method\":\"ping\"}");
    params = mcp_dispatch_build_params(&env, &auth, "sess-1");
    TEST_ASSERT_NOT_NULL(params);
    root = json_loads(params, 0, &err);
    TEST_ASSERT_NOT_NULL(root);
    h = json_object_get(root, "_hydrogen");
    TEST_ASSERT_EQUAL_INT(MCP_MAX_RESULT_BYTES_DEFAULT,
                          (int)json_integer_value(json_object_get(h, "max_result_bytes")));
    TEST_ASSERT_EQUAL_INT(SCOREBOARD_RESULT_JSON_MAX,
                          (int)json_integer_value(json_object_get(h, "client_invoke_max_result_bytes")));
    json_decref(root);
    free(params);
}

void test_mcp_dispatch_overload_does_not_enqueue(void) {
    McpMetrics snap;

    parse_ok("{\"jsonrpc\":\"2.0\",\"id\":1,\"method\":\"ping\"}");
    mcp_stats_add_rpc_in_flight(2);
    TEST_ASSERT_EQUAL(MHD_YES, mcp_dispatch_submit_protocol(
        (struct MHD_Connection *)&mock_conn, &test_cfg.mcp, &auth, &env, "s1"));
    TEST_ASSERT_EQUAL(200, test_cfg.mcp.OverloadStatus);
    TEST_ASSERT_EQUAL(MHD_HTTP_OK, mock_mhd_get_last_status_code());
    TEST_ASSERT_EQUAL_STRING(
        "{\"jsonrpc\":\"2.0\",\"id\":1,\"error\":{\"code\":-32000,\"message\":\"Overloaded\"}}",
        mock_mhd_get_last_body());
    TEST_ASSERT_FALSE(mock_mhd_header_name_added("WWW-Authenticate"));
    TEST_ASSERT_EQUAL(0, submit_calls);
    TEST_ASSERT_EQUAL(0, mock_mhd_get_suspend_count());
    mcp_collect_metrics(&snap);
    TEST_ASSERT_EQUAL_UINT64(2, snap.rpc_in_flight);
    TEST_ASSERT_EQUAL_UINT64(1, snap.rpc_failed);
}

void test_mcp_dispatch_overload_429_releases_limit(void) {
    McpAuthResult second;
    McpMetrics snap;
    int retry = 0;
    const char *reason = NULL;

    test_cfg.mcp.OverloadStatus = 429;
    test_cfg.mcp.CorsEnabled = true;
    test_cfg.mcp.CorsAllowedOrigins[0] = strdup("*");
    test_cfg.mcp.CorsAllowedOriginCount = 1;
    test_cfg.mcp.ConnectionMaxInFlight = 1;
    test_cfg.mcp.ConnectionPolicyAppliesToHydrogenJWT = true;
    auth.user_id = 42;
    free(auth.client_id);
    auth.client_id = strdup("client-a");
    mcp_limit_reset();
    TEST_ASSERT_TRUE(mcp_limit_reserve(&test_cfg.mcp, &auth, NULL, NULL));
    TEST_ASSERT_TRUE(auth.limit_held);

    parse_ok("{\"jsonrpc\":\"2.0\",\"id\":1,\"method\":\"ping\"}");
    mcp_stats_add_rpc_in_flight(2);
    TEST_ASSERT_EQUAL(MHD_YES, mcp_dispatch_submit_protocol(
        (struct MHD_Connection *)&mock_conn, &test_cfg.mcp, &auth, &env, "s1"));
    TEST_ASSERT_EQUAL(MHD_HTTP_TOO_MANY_REQUESTS, mock_mhd_get_last_status_code());
    TEST_ASSERT_TRUE(mock_mhd_header_was_added("Retry-After", "1"));
    TEST_ASSERT_FALSE(mock_mhd_header_name_added("WWW-Authenticate"));
    TEST_ASSERT_FALSE(mock_mhd_header_name_added("Mcp-Session-Id"));
    TEST_ASSERT_TRUE(mock_mhd_header_was_added("Access-Control-Allow-Origin", "*"));
    TEST_ASSERT_TRUE(mock_mhd_header_was_added(
        "Access-Control-Expose-Headers", "www-authenticate, mcp-session-id, retry-after"));
    TEST_ASSERT_EQUAL_STRING(
        "{\"error\":\"rate_limited\",\"reason\":\"overloaded\",\"retry_after\":1}",
        mock_mhd_get_last_body());
    TEST_ASSERT_EQUAL(0, submit_calls);
    TEST_ASSERT_TRUE(auth.limit_held);

    memset(&second, 0, sizeof(second));
    second.user_id = 42;
    second.kind = MCP_AUTH_KIND_HYDROGEN_JWT;
    second.client_id = strdup("client-a");
    TEST_ASSERT_FALSE(mcp_limit_reserve(&test_cfg.mcp, &second, &retry, &reason));
    TEST_ASSERT_EQUAL_STRING("concurrency", reason);
    TEST_ASSERT_EQUAL(1, retry);

    mcp_auth_result_cleanup(&auth);
    TEST_ASSERT_FALSE(auth.limit_held);
    TEST_ASSERT_TRUE(mcp_limit_reserve(&test_cfg.mcp, &second, NULL, NULL));
    TEST_ASSERT_TRUE(second.limit_held);
    mcp_auth_result_cleanup(&second);
    mcp_limit_reset();

    mcp_collect_metrics(&snap);
    TEST_ASSERT_EQUAL_UINT64(2, snap.rpc_in_flight);
    TEST_ASSERT_EQUAL_UINT64(1, snap.rpc_failed);
}

void test_mcp_dispatch_overload_log_once_per_ten_seconds(void) {
    int calls;

    mock_logging_reset_all();
    mcp_dispatch_note_overload(3, 2, (time_t)5000);
    TEST_ASSERT_TRUE(mock_logging_message_contains("MCP overloaded: in_flight=3 cap=2"));
    calls = mock_logging_get_call_count();
    mcp_dispatch_note_overload(4, 2, (time_t)5009);
    TEST_ASSERT_EQUAL(calls, mock_logging_get_call_count());
    mcp_dispatch_note_overload(5, 2, (time_t)5010);
    TEST_ASSERT_EQUAL(calls + 1, mock_logging_get_call_count());
    TEST_ASSERT_TRUE(mock_logging_message_contains("MCP overloaded: in_flight=5 cap=2"));
}

void test_mcp_dispatch_timeout_32603(void) {
    McpMetrics snap;

    parse_ok("{\"jsonrpc\":\"2.0\",\"id\":1,\"method\":\"ping\"}");
    wait_result = SCRIPTING_WAIT_TIMEOUT;
    wait_body = NULL;
    TEST_ASSERT_EQUAL(MHD_YES, mcp_dispatch_submit_protocol(
        (struct MHD_Connection *)&mock_conn, &test_cfg.mcp, &auth, &env, "s1"));
    TEST_ASSERT_EQUAL(1, mock_mhd_get_suspend_count());
    TEST_ASSERT_EQUAL(1, mock_mhd_get_resume_count());
    mcp_collect_metrics(&snap);
    TEST_ASSERT_EQUAL_UINT64(1, snap.dispatch_timeouts);
    TEST_ASSERT_EQUAL_UINT64(0, snap.rpc_in_flight);
    TEST_ASSERT_EQUAL_UINT64(1, snap.rpc_failed);
}

void test_mcp_dispatch_lua_error_32603(void) {
    parse_ok("{\"jsonrpc\":\"2.0\",\"id\":1,\"method\":\"ping\"}");
    wait_result = SCRIPTING_WAIT_FAILED;
    wait_body = NULL;
    TEST_ASSERT_EQUAL(MHD_YES, mcp_dispatch_submit_protocol(
        (struct MHD_Connection *)&mock_conn, &test_cfg.mcp, &auth, &env, "s1"));
    TEST_ASSERT_EQUAL(MHD_HTTP_OK, mock_mhd_get_last_status_code());
}

void test_mcp_dispatch_shutdown_32603(void) {
    parse_ok("{\"jsonrpc\":\"2.0\",\"id\":1,\"method\":\"ping\"}");
    wait_result = SCRIPTING_WAIT_SHUTDOWN;
    wait_body = NULL;
    TEST_ASSERT_EQUAL(MHD_YES, mcp_dispatch_submit_protocol(
        (struct MHD_Connection *)&mock_conn, &test_cfg.mcp, &auth, &env, "s1"));
    TEST_ASSERT_EQUAL(1, wait_calls);
}

void test_mcp_dispatch_success_suspends_and_resumes(void) {
    McpMetrics snap;

    parse_ok("{\"jsonrpc\":\"2.0\",\"id\":1,\"method\":\"tools/list\"}");
    TEST_ASSERT_EQUAL(MHD_YES, mcp_dispatch_submit_protocol(
        (struct MHD_Connection *)&mock_conn, &test_cfg.mcp, &auth, &env, "s1"));
    TEST_ASSERT_EQUAL(MHD_HTTP_OK, mock_mhd_get_last_status_code());
    TEST_ASSERT_EQUAL(1, submit_calls);
    TEST_ASSERT_EQUAL(1, wait_calls);
    TEST_ASSERT_EQUAL(1, mock_mhd_get_suspend_count());
    TEST_ASSERT_EQUAL(1, mock_mhd_get_resume_count());
    TEST_ASSERT_NOT_NULL(strstr(last_params, "\"method\":\"tools/list\""));
    TEST_ASSERT_NOT_NULL(strstr(last_params, "\"_hydrogen\""));
    mcp_collect_metrics(&snap);
    TEST_ASSERT_EQUAL_UINT64(1, snap.rpc_succeeded);
    TEST_ASSERT_EQUAL_UINT64(0, snap.rpc_in_flight);
}

void test_mcp_dispatch_in_flight_restored(void) {
    parse_ok("{\"jsonrpc\":\"2.0\",\"id\":1,\"method\":\"ping\"}");
    mcp_dispatch_set_submit_hook(NULL);
    TEST_ASSERT_EQUAL(MHD_YES, mcp_dispatch_submit_protocol(
        (struct MHD_Connection *)&mock_conn, &test_cfg.mcp, &auth, &env, "s1"));
    TEST_ASSERT_EQUAL_UINT64(0, mcp_stats_get_rpc_in_flight());
}

void test_mcp_dispatch_not_found_404(void) {
    parse_ok("{\"jsonrpc\":\"2.0\",\"id\":1,\"method\":\"ping\"}");
    free(test_cfg.mcp.Protocol);
    test_cfg.mcp.Protocol = strdup("Secret.Rce");
    mcp_dispatch_set_submit_hook(NULL);
    mcp_dispatch_set_load_source_hook(load_mcp_allowlist);
    TEST_ASSERT_EQUAL(MHD_YES, mcp_dispatch_submit_protocol(
        (struct MHD_Connection *)&mock_conn, &test_cfg.mcp, &auth, &env, "s1"));
    TEST_ASSERT_EQUAL(MHD_HTTP_NOT_FOUND, mock_mhd_get_last_status_code());
    TEST_ASSERT_EQUAL(0, submit_calls);
    TEST_ASSERT_EQUAL(0, mock_mhd_get_suspend_count());
    TEST_ASSERT_EQUAL(1, load_calls);
    TEST_ASSERT_EQUAL_STRING("Secret.Rce", last_load_name);
    TEST_ASSERT_EQUAL_UINT64(0, mcp_stats_get_rpc_in_flight());
}

void test_mcp_dispatch_not_allowed_404(void) {
    parse_ok("{\"jsonrpc\":\"2.0\",\"id\":1,\"method\":\"ping\"}");
    free(test_cfg.mcp.Protocol);
    test_cfg.mcp.Protocol = strdup("Api.Echo");
    mcp_dispatch_set_submit_hook(NULL);
    mcp_dispatch_set_load_source_hook(load_mcp_allowlist);
    TEST_ASSERT_EQUAL(MHD_YES, mcp_dispatch_submit_protocol(
        (struct MHD_Connection *)&mock_conn, &test_cfg.mcp, &auth, &env, "s1"));
    TEST_ASSERT_EQUAL(MHD_HTTP_NOT_FOUND, mock_mhd_get_last_status_code());
    TEST_ASSERT_EQUAL(0, submit_calls);
    TEST_ASSERT_EQUAL(0, mock_mhd_get_suspend_count());
    TEST_ASSERT_EQUAL(1, load_calls);
    TEST_ASSERT_EQUAL_STRING("Api.Echo", last_load_name);
    TEST_ASSERT_EQUAL_UINT64(0, mcp_stats_get_rpc_in_flight());
}

void test_mcp_dispatch_allowed_loads(void) {
    parse_ok("{\"jsonrpc\":\"2.0\",\"id\":1,\"method\":\"ping\"}");
    mcp_dispatch_set_load_source_hook(load_mcp_allowlist);
    TEST_ASSERT_EQUAL(MHD_YES, mcp_dispatch_submit_protocol(
        (struct MHD_Connection *)&mock_conn, &test_cfg.mcp, &auth, &env, "s1"));
    TEST_ASSERT_EQUAL(MHD_HTTP_OK, mock_mhd_get_last_status_code());
    TEST_ASSERT_EQUAL(1, load_calls);
    TEST_ASSERT_EQUAL_STRING("Mcp.Server", last_load_name);
    TEST_ASSERT_EQUAL(1, submit_calls);
    TEST_ASSERT_EQUAL(1, mock_mhd_get_suspend_count());
}

void test_mcp_dispatch_auth_kind_names(void) {
    TEST_ASSERT_EQUAL_STRING("hydrogen_jwt",
                             mcp_dispatch_auth_kind_name(MCP_AUTH_KIND_HYDROGEN_JWT));
    TEST_ASSERT_EQUAL_STRING("oidc_idp", mcp_dispatch_auth_kind_name(MCP_AUTH_KIND_OIDC_IDP));
    TEST_ASSERT_EQUAL_STRING("oidc_rp", mcp_dispatch_auth_kind_name(MCP_AUTH_KIND_OIDC_RP));
    TEST_ASSERT_EQUAL_STRING("none", mcp_dispatch_auth_kind_name(MCP_AUTH_KIND_NONE));
}

void test_mcp_dispatch_worker_cap_default(void) {
    AppConfig *saved = app_config;
    app_config = NULL;
    TEST_ASSERT_EQUAL(2, mcp_dispatch_worker_cap());
    app_config = saved;
    TEST_ASSERT_EQUAL(2, mcp_dispatch_worker_cap());
}

void test_mcp_dispatch_missing_protocol(void) {
    parse_ok("{\"jsonrpc\":\"2.0\",\"id\":1,\"method\":\"ping\"}");
    free(test_cfg.mcp.Protocol);
    test_cfg.mcp.Protocol = NULL;
    TEST_ASSERT_EQUAL(MHD_YES, mcp_dispatch_submit_protocol(
        (struct MHD_Connection *)&mock_conn, &test_cfg.mcp, &auth, &env, "s1"));
    TEST_ASSERT_EQUAL(0, submit_calls);
    TEST_ASSERT_EQUAL(MHD_HTTP_OK, mock_mhd_get_last_status_code());
}

void test_mcp_dispatch_build_params_oidc(void) {
    char *params;
    json_t *root;
    json_t *h;
    json_t *scopes;
    json_error_t err;
    char *scope0 = strdup("mcp.read");

    parse_ok("{\"jsonrpc\":\"2.0\",\"id\":1,\"method\":\"ping\",\"params\":{\"a\":1}}");
    auth.kind = MCP_AUTH_KIND_OIDC_IDP;
    auth.iss = strdup("https://idp.example");
    auth.database = strdup("demo");
    auth.scopes = &scope0;
    auth.scope_count = 1;
    params = mcp_dispatch_build_params(&env, &auth, "sess-oidc");
    TEST_ASSERT_NOT_NULL(params);
    root = json_loads(params, 0, &err);
    TEST_ASSERT_NOT_NULL(root);
    h = json_object_get(root, "_hydrogen");
    TEST_ASSERT_EQUAL_STRING("oidc_idp", json_string_value(json_object_get(h, "auth_kind")));
    TEST_ASSERT_EQUAL_STRING("https://idp.example", json_string_value(json_object_get(h, "iss")));
    TEST_ASSERT_EQUAL_STRING("demo", json_string_value(json_object_get(h, "database")));
    scopes = json_object_get(h, "scopes");
    TEST_ASSERT_TRUE(json_is_array(scopes));
    TEST_ASSERT_EQUAL_STRING("mcp.read", json_string_value(json_array_get(scopes, 0)));
    TEST_ASSERT_NULL(json_object_get(h, "user_id"));
    json_decref(root);
    free(params);

    auth.user_id = 4242;
    params = mcp_dispatch_build_params(&env, &auth, "sess-oidc");
    TEST_ASSERT_NOT_NULL(params);
    root = json_loads(params, 0, &err);
    TEST_ASSERT_NOT_NULL(root);
    h = json_object_get(root, "_hydrogen");
    TEST_ASSERT_EQUAL_INT(4242, (int)json_integer_value(json_object_get(h, "user_id")));
    json_decref(root);
    free(params);
    auth.user_id = 0;
    free(scope0);
    auth.scopes = NULL;
    auth.scope_count = 0;
}

void test_mcp_dispatch_null_connection(void) {
    parse_ok("{\"jsonrpc\":\"2.0\",\"id\":1,\"method\":\"ping\"}");
    TEST_ASSERT_EQUAL(MHD_NO, mcp_dispatch_submit_protocol(NULL, &test_cfg.mcp, &auth, &env, "s1"));
    TEST_ASSERT_EQUAL(MHD_NO, mcp_dispatch_submit_protocol(
        (struct MHD_Connection *)&mock_conn, &test_cfg.mcp, &auth, NULL, "s1"));
}

void test_mcp_dispatch_protocol_source_and_empty_name(void) {
    char *source;
    MCPConfig empty = {0};

    mcp_dispatch_set_protocol_source("-- protocol\nreturn 0\n");
    source = mcp_dispatch_load_protocol_source(&test_cfg.mcp);
    TEST_ASSERT_NOT_NULL(source);
    TEST_ASSERT_EQUAL_STRING("-- protocol\nreturn 0\n", source);
    free(source);
    mcp_dispatch_set_protocol_source(NULL);
    TEST_ASSERT_NULL(mcp_dispatch_load_protocol_source(&empty));
}

void test_mcp_dispatch_pat_session_binds_scoreboard(void) {
    QueueAttributes attrs;
    ScoreboardEntry *entry;

    memset(&attrs, 0, sizeof(attrs));
    scripting_init_state();
    g_bind_pool_on = true;
    TEST_ASSERT_NOT_NULL(scripting_scoreboard);
    g_bind_pool.registry = script_registry_create();
    TEST_ASSERT_NOT_NULL(g_bind_pool.registry);
    g_bind_pool.job_queue = queue_create_with_label("mcp_pat_bind_jobs", &attrs, SR_SCRIPTING);
    TEST_ASSERT_NOT_NULL(g_bind_pool.job_queue);
    queue_acquire(g_bind_pool.job_queue);
    g_bind_pool.worker_tids = NULL;
    g_bind_pool.worker_count = 0;
    scripting_workers = &g_bind_pool;

    auth.user_id = 9101;
    auth.database = strdup("Acuranzo");
    auth.session = json_object();
    TEST_ASSERT_NOT_NULL(auth.session);
    json_object_set_new(auth.session, "tree_id", json_integer(1));
    mcp_dispatch_set_submit_hook(NULL);
    mcp_dispatch_set_wait_hook(bind_session_wait);
    mcp_dispatch_set_protocol_source("return 0\n");
    parse_ok("{\"jsonrpc\":\"2.0\",\"id\":1,\"method\":\"tools/call\"}");

    TEST_ASSERT_EQUAL(MHD_YES, mcp_dispatch_submit_protocol(
        (struct MHD_Connection *)&mock_conn, &test_cfg.mcp, &auth, &env, "s1"));
    TEST_ASSERT_TRUE(g_bound_job[0] != '\0');
    entry = scoreboard_find(scripting_scoreboard, g_bound_job);
    TEST_ASSERT_NOT_NULL(entry);
    TEST_ASSERT_TRUE(entry->session_bound);
    TEST_ASSERT_EQUAL_INT(9101, entry->session_user_id);
    TEST_ASSERT_EQUAL_STRING("Acuranzo", entry->session_database);
    TEST_ASSERT_NOT_NULL(entry->session_json);
    TEST_ASSERT_NOT_NULL(strstr(entry->session_json, "\"tree_id\":1"));
    scoreboard_entry_free(entry);
}

int main(void) {
    UNITY_BEGIN();
    RUN_TEST(test_mcp_dispatch_build_params_injects_hydrogen);
    RUN_TEST(test_mcp_dispatch_build_params_result_caps);
    RUN_TEST(test_mcp_dispatch_overload_does_not_enqueue);
    RUN_TEST(test_mcp_dispatch_overload_429_releases_limit);
    RUN_TEST(test_mcp_dispatch_overload_log_once_per_ten_seconds);
    RUN_TEST(test_mcp_dispatch_timeout_32603);
    RUN_TEST(test_mcp_dispatch_lua_error_32603);
    RUN_TEST(test_mcp_dispatch_shutdown_32603);
    RUN_TEST(test_mcp_dispatch_success_suspends_and_resumes);
    RUN_TEST(test_mcp_dispatch_in_flight_restored);
    RUN_TEST(test_mcp_dispatch_not_found_404);
    RUN_TEST(test_mcp_dispatch_not_allowed_404);
    RUN_TEST(test_mcp_dispatch_allowed_loads);
    RUN_TEST(test_mcp_dispatch_auth_kind_names);
    RUN_TEST(test_mcp_dispatch_worker_cap_default);
    RUN_TEST(test_mcp_dispatch_missing_protocol);
    RUN_TEST(test_mcp_dispatch_build_params_oidc);
    RUN_TEST(test_mcp_dispatch_null_connection);
    RUN_TEST(test_mcp_dispatch_protocol_source_and_empty_name);
    RUN_TEST(test_mcp_dispatch_pat_session_binds_scoreboard);
    return UNITY_END();
}
