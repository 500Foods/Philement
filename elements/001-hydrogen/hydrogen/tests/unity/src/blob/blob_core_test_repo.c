/*
 * Unity Test File: blob core helpers and repository seam
 *
 * Sniff, id, body, row, space, and inflight helpers, plus the repository seam. Put, get, and probe live in blob_core_test_put.c. The shared fixture is blob_core_test_support.h.
 */

#include <src/hydrogen.h>
#include <unity.h>

#include <src/blob/blob.h>

#include <dirent.h>
#include <fcntl.h>
#include <limits.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

#include "blob_core_test_support.h"

static const char k_text[] = "accounts\n";
static char g_sql_select[] = "select 1";
static char g_queue_medium[] = "medium";
static char g_queue_slow[] = "slow";
static char g_json_rows[] = "[]";
static char g_json_empty[] = "";
static char g_json_bad[] = "{not-json";
static char g_err_duplicate[] = "duplicate key value violates unique constraint 23505";
static char g_err_syntax[] = "syntax error near select";

static DatabaseQueue g_queue;
static QueryTableCache g_cache_obj;
static QueryCacheEntry g_entry;
static QueryResult g_query_result;
static BlobRepoHooks g_hooks;
static bool g_return_queue;
static bool g_return_entry;
static bool g_make_id;
static bool g_submit_ok;
static bool g_result_null;
static int g_wait_rc;
static int g_wait_calls;
static int g_submit_calls;
static int g_seen_timeout;
static int g_seen_hint;
static int g_seen_submit_timeout;
static int g_id_seq;

static DatabaseQueue *hook_get_database(const DatabaseQueueManager *manager, const char *name) {
    if (!name || name[0] == '\0') {
        return NULL;
    }
    if (manager != NULL && manager != global_queue_manager) {
        return NULL;
    }
    if (!g_return_queue) {
        return NULL;
    }
    return &g_queue;
}

static QueryCacheEntry *hook_lookup(const QueryTableCache *cache, int query_ref, const char *label) {
    if (!g_return_entry || !cache || query_ref <= 0 || !label || label[0] == '\0') {
        return NULL;
    }
    return &g_entry;
}

static char *hook_query_id(void) {
    char buf[32];
    int n;

    if (!g_make_id) {
        return NULL;
    }
    g_id_seq++;
    n = snprintf(buf, sizeof(buf), "blob-%d", g_id_seq);
    if (n < 0 || (size_t)n >= sizeof(buf)) {
        return NULL;
    }
    return strdup(buf);
}

static bool hook_submit(const DatabaseQueue *queue, const DatabaseQuery *query) {
    g_submit_calls++;
    if (!queue || !query || !query->query_id || !query->query_template) {
        return false;
    }
    g_seen_hint = query->queue_type_hint;
    g_seen_submit_timeout = query->timeout_seconds;
    return g_submit_ok;
}

static int hook_wait(const PendingQueryResult *pending, const char *label) {
    g_wait_calls++;
    if (!pending || !label || label[0] == '\0') {
        return -1;
    }
    g_seen_timeout = pending->timeout_seconds;
    return g_wait_rc;
}

static QueryResult *hook_result(const PendingQueryResult *pending) {
    if (!pending || g_result_null) {
        return NULL;
    }
    return &g_query_result;
}

static void arm_hooks(void) {
    memset(&g_queue, 0, sizeof(g_queue));
    memset(&g_entry, 0, sizeof(g_entry));
    memset(&g_query_result, 0, sizeof(g_query_result));
    memset(&g_hooks, 0, sizeof(g_hooks));
    g_queue.query_cache = &g_cache_obj;
    g_entry.sql_template = g_sql_select;
    g_entry.queue_type = g_queue_medium;
    g_entry.timeout_seconds = 0;
    g_entry.query_ref = BLOB_QREF_REGISTER;
    g_return_queue = true;
    g_return_entry = true;
    g_make_id = true;
    g_submit_ok = true;
    g_result_null = true;
    g_wait_rc = 0;
    g_wait_calls = 0;
    g_submit_calls = 0;
    g_seen_timeout = -1;
    g_seen_hint = -1;
    g_seen_submit_timeout = -1;
    g_hooks.get_database = hook_get_database;
    g_hooks.lookup = hook_lookup;
    g_hooks.query_id = hook_query_id;
    g_hooks.submit = hook_submit;
    g_hooks.wait = hook_wait;
    g_hooks.result = hook_result;
    blob_repo_set_executor(NULL);
    blob_repo_set_hooks(&g_hooks);
}

