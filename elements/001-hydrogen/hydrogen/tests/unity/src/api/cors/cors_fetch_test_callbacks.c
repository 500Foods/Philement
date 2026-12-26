/*
 * Unity Test File: CORS fetch callbacks and result mapping.
 *
 * Does not call cors_fetch_url. That function performs a real transfer.
 */

#include <src/hydrogen.h>
#include <unity.h>

#include <arpa/inet.h>
#include <curl/curl.h>
#include <netinet/in.h>
#include <stddef.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <unistd.h>

#include <src/api/cors/cors_fetch.h>

void test_fetch_build_resolve(void);
void test_fetch_write_and_header(void);
void test_fetch_open_socket_blocks(void);
void test_fetch_open_socket_allows_public(void);
void test_fetch_map_result(void);

static void fill_ipv4(struct curl_sockaddr *slot, uint32_t host_order) {
    struct sockaddr_in in4;

    memset(slot, 0, sizeof(*slot));
    memset(&in4, 0, sizeof(in4));
    in4.sin_family = AF_INET;
    in4.sin_addr.s_addr = htonl(host_order);
    slot->family = AF_INET;
    slot->socktype = SOCK_STREAM;
    slot->protocol = IPPROTO_TCP;
    slot->addrlen = (unsigned int)sizeof(in4);
    memcpy(&slot->addr, &in4, sizeof(in4));
}

void setUp(void) {
}

void tearDown(void) {
}

void test_fetch_build_resolve(void) {
    CorsTarget target;
    char line[128];

    memset(&target, 0, sizeof(target));
    strcpy(target.host, "cdn.example");
    strcpy(target.pin, "1.1.1.1");
    target.port = 443;
    TEST_ASSERT_TRUE(cors_fetch_build_resolve(&target, line, sizeof(line)));
    TEST_ASSERT_EQUAL_STRING("cdn.example:443:1.1.1.1", line);

    memset(&target, 0, sizeof(target));
    strcpy(target.host, "2001:4860:4860::8888");
    strcpy(target.pin, "2001:4860:4860::8888");
    target.port = 443;
    target.host_is_ipv6 = true;
    target.pin_is_ipv6 = true;
    TEST_ASSERT_TRUE(cors_fetch_build_resolve(&target, line, sizeof(line)));
    TEST_ASSERT_EQUAL_STRING("[2001:4860:4860::8888]:443:[2001:4860:4860::8888]", line);

    memset(&target, 0, sizeof(target));
    strcpy(target.host, "example.com");
    strcpy(target.pin, "2001:4860:4860::8888");
    target.port = 443;
    target.pin_is_ipv6 = true;
    TEST_ASSERT_TRUE(cors_fetch_build_resolve(&target, line, sizeof(line)));
    TEST_ASSERT_EQUAL_STRING("example.com:443:[2001:4860:4860::8888]", line);
}

void test_fetch_write_and_header(void) {
    CorsFetchBuf buf;
    char payload[] = "hi";
    char type_line[] = "Content-Type: image/JPEG\r\n";
    char html_line[] = "Content-Type: text/html\r\n";
    char length_line[] = "Content-Length: 999999999999\r\n";
    char status_line[] = "HTTP/1.1 200 OK\r\n";
    size_t n;

    memset(&buf, 0, sizeof(buf));
    TEST_ASSERT_EQUAL_UINT(2, cors_fetch_write(payload, 1, 2, &buf));
    TEST_ASSERT_EQUAL_UINT(2, buf.len);
    TEST_ASSERT_EQUAL_MEMORY("hi", buf.body, 2);

    buf.len = CORS_PROXY_MAX_BYTES;
    TEST_ASSERT_EQUAL_UINT(0, cors_fetch_write(payload, 1, 1, &buf));
    TEST_ASSERT_TRUE(buf.too_big);
    free(buf.body);
    buf.body = NULL;

    memset(&buf, 0, sizeof(buf));
    n = strlen(type_line);
    TEST_ASSERT_EQUAL_UINT(n, cors_fetch_header(type_line, 1, n, &buf));
    TEST_ASSERT_TRUE(buf.saw_type);
    TEST_ASSERT_EQUAL_STRING("image/jpeg", buf.content_type);

    n = strlen(status_line);
    TEST_ASSERT_EQUAL_UINT(n, cors_fetch_header(status_line, 1, n, &buf));
    TEST_ASSERT_FALSE(buf.saw_type);
    TEST_ASSERT_EQUAL_STRING("", buf.content_type);

    n = strlen(html_line);
    TEST_ASSERT_EQUAL_UINT(0, cors_fetch_header(html_line, 1, n, &buf));
    TEST_ASSERT_TRUE(buf.bad_type);

    memset(&buf, 0, sizeof(buf));
    n = strlen(length_line);
    TEST_ASSERT_EQUAL_UINT(0, cors_fetch_header(length_line, 1, n, &buf));
    TEST_ASSERT_TRUE(buf.too_big);
}

