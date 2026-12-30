#include <src/hydrogen.h>
#include <unity.h>

#define USE_MOCK_LIBMICROHTTPD
#define USE_MOCK_AUTH_SERVICE_JWT

#include <unity/mocks/mock_libmicrohttpd.h>
#include <unity/mocks/mock_auth_service_jwt.h>
#include <src/mcp/mcp_auth.h>
#include <src/mcp/mcp_bind.h>
#include <src/mcp/mcp_http.h>
#include <src/mcp/mcp_limits.h>
#include <src/mcp/mcp_prm.h>
#include <src/mcp/mcp_stats.h>
#include <src/config/config_mcp.h>
#include <src/config/config_databases.h>
#include <src/api/auth/auth_service_database.h>
#include <src/api/auth/tokens/tokens.h>
#include <src/api/auth/oidc_rp/oidc_rp_discovery.h>
#include <src/api/auth/oidc_rp/oidc_rp_http.h>

static AppConfig test_app;
static struct { int dummy; } mock_conn;

void test_validate_bearer_missing(void);
void test_validate_bearer_malformed(void);
void test_validate_bearer_reserved_hydrogen(void);
void test_validate_bearer_bad_hydrogen_jwt(void);
void test_validate_bearer_expired_hydrogen_jwt(void);
void test_validate_bearer_unavailable_hydrogen_jwt(void);
void test_validate_bearer_happy_hydrogen_jwt(void);
void test_validate_bearer_require_jwt_false(void);
void test_validate_bearer_idp_reject(void);
void test_validate_bearer_idp_accept(void);
void test_validate_bearer_rp_reject(void);
void test_validate_bearer_rp_accept(void);
void test_validate_bearer_aud_mismatch(void);
void test_validate_bearer_scope_mismatch(void);
void test_try_hydrogen_aud_mismatch(void);
void test_try_hydrogen_aud_match(void);
void test_try_hydrogen_login_aud_app_id(void);
void test_try_hydrogen_chat_aud_rejected(void);
void test_www_authenticate_and_prm_shape(void);
void test_send_unauthorized_header(void);
void test_prm_rp_issuers(void);
void test_auth_resource_explicit(void);
void test_prm_metadata_empty_resource(void);
void test_prm_metadata_uses_resource_path(void);
void test_body_params_hydrogen(void);
void test_validate_null_cfg(void);
void test_scopes_and_aud_helpers(void);
void test_copy_oidc_and_cleanup_null(void);
void test_try_hydrogen_no_bearer(void);
void test_rp_hook_aud_and_scope(void);
void test_rp_no_app(void);
void test_derived_resource(void);
void test_send_unauthorized_create_fail(void);
void test_hydrogen_jwt_empty_database(void);
void test_idp_no_hook_no_context(void);
void test_idp_issuer_mismatch(void);
void test_idp_hook_fail_with_claims(void);
void test_idp_copy_fails_no_sub(void);
void test_try_one_rp_discovery_fail(void);
void test_try_one_rp_split_and_header_and_sig(void);
void test_try_oidc_rp_provider_loop(void);
void test_pat_no_claim_params_leaves_session_empty(void);
void test_pat_binds_session_claims(void);
void test_pat_accepts_empty_session_object(void);
void test_pat_refuses_when_claims_query_fails(void);
void test_pat_refuses_non_positive_sub(void);
void test_pat_user_id_only_skips_session_query(void);
void test_pat_unknown_grant_is_not_claims(void);
void test_aud_required_rejects_empty(void);
void test_pat_ex_hook_policy_allow(void);
void test_pat_policy_denied_has_no_www_authenticate(void);
void test_pat_policy_replace_required_body(void);
void test_pat_policy_backend_retry_after(void);
void test_idp_account_query_binds_user(void);
void test_pat_exempt_skips_claims(void);
void test_hydrogen_policy_off_by_default(void);
void test_limits_inert_concurrency_and_rate(void);

/* 43-character body. pat_Acuranzo_ plus this body. */
static const char PAT_SECRET[] =
    "pat_Acuranzo_AAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAA";

static int g_pat_query_refs[16];
static int g_pat_query_count;
static int g_pat_lookup_empty;
static int g_pat_session_mode;
static int g_policy_mode;
static int g_seen_account_id;
static char g_seen_token_kind[32];
static char g_seen_client_id[64];
static const char *g_hook_sub;

static QueryResult *pat_query_result(const char *json_body, bool success) {
    QueryResult *result = calloc(1, sizeof(*result));

    if (!result) {
        return NULL;
    }
    result->success = success;
    if (json_body) {
        result->data_json = strdup(json_body);
    }
    if (!success) {
        result->error_message = strdup("fail");
    }
    return result;
}

static QueryResult *pat_query(int query_ref, const char *database, json_t *params) {
    (void)database;
    (void)params;
    if (g_pat_query_count < (int)(sizeof(g_pat_query_refs) / sizeof(g_pat_query_refs[0]))) {
        g_pat_query_refs[g_pat_query_count++] = query_ref;
    }
    if (query_ref == ACCESS_TOKEN_Q_LOOKUP) {
        if (g_pat_lookup_empty) {
            return pat_query_result("[]", true);
        }
        return pat_query_result(
            "[{\"token_id\":7,\"account_id\":9101,\"system_id\":1,\"app_id\":1,"
            "\"username\":\"demo\",\"roles\":\"1\"}]",
            true);
    }
    if (query_ref == 17) {
        return pat_query_result("[{\"role_id\":1}]", true);
    }
    if (query_ref == ACCESS_TOKEN_Q_TOUCH) {
        return pat_query_result("[]", true);
    }
    if (query_ref == 4652) {
        json_t *strs = params ? json_object_get(params, "STRING") : NULL;
        json_t *ints = params ? json_object_get(params, "INTEGER") : NULL;
        const json_t *kind = json_object_get(strs, "TOKEN_KIND");
        const json_t *client = json_object_get(strs, "CLIENT_ID");
        const json_t *account = json_object_get(ints, "ACCOUNT_ID");

        g_seen_token_kind[0] = '\0';
        g_seen_client_id[0] = '\0';
        if (json_is_string(kind) && json_string_value(kind)) {
            snprintf(g_seen_token_kind, sizeof(g_seen_token_kind), "%s", json_string_value(kind));
        }
        if (json_is_string(client) && json_string_value(client)) {
            snprintf(g_seen_client_id, sizeof(g_seen_client_id), "%s", json_string_value(client));
        }
        g_seen_account_id = json_is_integer(account) ? (int)json_integer_value(account) : 0;
        if (g_policy_mode == 2) {
            return pat_query_result(NULL, false);
        }
        if (g_policy_mode == 1) {
            return pat_query_result("[{\"allowed\":1}]", true);
        }
        if (g_policy_mode == 3) {
            return pat_query_result(
                "[{\"allowed\":0,\"reason\":\"replace_required\",\"limit_count\":1,"
                "\"active_json\":\"[{\\\"client_id\\\":\\\"c\\\"}]\"}]",
                true);
        }
        return pat_query_result("[]", true);
    }
    if (query_ref == 4700) {
        return pat_query_result("[{\"account_id\":42,\"authorized\":1}]", true);
    }
    if (query_ref == SESSION_CLAIMS_QUERY_REF_DEFAULT) {
        if (g_pat_session_mode == 3) {
            return NULL;
        }
        if (g_pat_session_mode == 2) {
            return pat_query_result(NULL, false);
        }
        if (g_pat_session_mode == 1) {
            return pat_query_result("[{\"session_claims\":{}}]", true);
        }
        return pat_query_result("[{\"session_claims\":{\"tree_id\":1}}]", true);
    }
    return pat_query_result("[]", true);
}

static int pat_ref_count(int query_ref) {
    int count = 0;
    int i;

    for (i = 0; i < g_pat_query_count; i++) {
        if (g_pat_query_refs[i] == query_ref) {
            count++;
        }
    }
    return count;
}