static bool run_default(BlobRepoCapture *cap, const char *params) {
    memset(cap, 0, sizeof(*cap));
    return blob_repo_default_execute("acuranzo", BLOB_QREF_GET, params, blob_repo_capture, cap);
}

static void expect_register_invalid(const char *database, const char *id, int byte_len, const char *type) {
    BlobRepoCapture cap;

    memset(&cap, 0, sizeof(cap));
    g_call_count = 0;
    TEST_ASSERT_FALSE(blob_repo_register(database, id, byte_len, type, blob_repo_capture, &cap));
    TEST_ASSERT_TRUE(cap.called);
    TEST_ASSERT_EQUAL_INT(BLOB_REPO_INVALID_ARGS, cap.status);
    TEST_ASSERT_EQUAL_INT(0, g_call_count);
    json_decref(cap.data);
}

static void test_blob_sniff_known_types(void);
static void test_blob_id_format_rejects(void);
static void test_blob_accept_body_limits(void);
static void test_blob_copy_and_json_helpers(void);
static void test_blob_take_row_shapes(void);
static void test_blob_free_space_paths(void);
static void test_blob_check_space(void);
static void test_blob_inflight_counter(void);
static void test_blob_repo_duplicate_marks(void);
static void test_blob_repo_capture_and_raw(void);
static void test_blob_repo_register_rejects(void);
static void test_blob_repo_fetch_failures(void);
static void test_blob_repo_fetch_results(void);

void setUp(void) {
    blob_fixture_setup();
}

void tearDown(void) {
    blob_fixture_teardown();
}

static void test_blob_sniff_known_types(void) {
    const unsigned char pdf[] = "%PDF-1.4";
    const unsigned char png[] = { 0x89, 'P', 'N', 'G', '\r', '\n', 0x1a, '\n' };
    const unsigned char jpeg[] = { 0xFF, 0xD8, 0xFF, 0x00 };
    const unsigned char gif87[] = "GIF87a!!";
    const unsigned char gif89[] = "GIF89a!!";
    const unsigned char zip[] = { 'P', 'K', 0x03, 0x04 };
    const unsigned char text[] = "hello\t\n\r";
    const unsigned char bin[] = { 'h', 'i', 0x01 };

    TEST_ASSERT_EQUAL_STRING("application/pdf", blob_sniff_content_type(pdf, sizeof(pdf) - 1));
    TEST_ASSERT_EQUAL_STRING("image/png", blob_sniff_content_type(png, sizeof(png)));
    TEST_ASSERT_EQUAL_STRING("image/jpeg", blob_sniff_content_type(jpeg, sizeof(jpeg)));
    TEST_ASSERT_EQUAL_STRING("image/gif", blob_sniff_content_type(gif87, sizeof(gif87) - 1));
    TEST_ASSERT_EQUAL_STRING("image/gif", blob_sniff_content_type(gif89, sizeof(gif89) - 1));
    TEST_ASSERT_EQUAL_STRING("application/zip", blob_sniff_content_type(zip, sizeof(zip)));
    TEST_ASSERT_EQUAL_STRING("text/plain", blob_sniff_content_type(text, sizeof(text) - 1));
    TEST_ASSERT_EQUAL_STRING("application/octet-stream", blob_sniff_content_type(bin, sizeof(bin)));
    TEST_ASSERT_EQUAL_STRING("application/octet-stream", blob_sniff_content_type(NULL, 4));
    TEST_ASSERT_EQUAL_STRING("application/octet-stream", blob_sniff_content_type(pdf, 0));
    TEST_ASSERT_EQUAL_STRING("text/plain", blob_sniff_content_type((const unsigned char *)"%PDF", 4));
}

static void test_blob_id_format_rejects(void) {
    unsigned char digest[32];
    char id[BLOB_ID_TEXT_LEN + 1];
    char short_id[8];

    memset(digest, 0xab, sizeof(digest));
    TEST_ASSERT_FALSE(blob_id_format(NULL, id, sizeof(id)));
    TEST_ASSERT_FALSE(blob_id_format(digest, NULL, sizeof(id)));
    TEST_ASSERT_FALSE(blob_id_format(digest, short_id, sizeof(short_id)));
    TEST_ASSERT_FALSE(blob_id_format(digest, id, BLOB_ID_TEXT_LEN));
    TEST_ASSERT_TRUE(blob_id_format(digest, id, sizeof(id)));
    TEST_ASSERT_TRUE(blob_id_ok(id));
    TEST_ASSERT_EQUAL_INT(0, strncmp(id, "sha256:", 7));
}

