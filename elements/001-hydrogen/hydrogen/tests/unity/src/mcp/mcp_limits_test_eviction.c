/*
 * Unity Test File: MCP limiter eviction, warnings, and identity
 */

#include <src/hydrogen.h>
#include <unity.h>

#include <pthread.h>
#include <string.h>

#include <unity/mocks/mock_logging.h>
#include <src/mcp/mcp_limits.h>
#include <src/config/config_mcp.h>

static AppConfig *saved_app = NULL;
static MCPConfig cfg;
static long long fake_now = 0;
static char k_client[] = "caller-secret";
static char k_a[] = "client-a";
static char k_b[] = "client-b";
static char k_empty[] = "";

static long long fake_clock(void) {
    return fake_now;
}

void test_limiter_lifecycle(void);
void test_limiter_default_exceeds_old_limit(void);
void test_limiter_fill_and_idle_evict(void);
void test_limiter_expired_same_caller(void);
void test_limiter_lru_order(void);
void test_limiter_refused_attempt_updates_lru(void);
void test_limiter_extended_refill(void);
void test_limiter_slot_create_links_lru(void);
void test_limiter_inflight_protected(void);
void test_limiter_rate_only_active_protected(void);
void test_limiter_release_restarts_idle_time(void);
void test_limiter_all_active(void);
void test_limiter_key_identity(void);
void test_limiter_429_unchanged(void);
void test_limiter_warning_rate_limited(void);
void test_limiter_allocation_failure(void);
void test_limiter_concurrent(void);

static void prepare_cfg(int slots, int max_in, int rate, int burst) {
    cleanup_mcp_config(&cfg);
    memset(&cfg, 0, sizeof(cfg));
    mcp_config_apply_defaults(&cfg);
    cfg.ConnectionMaxInFlight = max_in;
    cfg.ConnectionRatePerMinute = rate;
    cfg.ConnectionRateBurst = burst;
    cfg.LimiterSlots = slots;
}

static void reinit(int slots) {
    fake_now = 1000000;
    TEST_ASSERT_TRUE(mcp_limit_init(slots));
}

static int reserve_user(McpAuthResult *auth, int user, char *client,
                        int *retry, const char **reason) {
    memset(auth, 0, sizeof(*auth));
    auth->user_id = user;
    auth->is_pat = true;
    auth->client_id = client;
    return mcp_limit_reserve(&cfg, auth, retry, reason) ? 1 : 0;
}

static void touch_user(int user) {
    McpAuthResult auth;
    int retry = 0;
    const char *reason = NULL;

    TEST_ASSERT_EQUAL_INT(1, reserve_user(&auth, user, k_client, &retry, &reason));
    mcp_limit_release(&auth);
}

static void assert_here(int user, const char *client, int expect) {
    McpLimitEntry entry;
    int found = mcp_limit_inspect(user, "pat", client, &entry) ? 1 : 0;

    TEST_ASSERT_EQUAL_INT(expect, found);
}

static void assert_counts(int used, unsigned long long lru, unsigned long long idle) {
    McpLimitSnapshot snap;

    mcp_limit_snapshot(&snap);
    TEST_ASSERT_EQUAL_INT(used, snap.used);
    TEST_ASSERT_EQUAL_UINT64(lru, snap.lru_evictions);
    TEST_ASSERT_EQUAL_UINT64(idle, snap.idle_evictions);
    TEST_ASSERT_TRUE(mcp_limit_validate());
}

void setUp(void) {
    saved_app = app_config;
    app_config = NULL;
    mcp_limit_reset();
    fake_now = 1000000;
    mcp_limit_set_clock(fake_clock);
    prepare_cfg(128, 2, 0, 0);
    TEST_ASSERT_TRUE(mcp_limit_init(128));
    mock_logging_reset_all();
}

void tearDown(void) {
    app_config = saved_app;
    mcp_limit_reset();
    mcp_limit_set_clock(NULL);
    cleanup_mcp_config(&cfg);
}