void test_fetch_open_socket_blocks(void) {
    union {
        struct curl_sockaddr sa;
        unsigned char raw[sizeof(struct curl_sockaddr) + 64];
    } slot;
    struct sockaddr_in6 in6;
    CorsFetchBuf buf;
    struct curl_sockaddr v4;

    memset(&buf, 0, sizeof(buf));
    fill_ipv4(&v4, 0x7f000001u);
    TEST_ASSERT_EQUAL_INT(CURL_SOCKET_BAD, cors_fetch_open_socket(&buf, CURLSOCKTYPE_IPCXN, &v4));
    TEST_ASSERT_TRUE(buf.blocked_connect);

    memset(&buf, 0, sizeof(buf));
    memset(&slot, 0, sizeof(slot));
    memset(&in6, 0, sizeof(in6));
    in6.sin6_family = AF_INET6;
    in6.sin6_addr.s6_addr[15] = 1;
    slot.sa.family = AF_INET6;
    slot.sa.socktype = SOCK_STREAM;
    slot.sa.protocol = IPPROTO_TCP;
    slot.sa.addrlen = (unsigned int)sizeof(in6);
    memcpy(slot.raw + offsetof(struct curl_sockaddr, addr), &in6, sizeof(in6));
    TEST_ASSERT_EQUAL_INT(CURL_SOCKET_BAD,
                          cors_fetch_open_socket(&buf, CURLSOCKTYPE_IPCXN, &slot.sa));
    TEST_ASSERT_TRUE(buf.blocked_connect);
}

void test_fetch_open_socket_allows_public(void) {
    CorsFetchBuf buf;
    struct curl_sockaddr v4;
    curl_socket_t fd;

    /* socket() is not mocked for this object. The call creates an fd and does not connect. */
    memset(&buf, 0, sizeof(buf));
    fill_ipv4(&v4, 0x08080808u);
    fd = cors_fetch_open_socket(&buf, CURLSOCKTYPE_IPCXN, &v4);
    TEST_ASSERT_NOT_EQUAL(CURL_SOCKET_BAD, fd);
    TEST_ASSERT_FALSE(buf.blocked_connect);
    if (fd != CURL_SOCKET_BAD) {
        close((int)fd);
    }
}

