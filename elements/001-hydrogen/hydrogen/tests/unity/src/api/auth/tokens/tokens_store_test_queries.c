/*
 * Unity tests for personal-access-token database calls.
 *
 * execute_auth_query, hashing, and role lookup are wrapped. The rules
 * that shape secrets and role lists stay real.
 */

#include <src/hydrogen.h>
#include <unity.h>

#include <src/api/auth/tokens/tokens.h>

#include <stdio.h>
#include <string.h>

static const char k_pat[] = "pat_Acuranzo_AAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAA";
_Static_assert(sizeof(k_pat) == sizeof("pat_Acuranzo_") + 43, "secret body is 43 characters");

extern int mock_random_bytes_should_fail;
extern int mock_asprintf_should_fail;
extern int mock_asprintf_call_count;

void test_store_fields_and_rows(void);
void test_store_secret_and_touch(void);
void test_store_insert_and_revoke(void);
void test_store_list_and_held(void);
void test_store_load_and_accept(void);
void test_store_refresh_roles(void);

typedef struct {
    int query_ref;
    int mode;
    const char *data_json;
    int affected_rows;
} ScriptStep;

static ScriptStep g_steps[8];
static int g_step_count;
static int g_step_index;
static int g_overflow;
static int g_ref_mismatch;
static int g_seen[8];
static int g_seen_n;
static int g_hash_ok;
static int g_roles_mode;

static void queue_reset(void);
static void queue_add(int query_ref, int mode, const char *data_json, int affected_rows);
static void expect_quiet(void);

char *__wrap_auth_roles_from_database(int account_id, const char *database);
char *__wrap_compute_token_hash(const char *token);
QueryResult *__wrap_execute_auth_query(int query_ref, const char *database, json_t *params);
void __wrap_free_query_result(QueryResult *result);

static void queue_reset(void) {
    g_step_count = 0;
    g_step_index = 0;
    g_overflow = 0;
    g_ref_mismatch = 0;
    g_seen_n = 0;
    g_hash_ok = 1;
    g_roles_mode = 1;
    mock_random_bytes_should_fail = 0;
    mock_asprintf_should_fail = 0;
    mock_asprintf_call_count = 0;
}

static void queue_add(int query_ref, int mode, const char *data_json, int affected_rows) {
    ScriptStep *step;
    if (g_step_count >= (int)(sizeof(g_steps) / sizeof(g_steps[0]))) {
        g_overflow = 1;
        return;
    }
    step = &g_steps[g_step_count++];
    step->query_ref = query_ref;
    step->mode = mode;
    step->data_json = data_json;
    step->affected_rows = affected_rows;
}

static void expect_quiet(void) {
    TEST_ASSERT_EQUAL_INT(0, g_overflow);
    TEST_ASSERT_EQUAL_INT(0, g_ref_mismatch);
    TEST_ASSERT_EQUAL_INT(g_step_count, g_step_index);
}

char *__wrap_auth_roles_from_database(int account_id, const char *database) {
    (void)account_id; (void)database;
    if (g_roles_mode == 0) return NULL;
    if (g_roles_mode == 2) return strdup("");
    if (g_roles_mode == 3) return strdup("nope");
    if (g_roles_mode == 4) return strdup("2");
    return strdup("1,2");
}

char *__wrap_compute_token_hash(const char *token) {
    (void)token;
    if (!g_hash_ok) return NULL;
    return strdup("hash-value");
}

QueryResult *__wrap_execute_auth_query(int query_ref, const char *database, json_t *params) {
    ScriptStep *step;
    QueryResult *result;
    (void)database; (void)params;
    if (g_step_index >= g_step_count) {
        g_overflow = 1;
        return NULL;
    }
    step = &g_steps[g_step_index++];
    if (g_seen_n < (int)(sizeof(g_seen) / sizeof(g_seen[0]))) g_seen[g_seen_n++] = query_ref;
    if (step->query_ref != query_ref) g_ref_mismatch = 1;
    if (step->mode < 0) return NULL;
    result = calloc(1, sizeof(*result));
    if (!result) return NULL;
    result->success = step->mode > 0;
    result->affected_rows = step->affected_rows;
    if (step->data_json) result->data_json = strdup(step->data_json);
    return result;
}

