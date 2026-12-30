/*
 * Unity Test File: session-claim configuration
 * load_database_claim_config and the DatabaseConnection fields it fills.
 */

#include <src/hydrogen.h>
#include <unity.h>

#include <src/config/config.h>
#include <src/config/config_databases.h>

#include "mock_logging.h"

bool initialize_config_defaults(AppConfig* config);

static json_t* base_conn(void);
static json_t* array_root(json_t* conn);
static bool load_array(AppConfig* config, json_t* conn, json_t** root_out);
static void release_config(AppConfig* config, json_t* root);
static void expect_fail(json_t* conn, const char* detail);
static const ClaimParam* claim_named(const DatabaseConnection* conn, const char* name);
static void set_ident(char* buf, size_t len, char fill);

static void test_claim_config_absent_is_off(void);
static void test_claim_config_user_id_only(void);
static void test_claim_config_session_path_defaults_ref(void);
static void test_claim_config_explicit_ref(void);
static void test_claim_config_user_id_explicit_ref(void);
static void test_claim_config_required_present(void);
static void test_claim_config_empty_required_array(void);
static void test_claim_config_session_user_id_key(void);
static void test_claim_config_thirty_two_entries(void);
static void test_claim_config_name_at_limit(void);
static void test_claim_config_session_key_at_limit(void);
static void test_claim_config_ref_at_limit(void);
static void test_claim_config_blobcell_stored(void);
static void test_claim_config_disabled_valid(void);
static void test_claim_config_object_format(void);
static void test_claim_config_dump_lines(void);
static void test_claim_config_empty_object(void);
static void test_claim_config_not_object(void);
static void test_claim_config_value_not_string(void);
static void test_claim_config_rejected_top_level_paths(void);
static void test_claim_config_path_session_empty(void);
static void test_claim_config_path_two_levels(void);
static void test_claim_config_path_bad_session_token(void);
static void test_claim_config_bad_name(void);
static void test_claim_config_name_too_long(void);
static void test_claim_config_too_many_claims(void);
static void test_claim_config_required_not_array(void);
static void test_claim_config_required_not_string(void);
static void test_claim_config_required_missing_name(void);
static void test_claim_config_required_without_claims(void);
static void test_claim_config_required_duplicate(void);
static void test_claim_config_required_bad_identifier(void);
static void test_claim_config_required_too_many(void);
static void test_claim_config_ref_string(void);
static void test_claim_config_ref_real(void);
static void test_claim_config_ref_zero(void);
static void test_claim_config_ref_negative(void);
static void test_claim_config_ref_too_large(void);
static void test_claim_config_ref_without_claims(void);
static void test_claim_config_disabled_invalid(void);
static void test_claim_config_object_format_invalid(void);
static void test_claim_config_later_connection_invalid(void);
static void test_claim_config_unnamed(void);
static void test_claim_helpers_token_and_path(void);
static void test_claim_helpers_null_and_cleanup(void);

void setUp(void) {
    mock_logging_reset_all();
}

void tearDown(void) {
}

static json_t* base_conn(void) {
    json_t* conn = json_object();

    json_object_set_new(conn, "Name", json_string("TestDB"));
    json_object_set_new(conn, "Enabled", json_true());
    json_object_set_new(conn, "Type", json_string("sqlite"));
    json_object_set_new(conn, "Database", json_string("test.db"));
    return conn;
}

static json_t* array_root(json_t* conn) {
    json_t* root = json_object();
    json_t* databases = json_object();
    json_t* connections = json_array();

    json_array_append_new(connections, conn);
    json_object_set_new(databases, "Connections", connections);
    json_object_set_new(root, "Databases", databases);
    return root;
}

static bool load_array(AppConfig* config, json_t* conn, json_t** root_out) {
    json_t* root;

    memset(config, 0, sizeof(*config));
    initialize_config_defaults(config);
    root = array_root(conn);
    *root_out = root;
    return load_database_config(root, config);
}

static void release_config(AppConfig* config, json_t* root) {
    if (root) {
        json_decref(root);
    }
    cleanup_database_config(&config->databases);
}

static void expect_fail(json_t* conn, const char* detail) {
    AppConfig config;
    json_t* root = NULL;
    bool ok;
    bool saw_name;
    bool saw_detail;

    ok = load_array(&config, conn, &root);
    saw_name = mock_logging_message_contains("Database TestDB:");
    saw_detail = mock_logging_message_contains(detail);
    release_config(&config, root);
    TEST_ASSERT_FALSE(ok);
    TEST_ASSERT_TRUE(saw_name);
    TEST_ASSERT_TRUE(saw_detail);
}

static const ClaimParam* claim_named(const DatabaseConnection* conn, const char* name) {
    int i;

    for (i = 0; i < conn->claim_param_count; i++) {
        if (conn->claim_params[i].name && strcmp(conn->claim_params[i].name, name) == 0) {
            return &conn->claim_params[i];
        }
    }
    return NULL;
}

