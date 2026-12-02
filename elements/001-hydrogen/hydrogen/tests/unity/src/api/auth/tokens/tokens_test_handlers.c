/*
 * Unity tests for the personal-access-token HTTP handlers.
 *
 * Rules that do not touch the database stay real. Store and transport
 * calls are wrapped so each branch can run without a database.
 */

#include <src/hydrogen.h>
#include <unity.h>

#include <src/api/api_utils.h>
#include <src/api/auth/tokens/tokens.h>

#include <stdio.h>
#include <string.h>

static const char k_pat[] = "pat_Acuranzo_AAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAA";
_Static_assert(sizeof(k_pat) == sizeof("pat_Acuranzo_") + 43, "secret body is 43 characters");

void mock_system_set_malloc_failure(int should_fail);
void mock_system_set_calloc_failure(int should_fail);

void test_token_helpers(void);
void test_token_list_and_method(void);
void test_token_create_rejects(void);
void test_token_create_stores(void);
void test_token_revoke_paths(void);
void test_token_exchange_paths(void);

static int g_conn_slot;
static struct MHD_Connection *g_connection;
static ApiPostBuffer g_post;
static ApiBufferResult g_buffer_result;
static int g_jwt_mode;
static int g_parse_mode;
static int g_list_mode;
static int g_held_mode;
static int g_issue_ok;
static int g_insert;
static int g_revoke;
static int g_load;
static int g_gen_ok;
static int g_hash_ok;
static int g_store_ok;
static int g_ip_ok;
static unsigned int g_status;
static int g_sends;
static int g_success;
static int g_has_tokens;
static char g_error[80];

static void arm(void);
static jwt_claims_t *make_claims(int user_id, const char *database);
static enum MHD_Result call_tokens(const char *method);
static enum MHD_Result call_revoke(void);
static enum MHD_Result call_exchange(void);

void __wrap_access_token_grant_clear(AccessTokenGrant *grant);
int __wrap_access_token_held_roles(const char *database, int account_id, char **held, json_t **named);
int __wrap_access_token_insert(const char *database, int account_id, int system_id, int app_id,
                               const char *name, const char *hint, const char *secret,
                               const char *roles, int lifetime_seconds);
char *__wrap_access_token_issue_secret(const char *database, char *hint, size_t hint_cap);
int __wrap_access_token_list(const char *database, int account_id, json_t **out);
int __wrap_access_token_load(const char *secret, const char *client_ip, AccessTokenGrant *grant);
int __wrap_access_token_revoke(const char *database, int account_id, int token_id);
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
void __wrap_free_account_info(account_info_t *account);
void __wrap_free_jwt_validation_result(jwt_validation_result_t *result);
char *__wrap_generate_jwt(account_info_t *account, system_info_t *system, const char *client_ip,
                          const char *tz, const char *database, time_t issued_at);
bool __wrap_store_jwt(int account_id, const char *jwt_hash, time_t expires_at, int system_id,
                      int app_id, const char *database, const char *client_ip);
enum MHD_Result __wrap_validate_jwt_from_header(struct MHD_Connection *connection,
                                                jwt_validation_result_t **jwt_result);

static void arm(void) {
    g_buffer_result = API_BUFFER_COMPLETE;
    g_jwt_mode = 1;
    g_parse_mode = 1;
    g_list_mode = 1;
    g_held_mode = 1;
    g_issue_ok = 1;
    g_insert = 1;
    g_revoke = 1;
    g_load = 1;
    g_gen_ok = 1;
    g_hash_ok = 1;
    g_store_ok = 1;
    g_ip_ok = 1;
    g_status = 0;
    g_sends = 0;
    g_success = 0;
    g_has_tokens = 0;
    g_error[0] = '\0';
    mock_system_set_malloc_failure(0);
    mock_system_set_calloc_failure(0);
}

static jwt_claims_t *make_claims(int user_id, const char *database) {
    jwt_claims_t *claims = calloc(1, sizeof(*claims));
    if (!claims) return NULL;
    claims->user_id = user_id;
    claims->system_id = 1;
    claims->app_id = 2;
    if (database) claims->database = strdup(database);
    return claims;
}