void __wrap_free_query_result(QueryResult *result) {
    if (!result) return;
    free(result->data_json);
    free(result->error_message);
    free(result);
}

void setUp(void) {
    queue_reset();
}

void tearDown(void) {
    queue_reset();
}

void test_store_fields_and_rows(void) {
    json_t *row;
    json_t *upper;
    json_t *copy;
    json_t *rows;
    json_t *params;
    json_t *strings;
    json_t *integers;
    QueryResult result;
    char *text;

    row = json_object();
    json_object_set_new(row, "token_id", json_string("12"));
    json_object_set_new(row, "n", json_integer(9));
    json_object_set_new(row, "z", json_null());
    json_object_set_new(row, "bad", json_string("abc"));
    json_object_set_new(row, "name", json_string("laptop"));
    json_object_set_new(row, "hint", json_integer(12345));
    json_object_set_new(row, "flag", json_true());
    TEST_ASSERT_EQUAL_INT(12, access_token_field_int(row, "token_id", -1));
    TEST_ASSERT_EQUAL_INT(9, access_token_field_int(row, "n", -1));
    TEST_ASSERT_EQUAL_INT(4, access_token_field_int(row, "missing", 4));
    TEST_ASSERT_EQUAL_INT(4, access_token_field_int(row, "z", 4));
    TEST_ASSERT_EQUAL_INT(0, access_token_field_int(row, "bad", 4));
    TEST_ASSERT_EQUAL_INT(3, access_token_field_int(NULL, "token_id", 3));
    text = access_token_field_text(row, "name");
    TEST_ASSERT_EQUAL_STRING("laptop", text);
    free(text);
    text = access_token_field_text(row, "hint");
    TEST_ASSERT_EQUAL_STRING("12345", text);
    free(text);
    TEST_ASSERT_NULL(access_token_field_text(row, "z"));
    TEST_ASSERT_NULL(access_token_field_text(row, "missing"));
    TEST_ASSERT_NULL(access_token_field_text(row, "flag"));
    TEST_ASSERT_NULL(access_token_field_text(NULL, "name"));
    json_decref(row);

    upper = json_object();
    json_object_set_new(upper, "TOKEN_ID", json_integer(8));
    TEST_ASSERT_EQUAL_INT(8, access_token_field_int(upper, "token_id", -1));
    json_decref(upper);

    copy = access_token_copy_value(NULL);
    TEST_ASSERT_TRUE(json_is_null(copy));
    json_decref(copy);
    row = json_null();
    copy = access_token_copy_value(row);
    TEST_ASSERT_TRUE(json_is_null(copy));
    json_decref(copy);
    json_decref(row);
    row = json_string("soon");
    copy = access_token_copy_value(row);
    TEST_ASSERT_EQUAL_STRING("soon", json_string_value(copy));
    json_decref(copy);
    json_decref(row);

    memset(&result, 0, sizeof(result));
    TEST_ASSERT_NULL(access_token_rows(NULL));
    result.success = false;
    TEST_ASSERT_NULL(access_token_rows(&result));
    result.success = true;
    rows = access_token_rows(&result);
    TEST_ASSERT_EQUAL_UINT(0, json_array_size(rows));
    json_decref(rows);
    result.data_json = (char *)"";
    rows = access_token_rows(&result);
    TEST_ASSERT_EQUAL_UINT(0, json_array_size(rows));
    json_decref(rows);
    result.data_json = (char *)"nope";
    rows = access_token_rows(&result);
    TEST_ASSERT_EQUAL_UINT(0, json_array_size(rows));
    json_decref(rows);
    result.data_json = (char *)"{\"a\":1}";
    rows = access_token_rows(&result);
    TEST_ASSERT_EQUAL_UINT(0, json_array_size(rows));
    json_decref(rows);
    result.data_json = (char *)"[{\"id\":1}]";
    rows = access_token_rows(&result);
    TEST_ASSERT_EQUAL_UINT(1, json_array_size(rows));
    json_decref(rows);

    strings = json_object();
    integers = json_object();
    json_object_set_new(strings, "HASH", json_string("h"));
    json_object_set_new(integers, "ACCOUNTID", json_integer(7));
    params = access_token_params(strings, integers);
    TEST_ASSERT_NOT_NULL(json_object_get(params, "STRING"));
    TEST_ASSERT_NOT_NULL(json_object_get(params, "INTEGER"));
    json_decref(params);
    params = access_token_params(NULL, NULL);
    TEST_ASSERT_NOT_NULL(params);
    json_decref(params);
}