static int pat_accept_hook(const char *secret, const char *client_ip,
                           char **sub, char **roles, char **database) {
    (void)secret;
    (void)client_ip;
    *sub = strdup(g_hook_sub ? g_hook_sub : "");
    *roles = strdup("1");
    *database = strdup("Acuranzo");
    if (!*sub || !*roles || !*database) {
        return -1;
    }
    return 1;
}

static int pat_accept_ex_hook(const char *secret, const char *client_ip,
                              char **sub, char **roles, char **database,
                              int *token_id_out) {
    (void)secret;
    (void)client_ip;
    *sub = strdup("9101");
    *roles = strdup("1");
    *database = strdup("Acuranzo");
    if (token_id_out) {
        *token_id_out = 77;
    }
    if (!*sub || !*roles || !*database) {
        return -1;
    }
    return 1;
}

static void configure_pat_claims(const char *path, int query_ref) {
    DatabaseConnection *conn = &test_app.databases.connections[0];

    cleanup_database_connection(conn);
    test_app.databases.connection_count = 1;
    conn->enabled = true;
    conn->connection_name = strdup("Acuranzo");
    conn->claim_param_count = 1;
    conn->claim_params[0].name = strdup("TREE_ID");
    conn->claim_params[0].path = strdup(path);
    conn->session_claims_query_ref = query_ref;
}

static bool accept_pat(McpAuthResult *auth) {
    char header[160];

    snprintf(header, sizeof(header), "Bearer %s", PAT_SECRET);
    return mcp_validate_bearer(header, NULL, 0, &test_app.mcp, &test_app, auth);
}

static void apply_defaults(void) {
    memset(&test_app, 0, sizeof(test_app));
    mcp_config_apply_defaults(&test_app.mcp);
    test_app.mcp.Enabled = true;
    test_app.mcp.Resource = strdup("http://127.0.0.1:3100/mcp");
}

static void set_valid_jwt(void) {
    jwt_validation_result_t programmed;
    jwt_claims_t claims;

    memset(&programmed, 0, sizeof(programmed));
    memset(&claims, 0, sizeof(claims));
    claims.sub = (char *)"user-1";
    claims.database = (char *)"acuranzo";
    claims.roles = (char *)"admin";
    programmed.valid = true;
    programmed.claims = &claims;
    programmed.error = JWT_ERROR_NONE;
    mock_auth_service_jwt_set_validation_result(programmed);
}

static bool hook_idp_ok(const char *token, const AppConfig *app, OIDCTokenClaims **out) {
    OIDCTokenClaims *claims;

    (void)token;
    (void)app;
    claims = calloc(1, sizeof(*claims));
    TEST_ASSERT_NOT_NULL(claims);
    claims->sub = strdup("idp-sub");
    claims->iss = strdup("https://idp.example");
    claims->aud = calloc(1, sizeof(char *));
    TEST_ASSERT_NOT_NULL(claims->aud);
    claims->aud[0] = strdup("http://127.0.0.1:3100/mcp");
    claims->aud_count = 1;
    claims->scope = strdup("mcp.read");
    *out = claims;
    return true;
}

static bool hook_idp_aud_bad(const char *token, const AppConfig *app, OIDCTokenClaims **out) {
    OIDCTokenClaims *claims;

    (void)token;
    (void)app;
    claims = calloc(1, sizeof(*claims));
    TEST_ASSERT_NOT_NULL(claims);
    claims->sub = strdup("idp-sub");
    claims->iss = strdup("https://idp.example");
    claims->aud = calloc(1, sizeof(char *));
    TEST_ASSERT_NOT_NULL(claims->aud);
    claims->aud[0] = strdup("https://other");
    claims->aud_count = 1;
    *out = claims;
    return true;
}

static bool hook_idp_scope_bad(const char *token, const AppConfig *app, OIDCTokenClaims **out) {
    OIDCTokenClaims *claims;

    (void)token;
    (void)app;
    claims = calloc(1, sizeof(*claims));
    TEST_ASSERT_NOT_NULL(claims);
    claims->sub = strdup("idp-sub");
    claims->iss = strdup("https://idp.example");
    claims->scope = strdup("other");
    *out = claims;
    return true;
}

static bool hook_fail(const char *token, const AppConfig *app, OIDCTokenClaims **out) {
    (void)token;
    (void)app;
    *out = NULL;
    return false;
}

static bool hook_fail_with_claims(const char *token, const AppConfig *app, OIDCTokenClaims **out) {
    OIDCTokenClaims *claims;

    (void)token;
    (void)app;
    claims = calloc(1, sizeof(*claims));
    TEST_ASSERT_NOT_NULL(claims);
    claims->sub = strdup("x");
    *out = claims;
    return false;
}

static bool hook_idp_no_sub(const char *token, const AppConfig *app, OIDCTokenClaims **out) {
    OIDCTokenClaims *claims;

    (void)token;
    (void)app;
    claims = calloc(1, sizeof(*claims));
    TEST_ASSERT_NOT_NULL(claims);
    claims->iss = strdup("https://idp.example");
    *out = claims;
    return true;
}

static const char *RP_DISC =
    "{"
    "\"issuer\":\"https://idp.example.com/realms/foo\","
    "\"authorization_endpoint\":\"https://idp.example.com/realms/foo/auth\","
    "\"token_endpoint\":\"https://idp.example.com/realms/foo/token\","
    "\"jwks_uri\":\"https://idp.example.com/realms/foo/jwks\""
    "}";

static void fill_rp_provider(OIDCRPProviderConfig *p) {
    memset(p, 0, sizeof(*p));
    p->name = (char *)"test-prov";
    p->issuer = (char *)"https://idp.example.com/realms/foo";
    p->verify_ssl = false;
    p->discovery_cache_seconds = 60;
}

void setUp(void) {
    mock_mhd_reset_all();
    mock_auth_service_jwt_reset_all();
    mcp_stats_reset();
    mcp_auth_set_oidc_idp_hook(NULL);
    mcp_auth_set_oidc_rp_hook(NULL);
    mcp_auth_set_pat_accept_hook(NULL);
    mcp_auth_set_pat_accept_ex_hook(NULL);
    mcp_limit_reset();
    auth_service_database_test_clear_query_fn();
    g_pat_query_count = 0;
    g_pat_lookup_empty = 0;
    g_pat_session_mode = 0;
    g_policy_mode = 0;
    g_seen_account_id = 0;
    g_seen_token_kind[0] = '\0';
    g_seen_client_id[0] = '\0';
    g_hook_sub = NULL;
    oidc_rp_http_test_clear_responses();
    apply_defaults();
    app_config = &test_app;
}

void tearDown(void) {
    mcp_auth_set_oidc_idp_hook(NULL);
    mcp_auth_set_oidc_rp_hook(NULL);
    mcp_auth_set_pat_accept_hook(NULL);
    mcp_auth_set_pat_accept_ex_hook(NULL);
    mcp_limit_reset();
    auth_service_database_test_clear_query_fn();
    cleanup_database_connection(&test_app.databases.connections[0]);
    test_app.databases.connection_count = 0;
    oidc_rp_http_test_clear_responses();
    oidc_rp_discovery_shutdown();
    cleanup_mcp_config(&test_app.mcp);
    app_config = NULL;
    mock_mhd_reset_all();
    mock_auth_service_jwt_reset_all();
    mcp_stats_reset();
}

void test_validate_bearer_missing(void) {
    McpAuthResult auth;
    McpMetrics snap;

    TEST_ASSERT_FALSE(mcp_validate_bearer(NULL, NULL, 0, &test_app.mcp, &test_app, &auth));
    TEST_ASSERT_EQUAL(MCP_AUTH_REJECT_MISSING, auth.reject_reason);
    mcp_collect_metrics(&snap);
    TEST_ASSERT_EQUAL_UINT64(1, snap.auth_rejected_missing);
    mcp_auth_result_cleanup(&auth);
}

void test_validate_bearer_malformed(void) {
    McpAuthResult auth;

    TEST_ASSERT_FALSE(mcp_validate_bearer("Basic abc", NULL, 0, &test_app.mcp, &test_app, &auth));
    TEST_ASSERT_EQUAL(MCP_AUTH_REJECT_MALFORMED, auth.reject_reason);
    mcp_auth_result_cleanup(&auth);
}