static enum MHD_Result call_tokens(const char *method) {
    size_t upload = 0;
    void *cls = NULL;
    return handle_auth_tokens(g_connection, "/api/auth/tokens", method, "HTTP/1.1",
                              "{}", &upload, &cls);
}

static enum MHD_Result call_revoke(void) {
    size_t upload = 0;
    void *cls = NULL;
    return handle_auth_tokens_revoke(g_connection, "/api/auth/tokens/revoke", "POST", "HTTP/1.1",
                                     "{}", &upload, &cls);
}

static enum MHD_Result call_exchange(void) {
    size_t upload = 0;
    void *cls = NULL;
    return handle_auth_token_exchange(g_connection, "/api/auth/token", "POST", "HTTP/1.1",
                                      "{}", &upload, &cls);
}

void __wrap_access_token_grant_clear(AccessTokenGrant *grant) {
    if (!grant) return;
    free(grant->username);
    free(grant->roles);
    memset(grant, 0, sizeof(*grant));
}

int __wrap_access_token_held_roles(const char *database, int account_id, char **held, json_t **named) {
    (void)database; (void)account_id;
    if (held) *held = NULL;
    if (named) *named = NULL;
    if (g_held_mode < 0) return -1;
    if (held) *held = strdup("1");
    if (named) *named = json_array();
    return 1;
}

int __wrap_access_token_insert(const char *database, int account_id, int system_id, int app_id,
                               const char *name, const char *hint, const char *secret,
                               const char *roles, int lifetime_seconds) {
    (void)database; (void)account_id; (void)system_id; (void)app_id;
    (void)name; (void)hint; (void)secret; (void)roles; (void)lifetime_seconds;
    return g_insert;
}

char *__wrap_access_token_issue_secret(const char *database, char *hint, size_t hint_cap) {
    (void)database;
    if (!g_issue_ok || !hint || hint_cap < 6) return NULL;
    snprintf(hint, hint_cap, "abcde");
    return strdup(k_pat);
}

int __wrap_access_token_list(const char *database, int account_id, json_t **out) {
    json_t *rows;
    (void)database; (void)account_id;
    if (out) *out = NULL;
    if (g_list_mode < 0) return -1;
    rows = json_array();
    if (!rows) return -1;
    if (g_list_mode == 20) {
        int i;
        for (i = 0; i < 20; i++) json_array_append_new(rows, json_object());
    } else if (g_list_mode == 3) {
        json_t *row = json_object();
        json_object_set_new(row, "name", json_string("laptop"));
        json_array_append_new(rows, row);
    }
    if (out) *out = rows;
    else json_decref(rows);
    return 1;
}

int __wrap_access_token_load(const char *secret, const char *client_ip, AccessTokenGrant *grant) {
    (void)secret; (void)client_ip;
    if (!grant) return 0;
    memset(grant, 0, sizeof(*grant));
    if (g_load < 0) return -1;
    if (g_load == 0) return 0;
    grant->token_id = 4;
    grant->account_id = 7;
    grant->system_id = 1;
    grant->app_id = 2;
    grant->username = strdup("ada");
    grant->roles = strdup("1");
    memcpy(grant->database, "Acuranzo", 9);
    return 1;
}

int __wrap_access_token_revoke(const char *database, int account_id, int token_id) {
    (void)database; (void)account_id; (void)token_id;
    return g_revoke;
}

