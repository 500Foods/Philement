/*
 * Unity Test File: load_mcp_config
 */

#include <src/hydrogen.h>
#include <unity.h>

#include <string.h>

#include <src/config/config_mcp.h>
#include <src/config/config.h>
#include <unity/mocks/mock_logging.h>

bool load_mcp_config(json_t *root, AppConfig *config);
void cleanup_mcp_config(MCPConfig *config);
void dump_mcp_config(const MCPConfig *config);
bool initialize_config_defaults(AppConfig *config);

void test_load_mcp_config_null_config(void);
void test_load_mcp_config_null_root(void);
void test_load_mcp_config_missing_section(void);
void test_load_mcp_config_full_custom(void);
void test_load_mcp_config_invalid_port(void);
void test_load_mcp_config_interface_any(void);
void test_cleanup_mcp_config_null(void);
void test_dump_mcp_config_null(void);
void test_dump_mcp_config_smoke(void);
void test_mcp_config_apply_defaults_null(void);
void test_load_mcp_config_discovery_and_cors(void);
void test_load_mcp_config_discovery_rejected(void);
void test_load_mcp_config_oauth_binding(void);
void test_load_mcp_config_overload_status(void);
void test_load_mcp_config_connection_limits(void);
void test_load_mcp_config_limiter_slots(void);

static bool load_one_mcp_key(AppConfig *config, const char *key, json_t *value) {
    json_t *root = json_object();
    json_t *mcp = json_object();
    bool ok;

    memset(config, 0, sizeof(*config));
    if (!root || !mcp || !initialize_config_defaults(config)) {
        json_decref(value);
        json_decref(mcp);
        json_decref(root);
        cleanup_mcp_config(&config->mcp);
        return false;
    }
    json_object_set_new(mcp, key, value);
    json_object_set_new(root, "MCP", mcp);
    ok = load_mcp_config(root, config);
    json_decref(root);
    return ok;
}

void setUp(void) {
    mock_logging_reset_all();
}

void tearDown(void) {
}

void test_load_mcp_config_null_config(void) {
    json_t *root = json_object();

    TEST_ASSERT_FALSE(load_mcp_config(root, NULL));

    json_decref(root);
}