void test_validate_bearer_reserved_hydrogen(void) {
    McpAuthResult auth;
    const char *body = "{\"_hydrogen\":{}}";

    TEST_ASSERT_FALSE(mcp_validate_bearer("Bearer token", body, strlen(body),
                                          &test_app.mcp, &test_app, &auth));
    TEST_ASSERT_EQUAL(MCP_AUTH_REJECT_MALFORMED, auth.reject_reason);
    mcp_auth_result_cleanup(&auth);
}

void test_validate_bearer_bad_hydrogen_jwt(void) {
    McpAuthResult auth;
    jwt_validation_result_t programmed;

    memset(&programmed, 0, sizeof(programmed));
    programmed.valid = false;
    programmed.error = JWT_ERROR_INVALID_SIGNATURE;
    mock_auth_service_jwt_set_validation_result(programmed);

    TEST_ASSERT_FALSE(mcp_validate_bearer("Bearer bad", NULL, 0, &test_app.mcp, &test_app, &auth));
    TEST_ASSERT_EQUAL(MCP_AUTH_REJECT_HYDROGEN_JWT, auth.reject_reason);
    mcp_auth_result_cleanup(&auth);
}

void test_validate_bearer_expired_hydrogen_jwt(void) {
    McpAuthResult auth;
    jwt_validation_result_t programmed;

    memset(&programmed, 0, sizeof(programmed));
    programmed.valid = false;
    programmed.error = JWT_ERROR_EXPIRED;
    mock_auth_service_jwt_set_validation_result(programmed);

    TEST_ASSERT_FALSE(mcp_validate_bearer("Bearer expired", NULL, 0, &test_app.mcp, &test_app, &auth));
    TEST_ASSERT_EQUAL(MCP_AUTH_REJECT_HYDROGEN_JWT, auth.reject_reason);
    mcp_auth_result_cleanup(&auth);
}

void test_validate_bearer_unavailable_hydrogen_jwt(void) {
    McpAuthResult auth;
    jwt_validation_result_t programmed;

    memset(&programmed, 0, sizeof(programmed));
    programmed.valid = false;
    programmed.error = JWT_ERROR_UNAVAILABLE;
    mock_auth_service_jwt_set_validation_result(programmed);

    TEST_ASSERT_FALSE(mcp_validate_bearer("Bearer congested", NULL, 0, &test_app.mcp, &test_app, &auth));
    TEST_ASSERT_EQUAL(MCP_AUTH_REJECT_UNAVAILABLE, auth.reject_reason);
    mcp_auth_result_cleanup(&auth);
}

void test_validate_bearer_happy_hydrogen_jwt(void) {
    McpAuthResult auth;

    set_valid_jwt();
    TEST_ASSERT_TRUE(mcp_validate_bearer("Bearer good", NULL, 0, &test_app.mcp, &test_app, &auth));
    TEST_ASSERT_EQUAL(MCP_AUTH_KIND_HYDROGEN_JWT, auth.kind);
    TEST_ASSERT_EQUAL_STRING("user-1", auth.sub);
    TEST_ASSERT_EQUAL_STRING("acuranzo", auth.database);
    mcp_auth_result_cleanup(&auth);
}

void test_validate_bearer_require_jwt_false(void) {
    McpAuthResult auth;

    test_app.mcp.RequireJWT = false;
    TEST_ASSERT_TRUE(mcp_validate_bearer(NULL, NULL, 0, &test_app.mcp, &test_app, &auth));
    TEST_ASSERT_EQUAL(MCP_AUTH_KIND_NONE, auth.kind);
    mcp_auth_result_cleanup(&auth);
}

void test_validate_bearer_idp_reject(void) {
    McpAuthResult auth;

    test_app.mcp.AcceptHydrogenJWT = false;
    test_app.mcp.AcceptOidcIdP = true;
    mcp_auth_set_oidc_idp_hook(hook_fail);
    TEST_ASSERT_FALSE(mcp_validate_bearer("Bearer x", NULL, 0, &test_app.mcp, &test_app, &auth));
    TEST_ASSERT_EQUAL(MCP_AUTH_REJECT_OIDC_IDP, auth.reject_reason);
    mcp_auth_result_cleanup(&auth);
}

void test_validate_bearer_idp_accept(void) {
    McpAuthResult auth;

    test_app.mcp.AcceptHydrogenJWT = false;
    test_app.mcp.AcceptOidcIdP = true;
    test_app.oidc.issuer = (char *)"https://idp.example";
    mcp_auth_set_oidc_idp_hook(hook_idp_ok);
    TEST_ASSERT_TRUE(mcp_validate_bearer("Bearer x", NULL, 0, &test_app.mcp, &test_app, &auth));
    TEST_ASSERT_EQUAL(MCP_AUTH_KIND_OIDC_IDP, auth.kind);
    TEST_ASSERT_EQUAL_STRING("idp-sub", auth.sub);
    mcp_auth_result_cleanup(&auth);
}

void test_validate_bearer_rp_reject(void) {
    McpAuthResult auth;

    test_app.mcp.AcceptHydrogenJWT = false;
    test_app.mcp.AcceptOidcRp = true;
    mcp_auth_set_oidc_rp_hook(hook_fail);
    TEST_ASSERT_FALSE(mcp_validate_bearer("Bearer x", NULL, 0, &test_app.mcp, &test_app, &auth));
    TEST_ASSERT_EQUAL(MCP_AUTH_REJECT_OIDC_RP, auth.reject_reason);
    mcp_auth_result_cleanup(&auth);
}

void test_validate_bearer_rp_accept(void) {
    McpAuthResult auth;

    test_app.mcp.AcceptHydrogenJWT = false;
    test_app.mcp.AcceptOidcRp = true;
    mcp_auth_set_oidc_rp_hook(hook_idp_ok);
    TEST_ASSERT_TRUE(mcp_validate_bearer("Bearer x", NULL, 0, &test_app.mcp, &test_app, &auth));
    TEST_ASSERT_EQUAL(MCP_AUTH_KIND_OIDC_RP, auth.kind);
    mcp_auth_result_cleanup(&auth);
}

void test_validate_bearer_aud_mismatch(void) {
    McpAuthResult auth;

    test_app.mcp.AcceptHydrogenJWT = false;
    test_app.mcp.AcceptOidcIdP = true;
    mcp_auth_set_oidc_idp_hook(hook_idp_aud_bad);
    TEST_ASSERT_FALSE(mcp_validate_bearer("Bearer x", NULL, 0, &test_app.mcp, &test_app, &auth));
    TEST_ASSERT_EQUAL(MCP_AUTH_REJECT_AUD, auth.reject_reason);
    mcp_auth_result_cleanup(&auth);
}

void test_validate_bearer_scope_mismatch(void) {
    McpAuthResult auth;

    test_app.mcp.AcceptHydrogenJWT = false;
    test_app.mcp.AcceptOidcIdP = true;
    test_app.mcp.RequiredScopes[0] = strdup("mcp.read");
    test_app.mcp.RequiredScopeCount = 1;
    mcp_auth_set_oidc_idp_hook(hook_idp_scope_bad);
    TEST_ASSERT_FALSE(mcp_validate_bearer("Bearer x", NULL, 0, &test_app.mcp, &test_app, &auth));
    TEST_ASSERT_EQUAL(MCP_AUTH_REJECT_SCOPE, auth.reject_reason);
    mcp_auth_result_cleanup(&auth);
}