ApiBufferResult __wrap_api_buffer_post_data(const char *method, const char *upload_data,
                                            size_t *upload_data_size, void **con_cls,
                                            ApiPostBuffer **buffer_out) {
    (void)method; (void)upload_data; (void)upload_data_size; (void)con_cls;
    memset(&g_post, 0, sizeof(g_post));
    g_post.http_method = 'P';
    g_post.data = (char *)"{}";
    g_post.size = 2;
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
    json_t *body;
    json_t *roles;
    (void)buffer;
    if (g_parse_mode == 0) return NULL;
    body = json_object();
    if (g_parse_mode == 7) {
        json_object_set_new(body, "id", json_integer(4));
        return body;
    }
    if (g_parse_mode == 8) {
        json_object_set_new(body, "id", json_integer(0));
        return body;
    }
    if (g_parse_mode == 9) return body;
    if (g_parse_mode == 10) {
        json_object_set_new(body, "token", json_string("nope"));
        return body;
    }
    if (g_parse_mode == 11 || g_parse_mode == 12) {
        json_object_set_new(body, "token", json_string(k_pat));
        if (g_parse_mode == 12) json_object_set_new(body, "tz", json_string("America/Vancouver"));
        return body;
    }

    if (g_parse_mode == 2) json_object_set_new(body, "name", json_string(""));
    else if (g_parse_mode == 6) json_object_set_new(body, "name", json_string("   "));
    else json_object_set_new(body, "name", json_string("laptop"));

    if (g_parse_mode == 3) json_object_set_new(body, "lifetime", json_string("2d"));
    else json_object_set_new(body, "lifetime", json_string("1d"));

    if (g_parse_mode == 4) return body;
    roles = json_array();
    json_object_set_new(body, "roles", roles);
    if (g_parse_mode == 14) {
        json_array_append_new(roles, json_string("x"));
        return body;
    }
    json_array_append_new(roles, json_integer(g_parse_mode == 5 ? 9 : 1));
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
    g_success = 0;
    g_has_tokens = 0;
    if (json_obj) {
        const char *error = json_string_value(json_object_get(json_obj, "error"));
        json_t *success = json_object_get(json_obj, "success");
        if (error) snprintf(g_error, sizeof(g_error), "%s", error);
        g_success = success && json_is_true(success);
        g_has_tokens = json_object_get(json_obj, "tokens") != NULL;
        json_decref(json_obj);
    }
    return MHD_YES;
}

char *__wrap_compute_token_hash(const char *token) {
    (void)token;
    if (!g_hash_ok) return NULL;
    return strdup("jwt-hash");
}

void __wrap_free_account_info(account_info_t *account) {
    if (!account) return;
    free(account->username);
    free(account->email);
    free(account->roles);
    free(account);
}

void __wrap_free_jwt_validation_result(jwt_validation_result_t *result) {
    if (!result || !result->claims) return;
    free(result->claims->database);
    free(result->claims->username);
    free(result->claims->roles);
    free(result->claims);
    result->claims = NULL;
}

char *__wrap_generate_jwt(account_info_t *account, system_info_t *system, const char *client_ip,
                          const char *tz, const char *database, time_t issued_at) {
    (void)account; (void)system; (void)client_ip; (void)tz; (void)database; (void)issued_at;
    if (!g_gen_ok) return NULL;
    return strdup("session.jwt");
}

bool __wrap_store_jwt(int account_id, const char *jwt_hash, time_t expires_at, int system_id,
                      int app_id, const char *database, const char *client_ip) {
    (void)account_id; (void)jwt_hash; (void)expires_at; (void)system_id;
    (void)app_id; (void)database; (void)client_ip;
    return g_store_ok ? true : false;
}

enum MHD_Result __wrap_validate_jwt_from_header(struct MHD_Connection *connection,
                                                jwt_validation_result_t **jwt_result) {
    jwt_validation_result_t *result;
    (void)connection;
    if (g_jwt_mode == 0) return MHD_NO;
    result = calloc(1, sizeof(*result));
    if (!result) return MHD_NO;
    result->valid = true;
    if (g_jwt_mode == 1) result->claims = make_claims(7, "Acuranzo");
    if (g_jwt_mode == 3) result->claims = make_claims(0, "");
    if (g_jwt_mode == 4) result->claims = make_claims(7, "bad!");
    *jwt_result = result;
    return MHD_YES;
}

void setUp(void) {
    arm();
    g_connection = (struct MHD_Connection *)&g_conn_slot;
}

void tearDown(void) {
    mock_system_set_malloc_failure(0);
    mock_system_set_calloc_failure(0);
}

