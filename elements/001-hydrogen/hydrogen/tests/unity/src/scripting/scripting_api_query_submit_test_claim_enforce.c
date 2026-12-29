/*
 * Unity Test File: scripting_api_query_submit claim enforcement
 *
 * Session-invoked H.query, H.altquery, and H.authquery refuse a mapped
 * parameter that is not the claim integer. An unbound job is not checked.
 */

#include <src/hydrogen.h>
#include <unity.h>

#include <stdlib.h>
#include <string.h>

#include <jansson.h>
#include <lua.h>
#include <lauxlib.h>
#include <lualib.h>

#define USE_MOCK_DBQUEUE
#include <unity/mocks/mock_dbqueue.h>
#define USE_MOCK_GENERATE_QUERY_ID
#include <unity/mocks/mock_generate_query_id.h>
#define USE_MOCK_AUTH_SERVICE_JWT
#include <unity/mocks/mock_auth_service_jwt.h>

#include <src/api/conduit/helpers/claim_params.h>
#include <src/config/config_databases.h>
#include <src/scripting/scripting_api_internal.h>
#include <src/scripting/scripting_handle.h>
#include <src/scripting/scripting_session.h>

extern DatabaseQueueManager *global_queue_manager;

void test_claim_match_allows_submit(void);
void test_claim_mismatch_refuses(void);
void test_claim_missing_required_refuses(void);
void test_claim_zero_present_is_mismatch(void);
void test_claim_wrong_type_is_mismatch(void);
void test_claim_missing_and_mismatch_prefers_mismatch(void);
void test_claim_negative_match_allows(void);
void test_claim_unbound_job_allows(void);
void test_claim_unconfigured_connection_allows(void);
void test_claim_altquery_cross_database_mismatch(void);
void test_claim_altquery_other_without_claims_allows(void);
void test_claim_authquery_uses_token(void);
void test_claim_authquery_token_mismatch(void);
void test_claim_query_sync_refuses_without_submit(void);

static lua_State *L = NULL;
static AppConfig test_config;
static DatabaseQueue test_db_queue;
static DatabaseQueueManager test_dqm;

static void use_config(void) {
    memset(&test_config, 0, sizeof(test_config));
    test_config.scripting.DefaultQueryTimeout = 5;
    app_config = &test_config;
}

static DatabaseConnection *add_conn(const char *name, const char *connection_name) {
    DatabaseConnection *conn;
    char *owned_name;
    char *owned_connection;

    if (test_config.databases.connection_count >= MAX_DATABASES) {
        return NULL;
    }
    owned_name = strdup(name);
    owned_connection = strdup(connection_name);
    if (!owned_name || !owned_connection) {
        free(owned_name);
        free(owned_connection);
        return NULL;
    }
    conn = &test_config.databases.connections[test_config.databases.connection_count];
    memset(conn, 0, sizeof(*conn));
    conn->enabled = true;
    conn->name = owned_name;
    conn->connection_name = owned_connection;
    test_config.databases.connection_count++;
    return conn;
}

static bool add_claim(DatabaseConnection *conn, const char *name, const char *path,
                      bool required) {
    char *owned_name;
    char *owned_path;
    int n;

    if (!conn || conn->claim_param_count >= MAX_CLAIM_PARAMS) {
        return false;
    }
    owned_name = strdup(name);
    owned_path = strdup(path);
    if (!owned_name || !owned_path) {
        free(owned_name);
        free(owned_path);
        return false;
    }
    n = conn->claim_param_count;
    conn->claim_params[n].name = owned_name;
    conn->claim_params[n].path = owned_path;
    conn->claim_param_count = n + 1;
    if (required) {
        if (conn->required_auth_param_count >= MAX_CLAIM_PARAMS) {
            return false;
        }
        conn->required_auth_params[conn->required_auth_param_count] = strdup(name);
        if (!conn->required_auth_params[conn->required_auth_param_count]) {
            return false;
        }
        conn->required_auth_param_count++;
    }
    return true;
}

static void set_default_db(const char *name) {
    free(test_config.scripting.DefaultDatabase);
    test_config.scripting.DefaultDatabase = strdup(name);
}

static void allow_queue(void) {
    memset(&test_db_queue, 0, sizeof(test_db_queue));
    memset(&test_dqm, 0, sizeof(test_dqm));
    global_queue_manager = &test_dqm;
    mock_dbqueue_set_get_database_result(&test_db_queue);
    mock_dbqueue_set_submit_query_result(true);
    mock_generate_query_id_set_result("claim-1");
}

static void bind_tree(int user_id, const char *database, int tree_id, bool present) {
    json_t *session = NULL;

    if (present) {
        session = json_object();
        if (session) {
            json_object_set_new(session, "tree_id", json_integer(tree_id));
        }
    }
    TEST_ASSERT_TRUE(scripting_session_bind(L, user_id, database, session));
    json_decref(session);
}