void test_www_authenticate_and_prm_shape(void) {
    char *www;
    char *prm;

    test_app.mcp.AcceptOidcIdP = true;
    test_app.oidc.enabled = true;
    test_app.oidc.issuer = (char *)"https://idp.example";

    www = mcp_www_authenticate_value(&test_app.mcp);
    TEST_ASSERT_NOT_NULL(www);
    TEST_ASSERT_NOT_NULL(strstr(www, "Bearer realm=\"hydrogen-mcp\""));
    TEST_ASSERT_NOT_NULL(strstr(www, "resource_metadata=\""));
    TEST_ASSERT_NOT_NULL(strstr(www, "/.well-known/oauth-protected-resource/mcp"));
    free(www);

    prm = mcp_prm_build(&test_app.mcp, &test_app);
    TEST_ASSERT_NOT_NULL(prm);
    TEST_ASSERT_NOT_NULL(strstr(prm, "\"resource\":\"http://127.0.0.1:3100/mcp\""));
    TEST_ASSERT_NOT_NULL(strstr(prm, "https://idp.example"));
    TEST_ASSERT_NOT_NULL(strstr(prm, "\"header\""));
    TEST_ASSERT_NOT_NULL(strstr(prm, "HS256"));
    TEST_ASSERT_NOT_NULL(strstr(prm, "RS256"));
    free(prm);
}

void test_send_unauthorized_header(void) {
    char *www;

    www = mcp_www_authenticate_value(&test_app.mcp);
    TEST_ASSERT_NOT_NULL(www);
    TEST_ASSERT_EQUAL(MHD_YES, mcp_send_unauthorized((struct MHD_Connection *)&mock_conn, &test_app.mcp));
    TEST_ASSERT_EQUAL(MHD_HTTP_UNAUTHORIZED, mock_mhd_get_last_status_code());
    TEST_ASSERT_TRUE(mock_mhd_header_was_added("WWW-Authenticate", www));
    free(www);
}

void test_prm_rp_issuers(void) {
    char *prm;

    test_app.mcp.AcceptHydrogenJWT = false;
    test_app.mcp.AcceptOidcRp = true;
    test_app.oidc_rp.provider_count = 1;
    test_app.oidc_rp.providers[0].issuer = (char *)"https://kc.example";

    prm = mcp_prm_build(&test_app.mcp, &test_app);
    TEST_ASSERT_NOT_NULL(prm);
    TEST_ASSERT_NOT_NULL(strstr(prm, "https://kc.example"));
    TEST_ASSERT_NOT_NULL(strstr(prm, "RS256"));
    TEST_ASSERT_NULL(strstr(prm, "HS256"));
    free(prm);
}

void test_auth_resource_explicit(void) {
    free(test_app.mcp.Resource);
    test_app.mcp.Resource = strdup("https://mcp.example/mcp");
    TEST_ASSERT_EQUAL_STRING("https://mcp.example/mcp", mcp_auth_resource(&test_app.mcp));
    TEST_ASSERT_EQUAL_STRING("", mcp_auth_resource(NULL));
}

void test_prm_metadata_empty_resource(void) {
    char *url = mcp_prm_metadata_url(NULL);
    TEST_ASSERT_NOT_NULL(url);
    TEST_ASSERT_EQUAL_STRING("/.well-known/oauth-protected-resource", url);
    free(url);
}

void test_prm_metadata_uses_resource_path(void) {
    char origin[128];
    char path[128];
    char *url;
    char *www;

    free(test_app.mcp.Resource);
    test_app.mcp.Resource = strdup("https://www.500nodes.com/amanapada/mcp");
    TEST_ASSERT_TRUE(mcp_resource_split(test_app.mcp.Resource, origin, sizeof(origin),
                                        path, sizeof(path)));
    TEST_ASSERT_EQUAL_STRING("https://www.500nodes.com", origin);
    TEST_ASSERT_EQUAL_STRING("/amanapada/mcp", path);
    url = mcp_prm_metadata_url(&test_app.mcp);
    TEST_ASSERT_EQUAL_STRING(
        "https://www.500nodes.com/.well-known/oauth-protected-resource/amanapada/mcp", url);
    free(url);

    test_app.mcp.MetadataUrl = strdup("https://cdn.example/prm");
    url = mcp_prm_metadata_url(&test_app.mcp);
    TEST_ASSERT_EQUAL_STRING("https://cdn.example/prm", url);
    free(url);
    free(test_app.mcp.MetadataUrl);
    test_app.mcp.MetadataUrl = NULL;

    test_app.mcp.ChallengeScopes[0] = strdup("amanapada:mcp");
    test_app.mcp.ChallengeScopes[1] = strdup("offline_access");
    test_app.mcp.ChallengeScopeCount = 2;
    www = mcp_www_authenticate_value(&test_app.mcp);
    TEST_ASSERT_NOT_NULL(www);
    TEST_ASSERT_NOT_NULL(strstr(www, "scope=\"amanapada:mcp offline_access\""));
    free(www);
}

void test_body_params_hydrogen(void) {
    const char *body = "{\"params\":{\"_hydrogen\":{}}}";
    TEST_ASSERT_TRUE(mcp_auth_body_has_hydrogen(body, strlen(body)));
    TEST_ASSERT_FALSE(mcp_auth_body_has_hydrogen("{", 1));
}

void test_validate_null_cfg(void) {
    McpAuthResult auth;
    TEST_ASSERT_FALSE(mcp_validate_bearer("Bearer x", NULL, 0, NULL, &test_app, &auth));
    TEST_ASSERT_EQUAL(MCP_AUTH_REJECT_MALFORMED, auth.reject_reason);
    mcp_auth_result_cleanup(&auth);
}

void test_scopes_and_aud_helpers(void) {
    OIDCTokenClaims claims;
    MCPConfig cfg;

    memset(&claims, 0, sizeof(claims));
    TEST_ASSERT_TRUE(mcp_auth_aud_contains(NULL, "x", true));
    TEST_ASSERT_TRUE(mcp_auth_aud_contains(&claims, "", true));
    TEST_ASSERT_TRUE(mcp_auth_aud_contains(&claims, "http://r", false));
    TEST_ASSERT_FALSE(mcp_auth_aud_contains(&claims, "http://r", true));

    memset(&cfg, 0, sizeof(cfg));
    TEST_ASSERT_TRUE(mcp_auth_scopes_satisfied(NULL, NULL));
    cfg.RequiredScopeCount = 1;
    cfg.RequiredScopes[0] = (char *)"";
    TEST_ASSERT_TRUE(mcp_auth_scopes_satisfied("mcp.read", &cfg));
    cfg.RequiredScopes[0] = (char *)"mcp.read";
    TEST_ASSERT_FALSE(mcp_auth_scopes_satisfied(NULL, &cfg));
    TEST_ASSERT_TRUE(mcp_auth_scopes_satisfied("mcp.read mcp.write", &cfg));
}

void test_copy_oidc_and_cleanup_null(void) {
    McpAuthResult out;
    OIDCTokenClaims claims;

    mcp_auth_result_cleanup(NULL);
    TEST_ASSERT_FALSE(mcp_auth_copy_oidc(NULL, MCP_AUTH_KIND_OIDC_IDP, NULL));
    memset(&out, 0, sizeof(out));
    memset(&claims, 0, sizeof(claims));
    TEST_ASSERT_FALSE(mcp_auth_copy_oidc(&out, MCP_AUTH_KIND_OIDC_IDP, NULL));
    claims.sub = (char *)"s";
    claims.scope = (char *)"a b";
    TEST_ASSERT_TRUE(mcp_auth_copy_oidc(&out, MCP_AUTH_KIND_OIDC_RP, &claims));
    TEST_ASSERT_EQUAL_UINT(2, out.scope_count);
    mcp_auth_result_cleanup(&out);
}

void test_try_hydrogen_no_bearer(void) {
    McpAuthResult out;
    memset(&out, 0, sizeof(out));
    TEST_ASSERT_FALSE(mcp_try_hydrogen("Token x", &test_app.mcp, &out));
}

void test_try_hydrogen_aud_mismatch(void) {
    McpAuthResult out;
    jwt_validation_result_t programmed;
    jwt_claims_t claims;

    memset(&out, 0, sizeof(out));
    memset(&programmed, 0, sizeof(programmed));
    memset(&claims, 0, sizeof(claims));
    claims.sub = (char *)"user-1";
    claims.database = (char *)"acuranzo";
    claims.aud = (char *)"https://other-resource.example/mcp";
    programmed.valid = true;
    programmed.claims = &claims;
    programmed.error = JWT_ERROR_NONE;
    mock_auth_service_jwt_set_validation_result(programmed);

    TEST_ASSERT_FALSE(mcp_try_hydrogen("Bearer x", &test_app.mcp, &out));
    TEST_ASSERT_EQUAL(MCP_AUTH_REJECT_AUD, out.reject_reason);
}