void test_fetch_map_result(void) {
    CorsFetchBuf buf;
    CorsFetchResult result;
    CorsTarget target;
    unsigned char *owned;

    memset(&target, 0, sizeof(target));
    strcpy(target.host, "1.1.1.1");

    memset(&buf, 0, sizeof(buf));
    memset(&result, 0, sizeof(result));
    buf.bad_type = true;
    buf.too_big = true;
    TEST_ASSERT_FALSE(cors_fetch_map_result(&buf, CURLE_OK, 200, &target, &result));
    TEST_ASSERT_EQUAL(MHD_HTTP_UNSUPPORTED_MEDIA_TYPE, result.http_status);

    memset(&buf, 0, sizeof(buf));
    memset(&result, 0, sizeof(result));
    TEST_ASSERT_FALSE(cors_fetch_map_result(&buf, CURLE_FILESIZE_EXCEEDED, 200, &target, &result));
    TEST_ASSERT_EQUAL(MHD_HTTP_CONTENT_TOO_LARGE, result.http_status);

    memset(&buf, 0, sizeof(buf));
    memset(&result, 0, sizeof(result));
    buf.blocked_connect = true;
    TEST_ASSERT_FALSE(cors_fetch_map_result(&buf, CURLE_COULDNT_CONNECT, 0, &target, &result));
    TEST_ASSERT_EQUAL(MHD_HTTP_FORBIDDEN, result.http_status);

    memset(&buf, 0, sizeof(buf));
    memset(&result, 0, sizeof(result));
    buf.alloc_failed = true;
    TEST_ASSERT_FALSE(cors_fetch_map_result(&buf, CURLE_OK, 200, &target, &result));
    TEST_ASSERT_EQUAL(MHD_HTTP_INTERNAL_SERVER_ERROR, result.http_status);

    memset(&buf, 0, sizeof(buf));
    memset(&result, 0, sizeof(result));
    TEST_ASSERT_FALSE(cors_fetch_map_result(&buf, CURLE_OPERATION_TIMEDOUT, 0, &target, &result));
    TEST_ASSERT_EQUAL(MHD_HTTP_GATEWAY_TIMEOUT, result.http_status);

    memset(&buf, 0, sizeof(buf));
    memset(&result, 0, sizeof(result));
    TEST_ASSERT_FALSE(cors_fetch_map_result(&buf, CURLE_COULDNT_CONNECT, 0, &target, &result));
    TEST_ASSERT_EQUAL(MHD_HTTP_BAD_GATEWAY, result.http_status);
    TEST_ASSERT_EQUAL_STRING("The target request failed", result.message);

    memset(&buf, 0, sizeof(buf));
    memset(&result, 0, sizeof(result));
    TEST_ASSERT_FALSE(cors_fetch_map_result(&buf, CURLE_OK, 302, &target, &result));
    TEST_ASSERT_EQUAL_STRING("The target returned a redirect", result.message);

    memset(&buf, 0, sizeof(buf));
    memset(&result, 0, sizeof(result));
    TEST_ASSERT_FALSE(cors_fetch_map_result(&buf, CURLE_OK, 404, &target, &result));
    TEST_ASSERT_EQUAL_STRING("The target returned an error", result.message);

    memset(&buf, 0, sizeof(buf));
    memset(&result, 0, sizeof(result));
    TEST_ASSERT_FALSE(cors_fetch_map_result(&buf, CURLE_OK, 200, &target, &result));
    TEST_ASSERT_EQUAL(MHD_HTTP_UNSUPPORTED_MEDIA_TYPE, result.http_status);

    memset(&buf, 0, sizeof(buf));
    memset(&result, 0, sizeof(result));
    owned = malloc(3);
    TEST_ASSERT_NOT_NULL(owned);
    memcpy(owned, "png", 3);
    buf.body = owned;
    buf.len = 3;
    buf.saw_type = true;
    strcpy(buf.content_type, "image/png");
    TEST_ASSERT_TRUE(cors_fetch_map_result(&buf, CURLE_OK, 200, &target, &result));
    TEST_ASSERT_EQUAL(MHD_HTTP_OK, result.http_status);
    TEST_ASSERT_EQUAL_PTR(owned, result.body);
    TEST_ASSERT_EQUAL_UINT(3, result.body_len);
    TEST_ASSERT_EQUAL_STRING("image/png", result.content_type);
    TEST_ASSERT_NULL(buf.body);
    cors_fetch_result_clear(&result);
}

int main(void) {
    UNITY_BEGIN();
    RUN_TEST(test_fetch_build_resolve);
    RUN_TEST(test_fetch_write_and_header);
    RUN_TEST(test_fetch_open_socket_blocks);
    RUN_TEST(test_fetch_open_socket_allows_public);
    RUN_TEST(test_fetch_map_result);
    return UNITY_END();
}
