/*
 * Unity tests for POST /api/auth/renew.
 *
 * The shared Unity objects call the real symbol names. This executable
 * wraps those calls so each branch can run without a database.
 */

#include <src/hydrogen.h>
#include <unity.h>

#include <src/api/api_utils.h>
#include <src/api/auth/renew/renew.h>
#include <src/api/auth/renew/renew_utils.h>

#include <stdio.h>
#include <string.h>

void test_renew_buffer_and_token(void);
void test_renew_validation_and_database(void);
void test_renew_pat_and_issue(void);
void test_renew_storage_and_success(void);

static int g_conn_slot;
static struct MHD_Connection *g_connection;
static ApiPostBuffer g_post;
static ApiBufferResult g_buffer_result;
static int g_post_size;
static char g_method_char;
static int g_token_ok;
static int g_parse_ok;
static int g_valid_mode;
static int g_db_ok;
static int g_refresh;
static int g_refresh_calls;
static int g_last_pat;
static int g_gen_ok;
static int g_gen_calls;
static int g_hash_fail_on;
static int g_hash_calls;
static int g_ip_ok;
static int g_updates;
static unsigned int g_status;
static int g_sends;
static char g_error[80];
static char g_token[64];

static void arm(void);
static enum MHD_Result renew_once(void);

ApiBufferResult __wrap_api_buffer_post_data(const char *method, const char *upload_data,
                                            size_t *upload_data_size, void **con_cls,
                                            ApiPostBuffer **buffer_out);
void __wrap_api_free_post_buffer(void **con_cls);
char *__wrap_api_get_client_ip(struct MHD_Connection *connection);
json_t *__wrap_api_parse_json_body(ApiPostBuffer *buffer);
enum MHD_Result __wrap_api_send_error_and_cleanup(struct MHD_Connection *connection, void **con_cls,
                                                  const char *error_message, unsigned int http_status);
enum MHD_Result __wrap_api_send_json_response(struct MHD_Connection *connection, json_t *json_obj,
                                              unsigned int status_code);
char *__wrap_compute_token_hash(const char *token);
json_t *__wrap_create_renew_error_response(const char *error_msg);
json_t *__wrap_create_renew_success_response(const char *new_token, time_t expires_at);
char *__wrap_extract_database_from_request_or_claims_renew(json_t *request, const jwt_claims_t *claims);
char *__wrap_extract_token_from_authorization_header(struct MHD_Connection *connection);
void __wrap_free_jwt_validation_result(jwt_validation_result_t *result);
char *__wrap_generate_new_jwt(jwt_claims_t *old_claims);
const char *__wrap_get_jwt_validation_error_message_renew(jwt_error_t error);
void __wrap_update_jwt_storage(int account_id, const char *old_jwt_hash, const char *new_jwt_hash,
                               time_t new_expires, int system_id, int app_id, const char *database,
                               const char *client_ip);
bool __wrap_validate_token_and_extract_claims(const char *token, const char *database,
                                              jwt_validation_result_t *validation_result);
int __wrap_access_token_refresh_roles(const jwt_claims_t *claims);

static void arm(void) {
    g_buffer_result = API_BUFFER_COMPLETE;
    g_post_size = 0;
    g_method_char = 'P';
    g_token_ok = 1;
    g_parse_ok = 1;
    g_valid_mode = 2;
    g_db_ok = 1;
    g_refresh = 1;
    g_refresh_calls = 0;
    g_last_pat = 0;
    g_gen_ok = 1;
    g_gen_calls = 0;
    g_hash_fail_on = 0;
    g_hash_calls = 0;
    g_ip_ok = 1;
    g_updates = 0;
    g_status = 0;
    g_sends = 0;
    g_error[0] = '\0';
    g_token[0] = '\0';
}

static enum MHD_Result renew_once(void) {
    size_t upload = 0;
    void *cls = NULL;
    return handle_post_auth_renew(g_connection, "/api/auth/renew", "POST", "HTTP/1.1",
                                  "{}", &upload, &cls);
}

ApiBufferResult __wrap_api_buffer_post_data(const char *method, const char *upload_data,
                                            size_t *upload_data_size, void **con_cls,
                                            ApiPostBuffer **buffer_out) {
    (void)method; (void)upload_data; (void)upload_data_size; (void)con_cls;
    memset(&g_post, 0, sizeof(g_post));
    g_post.http_method = g_method_char;
    g_post.data = (char *)"{}";
    g_post.size = (size_t)g_post_size;
    if (buffer_out) *buffer_out = &g_post;
    return g_buffer_result;
}

void __wrap_api_free_post_buffer(void **con_cls) {
    (void)con_cls;
}

char *__wrap_api_get_client_ip(struct MHD_Connection *connection) {
    (void)connection;
    if (!g_ip_ok) return NULL;
    return strdup("127.0.0.1");
}

json_t *__wrap_api_parse_json_body(ApiPostBuffer *buffer) {
    (void)buffer;
    if (!g_parse_ok) return NULL;
    return json_object();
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
    g_token[0] = '\0';
    if (json_obj) {
        const char *error = json_string_value(json_object_get(json_obj, "error"));
        const char *token = json_string_value(json_object_get(json_obj, "token"));
        if (error) snprintf(g_error, sizeof(g_error), "%s", error);
        if (token) snprintf(g_token, sizeof(g_token), "%s", token);
        json_decref(json_obj);
    }
    return MHD_YES;
}