void test_limiter_lifecycle(void) {
    McpLimitSnapshot snap;
    McpAuthResult auth;
    int retry = 0;
    const char *reason = NULL;

    mcp_limit_reset();
    mcp_limit_snapshot(&snap);
    TEST_ASSERT_EQUAL_INT(0, snap.capacity);
    TEST_ASSERT_TRUE(mcp_limit_ensure(NULL));
    mcp_limit_snapshot(&snap);
    TEST_ASSERT_EQUAL_INT(32768, snap.capacity);
    touch_user(1);
    cfg.LimiterSlots = 128;
    TEST_ASSERT_TRUE(mcp_limit_ensure(&cfg));
    mcp_limit_snapshot(&snap);
    TEST_ASSERT_EQUAL_INT(32768, snap.capacity);
    assert_here(1, k_client, 1);
    TEST_ASSERT_TRUE(mcp_limit_init(128));
    TEST_ASSERT_TRUE(mcp_limit_init(65536));
    TEST_ASSERT_FALSE(mcp_limit_init(127));
    mcp_limit_snapshot(&snap);
    TEST_ASSERT_EQUAL_INT(0, snap.capacity);
    TEST_ASSERT_FALSE(mcp_limit_init(65537));
    mcp_limit_snapshot(&snap);
    TEST_ASSERT_EQUAL_INT(0, snap.capacity);
    mcp_limit_reset();
    mcp_limit_reset();
    cfg.LimiterSlots = 256;
    TEST_ASSERT_EQUAL_INT(1, reserve_user(&auth, 7, k_client, &retry, &reason));
    mcp_limit_release(&auth);
    mcp_limit_snapshot(&snap);
    TEST_ASSERT_EQUAL_INT(256, snap.capacity);
    TEST_ASSERT_TRUE(mcp_limit_validate());
}

void test_limiter_default_exceeds_old_limit(void) {
    McpLimitSnapshot snap;
    int user;

    prepare_cfg(0, 0, 10000, 0);
    fake_now = 1000000;
    TEST_ASSERT_TRUE(mcp_limit_init(0));
    for (user = 1; user <= 32768; user++) {
        touch_user(user);
    }
    mcp_limit_snapshot(&snap);
    TEST_ASSERT_EQUAL_INT(32768, snap.capacity);
    TEST_ASSERT_EQUAL_INT(32768, snap.used);
    TEST_ASSERT_EQUAL_UINT64(0u, snap.lru_evictions);
    assert_here(1, k_client, 1);
    touch_user(32769);
    assert_here(1, k_client, 0);
    assert_here(2, k_client, 1);
    assert_counts(32768, 1u, 0u);
}

void test_limiter_fill_and_idle_evict(void) {
    int user;

    for (user = 1; user <= 128; user++) {
        touch_user(user);
    }
    fake_now += 599999;
    assert_here(1, k_client, 1);
    assert_here(128, k_client, 1);
    touch_user(129);
    assert_here(1, k_client, 0);
    assert_here(2, k_client, 1);
    assert_counts(128, 1u, 0u);

    reinit(128);
    touch_user(1);
    touch_user(2);
    touch_user(3);
    fake_now += 600000;
    touch_user(4);
    assert_here(1, k_client, 0);
    assert_here(2, k_client, 0);
    assert_here(3, k_client, 0);
    assert_here(4, k_client, 1);
    assert_counts(1, 0u, 3u);
}

void test_limiter_expired_same_caller(void) {
    McpLimitEntry entry;

    touch_user(1);
    fake_now = 1599999;
    touch_user(2);
    assert_here(1, k_client, 1);
    TEST_ASSERT_TRUE(mcp_limit_inspect(1, "pat", k_client, &entry));
    TEST_ASSERT_EQUAL_INT(1000000, (int)entry.active_ms);
    TEST_ASSERT_EQUAL_INT(599999, (int)(fake_now - entry.active_ms));
    fake_now = 1600000;
    touch_user(1);
    assert_here(1, k_client, 1);
    assert_here(2, k_client, 1);
    assert_counts(2, 0u, 1u);
}

