/*
 * Unity Test File: session claims on mint and validate
 * Tests generate_jwt(), generate_jwt_with_oidc(), generate_new_jwt(),
 * and validate_jwt() for the session object.
 */

#include <src/hydrogen.h>
#include <unity.h>

#include <src/api/auth/auth_service.h>
#include <src/api/auth/auth_service_database.h>
#include <src/api/auth/auth_service_jwt.h>
#include <src/config/config_databases.h>
#include <src/utils/utils_crypto.h>

#include <jansson.h>
#include <openssl/evp.h>
#include <openssl/hmac.h>
#include <openssl/sha.h>
#include <string.h>
#include <time.h>

static AppConfig* g_saved_config = NULL;
static AppConfig* g_cfg = NULL;
static char* g_body = NULL;
static int g_session_calls = 0;
static int g_last_ref = 0;
static int g_last_account = -1;
static int g_param_groups = 0;
static int g_account_keys = 0;
static bool g_fail = false;
static bool g_null = false;

static void test_session_unconfigured_omits_claim(void);
static void test_session_user_id_only_skips_query(void);
static void test_session_login_mints_object(void);
static void test_session_quote_round_trip(void);
static void test_session_empty_object(void);
static void test_session_uppercase_column(void);
static void test_session_object_cell(void);
static void test_session_explicit_query_ref(void);
static void test_session_pat_keeps_pat_id(void);
static void test_session_oidc_keeps_idp_claims(void);
static void test_session_renewal_reruns_query(void);
static void test_session_renewal_off_drops_old_object(void);
static void test_session_renewal_query_failure(void);
static void test_session_query_missing(void);
static void test_session_query_error(void);
static void test_session_zero_rows(void);
static void test_session_two_rows(void);
static void test_session_missing_column(void);
static void test_session_array_cell(void);
static void test_session_null_cell(void);
static void test_session_integer_cell(void);
static void test_session_account_id_zero(void);
static void test_session_unknown_database(void);
static void test_session_disabled_connection(void);
static void test_session_validate_without_claim(void);
static void test_session_validate_non_object_ignored(void);
static void test_session_free_claims_null(void);

static QueryResult* session_query(int query_ref, const char* database, json_t* params) {
    QueryResult* result = calloc(1, sizeof(QueryResult));
    json_t* integer_group;
    json_t* account;

    (void)database;
    if (!result) {
        return NULL;
    }
    if (query_ref == 18) {
        result->success = true;
        result->data_json = strdup("[{\"ok\":1}]");
        result->row_count = 1;
        return result;
    }

    g_session_calls++;
    g_last_ref = query_ref;
    g_param_groups = (params && json_is_object(params)) ? (int)json_object_size(params) : -1;
    integer_group = params ? json_object_get(params, "INTEGER") : NULL;
    account = integer_group ? json_object_get(integer_group, "ACCOUNTID") : NULL;
    g_account_keys = (integer_group && json_is_object(integer_group))
        ? (int)json_object_size(integer_group) : -1;
    g_last_account = (account && json_is_integer(account))
        ? (int)json_integer_value(account) : -1;

    if (g_null) {
        free(result);
        return NULL;
    }
    if (g_fail) {
        result->success = false;
        result->error_message = strdup("boom");
        return result;
    }
    result->success = true;
    result->data_json = g_body ? strdup(g_body) : NULL;
    result->row_count = 1;
    return result;
}

static void set_body(char* body) {
    free(g_body);
    g_body = body;
}

static char* one_cell(const char* column, json_t* cell) {
    json_t* row = json_object();
    json_t* arr = json_array();
    char* dumped;

    json_object_set_new(row, column, cell);
    json_array_append_new(arr, row);
    dumped = json_dumps(arr, JSON_COMPACT);
    json_decref(arr);
    return dumped;
}

static char* object_text(int tree_id, const char* note) {
    json_t* obj = json_object();
    char* text;

    json_object_set_new(obj, "tree_id", json_integer(tree_id));
    if (note) {
        json_object_set_new(obj, "note", json_string(note));
    }
    text = json_dumps(obj, JSON_COMPACT);
    json_decref(obj);
    return text;
}

