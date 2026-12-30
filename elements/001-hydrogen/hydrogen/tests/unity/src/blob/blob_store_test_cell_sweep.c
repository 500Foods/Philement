/*
 * Unity Test File: blob_sweep_cell_temps
 *
 * Legacy tmp is still swept. A canonical cell directory is swept too.
 * "01", "0", and values above 2147483647 are not cells. A symlink cell,
 * or a symlink in sha256 or tmp, is refused and its target is left in place.
 * A missing cell tmp is not a failure and is not created.
 */

#include <src/hydrogen.h>
#include <unity.h>

#include <src/blob/blob.h>

#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <limits.h>
#include <stdio.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

#include "mock_logging.h"

static char g_root[PATH_MAX];
static char g_name[] = "mail";
static BlobStoreConfig g_store;

static void remove_tree(const char *path);
static void touch_at(const char *path, time_t mtime);
static void test_blob_sweep_cell_and_legacy_age(void);
static void test_blob_sweep_refuses_symlink_cell(void);
static void test_blob_sweep_refuses_symlink_slot(void);
static void test_blob_sweep_missing_cell_tmp(void);

void setUp(void) {
    char tmpl[] = "/tmp/hcellsXXXXXX";
    char *made = mkdtemp(tmpl);

    mock_logging_reset_all();
    memset(&g_store, 0, sizeof(g_store));
    g_root[0] = '\0';
    TEST_ASSERT_NOT_NULL(made);
    snprintf(g_root, sizeof(g_root), "%s", made);
    g_store.Name = g_name;
    g_store.Root = g_root;
    g_store.DirMode = 02775;
    g_store.FileMode = 0440;
    g_store.TempMaxAgeHours = 24;
}

