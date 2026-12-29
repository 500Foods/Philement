/*
 * Unity Test File: conduit_enforce_claim_params
 * Tests src/api/conduit/helpers/claim_params.c
 */

#include <src/hydrogen.h>
#include <unity.h>

#include <string.h>

#include <unity/mocks/mock_api_utils.h>
#include <unity/mocks/mock_logging.h>

#include <src/api/conduit/helpers/claim_params.h>

static void test_off_when_connection_null(void);
static void test_off_when_unconfigured(void);
static void test_match_user_id(void);
static void test_match_session_key(void);
static void test_match_negative(void);
static void test_mismatch_value(void);
static void test_missing_required(void);
static void test_zero_claim_absent_is_missing(void);
static void test_optional_absent_ok(void);
static void test_wrong_type_group(void);
static void test_duplicate_group(void);
static void test_null_parameter(void);
static void test_missing_claim(void);
static void test_zero_claim_present(void);
static void test_non_integer_claim(void);
static void test_null_claim_json(void);
static void test_real_claim(void);
static void test_missing_and_mismatch_prefers_mismatch(void);
static void test_cross_database(void);
static void test_null_claims_when_configured(void);
static void test_unmapped_ignored(void);
static void test_log_omits_values(void);
static void test_batch_off_proceeds(void);
static void test_batch_match_proceeds(void);
static void test_batch_missing_is_400(void);
static void test_batch_mismatch_skips_sibling(void);
static void test_batch_mixed_prefers_403(void);
static void test_batch_cross_database_logs_once(void);
static void test_batch_non_object_required_is_missing(void);
static void test_batch_bad_params_is_mismatch(void);
static void test_send_missing_body(void);
static void test_send_mismatch_body(void);

static DatabaseConnection g_conn;
static char g_fake_connection;

static void reset_conn(void) {
    memset(&g_conn, 0, sizeof(g_conn));
    g_conn.connection_name = (char *)"Acuranzo";
}

static void bind_claim(const char *name, const char *path, bool required) {
    int index = g_conn.claim_param_count;
    g_conn.claim_params[index].name = (char *)name;
    g_conn.claim_params[index].path = (char *)path;
    g_conn.claim_param_count = index + 1;
    if (required) {
        g_conn.required_auth_params[g_conn.required_auth_param_count] = (char *)name;
        g_conn.required_auth_param_count++;
    }
}

static jwt_claims_t *make_claims(int user_id, const char *database, json_t *session) {
    jwt_claims_t *claims = calloc(1, sizeof(*claims));
    if (!claims) {
        json_decref(session);
        return NULL;
    }
    claims->user_id = user_id;
    if (database) {
        claims->database = strdup(database);
        if (!claims->database) {
            json_decref(session);
            free(claims);
            return NULL;
        }
    }
    claims->session = session;
    return claims;
}

static TypedParameter *make_param(const char *name, ParameterType type, bool is_null, long long number) {
    TypedParameter *param = calloc(1, sizeof(*param));
    if (!param) {
        return NULL;
    }
    param->name = strdup(name);
    if (!param->name) {
        free(param);
        return NULL;
    }
    param->type = type;
    param->is_null = is_null;
    if (!is_null && type == PARAM_TYPE_INTEGER) {
        param->value.int_value = number;
    }
    if (!is_null && type == PARAM_TYPE_STRING) {
        param->value.string_value = strdup("x");
        if (!param->value.string_value) {
            free(param->name);
            free(param);
            return NULL;
        }
    }
    return param;
}

static ParameterList *make_list(TypedParameter *first, TypedParameter *second) {
    ParameterList *list = calloc(1, sizeof(*list));
    size_t count = second ? 2 : 1;
    if (!list || !first) {
        free(list);
        free_typed_parameter(first);
        free_typed_parameter(second);
        return NULL;
    }
    list->params = calloc(count, sizeof(TypedParameter *));
    if (!list->params) {
        free(list);
        free_typed_parameter(first);
        free_typed_parameter(second);
        return NULL;
    }
    list->params[0] = first;
    if (second) {
        list->params[1] = second;
    }
    list->count = count;
    return list;
}

static json_t *int_params(const char *name, long long value) {
    json_t *root = json_object();
    json_t *group = json_object();
    if (!root || !group) {
        json_decref(root);
        json_decref(group);
        return NULL;
    }
    json_object_set_new(group, name, json_integer(value));
    json_object_set_new(root, "INTEGER", group);
    return root;
}