static void set_ident(char* buf, size_t len, char fill) {
    size_t i;

    buf[0] = 'A';
    for (i = 1; i < len; i++) {
        buf[i] = fill;
    }
    buf[len] = '\0';
}

static void test_claim_config_absent_is_off(void) {
    AppConfig config;
    json_t* root = NULL;
    bool ok;
    int count;
    int required;
    int ref;
    bool enabled;
    int timeout;

    ok = load_array(&config, base_conn(), &root);
    count = config.databases.connections[0].claim_param_count;
    required = config.databases.connections[0].required_auth_param_count;
    ref = config.databases.connections[0].session_claims_query_ref;
    enabled = config.databases.connections[0].enabled;
    timeout = config.databases.connections[0].transaction_timeout_seconds;
    TEST_ASSERT_TRUE(ok);
    TEST_ASSERT_EQUAL_INT(1, config.databases.connection_count);
    TEST_ASSERT_EQUAL_STRING("TestDB", config.databases.connections[0].connection_name);
    TEST_ASSERT_EQUAL_STRING("sqlite", config.databases.connections[0].type);
    TEST_ASSERT_EQUAL_STRING("test.db", config.databases.connections[0].database);
    TEST_ASSERT_TRUE(enabled);
    TEST_ASSERT_EQUAL_INT(10, timeout);
    TEST_ASSERT_EQUAL_INT(0, count);
    TEST_ASSERT_EQUAL_INT(0, required);
    TEST_ASSERT_EQUAL_INT(0, ref);
    release_config(&config, root);
}

static void test_claim_config_user_id_only(void) {
    AppConfig config;
    json_t* root = NULL;
    json_t* conn = base_conn();
    json_t* claims = json_object();
    const ClaimParam* found;
    bool ok;
    int ref;
    bool path_ok;

    json_object_set_new(claims, "ACCOUNT_ID", json_string("user_id"));
    json_object_set_new(conn, "ClaimParams", claims);
    ok = load_array(&config, conn, &root);
    found = claim_named(&config.databases.connections[0], "ACCOUNT_ID");
    ref = config.databases.connections[0].session_claims_query_ref;
    path_ok = found && found->path && strcmp(found->path, "user_id") == 0;
    TEST_ASSERT_TRUE(ok);
    TEST_ASSERT_EQUAL_INT(1, config.databases.connections[0].claim_param_count);
    TEST_ASSERT_TRUE(path_ok);
    TEST_ASSERT_EQUAL_INT(0, ref);
    release_config(&config, root);
}

static void test_claim_config_session_path_defaults_ref(void) {
    AppConfig config;
    json_t* root = NULL;
    json_t* conn = base_conn();
    json_t* claims = json_object();
    const ClaimParam* found;
    bool ok;
    int ref;
    bool path_ok;

    json_object_set_new(claims, "ACCOUNT_ID", json_string("user_id"));
    json_object_set_new(claims, "TREE_ID", json_string("session.tree_id"));
    json_object_set_new(conn, "ClaimParams", claims);
    ok = load_array(&config, conn, &root);
    found = claim_named(&config.databases.connections[0], "TREE_ID");
    ref = config.databases.connections[0].session_claims_query_ref;
    path_ok = found && found->path && strcmp(found->path, "session.tree_id") == 0;
    TEST_ASSERT_TRUE(ok);
    TEST_ASSERT_EQUAL_INT(2, config.databases.connections[0].claim_param_count);
    TEST_ASSERT_TRUE(path_ok);
    TEST_ASSERT_EQUAL_INT(SESSION_CLAIMS_QUERY_REF_DEFAULT, ref);
    release_config(&config, root);
}

static void test_claim_config_explicit_ref(void) {
    AppConfig config;
    json_t* root = NULL;
    json_t* conn = base_conn();
    json_t* claims = json_object();
    bool ok;
    int ref;

    json_object_set_new(claims, "TREE_ID", json_string("session.tree_id"));
    json_object_set_new(conn, "ClaimParams", claims);
    json_object_set_new(conn, "SessionClaimsQueryRef", json_integer(200));
    ok = load_array(&config, conn, &root);
    ref = config.databases.connections[0].session_claims_query_ref;
    TEST_ASSERT_TRUE(ok);
    TEST_ASSERT_EQUAL_INT(200, ref);
    release_config(&config, root);
}

static void test_claim_config_user_id_explicit_ref(void) {
    AppConfig config;
    json_t* root = NULL;
    json_t* conn = base_conn();
    json_t* claims = json_object();
    bool ok;
    int ref;

    json_object_set_new(claims, "ACCOUNT_ID", json_string("user_id"));
    json_object_set_new(conn, "ClaimParams", claims);
    json_object_set_new(conn, "SessionClaimsQueryRef", json_integer(200));
    ok = load_array(&config, conn, &root);
    ref = config.databases.connections[0].session_claims_query_ref;
    TEST_ASSERT_TRUE(ok);
    TEST_ASSERT_EQUAL_INT(200, ref);
    release_config(&config, root);
}