void test_token_helpers(void) {
    jwt_validation_result_t *jwt;
    jwt_validation_result_t bare;
    int ids[4];
    size_t count = 99;
    int account_id = 0;
    int system_id = 0;
    int app_id = 0;
    const char *database = NULL;
    json_t *body;
    json_t *request;
    json_t *roles;
    json_t *rows;

    body = access_token_error(NULL, NULL);
    TEST_ASSERT_EQUAL_STRING("error", json_string_value(json_object_get(body, "error")));
    TEST_ASSERT_EQUAL_STRING("", json_string_value(json_object_get(body, "message")));
    access_token_release(NULL, body);

    jwt = calloc(1, sizeof(*jwt));
    TEST_ASSERT_NOT_NULL(jwt);
    if (!jwt) return;
    jwt->claims = make_claims(7, "Acuranzo");
    access_token_release(jwt, NULL);

    arm();
    TEST_ASSERT_EQUAL(MHD_YES, access_token_send(g_connection, NULL, NULL,
                                                 access_token_error("x", "y"), 418));
    TEST_ASSERT_EQUAL_UINT(418, g_status);
    TEST_ASSERT_EQUAL_STRING("x", g_error);

    TEST_ASSERT_EQUAL_INT(0, access_token_session(NULL, &account_id, &database, &system_id, &app_id));
    memset(&bare, 0, sizeof(bare));
    TEST_ASSERT_EQUAL_INT(0, access_token_session(&bare, &account_id, &database, &system_id, &app_id));
    bare.claims = make_claims(0, "");
    TEST_ASSERT_NOT_NULL(bare.claims);
    if (!bare.claims) return;
    database = NULL;
    TEST_ASSERT_EQUAL_INT(0, access_token_session(&bare, &account_id, &database, &system_id, &app_id));
    free(bare.claims->database);
    bare.claims->database = NULL;
    free(bare.claims);
    bare.claims = make_claims(7, "bad!");
    TEST_ASSERT_NOT_NULL(bare.claims);
    if (!bare.claims) return;
    database = NULL;
    TEST_ASSERT_EQUAL_INT(0, access_token_session(&bare, &account_id, &database, &system_id, &app_id));
    free(bare.claims->database);
    bare.claims->database = NULL;
    bare.claims->database = strdup("Acuranzo");
    TEST_ASSERT_NOT_NULL(bare.claims->database);
    if (!bare.claims->database) {
        free(bare.claims);
        return;
    }
    database = NULL;
    TEST_ASSERT_EQUAL_INT(1, access_token_session(&bare, &account_id, &database, &system_id, &app_id));
    TEST_ASSERT_EQUAL_INT(7, account_id);
    TEST_ASSERT_EQUAL_STRING("Acuranzo", database);
    TEST_ASSERT_EQUAL_INT(1, system_id);
    TEST_ASSERT_EQUAL_INT(2, app_id);
    free(bare.claims->database);
    bare.claims->database = NULL;
    free(bare.claims);

    TEST_ASSERT_EQUAL_INT(0, access_token_requested_roles(NULL, NULL, 4, &count));
    request = json_object();
    TEST_ASSERT_EQUAL_INT(0, access_token_requested_roles(request, ids, 4, &count));
    json_decref(request);

    request = json_object();
    roles = json_array();
    json_object_set_new(request, "roles", roles);
    TEST_ASSERT_EQUAL_INT(0, access_token_requested_roles(request, ids, 4, &count));
    json_decref(request);

    request = json_object();
    roles = json_array();
    json_object_set_new(request, "roles", roles);
    json_array_append_new(roles, json_string("x"));
    TEST_ASSERT_EQUAL_INT(0, access_token_requested_roles(request, ids, 4, &count));
    json_decref(request);

    request = json_object();
    roles = json_array();
    json_object_set_new(request, "roles", roles);
    json_array_append_new(roles, json_integer(0));
    TEST_ASSERT_EQUAL_INT(0, access_token_requested_roles(request, ids, 4, &count));
    json_decref(request);

    request = json_object();
    roles = json_array();
    json_object_set_new(request, "roles", roles);
    json_array_append_new(roles, json_integer(2));
    json_array_append_new(roles, json_integer(1));
    TEST_ASSERT_EQUAL_INT(1, access_token_requested_roles(request, ids, 4, &count));
    TEST_ASSERT_EQUAL_UINT(2, count);
    TEST_ASSERT_EQUAL_INT(2, ids[0]);
    json_decref(request);

    request = json_object();
    roles = json_array();
    json_object_set_new(request, "roles", roles);
    {
        size_t i;
        for (i = 0; i < ACCESS_TOKEN_ROLE_MAX + 1; i++) json_array_append_new(roles, json_integer(1));
    }
    TEST_ASSERT_EQUAL_INT(0, access_token_requested_roles(request, ids, ACCESS_TOKEN_ROLE_MAX, &count));
    json_decref(request);

    TEST_ASSERT_FALSE(access_token_name_taken(NULL, "laptop"));
    rows = json_array();
    TEST_ASSERT_FALSE(access_token_name_taken(rows, NULL));
    json_array_append_new(rows, json_null());
    {
        json_t *row = json_object();
        json_object_set_new(row, "name", json_string("other"));
        json_array_append_new(rows, row);
    }
    TEST_ASSERT_FALSE(access_token_name_taken(rows, "laptop"));
    {
        json_t *row = json_object();
        json_object_set_new(row, "name", json_string("laptop"));
        json_array_append_new(rows, row);
    }
    TEST_ASSERT_TRUE(access_token_name_taken(rows, "laptop"));
    json_decref(rows);
}