void test_store_secret_and_touch(void) {
    char hint[8];
    char database[65];
    char *secret;
    AccessTokenGrant grant;

    TEST_ASSERT_TRUE(access_token_split(k_pat, database, sizeof(database)));
    TEST_ASSERT_EQUAL_STRING("Acuranzo", database);

    TEST_ASSERT_NULL(access_token_issue_secret(NULL, hint, sizeof(hint)));
    TEST_ASSERT_NULL(access_token_issue_secret("bad db", hint, sizeof(hint)));
    TEST_ASSERT_NULL(access_token_issue_secret("Acuranzo", NULL, sizeof(hint)));

    mock_random_bytes_should_fail = 1;
    TEST_ASSERT_NULL(access_token_issue_secret("Acuranzo", hint, sizeof(hint)));
    mock_random_bytes_should_fail = 0;

    mock_asprintf_should_fail = 1;
    mock_asprintf_call_count = 0;
    TEST_ASSERT_NULL(access_token_issue_secret("Acuranzo", hint, sizeof(hint)));
    mock_asprintf_should_fail = 0;

    TEST_ASSERT_NULL(access_token_issue_secret("Acuranzo", hint, 5));

    secret = access_token_issue_secret("Acuranzo", hint, sizeof(hint));
    TEST_ASSERT_NOT_NULL(secret);
    TEST_ASSERT_EQUAL_INT(5, (int)strlen(hint));
    TEST_ASSERT_EQUAL_INT(0, strncmp(secret, "pat_Acuranzo_", 13));
    memset(secret, 0, strlen(secret));
    free(secret);

    access_token_grant_clear(NULL);
    memset(&grant, 0, sizeof(grant));
    grant.username = strdup("ada");
    grant.roles = strdup("1");
    grant.token_id = 3;
    access_token_grant_clear(&grant);
    TEST_ASSERT_NULL(grant.username);
    TEST_ASSERT_EQUAL_INT(0, grant.token_id);

    access_token_touch(NULL, 4, 7, NULL);
    access_token_touch("Acuranzo", 0, 7, NULL);
    access_token_touch("Acuranzo", 4, 0, NULL);
    expect_quiet();

    queue_reset();
    queue_add(ACCESS_TOKEN_Q_TOUCH, 1, NULL, 0);
    access_token_touch("Acuranzo", 4, 7, NULL);
    expect_quiet();
    TEST_ASSERT_EQUAL_INT(ACCESS_TOKEN_Q_TOUCH, g_seen[0]);

    queue_reset();
    queue_add(ACCESS_TOKEN_Q_TOUCH, 0, NULL, 0);
    access_token_touch("Acuranzo", 4, 7, "127.0.0.1");
    expect_quiet();

    queue_reset();
    queue_add(ACCESS_TOKEN_Q_TOUCH, -1, NULL, 0);
    access_token_touch("Acuranzo", 4, 7, "127.0.0.1");
    expect_quiet();
}