static json_t *query_item(int query_ref, json_t *params) {
    json_t *item = json_object();
    if (!item) {
        json_decref(params);
        return NULL;
    }
    json_object_set_new(item, "query_ref", json_integer(query_ref));
    if (params) {
        json_object_set_new(item, "params", params);
    }
    return item;
}

void setUp(void) {
    reset_conn();
    mock_logging_reset_all();
    mock_api_utils_reset_all();
}

void tearDown(void) {
    mock_api_utils_reset_all();
}

static void test_off_when_connection_null(void) {
    conduit_claim_result_t result = conduit_enforce_claim_params(NULL, NULL, NULL, 1);
    TEST_ASSERT_EQUAL(CONDUIT_CLAIM_OK, result.status);
}

static void test_off_when_unconfigured(void) {
    jwt_claims_t *claims = make_claims(7, "Other", NULL);
    TypedParameter *param = make_param("TREE_ID", PARAM_TYPE_INTEGER, false, 1);
    ParameterList *list = make_list(param, NULL);
    conduit_claim_result_t result;
    TEST_ASSERT_NOT_NULL(claims);
    TEST_ASSERT_NOT_NULL(list);
    result = conduit_enforce_claim_params(&g_conn, claims, list, 3);
    TEST_ASSERT_EQUAL(CONDUIT_CLAIM_OK, result.status);
    free_jwt_claims(claims);
    free_parameter_list(list);
}

static void test_match_user_id(void) {
    jwt_claims_t *claims = make_claims(7, "Acuranzo", NULL);
    TypedParameter *param = make_param("ACCOUNT_ID", PARAM_TYPE_INTEGER, false, 7);
    ParameterList *list = make_list(param, NULL);
    conduit_claim_result_t result;
    TEST_ASSERT_NOT_NULL(claims);
    TEST_ASSERT_NOT_NULL(list);
    bind_claim("ACCOUNT_ID", "user_id", true);
    result = conduit_enforce_claim_params(&g_conn, claims, list, 3);
    TEST_ASSERT_EQUAL(CONDUIT_CLAIM_OK, result.status);
    free_jwt_claims(claims);
    free_parameter_list(list);
}

static void test_match_session_key(void) {
    json_t *session = json_object();
    jwt_claims_t *claims;
    TypedParameter *param;
    ParameterList *list;
    conduit_claim_result_t result;
    TEST_ASSERT_NOT_NULL(session);
    json_object_set_new(session, "tree_id", json_integer(42));
    claims = make_claims(7, "Acuranzo", session);
    param = make_param("TREE_ID", PARAM_TYPE_INTEGER, false, 42);
    list = make_list(param, NULL);
    TEST_ASSERT_NOT_NULL(claims);
    TEST_ASSERT_NOT_NULL(list);
    bind_claim("TREE_ID", "session.tree_id", true);
    result = conduit_enforce_claim_params(&g_conn, claims, list, 3);
    TEST_ASSERT_EQUAL(CONDUIT_CLAIM_OK, result.status);
    free_jwt_claims(claims);
    free_parameter_list(list);
}

static void test_match_negative(void) {
    json_t *session = json_object();
    jwt_claims_t *claims;
    TypedParameter *param;
    ParameterList *list;
    conduit_claim_result_t result;
    TEST_ASSERT_NOT_NULL(session);
    json_object_set_new(session, "tree_id", json_integer(-5));
    claims = make_claims(-4, "Acuranzo", session);
    param = make_param("TREE_ID", PARAM_TYPE_INTEGER, false, -5);
    list = make_list(param, NULL);
    TEST_ASSERT_NOT_NULL(claims);
    TEST_ASSERT_NOT_NULL(list);
    bind_claim("ACCOUNT_ID", "user_id", false);
    bind_claim("TREE_ID", "session.tree_id", false);
    list->params[0]->value.int_value = -5;
    result = conduit_enforce_claim_params(&g_conn, claims, list, 3);
    TEST_ASSERT_EQUAL(CONDUIT_CLAIM_OK, result.status);
    free_jwt_claims(claims);
    free_parameter_list(list);
}