void test_try_hydrogen_aud_match(void) {
    McpAuthResult out;
    jwt_validation_result_t programmed;
    jwt_claims_t claims;

    memset(&out, 0, sizeof(out));
    memset(&programmed, 0, sizeof(programmed));
    memset(&claims, 0, sizeof(claims));
    claims.sub = (char *)"user-1";
    claims.database = (char *)"acuranzo";
    claims.aud = (char *)"http://127.0.0.1:3100/mcp";
    programmed.valid = true;
    programmed.claims = &claims;
    programmed.error = JWT_ERROR_NONE;
    mock_auth_service_jwt_set_validation_result(programmed);

    TEST_ASSERT_TRUE(mcp_try_hydrogen("Bearer x", &test_app.mcp, &out));
    TEST_ASSERT_EQUAL(MCP_AUTH_KIND_HYDROGEN_JWT, out.kind);
    mcp_auth_result_cleanup(&out);
}

void test_try_hydrogen_login_aud_app_id(void) {
    McpAuthResult out;
    jwt_validation_result_t programmed;
    jwt_claims_t claims;

    memset(&out, 0, sizeof(out));
    memset(&programmed, 0, sizeof(programmed));
    memset(&claims, 0, sizeof(claims));
    claims.sub = (char *)"2";
    claims.database = (char *)"Acuranzo";
    claims.aud = (char *)"9001";
    programmed.valid = true;
    programmed.claims = &claims;
    programmed.error = JWT_ERROR_NONE;
    mock_auth_service_jwt_set_validation_result(programmed);

    TEST_ASSERT_FALSE(mcp_auth_aud_is_resource_uri("9001"));
    TEST_ASSERT_TRUE(mcp_try_hydrogen("Bearer x", &test_app.mcp, &out));
    TEST_ASSERT_EQUAL(MCP_AUTH_KIND_HYDROGEN_JWT, out.kind);
    mcp_auth_result_cleanup(&out);
}

void test_try_hydrogen_chat_aud_rejected(void) {
    McpAuthResult out;
    jwt_validation_result_t programmed;
    jwt_claims_t claims;

    memset(&out, 0, sizeof(out));
    memset(&programmed, 0, sizeof(programmed));
    memset(&claims, 0, sizeof(claims));
    claims.sub = (char *)"2";
    claims.database = (char *)"Acuranzo";
    claims.aud = (char *)"hydrogen-chat";
    programmed.valid = true;
    programmed.claims = &claims;
    programmed.error = JWT_ERROR_NONE;
    mock_auth_service_jwt_set_validation_result(programmed);

    TEST_ASSERT_FALSE(mcp_try_hydrogen("Bearer x", &test_app.mcp, &out));
    TEST_ASSERT_EQUAL(MCP_AUTH_REJECT_AUD, out.reject_reason);
}

void test_rp_hook_aud_and_scope(void) {
    McpAuthResult auth;

    test_app.mcp.AcceptHydrogenJWT = false;
    test_app.mcp.AcceptOidcRp = true;
    mcp_auth_set_oidc_rp_hook(hook_idp_aud_bad);
    TEST_ASSERT_FALSE(mcp_validate_bearer("Bearer x", NULL, 0, &test_app.mcp, &test_app, &auth));
    TEST_ASSERT_EQUAL(MCP_AUTH_REJECT_AUD, auth.reject_reason);
    mcp_auth_result_cleanup(&auth);

    test_app.mcp.RequiredScopes[0] = strdup("mcp.read");
    test_app.mcp.RequiredScopeCount = 1;
    mcp_auth_set_oidc_rp_hook(hook_idp_scope_bad);
    TEST_ASSERT_FALSE(mcp_validate_bearer("Bearer x", NULL, 0, &test_app.mcp, &test_app, &auth));
    TEST_ASSERT_EQUAL(MCP_AUTH_REJECT_SCOPE, auth.reject_reason);
    mcp_auth_result_cleanup(&auth);
}

void test_rp_no_app(void) {
    McpAuthResult auth;
    McpAuthRejectReason detail = MCP_AUTH_REJECT_HYDROGEN_JWT;

    test_app.mcp.AcceptOidcRp = true;
    TEST_ASSERT_FALSE(mcp_try_oidc_rp("tok", &test_app.mcp, NULL, &auth, &detail));
    TEST_ASSERT_EQUAL(MCP_AUTH_REJECT_OIDC_RP, detail);
}

void test_derived_resource(void) {
    free(test_app.mcp.Resource);
    test_app.mcp.Resource = NULL;
    TEST_ASSERT_NOT_NULL(strstr(mcp_auth_resource(&test_app.mcp), "http://"));
}

void test_send_unauthorized_create_fail(void) {
    mock_mhd_set_create_response_should_fail(true);
    TEST_ASSERT_EQUAL(MHD_NO, mcp_send_unauthorized((struct MHD_Connection *)&mock_conn, &test_app.mcp));
}

void test_hydrogen_jwt_empty_database(void) {
    McpAuthResult out;
    jwt_validation_result_t programmed;
    jwt_claims_t claims;

    memset(&programmed, 0, sizeof(programmed));
    memset(&claims, 0, sizeof(claims));
    memset(&out, 0, sizeof(out));
    claims.sub = (char *)"u";
    claims.database = (char *)"";
    programmed.valid = true;
    programmed.claims = &claims;
    mock_auth_service_jwt_set_validation_result(programmed);
    TEST_ASSERT_FALSE(mcp_try_hydrogen("Bearer x", &test_app.mcp, &out));
}

void test_idp_no_hook_no_context(void) {
    McpAuthResult out;
    McpAuthRejectReason detail = MCP_AUTH_REJECT_HYDROGEN_JWT;

    memset(&out, 0, sizeof(out));
    test_app.mcp.AcceptOidcIdP = true;
    TEST_ASSERT_FALSE(mcp_try_oidc_idp("tok", &test_app.mcp, &test_app, &out, &detail));
    TEST_ASSERT_EQUAL(MCP_AUTH_REJECT_OIDC_IDP, detail);
}

void test_idp_issuer_mismatch(void) {
    McpAuthResult out;
    McpAuthRejectReason detail = MCP_AUTH_REJECT_HYDROGEN_JWT;

    memset(&out, 0, sizeof(out));
    test_app.mcp.AcceptOidcIdP = true;
    test_app.oidc.issuer = (char *)"https://other.example";
    mcp_auth_set_oidc_idp_hook(hook_idp_ok);
    TEST_ASSERT_FALSE(mcp_try_oidc_idp("tok", &test_app.mcp, &test_app, &out, &detail));
    TEST_ASSERT_EQUAL(MCP_AUTH_REJECT_OIDC_IDP, detail);
}

void test_idp_hook_fail_with_claims(void) {
    McpAuthResult out;
    McpAuthRejectReason detail = MCP_AUTH_REJECT_HYDROGEN_JWT;

    memset(&out, 0, sizeof(out));
    test_app.mcp.AcceptOidcIdP = true;
    mcp_auth_set_oidc_idp_hook(hook_fail_with_claims);
    TEST_ASSERT_FALSE(mcp_try_oidc_idp("tok", &test_app.mcp, &test_app, &out, &detail));
    TEST_ASSERT_EQUAL(MCP_AUTH_REJECT_OIDC_IDP, detail);
}

void test_idp_copy_fails_no_sub(void) {
    McpAuthResult out;
    McpAuthRejectReason detail = MCP_AUTH_REJECT_HYDROGEN_JWT;

    memset(&out, 0, sizeof(out));
    test_app.mcp.AcceptOidcIdP = true;
    mcp_auth_set_oidc_idp_hook(hook_idp_no_sub);
    TEST_ASSERT_FALSE(mcp_try_oidc_idp("tok", &test_app.mcp, &test_app, &out, &detail));
    TEST_ASSERT_EQUAL(MCP_AUTH_REJECT_OIDC_IDP, detail);
}