void test_limiter_lru_order(void) {
    int user;

    for (user = 1; user <= 128; user++) {
        touch_user(user);
    }
    touch_user(1);
    touch_user(129);
    assert_here(2, k_client, 0);
    assert_here(1, k_client, 1);
    touch_user(130);
    assert_here(3, k_client, 0);
    assert_here(1, k_client, 1);
    assert_counts(128, 2u, 0u);
}

void test_limiter_refused_attempt_updates_lru(void) {
    McpAuthResult auth;
    int retry = 0;
    const char *reason = NULL;
    int user;

    cfg.ConnectionRatePerMinute = 1;
    cfg.ConnectionRateBurst = 1;
    for (user = 1; user <= 128; user++) {
        touch_user(user);
    }
    TEST_ASSERT_EQUAL_INT(0, reserve_user(&auth, 1, k_client, &retry, &reason));
    TEST_ASSERT_EQUAL_STRING("rate", reason);
    TEST_ASSERT_EQUAL_INT(60, retry);
    touch_user(129);
    assert_here(2, k_client, 0);
    assert_here(1, k_client, 1);
    retry = 0;
    reason = NULL;
    TEST_ASSERT_EQUAL_INT(0, reserve_user(&auth, 1, k_client, &retry, &reason));
    TEST_ASSERT_EQUAL_STRING("rate", reason);
    TEST_ASSERT_EQUAL_INT(60, retry);
}

void test_limiter_extended_refill(void) {
    int user;

    cfg.ConnectionRatePerMinute = 1;
    cfg.ConnectionRateBurst = 20;
    touch_user(1);
    fake_now += 1199999;
    touch_user(2);
    assert_here(1, k_client, 1);
    fake_now += 1;
    for (user = 3; user <= 128; user++) {
        touch_user(user);
    }
    /* Free slots remained, so caller 1 is still present at 1200000 ms. */
    assert_here(1, k_client, 1);
    touch_user(129);
    assert_here(1, k_client, 0);
    assert_here(2, k_client, 1);
    assert_here(129, k_client, 1);
    assert_counts(128, 0u, 1u);
}

void test_limiter_slot_create_links_lru(void) {
    int slot = mcp_limit_slot(9, "pat", k_client, true);

    TEST_ASSERT_GREATER_OR_EQUAL_INT(0, slot);
    TEST_ASSERT_TRUE(mcp_limit_validate());
    assert_here(9, k_client, 1);
}

void test_limiter_inflight_protected(void) {
    McpAuthResult first;
    McpAuthResult second;
    McpAuthResult other;
    McpLimitEntry entry;
    int retry = 0;
    const char *reason = NULL;
    int user;

    TEST_ASSERT_EQUAL_INT(1, reserve_user(&first, 1, k_client, &retry, &reason));
    TEST_ASSERT_EQUAL_INT(1, reserve_user(&second, 1, k_client, &retry, &reason));
    TEST_ASSERT_EQUAL_INT(1, reserve_user(&other, 2, k_client, &retry, &reason));
    for (user = 3; user <= 128; user++) {
        touch_user(user);
    }
    touch_user(129);
    assert_here(3, k_client, 0);
    assert_here(1, k_client, 1);
    assert_here(2, k_client, 1);
    mcp_limit_release(&first);
    TEST_ASSERT_TRUE(mcp_limit_inspect(1, "pat", k_client, &entry));
    TEST_ASSERT_EQUAL_INT(1, entry.in_flight);
    TEST_ASSERT_EQUAL_INT(1, entry.active_requests);
    mcp_limit_release(&second);
    TEST_ASSERT_TRUE(mcp_limit_inspect(1, "pat", k_client, &entry));
    TEST_ASSERT_EQUAL_INT(0, entry.in_flight);
    TEST_ASSERT_EQUAL_INT(0, entry.active_requests);
    mcp_limit_release(&first);
    TEST_ASSERT_TRUE(mcp_limit_inspect(1, "pat", k_client, &entry));
    TEST_ASSERT_EQUAL_INT(0, entry.active_requests);
    mcp_limit_release(&other);

    reinit(128);
    TEST_ASSERT_EQUAL_INT(1, reserve_user(&first, 1, k_client, &retry, &reason));
    TEST_ASSERT_EQUAL_INT(1, reserve_user(&other, 2, k_client, &retry, &reason));
    fake_now += 600000;
    touch_user(3);
    assert_here(1, k_client, 1);
    assert_here(2, k_client, 1);
    mcp_limit_release(&first);
    mcp_limit_release(&other);
}