static void use_claims(const char* name, bool enabled, const char* path, int query_ref) {
    DatabaseConnection* conn;

    g_cfg = calloc(1, sizeof(AppConfig));
    TEST_ASSERT_NOT_NULL(g_cfg);
    g_cfg->databases.connection_count = 1;
    conn = &g_cfg->databases.connections[0];
    conn->enabled = enabled;
    conn->connection_name = strdup(name);
    conn->claim_param_count = 1;
    conn->claim_params[0].name = strdup("TREE_ID");
    conn->claim_params[0].path = strdup(path);
    conn->session_claims_query_ref = query_ref;
    app_config = g_cfg;
}

static void drop_config(void) {
    if (!g_cfg) {
        return;
    }
    cleanup_database_connection(&g_cfg->databases.connections[0]);
    free(g_cfg);
    g_cfg = NULL;
    app_config = NULL;
}

static account_info_t* make_account(void) {
    account_info_t* account = calloc(1, sizeof(account_info_t));
    if (!account) {
        return NULL;
    }
    account->id = 123;
    account->username = strdup("testuser");
    account->email = strdup("test@example.com");
    account->roles = strdup("user,admin");
    return account;
}

static void free_account(account_info_t* account) {
    if (!account) {
        return;
    }
    free(account->username);
    free(account->email);
    free(account->roles);
    free(account);
}

static system_info_t* make_system(void) {
    system_info_t* system = calloc(1, sizeof(system_info_t));
    if (!system) {
        return NULL;
    }
    system->system_id = 456;
    system->app_id = 789;
    return system;
}

static json_t* payload_of(const char* jwt) {
    char* copy;
    char* payload_b64;
    char* dot;
    unsigned char* raw;
    size_t len = 0;
    json_t* obj;

    copy = strdup(jwt);
    if (!copy) {
        return NULL;
    }
    payload_b64 = strchr(copy, '.');
    if (!payload_b64) {
        free(copy);
        return NULL;
    }
    payload_b64++;
    dot = strchr(payload_b64, '.');
    if (!dot) {
        free(copy);
        return NULL;
    }
    *dot = '\0';
    raw = utils_base64url_decode(payload_b64, &len);
    free(copy);
    if (!raw) {
        return NULL;
    }
    obj = json_loadb((const char*)raw, len, 0, NULL);
    free(raw);
    return obj;
}

static jwt_claims_t base_old(void) {
    jwt_claims_t old;
    memset(&old, 0, sizeof(old));
    old.user_id = 123;
    old.app_id = 789;
    old.system_id = 456;
    old.iat = 1700000000;
    old.username = (char*)"testuser";
    old.email = (char*)"test@example.com";
    old.roles = (char*)"user";
    old.ip = (char*)"127.0.0.1";
    old.tz = (char*)"UTC";
    old.database = (char*)"Acuranzo";
    return old;
}

static char* sign_payload(json_t* payload) {
    const char* header = "{\"alg\":\"HS256\",\"typ\":\"JWT\"}";
    const char* secret = "default-jwt-secret-change-me-in-production";
    char* payload_json = json_dumps(payload, JSON_COMPACT);
    char* header_b64 = utils_base64url_encode((const unsigned char*)header, strlen(header));
    char* payload_b64 = utils_base64url_encode((const unsigned char*)payload_json, strlen(payload_json));
    char* signing = NULL;
    unsigned char signature[SHA256_DIGEST_LENGTH];
    unsigned int signature_len = SHA256_DIGEST_LENGTH;
    char* signature_b64;
    char* jwt = NULL;

    if (asprintf(&signing, "%s.%s", header_b64, payload_b64) < 0) {
        signing = NULL;
    }
    HMAC(EVP_sha256(), secret, (int)strlen(secret),
         (const unsigned char*)signing, strlen(signing),
         signature, &signature_len);
    signature_b64 = utils_base64url_encode(signature, signature_len);
    if (asprintf(&jwt, "%s.%s.%s", header_b64, payload_b64, signature_b64) < 0) {
        jwt = NULL;
    }
    free(payload_json);
    free(header_b64);
    free(payload_b64);
    free(signing);
    free(signature_b64);
    json_decref(payload);
    return jwt;
}