void test_try_one_rp_discovery_fail(void) {
    OIDCRPProviderConfig p;
    McpAuthRejectReason detail = MCP_AUTH_REJECT_HYDROGEN_JWT;
    OIDCTokenClaims *claims = NULL;

    fill_rp_provider(&p);
    TEST_ASSERT_FALSE(mcp_try_one_rp("a.b.c", &p, &test_app.mcp, &detail, &claims));
    TEST_ASSERT_EQUAL(MCP_AUTH_REJECT_OIDC_RP, detail);
}

void test_try_one_rp_split_and_header_and_sig(void) {
    OIDCRPProviderConfig p;
    McpAuthRejectReason detail = MCP_AUTH_REJECT_HYDROGEN_JWT;
    OIDCTokenClaims *claims = NULL;

    fill_rp_provider(&p);
    TEST_ASSERT_TRUE(oidc_rp_discovery_init());
    oidc_rp_http_test_set_response("well-known", 200, RP_DISC);
    TEST_ASSERT_FALSE(mcp_try_one_rp("not-a-jwt", &p, &test_app.mcp, &detail, &claims));
    TEST_ASSERT_EQUAL(MCP_AUTH_REJECT_OIDC_RP, detail);

    detail = MCP_AUTH_REJECT_HYDROGEN_JWT;
    oidc_rp_http_test_set_response("well-known", 200, RP_DISC);
    TEST_ASSERT_FALSE(mcp_try_one_rp("e30.e30.e30", &p, &test_app.mcp, &detail, &claims));
    TEST_ASSERT_EQUAL(MCP_AUTH_REJECT_OIDC_RP, detail);

    detail = MCP_AUTH_REJECT_HYDROGEN_JWT;
    TEST_ASSERT_FALSE(mcp_try_one_rp(
        "eyJhbGciOiJSUzI1NiIsImtpZCI6ImsifQ.eyJzdWIiOiJ4In0.YQ",
        &p, &test_app.mcp, &detail, &claims));
    TEST_ASSERT_EQUAL(MCP_AUTH_REJECT_OIDC_RP, detail);
}

void test_try_oidc_rp_provider_loop(void) {
    McpAuthResult out;
    McpAuthRejectReason detail = MCP_AUTH_REJECT_HYDROGEN_JWT;

    memset(&out, 0, sizeof(out));
    test_app.mcp.AcceptOidcRp = true;
    test_app.oidc_rp.provider_count = 1;
    fill_rp_provider(&test_app.oidc_rp.providers[0]);
    TEST_ASSERT_FALSE(mcp_try_oidc_rp("tok", &test_app.mcp, &test_app, &out, &detail));
    TEST_ASSERT_EQUAL(MCP_AUTH_REJECT_OIDC_RP, detail);
}

void test_pat_no_claim_params_leaves_session_empty(void) {
    McpAuthResult auth;

    TEST_ASSERT_EQUAL_INT(ACCESS_TOKEN_BODY_LEN,
                          (int)strlen(PAT_SECRET) - (int)strlen("pat_Acuranzo_"));
    auth_service_database_test_set_query_fn(pat_query);
    TEST_ASSERT_TRUE(accept_pat(&auth));
    TEST_ASSERT_EQUAL(MCP_AUTH_KIND_HYDROGEN_JWT, auth.kind);
    TEST_ASSERT_EQUAL_INT(0, auth.user_id);
    TEST_ASSERT_NULL(auth.session);
    TEST_ASSERT_EQUAL_INT(0, pat_ref_count(SESSION_CLAIMS_QUERY_REF_DEFAULT));
    mcp_auth_result_cleanup(&auth);
}

void test_pat_binds_session_claims(void) {
    McpAuthResult auth;
    json_t *tree;

    auth_service_database_test_set_query_fn(pat_query);
    configure_pat_claims("session.tree_id", SESSION_CLAIMS_QUERY_REF_DEFAULT);
    TEST_ASSERT_TRUE(accept_pat(&auth));
    TEST_ASSERT_EQUAL_INT(9101, auth.user_id);
    TEST_ASSERT_TRUE(json_is_object(auth.session));
    tree = json_object_get(auth.session, "tree_id");
    TEST_ASSERT_EQUAL_INT(1, (int)json_integer_value(tree));
    TEST_ASSERT_GREATER_THAN(0, pat_ref_count(SESSION_CLAIMS_QUERY_REF_DEFAULT));
    mcp_auth_result_cleanup(&auth);
}

void test_pat_accepts_empty_session_object(void) {
    McpAuthResult auth;

    g_pat_session_mode = 1;
    auth_service_database_test_set_query_fn(pat_query);
    configure_pat_claims("session.tree_id", SESSION_CLAIMS_QUERY_REF_DEFAULT);
    TEST_ASSERT_TRUE(accept_pat(&auth));
    TEST_ASSERT_EQUAL_INT(9101, auth.user_id);
    TEST_ASSERT_TRUE(json_is_object(auth.session));
    TEST_ASSERT_EQUAL_INT(0, (int)json_object_size(auth.session));
    mcp_auth_result_cleanup(&auth);
}

void test_pat_refuses_when_claims_query_fails(void) {
    McpAuthResult auth;
    McpMetrics snap;

    g_pat_session_mode = 2;
    auth_service_database_test_set_query_fn(pat_query);
    configure_pat_claims("session.tree_id", SESSION_CLAIMS_QUERY_REF_DEFAULT);
    TEST_ASSERT_FALSE(accept_pat(&auth));
    TEST_ASSERT_EQUAL(MCP_AUTH_REJECT_CLAIMS, auth.reject_reason);
    TEST_ASSERT_EQUAL_INT(0, auth.user_id);
    TEST_ASSERT_NULL(auth.session);
    mcp_collect_metrics(&snap);
    TEST_ASSERT_EQUAL_UINT64(1, snap.auth_rejected_claims);
    mcp_auth_result_cleanup(&auth);
}

void test_pat_refuses_non_positive_sub(void) {
    McpAuthResult auth;

    configure_pat_claims("session.tree_id", SESSION_CLAIMS_QUERY_REF_DEFAULT);
    mcp_auth_set_pat_accept_hook(pat_accept_hook);

    g_hook_sub = "0";
    TEST_ASSERT_FALSE(accept_pat(&auth));
    TEST_ASSERT_EQUAL(MCP_AUTH_REJECT_CLAIMS, auth.reject_reason);
    TEST_ASSERT_EQUAL_INT(0, auth.user_id);
    mcp_auth_result_cleanup(&auth);

    g_hook_sub = "abc";
    TEST_ASSERT_FALSE(accept_pat(&auth));
    TEST_ASSERT_EQUAL(MCP_AUTH_REJECT_CLAIMS, auth.reject_reason);
    TEST_ASSERT_EQUAL_INT(0, pat_ref_count(SESSION_CLAIMS_QUERY_REF_DEFAULT));
    mcp_auth_result_cleanup(&auth);
}

void test_pat_user_id_only_skips_session_query(void) {
    McpAuthResult auth;

    auth_service_database_test_set_query_fn(pat_query);
    configure_pat_claims("user_id", 0);
    TEST_ASSERT_TRUE(accept_pat(&auth));
    TEST_ASSERT_EQUAL_INT(9101, auth.user_id);
    TEST_ASSERT_NULL(auth.session);
    TEST_ASSERT_EQUAL_INT(0, pat_ref_count(SESSION_CLAIMS_QUERY_REF_DEFAULT));
    mcp_auth_result_cleanup(&auth);
}

