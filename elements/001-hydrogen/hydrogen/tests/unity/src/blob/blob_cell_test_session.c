/*
 * Unity Test File: blob cell claims and mount
 *
 * A cell is a positive 32-bit JSON integer on the session object.
 * The directory is created only when create is set. A symlink is refused.
 */

#include <src/hydrogen.h>
#include <unity.h>

#include <src/blob/blob.h>
#include <src/config/config_databases.h>

#include <dirent.h>
#include <errno.h>
#include <limits.h>
#include <stdio.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

#include <jansson.h>

#include <unity/mocks/mock_logging.h>

static AppConfig *g_saved_config;
static AppConfig g_config;
static char g_conn_name[] = "Acuranzo";
static char g_claim[] = "tree_id";
static char g_root[PATH_MAX];
static char g_store_name[] = "media";

static void test_session_integer_rules(void);
static void test_database_lookup_and_log(void);
static void test_mount_creates_only_when_asked(void);
static void remove_tree(const char *path);

void setUp(void) {
    char tmpl[] = "/tmp/hcellcXXXXXX";
    char *made = mkdtemp(tmpl);

    g_saved_config = app_config;
    app_config = NULL;
    memset(&g_config, 0, sizeof(g_config));
    g_root[0] = '\0';
    mock_logging_reset_all();
    TEST_ASSERT_NOT_NULL(made);
    snprintf(g_root, sizeof(g_root), "%s", made);
}

static void remove_tree(const char *path) {
    struct stat st;
    DIR *dir;

    if (lstat(path, &st) != 0) {
        return;
    }
    if (S_ISLNK(st.st_mode) || !S_ISDIR(st.st_mode)) {
        unlink(path);
        return;
    }
    dir = opendir(path);
    if (!dir) {
        rmdir(path);
        return;
    }
    for (;;) {
        struct dirent *ent = readdir(dir);
        char child[PATH_MAX];

        if (!ent) {
            break;
        }
        if (strcmp(ent->d_name, ".") == 0 || strcmp(ent->d_name, "..") == 0) {
            continue;
        }
        snprintf(child, sizeof(child), "%s/%s", path, ent->d_name);
        remove_tree(child);
    }
    closedir(dir);
    rmdir(path);
}

void tearDown(void) {
    app_config = g_saved_config;
    if (g_root[0] != '\0') {
        remove_tree(g_root);
        g_root[0] = '\0';
    }
}

static void expect_denied(const json_t *session) {
    int32_t cell = 99;
    BlobCellKind kind = blob_cell_from_session(session, g_claim, 3, g_store_name, &cell);

    TEST_ASSERT_EQUAL_INT(BLOB_CELL_DENIED, kind);
    TEST_ASSERT_EQUAL_INT(0, cell);
}

static void test_session_integer_rules(void) {
    json_t *session = json_object();
    int32_t cell = 0;
    BlobCellKind kind;

    TEST_ASSERT_NOT_NULL(session);
    kind = blob_cell_from_session(NULL, "", 3, g_store_name, &cell);
    TEST_ASSERT_EQUAL_INT(BLOB_CELL_OFF, kind);
    TEST_ASSERT_EQUAL_INT(0, cell);
    TEST_ASSERT_EQUAL_INT(0, mock_logging_get_call_count());

    expect_denied(NULL);
    expect_denied(session);

    json_object_set_new(session, g_claim, json_null());
    expect_denied(session);
    json_object_set_new(session, g_claim, json_integer(0));
    expect_denied(session);
    json_object_set_new(session, g_claim, json_integer(-1));
    expect_denied(session);
    json_object_set_new(session, g_claim, json_string("1"));
    expect_denied(session);
    json_object_set_new(session, g_claim, json_true());
    expect_denied(session);
    json_object_set_new(session, g_claim, json_real(1.0));
    expect_denied(session);
    json_object_set_new(session, g_claim, json_array());
    expect_denied(session);
    json_object_set_new(session, g_claim, json_object());
    expect_denied(session);
    json_object_set_new(session, g_claim, json_integer(2147483648LL));
    expect_denied(session);

    json_object_set_new(session, g_claim, json_integer(1));
    kind = blob_cell_from_session(session, g_claim, 3, g_store_name, &cell);
    TEST_ASSERT_EQUAL_INT(BLOB_CELL_READY, kind);
    TEST_ASSERT_EQUAL_INT(1, cell);

    json_object_set_new(session, g_claim, json_integer(INT32_MAX));
    kind = blob_cell_from_session(session, g_claim, 3, g_store_name, &cell);
    TEST_ASSERT_EQUAL_INT(BLOB_CELL_READY, kind);
    TEST_ASSERT_EQUAL_INT(INT32_MAX, cell);

    mock_logging_reset_all();
    json_object_set_new(session, g_claim, json_string("424242"));
    expect_denied(session);
    TEST_ASSERT_TRUE(mock_logging_message_contains("media"));
    TEST_ASSERT_TRUE(mock_logging_message_contains("account 3"));
    TEST_ASSERT_TRUE(mock_logging_message_contains("tree_id"));
    TEST_ASSERT_FALSE(mock_logging_message_contains("424242"));
    TEST_ASSERT_EQUAL_INT(LOG_LEVEL_ALERT, mock_logging_get_last_priority());
    json_decref(session);
}