static void test_blob_accept_body_limits(void) {
    MemBody mem;
    BlobReader reader;
    unsigned char *out = NULL;
    size_t out_len = 0;
    char id[BLOB_ID_TEXT_LEN + 1];
    char expect[BLOB_ID_TEXT_LEN + 1];
    const char exact[] = "abcd";
    const char over[] = "abcde";

    reader.read = mem_read;
    reader.user = &mem;
    id[0] = 'x';
    TEST_ASSERT_EQUAL_INT(BLOB_STATUS_ERROR, blob_accept_body(NULL, 4, &out, &out_len, id));
    mem_set(&mem, exact, 0, 1);
    TEST_ASSERT_EQUAL_INT(BLOB_STATUS_ERROR, blob_accept_body(&reader, 4, &out, &out_len, id));
    mem_set(&mem, exact, 4, 1);
    TEST_ASSERT_EQUAL_INT(BLOB_STATUS_OK, blob_accept_body(&reader, 4, &out, &out_len, id));
    TEST_ASSERT_EQUAL_INT(4, (int)out_len);
    id_of(exact, 4, expect, sizeof(expect));
    TEST_ASSERT_EQUAL_STRING(expect, id);
    explicit_bzero(out, out_len);
    free(out);
    out = NULL;
    mem_set(&mem, over, 5, 2);
    TEST_ASSERT_EQUAL_INT(BLOB_STATUS_TOO_LARGE, blob_accept_body(&reader, 4, &out, &out_len, id));
    TEST_ASSERT_NULL(out);
    TEST_ASSERT_EQUAL_INT(0, id[0]);
    mem_set(&mem, over, 5, 1);
    mem.fail_at = 0;
    TEST_ASSERT_EQUAL_INT(BLOB_STATUS_ERROR, blob_accept_body(&reader, 4, &out, &out_len, id));
    TEST_ASSERT_EQUAL_INT(BLOB_STATUS_ERROR, blob_accept_body(&reader, 0, &out, &out_len, id));
    TEST_ASSERT_EQUAL_INT(BLOB_STATUS_ERROR,
                          blob_accept_body(&reader, BLOBS_MAX_BYTES_CEILING + 1, &out, &out_len, id));
}

static void test_blob_copy_and_json_helpers(void) {
    char dst[8];
    json_t *obj = json_object();
    json_t *num = json_integer(3);
    json_t *neg = json_integer(-1);
    json_t *text = json_string("9");
    json_t *bad = json_string("12x");
    json_t *blank = json_string("");
    json_t *spaced = json_string(" 3");
    json_t *huge = json_string("999999999999");
    int n = -1;

    TEST_ASSERT_FALSE(blob_copy_text(NULL, 4, "a"));
    TEST_ASSERT_FALSE(blob_copy_text(dst, 0, "a"));
    TEST_ASSERT_FALSE(blob_copy_text(dst, sizeof(dst), NULL));
    TEST_ASSERT_EQUAL_INT(0, dst[0]);
    TEST_ASSERT_FALSE(blob_copy_text(dst, 4, "hello"));
    TEST_ASSERT_EQUAL_INT(0, dst[0]);
    TEST_ASSERT_TRUE(blob_copy_text(dst, sizeof(dst), "mail"));
    TEST_ASSERT_EQUAL_STRING("mail", dst);

    json_object_set_new(obj, "Byte_Len", json_integer(7));
    TEST_ASSERT_NULL(blob_json_field(NULL, "byte_len"));
    TEST_ASSERT_NULL(blob_json_field(obj, NULL));
    TEST_ASSERT_EQUAL_INT(7, (int)json_integer_value(blob_json_field(obj, "byte_len")));
    TEST_ASSERT_NULL(blob_json_field(obj, "missing"));
    TEST_ASSERT_FALSE(blob_json_int(NULL, &n));
    TEST_ASSERT_FALSE(blob_json_int(num, NULL));
    TEST_ASSERT_TRUE(blob_json_int(num, &n));
    TEST_ASSERT_EQUAL_INT(3, n);
    TEST_ASSERT_FALSE(blob_json_int(neg, &n));
    TEST_ASSERT_TRUE(blob_json_int(text, &n));
    TEST_ASSERT_EQUAL_INT(9, n);
    TEST_ASSERT_FALSE(blob_json_int(bad, &n));
    TEST_ASSERT_FALSE(blob_json_int(blank, &n));
    TEST_ASSERT_FALSE(blob_json_int(spaced, &n));
    TEST_ASSERT_FALSE(blob_json_int(huge, &n));
    TEST_ASSERT_FALSE(blob_json_int(json_true(), &n));
    json_decref(obj);
    json_decref(num);
    json_decref(neg);
    json_decref(text);
    json_decref(bad);
    json_decref(blank);
    json_decref(spaced);
    json_decref(huge);
}

