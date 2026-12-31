#include <src/hydrogen.h>
#include <unity.h>

#include <unity/mocks/mock_libmicrohttpd.h>
#include <unity/mocks/mock_logging.h>
#include <src/mcp/mcp_http.h>
#include <src/mcp/mcp_limits.h>
#include <src/config/config_mcp.h>

static MCPConfig cfg;
static union MHD_DaemonInfo daemon_info;

void test_mcp_start_listen_null(void);
void test_mcp_start_listen_bind_failure(void);
void test_mcp_start_listen_daemon_info_failure(void);
void test_mcp_start_listen_success_pool(void);
void test_mcp_start_listen_invalid_interface(void);
void test_mcp_start_listen_already_listening(void);
void test_mcp_start_listen_ipv6(void);
void test_mcp_start_listen_zero_pool(void);
void test_mcp_fill_bind_addr_null(void);
void test_mcp_start_listen_select_fallback(void);
void test_mcp_start_listen_limiter_alloc_failure(void);

static void apply_ok_cfg(void) {
    memset(&cfg, 0, sizeof(cfg));
    mcp_config_apply_defaults(&cfg);
    cfg.Enabled = true;
    cfg.ThreadPoolSize = 6;
}

void setUp(void) {
    mcp_limit_reset();
    mock_mhd_reset_all();
    mock_logging_reset_all();
    apply_ok_cfg();
    memset(&daemon_info, 0, sizeof(daemon_info));
    daemon_info.port = 3100;
}

void tearDown(void) {
    mcp_stop_listen();
    mcp_limit_reset();
    cleanup_mcp_config(&cfg);
    mock_mhd_reset_all();
}

void test_mcp_start_listen_null(void) {
    TEST_ASSERT_FALSE(mcp_start_listen(NULL));
}

void test_mcp_start_listen_bind_failure(void) {
    McpLimitSnapshot snap;

    mock_mhd_set_start_daemon_should_fail(true);
    TEST_ASSERT_FALSE(mcp_start_listen(&cfg));
    TEST_ASSERT_FALSE(mcp_is_listening());
    mcp_limit_snapshot(&snap);
    TEST_ASSERT_EQUAL_INT(0, snap.capacity);
}

void test_mcp_start_listen_daemon_info_failure(void) {
    McpLimitSnapshot snap;

    TEST_ASSERT_FALSE(mcp_start_listen(&cfg));
    TEST_ASSERT_FALSE(mcp_is_listening());
    mcp_limit_snapshot(&snap);
    TEST_ASSERT_EQUAL_INT(0, snap.capacity);
}

void test_mcp_start_listen_success_pool(void) {
    McpLimitSnapshot snap;

    cfg.LimiterSlots = 256;
    mock_mhd_set_daemon_info_result(&daemon_info);
    TEST_ASSERT_TRUE(mcp_start_listen(&cfg));
    mcp_limit_snapshot(&snap);
    TEST_ASSERT_EQUAL_INT(256, snap.capacity);
    TEST_ASSERT_TRUE(mcp_is_listening());
    TEST_ASSERT_EQUAL(6, mcp_http_thread_pool_size());
    TEST_ASSERT_TRUE((mock_mhd_get_last_daemon_flags() & MHD_USE_EPOLL) != 0);
    TEST_ASSERT_EQUAL(1000, mock_mhd_get_last_connection_limit());
    TEST_ASSERT_EQUAL(1000, mock_mhd_get_last_per_ip_limit());
    TEST_ASSERT_EQUAL(300, mock_mhd_get_last_connection_timeout());
    TEST_ASSERT_TRUE(mock_logging_message_contains("MCP polling mode: epoll"));
    TEST_ASSERT_TRUE(mock_logging_message_contains(
        "MCP connection limits: max 1000, per IP 1000, idle timeout 300 s"));
    mcp_stop_listen();
    TEST_ASSERT_FALSE(mcp_is_listening());
    TEST_ASSERT_EQUAL(0, mcp_http_thread_pool_size());
    mcp_limit_snapshot(&snap);
    TEST_ASSERT_EQUAL_INT(256, snap.capacity);
}

