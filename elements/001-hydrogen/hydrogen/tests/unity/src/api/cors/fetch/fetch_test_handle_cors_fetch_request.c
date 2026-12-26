/*
 * Unity Test File: GET /api/cors/fetch
 *
 * JWT, policy rejection, and the success response headers. A URL the
 * policy would allow is not fetched here. Test 75 does that fetch.
 */

#include <src/hydrogen.h>
#include <unity.h>

#include <stdlib.h>
#include <string.h>

#define USE_MOCK_AUTH_SERVICE_JWT
#include <unity/mocks/mock_libmicrohttpd.h>
#include <unity/mocks/mock_auth_service_jwt.h>

#include <src/api/cors/fetch/fetch.h>

void test_fetch_wrong_method(void);
void test_fetch_missing_auth(void);
void test_fetch_invalid_claims(void);
void test_fetch_missing_url(void);
void test_fetch_rejects_http(void);
void test_fetch_blocks_private(void);
void test_fetch_send_body_sets_guard_headers(void);
void test_fetch_send_body_rejects_incomplete(void);

static void set_jwt_result(bool valid, jwt_error_t error, bool with_database) {
    jwt_validation_result_t result = {0};

    result.valid = valid;
    result.error = error;
    result.claims = calloc(1, sizeof(jwt_claims_t));
    if (result.claims) {
        if (with_database) {
            result.claims->database = strdup("testdb");
        }
        result.claims->roles = strdup("1");
        result.claims->email = strdup("user@example.com");
        result.claims->jti = strdup("request-123");
        result.claims->username = strdup("testuser");
        result.claims->user_id = 123;
    }
    mock_auth_service_jwt_set_validation_result(result);
    if (result.claims) {
        free(result.claims->database);
        free(result.claims->roles);
        free(result.claims->email);
        free(result.claims->jti);
        free(result.claims->username);
        free(result.claims);
    }
}

static void call_get(const char *target, unsigned int expect) {
    struct MHD_Connection *conn = (struct MHD_Connection *)0x123;
    enum MHD_Result result;

    set_jwt_result(true, JWT_ERROR_NONE, true);
    mock_mhd_add_lookup("Authorization", "Bearer valid.token.here");
    if (target) {
        mock_mhd_add_lookup("url", target);
    }
    result = handle_cors_fetch_request(conn, "/api/cors/fetch", "GET", NULL, NULL, NULL);
    TEST_ASSERT_EQUAL(MHD_YES, result);
    TEST_ASSERT_EQUAL(expect, mock_mhd_get_last_status_code());
}

void setUp(void) {
    mock_mhd_reset_all();
    mock_auth_service_jwt_reset_all();
    mock_mhd_set_queue_response_result(MHD_YES);
}

void tearDown(void) {
    mock_mhd_reset_all();
    mock_auth_service_jwt_reset_all();
}

void test_fetch_wrong_method(void) {
    struct MHD_Connection *conn = (struct MHD_Connection *)0x123;
    enum MHD_Result result = handle_cors_fetch_request(conn, "/api/cors/fetch", "POST", NULL,
                                                       NULL, NULL);

    TEST_ASSERT_EQUAL(MHD_YES, result);
    TEST_ASSERT_EQUAL(MHD_HTTP_METHOD_NOT_ALLOWED, mock_mhd_get_last_status_code());
}

void test_fetch_missing_auth(void) {
    struct MHD_Connection *conn = (struct MHD_Connection *)0x123;
    enum MHD_Result result;

    set_jwt_result(false, JWT_ERROR_INVALID_FORMAT, false);
    result = handle_cors_fetch_request(conn, "/api/cors/fetch", "GET", NULL, NULL, NULL);
    TEST_ASSERT_EQUAL(MHD_YES, result);
    TEST_ASSERT_EQUAL(MHD_HTTP_UNAUTHORIZED, mock_mhd_get_last_status_code());
}

void test_fetch_invalid_claims(void) {
    struct MHD_Connection *conn = (struct MHD_Connection *)0x123;
    enum MHD_Result result;

    mock_mhd_add_lookup("Authorization", "Bearer valid.token.here");
    set_jwt_result(true, JWT_ERROR_NONE, false);
    result = handle_cors_fetch_request(conn, "/api/cors/fetch", "GET", NULL, NULL, NULL);
    TEST_ASSERT_EQUAL(MHD_YES, result);
    TEST_ASSERT_EQUAL(MHD_HTTP_UNAUTHORIZED, mock_mhd_get_last_status_code());
}

