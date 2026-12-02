/*
 * Unity tests for the password-change and OIDC account handlers.
 *
 * The shared Unity objects call the real symbol names. This executable
 * wraps those calls so each branch can run without a database.
 */

#include <src/hydrogen.h>
#include <unity.h>

#include <src/api/api_utils.h>
#include <src/api/auth/password/password.h>
#include <src/config/config_oidc_rp.h>

#include <string.h>

extern int mock_asprintf_should_fail;
extern int mock_asprintf_call_count;

void test_password_helpers(void);
void test_password_buffer_and_jwt_gates(void);
void test_password_body_and_account_gates(void);
void test_password_verify_and_store(void);
void test_oidc_account_gates(void);
void test_oidc_account_url_ready(void);
void test_oidc_url_asprintf_failure(void);

static int g_conn_slot;
static struct MHD_Connection *g_connection;
static ApiBufferResult g_buffer_result = API_BUFFER_COMPLETE;
static int g_jwt_mode = 1;
static int g_parse_mode = 1;
static int g_verify_code = 1;
static int g_hash_ok = 1;
static int g_query_mode = 1;
static int g_provider_mode = 1;
static unsigned int g_status = 0;
static char g_error[64];
static int g_sends = 0;
static int g_url_null = 0;
static char g_url[160];
static AppConfig *g_saved_config = NULL;
static AppConfig g_config;
static OIDCRPProviderConfig g_provider;

static void reset_capture(void);
static jwt_claims_t *make_claims(int user_id, const char *database, const char *provider);

ApiBufferResult __wrap_api_buffer_post_data(const char *method, const char *upload_data,
                                            size_t *upload_data_size, void **con_cls,
                                            ApiPostBuffer **buffer_out);
void __wrap_api_free_post_buffer(void **con_cls);
json_t *__wrap_api_parse_json_body(ApiPostBuffer *buffer);
enum MHD_Result __wrap_api_send_error_and_cleanup(struct MHD_Connection *connection, void **con_cls,
                                                  const char *error_message, unsigned int http_status);
enum MHD_Result __wrap_api_send_json_response(struct MHD_Connection *connection, json_t *json_obj,
                                              unsigned int status_code);
char *__wrap_compute_password_hash(const char *password, int account_id);
QueryResult *__wrap_execute_auth_query(int query_ref, const char *database, json_t *params);
void __wrap_free_jwt_validation_result(jwt_validation_result_t *result);
void __wrap_free_query_result(QueryResult *result);
const OIDCRPProviderConfig *__wrap_oidc_rp_find_provider(const char *name);
enum MHD_Result __wrap_validate_jwt_from_header(struct MHD_Connection *connection,
                                                jwt_validation_result_t **jwt_result);
int __wrap_verify_password_and_status_code(const char *password, int account_id,
                                           const char *database, account_info_t *account);

static void reset_capture(void) {
    g_status = 0;
    g_error[0] = '\0';
    g_sends = 0;
    g_url_null = 0;
    g_url[0] = '\0';
    g_buffer_result = API_BUFFER_COMPLETE;
    g_jwt_mode = 1;
    g_parse_mode = 1;
    g_verify_code = 1;
    g_hash_ok = 1;
    g_query_mode = 1;
    g_provider_mode = 1;
}

static jwt_claims_t *make_claims(int user_id, const char *database, const char *provider) {
    jwt_claims_t *claims = calloc(1, sizeof(*claims));
    if (!claims) return NULL;
    claims->user_id = user_id;
    if (database) claims->database = strdup(database);
    if (provider) claims->idp_provider = strdup(provider);
    return claims;
}

ApiBufferResult __wrap_api_buffer_post_data(const char *method, const char *upload_data,
                                            size_t *upload_data_size, void **con_cls,
                                            ApiPostBuffer **buffer_out) {
    (void)method; (void)upload_data; (void)upload_data_size; (void)con_cls;
    if (buffer_out) *buffer_out = NULL;
    return g_buffer_result;
}