static void test_mismatch_value(void) {
    json_t *session = json_object();
    jwt_claims_t *claims;
    TypedParameter *param;
    ParameterList *list;
    conduit_claim_result_t result;
    TEST_ASSERT_NOT_NULL(session);
    json_object_set_new(session, "tree_id", json_integer(42));
    claims = make_claims(7, "Acuranzo", session);
    param = make_param("TREE_ID", PARAM_TYPE_INTEGER, false, 99);
    list = make_list(param, NULL);
    TEST_ASSERT_NOT_NULL(claims);
    TEST_ASSERT_NOT_NULL(list);
    bind_claim("TREE_ID", "session.tree_id", true);
    result = conduit_enforce_claim_params(&g_conn, claims, list, 3);
    TEST_ASSERT_EQUAL(CONDUIT_CLAIM_MISMATCH, result.status);
    TEST_ASSERT_EQUAL_STRING("TREE_ID", result.failed_name);
    free_jwt_claims(claims);
    free_parameter_list(list);
}

static void test_missing_required(void) {
    jwt_claims_t *claims = make_claims(7, "Acuranzo", NULL);
    conduit_claim_result_t result;
    TEST_ASSERT_NOT_NULL(claims);
    bind_claim("TREE_ID", "user_id", true);
    result = conduit_enforce_claim_params(&g_conn, claims, NULL, 3);
    TEST_ASSERT_EQUAL(CONDUIT_CLAIM_MISSING, result.status);
    TEST_ASSERT_EQUAL_STRING("TREE_ID", result.failed_name);
    free_jwt_claims(claims);
}

static void test_zero_claim_absent_is_missing(void) {
    jwt_claims_t *claims = make_claims(0, "Acuranzo", NULL);
    conduit_claim_result_t result;
    TEST_ASSERT_NOT_NULL(claims);
    bind_claim("ACCOUNT_ID", "user_id", true);
    result = conduit_enforce_claim_params(&g_conn, claims, NULL, 3);
    TEST_ASSERT_EQUAL(CONDUIT_CLAIM_MISSING, result.status);
    free_jwt_claims(claims);
}

static void test_optional_absent_ok(void) {
    jwt_claims_t *claims = make_claims(7, "Acuranzo", NULL);
    conduit_claim_result_t result;
    TEST_ASSERT_NOT_NULL(claims);
    bind_claim("TREE_ID", "session.tree_id", false);
    result = conduit_enforce_claim_params(&g_conn, claims, NULL, 3);
    TEST_ASSERT_EQUAL(CONDUIT_CLAIM_OK, result.status);
    free_jwt_claims(claims);
}

static void test_wrong_type_group(void) {
    jwt_claims_t *claims = make_claims(7, "Acuranzo", NULL);
    TypedParameter *param = make_param("ACCOUNT_ID", PARAM_TYPE_STRING, false, 0);
    ParameterList *list = make_list(param, NULL);
    conduit_claim_result_t result;
    TEST_ASSERT_NOT_NULL(claims);
    TEST_ASSERT_NOT_NULL(list);
    bind_claim("ACCOUNT_ID", "user_id", false);
    result = conduit_enforce_claim_params(&g_conn, claims, list, 3);
    TEST_ASSERT_EQUAL(CONDUIT_CLAIM_MISMATCH, result.status);
    free_jwt_claims(claims);
    free_parameter_list(list);
}

static void test_duplicate_group(void) {
    jwt_claims_t *claims = make_claims(7, "Acuranzo", NULL);
    TypedParameter *first = make_param("ACCOUNT_ID", PARAM_TYPE_INTEGER, false, 7);
    TypedParameter *second = make_param("ACCOUNT_ID", PARAM_TYPE_STRING, false, 0);
    ParameterList *list = make_list(first, second);
    conduit_claim_result_t result;
    TEST_ASSERT_NOT_NULL(claims);
    TEST_ASSERT_NOT_NULL(list);
    bind_claim("ACCOUNT_ID", "user_id", true);
    result = conduit_enforce_claim_params(&g_conn, claims, list, 3);
    TEST_ASSERT_EQUAL(CONDUIT_CLAIM_MISMATCH, result.status);
    free_jwt_claims(claims);
    free_parameter_list(list);
}

static void test_null_parameter(void) {
    jwt_claims_t *claims = make_claims(7, "Acuranzo", NULL);
    TypedParameter *param = make_param("ACCOUNT_ID", PARAM_TYPE_INTEGER, true, 7);
    ParameterList *list = make_list(param, NULL);
    conduit_claim_result_t result;
    TEST_ASSERT_NOT_NULL(claims);
    TEST_ASSERT_NOT_NULL(list);
    bind_claim("ACCOUNT_ID", "user_id", true);
    result = conduit_enforce_claim_params(&g_conn, claims, list, 3);
    TEST_ASSERT_EQUAL(CONDUIT_CLAIM_MISMATCH, result.status);
    free_jwt_claims(claims);
    free_parameter_list(list);
}