void test_mcp_start_listen_limiter_alloc_failure(void) {
    McpLimitSnapshot snap;

    mcp_limit_set_alloc_failure(1);
    TEST_ASSERT_FALSE(mcp_start_listen(&cfg));
    TEST_ASSERT_FALSE(mcp_is_listening());
    mcp_limit_snapshot(&snap);
    TEST_ASSERT_EQUAL_INT(0, snap.capacity);
    TEST_ASSERT_TRUE(mock_logging_message_contains(
        "Cannot listen: MCP limiter allocation failed for 32768 slots"));
}

void test_mcp_start_listen_invalid_interface(void) {
    free(cfg.Interface);
    cfg.Interface = strdup("not-an-ip");
    TEST_ASSERT_FALSE(mcp_start_listen(&cfg));
}

void test_mcp_start_listen_already_listening(void) {
    mock_mhd_set_daemon_info_result(&daemon_info);
    TEST_ASSERT_TRUE(mcp_start_listen(&cfg));
    TEST_ASSERT_FALSE(mcp_start_listen(&cfg));
    TEST_ASSERT_TRUE(mcp_is_listening());
}

void test_mcp_start_listen_ipv6(void) {
    free(cfg.Interface);
    cfg.Interface = strdup("::1");
    mock_mhd_set_daemon_info_result(&daemon_info);
    TEST_ASSERT_TRUE(mcp_start_listen(&cfg));
    TEST_ASSERT_TRUE(mcp_is_listening());
}

void test_mcp_start_listen_zero_pool(void) {
    cfg.ThreadPoolSize = 0;
    mock_mhd_set_daemon_info_result(&daemon_info);
    TEST_ASSERT_TRUE(mcp_start_listen(&cfg));
    TEST_ASSERT_EQUAL(1, mcp_http_thread_pool_size());
}

void test_mcp_start_listen_select_fallback(void) {
    cfg.MaxConnections = 10;
    cfg.MaxConnectionsPerIP = 3;
    cfg.ConnectionTimeout = 0;
    mock_mhd_set_epoll_supported(false);
    mock_mhd_set_daemon_info_result(&daemon_info);
    TEST_ASSERT_TRUE(mcp_start_listen(&cfg));
    TEST_ASSERT_EQUAL(0, mock_mhd_get_last_daemon_flags() & MHD_USE_EPOLL);
    TEST_ASSERT_TRUE((mock_mhd_get_last_daemon_flags() & MHD_USE_INTERNAL_POLLING_THREAD) != 0);
    TEST_ASSERT_TRUE((mock_mhd_get_last_daemon_flags() & MHD_ALLOW_SUSPEND_RESUME) != 0);
    TEST_ASSERT_EQUAL(10, mock_mhd_get_last_connection_limit());
    TEST_ASSERT_EQUAL(3, mock_mhd_get_last_per_ip_limit());
    TEST_ASSERT_EQUAL(0, mock_mhd_get_last_connection_timeout());
    TEST_ASSERT_TRUE(mock_logging_message_contains("MCP polling mode: select"));
    TEST_ASSERT_FALSE(mock_logging_message_contains("MCP polling mode: epoll"));
    TEST_ASSERT_TRUE(mock_logging_message_contains("idle timeout 0 s"));
}

void test_mcp_fill_bind_addr_null(void) {
    struct sockaddr_storage addr;
    TEST_ASSERT_FALSE(mcp_fill_bind_addr(NULL, NULL));
    TEST_ASSERT_FALSE(mcp_fill_bind_addr(NULL, &addr));
    TEST_ASSERT_FALSE(mcp_fill_bind_addr(&cfg, NULL));
}

int main(void) {
    UNITY_BEGIN();
    RUN_TEST(test_mcp_start_listen_null);
    RUN_TEST(test_mcp_start_listen_bind_failure);
    RUN_TEST(test_mcp_start_listen_daemon_info_failure);
    RUN_TEST(test_mcp_start_listen_success_pool);
    RUN_TEST(test_mcp_start_listen_invalid_interface);
    RUN_TEST(test_mcp_start_listen_already_listening);
    RUN_TEST(test_mcp_start_listen_ipv6);
    RUN_TEST(test_mcp_start_listen_zero_pool);
    RUN_TEST(test_mcp_start_listen_select_fallback);
    RUN_TEST(test_mcp_start_listen_limiter_alloc_failure);
    RUN_TEST(test_mcp_fill_bind_addr_null);
    return UNITY_END();
}