void test_token_list_and_method(void) {
    arm();
    g_jwt_mode = 0;
    TEST_ASSERT_EQUAL(MHD_YES, call_tokens("GET"));
    TEST_ASSERT_EQUAL_INT(0, g_sends);

    arm();
    g_jwt_mode = 2;
    TEST_ASSERT_EQUAL(MHD_YES, call_tokens("GET"));
    TEST_ASSERT_EQUAL_STRING("invalid_account", g_error);
    TEST_ASSERT_EQUAL_UINT(MHD_HTTP_BAD_REQUEST, g_status);

    arm();
    g_jwt_mode = 3;
    TEST_ASSERT_EQUAL(MHD_YES, call_tokens("GET"));
    TEST_ASSERT_EQUAL_STRING("invalid_account", g_error);

    arm();
    g_jwt_mode = 4;
    TEST_ASSERT_EQUAL(MHD_YES, call_tokens("GET"));
    TEST_ASSERT_EQUAL_STRING("invalid_account", g_error);

    arm();
    g_list_mode = -1;
    TEST_ASSERT_EQUAL(MHD_YES, call_tokens("GET"));
    TEST_ASSERT_EQUAL_STRING("unavailable", g_error);
    TEST_ASSERT_EQUAL_UINT(MHD_HTTP_SERVICE_UNAVAILABLE, g_status);

    arm();
    g_held_mode = -1;
    TEST_ASSERT_EQUAL(MHD_YES, call_tokens("GET"));
    TEST_ASSERT_EQUAL_STRING("unavailable", g_error);

    arm();
    TEST_ASSERT_EQUAL(MHD_YES, call_tokens("GET"));
    TEST_ASSERT_EQUAL_UINT(MHD_HTTP_OK, g_status);
    TEST_ASSERT_EQUAL_INT(1, g_has_tokens);

    arm();
    TEST_ASSERT_EQUAL(MHD_YES, call_tokens(NULL));
    TEST_ASSERT_EQUAL_STRING("method", g_error);
    TEST_ASSERT_EQUAL_UINT(MHD_HTTP_METHOD_NOT_ALLOWED, g_status);

    arm();
    TEST_ASSERT_EQUAL(MHD_YES, call_tokens("DELETE"));
    TEST_ASSERT_EQUAL_STRING("method", g_error);

    arm();
    g_buffer_result = API_BUFFER_CONTINUE;
    TEST_ASSERT_EQUAL(MHD_YES, call_tokens("POST"));
    TEST_ASSERT_EQUAL_INT(0, g_sends);

    arm();
    g_buffer_result = API_BUFFER_ERROR;
    TEST_ASSERT_EQUAL(MHD_YES, call_tokens("POST"));
    TEST_ASSERT_EQUAL_UINT(MHD_HTTP_INTERNAL_SERVER_ERROR, g_status);

    arm();
    g_buffer_result = API_BUFFER_METHOD_ERROR;
    TEST_ASSERT_EQUAL(MHD_YES, call_tokens("POST"));
    TEST_ASSERT_EQUAL_UINT(MHD_HTTP_METHOD_NOT_ALLOWED, g_status);

    arm();
    g_jwt_mode = 0;
    TEST_ASSERT_EQUAL(MHD_YES, call_tokens("POST"));
    TEST_ASSERT_EQUAL_INT(0, g_sends);

    arm();
    g_parse_mode = 0;
    TEST_ASSERT_EQUAL(MHD_YES, call_tokens("POST"));
    TEST_ASSERT_EQUAL_STRING("invalid_json", g_error);
    TEST_ASSERT_EQUAL_UINT(MHD_HTTP_BAD_REQUEST, g_status);
}