static void test_missing_claim(void) {
    json_t *session = json_object();
    jwt_claims_t *claims;
    TypedParameter *param;
    ParameterList *list;
    conduit_claim_result_t result;
    TEST_ASSERT_NOT_NULL(session);
    claims = make_claims(7, "Acuranzo", session);
    param = make_param("TREE_ID", PARAM_TYPE_INTEGER, false, 42);
    list = make_list(param, NULL);
    TEST_ASSERT_NOT_NULL(claims);
    TEST_ASSERT_NOT_NULL(list);
    bind_claim("TREE_ID", "session.tree_id", false);
    result = conduit_enforce_claim_params(&g_conn, claims, list, 3);
    TEST_ASSERT_EQUAL(CONDUIT_CLAIM_MISMATCH, result.status);
    free_jwt_claims(claims);
    free_parameter_list(list);
}

static void test_zero_claim_present(void) {
    jwt_claims_t *claims = make_claims(0, "Acuranzo", NULL);
    TypedParameter *param = make_param("ACCOUNT_ID", PARAM_TYPE_INTEGER, false, 0);
    ParameterList *list = make_list(param, NULL);
    conduit_claim_result_t result;
    TEST_ASSERT_NOT_NULL(claims);
    TEST_ASSERT_NOT_NULL(list);
    bind_claim("ACCOUNT_ID", "user_id", true);
    result = conduit_enforce_claim_params(&g_conn, claims, list, 3);
    TEST_ASSERT_EQUAL(CONDUIT_CLAIM_MISMATCH, result.status);
    free_jwt_claims(claims);
    free_parameter_list(list);
}

static void test_non_integer_claim(void) {
    json_t *session = json_object();
    jwt_claims_t *claims;
    TypedParameter *param;
    ParameterList *list;
    conduit_claim_result_t result;
    TEST_ASSERT_NOT_NULL(session);
    json_object_set_new(session, "tree_id", json_string("42"));
    claims = make_claims(7, "Acuranzo", session);
    param = make_param("TREE_ID", PARAM_TYPE_INTEGER, false, 42);
    list = make_list(param, NULL);
    TEST_ASSERT_NOT_NULL(claims);
    TEST_ASSERT_NOT_NULL(list);
    bind_claim("TREE_ID", "session.tree_id", false);
    result = conduit_enforce_claim_params(&g_conn, claims, list, 3);
    TEST_ASSERT_EQUAL(CONDUIT_CLAIM_MISMATCH, result.status);
    free_jwt_claims(claims);
    free_parameter_list(list);
}

static void test_null_claim_json(void) {
    json_t *session = json_object();
    jwt_claims_t *claims;
    TypedParameter *param;
    ParameterList *list;
    conduit_claim_result_t result;
    TEST_ASSERT_NOT_NULL(session);
    json_object_set_new(session, "tree_id", json_null());
    claims = make_claims(7, "Acuranzo", session);
    param = make_param("TREE_ID", PARAM_TYPE_INTEGER, false, 42);
    list = make_list(param, NULL);
    TEST_ASSERT_NOT_NULL(claims);
    TEST_ASSERT_NOT_NULL(list);
    bind_claim("TREE_ID", "session.tree_id", false);
    result = conduit_enforce_claim_params(&g_conn, claims, list, 3);
    TEST_ASSERT_EQUAL(CONDUIT_CLAIM_MISMATCH, result.status);
    free_jwt_claims(claims);
    free_parameter_list(list);
}

static void test_real_claim(void) {
    json_t *session = json_object();
    jwt_claims_t *claims;
    TypedParameter *param;
    ParameterList *list;
    conduit_claim_result_t result;
    TEST_ASSERT_NOT_NULL(session);
    json_object_set_new(session, "tree_id", json_real(42.0));
    claims = make_claims(7, "Acuranzo", session);
    param = make_param("TREE_ID", PARAM_TYPE_INTEGER, false, 42);
    list = make_list(param, NULL);
    TEST_ASSERT_NOT_NULL(claims);
    TEST_ASSERT_NOT_NULL(list);
    bind_claim("TREE_ID", "session.tree_id", false);
    result = conduit_enforce_claim_params(&g_conn, claims, list, 3);
    TEST_ASSERT_EQUAL(CONDUIT_CLAIM_MISMATCH, result.status);
    free_jwt_claims(claims);
    free_parameter_list(list);
}