void test_load_mcp_config_null_root(void) {
    AppConfig config = {0};

    TEST_ASSERT_TRUE(initialize_config_defaults(&config));
    TEST_ASSERT_TRUE(load_mcp_config(NULL, &config));
    TEST_ASSERT_FALSE(config.mcp.Enabled);
    TEST_ASSERT_EQUAL_STRING("127.0.0.1", config.mcp.Interface);
    TEST_ASSERT_EQUAL(3100, config.mcp.Port);
    TEST_ASSERT_EQUAL_STRING("/mcp", config.mcp.Path);
    TEST_ASSERT_NULL(config.mcp.Protocol);
    TEST_ASSERT_TRUE(config.mcp.RequireJWT);
    TEST_ASSERT_TRUE(config.mcp.AcceptHydrogenJWT);
    TEST_ASSERT_FALSE(config.mcp.AcceptOidcIdP);
    TEST_ASSERT_FALSE(config.mcp.AcceptOidcRp);
    TEST_ASSERT_EQUAL(4, config.mcp.ThreadPoolSize);
    TEST_ASSERT_EQUAL(1000, config.mcp.MaxConnections);
    TEST_ASSERT_EQUAL(1000, config.mcp.MaxConnectionsPerIP);
    TEST_ASSERT_EQUAL(300, config.mcp.ConnectionTimeout);
    TEST_ASSERT_EQUAL(1048576, config.mcp.MaxBodyBytes);
    TEST_ASSERT_EQUAL(MCP_MAX_RESULT_BYTES_DEFAULT, config.mcp.MaxResultBytes);
    TEST_ASSERT_EQUAL(0, config.mcp.AllowedOriginCount);
    TEST_ASSERT_FALSE(config.mcp.StatelessSessions);
    TEST_ASSERT_FALSE(config.mcp.CorsEnabled);
    TEST_ASSERT_NULL(config.mcp.MetadataUrl);
    TEST_ASSERT_EQUAL(0, config.mcp.ChallengeScopeCount);
    TEST_ASSERT_EQUAL(0, config.mcp.CorsAllowedOriginCount);
    TEST_ASSERT_FALSE(config.mcp.RequireAudience);
    TEST_ASSERT_EQUAL(0, config.mcp.OidcAccountQueryRef);
    TEST_ASSERT_EQUAL(0, config.mcp.ConnectionPolicyQueryRef);
    TEST_ASSERT_EQUAL(0, config.mcp.ConnectionMaxInFlight);
    TEST_ASSERT_EQUAL(0, config.mcp.ConnectionRatePerMinute);
    TEST_ASSERT_EQUAL_STRING("account_client", config.mcp.ConnectionLimitScope);
    TEST_ASSERT_EQUAL_STRING("", config.mcp.ConnectionReplaceUrl);
    TEST_ASSERT_FALSE(config.mcp.ExemptPatFromClaims);
    TEST_ASSERT_FALSE(config.mcp.OidcProvisionOnFirstUse);
    TEST_ASSERT_EQUAL_STRING("", config.mcp.OidcProvider);
    TEST_ASSERT_TRUE(config.mcp.OidcRequireEmailVerified);
    TEST_ASSERT_FALSE(config.mcp.ConnectionPolicyAppliesToHydrogenJWT);
    TEST_ASSERT_EQUAL(200, config.mcp.OverloadStatus);
    TEST_ASSERT_EQUAL(32768, config.mcp.LimiterSlots);

    cleanup_mcp_config(&config.mcp);
}

void test_load_mcp_config_missing_section(void) {
    AppConfig config = {0};
    json_t *root = json_object();

    initialize_config_defaults(&config);
    TEST_ASSERT_TRUE(load_mcp_config(root, &config));
    TEST_ASSERT_FALSE(config.mcp.Enabled);
    TEST_ASSERT_EQUAL(3100, config.mcp.Port);
    TEST_ASSERT_EQUAL(200, config.mcp.OverloadStatus);

    json_decref(root);
    cleanup_mcp_config(&config.mcp);
}