static void test_blob_take_row_shapes(void) {
    char good[BLOB_ID_TEXT_LEN + 1];
    char id[BLOB_ID_TEXT_LEN + 1];
    char type[BLOB_CONTENT_TYPE_MAX + 1];
    char tiny_id[4];
    char tiny_type[2];
    int n = 0;
    json_t *empty = json_array();
    json_t *bad_array = json_array();
    json_t *row;
    json_t *data;

    id_of(k_text, sizeof(k_text) - 1, good, sizeof(good));
    TEST_ASSERT_EQUAL_INT(BLOB_ROW_NONE, blob_take_row(NULL, id, sizeof(id), &n, type, sizeof(type)));
    TEST_ASSERT_EQUAL_INT(BLOB_ROW_NONE, blob_take_row(json_null(), id, sizeof(id), &n, type, sizeof(type)));
    TEST_ASSERT_EQUAL_INT(BLOB_ROW_NONE, blob_take_row(empty, id, sizeof(id), &n, type, sizeof(type)));
    TEST_ASSERT_EQUAL_INT(BLOB_ROW_BAD, blob_take_row(json_object(), id, sizeof(id), &n, type, sizeof(type)));
    json_array_append_new(bad_array, json_integer(1));
    TEST_ASSERT_EQUAL_INT(BLOB_ROW_BAD, blob_take_row(bad_array, id, sizeof(id), &n, type, sizeof(type)));

    data = json_array();
    row = json_object();
    json_object_set_new(row, "id", json_string("not-an-id"));
    json_object_set_new(row, "byte_len", json_integer(1));
    json_object_set_new(row, "content_type", json_string("text/plain"));
    json_array_append_new(data, row);
    TEST_ASSERT_EQUAL_INT(BLOB_ROW_BAD, blob_take_row(data, id, sizeof(id), &n, type, sizeof(type)));
    json_decref(data);

    data = json_array();
    row = json_object();
    json_object_set_new(row, "ID", json_string(good));
    json_object_set_new(row, "BYTE_LEN", json_string("0"));
    json_object_set_new(row, "CONTENT_TYPE", json_string("text/plain"));
    json_array_append_new(data, row);
    TEST_ASSERT_EQUAL_INT(BLOB_ROW_BAD, blob_take_row(data, id, sizeof(id), &n, type, sizeof(type)));
    json_decref(data);

    data = json_array();
    row = json_object();
    json_object_set_new(row, "id", json_string(good));
    json_object_set_new(row, "byte_len", json_string("4"));
    json_object_set_new(row, "content_type", json_string(""));
    json_array_append_new(data, row);
    TEST_ASSERT_EQUAL_INT(BLOB_ROW_BAD, blob_take_row(data, id, sizeof(id), &n, type, sizeof(type)));
    json_decref(data);

    data = json_array();
    row = json_object();
    json_object_set_new(row, "id", json_string(good));
    json_object_set_new(row, "byte_len", json_string("4"));
    json_object_set_new(row, "content_type", json_string("text/plain"));
    json_array_append_new(data, row);
    TEST_ASSERT_EQUAL_INT(BLOB_ROW_BAD,
                          blob_take_row(data, tiny_id, sizeof(tiny_id), &n, type, sizeof(type)));
    TEST_ASSERT_EQUAL_INT(BLOB_ROW_BAD,
                          blob_take_row(data, id, sizeof(id), &n, tiny_type, sizeof(tiny_type)));
    TEST_ASSERT_EQUAL_INT(BLOB_ROW_OK, blob_take_row(data, id, sizeof(id), &n, type, sizeof(type)));
    TEST_ASSERT_EQUAL_STRING(good, id);
    TEST_ASSERT_EQUAL_INT(4, n);
    TEST_ASSERT_EQUAL_STRING("text/plain", type);
    json_decref(data);
    json_decref(empty);
    json_decref(bad_array);
}

static void test_blob_free_space_paths(void) {
    char missing[PATH_MAX];

    TEST_ASSERT_TRUE(blob_free_space(g_root) >= 0);
    TEST_ASSERT_TRUE(blob_free_space(NULL) < 0);
    TEST_ASSERT_TRUE(blob_free_space("") < 0);
    TEST_ASSERT_TRUE(blob_join(missing, sizeof(missing), g_root, "no-such-dir"));
    TEST_ASSERT_TRUE(blob_free_space(missing) < 0);
}