static void test_claim_config_required_present(void) {
    AppConfig config;
    json_t* root = NULL;
    json_t* conn = base_conn();
    json_t* claims = json_object();
    json_t* required = json_array();
    bool ok;
    bool name_ok;
    int required_count;

    json_object_set_new(claims, "TREE_ID", json_string("session.tree_id"));
    json_array_append_new(required, json_string("TREE_ID"));
    json_object_set_new(conn, "ClaimParams", claims);
    json_object_set_new(conn, "RequiredAuthParams", required);
    ok = load_array(&config, conn, &root);
    required_count = config.databases.connections[0].required_auth_param_count;
    name_ok = required_count == 1 &&
              config.databases.connections[0].required_auth_params[0] &&
              strcmp(config.databases.connections[0].required_auth_params[0], "TREE_ID") == 0;
    TEST_ASSERT_TRUE(ok);
    TEST_ASSERT_TRUE(name_ok);
    release_config(&config, root);
}

static void test_claim_config_empty_required_array(void) {
    AppConfig config;
    json_t* root = NULL;
    json_t* conn = base_conn();
    json_t* claims = json_object();
    bool ok;
    int required_count;

    json_object_set_new(claims, "ACCOUNT_ID", json_string("user_id"));
    json_object_set_new(conn, "ClaimParams", claims);
    json_object_set_new(conn, "RequiredAuthParams", json_array());
    ok = load_array(&config, conn, &root);
    required_count = config.databases.connections[0].required_auth_param_count;
    TEST_ASSERT_TRUE(ok);
    TEST_ASSERT_EQUAL_INT(0, required_count);
    release_config(&config, root);
}

static void test_claim_config_session_user_id_key(void) {
    AppConfig config;
    json_t* root = NULL;
    json_t* conn = base_conn();
    json_t* claims = json_object();
    const ClaimParam* found;
    bool ok;
    int ref;
    bool path_ok;

    json_object_set_new(claims, "SID", json_string("session.user_id"));
    json_object_set_new(conn, "ClaimParams", claims);
    ok = load_array(&config, conn, &root);
    found = claim_named(&config.databases.connections[0], "SID");
    ref = config.databases.connections[0].session_claims_query_ref;
    path_ok = found && found->path && strcmp(found->path, "session.user_id") == 0;
    TEST_ASSERT_TRUE(ok);
    TEST_ASSERT_TRUE(path_ok);
    TEST_ASSERT_EQUAL_INT(SESSION_CLAIMS_QUERY_REF_DEFAULT, ref);
    release_config(&config, root);
}

static void test_claim_config_thirty_two_entries(void) {
    AppConfig config;
    json_t* root = NULL;
    json_t* conn = base_conn();
    json_t* claims = json_object();
    bool ok;
    int count;
    int i;

    for (i = 0; i < MAX_CLAIM_PARAMS; i++) {
        char name[16];

        snprintf(name, sizeof(name), "P%d", i);
        json_object_set_new(claims, name, json_string("user_id"));
    }
    json_object_set_new(conn, "ClaimParams", claims);
    ok = load_array(&config, conn, &root);
    count = config.databases.connections[0].claim_param_count;
    TEST_ASSERT_TRUE(ok);
    TEST_ASSERT_EQUAL_INT(MAX_CLAIM_PARAMS, count);
    TEST_ASSERT_EQUAL_INT(0, config.databases.connections[0].session_claims_query_ref);
    release_config(&config, root);
}

static void test_claim_config_name_at_limit(void) {
    AppConfig config;
    json_t* root = NULL;
    json_t* conn = base_conn();
    json_t* claims = json_object();
    char name[80];
    const ClaimParam* found;
    bool ok;

    set_ident(name, 64, 'a');
    json_object_set_new(claims, name, json_string("user_id"));
    json_object_set_new(conn, "ClaimParams", claims);
    ok = load_array(&config, conn, &root);
    found = claim_named(&config.databases.connections[0], name);
    TEST_ASSERT_TRUE(ok);
    TEST_ASSERT_NOT_NULL(found);
    release_config(&config, root);
}

static void test_claim_config_session_key_at_limit(void) {
    AppConfig config;
    json_t* root = NULL;
    json_t* conn = base_conn();
    json_t* claims = json_object();
    char ident[80];
    char path[96];
    const ClaimParam* found;
    bool ok;
    int ref;

    set_ident(ident, 64, 'k');
    snprintf(path, sizeof(path), "session.%s", ident);
    json_object_set_new(claims, "TREE_ID", json_string(path));
    json_object_set_new(conn, "ClaimParams", claims);
    ok = load_array(&config, conn, &root);
    found = claim_named(&config.databases.connections[0], "TREE_ID");
    ref = config.databases.connections[0].session_claims_query_ref;
    TEST_ASSERT_TRUE(ok);
    TEST_ASSERT_NOT_NULL(found);
    TEST_ASSERT_EQUAL_STRING(path, found->path);
    TEST_ASSERT_EQUAL_INT(SESSION_CLAIMS_QUERY_REF_DEFAULT, ref);
    release_config(&config, root);
}