void test_store_insert_and_revoke(void) {
    TEST_ASSERT_EQUAL_INT(0, access_token_insert(NULL, 7, 1, 2, "laptop", "abcde", k_pat, "1", 86400));
    TEST_ASSERT_EQUAL_INT(0, access_token_insert("Acuranzo", 0, 1, 2, "laptop", "abcde", k_pat, "1", 86400));
    TEST_ASSERT_EQUAL_INT(0, access_token_insert("Acuranzo", 7, 1, 2, NULL, "abcde", k_pat, "1", 86400));
    TEST_ASSERT_EQUAL_INT(0, access_token_insert("Acuranzo", 7, 1, 2, "laptop", "abcde", k_pat, "1", 0));
    expect_quiet();

    g_hash_ok = 0;
    TEST_ASSERT_EQUAL_INT(-1, access_token_insert("Acuranzo", 7, 1, 2, "laptop", "abcde", k_pat, "1", 86400));
    g_hash_ok = 1;

    queue_add(ACCESS_TOKEN_Q_INSERT, -1, NULL, 0);
    TEST_ASSERT_EQUAL_INT(-1, access_token_insert("Acuranzo", 7, 1, 2, "laptop", "abcde", k_pat, "1", 86400));
    expect_quiet();

    queue_reset();
    queue_add(ACCESS_TOKEN_Q_INSERT, 0, NULL, 0);
    TEST_ASSERT_EQUAL_INT(0, access_token_insert("Acuranzo", 7, 1, 2, "laptop", "abcde", k_pat, "1", 86400));
    expect_quiet();

    queue_reset();
    queue_add(ACCESS_TOKEN_Q_INSERT, 1, NULL, 1);
    TEST_ASSERT_EQUAL_INT(1, access_token_insert("Acuranzo", 7, 1, 2, "laptop", "abcde", k_pat, "1", 86400));
    expect_quiet();
    TEST_ASSERT_EQUAL_INT(ACCESS_TOKEN_Q_INSERT, g_seen[0]);

    TEST_ASSERT_EQUAL_INT(0, access_token_revoke(NULL, 7, 4));
    TEST_ASSERT_EQUAL_INT(0, access_token_revoke("Acuranzo", 0, 4));
    TEST_ASSERT_EQUAL_INT(0, access_token_revoke("Acuranzo", 7, 0));

    queue_reset();
    queue_add(ACCESS_TOKEN_Q_REVOKE, -1, NULL, 0);
    TEST_ASSERT_EQUAL_INT(-1, access_token_revoke("Acuranzo", 7, 4));
    expect_quiet();

    queue_reset();
    queue_add(ACCESS_TOKEN_Q_REVOKE, 0, NULL, 0);
    TEST_ASSERT_EQUAL_INT(-1, access_token_revoke("Acuranzo", 7, 4));
    expect_quiet();

    queue_reset();
    queue_add(ACCESS_TOKEN_Q_REVOKE, 1, NULL, 0);
    TEST_ASSERT_EQUAL_INT(0, access_token_revoke("Acuranzo", 7, 4));
    expect_quiet();

    queue_reset();
    queue_add(ACCESS_TOKEN_Q_REVOKE, 1, NULL, 2);
    TEST_ASSERT_EQUAL_INT(1, access_token_revoke("Acuranzo", 7, 4));
    expect_quiet();
    TEST_ASSERT_EQUAL_INT(ACCESS_TOKEN_Q_REVOKE, g_seen[0]);
}