static void test_database_lookup_and_log(void) {
    json_t *session = json_object();
    DatabaseConnection *conn;
    int32_t cell = 7;
    BlobCellKind kind;

    TEST_ASSERT_NOT_NULL(session);
    kind = blob_cell_for_database("Acuranzo", session, 9, g_store_name, &cell);
    TEST_ASSERT_EQUAL_INT(BLOB_CELL_OFF, kind);
    TEST_ASSERT_EQUAL_INT(0, cell);

    app_config = &g_config;
    g_config.databases.connection_count = 1;
    conn = &g_config.databases.connections[0];
    conn->enabled = true;
    conn->connection_name = g_conn_name;
    conn->name = g_conn_name;
    kind = blob_cell_for_database("Acuranzo", session, 9, g_store_name, &cell);
    TEST_ASSERT_EQUAL_INT(BLOB_CELL_OFF, kind);

    conn->blob_cell = g_claim;
    json_object_set_new(session, g_claim, json_integer(4));
    kind = blob_cell_for_database("Acuranzo", session, 9, g_store_name, &cell);
    TEST_ASSERT_EQUAL_INT(BLOB_CELL_READY, kind);
    TEST_ASSERT_EQUAL_INT(4, cell);

    mock_logging_reset_all();
    json_object_del(session, g_claim);
    cell = 7;
    kind = blob_cell_for_database("Acuranzo", session, 9, g_store_name, &cell);
    TEST_ASSERT_EQUAL_INT(BLOB_CELL_DENIED, kind);
    TEST_ASSERT_EQUAL_INT(0, cell);
    TEST_ASSERT_TRUE(mock_logging_message_contains("media"));
    TEST_ASSERT_TRUE(mock_logging_message_contains("account 9"));
    TEST_ASSERT_TRUE(mock_logging_message_contains("tree_id"));
    json_decref(session);
}

static bool missing_dir(const char *path) {
    struct stat st;

    return lstat(path, &st) != 0 && errno == ENOENT;
}

static void test_mount_creates_only_when_asked(void) {
    BlobStoreConfig store;
    BlobStoreConfig view;
    const BlobStoreConfig *io = NULL;
    char root_buf[PATH_MAX];
    char cell_path[PATH_MAX];
    char elsewhere[PATH_MAX];
    char linkpath[PATH_MAX];
    char slot[PATH_MAX];
    struct stat st;

    memset(&store, 0, sizeof(store));
    store.Name = g_store_name;
    store.Root = g_root;
    store.DirMode = 02775;
    TEST_ASSERT_TRUE(blob_cell_mount(&store, 0, true, root_buf, sizeof(root_buf), &view, &io));
    TEST_ASSERT_EQUAL_PTR(&store, io);

    TEST_ASSERT_TRUE(blob_join(cell_path, sizeof(cell_path), g_root, "1"));
    TEST_ASSERT_TRUE(blob_cell_mount(&store, 1, false, root_buf, sizeof(root_buf), &view, &io));
    TEST_ASSERT_TRUE(missing_dir(cell_path));
    TEST_ASSERT_EQUAL_STRING(cell_path, io->Root);

    TEST_ASSERT_TRUE(blob_cell_mount(&store, 1, true, root_buf, sizeof(root_buf), &view, &io));
    TEST_ASSERT_EQUAL_INT(0, lstat(cell_path, &st));
    TEST_ASSERT_TRUE(S_ISDIR(st.st_mode));

    TEST_ASSERT_TRUE(blob_join(elsewhere, sizeof(elsewhere), g_root, "elsewhere"));
    TEST_ASSERT_EQUAL_INT(0, mkdir(elsewhere, 0755));
    TEST_ASSERT_TRUE(blob_join(linkpath, sizeof(linkpath), g_root, "9"));
    TEST_ASSERT_EQUAL_INT(0, symlink(elsewhere, linkpath));
    TEST_ASSERT_FALSE(blob_cell_mount(&store, 9, true, root_buf, sizeof(root_buf), &view, &io));
    TEST_ASSERT_TRUE(blob_join(slot, sizeof(slot), elsewhere, "sha256"));
    TEST_ASSERT_TRUE(missing_dir(slot));
    TEST_ASSERT_EQUAL_INT(0, lstat(linkpath, &st));
    TEST_ASSERT_TRUE(S_ISLNK(st.st_mode));
}

int main(void) {
    UNITY_BEGIN();
    RUN_TEST(test_session_integer_rules);
    RUN_TEST(test_database_lookup_and_log);
    RUN_TEST(test_mount_creates_only_when_asked);
    return UNITY_END();
}