static void push_sql_int(const char *sql, const char *key, int value) {
    lua_settop(L, 0);
    lua_pushstring(L, sql);
    lua_newtable(L);
    lua_pushinteger(L, value);
    lua_setfield(L, -2, key);
}

static void push_sql_string(const char *sql, const char *key, const char *value) {
    lua_settop(L, 0);
    lua_pushstring(L, sql);
    lua_newtable(L);
    lua_pushstring(L, value);
    lua_setfield(L, -2, key);
}

static DatabaseConnection *home_with_tree(bool required) {
    DatabaseConnection *conn;

    use_config();
    set_default_db("Acuranzo");
    conn = add_conn("Acuranzo", "Acuranzo");
    TEST_ASSERT_NOT_NULL(conn);
    TEST_ASSERT_TRUE(add_claim(conn, "tree_id", "session.tree_id", required));
    return conn;
}

void setUp(void) {
    mock_dbqueue_reset_all();
    mock_generate_query_id_reset();
    mock_auth_service_jwt_reset_all();
    memset(&test_config, 0, sizeof(test_config));
    app_config = NULL;
    global_queue_manager = NULL;
    L = luaL_newstate();
    TEST_ASSERT_NOT_NULL(L);
    luaL_openlibs(L);
    H_Handle_install_metatable(L);
}

void tearDown(void) {
    int i;

    if (L) {
        scripting_session_clear(L);
        lua_close(L);
        L = NULL;
    }
    free(test_config.scripting.DefaultDatabase);
    test_config.scripting.DefaultDatabase = NULL;
    for (i = 0; i < test_config.databases.connection_count && i < MAX_DATABASES; i++) {
        cleanup_database_connection(&test_config.databases.connections[i]);
    }
    test_config.databases.connection_count = 0;
    app_config = NULL;
    global_queue_manager = NULL;
    mock_dbqueue_reset_all();
    mock_generate_query_id_reset();
    mock_auth_service_jwt_reset_all();
}

void test_claim_match_allows_submit(void) {
    H_Handle *h;

    home_with_tree(true);
    allow_queue();
    bind_tree(42, "Acuranzo", 7, true);
    push_sql_int("SELECT 1", "tree_id", 7);
    TEST_ASSERT_EQUAL_INT(1, H_lua_query(L));
    h = H_Handle_check(L, -1);
    TEST_ASSERT_NOT_NULL(h);
    TEST_ASSERT_NULL(h->error);
    TEST_ASSERT_NOT_NULL(h->query_id);
    TEST_ASSERT_TRUE(mock_dbqueue_submit_query_called());
}

void test_claim_mismatch_refuses(void) {
    H_Handle *h;

    home_with_tree(true);
    bind_tree(42, "Acuranzo", 7, true);
    push_sql_int("SELECT 1", "tree_id", 8);
    TEST_ASSERT_EQUAL_INT(1, H_lua_query(L));
    h = H_Handle_check(L, -1);
    TEST_ASSERT_NOT_NULL(h);
    TEST_ASSERT_EQUAL_STRING(CONDUIT_CLAIM_MISMATCH_ERROR, h->error);
    TEST_ASSERT_NULL(h->query_id);
    TEST_ASSERT_FALSE(mock_dbqueue_submit_query_called());
}

void test_claim_missing_required_refuses(void) {
    H_Handle *h;
    char expected[160];

    home_with_tree(true);
    bind_tree(42, "Acuranzo", 7, true);
    lua_settop(L, 0);
    lua_pushstring(L, "SELECT 1");
    TEST_ASSERT_EQUAL_INT(1, H_lua_query(L));
    h = H_Handle_check(L, -1);
    TEST_ASSERT_NOT_NULL(h);
    snprintf(expected, sizeof(expected), "%s%s", CONDUIT_CLAIM_MISSING_PREFIX, "tree_id");
    TEST_ASSERT_EQUAL_STRING(expected, h->error);
    TEST_ASSERT_NULL(h->query_id);
    TEST_ASSERT_FALSE(mock_dbqueue_submit_query_called());
}

void test_claim_zero_present_is_mismatch(void) {
    H_Handle *h;

    home_with_tree(false);
    bind_tree(42, "Acuranzo", 0, true);
    push_sql_int("SELECT 1", "tree_id", 0);
    TEST_ASSERT_EQUAL_INT(1, H_lua_query(L));
    h = H_Handle_check(L, -1);
    TEST_ASSERT_NOT_NULL(h);
    TEST_ASSERT_EQUAL_STRING(CONDUIT_CLAIM_MISMATCH_ERROR, h->error);
    TEST_ASSERT_FALSE(mock_dbqueue_submit_query_called());
}