char *__wrap_compute_token_hash(const char *token) {
    (void)token;
    g_hash_calls++;
    if (g_hash_fail_on == g_hash_calls) return NULL;
    return strdup("hash");
}

json_t *__wrap_create_renew_error_response(const char *error_msg) {
    json_t *body = json_object();
    json_object_set_new(body, "error", json_string(error_msg ? error_msg : ""));
    return body;
}

json_t *__wrap_create_renew_success_response(const char *new_token, time_t expires_at) {
    json_t *body = json_object();
    (void)expires_at;
    json_object_set_new(body, "token", json_string(new_token ? new_token : ""));
    return body;
}

char *__wrap_extract_database_from_request_or_claims_renew(json_t *request, const jwt_claims_t *claims) {
    (void)request; (void)claims;
    if (!g_db_ok) return NULL;
    /* renew.c does not free this pointer. */
    return (char *)"Acuranzo";
}

char *__wrap_extract_token_from_authorization_header(struct MHD_Connection *connection) {
    (void)connection;
    if (!g_token_ok) return NULL;
    return strdup("old.jwt.token");
}

void __wrap_free_jwt_validation_result(jwt_validation_result_t *result) {
    jwt_claims_t *claims;
    if (!result || !result->claims) return;
    claims = result->claims;
    free(claims->username);
    free(claims->database);
    free(claims->roles);
    free(claims);
    result->claims = NULL;
}

char *__wrap_generate_new_jwt(jwt_claims_t *old_claims) {
    (void)old_claims;
    g_gen_calls++;
    if (!g_gen_ok) return NULL;
    return strdup("new.jwt.token");
}

const char *__wrap_get_jwt_validation_error_message_renew(jwt_error_t error) {
    if (error == JWT_ERROR_UNAVAILABLE) return "unavailable";
    if (error == JWT_ERROR_EXPIRED) return "expired";
    return "invalid";
}

void __wrap_update_jwt_storage(int account_id, const char *old_jwt_hash, const char *new_jwt_hash,
                               time_t new_expires, int system_id, int app_id, const char *database,
                               const char *client_ip) {
    (void)account_id; (void)old_jwt_hash; (void)new_jwt_hash; (void)new_expires;
    (void)system_id; (void)app_id; (void)database; (void)client_ip;
    g_updates++;
}

bool __wrap_validate_token_and_extract_claims(const char *token, const char *database,
                                              jwt_validation_result_t *validation_result) {
    jwt_claims_t *claims;
    (void)token; (void)database;
    memset(validation_result, 0, sizeof(*validation_result));
    if (g_valid_mode == 0) {
        validation_result->error = JWT_ERROR_UNAVAILABLE;
        return false;
    }
    if (g_valid_mode == 1) {
        validation_result->error = JWT_ERROR_EXPIRED;
        return false;
    }
    claims = calloc(1, sizeof(*claims));
    if (!claims) return false;
    claims->user_id = 7;
    claims->system_id = 1;
    claims->app_id = 2;
    claims->database = strdup("Acuranzo");
    claims->pat_id = (g_valid_mode == 3) ? 5 : 0;
    if (g_valid_mode != 4) claims->username = strdup("ada");
    validation_result->valid = true;
    validation_result->claims = claims;
    return true;
}

int __wrap_access_token_refresh_roles(const jwt_claims_t *claims) {
    g_refresh_calls++;
    if (claims) g_last_pat = claims->pat_id;
    return g_refresh;
}

void setUp(void) {
    arm();
    g_connection = (struct MHD_Connection *)&g_conn_slot;
}

void tearDown(void) {
}

void test_renew_buffer_and_token(void) {
    arm();
    g_buffer_result = API_BUFFER_CONTINUE;
    TEST_ASSERT_EQUAL(MHD_YES, renew_once());
    TEST_ASSERT_EQUAL_INT(0, g_sends);

    arm();
    g_buffer_result = API_BUFFER_ERROR;
    TEST_ASSERT_EQUAL(MHD_YES, renew_once());
    TEST_ASSERT_EQUAL_UINT(MHD_HTTP_INTERNAL_SERVER_ERROR, g_status);
    TEST_ASSERT_EQUAL_STRING("Request processing error", g_error);

    arm();
    g_buffer_result = API_BUFFER_METHOD_ERROR;
    TEST_ASSERT_EQUAL(MHD_YES, renew_once());
    TEST_ASSERT_EQUAL_UINT(MHD_HTTP_METHOD_NOT_ALLOWED, g_status);

    arm();
    g_token_ok = 0;
    g_post_size = 2;
    TEST_ASSERT_EQUAL(MHD_YES, renew_once());
    TEST_ASSERT_EQUAL_UINT(MHD_HTTP_UNAUTHORIZED, g_status);
    TEST_ASSERT_EQUAL_STRING("Missing or invalid Authorization header", g_error);
    TEST_ASSERT_EQUAL_INT(0, g_updates);
}