void test_load_mcp_config_full_custom(void) {
    AppConfig config = {0};
    json_t *root = json_object();
    json_t *mcp = json_object();
    json_t *origins = json_array();
    json_t *scopes = json_array();

    initialize_config_defaults(&config);

    json_object_set_new(mcp, "Enabled", json_true());
    json_object_set_new(mcp, "Interface", json_string("127.0.0.1"));
    json_object_set_new(mcp, "Port", json_integer(3101));
    json_object_set_new(mcp, "Path", json_string("/mcp"));
    json_object_set_new(mcp, "Protocol", json_string("Mcp.Server"));
    json_object_set_new(mcp, "RequireJWT", json_true());
    json_object_set_new(mcp, "AcceptHydrogenJWT", json_true());
    json_object_set_new(mcp, "AcceptOidcIdP", json_true());
    json_object_set_new(mcp, "AcceptOidcRp", json_false());
    json_object_set_new(mcp, "Resource", json_string("http://127.0.0.1:3101/mcp"));
    json_object_set_new(mcp, "Database", json_string("Acuranzo"));
    json_object_set_new(mcp, "MaxBodyBytes", json_integer(2048));
    json_object_set_new(mcp, "MaxResultBytes", json_integer(4096));
    json_object_set_new(mcp, "RequestTimeoutSeconds", json_integer(15));
    json_object_set_new(mcp, "ThreadPoolSize", json_integer(8));
    json_object_set_new(mcp, "MaxConnections", json_integer(10));
    json_object_set_new(mcp, "MaxConnectionsPerIP", json_integer(4));
    json_object_set_new(mcp, "ConnectionTimeout", json_integer(30));
    json_object_set_new(mcp, "SessionIdleTimeoutSeconds", json_integer(60));
    json_object_set_new(mcp, "MaxSessions", json_integer(16));
    json_array_append_new(origins, json_string("http://localhost:3000"));
    json_object_set_new(mcp, "AllowedOrigins", origins);
    json_array_append_new(scopes, json_string("mcp"));
    json_object_set_new(mcp, "RequiredScopes", scopes);
    json_object_set_new(root, "MCP", mcp);

    TEST_ASSERT_TRUE(load_mcp_config(root, &config));
    TEST_ASSERT_TRUE(config.mcp.Enabled);
    TEST_ASSERT_EQUAL(3101, config.mcp.Port);
    TEST_ASSERT_EQUAL_STRING("Mcp.Server", config.mcp.Protocol);
    TEST_ASSERT_TRUE(config.mcp.AcceptOidcIdP);
    TEST_ASSERT_EQUAL(8, config.mcp.ThreadPoolSize);
    TEST_ASSERT_EQUAL(10, config.mcp.MaxConnections);
    TEST_ASSERT_EQUAL(4, config.mcp.MaxConnectionsPerIP);
    TEST_ASSERT_EQUAL(30, config.mcp.ConnectionTimeout);
    TEST_ASSERT_TRUE(config.mcp.RequireAudience);
    TEST_ASSERT_EQUAL(1, config.mcp.AllowedOriginCount);
    TEST_ASSERT_EQUAL_STRING("http://localhost:3000", config.mcp.AllowedOrigins[0]);
    TEST_ASSERT_EQUAL(1, config.mcp.RequiredScopeCount);
    TEST_ASSERT_EQUAL_STRING("mcp", config.mcp.RequiredScopes[0]);
    TEST_ASSERT_EQUAL(16, config.mcp.MaxSessions);

    json_decref(root);
    cleanup_mcp_config(&config.mcp);
}

void test_load_mcp_config_invalid_port(void) {
    AppConfig config = {0};
    json_t *root = json_object();
    json_t *mcp = json_object();

    initialize_config_defaults(&config);
    json_object_set_new(mcp, "Port", json_integer(70000));
    json_object_set_new(root, "MCP", mcp);

    TEST_ASSERT_FALSE(load_mcp_config(root, &config));

    json_decref(root);
    cleanup_mcp_config(&config.mcp);
}

void test_load_mcp_config_interface_any(void) {
    AppConfig config = {0};
    json_t *root = json_object();
    json_t *mcp = json_object();

    initialize_config_defaults(&config);
    json_object_set_new(mcp, "Interface", json_string("0.0.0.0"));
    json_object_set_new(root, "MCP", mcp);

    TEST_ASSERT_TRUE(load_mcp_config(root, &config));
    TEST_ASSERT_EQUAL_STRING("0.0.0.0", config.mcp.Interface);

    json_decref(root);
    cleanup_mcp_config(&config.mcp);
}

void test_cleanup_mcp_config_null(void) {
    cleanup_mcp_config(NULL);
}

void test_dump_mcp_config_null(void) {
    dump_mcp_config(NULL);
}

void test_dump_mcp_config_smoke(void) {
    AppConfig config = {0};

    initialize_config_defaults(&config);
    dump_mcp_config(&config.mcp);
    TEST_ASSERT_TRUE(mock_logging_message_contains("MaxConnections: 1000"));
    TEST_ASSERT_TRUE(mock_logging_message_contains("MaxConnectionsPerIP: 1000"));
    TEST_ASSERT_TRUE(mock_logging_message_contains("ConnectionTimeout: 300"));
    TEST_ASSERT_TRUE(mock_logging_message_contains("LimiterSlots: 32768"));
    cleanup_mcp_config(&config.mcp);
}