void test_store_list_and_held(void) {
    json_t *out = NULL;
    json_t *item;
    json_t *named = NULL;
    char *held = NULL;
    static const char *k_rows =
        "[{\"token_id\":\"12\",\"name\":\"laptop\",\"hint\":12345,\"roles\":\"1\","
        "\"expires_at\":\"soon\",\"last_used_at\":null,\"last_used_ip\":\"10.0.0.1\","
        "\"created_at\":1700000000},null]";

    TEST_ASSERT_EQUAL_INT(-1, access_token_list("Acuranzo", 7, NULL));
    TEST_ASSERT_EQUAL_INT(-1, access_token_list(NULL, 7, &out));
    TEST_ASSERT_EQUAL_INT(-1, access_token_list("Acuranzo", 0, &out));

    queue_add(ACCESS_TOKEN_Q_LIST, -1, NULL, 0);
    TEST_ASSERT_EQUAL_INT(-1, access_token_list("Acuranzo", 7, &out));
    expect_quiet();

    queue_reset();
    queue_add(ACCESS_TOKEN_Q_LIST, 0, NULL, 0);
    TEST_ASSERT_EQUAL_INT(-1, access_token_list("Acuranzo", 7, &out));
    expect_quiet();

    queue_reset();
    queue_add(ACCESS_TOKEN_Q_LIST, 1, "[]", 0);
    TEST_ASSERT_EQUAL_INT(1, access_token_list("Acuranzo", 7, &out));
    TEST_ASSERT_EQUAL_UINT(0, json_array_size(out));
    json_decref(out);
    expect_quiet();

    queue_reset();
    queue_add(ACCESS_TOKEN_Q_LIST, 1, k_rows, 0);
    TEST_ASSERT_EQUAL_INT(1, access_token_list("Acuranzo", 7, &out));
    TEST_ASSERT_EQUAL_UINT(2, json_array_size(out));
    item = json_array_get(out, 0);
    TEST_ASSERT_EQUAL_INT(12, (int)json_integer_value(json_object_get(item, "id")));
    TEST_ASSERT_EQUAL_STRING("laptop", json_string_value(json_object_get(item, "name")));
    TEST_ASSERT_EQUAL_STRING("12345", json_string_value(json_object_get(item, "hint")));
    TEST_ASSERT_EQUAL_STRING("1", json_string_value(json_object_get(item, "roles")));
    TEST_ASSERT_EQUAL_STRING("soon", json_string_value(json_object_get(item, "expires_at")));
    TEST_ASSERT_TRUE(json_is_null(json_object_get(item, "last_used_at")));
    TEST_ASSERT_EQUAL_STRING("10.0.0.1", json_string_value(json_object_get(item, "last_used_ip")));
    TEST_ASSERT_EQUAL_INT(1700000000, (int)json_integer_value(json_object_get(item, "created_at")));
    item = json_array_get(out, 1);
    TEST_ASSERT_EQUAL_INT(0, (int)json_integer_value(json_object_get(item, "id")));
    TEST_ASSERT_EQUAL_STRING("", json_string_value(json_object_get(item, "name")));
    TEST_ASSERT_TRUE(json_is_null(json_object_get(item, "last_used_ip")));
    json_decref(out);
    expect_quiet();
    TEST_ASSERT_EQUAL_INT(ACCESS_TOKEN_Q_LIST, g_seen[0]);

    TEST_ASSERT_EQUAL_INT(-1, access_token_held_roles("Acuranzo", 7, NULL, &named));
    TEST_ASSERT_EQUAL_INT(-1, access_token_held_roles(NULL, 7, &held, &named));
    TEST_ASSERT_EQUAL_INT(-1, access_token_held_roles("Acuranzo", 0, &held, &named));

    g_roles_mode = 0;
    TEST_ASSERT_EQUAL_INT(-1, access_token_held_roles("Acuranzo", 7, &held, &named));
    TEST_ASSERT_NULL(held);

    g_roles_mode = 3;
    TEST_ASSERT_EQUAL_INT(-1, access_token_held_roles("Acuranzo", 7, &held, &named));
    TEST_ASSERT_NULL(held);

    g_roles_mode = 2;
    TEST_ASSERT_EQUAL_INT(1, access_token_held_roles("Acuranzo", 7, &held, &named));
    TEST_ASSERT_EQUAL_STRING("", held);
    TEST_ASSERT_EQUAL_UINT(0, json_array_size(named));
    free(held);
    json_decref(named);
    held = NULL;
    named = NULL;

    queue_reset();
    g_roles_mode = 1;
    queue_add(155, 1, "[{\"name\":\"admin\"}]", 0);
    queue_add(155, 1, "[]", 0);
    TEST_ASSERT_EQUAL_INT(1, access_token_held_roles("Acuranzo", 7, &held, &named));
    TEST_ASSERT_EQUAL_STRING("1,2", held);
    TEST_ASSERT_EQUAL_UINT(2, json_array_size(named));
    TEST_ASSERT_EQUAL_STRING("admin", json_string_value(json_object_get(json_array_get(named, 0), "name")));
    TEST_ASSERT_EQUAL_STRING("2", json_string_value(json_object_get(json_array_get(named, 1), "name")));
    TEST_ASSERT_EQUAL_INT(1, (int)json_integer_value(json_object_get(json_array_get(named, 0), "id")));
    free(held);
    json_decref(named);
    expect_quiet();
}