void __wrap_api_free_post_buffer(void **con_cls) {
    (void)con_cls;
}

json_t *__wrap_api_parse_json_body(ApiPostBuffer *buffer) {
    (void)buffer;
    if (g_parse_mode == 0) return NULL;
    if (g_parse_mode == 2) {
        json_t *body = json_object();
        json_object_set_new(body, "current_password", json_string("old-password"));
        json_object_set_new(body, "new_password", json_string("short"));
        return body;
    }
    json_t *body = json_object();
    json_object_set_new(body, "current_password", json_string("old-password"));
    json_object_set_new(body, "new_password", json_string("new-password"));
    return body;
}

enum MHD_Result __wrap_api_send_error_and_cleanup(struct MHD_Connection *connection, void **con_cls,
                                                  const char *error_message, unsigned int http_status) {
    (void)connection; (void)con_cls;
    g_sends++;
    g_status = http_status;
    snprintf(g_error, sizeof(g_error), "%s", error_message ? error_message : "");
    return MHD_YES;
}

enum MHD_Result __wrap_api_send_json_response(struct MHD_Connection *connection, json_t *json_obj,
                                              unsigned int status_code) {
    (void)connection;
    g_sends++;
    g_status = status_code;
    g_error[0] = '\0';
    g_url[0] = '\0';
    g_url_null = 0;
    if (json_obj) {
        const char *error = json_string_value(json_object_get(json_obj, "error"));
        json_t *url = json_object_get(json_obj, "url");
        if (error) snprintf(g_error, sizeof(g_error), "%s", error);
        if (url && json_is_null(url)) g_url_null = 1;
        if (url && json_is_string(url) && json_string_value(url)) {
            snprintf(g_url, sizeof(g_url), "%s", json_string_value(url));
        }
        json_decref(json_obj);
    }
    return MHD_YES;
}

char *__wrap_compute_password_hash(const char *password, int account_id) {
    (void)password; (void)account_id;
    if (!g_hash_ok) return NULL;
    return strdup("hashed");
}

QueryResult *__wrap_execute_auth_query(int query_ref, const char *database, json_t *params) {
    QueryResult *result;
    (void)database; (void)params;
    if (query_ref != 52 || g_query_mode < 0) return NULL;
    if (g_query_mode == 0) {
        result = calloc(1, sizeof(*result));
        if (result) result->success = false;
        return result;
    }
    result = calloc(1, sizeof(*result));
    if (result) result->success = true;
    return result;
}

void __wrap_free_jwt_validation_result(jwt_validation_result_t *result) {
    if (!result || !result->claims) return;
    free(result->claims->database);
    free(result->claims->idp_provider);
    free(result->claims->username);
    free(result->claims);
    result->claims = NULL;
}

void __wrap_free_query_result(QueryResult *result) {
    if (!result) return;
    free(result->data_json);
    free(result->error_message);
    free(result);
}

const OIDCRPProviderConfig *__wrap_oidc_rp_find_provider(const char *name) {
    (void)name;
    if (g_provider_mode == 0) return NULL;
    memset(&g_provider, 0, sizeof(g_provider));
    g_provider.name = (char *)"500passwords";
    if (g_provider_mode == 1) {
        g_provider.label = (char *)"500 Passwords";
        g_provider.issuer = (char *)"https://idp.example/realms/demo/";
    } else if (g_provider_mode == 2) {
        g_provider.label = (char *)"";
        g_provider.issuer = (char *)"https://idp.example/realms/demo";
    } else {
        g_provider.label = (char *)"500 Passwords";
        g_provider.issuer = (char *)"not-a-url";
    }
    return &g_provider;
}