void test_load_mcp_config_connection_limits(void) {
    AppConfig config;

    TEST_ASSERT_TRUE(load_one_mcp_key(&config, "MaxConnections", json_integer(1)));
    TEST_ASSERT_EQUAL(1, config.mcp.MaxConnections);
    TEST_ASSERT_EQUAL(1000, config.mcp.MaxConnectionsPerIP);
    TEST_ASSERT_EQUAL(300, config.mcp.ConnectionTimeout);
    cleanup_mcp_config(&config.mcp);

    TEST_ASSERT_TRUE(load_one_mcp_key(&config, "MaxConnections", json_integer(10000)));
    TEST_ASSERT_EQUAL(10000, config.mcp.MaxConnections);
    cleanup_mcp_config(&config.mcp);

    TEST_ASSERT_TRUE(load_one_mcp_key(&config, "MaxConnectionsPerIP", json_integer(1)));
    TEST_ASSERT_EQUAL(1, config.mcp.MaxConnectionsPerIP);
    cleanup_mcp_config(&config.mcp);

    TEST_ASSERT_TRUE(load_one_mcp_key(&config, "MaxConnectionsPerIP", json_integer(10000)));
    TEST_ASSERT_EQUAL(10000, config.mcp.MaxConnectionsPerIP);
    cleanup_mcp_config(&config.mcp);

    TEST_ASSERT_TRUE(load_one_mcp_key(&config, "ConnectionTimeout", json_integer(0)));
    TEST_ASSERT_EQUAL(0, config.mcp.ConnectionTimeout);
    cleanup_mcp_config(&config.mcp);

    TEST_ASSERT_TRUE(load_one_mcp_key(&config, "ConnectionTimeout", json_integer(3600)));
    TEST_ASSERT_EQUAL(3600, config.mcp.ConnectionTimeout);
    cleanup_mcp_config(&config.mcp);

    mock_logging_reset_all();
    TEST_ASSERT_FALSE(load_one_mcp_key(&config, "MaxConnections", json_integer(0)));
    TEST_ASSERT_TRUE(mock_logging_message_contains("MCP.MaxConnections must be between"));
    cleanup_mcp_config(&config.mcp);

    mock_logging_reset_all();
    TEST_ASSERT_FALSE(load_one_mcp_key(&config, "MaxConnectionsPerIP", json_integer(0)));
    TEST_ASSERT_TRUE(mock_logging_message_contains("MCP.MaxConnectionsPerIP must be between"));
    cleanup_mcp_config(&config.mcp);

    mock_logging_reset_all();
    TEST_ASSERT_FALSE(load_one_mcp_key(&config, "MaxConnections", json_integer(-1)));
    TEST_ASSERT_TRUE(mock_logging_message_contains(
        "MCP.MaxConnections must be a non-negative integer in range"));
    cleanup_mcp_config(&config.mcp);

    mock_logging_reset_all();
    TEST_ASSERT_FALSE(load_one_mcp_key(&config, "MaxConnections", json_integer(10001)));
    TEST_ASSERT_TRUE(mock_logging_message_contains(
        "MCP.MaxConnections must be a non-negative integer in range"));
    cleanup_mcp_config(&config.mcp);

    mock_logging_reset_all();
    TEST_ASSERT_FALSE(load_one_mcp_key(&config, "ConnectionTimeout", json_integer(3601)));
    TEST_ASSERT_TRUE(mock_logging_message_contains("MCP.ConnectionTimeout must be between 0 and"));
    cleanup_mcp_config(&config.mcp);

    mock_logging_reset_all();
    TEST_ASSERT_FALSE(load_one_mcp_key(&config, "MaxConnections", json_string("1000")));
    TEST_ASSERT_TRUE(mock_logging_message_contains(
        "MCP.MaxConnections must be a non-negative integer in range"));
    cleanup_mcp_config(&config.mcp);

    mock_logging_reset_all();
    TEST_ASSERT_FALSE(load_one_mcp_key(&config, "ConnectionTimeout", json_real(1.5)));
    TEST_ASSERT_TRUE(mock_logging_message_contains(
        "MCP.ConnectionTimeout must be a non-negative integer in range"));
    cleanup_mcp_config(&config.mcp);

    mock_logging_reset_all();
    TEST_ASSERT_FALSE(load_one_mcp_key(&config, "MaxConnectionsPerIP", json_integer(4294967296LL)));
    TEST_ASSERT_TRUE(mock_logging_message_contains(
        "MCP.MaxConnectionsPerIP must be a non-negative integer in range"));
    cleanup_mcp_config(&config.mcp);

    mock_logging_reset_all();
    TEST_ASSERT_FALSE(load_one_mcp_key(&config, "MaxConnections", json_true()));
    TEST_ASSERT_TRUE(mock_logging_message_contains(
        "MCP.MaxConnections must be a non-negative integer in range"));
    cleanup_mcp_config(&config.mcp);
}