static void test_blob_check_space(void) {
    g_store.MinFreeBytes = 0;
    g_free_called = false;
    blob_set_free_space_fn(fake_free);
    TEST_ASSERT_EQUAL_INT(BLOB_STATUS_OK, blob_check_space(NULL));
    TEST_ASSERT_EQUAL_INT(BLOB_STATUS_OK, blob_check_space(&g_store));
    TEST_ASSERT_FALSE(g_free_called);
    g_store.MinFreeBytes = 100;
    g_free_bytes = -1;
    TEST_ASSERT_EQUAL_INT(BLOB_STATUS_ERROR, blob_check_space(&g_store));
    g_free_bytes = 99;
    TEST_ASSERT_EQUAL_INT(BLOB_STATUS_LOW_SPACE, blob_check_space(&g_store));
    g_free_bytes = 100;
    TEST_ASSERT_EQUAL_INT(BLOB_STATUS_OK, blob_check_space(&g_store));
    TEST_ASSERT_TRUE(g_free_called);
}

static void test_blob_inflight_counter(void) {
    TEST_ASSERT_FALSE(blob_inflight_acquire(BLOBS_MAX_STORES, 1));
    TEST_ASSERT_FALSE(blob_inflight_acquire(0, 0));
    blob_inflight_release(BLOBS_MAX_STORES);
    TEST_ASSERT_TRUE(blob_inflight_acquire(0, 1));
    TEST_ASSERT_FALSE(blob_inflight_acquire(0, 1));
    blob_inflight_release(0);
    blob_inflight_release(0);
    g_hook_ran = false;
    blob_set_inflight_hook(on_busy, NULL);
    blob_inflight_note(0);
    TEST_ASSERT_TRUE(g_hook_ran);
    TEST_ASSERT_EQUAL_INT(BLOB_STATUS_ERROR, g_inner_status);
    blob_set_inflight_hook(NULL, NULL);
    g_hook_ran = false;
    blob_inflight_note(0);
    TEST_ASSERT_FALSE(g_hook_ran);
}

static void test_blob_repo_duplicate_marks(void) {
    TEST_ASSERT_FALSE(blob_repo_error_is_duplicate(NULL));
    TEST_ASSERT_FALSE(blob_repo_error_is_duplicate(""));
    TEST_ASSERT_FALSE(blob_repo_error_is_duplicate("primary"));
    TEST_ASSERT_FALSE(blob_repo_error_is_duplicate("unique"));
    TEST_ASSERT_FALSE(blob_repo_error_is_duplicate("syntax error"));
    TEST_ASSERT_FALSE(blob_repo_has_text(NULL, "a"));
    TEST_ASSERT_FALSE(blob_repo_has_text("abc", NULL));
    TEST_ASSERT_FALSE(blob_repo_has_text("abc", ""));
    TEST_ASSERT_TRUE(blob_repo_has_text("Duplicate Key", "duplicate key"));
    TEST_ASSERT_FALSE(blob_repo_has_text("abc", "abcd"));
    TEST_ASSERT_TRUE(blob_repo_error_is_duplicate("23505"));
    TEST_ASSERT_TRUE(blob_repo_error_is_duplicate("SQL Server 2627"));
    TEST_ASSERT_TRUE(blob_repo_error_is_duplicate("error 2601"));
    TEST_ASSERT_TRUE(blob_repo_error_is_duplicate("SQL0803N"));
    TEST_ASSERT_TRUE(blob_repo_error_is_duplicate("Duplicate Key value"));
    TEST_ASSERT_TRUE(blob_repo_error_is_duplicate("Duplicate entry 'x' for key"));
    TEST_ASSERT_TRUE(blob_repo_error_is_duplicate("UNIQUE CONSTRAINT blobs"));
    TEST_ASSERT_TRUE(blob_repo_error_is_duplicate("unique key violation"));
    TEST_ASSERT_TRUE(blob_repo_error_is_duplicate("Violation of PRIMARY KEY constraint"));
}