void tearDown(void) {
    if (g_root[0] != '\0') {
        chmod(g_root, 0750);
        remove_tree(g_root);
        g_root[0] = '\0';
    }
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

static void touch_at(const char *path, time_t mtime) {
    struct timespec ts[2];
    int fd = open(path, O_CREAT | O_WRONLY | O_CLOEXEC, 0640);

    TEST_ASSERT_TRUE(fd >= 0);
    TEST_ASSERT_EQUAL_INT(0, close(fd));
    ts[0].tv_sec = 0;
    ts[0].tv_nsec = UTIME_OMIT;
    ts[1].tv_sec = mtime;
    ts[1].tv_nsec = 0;
    TEST_ASSERT_EQUAL_INT(0, utimensat(AT_FDCWD, path, ts, 0));
}

static void test_blob_sweep_cell_and_legacy_age(void) {
    char dirpath[PATH_MAX];
    char cell_tmp[PATH_MAX];
    char ignored[PATH_MAX];
    char old_path[PATH_MAX];
    char edge_path[PATH_MAX];
    char new_path[PATH_MAX];
    char legacy_old[PATH_MAX];
    char huge_old[PATH_MAX];
    time_t now = 1700000000;
    time_t limit = 24 * 3600;
    struct stat st;
    const char *skip_names[] = {"01", "0", "2147483648"};
    size_t i;

    TEST_ASSERT_TRUE(blob_ensure_store_dirs(&g_store));
    TEST_ASSERT_TRUE(blob_join(dirpath, sizeof(dirpath), g_root, "1"));
    TEST_ASSERT_EQUAL_INT(0, mkdir(dirpath, 0750));
    TEST_ASSERT_TRUE(blob_join(cell_tmp, sizeof(cell_tmp), g_root, "1/tmp"));
    TEST_ASSERT_EQUAL_INT(0, mkdir(cell_tmp, 0750));
    TEST_ASSERT_TRUE(blob_join(old_path, sizeof(old_path), g_root, "1/tmp/old.part"));
    TEST_ASSERT_TRUE(blob_join(edge_path, sizeof(edge_path), g_root, "1/tmp/edge.part"));
    TEST_ASSERT_TRUE(blob_join(new_path, sizeof(new_path), g_root, "1/tmp/new.part"));
    touch_at(old_path, now - limit - 5);
    touch_at(edge_path, now - limit);
    touch_at(new_path, now);

    TEST_ASSERT_TRUE(blob_join(legacy_old, sizeof(legacy_old), g_root, "tmp/old.part"));
    touch_at(legacy_old, now - limit - 5);

    TEST_ASSERT_TRUE(blob_join(dirpath, sizeof(dirpath), g_root, "2147483647"));
    TEST_ASSERT_EQUAL_INT(0, mkdir(dirpath, 0750));
    TEST_ASSERT_TRUE(blob_join(cell_tmp, sizeof(cell_tmp), g_root, "2147483647/tmp"));
    TEST_ASSERT_EQUAL_INT(0, mkdir(cell_tmp, 0750));
    TEST_ASSERT_TRUE(blob_join(huge_old, sizeof(huge_old), g_root, "2147483647/tmp/old.part"));
    touch_at(huge_old, now - limit - 5);

    for (i = 0; i < 3; i++) {
        char rel[64];

        snprintf(rel, sizeof(rel), "%s", skip_names[i]);
        TEST_ASSERT_TRUE(blob_join(ignored, sizeof(ignored), g_root, rel));
        TEST_ASSERT_EQUAL_INT(0, mkdir(ignored, 0750));
        snprintf(rel, sizeof(rel), "%s/tmp", skip_names[i]);
        TEST_ASSERT_TRUE(blob_join(cell_tmp, sizeof(cell_tmp), g_root, rel));
        TEST_ASSERT_EQUAL_INT(0, mkdir(cell_tmp, 0750));
        snprintf(rel, sizeof(rel), "%s/tmp/old.part", skip_names[i]);
        TEST_ASSERT_TRUE(blob_join(ignored, sizeof(ignored), g_root, rel));
        touch_at(ignored, now - limit - 5);
    }

    TEST_ASSERT_TRUE(blob_sweep_temp(&g_store, now));
    TEST_ASSERT_TRUE(lstat(old_path, &st) != 0);
    TEST_ASSERT_EQUAL_INT(0, lstat(edge_path, &st));
    TEST_ASSERT_EQUAL_INT(0, lstat(new_path, &st));
    TEST_ASSERT_TRUE(lstat(legacy_old, &st) != 0);
    TEST_ASSERT_TRUE(lstat(huge_old, &st) != 0);
    for (i = 0; i < 3; i++) {
        char rel[64];

        snprintf(rel, sizeof(rel), "%s/tmp/old.part", skip_names[i]);
        TEST_ASSERT_TRUE(blob_join(ignored, sizeof(ignored), g_root, rel));
        TEST_ASSERT_EQUAL_INT(0, lstat(ignored, &st));
        TEST_ASSERT_TRUE(S_ISREG(st.st_mode));
    }
}

static void test_blob_sweep_refuses_symlink_cell(void) {
    char keep[PATH_MAX];
    char tmp[PATH_MAX];
    char stay[PATH_MAX];
    char linkpath[PATH_MAX];
    time_t now = 1700000000;
    struct stat st;
    bool saw;

    TEST_ASSERT_TRUE(blob_ensure_store_dirs(&g_store));
    TEST_ASSERT_TRUE(blob_join(keep, sizeof(keep), g_root, "keep"));
    TEST_ASSERT_EQUAL_INT(0, mkdir(keep, 0750));
    TEST_ASSERT_TRUE(blob_join(tmp, sizeof(tmp), keep, "tmp"));
    TEST_ASSERT_EQUAL_INT(0, mkdir(tmp, 0750));
    TEST_ASSERT_TRUE(blob_join(tmp, sizeof(tmp), keep, "sha256"));
    TEST_ASSERT_EQUAL_INT(0, mkdir(tmp, 0750));
    TEST_ASSERT_TRUE(blob_join(tmp, sizeof(tmp), keep, "quarantine"));
    TEST_ASSERT_EQUAL_INT(0, mkdir(tmp, 0750));
    TEST_ASSERT_TRUE(blob_join(stay, sizeof(stay), keep, "tmp/stay.part"));
    touch_at(stay, now - (24 * 3600) - 5);
    TEST_ASSERT_TRUE(blob_join(linkpath, sizeof(linkpath), g_root, "3"));
    TEST_ASSERT_EQUAL_INT(0, symlink(keep, linkpath));

    mock_logging_reset_all();
    TEST_ASSERT_FALSE(blob_sweep_temp(&g_store, now));
    saw = mock_logging_message_contains("refused cell 3");
    TEST_ASSERT_TRUE(saw);
    TEST_ASSERT_EQUAL_INT(0, lstat(stay, &st));
    TEST_ASSERT_TRUE(S_ISREG(st.st_mode));
}

static void test_blob_sweep_refuses_symlink_slot(void) {
    char cell[PATH_MAX];
    char slot[PATH_MAX];
    char target[PATH_MAX];
    char stay[PATH_MAX];
    time_t now = 1700000000;
    struct stat st;

    TEST_ASSERT_TRUE(blob_ensure_store_dirs(&g_store));
    TEST_ASSERT_TRUE(blob_join(target, sizeof(target), g_root, "sha-target"));
    TEST_ASSERT_EQUAL_INT(0, mkdir(target, 0750));
    TEST_ASSERT_TRUE(blob_join(cell, sizeof(cell), g_root, "4"));
    TEST_ASSERT_EQUAL_INT(0, mkdir(cell, 0750));
    TEST_ASSERT_TRUE(blob_join(slot, sizeof(slot), cell, "tmp"));
    TEST_ASSERT_EQUAL_INT(0, mkdir(slot, 0750));
    TEST_ASSERT_TRUE(blob_join(stay, sizeof(stay), slot, "stay.part"));
    touch_at(stay, now - (24 * 3600) - 5);
    TEST_ASSERT_TRUE(blob_join(slot, sizeof(slot), cell, "sha256"));
    TEST_ASSERT_EQUAL_INT(0, symlink(target, slot));

    mock_logging_reset_all();
    TEST_ASSERT_FALSE(blob_sweep_temp(&g_store, now));
    TEST_ASSERT_TRUE(mock_logging_message_contains("refused cell 4"));
    TEST_ASSERT_EQUAL_INT(0, lstat(stay, &st));
    TEST_ASSERT_TRUE(S_ISREG(st.st_mode));
    TEST_ASSERT_EQUAL_INT(0, lstat(target, &st));
    TEST_ASSERT_TRUE(S_ISDIR(st.st_mode));

    TEST_ASSERT_TRUE(blob_join(target, sizeof(target), g_root, "tmp-target"));
    TEST_ASSERT_EQUAL_INT(0, mkdir(target, 0750));
    TEST_ASSERT_TRUE(blob_join(stay, sizeof(stay), target, "stay.part"));
    touch_at(stay, now - (24 * 3600) - 5);
    TEST_ASSERT_TRUE(blob_join(cell, sizeof(cell), g_root, "5"));
    TEST_ASSERT_EQUAL_INT(0, mkdir(cell, 0750));
    TEST_ASSERT_TRUE(blob_join(slot, sizeof(slot), cell, "tmp"));
    TEST_ASSERT_EQUAL_INT(0, symlink(target, slot));
    mock_logging_reset_all();
    TEST_ASSERT_FALSE(blob_sweep_temp(&g_store, now));
    TEST_ASSERT_TRUE(mock_logging_message_contains("refused cell 5"));
    TEST_ASSERT_EQUAL_INT(0, lstat(stay, &st));
    TEST_ASSERT_TRUE(S_ISREG(st.st_mode));
}

static void test_blob_sweep_missing_cell_tmp(void) {
    char cell[PATH_MAX];
    char missing[PATH_MAX];
    char absent[PATH_MAX];
    time_t now = 1700000000;
    struct stat st;

    TEST_ASSERT_FALSE(blob_sweep_temp_dir(NULL, g_root, now, true));
    TEST_ASSERT_FALSE(blob_sweep_temp_dir(&g_store, NULL, now, true));
    TEST_ASSERT_FALSE(blob_sweep_cell_temps(NULL, now));
    g_store.Root = NULL;
    TEST_ASSERT_FALSE(blob_sweep_cell_temps(&g_store, now));
    g_store.Root = g_root;

    TEST_ASSERT_TRUE(blob_ensure_store_dirs(&g_store));
    TEST_ASSERT_TRUE(blob_join(missing, sizeof(missing), g_root, "no-such-tmp"));
    TEST_ASSERT_TRUE(blob_sweep_temp_dir(&g_store, missing, now, true));
    TEST_ASSERT_FALSE(blob_sweep_temp_dir(&g_store, missing, now, false));

    TEST_ASSERT_TRUE(blob_join(cell, sizeof(cell), g_root, "8"));
    TEST_ASSERT_EQUAL_INT(0, mkdir(cell, 0750));
    TEST_ASSERT_TRUE(blob_sweep_temp(&g_store, now));
    TEST_ASSERT_TRUE(blob_join(absent, sizeof(absent), cell, "tmp"));
    TEST_ASSERT_TRUE(lstat(absent, &st) != 0);
    TEST_ASSERT_EQUAL_INT(ENOENT, errno);
    TEST_ASSERT_TRUE(blob_join(absent, sizeof(absent), g_root, "1"));
    TEST_ASSERT_TRUE(lstat(absent, &st) != 0);
}

int main(void) {
    UNITY_BEGIN();
    RUN_TEST(test_blob_sweep_cell_and_legacy_age);
    RUN_TEST(test_blob_sweep_refuses_symlink_cell);
    RUN_TEST(test_blob_sweep_refuses_symlink_slot);
    RUN_TEST(test_blob_sweep_missing_cell_tmp);
    return UNITY_END();
}