void test_mcp_config_apply_defaults_null(void) {
    mcp_config_apply_defaults(NULL);
}

void test_load_mcp_config_discovery_and_cors(void) {
    AppConfig config = {0};
    json_t *root = json_object();
    json_t *mcp = json_object();
    json_t *scopes = json_array();
    json_t *challenge = json_array();
    json_t *cors = json_array();

    initialize_config_defaults(&config);
    json_object_set_new(mcp, "MetadataUrl", json_string("https://www.500nodes.com/.well-known/oauth-protected-resource/amanapada/mcp"));
    json_object_set_new(mcp, "MetadataPath", json_string("/custom/prm"));
    json_array_append_new(scopes, json_string("amanapada:mcp"));
    json_array_append_new(scopes, json_string("offline_access"));
    json_object_set_new(mcp, "ScopesSupported", scopes);
    json_array_append_new(challenge, json_string("amanapada:mcp"));
    json_object_set_new(mcp, "ChallengeScopes", challenge);
    json_object_set_new(mcp, "CorsEnabled", json_true());
    json_array_append_new(cors, json_string("*"));
    json_array_append_new(cors, json_string("https://browser.example:8443"));
    json_object_set_new(mcp, "CorsAllowedOrigins", cors);
    json_object_set_new(root, "MCP", mcp);

    TEST_ASSERT_TRUE(load_mcp_config(root, &config));
    TEST_ASSERT_EQUAL_STRING("https://www.500nodes.com/.well-known/oauth-protected-resource/amanapada/mcp",
                             config.mcp.MetadataUrl);
    TEST_ASSERT_EQUAL_STRING("/custom/prm", config.mcp.MetadataPath);
    TEST_ASSERT_EQUAL(2, config.mcp.ScopesSupportedCount);
    TEST_ASSERT_EQUAL_STRING("offline_access", config.mcp.ScopesSupported[1]);
    TEST_ASSERT_EQUAL(1, config.mcp.ChallengeScopeCount);
    TEST_ASSERT_TRUE(config.mcp.CorsEnabled);
    TEST_ASSERT_EQUAL(2, config.mcp.CorsAllowedOriginCount);
    TEST_ASSERT_TRUE(mcp_config_http_url_ok("http://127.0.0.1/prm"));
    TEST_ASSERT_TRUE(mcp_config_scope_token_ok("amanapada:mcp"));
    TEST_ASSERT_FALSE(mcp_config_scope_token_ok("has space"));
    TEST_ASSERT_TRUE(mcp_config_cors_origin_ok("*"));
    TEST_ASSERT_FALSE(mcp_config_cors_origin_ok("http://browser.example"));
    TEST_ASSERT_FALSE(mcp_config_cors_origin_ok("https://"));
    TEST_ASSERT_TRUE(mcp_config_cors_origin_ok("https://browser.example"));

    json_decref(root);
    cleanup_mcp_config(&config.mcp);
}