void test_store_load_and_accept(void) {
    AccessTokenGrant grant;
    char *sub = NULL;
    char *roles = NULL;
    char *database = NULL;
    static const char *k_good =
        "[{\"token_id\":4,\"account_id\":7,\"system_id\":1,\"app_id\":2,"
        "\"username\":\"ada\",\"roles\":\"1,2\"}]";

    TEST_ASSERT_EQUAL_INT(0, access_token_load(k_pat, NULL, NULL));
    memset(&grant, 0, sizeof(grant));
    TEST_ASSERT_EQUAL_INT(0, access_token_load(NULL, NULL, &grant));
    TEST_ASSERT_EQUAL_INT(0, access_token_load("nope", NULL, &grant));

    g_hash_ok = 0;
    TEST_ASSERT_EQUAL_INT(-1, access_token_load(k_pat, NULL, &grant));
    g_hash_ok = 1;

    queue_add(ACCESS_TOKEN_Q_LOOKUP, -1, NULL, 0);
    TEST_ASSERT_EQUAL_INT(-1, access_token_load(k_pat, "127.0.0.1", &grant));
    expect_quiet();

    queue_reset();
    queue_add(ACCESS_TOKEN_Q_LOOKUP, 0, NULL, 0);
    TEST_ASSERT_EQUAL_INT(-1, access_token_load(k_pat, NULL, &grant));
    expect_quiet();

    queue_reset();
    queue_add(ACCESS_TOKEN_Q_LOOKUP, 1, "[]", 0);
    TEST_ASSERT_EQUAL_INT(0, access_token_load(k_pat, NULL, &grant));
    expect_quiet();

    queue_reset();
    queue_add(ACCESS_TOKEN_Q_LOOKUP, 1,
              "[{\"token_id\":0,\"account_id\":7,\"roles\":\"1\",\"username\":\"ada\"}]", 0);
    TEST_ASSERT_EQUAL_INT(0, access_token_load(k_pat, NULL, &grant));
    expect_quiet();

    queue_reset();
    queue_add(ACCESS_TOKEN_Q_LOOKUP, 1, "[{\"token_id\":4,\"account_id\":7,\"username\":\"ada\"}]", 0);
    TEST_ASSERT_EQUAL_INT(0, access_token_load(k_pat, NULL, &grant));
    expect_quiet();

    queue_reset();
    g_roles_mode = 0;
    queue_add(ACCESS_TOKEN_Q_LOOKUP, 1, k_good, 0);
    TEST_ASSERT_EQUAL_INT(-1, access_token_load(k_pat, NULL, &grant));
    expect_quiet();

    queue_reset();
    g_roles_mode = 1;
    queue_add(ACCESS_TOKEN_Q_LOOKUP, 1,
              "[{\"token_id\":4,\"account_id\":7,\"username\":\"ada\",\"roles\":\"9\"}]", 0);
    TEST_ASSERT_EQUAL_INT(0, access_token_load(k_pat, NULL, &grant));
    expect_quiet();

    queue_reset();
    queue_add(ACCESS_TOKEN_Q_LOOKUP, 1, k_good, 0);
    queue_add(ACCESS_TOKEN_Q_TOUCH, 1, NULL, 0);
    TEST_ASSERT_EQUAL_INT(1, access_token_load(k_pat, "127.0.0.1", &grant));
    TEST_ASSERT_EQUAL_INT(4, grant.token_id);
    TEST_ASSERT_EQUAL_INT(7, grant.account_id);
    TEST_ASSERT_EQUAL_INT(1, grant.system_id);
    TEST_ASSERT_EQUAL_INT(2, grant.app_id);
    TEST_ASSERT_EQUAL_STRING("ada", grant.username);
    TEST_ASSERT_EQUAL_STRING("1,2", grant.roles);
    TEST_ASSERT_EQUAL_STRING("Acuranzo", grant.database);
    access_token_grant_clear(&grant);
    expect_quiet();
    TEST_ASSERT_EQUAL_INT(ACCESS_TOKEN_Q_LOOKUP, g_seen[0]);
    TEST_ASSERT_EQUAL_INT(ACCESS_TOKEN_Q_TOUCH, g_seen[1]);

    TEST_ASSERT_EQUAL_INT(0, access_token_accept(k_pat, NULL, NULL, NULL, NULL));
    sub = (char *)"sentinel";
    roles = (char *)"sentinel";
    database = (char *)"sentinel";
    TEST_ASSERT_EQUAL_INT(0, access_token_accept("nope", NULL, &sub, &roles, &database));
    TEST_ASSERT_NULL(sub);
    TEST_ASSERT_NULL(roles);
    TEST_ASSERT_NULL(database);

    queue_reset();
    queue_add(ACCESS_TOKEN_Q_LOOKUP, 1, k_good, 0);
    queue_add(ACCESS_TOKEN_Q_TOUCH, 0, NULL, 0);
    TEST_ASSERT_EQUAL_INT(1, access_token_accept(k_pat, NULL, &sub, &roles, &database));
    TEST_ASSERT_EQUAL_STRING("7", sub);
    TEST_ASSERT_EQUAL_STRING("1,2", roles);
    TEST_ASSERT_EQUAL_STRING("Acuranzo", database);
    free(sub);
    free(roles);
    free(database);
    expect_quiet();
}