void setUp(void) {
    g_saved_config = app_config;
    app_config = NULL;
    g_cfg = NULL;
    free(g_body);
    g_body = NULL;
    g_session_calls = 0;
    g_last_ref = 0;
    g_last_account = -1;
    g_param_groups = 0;
    g_account_keys = 0;
    g_fail = false;
    g_null = false;
    auth_service_database_test_set_query_fn(session_query);
}

void tearDown(void) {
    auth_service_database_test_clear_query_fn();
    drop_config();
    free(g_body);
    g_body = NULL;
    app_config = g_saved_config;
    g_saved_config = NULL;
}

static void test_session_unconfigured_omits_claim(void) {
    account_info_t* account = make_account();
    system_info_t* system = make_system();
    char* jwt = generate_jwt(account, system, "127.0.0.1", "UTC", "Acuranzo", time(NULL));
    json_t* payload;

    TEST_ASSERT_NOT_NULL(jwt);
    TEST_ASSERT_EQUAL_INT(0, g_session_calls);
    payload = payload_of(jwt);
    TEST_ASSERT_NULL(json_object_get(payload, "session"));
    TEST_ASSERT_EQUAL_STRING("testuser", json_string_value(json_object_get(payload, "username")));
    json_decref(payload);
    free(jwt);
    free_account(account);
    free(system);
}

static void test_session_user_id_only_skips_query(void) {
    account_info_t* account = make_account();
    system_info_t* system = make_system();
    char* jwt;
    json_t* payload;

    use_claims("Acuranzo", true, "user_id", 0);
    jwt = generate_jwt(account, system, "127.0.0.1", "UTC", "Acuranzo", time(NULL));
    TEST_ASSERT_NOT_NULL(jwt);
    TEST_ASSERT_EQUAL_INT(0, g_session_calls);
    payload = payload_of(jwt);
    TEST_ASSERT_NULL(json_object_get(payload, "session"));
    json_decref(payload);
    free(jwt);
    free_account(account);
    free(system);
}

static void test_session_login_mints_object(void) {
    account_info_t* account = make_account();
    system_info_t* system = make_system();
    jwt_validation_result_t result;
    json_t* tree;
    char* text;
    char* jwt;

    text = object_text(7, NULL);
    set_body(one_cell("session_claims", json_string(text)));
    free(text);
    use_claims("Acuranzo", true, "session.tree_id", 184);
    jwt = generate_jwt(account, system, "127.0.0.1", "UTC", "Acuranzo", time(NULL));
    TEST_ASSERT_NOT_NULL(jwt);
    TEST_ASSERT_EQUAL_INT(1, g_session_calls);
    TEST_ASSERT_EQUAL_INT(184, g_last_ref);
    TEST_ASSERT_EQUAL_INT(123, g_last_account);
    TEST_ASSERT_EQUAL_INT(1, g_param_groups);
    TEST_ASSERT_EQUAL_INT(1, g_account_keys);
    result = validate_jwt(jwt, NULL);
    TEST_ASSERT_TRUE(result.valid);
    TEST_ASSERT_NOT_NULL(result.claims->session);
    tree = json_object_get(result.claims->session, "tree_id");
    TEST_ASSERT_TRUE(json_is_integer(tree));
    TEST_ASSERT_EQUAL_INT(7, (int)json_integer_value(tree));
    TEST_ASSERT_EQUAL_INT(0, result.claims->pat_id);
    TEST_ASSERT_NULL(result.claims->id_token);
    free_jwt_claims(result.claims);
    free(jwt);
    free_account(account);
    free(system);
}

static void test_session_quote_round_trip(void) {
    account_info_t* account = make_account();
    system_info_t* system = make_system();
    char* text = object_text(7, "a\"b");
    json_t* payload;
    json_t* session;
    char* jwt;

    set_body(one_cell("session_claims", json_string(text)));
    free(text);
    use_claims("Acuranzo", true, "session.tree_id", 184);
    jwt = generate_jwt(account, system, "127.0.0.1", "UTC", "Acuranzo", time(NULL));
    TEST_ASSERT_NOT_NULL(jwt);
    payload = payload_of(jwt);
    session = json_object_get(payload, "session");
    TEST_ASSERT_EQUAL_STRING("a\"b", json_string_value(json_object_get(session, "note")));
    json_decref(payload);
    free(jwt);
    free_account(account);
    free(system);
}