void test_claim_wrong_type_is_mismatch(void) {
    H_Handle *h;

    home_with_tree(false);
    bind_tree(42, "Acuranzo", 7, true);
    push_sql_string("SELECT 1", "tree_id", "7");
    TEST_ASSERT_EQUAL_INT(1, H_lua_query(L));
    h = H_Handle_check(L, -1);
    TEST_ASSERT_NOT_NULL(h);
    TEST_ASSERT_EQUAL_STRING(CONDUIT_CLAIM_MISMATCH_ERROR, h->error);
    TEST_ASSERT_FALSE(mock_dbqueue_submit_query_called());
}

void test_claim_missing_and_mismatch_prefers_mismatch(void) {
    H_Handle *h;
    DatabaseConnection *conn;

    home_with_tree(true);
    conn = &test_config.databases.connections[0];
    TEST_ASSERT_TRUE(add_claim(conn, "leaf_id", "session.leaf_id", true));
    bind_tree(42, "Acuranzo", 7, true);
    {
        json_t *session = json_object();
        TEST_ASSERT_NOT_NULL(session);
        json_object_set_new(session, "tree_id", json_integer(7));
        json_object_set_new(session, "leaf_id", json_integer(4));
        TEST_ASSERT_TRUE(scripting_session_bind(L, 42, "Acuranzo", session));
        json_decref(session);
    }
    push_sql_int("SELECT 1", "leaf_id", 5);
    TEST_ASSERT_EQUAL_INT(1, H_lua_query(L));
    h = H_Handle_check(L, -1);
    TEST_ASSERT_NOT_NULL(h);
    TEST_ASSERT_EQUAL_STRING(CONDUIT_CLAIM_MISMATCH_ERROR, h->error);
    TEST_ASSERT_FALSE(mock_dbqueue_submit_query_called());
}

void test_claim_negative_match_allows(void) {
    H_Handle *h;

    home_with_tree(true);
    allow_queue();
    bind_tree(42, "Acuranzo", -3, true);
    push_sql_int("SELECT 1", "tree_id", -3);
    TEST_ASSERT_EQUAL_INT(1, H_lua_query(L));
    h = H_Handle_check(L, -1);
    TEST_ASSERT_NOT_NULL(h);
    TEST_ASSERT_NULL(h->error);
    TEST_ASSERT_TRUE(mock_dbqueue_submit_query_called());
}

void test_claim_unbound_job_allows(void) {
    H_Handle *h;

    home_with_tree(true);
    allow_queue();
    push_sql_int("SELECT 1", "tree_id", 99);
    TEST_ASSERT_EQUAL_INT(1, H_lua_query(L));
    h = H_Handle_check(L, -1);
    TEST_ASSERT_NOT_NULL(h);
    TEST_ASSERT_NULL(h->error);
    TEST_ASSERT_TRUE(mock_dbqueue_submit_query_called());
}

void test_claim_unconfigured_connection_allows(void) {
    H_Handle *h;
    DatabaseConnection *conn;

    use_config();
    set_default_db("Acuranzo");
    conn = add_conn("Acuranzo", "Acuranzo");
    TEST_ASSERT_NOT_NULL(conn);
    allow_queue();
    bind_tree(42, "Acuranzo", 7, true);
    push_sql_int("SELECT 1", "tree_id", 8);
    TEST_ASSERT_EQUAL_INT(1, H_lua_query(L));
    h = H_Handle_check(L, -1);
    TEST_ASSERT_NOT_NULL(h);
    TEST_ASSERT_NULL(h->error);
    TEST_ASSERT_TRUE(mock_dbqueue_submit_query_called());
}

void test_claim_altquery_cross_database_mismatch(void) {
    H_Handle *h;
    DatabaseConnection *other;

    use_config();
    other = add_conn("Other", "Other");
    TEST_ASSERT_NOT_NULL(other);
    TEST_ASSERT_TRUE(add_claim(other, "tree_id", "session.tree_id", false));
    bind_tree(42, "Home", 7, true);
    lua_settop(L, 0);
    lua_pushstring(L, "Other");
    lua_pushstring(L, "SELECT 1");
    lua_newtable(L);
    lua_pushinteger(L, 7);
    lua_setfield(L, -2, "tree_id");
    TEST_ASSERT_EQUAL_INT(1, H_lua_altquery(L));
    h = H_Handle_check(L, -1);
    TEST_ASSERT_NOT_NULL(h);
    TEST_ASSERT_EQUAL_STRING(CONDUIT_CLAIM_MISMATCH_ERROR, h->error);
    TEST_ASSERT_FALSE(mock_dbqueue_submit_query_called());
}