void test_store_refresh_roles(void) {
    jwt_claims_t claims;

    TEST_ASSERT_EQUAL_INT(0, access_token_refresh_roles(NULL));

    memset(&claims, 0, sizeof(claims));
    claims.user_id = 7;
    claims.pat_id = 0;
    claims.database = (char *)"Acuranzo";
    claims.roles = strdup("old");
    TEST_ASSERT_EQUAL_INT(1, access_token_refresh_roles(&claims));
    TEST_ASSERT_EQUAL_STRING("old", claims.roles);
    free(claims.roles);

    claims.pat_id = 4;
    claims.database = (char *)"";
    claims.roles = NULL;
    TEST_ASSERT_EQUAL_INT(0, access_token_refresh_roles(&claims));

    claims.database = (char *)"Acuranzo";
    claims.user_id = 0;
    TEST_ASSERT_EQUAL_INT(0, access_token_refresh_roles(&claims));
    claims.user_id = 7;

    queue_add(ACCESS_TOKEN_Q_SESSION, -1, NULL, 0);
    TEST_ASSERT_EQUAL_INT(-1, access_token_refresh_roles(&claims));
    expect_quiet();

    queue_reset();
    queue_add(ACCESS_TOKEN_Q_SESSION, 0, NULL, 0);
    TEST_ASSERT_EQUAL_INT(-1, access_token_refresh_roles(&claims));
    expect_quiet();

    queue_reset();
    queue_add(ACCESS_TOKEN_Q_SESSION, 1, "[]", 0);
    TEST_ASSERT_EQUAL_INT(0, access_token_refresh_roles(&claims));
    expect_quiet();

    queue_reset();
    queue_add(ACCESS_TOKEN_Q_SESSION, 1, "[{}]", 0);
    TEST_ASSERT_EQUAL_INT(0, access_token_refresh_roles(&claims));
    expect_quiet();

    queue_reset();
    g_roles_mode = 0;
    queue_add(ACCESS_TOKEN_Q_SESSION, 1, "[{\"roles\":\"1,2\"}]", 0);
    TEST_ASSERT_EQUAL_INT(-1, access_token_refresh_roles(&claims));
    expect_quiet();

    queue_reset();
    g_roles_mode = 1;
    claims.roles = strdup("old");
    queue_add(ACCESS_TOKEN_Q_SESSION, 1, "[{\"roles\":\"9\"}]", 0);
    TEST_ASSERT_EQUAL_INT(0, access_token_refresh_roles(&claims));
    TEST_ASSERT_EQUAL_STRING("old", claims.roles);
    free(claims.roles);
    claims.roles = NULL;
    expect_quiet();

    queue_reset();
    g_roles_mode = 4;
    claims.roles = strdup("old");
    queue_add(ACCESS_TOKEN_Q_SESSION, 1, "[{\"roles\":\"1,2\"}]", 0);
    TEST_ASSERT_EQUAL_INT(1, access_token_refresh_roles(&claims));
    TEST_ASSERT_EQUAL_STRING("2", claims.roles);
    free(claims.roles);
    expect_quiet();
    TEST_ASSERT_EQUAL_INT(ACCESS_TOKEN_Q_SESSION, g_seen[0]);
}

int main(void) {
    UNITY_BEGIN();
    RUN_TEST(test_store_fields_and_rows);
    RUN_TEST(test_store_secret_and_touch);
    RUN_TEST(test_store_insert_and_revoke);
    RUN_TEST(test_store_list_and_held);
    RUN_TEST(test_store_load_and_accept);
    RUN_TEST(test_store_refresh_roles);
    return UNITY_END();
}