static void test_blob_repo_capture_and_raw(void) {
    BlobRepoCapture cap;
    BlobRepoResult result;
    BlobRepoRaw raw;
    json_t *first = json_array();
    json_t *second = json_array();
    json_t *params;

    memset(&cap, 0, sizeof(cap));
    memset(&result, 0, sizeof(result));
    result.status = BLOB_REPO_OK;
    result.data = first;
    result.affected_rows = 1;
    blob_repo_capture(NULL, &cap);
    blob_repo_capture(&result, NULL);
    TEST_ASSERT_FALSE(cap.called);
    blob_repo_capture(&result, &cap);
    TEST_ASSERT_TRUE(cap.called);
    TEST_ASSERT_EQUAL_INT(1, cap.affected_rows);
    result.data = second;
    blob_repo_invoke(blob_repo_capture, &cap, BLOB_REPO_TIMEOUT, "late", second, 4);
    TEST_ASSERT_EQUAL_INT(BLOB_REPO_TIMEOUT, cap.status);
    TEST_ASSERT_EQUAL_INT(4, cap.affected_rows);
    blob_repo_invoke(NULL, NULL, BLOB_REPO_OK, NULL, NULL, 0);
    json_decref(cap.data);
    json_decref(first);
    json_decref(second);

    raw.error_message = strdup("e");
    raw.data_json = strdup("{}");
    TEST_ASSERT_NOT_NULL(raw.error_message);
    TEST_ASSERT_NOT_NULL(raw.data_json);
    raw.status = BLOB_REPO_QUERY_ERROR;
    raw.affected_rows = 3;
    blob_repo_raw_clear(&raw);
    TEST_ASSERT_NULL(raw.error_message);
    TEST_ASSERT_NULL(raw.data_json);
    TEST_ASSERT_EQUAL_INT(0, raw.affected_rows);
    TEST_ASSERT_EQUAL_INT(BLOB_REPO_OK, raw.status);
    blob_repo_raw_clear(NULL);
    blob_repo_raw_clear(&raw);

    params = blob_repo_params();
    TEST_ASSERT_TRUE(json_is_object(json_object_get(params, "STRING")));
    TEST_ASSERT_TRUE(json_is_object(json_object_get(params, "INTEGER")));
    TEST_ASSERT_TRUE(json_is_object(json_object_get(params, "BOOLEAN")));
    json_decref(params);
    memset(&cap, 0, sizeof(cap));
    TEST_ASSERT_FALSE(blob_repo_execute_json("acuranzo", BLOB_QREF_REGISTER, NULL, blob_repo_capture, &cap));
    TEST_ASSERT_TRUE(cap.called);
    TEST_ASSERT_EQUAL_INT(BLOB_REPO_INVALID_ARGS, cap.status);
    TEST_ASSERT_TRUE(blob_repo_get_executor() == seam_execute);
    blob_repo_set_executor(NULL);
    TEST_ASSERT_TRUE(blob_repo_get_executor() == blob_repo_default_execute);
    blob_repo_set_executor(seam_execute);
}

static void test_blob_repo_register_rejects(void) {
    BlobRepoCapture cap;
    char id[BLOB_ID_TEXT_LEN + 1];
    char big[BLOB_CONTENT_TYPE_MAX + 2];

    id_of(k_text, sizeof(k_text) - 1, id, sizeof(id));
    expect_register_invalid("", id, 1, "text/plain");
    expect_register_invalid(NULL, id, 1, "text/plain");
    expect_register_invalid("acuranzo", "sha256:nope", 1, "text/plain");
    expect_register_invalid("acuranzo", id, 0, "text/plain");
    expect_register_invalid("acuranzo", id, BLOBS_MAX_BYTES_CEILING + 1, "text/plain");
    expect_register_invalid("acuranzo", id, 1, "");
    expect_register_invalid("acuranzo", id, 1, NULL);
    memset(big, 'b', sizeof(big) - 1);
    big[sizeof(big) - 1] = '\0';
    expect_register_invalid("acuranzo", id, 1, big);
    TEST_ASSERT_FALSE(blob_repo_register("acuranzo", id, 1, "text/plain", NULL, NULL));
    /* The get callback frees cap.data, so the capture has to start zeroed. */
    memset(&cap, 0, sizeof(cap));
    TEST_ASSERT_FALSE(blob_repo_get("", id, blob_repo_capture, &cap));

    memset(&cap, 0, sizeof(cap));
    g_call_count = 0;
    g_created_left = 1;
    TEST_ASSERT_TRUE(blob_repo_register("acuranzo", id, 12, "text/plain", blob_repo_capture, &cap));
    TEST_ASSERT_EQUAL_INT(BLOB_REPO_OK, cap.status);
    TEST_ASSERT_EQUAL_INT(1, cap.affected_rows);
    TEST_ASSERT_EQUAL_INT(1, g_call_count);
    TEST_ASSERT_EQUAL_INT(BLOB_QREF_REGISTER, g_calls[0].query_ref);
    TEST_ASSERT_EQUAL_STRING("acuranzo", g_calls[0].database);
    TEST_ASSERT_EQUAL_STRING(id, g_calls[0].id);
    TEST_ASSERT_EQUAL_STRING("text/plain", g_calls[0].content_type);
    TEST_ASSERT_EQUAL_INT(12, g_calls[0].byte_len);
    TEST_ASSERT_TRUE(g_calls[0].saw_groups);
    json_decref(cap.data);

    set_rows(json_array());
    memset(&cap, 0, sizeof(cap));
    g_call_count = 0;
    TEST_ASSERT_TRUE(blob_repo_get("acuranzo", id, blob_repo_capture, &cap));
    TEST_ASSERT_EQUAL_INT(BLOB_QREF_GET, g_calls[0].query_ref);
    TEST_ASSERT_EQUAL_INT(0, g_calls[0].byte_len);
    TEST_ASSERT_EQUAL_STRING("", g_calls[0].content_type);
    TEST_ASSERT_TRUE(g_calls[0].saw_groups);
    TEST_ASSERT_TRUE(json_is_array(cap.data));
    json_decref(cap.data);
}