static void test_missing_and_mismatch_prefers_mismatch(void) {
    jwt_claims_t *claims = make_claims(7, "Acuranzo", NULL);
    TypedParameter *param = make_param("ACCOUNT_ID", PARAM_TYPE_INTEGER, false, 8);
    ParameterList *list = make_list(param, NULL);
    conduit_claim_result_t result;
    TEST_ASSERT_NOT_NULL(claims);
    TEST_ASSERT_NOT_NULL(list);
    bind_claim("TREE_ID", "session.tree_id", true);
    bind_claim("ACCOUNT_ID", "user_id", true);
    result = conduit_enforce_claim_params(&g_conn, claims, list, 3);
    TEST_ASSERT_EQUAL(CONDUIT_CLAIM_MISMATCH, result.status);
    TEST_ASSERT_EQUAL_STRING("ACCOUNT_ID", result.failed_name);
    free_jwt_claims(claims);
    free_parameter_list(list);
}

static void test_cross_database(void) {
    jwt_claims_t *claims = make_claims(7, "Other", NULL);
    conduit_claim_result_t result;
    TEST_ASSERT_NOT_NULL(claims);
    bind_claim("ACCOUNT_ID", "user_id", true);
    result = conduit_enforce_claim_params(&g_conn, claims, NULL, 3);
    TEST_ASSERT_EQUAL(CONDUIT_CLAIM_MISMATCH, result.status);
    TEST_ASSERT_EQUAL_STRING("(database)", result.failed_name);
    TEST_ASSERT_TRUE(mock_logging_message_contains("parameter=(database)"));
    free_jwt_claims(claims);
}

static void test_null_claims_when_configured(void) {
    conduit_claim_result_t result;
    bind_claim("ACCOUNT_ID", "user_id", true);
    result = conduit_enforce_claim_params(&g_conn, NULL, NULL, 3);
    TEST_ASSERT_EQUAL(CONDUIT_CLAIM_MISMATCH, result.status);
}

static void test_unmapped_ignored(void) {
    jwt_claims_t *claims = make_claims(7, "Acuranzo", NULL);
    TypedParameter *mapped = make_param("ACCOUNT_ID", PARAM_TYPE_INTEGER, false, 7);
    TypedParameter *extra = make_param("NOTE", PARAM_TYPE_STRING, false, 0);
    ParameterList *list = make_list(mapped, extra);
    conduit_claim_result_t result;
    TEST_ASSERT_NOT_NULL(claims);
    TEST_ASSERT_NOT_NULL(list);
    bind_claim("ACCOUNT_ID", "user_id", true);
    result = conduit_enforce_claim_params(&g_conn, claims, list, 3);
    TEST_ASSERT_EQUAL(CONDUIT_CLAIM_OK, result.status);
    free_jwt_claims(claims);
    free_parameter_list(list);
}

static void test_log_omits_values(void) {
    json_t *session = json_object();
    jwt_claims_t *claims;
    TypedParameter *param;
    ParameterList *list;
    TEST_ASSERT_NOT_NULL(session);
    json_object_set_new(session, "tree_id", json_integer(42));
    claims = make_claims(7, "Acuranzo", session);
    param = make_param("TREE_ID", PARAM_TYPE_INTEGER, false, 99);
    list = make_list(param, NULL);
    TEST_ASSERT_NOT_NULL(claims);
    TEST_ASSERT_NOT_NULL(list);
    bind_claim("TREE_ID", "session.tree_id", true);
    (void)conduit_enforce_claim_params(&g_conn, claims, list, 3);
    TEST_ASSERT_EQUAL(LOG_LEVEL_ALERT, mock_logging_get_last_priority());
    TEST_ASSERT_EQUAL_STRING("Auth", mock_logging_get_last_subsystem());
    TEST_ASSERT_TRUE(mock_logging_message_contains("parameter=TREE_ID"));
    TEST_ASSERT_TRUE(mock_logging_message_contains("user_id=7"));
    TEST_ASSERT_FALSE(mock_logging_message_contains("99"));
    TEST_ASSERT_FALSE(mock_logging_message_contains("42"));
    free_jwt_claims(claims);
    free_parameter_list(list);
}