void test_token_create_rejects(void) {
    arm();
    g_jwt_mode = 2;
    TEST_ASSERT_EQUAL(MHD_YES, call_tokens("POST"));
    TEST_ASSERT_EQUAL_STRING("invalid_account", g_error);

    arm();
    g_parse_mode = 2;
    TEST_ASSERT_EQUAL(MHD_YES, call_tokens("POST"));
    TEST_ASSERT_EQUAL_STRING("name", g_error);
    TEST_ASSERT_EQUAL_UINT(MHD_HTTP_BAD_REQUEST, g_status);

    arm();
    g_parse_mode = 6;
    TEST_ASSERT_EQUAL(MHD_YES, call_tokens("POST"));
    TEST_ASSERT_EQUAL_STRING("name", g_error);

    arm();
    g_parse_mode = 3;
    TEST_ASSERT_EQUAL(MHD_YES, call_tokens("POST"));
    TEST_ASSERT_EQUAL_STRING("lifetime", g_error);

    arm();
    g_parse_mode = 4;
    TEST_ASSERT_EQUAL(MHD_YES, call_tokens("POST"));
    TEST_ASSERT_EQUAL_STRING("roles", g_error);

    arm();
    g_parse_mode = 14;
    TEST_ASSERT_EQUAL(MHD_YES, call_tokens("POST"));
    TEST_ASSERT_EQUAL_STRING("roles", g_error);

    arm();
    g_held_mode = -1;
    TEST_ASSERT_EQUAL(MHD_YES, call_tokens("POST"));
    TEST_ASSERT_EQUAL_STRING("unavailable", g_error);
    TEST_ASSERT_EQUAL_UINT(MHD_HTTP_SERVICE_UNAVAILABLE, g_status);

    arm();
    g_parse_mode = 5;
    TEST_ASSERT_EQUAL(MHD_YES, call_tokens("POST"));
    TEST_ASSERT_EQUAL_STRING("roles", g_error);
    TEST_ASSERT_EQUAL_UINT(MHD_HTTP_BAD_REQUEST, g_status);

    arm();
    g_list_mode = -1;
    TEST_ASSERT_EQUAL(MHD_YES, call_tokens("POST"));
    TEST_ASSERT_EQUAL_STRING("unavailable", g_error);

    arm();
    g_list_mode = 20;
    TEST_ASSERT_EQUAL(MHD_YES, call_tokens("POST"));
    TEST_ASSERT_EQUAL_STRING("limit", g_error);
    TEST_ASSERT_EQUAL_UINT(MHD_HTTP_CONFLICT, g_status);

    arm();
    g_list_mode = 3;
    TEST_ASSERT_EQUAL(MHD_YES, call_tokens("POST"));
    TEST_ASSERT_EQUAL_STRING("name", g_error);
    TEST_ASSERT_EQUAL_UINT(MHD_HTTP_CONFLICT, g_status);

    arm();
    g_issue_ok = 0;
    TEST_ASSERT_EQUAL(MHD_YES, call_tokens("POST"));
    TEST_ASSERT_EQUAL_STRING("unavailable", g_error);
}