static void test_blob_repo_fetch_failures(void) {
    BlobRepoCapture cap;
    BlobRepoRaw raw;
    bool ok;

    memset(&cap, 0, sizeof(cap));
    TEST_ASSERT_FALSE(blob_repo_default_execute("", BLOB_QREF_GET, "{}", blob_repo_capture, &cap));
    TEST_ASSERT_EQUAL_INT(BLOB_REPO_NO_DATABASE, cap.status);
    TEST_ASSERT_FALSE(blob_repo_default_execute(NULL, BLOB_QREF_GET, "{}", blob_repo_capture, &cap));
    TEST_ASSERT_FALSE(blob_repo_fetch_live("acuranzo", BLOB_QREF_GET, "{}", 30, NULL));
    memset(&raw, 0, sizeof(raw));
    TEST_ASSERT_FALSE(blob_repo_fetch_live("", BLOB_QREF_GET, "{}", 30, &raw));
    TEST_ASSERT_EQUAL_INT(BLOB_REPO_NO_DATABASE, raw.status);

    blob_repo_set_hooks(NULL);
    blob_repo_set_executor(NULL);
    memset(&cap, 0, sizeof(cap));
    ok = blob_repo_default_execute("no-such-database", BLOB_QREF_GET, "{}", blob_repo_capture, &cap);
    TEST_ASSERT_FALSE(ok);
    TEST_ASSERT_EQUAL_INT(BLOB_REPO_NO_DATABASE, cap.status);

    arm_hooks();
    g_return_queue = false;
    TEST_ASSERT_FALSE(run_default(&cap, "{}"));
    TEST_ASSERT_EQUAL_INT(BLOB_REPO_NO_DATABASE, cap.status);
    TEST_ASSERT_EQUAL_INT(0, g_submit_calls);
    json_decref(cap.data);

    arm_hooks();
    g_queue.query_cache = NULL;
    TEST_ASSERT_FALSE(run_default(&cap, "{}"));
    TEST_ASSERT_EQUAL_INT(BLOB_REPO_QUERY_NOT_FOUND, cap.status);
    json_decref(cap.data);

    arm_hooks();
    g_return_entry = false;
    TEST_ASSERT_FALSE(run_default(&cap, "{}"));
    TEST_ASSERT_EQUAL_INT(BLOB_REPO_QUERY_NOT_FOUND, cap.status);
    json_decref(cap.data);

    arm_hooks();
    g_entry.sql_template = NULL;
    TEST_ASSERT_FALSE(run_default(&cap, "{}"));
    TEST_ASSERT_EQUAL_INT(BLOB_REPO_QUERY_NOT_FOUND, cap.status);
    json_decref(cap.data);

    arm_hooks();
    g_make_id = false;
    TEST_ASSERT_FALSE(run_default(&cap, "{}"));
    TEST_ASSERT_EQUAL_INT(BLOB_REPO_SUBMIT_FAILED, cap.status);
    TEST_ASSERT_EQUAL_INT(0, g_submit_calls);
    json_decref(cap.data);

    arm_hooks();
    g_hooks.query_id = NULL;
    blob_repo_set_hooks(&g_hooks);
    TEST_ASSERT_FALSE(run_default(&cap, "{}"));
    TEST_ASSERT_EQUAL_INT(BLOB_REPO_SUBMIT_FAILED, cap.status);
    TEST_ASSERT_EQUAL_INT(0, g_wait_calls);
    json_decref(cap.data);

    arm_hooks();
    g_submit_ok = false;
    TEST_ASSERT_FALSE(run_default(&cap, "{}"));
    TEST_ASSERT_EQUAL_INT(BLOB_REPO_SUBMIT_FAILED, cap.status);
    TEST_ASSERT_EQUAL_INT(0, g_wait_calls);
    json_decref(cap.data);

    arm_hooks();
    g_wait_rc = -1;
    TEST_ASSERT_FALSE(run_default(&cap, "{}"));
    TEST_ASSERT_EQUAL_INT(BLOB_REPO_TIMEOUT, cap.status);
    TEST_ASSERT_EQUAL_INT(1, g_wait_calls);
    json_decref(cap.data);
}