void test_limiter_rate_only_active_protected(void) {
    McpAuthResult auth;
    McpLimitEntry entry;
    int retry = 0;
    const char *reason = NULL;
    int user;

    cfg.ConnectionMaxInFlight = 0;
    cfg.ConnectionRatePerMinute = 10000;
    TEST_ASSERT_EQUAL_INT(1, reserve_user(&auth, 1, k_client, &retry, &reason));
    TEST_ASSERT_TRUE(mcp_limit_inspect(1, "pat", k_client, &entry));
    TEST_ASSERT_EQUAL_INT(0, entry.in_flight);
    TEST_ASSERT_EQUAL_INT(1, entry.active_requests);
    for (user = 2; user <= 128; user++) {
        touch_user(user);
    }
    touch_user(129);
    assert_here(1, k_client, 1);
    assert_here(2, k_client, 0);
    mcp_limit_release(&auth);
    TEST_ASSERT_TRUE(mcp_limit_inspect(1, "pat", k_client, &entry));
    TEST_ASSERT_EQUAL_INT(0, entry.active_requests);
}

void test_limiter_release_restarts_idle_time(void) {
    McpAuthResult auth;
    int retry = 0;
    const char *reason = NULL;

    TEST_ASSERT_EQUAL_INT(1, reserve_user(&auth, 1, k_client, &retry, &reason));
    fake_now += 700000;
    mcp_limit_release(&auth);
    fake_now += 599999;
    touch_user(2);
    assert_here(1, k_client, 1);
    fake_now += 60000;
    touch_user(3);
    assert_here(1, k_client, 0);
    assert_here(2, k_client, 1);
}

void test_limiter_all_active(void) {
    static McpAuthResult held[128];
    int i;
    int retry = 0;
    const char *reason = NULL;

    for (i = 0; i < 128; i++) {
        TEST_ASSERT_EQUAL_INT(1, reserve_user(&held[i], i + 1, k_client, &retry, &reason));
    }
    mcp_limit_release(&held[63]);
    touch_user(129);
    assert_here(64, k_client, 0);
    assert_here(1, k_client, 1);
    assert_here(63, k_client, 1);
    assert_here(65, k_client, 1);
    for (i = 0; i < 128; i++) {
        mcp_limit_release(&held[i]);
    }
}