static void test_session_empty_object(void) {
    account_info_t* account = make_account();
    system_info_t* system = make_system();
    json_t* payload;
    char* jwt;

    set_body(one_cell("session_claims", json_string("{}")));
    use_claims("Acuranzo", true, "session.tree_id", 184);
    jwt = generate_jwt(account, system, "127.0.0.1", "UTC", "Acuranzo", time(NULL));
    TEST_ASSERT_NOT_NULL(jwt);
    payload = payload_of(jwt);
    TEST_ASSERT_EQUAL_INT(0, (int)json_object_size(json_object_get(payload, "session")));
    json_decref(payload);
    free(jwt);
    free_account(account);
    free(system);
}

static void test_session_uppercase_column(void) {
    account_info_t* account = make_account();
    system_info_t* system = make_system();
    json_t* payload;
    char* jwt;

    set_body(one_cell("SESSION_CLAIMS", json_string("{\"tree_id\":3}")));
    use_claims("Acuranzo", true, "session.tree_id", 184);
    jwt = generate_jwt(account, system, "127.0.0.1", "UTC", "Acuranzo", time(NULL));
    TEST_ASSERT_NOT_NULL(jwt);
    payload = payload_of(jwt);
    TEST_ASSERT_EQUAL_INT(3, (int)json_integer_value(json_object_get(json_object_get(payload, "session"), "tree_id")));
    json_decref(payload);
    free(jwt);
    free_account(account);
    free(system);
}

static void test_session_object_cell(void) {
    account_info_t* account = make_account();
    system_info_t* system = make_system();
    json_t* cell = json_object();
    json_t* payload;
    char* jwt;

    json_object_set_new(cell, "tree_id", json_integer(11));
    set_body(one_cell("session_claims", cell));
    use_claims("Acuranzo", true, "session.tree_id", 184);
    jwt = generate_jwt(account, system, "127.0.0.1", "UTC", "Acuranzo", time(NULL));
    TEST_ASSERT_NOT_NULL(jwt);
    payload = payload_of(jwt);
    TEST_ASSERT_EQUAL_INT(11, (int)json_integer_value(json_object_get(json_object_get(payload, "session"), "tree_id")));
    json_decref(payload);
    free(jwt);
    free_account(account);
    free(system);
}

static void test_session_explicit_query_ref(void) {
    account_info_t* account = make_account();
    system_info_t* system = make_system();
    char* jwt;

    set_body(one_cell("session_claims", json_string("{\"tree_id\":1}")));
    use_claims("Acuranzo", true, "session.tree_id", 200);
    jwt = generate_jwt(account, system, "127.0.0.1", "UTC", "Acuranzo", time(NULL));
    TEST_ASSERT_NOT_NULL(jwt);
    TEST_ASSERT_EQUAL_INT(200, g_last_ref);
    free(jwt);
    free_account(account);
    free(system);
}

static void test_session_pat_keeps_pat_id(void) {
    account_info_t* account = make_account();
    system_info_t* system = make_system();
    json_t* payload;
    char* jwt;

    account->pat_id = 44;
    set_body(one_cell("session_claims", json_string("{\"tree_id\":7}")));
    use_claims("Acuranzo", true, "session.tree_id", 184);
    jwt = generate_jwt(account, system, "127.0.0.1", "UTC", "Acuranzo", time(NULL));
    TEST_ASSERT_NOT_NULL(jwt);
    payload = payload_of(jwt);
    TEST_ASSERT_EQUAL_INT(44, (int)json_integer_value(json_object_get(payload, "pat_id")));
    TEST_ASSERT_EQUAL_INT(7, (int)json_integer_value(json_object_get(json_object_get(payload, "session"), "tree_id")));
    json_decref(payload);
    free(jwt);
    free_account(account);
    free(system);
}

static void test_session_oidc_keeps_idp_claims(void) {
    account_info_t* account = make_account();
    system_info_t* system = make_system();
    json_t* payload;
    char* jwt;

    set_body(one_cell("session_claims", json_string("{\"tree_id\":7}")));
    use_claims("Acuranzo", true, "session.tree_id", 184);
    jwt = generate_jwt_with_oidc(account, system, "127.0.0.1", "UTC", "Acuranzo",
                                 time(NULL), "id-token-value", "500passwords");
    TEST_ASSERT_NOT_NULL(jwt);
    payload = payload_of(jwt);
    TEST_ASSERT_EQUAL_STRING("id-token-value", json_string_value(json_object_get(payload, "id_token")));
    TEST_ASSERT_EQUAL_STRING("500passwords", json_string_value(json_object_get(payload, "idp_provider")));
    TEST_ASSERT_NOT_NULL(json_object_get(payload, "session"));
    json_decref(payload);
    free(jwt);
    free_account(account);
    free(system);
}