void test_pat_unknown_grant_is_not_claims(void) {
    McpAuthResult auth;

    g_pat_lookup_empty = 1;
    auth_service_database_test_set_query_fn(pat_query);
    configure_pat_claims("session.tree_id", SESSION_CLAIMS_QUERY_REF_DEFAULT);
    TEST_ASSERT_FALSE(accept_pat(&auth));
    TEST_ASSERT_EQUAL(MCP_AUTH_REJECT_HYDROGEN_JWT, auth.reject_reason);
    TEST_ASSERT_EQUAL_INT(0, pat_ref_count(SESSION_CLAIMS_QUERY_REF_DEFAULT));
    mcp_auth_result_cleanup(&auth);
}

void test_aud_required_rejects_empty(void) {
    McpAuthResult auth;

    test_app.mcp.RequireAudience = true;
    test_app.mcp.AcceptHydrogenJWT = false;
    test_app.mcp.AcceptOidcIdP = true;
    mcp_auth_set_oidc_idp_hook(hook_idp_scope_bad);
    TEST_ASSERT_FALSE(mcp_validate_bearer("Bearer x", NULL, 0, &test_app.mcp, &test_app, &auth));
    TEST_ASSERT_EQUAL(MCP_AUTH_REJECT_AUD, auth.reject_reason);
    mcp_auth_result_cleanup(&auth);
}

void test_pat_ex_hook_policy_allow(void) {
    McpAuthResult auth;

    test_app.mcp.ConnectionPolicyQueryRef = 4652;
    g_policy_mode = 1;
    mcp_auth_set_pat_accept_ex_hook(pat_accept_ex_hook);
    auth_service_database_test_set_query_fn(pat_query);
    TEST_ASSERT_TRUE(accept_pat(&auth));
    TEST_ASSERT_TRUE(auth.is_pat);
    TEST_ASSERT_EQUAL_INT(77, auth.pat_token_id);
    TEST_ASSERT_EQUAL_STRING("77", auth.client_id);
    TEST_ASSERT_EQUAL_INT(9101, auth.user_id);
    TEST_ASSERT_EQUAL_STRING("pat", g_seen_token_kind);
    TEST_ASSERT_EQUAL_STRING("77", g_seen_client_id);
    TEST_ASSERT_EQUAL_INT(9101, g_seen_account_id);
    mcp_auth_result_cleanup(&auth);
}

void test_pat_policy_denied_has_no_www_authenticate(void) {
    McpAuthResult auth;
    char *body;

    test_app.mcp.ConnectionPolicyQueryRef = 4652;
    g_policy_mode = 0;
    mcp_auth_set_pat_accept_ex_hook(pat_accept_ex_hook);
    auth_service_database_test_set_query_fn(pat_query);
    TEST_ASSERT_FALSE(accept_pat(&auth));
    TEST_ASSERT_EQUAL(MCP_AUTH_REJECT_DENIED, auth.reject_reason);
    TEST_ASSERT_EQUAL_STRING("policy_denied", auth.deny_reason);
    body = mcp_auth_denied_body(&test_app.mcp, &auth);
    TEST_ASSERT_NOT_NULL(body);
    TEST_ASSERT_NOT_NULL(strstr(body, "\"error\":\"connection_denied\""));
    TEST_ASSERT_NOT_NULL(strstr(body, "\"reason\":\"policy_denied\""));
    TEST_ASSERT_EQUAL(MHD_YES, mcp_queue_auth_json((struct MHD_Connection *)&mock_conn,
                                                   MHD_HTTP_FORBIDDEN, body, 0));
    TEST_ASSERT_EQUAL(MHD_HTTP_FORBIDDEN, mock_mhd_get_last_status_code());
    TEST_ASSERT_TRUE(mock_mhd_header_was_added("Content-Type", "application/json"));
    TEST_ASSERT_FALSE(mock_mhd_header_name_added("WWW-Authenticate"));
    mcp_auth_result_cleanup(&auth);
}

void test_pat_policy_replace_required_body(void) {
    McpAuthResult auth;
    char *body;

    free(test_app.mcp.ConnectionReplaceUrl);
    test_app.mcp.ConnectionReplaceUrl = strdup("https://www.500nodes.com/amanapada/?mcp_connections=1");
    test_app.mcp.ConnectionPolicyQueryRef = 4652;
    g_policy_mode = 3;
    mcp_auth_set_pat_accept_ex_hook(pat_accept_ex_hook);
    auth_service_database_test_set_query_fn(pat_query);
    TEST_ASSERT_FALSE(accept_pat(&auth));
    TEST_ASSERT_EQUAL_STRING("replace_required", auth.deny_reason);
    TEST_ASSERT_EQUAL_INT(1, auth.deny_limit);
    body = mcp_auth_denied_body(&test_app.mcp, &auth);
    TEST_ASSERT_NOT_NULL(body);
    TEST_ASSERT_NOT_NULL(strstr(body, "\"limit\":1"));
    TEST_ASSERT_NOT_NULL(strstr(body, "\"active\":[{\"client_id\":\"c\"}]"));
    TEST_ASSERT_NOT_NULL(strstr(body, "https://www.500nodes.com/amanapada/?mcp_connections=1"));
    free(body);
    mcp_auth_result_cleanup(&auth);
}

void test_pat_policy_backend_retry_after(void) {
    McpAuthResult auth;
    char *body;

    test_app.mcp.ConnectionPolicyQueryRef = 4652;
    g_policy_mode = 2;
    mcp_auth_set_pat_accept_ex_hook(pat_accept_ex_hook);
    auth_service_database_test_set_query_fn(pat_query);
    TEST_ASSERT_FALSE(accept_pat(&auth));
    TEST_ASSERT_EQUAL(MCP_AUTH_REJECT_BACKEND, auth.reject_reason);
    body = strdup("{\"error\":\"auth_backend_unavailable\"}");
    TEST_ASSERT_NOT_NULL(body);
    TEST_ASSERT_EQUAL(MHD_YES, mcp_queue_auth_json((struct MHD_Connection *)&mock_conn,
                                                   MHD_HTTP_SERVICE_UNAVAILABLE, body, 5));
    TEST_ASSERT_EQUAL(MHD_HTTP_SERVICE_UNAVAILABLE, mock_mhd_get_last_status_code());
    TEST_ASSERT_TRUE(mock_mhd_header_was_added("Retry-After", "5"));
    TEST_ASSERT_FALSE(mock_mhd_header_name_added("WWW-Authenticate"));
    mcp_auth_result_cleanup(&auth);
}

void test_idp_account_query_binds_user(void) {
    McpAuthResult auth;

    test_app.mcp.AcceptHydrogenJWT = false;
    test_app.mcp.AcceptOidcIdP = true;
    test_app.mcp.Database = strdup("Acuranzo");
    test_app.mcp.OidcAccountQueryRef = 4700;
    mcp_auth_set_oidc_idp_hook(hook_idp_ok);
    auth_service_database_test_set_query_fn(pat_query);
    TEST_ASSERT_TRUE(mcp_validate_bearer("Bearer x", NULL, 0, &test_app.mcp, &test_app, &auth));
    TEST_ASSERT_EQUAL(MCP_AUTH_KIND_OIDC_IDP, auth.kind);
    TEST_ASSERT_EQUAL_INT(42, auth.user_id);
    TEST_ASSERT_EQUAL_STRING("Acuranzo", auth.database);
    TEST_ASSERT_EQUAL_INT(0, pat_ref_count(SESSION_CLAIMS_QUERY_REF_DEFAULT));
    mcp_auth_result_cleanup(&auth);
}

void test_pat_exempt_skips_claims(void) {
    McpAuthResult auth;

    test_app.mcp.ExemptPatFromClaims = true;
    auth_service_database_test_set_query_fn(pat_query);
    configure_pat_claims("session.tree_id", SESSION_CLAIMS_QUERY_REF_DEFAULT);
    TEST_ASSERT_TRUE(accept_pat(&auth));
    TEST_ASSERT_TRUE(auth.is_pat);
    TEST_ASSERT_EQUAL_INT(0, auth.user_id);
    TEST_ASSERT_NULL(auth.session);
    TEST_ASSERT_EQUAL_INT(0, pat_ref_count(SESSION_CLAIMS_QUERY_REF_DEFAULT));
    mcp_auth_result_cleanup(&auth);
}