void test_limiter_key_identity(void) {
    static AppConfig account_app;
    McpAuthResult a;
    McpAuthResult b;
    McpLimitEntry entry;
    int retry = 0;
    const char *reason = NULL;

    TEST_ASSERT_EQUAL_INT(1, reserve_user(&a, 5, k_a, &retry, &reason));
    TEST_ASSERT_EQUAL_INT(1, reserve_user(&b, 5, k_b, &retry, &reason));
    TEST_ASSERT_TRUE(mcp_limit_inspect(5, "pat", k_a, &entry));
    TEST_ASSERT_EQUAL_INT(1, entry.in_flight);
    TEST_ASSERT_TRUE(mcp_limit_inspect(5, "pat", k_b, &entry));
    TEST_ASSERT_EQUAL_INT(1, entry.in_flight);
    assert_counts(2, 0u, 0u);
    mcp_limit_release(&a);
    mcp_limit_release(&b);

    reinit(128);
    memset(&a, 0, sizeof(a));
    a.user_id = 5;
    a.is_pat = true;
    a.client_id = k_a;
    TEST_ASSERT_TRUE(mcp_limit_reserve(&cfg, &a, &retry, &reason));
    memset(&b, 0, sizeof(b));
    b.user_id = 5;
    b.is_pat = false;
    b.kind = MCP_AUTH_KIND_OIDC_IDP;
    b.client_id = k_a;
    TEST_ASSERT_TRUE(mcp_limit_reserve(&cfg, &b, &retry, &reason));
    TEST_ASSERT_TRUE(mcp_limit_inspect(5, "pat", k_a, &entry));
    TEST_ASSERT_TRUE(mcp_limit_inspect(5, "oidc_idp", k_a, &entry));
    assert_counts(2, 0u, 0u);
    mcp_limit_release(&a);
    mcp_limit_release(&b);

    reinit(128);
    free(cfg.ConnectionLimitScope);
    cfg.ConnectionLimitScope = strdup("account");
    TEST_ASSERT_NOT_NULL(cfg.ConnectionLimitScope);
    memset(&account_app, 0, sizeof(account_app));
    account_app.mcp = cfg;
    app_config = &account_app;
    TEST_ASSERT_EQUAL_INT(1, reserve_user(&a, 5, k_a, &retry, &reason));
    TEST_ASSERT_EQUAL_INT(1, reserve_user(&b, 5, k_b, &retry, &reason));
    TEST_ASSERT_TRUE(mcp_limit_inspect(5, "pat", "", &entry));
    TEST_ASSERT_EQUAL_INT(2, entry.in_flight);
    TEST_ASSERT_FALSE(mcp_limit_inspect(5, "pat", k_a, &entry));
    mcp_limit_release(&a);
    mcp_limit_release(&b);
    TEST_ASSERT_TRUE(mcp_limit_inspect(5, "pat", "", &entry));
    TEST_ASSERT_EQUAL_INT(0, entry.in_flight);

    reinit(128);
    free(cfg.ConnectionLimitScope);
    cfg.ConnectionLimitScope = strdup("account_client");
    TEST_ASSERT_NOT_NULL(cfg.ConnectionLimitScope);
    account_app.mcp = cfg;
    TEST_ASSERT_EQUAL_INT(1, reserve_user(&a, 8, NULL, &retry, &reason));
    TEST_ASSERT_EQUAL_INT(1, reserve_user(&b, 8, k_empty, &retry, &reason));
    TEST_ASSERT_TRUE(mcp_limit_inspect(8, "pat", "", &entry));
    TEST_ASSERT_EQUAL_INT(2, entry.in_flight);
    assert_counts(1, 0u, 0u);
    mcp_limit_release(&a);
    mcp_limit_release(&b);
}