static void test_claim_config_ref_at_limit(void) {
    AppConfig config;
    json_t* root = NULL;
    json_t* conn = base_conn();
    json_t* claims = json_object();
    bool ok;
    int ref;

    json_object_set_new(claims, "ACCOUNT_ID", json_string("user_id"));
    json_object_set_new(conn, "ClaimParams", claims);
    json_object_set_new(conn, "SessionClaimsQueryRef", json_integer(999999));
    ok = load_array(&config, conn, &root);
    ref = config.databases.connections[0].session_claims_query_ref;
    TEST_ASSERT_TRUE(ok);
    TEST_ASSERT_EQUAL_INT(999999, ref);
    release_config(&config, root);
}

static void test_claim_config_blobcell_stored(void) {
    AppConfig config;
    json_t* root = NULL;
    json_t* conn = base_conn();
    json_t* claims = json_object();
    bool ok;
    int count;

    json_object_set_new(conn, "BlobCell", json_string("tree_id"));
    json_object_set_new(claims, "TREE_ID", json_string("session.tree_id"));
    json_object_set_new(conn, "ClaimParams", claims);
    ok = load_array(&config, conn, &root);
    count = config.databases.connections[0].claim_param_count;
    TEST_ASSERT_TRUE(ok);
    TEST_ASSERT_EQUAL_INT(1, count);
    TEST_ASSERT_EQUAL_INT(SESSION_CLAIMS_QUERY_REF_DEFAULT,
                          config.databases.connections[0].session_claims_query_ref);
    TEST_ASSERT_EQUAL_STRING("tree_id", config.databases.connections[0].blob_cell);
    TEST_ASSERT_EQUAL_INT(0, config.databases.connections[0].blob_cell_quota_query_ref);
    release_config(&config, root);
}

static void test_claim_config_disabled_valid(void) {
    AppConfig config;
    json_t* root = NULL;
    json_t* conn = base_conn();
    json_t* claims = json_object();
    bool ok;
    bool enabled;
    int count;

    json_object_set_new(conn, "Enabled", json_false());
    json_object_set_new(claims, "ACCOUNT_ID", json_string("user_id"));
    json_object_set_new(conn, "ClaimParams", claims);
    ok = load_array(&config, conn, &root);
    enabled = config.databases.connections[0].enabled;
    count = config.databases.connections[0].claim_param_count;
    TEST_ASSERT_TRUE(ok);
    TEST_ASSERT_FALSE(enabled);
    TEST_ASSERT_EQUAL_INT(1, count);
    release_config(&config, root);
}

static void test_claim_config_object_format(void) {
    AppConfig config;
    json_t* root;
    json_t* databases;
    json_t* connections;
    json_t* body;
    json_t* claims;
    bool ok;
    int ref;
    const char* type_name;

    body = json_object();
    claims = json_object();
    json_object_set_new(body, "Enabled", json_true());
    json_object_set_new(body, "Engine", json_string("sqlite"));
    json_object_set_new(body, "Database", json_string("test.db"));
    json_object_set_new(claims, "TREE_ID", json_string("session.tree_id"));
    json_object_set_new(body, "ClaimParams", claims);
    connections = json_object();
    json_object_set_new(connections, "TestDB", body);
    databases = json_object();
    json_object_set_new(databases, "Connections", connections);
    root = json_object();
    json_object_set_new(root, "Databases", databases);

    memset(&config, 0, sizeof(config));
    initialize_config_defaults(&config);
    ok = load_database_config(root, &config);
    ref = config.databases.connections[0].session_claims_query_ref;
    type_name = config.databases.connections[0].type;
    TEST_ASSERT_TRUE(ok);
    TEST_ASSERT_EQUAL_INT(1, config.databases.connection_count);
    TEST_ASSERT_EQUAL_STRING("TestDB", config.databases.connections[0].connection_name);
    TEST_ASSERT_EQUAL_STRING("sqlite", type_name);
    TEST_ASSERT_EQUAL_INT(SESSION_CLAIMS_QUERY_REF_DEFAULT, ref);
    release_config(&config, root);
}