static void test_batch_off_proceeds(void) {
    json_t *queries = json_array();
    json_t *item = query_item(9, int_params("TREE_ID", 1));
    conduit_claim_batch_t batch;
    TEST_ASSERT_NOT_NULL(queries);
    TEST_ASSERT_NOT_NULL(item);
    TEST_ASSERT_EQUAL(0, json_array_append_new(queries, item));
    batch = conduit_claim_batch_check(&g_conn, NULL, queries);
    TEST_ASSERT_EQUAL(CONDUIT_CLAIM_BATCH_PROCEED, batch.kind);
    TEST_ASSERT_NULL(batch.results);
    json_decref(queries);
}

static void test_batch_match_proceeds(void) {
    json_t *session = json_object();
    jwt_claims_t *claims;
    json_t *queries = json_array();
    json_t *item;
    conduit_claim_batch_t batch;
    TEST_ASSERT_NOT_NULL(session);
    json_object_set_new(session, "tree_id", json_integer(42));
    claims = make_claims(7, "Acuranzo", session);
    item = query_item(9, int_params("TREE_ID", 42));
    TEST_ASSERT_NOT_NULL(claims);
    TEST_ASSERT_NOT_NULL(queries);
    TEST_ASSERT_NOT_NULL(item);
    TEST_ASSERT_EQUAL(0, json_array_append_new(queries, item));
    bind_claim("TREE_ID", "session.tree_id", true);
    batch = conduit_claim_batch_check(&g_conn, claims, queries);
    TEST_ASSERT_EQUAL(CONDUIT_CLAIM_BATCH_PROCEED, batch.kind);
    free_jwt_claims(claims);
    json_decref(queries);
}

static void test_batch_missing_is_400(void) {
    jwt_claims_t *claims = make_claims(7, "Acuranzo", NULL);
    json_t *queries = json_array();
    json_t *item = query_item(9, json_object());
    json_t *row;
    json_t *error;
    conduit_claim_batch_t batch;
    TEST_ASSERT_NOT_NULL(claims);
    TEST_ASSERT_NOT_NULL(queries);
    TEST_ASSERT_NOT_NULL(item);
    TEST_ASSERT_EQUAL(0, json_array_append_new(queries, item));
    bind_claim("TREE_ID", "user_id", true);
    batch = conduit_claim_batch_check(&g_conn, claims, queries);
    TEST_ASSERT_EQUAL(CONDUIT_CLAIM_BATCH_REFUSE, batch.kind);
    TEST_ASSERT_EQUAL(MHD_HTTP_BAD_REQUEST, batch.http_status);
    row = json_array_get(batch.results, 0);
    error = json_object_get(row, "error");
    TEST_ASSERT_TRUE(json_is_string(error));
    TEST_ASSERT_EQUAL_STRING("Missing required authenticated parameter: TREE_ID", json_string_value(error));
    TEST_ASSERT_EQUAL_STRING(CONDUIT_CLAIM_MISSING_CODE, json_string_value(json_object_get(row, "code")));
    json_decref(batch.results);
    free_jwt_claims(claims);
    json_decref(queries);
}

static void test_batch_mismatch_skips_sibling(void) {
    jwt_claims_t *claims = make_claims(7, "Acuranzo", NULL);
    json_t *queries = json_array();
    json_t *bad = query_item(1, int_params("ACCOUNT_ID", 8));
    json_t *good = query_item(2, int_params("ACCOUNT_ID", 7));
    json_t *row;
    conduit_claim_batch_t batch;
    TEST_ASSERT_NOT_NULL(claims);
    TEST_ASSERT_NOT_NULL(queries);
    TEST_ASSERT_NOT_NULL(bad);
    TEST_ASSERT_NOT_NULL(good);
    TEST_ASSERT_EQUAL(0, json_array_append_new(queries, bad));
    TEST_ASSERT_EQUAL(0, json_array_append_new(queries, good));
    bind_claim("ACCOUNT_ID", "user_id", true);
    batch = conduit_claim_batch_check(&g_conn, claims, queries);
    TEST_ASSERT_EQUAL(MHD_HTTP_FORBIDDEN, batch.http_status);
    row = json_array_get(batch.results, 0);
    TEST_ASSERT_EQUAL_STRING(CONDUIT_CLAIM_MISMATCH_CODE, json_string_value(json_object_get(row, "code")));
    row = json_array_get(batch.results, 1);
    TEST_ASSERT_EQUAL_STRING(CONDUIT_CLAIM_BATCH_SKIPPED_ERROR, json_string_value(json_object_get(row, "error")));
    TEST_ASSERT_NULL(json_object_get(row, "code"));
    json_decref(batch.results);
    free_jwt_claims(claims);
    json_decref(queries);
}