static void test_blob_repo_fetch_results(void) {
    BlobRepoCapture cap;

    arm_hooks();
    g_result_null = false;
    g_query_result.data_json = g_json_rows;
    g_query_result.affected_rows = 1;
    TEST_ASSERT_TRUE(run_default(&cap, "{}"));
    TEST_ASSERT_EQUAL_INT(BLOB_REPO_OK, cap.status);
    TEST_ASSERT_EQUAL_INT(1, cap.affected_rows);
    TEST_ASSERT_TRUE(json_is_array(cap.data));
    TEST_ASSERT_EQUAL_INT(30, g_seen_timeout);
    TEST_ASSERT_EQUAL_INT(DB_QUEUE_MEDIUM, g_seen_hint);
    json_decref(cap.data);

    arm_hooks();
    g_entry.timeout_seconds = 12;
    g_entry.queue_type = NULL;
    g_result_null = false;
    g_query_result.data_json = g_json_empty;
    g_query_result.affected_rows = 0;
    TEST_ASSERT_TRUE(run_default(&cap, NULL));
    TEST_ASSERT_EQUAL_INT(BLOB_REPO_OK, cap.status);
    TEST_ASSERT_NULL(cap.data);
    TEST_ASSERT_EQUAL_INT(12, g_seen_timeout);
    TEST_ASSERT_EQUAL_INT(DB_QUEUE_MEDIUM, g_seen_hint);
    TEST_ASSERT_EQUAL_INT(12, g_seen_submit_timeout);
    json_decref(cap.data);

    arm_hooks();
    g_entry.queue_type = g_queue_slow;
    g_result_null = false;
    g_query_result.error_message = g_err_duplicate;
    TEST_ASSERT_TRUE(run_default(&cap, "{}"));
    TEST_ASSERT_EQUAL_INT(BLOB_REPO_DUPLICATE, cap.status);
    TEST_ASSERT_EQUAL_INT(DB_QUEUE_SLOW, g_seen_hint);
    json_decref(cap.data);

    arm_hooks();
    g_result_null = false;
    g_query_result.error_message = g_err_syntax;
    TEST_ASSERT_FALSE(run_default(&cap, "{}"));
    TEST_ASSERT_EQUAL_INT(BLOB_REPO_QUERY_ERROR, cap.status);
    json_decref(cap.data);

    arm_hooks();
    g_result_null = false;
    g_query_result.data_json = g_json_bad;
    TEST_ASSERT_FALSE(run_default(&cap, "{}"));
    TEST_ASSERT_EQUAL_INT(BLOB_REPO_PARSE_ERROR, cap.status);
    json_decref(cap.data);

    arm_hooks();
    g_hooks.result = NULL;
    blob_repo_set_hooks(&g_hooks);
    TEST_ASSERT_TRUE(run_default(&cap, "{}"));
    TEST_ASSERT_EQUAL_INT(BLOB_REPO_OK, cap.status);
    TEST_ASSERT_EQUAL_INT(0, cap.affected_rows);
    TEST_ASSERT_NULL(cap.data);
    json_decref(cap.data);
}

int main(void) {
    UNITY_BEGIN();
    RUN_TEST(test_blob_sniff_known_types);
    RUN_TEST(test_blob_id_format_rejects);
    RUN_TEST(test_blob_accept_body_limits);
    RUN_TEST(test_blob_copy_and_json_helpers);
    RUN_TEST(test_blob_take_row_shapes);
    RUN_TEST(test_blob_free_space_paths);
    RUN_TEST(test_blob_check_space);
    RUN_TEST(test_blob_inflight_counter);
    RUN_TEST(test_blob_repo_duplicate_marks);
    RUN_TEST(test_blob_repo_capture_and_raw);
    RUN_TEST(test_blob_repo_register_rejects);
    RUN_TEST(test_blob_repo_fetch_failures);
    RUN_TEST(test_blob_repo_fetch_results);
    return UNITY_END();
}