void test_claim_altquery_other_without_claims_allows(void) {
    H_Handle *h;
    DatabaseConnection *plain;

    use_config();
    plain = add_conn("Plain", "Plain");
    TEST_ASSERT_NOT_NULL(plain);
    allow_queue();
    bind_tree(42, "Home", 7, true);
    lua_settop(L, 0);
    lua_pushstring(L, "Plain");
    lua_pushstring(L, "SELECT 1");
    lua_newtable(L);
    lua_pushinteger(L, 8);
    lua_setfield(L, -2, "tree_id");
    TEST_ASSERT_EQUAL_INT(1, H_lua_altquery(L));
    h = H_Handle_check(L, -1);
    TEST_ASSERT_NOT_NULL(h);
    TEST_ASSERT_NULL(h->error);
    TEST_ASSERT_TRUE(mock_dbqueue_submit_query_called());
}

static void set_token(const char *database, int tree_id) {
    jwt_claims_t claims;
    jwt_validation_result_t result;
    json_t *session = json_object();

    TEST_ASSERT_NOT_NULL(session);
    json_object_set_new(session, "tree_id", json_integer(tree_id));
    memset(&claims, 0, sizeof(claims));
    claims.database = (char *)database;
    claims.user_id = 42;
    claims.session = session;
    memset(&result, 0, sizeof(result));
    result.valid = true;
    result.claims = &claims;
    mock_auth_service_jwt_set_validation_result(result);
    json_decref(session);
}

void test_claim_authquery_uses_token(void) {
    H_Handle *h;

    home_with_tree(true);
    allow_queue();
    bind_tree(42, "Acuranzo", 1, true);
    set_token("Acuranzo", 9);
    lua_settop(L, 0);
    lua_pushstring(L, "token");
    lua_pushstring(L, "SELECT 1");
    lua_newtable(L);
    lua_pushinteger(L, 9);
    lua_setfield(L, -2, "tree_id");
    TEST_ASSERT_EQUAL_INT(1, H_lua_authquery(L));
    h = H_Handle_check(L, -1);
    TEST_ASSERT_NOT_NULL(h);
    TEST_ASSERT_NULL(h->error);
    TEST_ASSERT_TRUE(mock_dbqueue_submit_query_called());
}

void test_claim_authquery_token_mismatch(void) {
    H_Handle *h;

    home_with_tree(true);
    bind_tree(42, "Acuranzo", 9, true);
    set_token("Acuranzo", 9);
    lua_settop(L, 0);
    lua_pushstring(L, "token");
    lua_pushstring(L, "SELECT 1");
    lua_newtable(L);
    lua_pushinteger(L, 1);
    lua_setfield(L, -2, "tree_id");
    TEST_ASSERT_EQUAL_INT(1, H_lua_authquery(L));
    h = H_Handle_check(L, -1);
    TEST_ASSERT_NOT_NULL(h);
    TEST_ASSERT_EQUAL_STRING(CONDUIT_CLAIM_MISMATCH_ERROR, h->error);
    TEST_ASSERT_FALSE(mock_dbqueue_submit_query_called());
}

void test_claim_query_sync_refuses_without_submit(void) {
    home_with_tree(true);
    bind_tree(42, "Acuranzo", 7, true);
    push_sql_int("SELECT 1", "tree_id", 8);
    TEST_ASSERT_EQUAL_INT(2, H_lua_query_sync(L));
    TEST_ASSERT_TRUE(lua_isnil(L, -2));
    TEST_ASSERT_EQUAL_STRING(CONDUIT_CLAIM_MISMATCH_ERROR, lua_tostring(L, -1));
    TEST_ASSERT_FALSE(mock_dbqueue_submit_query_called());
}

int main(void) {
    UNITY_BEGIN();
    RUN_TEST(test_claim_match_allows_submit);
    RUN_TEST(test_claim_mismatch_refuses);
    RUN_TEST(test_claim_missing_required_refuses);
    RUN_TEST(test_claim_zero_present_is_mismatch);
    RUN_TEST(test_claim_wrong_type_is_mismatch);
    RUN_TEST(test_claim_missing_and_mismatch_prefers_mismatch);
    RUN_TEST(test_claim_negative_match_allows);
    RUN_TEST(test_claim_unbound_job_allows);
    RUN_TEST(test_claim_unconfigured_connection_allows);
    RUN_TEST(test_claim_altquery_cross_database_mismatch);
    RUN_TEST(test_claim_altquery_other_without_claims_allows);
    RUN_TEST(test_claim_authquery_uses_token);
    RUN_TEST(test_claim_authquery_token_mismatch);
    RUN_TEST(test_claim_query_sync_refuses_without_submit);
    return UNITY_END();
}