static void test_batch_mixed_prefers_403(void) {
    jwt_claims_t *claims = make_claims(7, "Acuranzo", NULL);
    json_t *queries = json_array();
    json_t *missing = query_item(1, json_object());
    json_t *bad = query_item(2, int_params("ACCOUNT_ID", 8));
    conduit_claim_batch_t batch;
    TEST_ASSERT_NOT_NULL(claims);
    TEST_ASSERT_NOT_NULL(queries);
    TEST_ASSERT_NOT_NULL(missing);
    TEST_ASSERT_NOT_NULL(bad);
    TEST_ASSERT_EQUAL(0, json_array_append_new(queries, missing));
    TEST_ASSERT_EQUAL(0, json_array_append_new(queries, bad));
    bind_claim("TREE_ID", "session.tree_id", true);
    bind_claim("ACCOUNT_ID", "user_id", true);
    batch = conduit_claim_batch_check(&g_conn, claims, queries);
    TEST_ASSERT_EQUAL(MHD_HTTP_FORBIDDEN, batch.http_status);
    TEST_ASSERT_EQUAL_STRING(CONDUIT_CLAIM_MISSING_CODE,
        json_string_value(json_object_get(json_array_get(batch.results, 0), "code")));
    TEST_ASSERT_EQUAL_STRING(CONDUIT_CLAIM_MISMATCH_CODE,
        json_string_value(json_object_get(json_array_get(batch.results, 1), "code")));
    json_decref(batch.results);
    free_jwt_claims(claims);
    json_decref(queries);
}

static void test_batch_cross_database_logs_once(void) {
    jwt_claims_t *claims = make_claims(7, "Other", NULL);
    json_t *queries = json_array();
    json_t *item = query_item(4, int_params("ACCOUNT_ID", 7));
    conduit_claim_batch_t batch;
    TEST_ASSERT_NOT_NULL(claims);
    TEST_ASSERT_NOT_NULL(queries);
    TEST_ASSERT_NOT_NULL(item);
    TEST_ASSERT_EQUAL(0, json_array_append_new(queries, item));
    bind_claim("ACCOUNT_ID", "user_id", true);
    batch = conduit_claim_batch_check(&g_conn, claims, queries);
    TEST_ASSERT_EQUAL(MHD_HTTP_FORBIDDEN, batch.http_status);
    TEST_ASSERT_EQUAL(1, mock_logging_get_call_count());
    TEST_ASSERT_TRUE(mock_logging_message_contains("parameter=(database)"));
    TEST_ASSERT_EQUAL_STRING(CONDUIT_CLAIM_MISMATCH_CODE,
        json_string_value(json_object_get(json_array_get(batch.results, 0), "code")));
    json_decref(batch.results);
    free_jwt_claims(claims);
    json_decref(queries);
}

static void test_batch_non_object_required_is_missing(void) {
    jwt_claims_t *claims = make_claims(7, "Acuranzo", NULL);
    json_t *queries = json_array();
    conduit_claim_batch_t batch;
    TEST_ASSERT_NOT_NULL(claims);
    TEST_ASSERT_NOT_NULL(queries);
    TEST_ASSERT_EQUAL(0, json_array_append_new(queries, json_integer(1)));
    bind_claim("TREE_ID", "user_id", true);
    batch = conduit_claim_batch_check(&g_conn, claims, queries);
    TEST_ASSERT_EQUAL(MHD_HTTP_BAD_REQUEST, batch.http_status);
    TEST_ASSERT_EQUAL_STRING(CONDUIT_CLAIM_MISSING_CODE,
        json_string_value(json_object_get(json_array_get(batch.results, 0), "code")));
    json_decref(batch.results);
    free_jwt_claims(claims);
    json_decref(queries);
}

static void test_batch_bad_params_is_mismatch(void) {
    jwt_claims_t *claims = make_claims(7, "Acuranzo", NULL);
    json_t *queries = json_array();
    json_t *item = query_item(6, NULL);
    conduit_claim_batch_t batch;
    TEST_ASSERT_NOT_NULL(claims);
    TEST_ASSERT_NOT_NULL(queries);
    TEST_ASSERT_NOT_NULL(item);
    json_object_set_new(item, "params", json_string("nope"));
    TEST_ASSERT_EQUAL(0, json_array_append_new(queries, item));
    bind_claim("ACCOUNT_ID", "user_id", false);
    batch = conduit_claim_batch_check(&g_conn, claims, queries);
    TEST_ASSERT_EQUAL(MHD_HTTP_FORBIDDEN, batch.http_status);
    TEST_ASSERT_TRUE(mock_logging_message_contains("parameter=(params)"));
    json_decref(batch.results);
    free_jwt_claims(claims);
    json_decref(queries);
}