static void test_claim_config_dump_lines(void) {
    AppConfig config;
    json_t* root = NULL;
    json_t* conn = base_conn();
    json_t* claims = json_object();
    json_t* required = json_array();
    bool ok;
    bool saw_off;
    bool saw_count;
    bool saw_path;
    bool saw_required;
    bool saw_ref;
    bool saw_none;
    bool saw_unused;

    ok = load_array(&config, base_conn(), &root);
    dump_database_claim_config(&config.databases.connections[0]);
    saw_off = mock_logging_message_contains("ClaimParams: off");
    release_config(&config, root);
    TEST_ASSERT_TRUE(ok);
    TEST_ASSERT_TRUE(saw_off);

    mock_logging_reset_all();
    json_object_set_new(claims, "ACCOUNT_ID", json_string("user_id"));
    json_object_set_new(conn, "ClaimParams", claims);
    ok = load_array(&config, conn, &root);
    dump_database_claim_config(&config.databases.connections[0]);
    saw_none = mock_logging_message_contains("RequiredAuthParams: none");
    saw_unused = mock_logging_message_contains("SessionClaimsQueryRef: (not used)");
    release_config(&config, root);
    TEST_ASSERT_TRUE(ok);
    TEST_ASSERT_TRUE(saw_none);
    TEST_ASSERT_TRUE(saw_unused);

    mock_logging_reset_all();
    conn = base_conn();
    claims = json_object();
    json_object_set_new(claims, "TREE_ID", json_string("session.tree_id"));
    json_array_append_new(required, json_string("TREE_ID"));
    json_object_set_new(conn, "ClaimParams", claims);
    json_object_set_new(conn, "RequiredAuthParams", required);
    ok = load_array(&config, conn, &root);
    dump_database_config(&config.databases);
    saw_count = mock_logging_message_contains("ClaimParams: 1");
    saw_path = mock_logging_message_contains("TREE_ID: session.tree_id");
    saw_required = mock_logging_message_contains("RequiredAuthParams: TREE_ID");
    saw_ref = mock_logging_message_contains("SessionClaimsQueryRef: 184");
    release_config(&config, root);
    TEST_ASSERT_TRUE(ok);
    TEST_ASSERT_TRUE(saw_count);
    TEST_ASSERT_TRUE(saw_path);
    TEST_ASSERT_TRUE(saw_required);
    TEST_ASSERT_TRUE(saw_ref);
}

static void test_claim_config_empty_object(void) {
    json_t* conn = base_conn();

    json_object_set_new(conn, "ClaimParams", json_object());
    expect_fail(conn, "ClaimParams is empty");
}

static void test_claim_config_not_object(void) {
    json_t* conn = base_conn();

    json_object_set_new(conn, "ClaimParams", json_array());
    expect_fail(conn, "ClaimParams must be a JSON object");
}

static void test_claim_config_value_not_string(void) {
    json_t* conn = base_conn();
    json_t* claims = json_object();

    json_object_set_new(claims, "TREE_ID", json_integer(1));
    json_object_set_new(conn, "ClaimParams", claims);
    expect_fail(conn, "must be a string");
}

static void test_claim_config_rejected_top_level_paths(void) {
    const char* paths[] = {"database", "roles", "pat_id", "User_id"};
    size_t i;

    for (i = 0; i < sizeof(paths) / sizeof(paths[0]); i++) {
        json_t* conn = base_conn();
        json_t* claims = json_object();

        json_object_set_new(claims, "P", json_string(paths[i]));
        json_object_set_new(conn, "ClaimParams", claims);
        expect_fail(conn, "must be user_id or session.<identifier>");
    }
}

static void test_claim_config_path_session_empty(void) {
    json_t* conn = base_conn();
    json_t* claims = json_object();

    json_object_set_new(claims, "TREE_ID", json_string("session."));
    json_object_set_new(conn, "ClaimParams", claims);
    expect_fail(conn, "must be user_id or session.<identifier>");
}

static void test_claim_config_path_two_levels(void) {
    json_t* conn = base_conn();
    json_t* claims = json_object();

    json_object_set_new(claims, "TREE_ID", json_string("session.tree.id"));
    json_object_set_new(conn, "ClaimParams", claims);
    expect_fail(conn, "must be user_id or session.<identifier>");
}

static void test_claim_config_path_bad_session_token(void) {
    json_t* conn = base_conn();
    json_t* claims = json_object();

    json_object_set_new(claims, "TREE_ID", json_string("session.1tree"));
    json_object_set_new(conn, "ClaimParams", claims);
    expect_fail(conn, "must be user_id or session.<identifier>");
}

static void test_claim_config_bad_name(void) {
    json_t* conn = base_conn();
    json_t* claims = json_object();

    json_object_set_new(claims, "TREE-ID", json_string("user_id"));
    json_object_set_new(conn, "ClaimParams", claims);
    expect_fail(conn, "is not an identifier");
}

static void test_claim_config_name_too_long(void) {
    json_t* conn = base_conn();
    json_t* claims = json_object();
    char name[80];

    set_ident(name, 65, 'b');
    json_object_set_new(claims, name, json_string("user_id"));
    json_object_set_new(conn, "ClaimParams", claims);
    expect_fail(conn, "is not an identifier");
}

static void test_claim_config_too_many_claims(void) {
    json_t* conn = base_conn();
    json_t* claims = json_object();
    int i;

    for (i = 0; i < MAX_CLAIM_PARAMS + 1; i++) {
        char name[16];

        snprintf(name, sizeof(name), "P%d", i);
        json_object_set_new(claims, name, json_string("user_id"));
    }
    json_object_set_new(conn, "ClaimParams", claims);
    expect_fail(conn, "ClaimParams exceeds 32 entries");
}