void test_load_mcp_config_discovery_rejected(void) {
    AppConfig config = {0};
    json_t *root = json_object();
    json_t *mcp = json_object();

    initialize_config_defaults(&config);
    json_object_set_new(mcp, "MetadataUrl", json_string("ftp://bad.example/prm"));
    json_object_set_new(root, "MCP", mcp);
    TEST_ASSERT_FALSE(load_mcp_config(root, &config));
    json_decref(root);
    cleanup_mcp_config(&config.mcp);

    root = json_object();
    mcp = json_object();
    initialize_config_defaults(&config);
    json_object_set_new(mcp, "MetadataPath", json_string("mcp"));
    json_object_set_new(root, "MCP", mcp);
    TEST_ASSERT_FALSE(load_mcp_config(root, &config));
    json_decref(root);
    cleanup_mcp_config(&config.mcp);

    root = json_object();
    mcp = json_object();
    {
        json_t *cors = json_array();
        initialize_config_defaults(&config);
        json_array_append_new(cors, json_string("https://ok.example/path"));
        json_object_set_new(mcp, "CorsAllowedOrigins", cors);
        json_object_set_new(root, "MCP", mcp);
        TEST_ASSERT_FALSE(load_mcp_config(root, &config));
        json_decref(root);
        cleanup_mcp_config(&config.mcp);
    }
}

static void expect_reject(json_t *root) {
    AppConfig config = {0};

    initialize_config_defaults(&config);
    TEST_ASSERT_FALSE(load_mcp_config(root, &config));
    json_decref(root);
    cleanup_mcp_config(&config.mcp);
}

void test_load_mcp_config_overload_status(void) {
    AppConfig config = {0};
    json_t *root = json_object();
    json_t *mcp = json_object();

    initialize_config_defaults(&config);
    json_object_set_new(mcp, "OverloadStatus", json_integer(429));
    json_object_set_new(root, "MCP", mcp);
    TEST_ASSERT_TRUE(load_mcp_config(root, &config));
    TEST_ASSERT_EQUAL(429, config.mcp.OverloadStatus);
    json_decref(root);
    cleanup_mcp_config(&config.mcp);

    root = json_object();
    mcp = json_object();
    initialize_config_defaults(&config);
    json_object_set_new(mcp, "OverloadStatus", json_integer(200));
    json_object_set_new(root, "MCP", mcp);
    TEST_ASSERT_TRUE(load_mcp_config(root, &config));
    TEST_ASSERT_EQUAL(200, config.mcp.OverloadStatus);
    json_decref(root);
    cleanup_mcp_config(&config.mcp);

    root = json_object();
    mcp = json_object();
    json_object_set_new(mcp, "OverloadStatus", json_integer(201));
    json_object_set_new(root, "MCP", mcp);
    expect_reject(root);

    root = json_object();
    mcp = json_object();
    json_object_set_new(mcp, "OverloadStatus", json_integer(0));
    json_object_set_new(root, "MCP", mcp);
    expect_reject(root);
}