enum MHD_Result __wrap_validate_jwt_from_header(struct MHD_Connection *connection,
                                                jwt_validation_result_t **jwt_result) {
    jwt_validation_result_t *result;
    (void)connection;
    if (g_jwt_mode == 0) return MHD_NO;
    result = calloc(1, sizeof(*result));
    if (!result) return MHD_NO;
    result->valid = true;
    if (g_jwt_mode == 1) result->claims = make_claims(7, "Acuranzo", NULL);
    if (g_jwt_mode == 2) result->claims = NULL;
    if (g_jwt_mode == 3) result->claims = make_claims(0, "", NULL);
    if (g_jwt_mode == 4) result->claims = make_claims(7, "Acuranzo", "500passwords");
    if (g_jwt_mode == 5) result->claims = make_claims(7, "Acuranzo", "");
    *jwt_result = result;
    return MHD_YES;
}

int __wrap_verify_password_and_status_code(const char *password, int account_id,
                                           const char *database, account_info_t *account) {
    (void)password; (void)account_id; (void)database;
    if (account) account->username = strdup("ada");
    return g_verify_code;
}

void setUp(void) {
    reset_capture();
    g_connection = (struct MHD_Connection *)&g_conn_slot;
    g_saved_config = app_config;
    memset(&g_config, 0, sizeof(g_config));
    app_config = &g_config;
    mock_asprintf_should_fail = 0;
    mock_asprintf_call_count = 0;
}

void tearDown(void) {
    app_config = g_saved_config;
    mock_asprintf_should_fail = 0;
    mock_asprintf_call_count = 0;
}

void test_password_helpers(void) {
    json_t *body = password_error_body(NULL, NULL);
    jwt_validation_result_t *jwt = calloc(1, sizeof(*jwt));
    TEST_ASSERT_EQUAL_STRING("error", json_string_value(json_object_get(body, "error")));
    TEST_ASSERT_EQUAL_STRING("", json_string_value(json_object_get(body, "message")));
    password_release(NULL, body);
    TEST_ASSERT_NOT_NULL(jwt);
    if (!jwt) return;
    jwt->claims = make_claims(1, "Acuranzo", NULL);
    password_release(jwt, NULL);
    TEST_ASSERT_EQUAL(MHD_YES, password_send(g_connection, NULL, NULL, password_error_body("x", "y"), 418));
    TEST_ASSERT_EQUAL_UINT(418, g_status);
    TEST_ASSERT_EQUAL_STRING("x", g_error);
}

void test_password_buffer_and_jwt_gates(void) {
    size_t upload = 0;
    void *cls = NULL;
    g_buffer_result = API_BUFFER_CONTINUE;
    TEST_ASSERT_EQUAL(MHD_YES, handle_post_auth_password(g_connection, "/api/auth/password", "POST", "HTTP/1.1", "", &upload, &cls));
    TEST_ASSERT_EQUAL_INT(0, g_sends);

    g_buffer_result = API_BUFFER_ERROR;
    TEST_ASSERT_EQUAL(MHD_YES, handle_post_auth_password(g_connection, NULL, "POST", NULL, NULL, &upload, &cls));
    TEST_ASSERT_EQUAL_UINT(MHD_HTTP_INTERNAL_SERVER_ERROR, g_status);

    g_buffer_result = API_BUFFER_METHOD_ERROR;
    TEST_ASSERT_EQUAL(MHD_YES, handle_post_auth_password(g_connection, NULL, "GET", NULL, NULL, &upload, &cls));
    TEST_ASSERT_EQUAL_UINT(MHD_HTTP_METHOD_NOT_ALLOWED, g_status);

    g_buffer_result = API_BUFFER_COMPLETE;
    g_jwt_mode = 0;
    TEST_ASSERT_EQUAL(MHD_YES, handle_post_auth_password(g_connection, NULL, "POST", NULL, NULL, &upload, &cls));
    TEST_ASSERT_EQUAL_INT(2, g_sends);
}