void test_token_create_stores(void) {
    arm();
    g_insert = -1;
    TEST_ASSERT_EQUAL(MHD_YES, call_tokens("POST"));
    TEST_ASSERT_EQUAL_STRING("unavailable", g_error);
    TEST_ASSERT_EQUAL_UINT(MHD_HTTP_SERVICE_UNAVAILABLE, g_status);

    arm();
    g_insert = 0;
    TEST_ASSERT_EQUAL(MHD_YES, call_tokens("POST"));
    TEST_ASSERT_EQUAL_STRING("name", g_error);
    TEST_ASSERT_EQUAL_UINT(MHD_HTTP_CONFLICT, g_status);

    arm();
    g_insert = 1;
    TEST_ASSERT_EQUAL(MHD_YES, call_tokens("POST"));
    TEST_ASSERT_EQUAL_UINT(MHD_HTTP_OK, g_status);
    TEST_ASSERT_EQUAL_INT(1, g_success);
}

void test_token_revoke_paths(void) {
    arm();
    g_buffer_result = API_BUFFER_CONTINUE;
    TEST_ASSERT_EQUAL(MHD_YES, call_revoke());
    TEST_ASSERT_EQUAL_INT(0, g_sends);

    arm();
    g_buffer_result = API_BUFFER_ERROR;
    TEST_ASSERT_EQUAL(MHD_YES, call_revoke());
    TEST_ASSERT_EQUAL_UINT(MHD_HTTP_INTERNAL_SERVER_ERROR, g_status);

    arm();
    g_buffer_result = API_BUFFER_METHOD_ERROR;
    TEST_ASSERT_EQUAL(MHD_YES, call_revoke());
    TEST_ASSERT_EQUAL_UINT(MHD_HTTP_METHOD_NOT_ALLOWED, g_status);

    arm();
    g_jwt_mode = 0;
    TEST_ASSERT_EQUAL(MHD_YES, call_revoke());
    TEST_ASSERT_EQUAL_INT(0, g_sends);

    arm();
    g_parse_mode = 0;
    TEST_ASSERT_EQUAL(MHD_YES, call_revoke());
    TEST_ASSERT_EQUAL_STRING("invalid_json", g_error);

    arm();
    g_parse_mode = 9;
    g_jwt_mode = 2;
    TEST_ASSERT_EQUAL(MHD_YES, call_revoke());
    TEST_ASSERT_EQUAL_STRING("invalid_account", g_error);

    arm();
    g_parse_mode = 8;
    TEST_ASSERT_EQUAL(MHD_YES, call_revoke());
    TEST_ASSERT_EQUAL_STRING("id", g_error);
    TEST_ASSERT_EQUAL_UINT(MHD_HTTP_BAD_REQUEST, g_status);

    arm();
    g_parse_mode = 9;
    TEST_ASSERT_EQUAL(MHD_YES, call_revoke());
    TEST_ASSERT_EQUAL_STRING("id", g_error);

    arm();
    g_parse_mode = 7;
    g_revoke = -1;
    TEST_ASSERT_EQUAL(MHD_YES, call_revoke());
    TEST_ASSERT_EQUAL_STRING("unavailable", g_error);
    TEST_ASSERT_EQUAL_UINT(MHD_HTTP_SERVICE_UNAVAILABLE, g_status);

    arm();
    g_parse_mode = 7;
    g_revoke = 0;
    TEST_ASSERT_EQUAL(MHD_YES, call_revoke());
    TEST_ASSERT_EQUAL_STRING("not_found", g_error);
    TEST_ASSERT_EQUAL_UINT(MHD_HTTP_NOT_FOUND, g_status);

    arm();
    g_parse_mode = 7;
    g_revoke = 1;
    TEST_ASSERT_EQUAL(MHD_YES, call_revoke());
    TEST_ASSERT_EQUAL_UINT(MHD_HTTP_OK, g_status);
    TEST_ASSERT_EQUAL_INT(1, g_success);
}

