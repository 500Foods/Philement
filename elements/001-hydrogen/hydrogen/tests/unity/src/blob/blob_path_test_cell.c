/*
 * Unity Test File: blob cell paths
 *
 * Cell 0 keeps the legacy layout. A positive cell prefixes that layout.
 * Two roots with the same cell and sha do not share a path. A symlink
 * at the cell, or at sha256, tmp, or quarantine, is refused. A missing
 * cell is a resolved path and is not created.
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

static char g_root[PATH_MAX];
static char g_id[BLOB_ID_TEXT_LEN + 1];

static void remove_tree(const char *path);
static void fill_id(void);
static void object_rel(char *rel, size_t len, int32_t cell);
static int touch_file(const char *path);
static void test_blob_cell_dirname_and_legacy(void);
static void test_blob_cell_two_roots_same_sha(void);
static void test_blob_cell_refuses_symlinks(void);

void setUp(void) {
    char tmpl[] = "/tmp/hcellpXXXXXX";
    char *made = mkdtemp(tmpl);

    g_root[0] = '\0';
    TEST_ASSERT_NOT_NULL(made);
    snprintf(g_root, sizeof(g_root), "%s", made);
    fill_id();
}

void tearDown(void) {
    if (g_root[0] != '\0') {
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

static void fill_id(void) {
    memcpy(g_id, "sha256:", 7);
    g_id[7] = 'a';
    g_id[8] = 'a';
    g_id[9] = 'b';
    g_id[10] = 'b';
    memset(g_id + 11, 'c', 60);
    g_id[BLOB_ID_TEXT_LEN] = '\0';
}

static void object_rel(char *rel, size_t len, int32_t cell) {
    char prefix[64];
    int n;

    if (cell > 0) {
        n = snprintf(prefix, sizeof(prefix), "%d/sha256/aa/bb/", (int)cell);
    } else {
        n = snprintf(prefix, sizeof(prefix), "sha256/aa/bb/");
    }
    TEST_ASSERT_TRUE(n > 0);
    TEST_ASSERT_TRUE((size_t)n + 60 < len);
    memcpy(rel, prefix, (size_t)n);
    memset(rel + n, 'c', 60);
    rel[n + 60] = '\0';
}

static int touch_file(const char *path) {
    int fd = open(path, O_CREAT | O_WRONLY | O_CLOEXEC, 0640);

    if (fd < 0) {
        return -1;
    }
    if (close(fd) != 0) {
        return -1;
    }
    return 0;
}

static void test_blob_cell_dirname_and_legacy(void) {
    char path[PATH_MAX];
    char legacy[PATH_MAX];
    char rel[96];
    char expect[PATH_MAX];
    char tiny[2];
    char unlock[PATH_MAX];
    char target[PATH_MAX];
    char linkpath[PATH_MAX];
    int32_t cell = 0;
    struct stat st;

    TEST_ASSERT_FALSE(blob_cell_dirname_ok(NULL, &cell));
    TEST_ASSERT_FALSE(blob_cell_dirname_ok("", &cell));
    TEST_ASSERT_FALSE(blob_cell_dirname_ok("0", &cell));
    TEST_ASSERT_FALSE(blob_cell_dirname_ok("01", &cell));
    TEST_ASSERT_FALSE(blob_cell_dirname_ok("-1", &cell));
    TEST_ASSERT_FALSE(blob_cell_dirname_ok("1a", &cell));
    TEST_ASSERT_FALSE(blob_cell_dirname_ok("2147483648", &cell));
    TEST_ASSERT_TRUE(blob_cell_dirname_ok("1", &cell));
    TEST_ASSERT_EQUAL_INT(1, (int)cell);
    TEST_ASSERT_TRUE(blob_cell_dirname_ok("2147483647", &cell));
    TEST_ASSERT_EQUAL_INT(2147483647, (int)cell);
    TEST_ASSERT_TRUE(blob_cell_dirname_ok("42", NULL));
    TEST_ASSERT_FALSE(blob_cell_name(0, tiny, sizeof(tiny)));
    TEST_ASSERT_FALSE(blob_cell_name(-1, tiny, sizeof(tiny)));
    TEST_ASSERT_FALSE(blob_cell_name(10, tiny, sizeof(tiny)));
    TEST_ASSERT_TRUE(blob_cell_name(7, tiny, sizeof(tiny)));
    TEST_ASSERT_EQUAL_STRING("7", tiny);
    TEST_ASSERT_FALSE(blob_dir_slot_ok(NULL));

    object_rel(rel, sizeof(rel), 0);
    TEST_ASSERT_TRUE(blob_join(expect, sizeof(expect), g_root, rel));
    TEST_ASSERT_TRUE(blob_object_path(g_root, g_id, legacy, sizeof(legacy)));
    TEST_ASSERT_TRUE(blob_cell_object_path(g_root, 0, g_id, path, sizeof(path)));
    TEST_ASSERT_EQUAL_STRING(legacy, path);
    TEST_ASSERT_EQUAL_STRING(expect, path);
    TEST_ASSERT_TRUE(blob_temp_path(g_root, "abc", legacy, sizeof(legacy)));
    TEST_ASSERT_TRUE(blob_cell_temp_path(g_root, 0, "abc", path, sizeof(path)));
    TEST_ASSERT_EQUAL_STRING(legacy, path);
    TEST_ASSERT_TRUE(blob_quarantine_path(g_root, "abc", legacy, sizeof(legacy)));
    TEST_ASSERT_TRUE(blob_cell_quarantine_path(g_root, 0, "abc", path, sizeof(path)));
    TEST_ASSERT_EQUAL_STRING(legacy, path);
    TEST_ASSERT_TRUE(blob_unlock_path(g_root, unlock, sizeof(unlock)));
    TEST_ASSERT_TRUE(blob_join(expect, sizeof(expect), g_root, ".blob-unlock"));
    TEST_ASSERT_EQUAL_STRING(expect, unlock);
    TEST_ASSERT_NULL(strstr(unlock, "/0/"));

    TEST_ASSERT_FALSE(blob_cell_object_path(g_root, -1, g_id, path, sizeof(path)));
    TEST_ASSERT_FALSE(blob_cell_temp_path(g_root, -2, "abc", path, sizeof(path)));
    TEST_ASSERT_FALSE(blob_cell_quarantine_path(g_root, -3, "abc", path, sizeof(path)));
    TEST_ASSERT_FALSE(blob_cell_root(g_root, 0, path, sizeof(path)));
    TEST_ASSERT_FALSE(blob_cell_object_path(g_root, 1, "sha256:zz", path, sizeof(path)));
    TEST_ASSERT_FALSE(blob_cell_temp_path(g_root, 1, "nope/id", path, sizeof(path)));
    TEST_ASSERT_FALSE(blob_path_under_cell(g_root, -1, "tmp/a.part", path, sizeof(path)));

    TEST_ASSERT_TRUE(blob_join(target, sizeof(target), g_root, "legacy-target"));
    TEST_ASSERT_EQUAL_INT(0, touch_file(target));
    TEST_ASSERT_TRUE(blob_join(linkpath, sizeof(linkpath), g_root, "sha256"));
    TEST_ASSERT_EQUAL_INT(0, symlink(target, linkpath));
    TEST_ASSERT_TRUE(blob_object_path(g_root, g_id, path, sizeof(path)));
    TEST_ASSERT_EQUAL_INT(0, lstat(target, &st));
}

static void test_blob_cell_two_roots_same_sha(void) {
    char root_a[PATH_MAX];
    char root_b[PATH_MAX];
    char path_a[PATH_MAX];
    char path_b[PATH_MAX];
    char rel[96];
    char expect[PATH_MAX];
    char cell_dir[PATH_MAX];
    char temp_a[PATH_MAX];
    char quar_a[PATH_MAX];
    struct stat st;

    TEST_ASSERT_TRUE(blob_join(root_a, sizeof(root_a), g_root, "db-a"));
    TEST_ASSERT_TRUE(blob_join(root_b, sizeof(root_b), g_root, "db-b"));
    TEST_ASSERT_EQUAL_INT(0, mkdir(root_a, 0750));
    TEST_ASSERT_EQUAL_INT(0, mkdir(root_b, 0750));

    object_rel(rel, sizeof(rel), 1);
    TEST_ASSERT_TRUE(blob_cell_object_path(root_a, 1, g_id, path_a, sizeof(path_a)));
    TEST_ASSERT_TRUE(blob_cell_object_path(root_b, 1, g_id, path_b, sizeof(path_b)));
    TEST_ASSERT_TRUE(blob_join(expect, sizeof(expect), root_a, rel));
    TEST_ASSERT_EQUAL_STRING(expect, path_a);
    TEST_ASSERT_TRUE(blob_join(expect, sizeof(expect), root_b, rel));
    TEST_ASSERT_EQUAL_STRING(expect, path_b);
    TEST_ASSERT_TRUE(strcmp(path_a, path_b) != 0);
    TEST_ASSERT_NOT_NULL(strstr(path_a, "/1/sha256/aa/bb/"));
    TEST_ASSERT_NOT_NULL(strstr(path_b, "/1/sha256/aa/bb/"));

    TEST_ASSERT_TRUE(blob_cell_temp_path(root_a, 1, "abc", temp_a, sizeof(temp_a)));
    TEST_ASSERT_TRUE(blob_join(expect, sizeof(expect), root_a, "1/tmp/abc.part"));
    TEST_ASSERT_EQUAL_STRING(expect, temp_a);
    TEST_ASSERT_TRUE(blob_cell_quarantine_path(root_a, 1, "abc", quar_a, sizeof(quar_a)));
    TEST_ASSERT_TRUE(blob_join(expect, sizeof(expect), root_a, "1/quarantine/abc"));
    TEST_ASSERT_EQUAL_STRING(expect, quar_a);

    object_rel(rel, sizeof(rel), 2147483647);
    TEST_ASSERT_TRUE(blob_cell_object_path(root_a, 2147483647, g_id, path_a, sizeof(path_a)));
    TEST_ASSERT_TRUE(blob_join(expect, sizeof(expect), root_a, rel));
    TEST_ASSERT_EQUAL_STRING(expect, path_a);

    TEST_ASSERT_TRUE(blob_join(cell_dir, sizeof(cell_dir), root_a, "1"));
    TEST_ASSERT_TRUE(lstat(cell_dir, &st) != 0);
    TEST_ASSERT_EQUAL_INT(ENOENT, errno);
    TEST_ASSERT_TRUE(blob_join(cell_dir, sizeof(cell_dir), root_b, "1"));
    TEST_ASSERT_TRUE(lstat(cell_dir, &st) != 0);
    TEST_ASSERT_TRUE(blob_unlock_path(root_a, expect, sizeof(expect)));
    TEST_ASSERT_NOT_NULL(strstr(expect, "/.blob-unlock"));
    TEST_ASSERT_NULL(strstr(expect, "/1/"));
}

static void test_blob_cell_refuses_symlinks(void) {
    char keep[PATH_MAX];
    char cell[PATH_MAX];
    char slot[PATH_MAX];
    char path[PATH_MAX];
    char target[PATH_MAX];
    struct stat st;
    int fd;

    TEST_ASSERT_TRUE(blob_join(keep, sizeof(keep), g_root, "keep"));
    TEST_ASSERT_EQUAL_INT(0, mkdir(keep, 0750));
    TEST_ASSERT_TRUE(blob_join(target, sizeof(target), keep, "stay.part"));
    TEST_ASSERT_EQUAL_INT(0, touch_file(target));
    TEST_ASSERT_TRUE(blob_join(slot, sizeof(slot), keep, "sha256"));
    TEST_ASSERT_EQUAL_INT(0, mkdir(slot, 0750));
    TEST_ASSERT_TRUE(blob_join(slot, sizeof(slot), keep, "tmp"));
    TEST_ASSERT_EQUAL_INT(0, mkdir(slot, 0750));
    TEST_ASSERT_TRUE(blob_join(slot, sizeof(slot), keep, "quarantine"));
    TEST_ASSERT_EQUAL_INT(0, mkdir(slot, 0750));
    TEST_ASSERT_TRUE(blob_join(cell, sizeof(cell), g_root, "3"));
    TEST_ASSERT_EQUAL_INT(0, symlink(keep, cell));
    TEST_ASSERT_FALSE(blob_cell_object_path(g_root, 3, g_id, path, sizeof(path)));
    TEST_ASSERT_FALSE(blob_cell_temp_path(g_root, 3, "abc", path, sizeof(path)));
    TEST_ASSERT_FALSE(blob_cell_quarantine_path(g_root, 3, "abc", path, sizeof(path)));
    TEST_ASSERT_EQUAL_INT(0, lstat(target, &st));
    TEST_ASSERT_TRUE(S_ISREG(st.st_mode));

    TEST_ASSERT_TRUE(blob_join(cell, sizeof(cell), g_root, "4"));
    TEST_ASSERT_EQUAL_INT(0, mkdir(cell, 0750));
    TEST_ASSERT_TRUE(blob_join(target, sizeof(target), g_root, "sha-target"));
    TEST_ASSERT_EQUAL_INT(0, mkdir(target, 0750));
    TEST_ASSERT_TRUE(blob_join(slot, sizeof(slot), cell, "sha256"));
    TEST_ASSERT_EQUAL_INT(0, symlink(target, slot));
    TEST_ASSERT_FALSE(blob_cell_root(g_root, 4, path, sizeof(path)));
    TEST_ASSERT_EQUAL_INT(0, lstat(target, &st));
    TEST_ASSERT_TRUE(S_ISDIR(st.st_mode));

    TEST_ASSERT_TRUE(blob_join(cell, sizeof(cell), g_root, "5"));
    TEST_ASSERT_EQUAL_INT(0, mkdir(cell, 0750));
    TEST_ASSERT_TRUE(blob_join(target, sizeof(target), g_root, "tmp-target"));
    TEST_ASSERT_EQUAL_INT(0, mkdir(target, 0750));
    TEST_ASSERT_TRUE(blob_join(slot, sizeof(slot), cell, "tmp"));
    TEST_ASSERT_EQUAL_INT(0, symlink(target, slot));
    TEST_ASSERT_FALSE(blob_cell_temp_path(g_root, 5, "abc", path, sizeof(path)));
    TEST_ASSERT_EQUAL_INT(0, lstat(target, &st));

    TEST_ASSERT_TRUE(blob_join(cell, sizeof(cell), g_root, "6"));
    TEST_ASSERT_EQUAL_INT(0, mkdir(cell, 0750));
    TEST_ASSERT_TRUE(blob_join(target, sizeof(target), g_root, "quar-target"));
    TEST_ASSERT_EQUAL_INT(0, mkdir(target, 0750));
    TEST_ASSERT_TRUE(blob_join(slot, sizeof(slot), cell, "quarantine"));
    TEST_ASSERT_EQUAL_INT(0, symlink(target, slot));
    TEST_ASSERT_FALSE(blob_cell_quarantine_path(g_root, 6, "abc", path, sizeof(path)));
    TEST_ASSERT_EQUAL_INT(0, lstat(target, &st));

    TEST_ASSERT_TRUE(blob_join(cell, sizeof(cell), g_root, "9"));
    fd = open(cell, O_CREAT | O_WRONLY | O_CLOEXEC, 0640);
    TEST_ASSERT_TRUE(fd >= 0);
    TEST_ASSERT_EQUAL_INT(0, close(fd));
    TEST_ASSERT_FALSE(blob_cell_root(g_root, 9, path, sizeof(path)));

    TEST_ASSERT_TRUE(blob_join(cell, sizeof(cell), g_root, "10"));
    TEST_ASSERT_EQUAL_INT(0, mkdir(cell, 0750));
    TEST_ASSERT_TRUE(blob_join(slot, sizeof(slot), cell, "sha256"));
    fd = open(slot, O_CREAT | O_WRONLY | O_CLOEXEC, 0640);
    TEST_ASSERT_TRUE(fd >= 0);
    TEST_ASSERT_EQUAL_INT(0, close(fd));
    TEST_ASSERT_FALSE(blob_cell_object_path(g_root, 10, g_id, path, sizeof(path)));

    TEST_ASSERT_TRUE(blob_cell_object_path(g_root, 11, g_id, path, sizeof(path)));
    TEST_ASSERT_TRUE(blob_join(cell, sizeof(cell), g_root, "11"));
    TEST_ASSERT_TRUE(lstat(cell, &st) != 0);
    TEST_ASSERT_EQUAL_INT(ENOENT, errno);
    TEST_ASSERT_NOT_NULL(strstr(path, "/11/sha256/aa/bb/"));
}

int main(void) {
    UNITY_BEGIN();
    RUN_TEST(test_blob_cell_dirname_and_legacy);
    RUN_TEST(test_blob_cell_two_roots_same_sha);
    RUN_TEST(test_blob_cell_refuses_symlinks);
    return UNITY_END();
}