static void test_claim_config_required_not_array(void) {
    json_t* conn = base_conn();
    json_t* claims = json_object();

    json_object_set_new(claims, "TREE_ID", json_string("session.tree_id"));
    json_object_set_new(conn, "ClaimParams", claims);
    json_object_set_new(conn, "RequiredAuthParams", json_object());
    expect_fail(conn, "RequiredAuthParams must be a JSON array");
}

static void test_claim_config_required_not_string(void) {
    json_t* conn = base_conn();
    json_t* claims = json_object();
    json_t* required = json_array();

    json_object_set_new(claims, "TREE_ID", json_string("session.tree_id"));
    json_array_append_new(required, json_integer(1));
    json_object_set_new(conn, "ClaimParams", claims);
    json_object_set_new(conn, "RequiredAuthParams", required);
    expect_fail(conn, "RequiredAuthParams entries must be strings");
}

static void test_claim_config_required_missing_name(void) {
    json_t* conn = base_conn();
    json_t* claims = json_object();
    json_t* required = json_array();

    json_object_set_new(claims, "TREE_ID", json_string("session.tree_id"));
    json_array_append_new(required, json_string("NOPE"));
    json_object_set_new(conn, "ClaimParams", claims);
    json_object_set_new(conn, "RequiredAuthParams", required);
    expect_fail(conn, "is not in ClaimParams");
}

static void test_claim_config_required_without_claims(void) {
    json_t* conn = base_conn();
    json_t* required = json_array();

    json_array_append_new(required, json_string("TREE_ID"));
    json_object_set_new(conn, "RequiredAuthParams", required);
    expect_fail(conn, "RequiredAuthParams requires ClaimParams");
}

static void test_claim_config_required_duplicate(void) {
    json_t* conn = base_conn();
    json_t* claims = json_object();
    json_t* required = json_array();

    json_object_set_new(claims, "TREE_ID", json_string("session.tree_id"));
    json_array_append_new(required, json_string("TREE_ID"));
    json_array_append_new(required, json_string("TREE_ID"));
    json_object_set_new(conn, "ClaimParams", claims);
    json_object_set_new(conn, "RequiredAuthParams", required);
    expect_fail(conn, "is duplicated");
}

static void test_claim_config_required_bad_identifier(void) {
    json_t* conn = base_conn();
    json_t* claims = json_object();
    json_t* required = json_array();

    json_object_set_new(claims, "TREE_ID", json_string("session.tree_id"));
    json_array_append_new(required, json_string("1BAD"));
    json_object_set_new(conn, "ClaimParams", claims);
    json_object_set_new(conn, "RequiredAuthParams", required);
    expect_fail(conn, "is not an identifier");
}

static void test_claim_config_required_too_many(void) {
    json_t* conn = base_conn();
    json_t* claims = json_object();
    json_t* required = json_array();
    int i;

    json_object_set_new(claims, "TREE_ID", json_string("user_id"));
    for (i = 0; i < MAX_CLAIM_PARAMS + 1; i++) {
        json_array_append_new(required, json_string("TREE_ID"));
    }
    json_object_set_new(conn, "ClaimParams", claims);
    json_object_set_new(conn, "RequiredAuthParams", required);
    expect_fail(conn, "RequiredAuthParams exceeds 32 entries");
}

static void test_claim_config_ref_string(void) {
    json_t* conn = base_conn();
    json_t* claims = json_object();

    json_object_set_new(claims, "TREE_ID", json_string("session.tree_id"));
    json_object_set_new(conn, "ClaimParams", claims);
    json_object_set_new(conn, "SessionClaimsQueryRef", json_string("184"));
    expect_fail(conn, "SessionClaimsQueryRef must be a JSON integer");
}

static void test_claim_config_ref_real(void) {
    json_t* conn = base_conn();
    json_t* claims = json_object();

    json_object_set_new(claims, "TREE_ID", json_string("session.tree_id"));
    json_object_set_new(conn, "ClaimParams", claims);
    json_object_set_new(conn, "SessionClaimsQueryRef", json_real(184.0));
    expect_fail(conn, "SessionClaimsQueryRef must be a JSON integer");
}

static void test_claim_config_ref_zero(void) {
    json_t* conn = base_conn();
    json_t* claims = json_object();

    json_object_set_new(claims, "ACCOUNT_ID", json_string("user_id"));
    json_object_set_new(conn, "ClaimParams", claims);
    json_object_set_new(conn, "SessionClaimsQueryRef", json_integer(0));
    expect_fail(conn, "SessionClaimsQueryRef must be a positive integer");
}

static void test_claim_config_ref_negative(void) {
    json_t* conn = base_conn();
    json_t* claims = json_object();

    json_object_set_new(claims, "ACCOUNT_ID", json_string("user_id"));
    json_object_set_new(conn, "ClaimParams", claims);
    json_object_set_new(conn, "SessionClaimsQueryRef", json_integer(-1));
    expect_fail(conn, "SessionClaimsQueryRef must be a positive integer");
}