void test_hydrogen_policy_off_by_default(void) {
    McpAuthResult auth;

    set_valid_jwt();
    test_app.mcp.ConnectionPolicyQueryRef = 4652;
    auth_service_database_test_set_query_fn(pat_query);
    TEST_ASSERT_TRUE(mcp_validate_bearer("Bearer good", NULL, 0, &test_app.mcp, &test_app, &auth));
    TEST_ASSERT_EQUAL_INT(0, pat_ref_count(4652));
    mcp_auth_result_cleanup(&auth);

    g_pat_query_count = 0;
    g_policy_mode = 1;
    test_app.mcp.ConnectionPolicyAppliesToHydrogenJWT = true;
    TEST_ASSERT_TRUE(mcp_validate_bearer("Bearer good", NULL, 0, &test_app.mcp, &test_app, &auth));
    TEST_ASSERT_EQUAL_STRING("hydrogen_jwt", g_seen_token_kind);
    TEST_ASSERT_GREATER_THAN(0, pat_ref_count(4652));
    mcp_auth_result_cleanup(&auth);
}

void test_limits_inert_concurrency_and_rate(void) {
    McpAuthResult auth;
    int retry = 0;
    const char *reason = NULL;
    int i;
    char *body;

    memset(&auth, 0, sizeof(auth));
    auth.user_id = 9;
    auth.is_pat = true;
    TEST_ASSERT_TRUE(mcp_limit_reserve(&test_app.mcp, &auth, &retry, &reason));
    TEST_ASSERT_FALSE(auth.limit_held);

    auth.user_id = 0;
    test_app.mcp.ConnectionMaxInFlight = 4;
    TEST_ASSERT_TRUE(mcp_limit_reserve(&test_app.mcp, &auth, &retry, &reason));
    TEST_ASSERT_FALSE(auth.limit_held);

    auth.user_id = 9;
    test_app.mcp.ConnectionRatePerMinute = 0;
    for (i = 0; i < 4; i++) {
        McpAuthResult slot;

        memset(&slot, 0, sizeof(slot));
        slot.user_id = 9;
        slot.is_pat = true;
        TEST_ASSERT_TRUE(mcp_limit_reserve(&test_app.mcp, &slot, &retry, &reason));
        TEST_ASSERT_TRUE(slot.limit_held);
    }
    TEST_ASSERT_FALSE(mcp_limit_reserve(&test_app.mcp, &auth, &retry, &reason));
    TEST_ASSERT_EQUAL_STRING("concurrency", reason);
    TEST_ASSERT_EQUAL_INT(1, retry);
    TEST_ASSERT_FALSE(auth.limit_held);
    mcp_limit_reset();

    test_app.mcp.ConnectionMaxInFlight = 0;
    test_app.mcp.ConnectionRatePerMinute = 2;
    test_app.mcp.ConnectionRateBurst = 2;
    for (i = 0; i < 2; i++) {
        McpAuthResult slot;

        memset(&slot, 0, sizeof(slot));
        slot.user_id = 9;
        slot.is_pat = true;
        TEST_ASSERT_TRUE(mcp_limit_reserve(&test_app.mcp, &slot, &retry, &reason));
    }
    TEST_ASSERT_FALSE(mcp_limit_reserve(&test_app.mcp, &auth, &retry, &reason));
    TEST_ASSERT_EQUAL_STRING("rate", reason);
    TEST_ASSERT_GREATER_THAN(0, retry);
    body = mcp_limit_rate_body(reason, retry);
    TEST_ASSERT_NOT_NULL(body);
    TEST_ASSERT_NOT_NULL(strstr(body, "\"error\":\"rate_limited\""));
    TEST_ASSERT_NOT_NULL(strstr(body, "\"reason\":\"rate\""));
    TEST_ASSERT_EQUAL(MHD_YES, mcp_queue_auth_json((struct MHD_Connection *)&mock_conn,
                                                   MHD_HTTP_TOO_MANY_REQUESTS, body, retry));
    TEST_ASSERT_EQUAL(MHD_HTTP_TOO_MANY_REQUESTS, mock_mhd_get_last_status_code());
    TEST_ASSERT_TRUE(mock_mhd_header_name_added("Retry-After"));
    TEST_ASSERT_FALSE(mock_mhd_header_name_added("WWW-Authenticate"));
    mcp_limit_reset();
}

int main(void) {
    UNITY_BEGIN();
    RUN_TEST(test_validate_bearer_missing);
    RUN_TEST(test_validate_bearer_malformed);
    RUN_TEST(test_validate_bearer_reserved_hydrogen);
    RUN_TEST(test_validate_bearer_bad_hydrogen_jwt);
    RUN_TEST(test_validate_bearer_expired_hydrogen_jwt);
    RUN_TEST(test_validate_bearer_unavailable_hydrogen_jwt);
    RUN_TEST(test_validate_bearer_happy_hydrogen_jwt);
    RUN_TEST(test_validate_bearer_require_jwt_false);
    RUN_TEST(test_validate_bearer_idp_reject);
    RUN_TEST(test_validate_bearer_idp_accept);
    RUN_TEST(test_validate_bearer_rp_reject);
    RUN_TEST(test_validate_bearer_rp_accept);
    RUN_TEST(test_validate_bearer_aud_mismatch);
    RUN_TEST(test_validate_bearer_scope_mismatch);
    RUN_TEST(test_www_authenticate_and_prm_shape);
    RUN_TEST(test_send_unauthorized_header);
    RUN_TEST(test_prm_rp_issuers);
    RUN_TEST(test_auth_resource_explicit);
    RUN_TEST(test_prm_metadata_empty_resource);
    RUN_TEST(test_prm_metadata_uses_resource_path);
    RUN_TEST(test_body_params_hydrogen);
    RUN_TEST(test_validate_null_cfg);
    RUN_TEST(test_scopes_and_aud_helpers);
    RUN_TEST(test_copy_oidc_and_cleanup_null);
    RUN_TEST(test_try_hydrogen_no_bearer);
    RUN_TEST(test_try_hydrogen_aud_mismatch);
    RUN_TEST(test_try_hydrogen_aud_match);
    RUN_TEST(test_try_hydrogen_login_aud_app_id);
    RUN_TEST(test_try_hydrogen_chat_aud_rejected);
    RUN_TEST(test_rp_hook_aud_and_scope);
    RUN_TEST(test_rp_no_app);
    RUN_TEST(test_derived_resource);
    RUN_TEST(test_send_unauthorized_create_fail);
    RUN_TEST(test_hydrogen_jwt_empty_database);
    RUN_TEST(test_idp_no_hook_no_context);
    RUN_TEST(test_idp_issuer_mismatch);
    RUN_TEST(test_idp_hook_fail_with_claims);
    RUN_TEST(test_idp_copy_fails_no_sub);
    RUN_TEST(test_try_one_rp_discovery_fail);
    RUN_TEST(test_try_one_rp_split_and_header_and_sig);
    RUN_TEST(test_try_oidc_rp_provider_loop);
    RUN_TEST(test_pat_no_claim_params_leaves_session_empty);
    RUN_TEST(test_pat_binds_session_claims);
    RUN_TEST(test_pat_accepts_empty_session_object);
    RUN_TEST(test_pat_refuses_when_claims_query_fails);
    RUN_TEST(test_pat_refuses_non_positive_sub);
    RUN_TEST(test_pat_user_id_only_skips_session_query);
    RUN_TEST(test_pat_unknown_grant_is_not_claims);
    RUN_TEST(test_aud_required_rejects_empty);
    RUN_TEST(test_pat_ex_hook_policy_allow);
    RUN_TEST(test_pat_policy_denied_has_no_www_authenticate);
    RUN_TEST(test_pat_policy_replace_required_body);
    RUN_TEST(test_pat_policy_backend_retry_after);
    RUN_TEST(test_idp_account_query_binds_user);
    RUN_TEST(test_pat_exempt_skips_claims);
    RUN_TEST(test_hydrogen_policy_off_by_default);
    RUN_TEST(test_limits_inert_concurrency_and_rate);
    return UNITY_END();
}