static void test_session_renewal_reruns_query(void) {
    jwt_claims_t old = base_old();
    json_t* payload;
    char* jwt;

    old.session = json_object();
    json_object_set_new(old.session, "tree_id", json_integer(9));
    set_body(one_cell("session_claims", json_string("{\"tree_id\":2}")));
    use_claims("Acuranzo", true, "session.tree_id", 184);
    jwt = generate_new_jwt(&old);
    TEST_ASSERT_NOT_NULL(jwt);
    TEST_ASSERT_EQUAL_INT(1, g_session_calls);
    TEST_ASSERT_EQUAL_INT(123, g_last_account);
    payload = payload_of(jwt);
    TEST_ASSERT_EQUAL_INT(2, (int)json_integer_value(json_object_get(json_object_get(payload, "session"), "tree_id")));
    TEST_ASSERT_EQUAL_INT(1700000000, (int)json_integer_value(json_object_get(payload, "iat")));
    json_decref(payload);
    json_decref(old.session);
    free(jwt);
}

static void test_session_renewal_off_drops_old_object(void) {
    jwt_claims_t old = base_old();
    json_t* payload;
    char* jwt;

    old.session = json_object();
    json_object_set_new(old.session, "tree_id", json_integer(9));
    jwt = generate_new_jwt(&old);
    TEST_ASSERT_NOT_NULL(jwt);
    TEST_ASSERT_EQUAL_INT(0, g_session_calls);
    payload = payload_of(jwt);
    TEST_ASSERT_NULL(json_object_get(payload, "session"));
    json_decref(payload);
    json_decref(old.session);
    free(jwt);
}

static void test_session_renewal_query_failure(void) {
    jwt_claims_t old = base_old();
    char* jwt;

    g_null = true;
    use_claims("Acuranzo", true, "session.tree_id", 184);
    jwt = generate_new_jwt(&old);
    TEST_ASSERT_NULL(jwt);
    TEST_ASSERT_EQUAL_INT(1, g_session_calls);
}

static void expect_login_refused(void) {
    account_info_t* account = make_account();
    system_info_t* system = make_system();
    char* jwt;

    use_claims("Acuranzo", true, "session.tree_id", 184);
    jwt = generate_jwt(account, system, "127.0.0.1", "UTC", "Acuranzo", time(NULL));
    TEST_ASSERT_NULL(jwt);
    free_account(account);
    free(system);
}

static void test_session_query_missing(void) {
    g_null = true;
    expect_login_refused();
}

static void test_session_query_error(void) {
    g_fail = true;
    set_body(one_cell("session_claims", json_string("{\"tree_id\":1}")));
    expect_login_refused();
}

static void test_session_zero_rows(void) {
    set_body(strdup("[]"));
    expect_login_refused();
}

static void test_session_two_rows(void) {
    set_body(strdup("[{\"session_claims\":\"{}\"},{\"session_claims\":\"{}\"}]"));
    expect_login_refused();
}

static void test_session_missing_column(void) {
    set_body(strdup("[{\"other\":1}]"));
    expect_login_refused();
}

static void test_session_array_cell(void) {
    set_body(one_cell("session_claims", json_array()));
    expect_login_refused();
}

static void test_session_null_cell(void) {
    set_body(one_cell("session_claims", json_null()));
    expect_login_refused();
}

static void test_session_integer_cell(void) {
    set_body(one_cell("session_claims", json_integer(4)));
    expect_login_refused();
}

static void test_session_account_id_zero(void) {
    account_info_t* account = make_account();
    system_info_t* system = make_system();
    char* jwt;

    account->id = 0;
    use_claims("Acuranzo", true, "session.tree_id", 184);
    jwt = generate_jwt(account, system, "127.0.0.1", "UTC", "Acuranzo", time(NULL));
    TEST_ASSERT_NULL(jwt);
    TEST_ASSERT_EQUAL_INT(0, g_session_calls);
    free_account(account);
    free(system);
}