void test_limiter_429_unchanged(void) {
    McpAuthResult auth;
    McpAuthResult again;
    McpLimitSnapshot before;
    char *body = NULL;
    int retry = 0;
    const char *reason = NULL;

    cfg.ConnectionMaxInFlight = 1;
    TEST_ASSERT_EQUAL_INT(1, reserve_user(&auth, 1, k_client, &retry, &reason));
    TEST_ASSERT_EQUAL_INT(0, reserve_user(&again, 1, k_client, &retry, &reason));
    TEST_ASSERT_EQUAL_STRING("concurrency", reason);
    TEST_ASSERT_EQUAL_INT(1, retry);
    body = mcp_limit_rate_body(reason, retry);
    TEST_ASSERT_EQUAL_STRING(
        "{\"error\":\"rate_limited\",\"reason\":\"concurrency\",\"retry_after\":1}", body);
    free(body);
    mcp_limit_release(&auth);

    cfg.ConnectionRatePerMinute = 1;
    cfg.ConnectionRateBurst = 1;
    touch_user(2);
    TEST_ASSERT_EQUAL_INT(0, reserve_user(&auth, 2, k_client, &retry, &reason));
    TEST_ASSERT_EQUAL_STRING("rate", reason);
    TEST_ASSERT_EQUAL_INT(60, retry);
    body = mcp_limit_rate_body(reason, retry);
    TEST_ASSERT_EQUAL_STRING(
        "{\"error\":\"rate_limited\",\"reason\":\"rate\",\"retry_after\":60}", body);
    free(body);
    fake_now += 60000;
    TEST_ASSERT_EQUAL_INT(1, reserve_user(&auth, 2, k_client, &retry, &reason));
    mcp_limit_release(&auth);

    cfg.ConnectionMaxInFlight = 0;
    cfg.ConnectionRatePerMinute = 0;
    mcp_limit_snapshot(&before);
    TEST_ASSERT_EQUAL_INT(2, before.used);
    TEST_ASSERT_EQUAL_INT(1, reserve_user(&auth, 99, k_client, &retry, &reason));
    assert_here(99, k_client, 0);
    {
        McpLimitSnapshot after;

        mcp_limit_snapshot(&after);
        TEST_ASSERT_EQUAL_INT(before.used, after.used);
    }
}

void test_limiter_warning_rate_limited(void) {
    McpLimitSnapshot snap;
    int user;

    for (user = 1; user <= 115; user++) {
        touch_user(user);
    }
    TEST_ASSERT_EQUAL_INT(0, mock_logging_get_call_count());
    TEST_ASSERT_FALSE(mock_logging_message_contains("caller-secret"));
    touch_user(116);
    TEST_ASSERT_TRUE(mock_logging_message_contains("reason=high"));
    TEST_ASSERT_TRUE(mock_logging_message_contains("used=116"));
    TEST_ASSERT_TRUE(mock_logging_message_contains("capacity=128"));
    TEST_ASSERT_EQUAL_INT(LOG_LEVEL_ALERT, mock_logging_get_last_priority());
    TEST_ASSERT_FALSE(mock_logging_message_contains("caller-secret"));
    mock_logging_reset_all();
    for (user = 117; user <= 129; user++) {
        touch_user(user);
    }
    TEST_ASSERT_EQUAL_INT(0, mock_logging_get_call_count());
    mcp_limit_snapshot(&snap);
    TEST_ASSERT_EQUAL_UINT64(13u, snap.warnings_suppressed);
    fake_now += 59999;
    touch_user(130);
    TEST_ASSERT_EQUAL_INT(0, mock_logging_get_call_count());
    mcp_limit_snapshot(&snap);
    TEST_ASSERT_EQUAL_UINT64(14u, snap.warnings_suppressed);
    fake_now += 1;
    touch_user(131);
    TEST_ASSERT_TRUE(mock_logging_message_contains("reason=lru"));
    TEST_ASSERT_TRUE(mock_logging_message_contains("suppressed=14"));
    TEST_ASSERT_EQUAL_INT(LOG_LEVEL_ALERT, mock_logging_get_last_priority());
    TEST_ASSERT_FALSE(mock_logging_message_contains("caller-secret"));
}

void test_limiter_allocation_failure(void) {
    McpLimitSnapshot snap;
    McpAuthResult auth;
    int retry = 0;
    const char *reason = NULL;
    int user;

    mcp_limit_reset();
    mcp_limit_set_alloc_failure(1);
    TEST_ASSERT_FALSE(mcp_limit_init(128));
    mcp_limit_snapshot(&snap);
    TEST_ASSERT_EQUAL_INT(0, snap.capacity);
    mcp_limit_set_alloc_failure(2);
    TEST_ASSERT_FALSE(mcp_limit_init(128));
    mcp_limit_snapshot(&snap);
    TEST_ASSERT_EQUAL_INT(0, snap.capacity);
    fake_now = 1000000;
    TEST_ASSERT_TRUE(mcp_limit_init(128));
    for (user = 1; user <= 128; user++) {
        touch_user(user);
    }
    mcp_limit_set_alloc_failure(3);
    TEST_ASSERT_EQUAL_INT(0, reserve_user(&auth, 200, k_client, &retry, &reason));
    TEST_ASSERT_EQUAL_STRING("concurrency", reason);
    TEST_ASSERT_EQUAL_INT(1, retry);
    assert_here(1, k_client, 1);
    assert_here(128, k_client, 1);
    assert_counts(128, 0u, 0u);
}

