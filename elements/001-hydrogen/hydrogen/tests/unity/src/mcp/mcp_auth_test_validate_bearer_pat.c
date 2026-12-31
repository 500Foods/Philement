/*
 * Unity Test File: mcp_auth_test_validate_bearer_pat.c
 *
 * Personal-access-token, account-query, and connection-policy cases for
 * mcp_validate_bearer. Split from mcp_auth_test_validate_bearer.c so each
 * file stays under the 1000-line source cap.
 */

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

void test_pat_no_claim_params_leaves_session_empty(void);
void test_pat_binds_session_claims(void);
void test_pat_accepts_empty_session_object(void);
void test_pat_refuses_when_claims_query_fails(void);
void test_pat_refuses_non_positive_sub(void);
void test_pat_user_id_only_skips_session_query(void);
void test_pat_unknown_grant_is_not_claims(void);
void test_pat_ex_hook_policy_allow(void);
void test_pat_policy_denied_has_no_www_authenticate(void);
void test_pat_policy_replace_required_body(void);
void test_pat_policy_backend_retry_after(void);
void test_idp_account_query_binds_user(void);
void test_pat_exempt_skips_claims(void);
void test_hydrogen_policy_off_by_default(void);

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

int main(void) {
    UNITY_BEGIN();
    RUN_TEST(test_pat_no_claim_params_leaves_session_empty);
    RUN_TEST(test_pat_binds_session_claims);
    RUN_TEST(test_pat_accepts_empty_session_object);
    RUN_TEST(test_pat_refuses_when_claims_query_fails);
    RUN_TEST(test_pat_refuses_non_positive_sub);
    RUN_TEST(test_pat_user_id_only_skips_session_query);
    RUN_TEST(test_pat_unknown_grant_is_not_claims);
    RUN_TEST(test_pat_ex_hook_policy_allow);
    RUN_TEST(test_pat_policy_denied_has_no_www_authenticate);
    RUN_TEST(test_pat_policy_replace_required_body);
    RUN_TEST(test_pat_policy_backend_retry_after);
    RUN_TEST(test_idp_account_query_binds_user);
    RUN_TEST(test_pat_exempt_skips_claims);
    RUN_TEST(test_hydrogen_policy_off_by_default);
    return UNITY_END();
}