static void test_session_unknown_database(void) {
    account_info_t* account = make_account();
    system_info_t* system = make_system();
    char* jwt;

    use_claims("OtherDB", true, "session.tree_id", 184);
    jwt = generate_jwt(account, system, "127.0.0.1", "UTC", "Acuranzo", time(NULL));
    TEST_ASSERT_NOT_NULL(jwt);
    TEST_ASSERT_EQUAL_INT(0, g_session_calls);
    free(jwt);
    free_account(account);
    free(system);
}

static void test_session_disabled_connection(void) {
    account_info_t* account = make_account();
    system_info_t* system = make_system();
    char* jwt;

    use_claims("Acuranzo", false, "session.tree_id", 184);
    jwt = generate_jwt(account, system, "127.0.0.1", "UTC", "Acuranzo", time(NULL));
    TEST_ASSERT_NOT_NULL(jwt);
    TEST_ASSERT_EQUAL_INT(0, g_session_calls);
    free(jwt);
    free_account(account);
    free(system);
}

static void test_session_validate_without_claim(void) {
    account_info_t* account = make_account();
    system_info_t* system = make_system();
    char* jwt = generate_jwt(account, system, "127.0.0.1", "UTC", "Acuranzo", time(NULL));
    jwt_validation_result_t result = validate_jwt(jwt, NULL);

    TEST_ASSERT_TRUE(result.valid);
    TEST_ASSERT_NULL(result.claims->session);
    TEST_ASSERT_EQUAL_INT(123, result.claims->user_id);
    free_jwt_claims(result.claims);
    free(jwt);
    free_account(account);
    free(system);
}

static void test_session_validate_non_object_ignored(void) {
    json_t* payload = json_object();
    char* jwt;
    jwt_validation_result_t result;
    time_t now = time(NULL);

    json_object_set_new(payload, "exp", json_integer((json_int_t)(now + 3600)));
    json_object_set_new(payload, "database", json_string("Acuranzo"));
    json_object_set_new(payload, "user_id", json_integer(123));
    json_object_set_new(payload, "session", json_integer(4));
    jwt = sign_payload(payload);
    result = validate_jwt(jwt, NULL);
    TEST_ASSERT_TRUE(result.valid);
    TEST_ASSERT_NULL(result.claims->session);
    TEST_ASSERT_EQUAL_INT(123, result.claims->user_id);
    free_jwt_claims(result.claims);
    free(jwt);
}

static void test_session_free_claims_null(void) {
    free_jwt_claims(NULL);
}

int main(void) {
    UNITY_BEGIN();
    RUN_TEST(test_session_unconfigured_omits_claim);
    RUN_TEST(test_session_user_id_only_skips_query);
    RUN_TEST(test_session_login_mints_object);
    RUN_TEST(test_session_quote_round_trip);
    RUN_TEST(test_session_empty_object);
    RUN_TEST(test_session_uppercase_column);
    RUN_TEST(test_session_object_cell);
    RUN_TEST(test_session_explicit_query_ref);
    RUN_TEST(test_session_pat_keeps_pat_id);
    RUN_TEST(test_session_oidc_keeps_idp_claims);
    RUN_TEST(test_session_renewal_reruns_query);
    RUN_TEST(test_session_renewal_off_drops_old_object);
    RUN_TEST(test_session_renewal_query_failure);
    RUN_TEST(test_session_query_missing);
    RUN_TEST(test_session_query_error);
    RUN_TEST(test_session_zero_rows);
    RUN_TEST(test_session_two_rows);
    RUN_TEST(test_session_missing_column);
    RUN_TEST(test_session_array_cell);
    RUN_TEST(test_session_null_cell);
    RUN_TEST(test_session_integer_cell);
    RUN_TEST(test_session_account_id_zero);
    RUN_TEST(test_session_unknown_database);
    RUN_TEST(test_session_disabled_connection);
    RUN_TEST(test_session_validate_without_claim);
    RUN_TEST(test_session_validate_non_object_ignored);
    RUN_TEST(test_session_free_claims_null);
    return UNITY_END();
}