typedef struct LimiterWorker {
    int over;
} LimiterWorker;

static void *limiter_worker(void *arg) {
    LimiterWorker *worker = (LimiterWorker *)arg;
    int i;

    for (i = 0; i < 2000; i++) {
        McpAuthResult auth;
        McpLimitEntry entry;
        int retry = 0;
        const char *reason = NULL;
        int user = (i % 300) + 1;

        if (reserve_user(&auth, user, k_client, &retry, &reason)) {
            mcp_limit_release(&auth);
        }
        if (reserve_user(&auth, 20000, k_client, &retry, &reason)) {
            if (mcp_limit_inspect(20000, "pat", k_client, &entry) && entry.in_flight > 2) {
                worker->over++;
            }
            mcp_limit_release(&auth);
        }
    }
    return NULL;
}

void test_limiter_concurrent(void) {
    McpAuthResult held;
    McpLimitEntry entry;
    McpLimitSnapshot snap;
    LimiterWorker workers[8];
    pthread_t threads[8];
    int retry = 0;
    const char *reason = NULL;
    int i;

    TEST_ASSERT_EQUAL_INT(1, reserve_user(&held, 10000, k_client, &retry, &reason));
    for (i = 0; i < 8; i++) {
        workers[i].over = 0;
        TEST_ASSERT_EQUAL_INT(0, pthread_create(&threads[i], NULL, limiter_worker, &workers[i]));
    }
    for (i = 0; i < 8; i++) {
        TEST_ASSERT_EQUAL_INT(0, pthread_join(threads[i], NULL));
        TEST_ASSERT_EQUAL_INT(0, workers[i].over);
    }
    TEST_ASSERT_TRUE(mcp_limit_inspect(10000, "pat", k_client, &entry));
    TEST_ASSERT_EQUAL_INT(1, entry.in_flight);
    mcp_limit_release(&held);
    mcp_limit_snapshot(&snap);
    TEST_ASSERT_EQUAL_INT(128, snap.capacity);
    TEST_ASSERT_TRUE(snap.used <= 128);
    TEST_ASSERT_EQUAL_INT(0, snap.active_requests);
    TEST_ASSERT_TRUE(mcp_limit_validate());
}

int main(void) {
    UNITY_BEGIN();
    RUN_TEST(test_limiter_lifecycle);
    RUN_TEST(test_limiter_default_exceeds_old_limit);
    RUN_TEST(test_limiter_fill_and_idle_evict);
    RUN_TEST(test_limiter_expired_same_caller);
    RUN_TEST(test_limiter_lru_order);
    RUN_TEST(test_limiter_refused_attempt_updates_lru);
    RUN_TEST(test_limiter_extended_refill);
    RUN_TEST(test_limiter_slot_create_links_lru);
    RUN_TEST(test_limiter_inflight_protected);
    RUN_TEST(test_limiter_rate_only_active_protected);
    RUN_TEST(test_limiter_release_restarts_idle_time);
    RUN_TEST(test_limiter_all_active);
    RUN_TEST(test_limiter_key_identity);
    RUN_TEST(test_limiter_429_unchanged);
    RUN_TEST(test_limiter_warning_rate_limited);
    RUN_TEST(test_limiter_allocation_failure);
    RUN_TEST(test_limiter_concurrent);
    return UNITY_END();
}