static void test_claim_config_ref_too_large(void) {
    json_t* conn = base_conn();
    json_t* claims = json_object();

    json_object_set_new(claims, "ACCOUNT_ID", json_string("user_id"));
    json_object_set_new(conn, "ClaimParams", claims);
    json_object_set_new(conn, "SessionClaimsQueryRef", json_integer(1000000));
    expect_fail(conn, "SessionClaimsQueryRef must be a positive integer");
}

static void test_claim_config_ref_without_claims(void) {
    json_t* conn = base_conn();

    json_object_set_new(conn, "SessionClaimsQueryRef", json_integer(184));
    expect_fail(conn, "SessionClaimsQueryRef requires ClaimParams");
}

static void test_claim_config_disabled_invalid(void) {
    json_t* conn = base_conn();

    json_object_set_new(conn, "Enabled", json_false());
    json_object_set_new(conn, "ClaimParams", json_object());
    expect_fail(conn, "ClaimParams is empty");
}

static void test_claim_config_object_format_invalid(void) {
    AppConfig config;
    json_t* root;
    json_t* databases;
    json_t* connections;
    json_t* body;
    bool ok;
    bool saw_name;
    bool saw_detail;

    body = json_object();
    json_object_set_new(body, "Enabled", json_false());
    json_object_set_new(body, "ClaimParams", json_object());
    connections = json_object();
    json_object_set_new(connections, "TestDB", body);
    databases = json_object();
    json_object_set_new(databases, "Connections", connections);
    root = json_object();
    json_object_set_new(root, "Databases", databases);

    memset(&config, 0, sizeof(config));
    initialize_config_defaults(&config);
    ok = load_database_config(root, &config);
    saw_name = mock_logging_message_contains("Database TestDB:");
    saw_detail = mock_logging_message_contains("ClaimParams is empty");
    release_config(&config, root);
    TEST_ASSERT_FALSE(ok);
    TEST_ASSERT_TRUE(saw_name);
    TEST_ASSERT_TRUE(saw_detail);
}

static void test_claim_config_later_connection_invalid(void) {
    AppConfig config;
    json_t* root;
    json_t* databases;
    json_t* connections;
    json_t* good;
    json_t* bad;
    json_t* claims;
    bool ok;
    bool saw_detail;

    good = base_conn();
    bad = base_conn();
    claims = json_object();
    json_object_set_new(claims, "ACCOUNT_ID", json_string("user_id"));
    json_object_set_new(good, "ClaimParams", claims);
    json_object_set_new(bad, "Name", json_string("OtherDB"));
    json_object_set_new(bad, "ClaimParams", json_object());
    connections = json_array();
    json_array_append_new(connections, good);
    json_array_append_new(connections, bad);
    databases = json_object();
    json_object_set_new(databases, "Connections", connections);
    root = json_object();
    json_object_set_new(root, "Databases", databases);

    memset(&config, 0, sizeof(config));
    initialize_config_defaults(&config);
    ok = load_database_config(root, &config);
    saw_detail = mock_logging_message_contains("Database OtherDB: ClaimParams is empty");
    release_config(&config, root);
    TEST_ASSERT_FALSE(ok);
    TEST_ASSERT_TRUE(saw_detail);
}

static void test_claim_config_unnamed(void) {
    AppConfig config;
    json_t* root = NULL;
    json_t* conn = json_object();
    bool ok;
    bool saw_detail;

    json_object_set_new(conn, "Enabled", json_true());
    json_object_set_new(conn, "Type", json_string("sqlite"));
    json_object_set_new(conn, "Database", json_string("test.db"));
    json_object_set_new(conn, "ClaimParams", json_object());
    ok = load_array(&config, conn, &root);
    saw_detail = mock_logging_message_contains("Database (unnamed): ClaimParams is empty");
    release_config(&config, root);
    TEST_ASSERT_FALSE(ok);
    TEST_ASSERT_TRUE(saw_detail);
}