void test_token_exchange_paths(void) {
    arm();
    g_buffer_result = API_BUFFER_CONTINUE;
    TEST_ASSERT_EQUAL(MHD_YES, call_exchange());
    TEST_ASSERT_EQUAL_INT(0, g_sends);

    arm();
    g_buffer_result = API_BUFFER_ERROR;
    TEST_ASSERT_EQUAL(MHD_YES, call_exchange());
    TEST_ASSERT_EQUAL_UINT(MHD_HTTP_INTERNAL_SERVER_ERROR, g_status);

    arm();
    g_buffer_result = API_BUFFER_METHOD_ERROR;
    TEST_ASSERT_EQUAL(MHD_YES, call_exchange());
    TEST_ASSERT_EQUAL_UINT(MHD_HTTP_METHOD_NOT_ALLOWED, g_status);

    arm();
    g_parse_mode = 0;
    TEST_ASSERT_EQUAL(MHD_YES, call_exchange());
    TEST_ASSERT_EQUAL_STRING("invalid_json", g_error);
    TEST_ASSERT_EQUAL_UINT(MHD_HTTP_BAD_REQUEST, g_status);

    arm();
    g_parse_mode = 10;
    TEST_ASSERT_EQUAL(MHD_YES, call_exchange());
    TEST_ASSERT_EQUAL_STRING("invalid_token", g_error);
    TEST_ASSERT_EQUAL_UINT(MHD_HTTP_BAD_REQUEST, g_status);

    arm();
    g_parse_mode = 11;
    g_load = -1;
    TEST_ASSERT_EQUAL(MHD_YES, call_exchange());
    TEST_ASSERT_EQUAL_STRING("unavailable", g_error);
    TEST_ASSERT_EQUAL_UINT(MHD_HTTP_SERVICE_UNAVAILABLE, g_status);

    arm();
    g_parse_mode = 11;
    g_load = 0;
    TEST_ASSERT_EQUAL(MHD_YES, call_exchange());
    TEST_ASSERT_EQUAL_STRING("invalid_token", g_error);
    TEST_ASSERT_EQUAL_UINT(MHD_HTTP_UNAUTHORIZED, g_status);

    arm();
    g_parse_mode = 11;
    mock_system_set_calloc_failure(1);
    TEST_ASSERT_EQUAL(MHD_YES, call_exchange());
    TEST_ASSERT_EQUAL_STRING("unavailable", g_error);
    mock_system_set_calloc_failure(0);

    arm();
    g_parse_mode = 11;
    mock_system_set_malloc_failure(2);
    TEST_ASSERT_EQUAL(MHD_YES, call_exchange());
    TEST_ASSERT_EQUAL_STRING("unavailable", g_error);
    mock_system_set_malloc_failure(0);

    arm();
    g_parse_mode = 12;
    g_gen_ok = 0;
    TEST_ASSERT_EQUAL(MHD_YES, call_exchange());
    TEST_ASSERT_EQUAL_STRING("unavailable", g_error);

    arm();
    g_parse_mode = 11;
    g_hash_ok = 0;
    TEST_ASSERT_EQUAL(MHD_YES, call_exchange());
    TEST_ASSERT_EQUAL_STRING("unavailable", g_error);

    arm();
    g_parse_mode = 11;
    g_store_ok = 0;
    TEST_ASSERT_EQUAL(MHD_YES, call_exchange());
    TEST_ASSERT_EQUAL_STRING("unavailable", g_error);

    arm();
    g_parse_mode = 12;
    g_ip_ok = 0;
    TEST_ASSERT_EQUAL(MHD_YES, call_exchange());
    TEST_ASSERT_EQUAL_UINT(MHD_HTTP_OK, g_status);
    TEST_ASSERT_EQUAL_INT(1, g_success);

    arm();
    g_parse_mode = 11;
    TEST_ASSERT_EQUAL(MHD_YES, call_exchange());
    TEST_ASSERT_EQUAL_UINT(MHD_HTTP_OK, g_status);
    TEST_ASSERT_EQUAL_INT(1, g_success);
}

int main(void) {
    UNITY_BEGIN();
    RUN_TEST(test_token_helpers);
    RUN_TEST(test_token_list_and_method);
    RUN_TEST(test_token_create_rejects);
    RUN_TEST(test_token_create_stores);
    RUN_TEST(test_token_revoke_paths);
    RUN_TEST(test_token_exchange_paths);
    return UNITY_END();
}