void test_load_mcp_config_oauth_binding(void) {
    AppConfig config = {0};
    json_t *root = json_object();
    json_t *mcp = json_object();
    json_t *oidc;
    json_t *providers;
    json_t *provider;

    initialize_config_defaults(&config);
    json_object_set_new(mcp, "AcceptOidcIdP", json_true());
    json_object_set_new(mcp, "Resource", json_string("https://www.500nodes.com/amanapada/mcp"));
    json_object_set_new(mcp, "RequireAudience", json_false());
    json_object_set_new(root, "MCP", mcp);
    TEST_ASSERT_TRUE(load_mcp_config(root, &config));
    TEST_ASSERT_FALSE(config.mcp.RequireAudience);
    json_decref(root);
    cleanup_mcp_config(&config.mcp);

    root = json_object();
    mcp = json_object();
    initialize_config_defaults(&config);
    json_object_set_new(mcp, "AcceptOidcRp", json_true());
    json_object_set_new(mcp, "Resource", json_string("https://www.500nodes.com/amanapada/mcp"));
    json_object_set_new(root, "MCP", mcp);
    TEST_ASSERT_TRUE(load_mcp_config(root, &config));
    TEST_ASSERT_TRUE(config.mcp.RequireAudience);
    json_decref(root);
    cleanup_mcp_config(&config.mcp);

    root = json_object();
    mcp = json_object();
    json_object_set_new(mcp, "ConnectionMaxInFlight", json_integer(65));
    json_object_set_new(root, "MCP", mcp);
    expect_reject(root);

    root = json_object();
    mcp = json_object();
    json_object_set_new(mcp, "ConnectionRatePerMinute", json_integer(-1));
    json_object_set_new(root, "MCP", mcp);
    expect_reject(root);

    root = json_object();
    mcp = json_object();
    json_object_set_new(mcp, "ConnectionReplaceUrl", json_string("http://example.com/replace"));
    json_object_set_new(root, "MCP", mcp);
    expect_reject(root);

    root = json_object();
    mcp = json_object();
    json_object_set_new(mcp, "ConnectionLimitScope", json_string("*"));
    json_object_set_new(root, "MCP", mcp);
    expect_reject(root);

    root = json_object();
    mcp = json_object();
    json_object_set_new(mcp, "OidcProvisionOnFirstUse", json_true());
    json_object_set_new(root, "MCP", mcp);
    expect_reject(root);

    root = json_object();
    mcp = json_object();
    json_object_set_new(mcp, "AcceptOidcRp", json_true());
    json_object_set_new(mcp, "Database", json_string("Acuranzo"));
    json_object_set_new(mcp, "OidcProvisionOnFirstUse", json_true());
    json_object_set_new(mcp, "OidcProvider", json_string("missing"));
    json_object_set_new(root, "MCP", mcp);
    expect_reject(root);

    root = json_object();
    mcp = json_object();
    provider = json_object();
    providers = json_array();
    oidc = json_object();
    initialize_config_defaults(&config);
    json_object_set_new(provider, "Name", json_string("amanapada"));
    json_array_append_new(providers, provider);
    json_object_set_new(oidc, "Providers", providers);
    json_object_set_new(root, "OIDC_RP", oidc);
    json_object_set_new(mcp, "AcceptOidcRp", json_true());
    json_object_set_new(mcp, "Database", json_string("Acuranzo"));
    json_object_set_new(mcp, "OidcProvisionOnFirstUse", json_true());
    json_object_set_new(mcp, "OidcProvider", json_string("amanapada"));
    json_object_set_new(mcp, "ConnectionPolicyQueryRef", json_integer(4652));
    json_object_set_new(mcp, "ConnectionMaxInFlight", json_integer(4));
    json_object_set_new(mcp, "ConnectionRatePerMinute", json_integer(120));
    json_object_set_new(mcp, "ConnectionRateBurst", json_integer(0));
    json_object_set_new(mcp, "ConnectionReplaceUrl",
                        json_string("https://www.500nodes.com/amanapada/?mcp_connections=1"));
    json_object_set_new(root, "MCP", mcp);
    TEST_ASSERT_TRUE(load_mcp_config(root, &config));
    TEST_ASSERT_TRUE(config.mcp.OidcProvisionOnFirstUse);
    TEST_ASSERT_EQUAL_STRING("amanapada", config.mcp.OidcProvider);
    TEST_ASSERT_EQUAL(4652, config.mcp.ConnectionPolicyQueryRef);
    TEST_ASSERT_EQUAL(4, config.mcp.ConnectionMaxInFlight);
    TEST_ASSERT_EQUAL(0, config.mcp.ConnectionRateBurst);
    TEST_ASSERT_TRUE(mcp_config_https_url_ok(config.mcp.ConnectionReplaceUrl));
    TEST_ASSERT_TRUE(mcp_config_https_url_ok(""));
    TEST_ASSERT_FALSE(mcp_config_https_url_ok("https://"));
    TEST_ASSERT_TRUE(mcp_config_limit_scope_ok("account"));
    TEST_ASSERT_FALSE(mcp_config_limit_scope_ok("account_client_extra"));
    TEST_ASSERT_TRUE(mcp_config_provider_named(root, ""));
    TEST_ASSERT_FALSE(mcp_config_provider_named(root, "other"));
    json_decref(root);
    cleanup_mcp_config(&config.mcp);
}