static void test_send_missing_body(void) {
    conduit_claim_result_t claim;
    json_t *body;
    json_t *error;
    json_t *code;
    memset(&claim, 0, sizeof(claim));
    claim.status = CONDUIT_CLAIM_MISSING;
    claim.failed_name = "TREE_ID";
    mock_api_utils_set_capture_mode(true);
    TEST_ASSERT_EQUAL(MHD_YES, conduit_send_claim_failure(
        (struct MHD_Connection *)&g_fake_connection, &claim));
    TEST_ASSERT_EQUAL(MHD_HTTP_BAD_REQUEST, mock_api_utils_get_captured_status());
    body = mock_api_utils_get_captured_response();
    TEST_ASSERT_NOT_NULL(body);
    TEST_ASSERT_NULL(json_object_get(body, "success"));
    error = json_object_get(body, "error");
    code = json_object_get(body, "code");
    TEST_ASSERT_TRUE(json_is_string(error));
    TEST_ASSERT_TRUE(json_is_string(code));
    TEST_ASSERT_EQUAL_STRING("Missing required authenticated parameter: TREE_ID", json_string_value(error));
    TEST_ASSERT_EQUAL_STRING(CONDUIT_CLAIM_MISSING_CODE, json_string_value(code));
}

static void test_send_mismatch_body(void) {
    conduit_claim_result_t claim;
    json_t *body;
    json_t *error;
    memset(&claim, 0, sizeof(claim));
    claim.status = CONDUIT_CLAIM_MISMATCH;
    claim.failed_name = "TREE_ID";
    mock_api_utils_set_capture_mode(true);
    TEST_ASSERT_EQUAL(MHD_YES, conduit_send_claim_failure(
        (struct MHD_Connection *)&g_fake_connection, &claim));
    TEST_ASSERT_EQUAL(MHD_HTTP_FORBIDDEN, mock_api_utils_get_captured_status());
    body = mock_api_utils_get_captured_response();
    TEST_ASSERT_NOT_NULL(body);
    TEST_ASSERT_NULL(json_object_get(body, "success"));
    error = json_object_get(body, "error");
    TEST_ASSERT_TRUE(json_is_string(error));
    TEST_ASSERT_EQUAL_STRING(CONDUIT_CLAIM_MISMATCH_ERROR, json_string_value(error));
    TEST_ASSERT_EQUAL_STRING(CONDUIT_CLAIM_MISMATCH_CODE, json_string_value(json_object_get(body, "code")));
}

int main(void) {
    UNITY_BEGIN();
    RUN_TEST(test_off_when_connection_null);
    RUN_TEST(test_off_when_unconfigured);
    RUN_TEST(test_match_user_id);
    RUN_TEST(test_match_session_key);
    RUN_TEST(test_match_negative);
    RUN_TEST(test_mismatch_value);
    RUN_TEST(test_missing_required);
    RUN_TEST(test_zero_claim_absent_is_missing);
    RUN_TEST(test_optional_absent_ok);
    RUN_TEST(test_wrong_type_group);
    RUN_TEST(test_duplicate_group);
    RUN_TEST(test_null_parameter);
    RUN_TEST(test_missing_claim);
    RUN_TEST(test_zero_claim_present);
    RUN_TEST(test_non_integer_claim);
    RUN_TEST(test_null_claim_json);
    RUN_TEST(test_real_claim);
    RUN_TEST(test_missing_and_mismatch_prefers_mismatch);
    RUN_TEST(test_cross_database);
    RUN_TEST(test_null_claims_when_configured);
    RUN_TEST(test_unmapped_ignored);
    RUN_TEST(test_log_omits_values);
    RUN_TEST(test_batch_off_proceeds);
    RUN_TEST(test_batch_match_proceeds);
    RUN_TEST(test_batch_missing_is_400);
    RUN_TEST(test_batch_mismatch_skips_sibling);
    RUN_TEST(test_batch_mixed_prefers_403);
    RUN_TEST(test_batch_cross_database_logs_once);
    RUN_TEST(test_batch_non_object_required_is_missing);
    RUN_TEST(test_batch_bad_params_is_mismatch);
    RUN_TEST(test_send_missing_body);
    RUN_TEST(test_send_mismatch_body);
    return UNITY_END();
}