void test_renew_validation_and_database(void) {
    arm();
    g_valid_mode = 0;
    g_post_size = 2;
    g_parse_ok = 0;
    TEST_ASSERT_EQUAL(MHD_YES, renew_once());
    TEST_ASSERT_EQUAL_UINT(MHD_HTTP_SERVICE_UNAVAILABLE, g_status);
    TEST_ASSERT_EQUAL_STRING("unavailable", g_error);

    arm();
    g_valid_mode = 1;
    g_method_char = 'G';
    g_post_size = 2;
    TEST_ASSERT_EQUAL(MHD_YES, renew_once());
    TEST_ASSERT_EQUAL_UINT(MHD_HTTP_UNAUTHORIZED, g_status);
    TEST_ASSERT_EQUAL_STRING("expired", g_error);

    arm();
    g_db_ok = 0;
    g_post_size = 2;
    TEST_ASSERT_EQUAL(MHD_YES, renew_once());
    TEST_ASSERT_EQUAL_UINT(MHD_HTTP_BAD_REQUEST, g_status);
    TEST_ASSERT_EQUAL_STRING("Database not specified", g_error);
    TEST_ASSERT_EQUAL_INT(0, g_gen_calls);
}

void test_renew_pat_and_issue(void) {
    arm();
    g_valid_mode = 3;
    g_refresh = 0;
    TEST_ASSERT_EQUAL(MHD_YES, renew_once());
    TEST_ASSERT_EQUAL_UINT(MHD_HTTP_UNAUTHORIZED, g_status);
    TEST_ASSERT_EQUAL_STRING("Access token is no longer valid", g_error);
    TEST_ASSERT_EQUAL_INT(1, g_refresh_calls);
    TEST_ASSERT_EQUAL_INT(5, g_last_pat);
    TEST_ASSERT_EQUAL_INT(0, g_gen_calls);

    arm();
    g_valid_mode = 3;
    g_refresh = -1;
    TEST_ASSERT_EQUAL(MHD_YES, renew_once());
    TEST_ASSERT_EQUAL_UINT(MHD_HTTP_SERVICE_UNAVAILABLE, g_status);
    TEST_ASSERT_EQUAL_STRING("Authentication is unavailable", g_error);

    arm();
    g_valid_mode = 3;
    g_refresh = 1;
    g_gen_ok = 0;
    TEST_ASSERT_EQUAL(MHD_YES, renew_once());
    TEST_ASSERT_EQUAL_UINT(MHD_HTTP_INTERNAL_SERVER_ERROR, g_status);
    TEST_ASSERT_EQUAL_STRING("Failed to generate new token", g_error);
    TEST_ASSERT_EQUAL_INT(1, g_gen_calls);
    TEST_ASSERT_EQUAL_INT(0, g_updates);
}

void test_renew_storage_and_success(void) {
    arm();
    g_hash_fail_on = 1;
    TEST_ASSERT_EQUAL(MHD_YES, renew_once());
    TEST_ASSERT_EQUAL_UINT(MHD_HTTP_INTERNAL_SERVER_ERROR, g_status);
    TEST_ASSERT_EQUAL_STRING("Failed to update token storage", g_error);
    TEST_ASSERT_EQUAL_INT(1, g_hash_calls);
    TEST_ASSERT_EQUAL_INT(0, g_updates);

    arm();
    g_hash_fail_on = 2;
    TEST_ASSERT_EQUAL(MHD_YES, renew_once());
    TEST_ASSERT_EQUAL_STRING("Failed to update token storage", g_error);
    TEST_ASSERT_EQUAL_INT(2, g_hash_calls);
    TEST_ASSERT_EQUAL_INT(0, g_updates);

    arm();
    g_valid_mode = 3;
    g_refresh = 1;
    g_post_size = 2;
    TEST_ASSERT_EQUAL(MHD_YES, renew_once());
    TEST_ASSERT_EQUAL_UINT(MHD_HTTP_OK, g_status);
    TEST_ASSERT_EQUAL_STRING("new.jwt.token", g_token);
    TEST_ASSERT_EQUAL_INT(1, g_updates);
    TEST_ASSERT_EQUAL_INT(1, g_refresh_calls);
    TEST_ASSERT_EQUAL_INT(2, g_hash_calls);

    arm();
    g_valid_mode = 4;
    g_ip_ok = 0;
    TEST_ASSERT_EQUAL(MHD_YES, renew_once());
    TEST_ASSERT_EQUAL_UINT(MHD_HTTP_OK, g_status);
    TEST_ASSERT_EQUAL_STRING("new.jwt.token", g_token);
    TEST_ASSERT_EQUAL_INT(0, g_refresh_calls);
    TEST_ASSERT_EQUAL_INT(1, g_updates);
}

int main(void) {
    UNITY_BEGIN();
    RUN_TEST(test_renew_buffer_and_token);
    RUN_TEST(test_renew_validation_and_database);
    RUN_TEST(test_renew_pat_and_issue);
    RUN_TEST(test_renew_storage_and_success);
    return UNITY_END();
}