static void test_claim_helpers_token_and_path(void) {
    bool session = true;
    char long_name[80];
    char path[96];

    TEST_ASSERT_FALSE(database_claim_token_ok(NULL));
    TEST_ASSERT_FALSE(database_claim_token_ok(""));
    TEST_ASSERT_FALSE(database_claim_token_ok("1TREE"));
    TEST_ASSERT_FALSE(database_claim_token_ok("TREE-ID"));
    TEST_ASSERT_TRUE(database_claim_token_ok("A"));
    TEST_ASSERT_TRUE(database_claim_token_ok("_A1"));
    set_ident(long_name, 64, 'z');
    TEST_ASSERT_TRUE(database_claim_token_ok(long_name));
    set_ident(long_name, 65, 'z');
    TEST_ASSERT_FALSE(database_claim_token_ok(long_name));

    TEST_ASSERT_FALSE(database_claim_path_ok(NULL, &session));
    TEST_ASSERT_FALSE(session);
    TEST_ASSERT_TRUE(database_claim_path_ok("user_id", NULL));
    TEST_ASSERT_TRUE(database_claim_path_ok("user_id", &session));
    TEST_ASSERT_FALSE(session);
    TEST_ASSERT_FALSE(database_claim_path_ok("database", &session));
    TEST_ASSERT_FALSE(database_claim_path_ok("session.", &session));
    TEST_ASSERT_FALSE(database_claim_path_ok("session.tree.id", &session));
    TEST_ASSERT_TRUE(database_claim_path_ok("session.tree_id", &session));
    TEST_ASSERT_TRUE(session);
    set_ident(long_name, 64, 'q');
    snprintf(path, sizeof(path), "session.%s", long_name);
    TEST_ASSERT_TRUE(database_claim_path_ok(path, &session));
    set_ident(long_name, 65, 'q');
    snprintf(path, sizeof(path), "session.%s", long_name);
    TEST_ASSERT_FALSE(database_claim_path_ok(path, &session));
}

static void test_claim_helpers_null_and_cleanup(void) {
    DatabaseConnection conn;
    json_t* not_object;
    bool fail_ok;

    TEST_ASSERT_FALSE(load_database_claim_config(NULL, NULL));
    memset(&conn, 0, sizeof(conn));
    not_object = json_array();
    TEST_ASSERT_TRUE(load_database_claim_config(not_object, &conn));
    TEST_ASSERT_EQUAL_INT(0, conn.claim_param_count);
    json_decref(not_object);

    dump_database_claim_config(NULL);
    cleanup_database_claim_config(NULL);
    cleanup_database_connection(NULL);

    conn.connection_name = NULL;
    fail_ok = database_claim_config_fail(&conn, "unit detail");
    TEST_ASSERT_FALSE(fail_ok);
    TEST_ASSERT_TRUE(mock_logging_message_contains("Database (unnamed): unit detail"));
    TEST_ASSERT_EQUAL_INT(0, conn.claim_param_count);
}

int main(void) {
    UNITY_BEGIN();
    RUN_TEST(test_claim_config_absent_is_off);
    RUN_TEST(test_claim_config_user_id_only);
    RUN_TEST(test_claim_config_session_path_defaults_ref);
    RUN_TEST(test_claim_config_explicit_ref);
    RUN_TEST(test_claim_config_user_id_explicit_ref);
    RUN_TEST(test_claim_config_required_present);
    RUN_TEST(test_claim_config_empty_required_array);
    RUN_TEST(test_claim_config_session_user_id_key);
    RUN_TEST(test_claim_config_thirty_two_entries);
    RUN_TEST(test_claim_config_name_at_limit);
    RUN_TEST(test_claim_config_session_key_at_limit);
    RUN_TEST(test_claim_config_ref_at_limit);
    RUN_TEST(test_claim_config_blobcell_stored);
    RUN_TEST(test_claim_config_disabled_valid);
    RUN_TEST(test_claim_config_object_format);
    RUN_TEST(test_claim_config_dump_lines);
    RUN_TEST(test_claim_config_empty_object);
    RUN_TEST(test_claim_config_not_object);
    RUN_TEST(test_claim_config_value_not_string);
    RUN_TEST(test_claim_config_rejected_top_level_paths);
    RUN_TEST(test_claim_config_path_session_empty);
    RUN_TEST(test_claim_config_path_two_levels);
    RUN_TEST(test_claim_config_path_bad_session_token);
    RUN_TEST(test_claim_config_bad_name);
    RUN_TEST(test_claim_config_name_too_long);
    RUN_TEST(test_claim_config_too_many_claims);
    RUN_TEST(test_claim_config_required_not_array);
    RUN_TEST(test_claim_config_required_not_string);
    RUN_TEST(test_claim_config_required_missing_name);
    RUN_TEST(test_claim_config_required_without_claims);
    RUN_TEST(test_claim_config_required_duplicate);
    RUN_TEST(test_claim_config_required_bad_identifier);
    RUN_TEST(test_claim_config_required_too_many);
    RUN_TEST(test_claim_config_ref_string);
    RUN_TEST(test_claim_config_ref_real);
    RUN_TEST(test_claim_config_ref_zero);
    RUN_TEST(test_claim_config_ref_negative);
    RUN_TEST(test_claim_config_ref_too_large);
    RUN_TEST(test_claim_config_ref_without_claims);
    RUN_TEST(test_claim_config_disabled_invalid);
    RUN_TEST(test_claim_config_object_format_invalid);
    RUN_TEST(test_claim_config_later_connection_invalid);
    RUN_TEST(test_claim_config_unnamed);
    RUN_TEST(test_claim_helpers_token_and_path);
    RUN_TEST(test_claim_helpers_null_and_cleanup);
    return UNITY_END();
}