void test_fetch_missing_url(void) {
    call_get(NULL, MHD_HTTP_BAD_REQUEST);
}

void test_fetch_rejects_http(void) {
    call_get("http://1.1.1.1/", MHD_HTTP_BAD_REQUEST);
}

void test_fetch_blocks_private(void) {
    call_get("https://127.0.0.1/", MHD_HTTP_FORBIDDEN);
    mock_mhd_reset_all();
    mock_auth_service_jwt_reset_all();
    mock_mhd_set_queue_response_result(MHD_YES);
    call_get("https://10.0.0.1/", MHD_HTTP_FORBIDDEN);
    mock_mhd_reset_all();
    mock_auth_service_jwt_reset_all();
    mock_mhd_set_queue_response_result(MHD_YES);
    call_get("https://169.254.169.254/", MHD_HTTP_FORBIDDEN);
}

void test_fetch_send_body_sets_guard_headers(void) {
    struct MHD_Connection *conn = (struct MHD_Connection *)0x123;
    CorsFetchResult result;
    unsigned char bytes[] = {0x89, 'P', 'N', 'G'};
    enum MHD_Result queued;

    memset(&result, 0, sizeof(result));
    result.body = bytes;
    result.body_len = sizeof(bytes);
    strcpy(result.content_type, "image/png");
    queued = cors_proxy_send_body(conn, &result);
    TEST_ASSERT_EQUAL(MHD_YES, queued);
    TEST_ASSERT_EQUAL(MHD_HTTP_OK, mock_mhd_get_last_status_code());
    TEST_ASSERT_TRUE(mock_mhd_header_was_added("Content-Type", "image/png"));
    TEST_ASSERT_TRUE(mock_mhd_header_was_added("X-Content-Type-Options", "nosniff"));
    TEST_ASSERT_TRUE(mock_mhd_header_was_added("Content-Security-Policy",
                                              "default-src 'none'; sandbox"));
    TEST_ASSERT_TRUE(mock_mhd_header_was_added("Cache-Control", "private, no-store"));
    TEST_ASSERT_TRUE(mock_mhd_header_was_added("Vary", "Authorization"));
}

void test_fetch_send_body_rejects_incomplete(void) {
    struct MHD_Connection *conn = (struct MHD_Connection *)0x123;
    CorsFetchResult result;

    memset(&result, 0, sizeof(result));
    TEST_ASSERT_EQUAL(MHD_NO, cors_proxy_send_body(NULL, &result));
    TEST_ASSERT_EQUAL(MHD_NO, cors_proxy_send_body(conn, NULL));
    TEST_ASSERT_EQUAL(MHD_NO, cors_proxy_send_error(NULL, MHD_HTTP_BAD_REQUEST, "Bad URL", "x"));

    result.body_len = 4;
    TEST_ASSERT_EQUAL(MHD_YES, cors_proxy_send_body(conn, &result));
    TEST_ASSERT_EQUAL(MHD_HTTP_INTERNAL_SERVER_ERROR, mock_mhd_get_last_status_code());

    memset(&result, 0, sizeof(result));
    TEST_ASSERT_EQUAL(MHD_YES, cors_proxy_send_body(conn, &result));
    TEST_ASSERT_EQUAL(MHD_HTTP_INTERNAL_SERVER_ERROR, mock_mhd_get_last_status_code());
}

int main(void) {
    UNITY_BEGIN();
    RUN_TEST(test_fetch_wrong_method);
    RUN_TEST(test_fetch_missing_auth);
    RUN_TEST(test_fetch_invalid_claims);
    RUN_TEST(test_fetch_missing_url);
    RUN_TEST(test_fetch_rejects_http);
    RUN_TEST(test_fetch_blocks_private);
    RUN_TEST(test_fetch_send_body_sets_guard_headers);
    RUN_TEST(test_fetch_send_body_rejects_incomplete);
    return UNITY_END();
}