void test_password_body_and_account_gates(void) {
    size_t upload = 0;
    void *cls = NULL;
    g_parse_mode = 0;
    TEST_ASSERT_EQUAL(MHD_YES, handle_post_auth_password(g_connection, NULL, "POST", NULL, NULL, &upload, &cls));
    TEST_ASSERT_EQUAL_STRING("invalid_json", g_error);
    TEST_ASSERT_EQUAL_UINT(MHD_HTTP_BAD_REQUEST, g_status);

    g_parse_mode = 2;
    TEST_ASSERT_EQUAL(MHD_YES, handle_post_auth_password(g_connection, NULL, "POST", NULL, NULL, &upload, &cls));
    TEST_ASSERT_EQUAL_STRING("invalid_password", g_error);

    g_parse_mode = 1;
    g_jwt_mode = 2;
    TEST_ASSERT_EQUAL(MHD_YES, handle_post_auth_password(g_connection, NULL, "POST", NULL, NULL, &upload, &cls));
    TEST_ASSERT_EQUAL_STRING("invalid_account", g_error);

    g_jwt_mode = 3;
    TEST_ASSERT_EQUAL(MHD_YES, handle_post_auth_password(g_connection, NULL, "POST", NULL, NULL, &upload, &cls));
    TEST_ASSERT_EQUAL_STRING("invalid_account", g_error);
}

void test_password_verify_and_store(void) {
    size_t upload = 0;
    void *cls = NULL;
    g_verify_code = -1;
    TEST_ASSERT_EQUAL(MHD_YES, handle_post_auth_password(g_connection, NULL, "POST", NULL, NULL, &upload, &cls));
    TEST_ASSERT_EQUAL_STRING("unavailable", g_error);
    TEST_ASSERT_EQUAL_UINT(MHD_HTTP_SERVICE_UNAVAILABLE, g_status);

    g_verify_code = 0;
    TEST_ASSERT_EQUAL(MHD_YES, handle_post_auth_password(g_connection, NULL, "POST", NULL, NULL, &upload, &cls));
    TEST_ASSERT_EQUAL_STRING("current_password", g_error);

    g_verify_code = 1;
    g_hash_ok = 0;
    TEST_ASSERT_EQUAL(MHD_YES, handle_post_auth_password(g_connection, NULL, "POST", NULL, NULL, &upload, &cls));
    TEST_ASSERT_EQUAL_STRING("unavailable", g_error);

    g_hash_ok = 1;
    g_query_mode = -1;
    TEST_ASSERT_EQUAL(MHD_YES, handle_post_auth_password(g_connection, NULL, "POST", NULL, NULL, &upload, &cls));
    TEST_ASSERT_EQUAL_STRING("store_failed", g_error);

    g_query_mode = 0;
    TEST_ASSERT_EQUAL(MHD_YES, handle_post_auth_password(g_connection, NULL, "POST", NULL, NULL, &upload, &cls));
    TEST_ASSERT_EQUAL_STRING("store_failed", g_error);

    g_query_mode = 1;
    TEST_ASSERT_EQUAL(MHD_YES, handle_post_auth_password(g_connection, NULL, "POST", NULL, NULL, &upload, &cls));
    TEST_ASSERT_EQUAL_UINT(MHD_HTTP_OK, g_status);
    TEST_ASSERT_EQUAL_STRING("", g_error);
}