static void expect_limiter_reject(json_t *value) {
    AppConfig config;

    mock_logging_reset_all();
    TEST_ASSERT_FALSE(load_one_mcp_key(&config, "LimiterSlots", value));
    TEST_ASSERT_EQUAL(32768, config.mcp.LimiterSlots);
    TEST_ASSERT_TRUE(mock_logging_message_contains(
        "MCP.LimiterSlots must be an integer from 128 to 65536"));
    cleanup_mcp_config(&config.mcp);
}

void test_load_mcp_config_limiter_slots(void) {
    AppConfig config;
    json_t *root;
    json_t *mcp;
    const json_int_t goods[3] = {128, 1024, 65536};
    size_t i;

    for (i = 0; i < sizeof(goods) / sizeof(goods[0]); i++) {
        TEST_ASSERT_TRUE(load_one_mcp_key(&config, "LimiterSlots", json_integer(goods[i])));
        TEST_ASSERT_EQUAL((int)goods[i], config.mcp.LimiterSlots);
        cleanup_mcp_config(&config.mcp);
    }

    expect_limiter_reject(json_integer(-1));
    expect_limiter_reject(json_integer(0));
    expect_limiter_reject(json_integer(127));
    expect_limiter_reject(json_integer(65537));
    expect_limiter_reject(json_integer((json_int_t)4294967296LL));
    expect_limiter_reject(json_string("32768"));
    expect_limiter_reject(json_real(32768.5));
    expect_limiter_reject(json_true());
    expect_limiter_reject(json_null());

    TEST_ASSERT_TRUE(load_one_mcp_key(&config, "LimiterSlots", json_integer(4096)));
    TEST_ASSERT_EQUAL(4096, config.mcp.LimiterSlots);
    root = json_object();
    mcp = json_object();
    json_object_set_new(root, "MCP", mcp);
    TEST_ASSERT_TRUE(load_mcp_config(root, &config));
    TEST_ASSERT_EQUAL(32768, config.mcp.LimiterSlots);
    json_decref(root);
    cleanup_mcp_config(&config.mcp);
}

int main(void) {
    UNITY_BEGIN();
    RUN_TEST(test_load_mcp_config_null_config);
    RUN_TEST(test_load_mcp_config_null_root);
    RUN_TEST(test_load_mcp_config_missing_section);
    RUN_TEST(test_load_mcp_config_full_custom);
    RUN_TEST(test_load_mcp_config_invalid_port);
    RUN_TEST(test_load_mcp_config_interface_any);
    RUN_TEST(test_cleanup_mcp_config_null);
    RUN_TEST(test_dump_mcp_config_null);
    RUN_TEST(test_dump_mcp_config_smoke);
    RUN_TEST(test_mcp_config_apply_defaults_null);
    RUN_TEST(test_load_mcp_config_discovery_and_cors);
    RUN_TEST(test_load_mcp_config_discovery_rejected);
    RUN_TEST(test_load_mcp_config_oauth_binding);
    RUN_TEST(test_load_mcp_config_overload_status);
    RUN_TEST(test_load_mcp_config_connection_limits);
    RUN_TEST(test_load_mcp_config_limiter_slots);
    return UNITY_END();
}