void test_oidc_account_gates(void) {
    TEST_ASSERT_EQUAL(MHD_YES, handle_get_auth_oidc_account(g_connection, NULL, NULL, NULL, NULL, NULL, NULL));
    TEST_ASSERT_EQUAL_STRING("method", g_error);
    TEST_ASSERT_EQUAL_UINT(MHD_HTTP_METHOD_NOT_ALLOWED, g_status);

    TEST_ASSERT_EQUAL(MHD_YES, handle_get_auth_oidc_account(g_connection, NULL, "POST", NULL, NULL, NULL, NULL));
    TEST_ASSERT_EQUAL_STRING("method", g_error);

    g_jwt_mode = 0;
    TEST_ASSERT_EQUAL(MHD_YES, handle_get_auth_oidc_account(g_connection, NULL, "GET", NULL, NULL, NULL, NULL));

    g_jwt_mode = 1;
    TEST_ASSERT_EQUAL(MHD_YES, handle_get_auth_oidc_account(g_connection, NULL, "GET", NULL, NULL, NULL, NULL));
    TEST_ASSERT_EQUAL_INT(1, g_url_null);
    TEST_ASSERT_EQUAL_UINT(MHD_HTTP_OK, g_status);

    g_jwt_mode = 5;
    TEST_ASSERT_EQUAL(MHD_YES, handle_get_auth_oidc_account(g_connection, NULL, "GET", NULL, NULL, NULL, NULL));
    TEST_ASSERT_EQUAL_INT(1, g_url_null);

    g_jwt_mode = 2;
    TEST_ASSERT_EQUAL(MHD_YES, handle_get_auth_oidc_account(g_connection, NULL, "GET", NULL, NULL, NULL, NULL));
    TEST_ASSERT_EQUAL_INT(1, g_url_null);

    g_jwt_mode = 4;
    g_config.oidc_rp.enabled = false;
    TEST_ASSERT_EQUAL(MHD_YES, handle_get_auth_oidc_account(g_connection, NULL, "GET", NULL, NULL, NULL, NULL));
    TEST_ASSERT_EQUAL_STRING("oidc_disabled", g_error);

    app_config = NULL;
    TEST_ASSERT_EQUAL(MHD_YES, handle_get_auth_oidc_account(g_connection, NULL, "GET", NULL, NULL, NULL, NULL));
    TEST_ASSERT_EQUAL_STRING("oidc_disabled", g_error);
    app_config = &g_config;
    g_config.oidc_rp.enabled = true;

    g_provider_mode = 0;
    TEST_ASSERT_EQUAL(MHD_YES, handle_get_auth_oidc_account(g_connection, NULL, "GET", NULL, NULL, NULL, NULL));
    TEST_ASSERT_EQUAL_STRING("unknown_provider", g_error);
    TEST_ASSERT_EQUAL_UINT(MHD_HTTP_NOT_FOUND, g_status);

    g_provider_mode = 3;
    TEST_ASSERT_EQUAL(MHD_YES, handle_get_auth_oidc_account(g_connection, NULL, "GET", NULL, NULL, NULL, NULL));
    TEST_ASSERT_EQUAL_STRING("unknown_provider", g_error);
}

void test_oidc_account_url_ready(void) {
    g_jwt_mode = 4;
    g_config.oidc_rp.enabled = true;
    g_provider_mode = 1;
    TEST_ASSERT_EQUAL(MHD_YES, handle_get_auth_oidc_account(g_connection, NULL, "GET", NULL, NULL, NULL, NULL));
    TEST_ASSERT_EQUAL_UINT(MHD_HTTP_OK, g_status);
    TEST_ASSERT_EQUAL_STRING("https://idp.example/realms/demo/account/account-security/signing-in", g_url);

    g_provider_mode = 2;
    TEST_ASSERT_EQUAL(MHD_YES, handle_get_auth_oidc_account(g_connection, NULL, "GET", NULL, NULL, NULL, NULL));
    TEST_ASSERT_EQUAL_STRING("https://idp.example/realms/demo/account/account-security/signing-in", g_url);
}

void test_oidc_url_asprintf_failure(void) {
    mock_asprintf_should_fail = 1;
    mock_asprintf_call_count = 0;
    TEST_ASSERT_NULL(oidc_account_password_url("https://idp.example"));
}

int main(void) {
    UNITY_BEGIN();
    RUN_TEST(test_password_helpers);
    RUN_TEST(test_password_buffer_and_jwt_gates);
    RUN_TEST(test_password_body_and_account_gates);
    RUN_TEST(test_password_verify_and_store);
    RUN_TEST(test_oidc_account_gates);
    RUN_TEST(test_oidc_account_url_ready);
    RUN_TEST(test_oidc_url_asprintf_failure);
    return UNITY_END();
}
