/*
 * Unity Test File: blob_publish
 *
 * Two publishes of one plaintext leave one file. A different length conflicts.
 * A bad tag is quarantined. A bad unlock file is left in place.
 */

#include <src/hydrogen.h>
#include <unity.h>

#include <src/blob/blob.h>

#include <dirent.h>
#include <fcntl.h>
#include <string.h>
#include <sys/stat.h>

static char g_root[PATH_MAX];
static char g_name[] = "mail";
static BlobStoreConfig g_store;

static void remove_tree(const char *path);
static int count_regular(const char *path);
static void object_of(const unsigned char *plain, size_t len, char *id, size_t id_len, char *path);
static void test_blob_publish_twice_one_file(void);
static void test_blob_publish_size_conflict(void);
static void test_blob_publish_quarantines_bad_tag(void);
static void test_blob_publish_rejects_bad_input(void);
static void test_blob_unlock_create_and_keep_failure(void);
static void test_blob_sweep_temp_age(void);
static void test_blob_stores_open_ready_flag(void);
static void test_blob_guards_and_symlink(void);

void setUp(void) {
    char tmpl[] = "/tmp/hblobXXXXXX";
    char *made = mkdtemp(tmpl);

    memset(&g_store, 0, sizeof(g_store));
    g_root[0] = '\0';
    TEST_ASSERT_NOT_NULL(made);
    snprintf(g_root, sizeof(g_root), "%s", made);
    g_store.Name = g_name;
    g_store.Root = g_root;
    memset(g_store.Key, 'A', sizeof(g_store.Key));
    g_store.KeySet = true;
    g_store.MaxBytes = 1024 * 1024;
    g_store.DirMode = 02775;
    g_store.FileMode = 0440;
    g_store.TempMaxAgeHours = 24;
}

void tearDown(void) {
    if (g_root[0] != '\0') {
        remove_tree(g_root);
    }
    explicit_bzero(g_store.Key, sizeof(g_store.Key));
}

static void remove_tree(const char *path) {
    DIR *dir = opendir(path);

    if (!dir) {
        unlink(path);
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

static int count_symlinks(const char *path) {
    DIR *dir = opendir(path);
    int count = 0;

    if (!dir) {
        return 0;
    }
    for (;;) {
        struct dirent *ent = readdir(dir);
        char child[PATH_MAX];
        struct stat st;

        if (!ent) {
            break;
        }
        if (strcmp(ent->d_name, ".") == 0 || strcmp(ent->d_name, "..") == 0) {
            continue;
        }
        snprintf(child, sizeof(child), "%s/%s", path, ent->d_name);
        if (lstat(child, &st) == 0 && S_ISLNK(st.st_mode)) {
            count++;
        }
    }
    closedir(dir);
    return count;
}

static int count_regular(const char *path) {
    DIR *dir = opendir(path);
    int count = 0;

    if (!dir) {
        return 0;
    }
    for (;;) {
        struct dirent *ent = readdir(dir);
        char child[PATH_MAX];
        struct stat st;

        if (!ent) {
            break;
        }
        if (strcmp(ent->d_name, ".") == 0 || strcmp(ent->d_name, "..") == 0) {
            continue;
        }
        snprintf(child, sizeof(child), "%s/%s", path, ent->d_name);
        if (lstat(child, &st) != 0) {
            continue;
        }
        if (S_ISDIR(st.st_mode)) {
            count += count_regular(child);
        } else if (S_ISREG(st.st_mode)) {
            count++;
        }
    }
    closedir(dir);
    return count;
}

static void object_of(const unsigned char *plain, size_t len, char *id, size_t id_len, char *path) {
    TEST_ASSERT_TRUE(blob_plaintext_id(plain, len, id, id_len));
    TEST_ASSERT_TRUE(blob_object_path(g_root, id, path, PATH_MAX));
}

static void test_blob_publish_twice_one_file(void) {
    const unsigned char plain[] = "accounts";
    char id[BLOB_ID_TEXT_LEN + 1];
    char path[PATH_MAX];
    char tree[PATH_MAX];
    struct stat st;
    BlobPublishStatus first;
    BlobPublishStatus second;

    object_of(plain, sizeof(plain) - 1, id, sizeof(id), path);
    first = blob_publish(&g_store, id, plain, sizeof(plain) - 1);
    second = blob_publish(&g_store, id, plain, sizeof(plain) - 1);
    TEST_ASSERT_EQUAL_INT(BLOB_PUBLISH_STORED, first);
    TEST_ASSERT_EQUAL_INT(BLOB_PUBLISH_PRESENT, second);
    TEST_ASSERT_TRUE(blob_join(tree, sizeof(tree), g_root, "sha256"));
    TEST_ASSERT_EQUAL_INT(1, count_regular(tree));
    TEST_ASSERT_EQUAL_INT(0, lstat(path, &st));
    TEST_ASSERT_EQUAL_INT(0440, (int)(st.st_mode & 07777));
    TEST_ASSERT_EQUAL_INT(1, (int)st.st_nlink);
    TEST_ASSERT_EQUAL_INT(0, lstat(tree, &st));
    TEST_ASSERT_EQUAL_INT(02775, (int)(st.st_mode & 07777));
}

static void test_blob_publish_size_conflict(void) {
    const unsigned char plain[] = "accounts";
    char id[BLOB_ID_TEXT_LEN + 1];
    char path[PATH_MAX];
    int fd;
    char got[8];
    ssize_t n;

    object_of(plain, sizeof(plain) - 1, id, sizeof(id), path);
    TEST_ASSERT_EQUAL_INT(BLOB_PUBLISH_STORED, blob_publish(&g_store, id, plain, sizeof(plain) - 1));
    TEST_ASSERT_EQUAL_INT(0, chmod(path, 0600));
    fd = open(path, O_WRONLY | O_TRUNC | O_NOFOLLOW);
    TEST_ASSERT_TRUE(fd >= 0);
    TEST_ASSERT_EQUAL_INT(2, (int)write(fd, "no", 2));
    TEST_ASSERT_EQUAL_INT(0, close(fd));
    TEST_ASSERT_EQUAL_INT(BLOB_PUBLISH_CONFLICT,
                          blob_publish(&g_store, id, plain, sizeof(plain) - 1));
    fd = open(path, O_RDONLY | O_NOFOLLOW);
    TEST_ASSERT_TRUE(fd >= 0);
    n = read(fd, got, sizeof(got));
    close(fd);
    TEST_ASSERT_EQUAL_INT(2, (int)n);
    TEST_ASSERT_EQUAL_MEMORY("no", got, 2);
}

static void test_blob_publish_quarantines_bad_tag(void) {
    const unsigned char plain[] = "accounts";
    char id[BLOB_ID_TEXT_LEN + 1];
    char path[PATH_MAX];
    char quarantine[PATH_MAX];
    unsigned char *cipher = NULL;
    unsigned char back[16];
    size_t back_len = 0;
    int fd;

    object_of(plain, sizeof(plain) - 1, id, sizeof(id), path);
    TEST_ASSERT_EQUAL_INT(BLOB_PUBLISH_STORED, blob_publish(&g_store, id, plain, sizeof(plain) - 1));
    TEST_ASSERT_TRUE(blob_read_exact(path, sizeof(plain) - 1 + BLOB_OVERHEAD, &cipher));
    TEST_ASSERT_EQUAL_INT(0, chmod(path, 0600));
    cipher[BLOB_HEADER_LEN] ^= 0x5a;
    fd = open(path, O_WRONLY | O_TRUNC | O_NOFOLLOW);
    TEST_ASSERT_TRUE(fd >= 0);
    TEST_ASSERT_EQUAL_INT((int)(sizeof(plain) - 1 + BLOB_OVERHEAD),
                          (int)write(fd, cipher, sizeof(plain) - 1 + BLOB_OVERHEAD));
    TEST_ASSERT_EQUAL_INT(0, close(fd));
    free(cipher);
    TEST_ASSERT_EQUAL_INT(BLOB_PUBLISH_STORED, blob_publish(&g_store, id, plain, sizeof(plain) - 1));
    TEST_ASSERT_TRUE(blob_join(quarantine, sizeof(quarantine), g_root, "quarantine"));
    TEST_ASSERT_EQUAL_INT(1, count_regular(quarantine));
    TEST_ASSERT_TRUE(blob_read_exact(path, sizeof(plain) - 1 + BLOB_OVERHEAD, &cipher));
    TEST_ASSERT_TRUE(blob_decrypt(g_store.Key, cipher, sizeof(plain) - 1 + BLOB_OVERHEAD,
                                  back, sizeof(back), &back_len));
    TEST_ASSERT_EQUAL_MEMORY(plain, back, sizeof(plain) - 1);
    free(cipher);
    explicit_bzero(back, sizeof(back));
}

static void test_blob_publish_rejects_bad_input(void) {
    const unsigned char plain[] = "accounts";
    char id[BLOB_ID_TEXT_LEN + 1];
    char missing[PATH_MAX];
    struct stat st;

    TEST_ASSERT_TRUE(blob_plaintext_id(plain, sizeof(plain) - 1, id, sizeof(id)));
    TEST_ASSERT_EQUAL_INT(BLOB_PUBLISH_ERROR, blob_publish(NULL, id, plain, sizeof(plain) - 1));
    TEST_ASSERT_EQUAL_INT(BLOB_PUBLISH_ERROR, blob_publish(&g_store, id, plain, 0));
    TEST_ASSERT_EQUAL_INT(BLOB_PUBLISH_ERROR, blob_publish(&g_store, "sha256:nope", plain, sizeof(plain) - 1));
    g_store.MaxBytes = 4;
    TEST_ASSERT_EQUAL_INT(BLOB_PUBLISH_ERROR, blob_publish(&g_store, id, plain, sizeof(plain) - 1));
    g_store.MaxBytes = 1024 * 1024;
    g_store.KeySet = false;
    TEST_ASSERT_EQUAL_INT(BLOB_PUBLISH_ERROR, blob_publish(&g_store, id, plain, sizeof(plain) - 1));
    g_store.KeySet = true;
    TEST_ASSERT_TRUE(blob_join(missing, sizeof(missing), g_root, "missing"));
    g_store.Root = missing;
    TEST_ASSERT_EQUAL_INT(BLOB_UNLOCK_DOWN, blob_unlock(&g_store));
    TEST_ASSERT_TRUE(lstat(missing, &st) != 0);
    TEST_ASSERT_EQUAL_INT(BLOB_PUBLISH_ERROR, blob_publish(&g_store, id, plain, sizeof(plain) - 1));
    g_store.Root = g_root;
}

static void test_blob_unlock_create_and_keep_failure(void) {
    char path[PATH_MAX];
    unsigned char *first = NULL;
    unsigned char *second = NULL;
    unsigned char saved_key[BLOBS_KEY_LEN];
    size_t marker_len = sizeof(BLOB_UNLOCK_PLAINTEXT) - 1;
    int fd;

    TEST_ASSERT_EQUAL_INT(BLOB_UNLOCK_OPEN, blob_unlock(&g_store));
    TEST_ASSERT_EQUAL_INT(BLOB_UNLOCK_OPEN, blob_unlock(&g_store));
    TEST_ASSERT_TRUE(blob_unlock_path(g_root, path, sizeof(path)));
    TEST_ASSERT_TRUE(blob_read_exact(path, marker_len + BLOB_OVERHEAD, &first));
    memcpy(saved_key, g_store.Key, sizeof(saved_key));
    memset(g_store.Key, 'B', sizeof(g_store.Key));
    TEST_ASSERT_EQUAL_INT(BLOB_UNLOCK_DOWN, blob_unlock(&g_store));
    TEST_ASSERT_TRUE(blob_read_exact(path, marker_len + BLOB_OVERHEAD, &second));
    TEST_ASSERT_EQUAL_MEMORY(first, second, marker_len + BLOB_OVERHEAD);
    free(second);
    second = NULL;
    memcpy(g_store.Key, saved_key, sizeof(saved_key));
    TEST_ASSERT_EQUAL_INT(0, chmod(path, 0600));
    first[BLOB_HEADER_LEN] ^= 0x11;
    fd = open(path, O_WRONLY | O_TRUNC | O_NOFOLLOW);
    TEST_ASSERT_TRUE(fd >= 0);
    TEST_ASSERT_EQUAL_INT((int)(marker_len + BLOB_OVERHEAD),
                          (int)write(fd, first, marker_len + BLOB_OVERHEAD));
    TEST_ASSERT_EQUAL_INT(0, close(fd));
    TEST_ASSERT_EQUAL_INT(BLOB_UNLOCK_DOWN, blob_unlock(&g_store));
    TEST_ASSERT_TRUE(blob_read_exact(path, marker_len + BLOB_OVERHEAD, &second));
    TEST_ASSERT_EQUAL_MEMORY(first, second, marker_len + BLOB_OVERHEAD);
    free(first);
    free(second);
    explicit_bzero(saved_key, sizeof(saved_key));
    TEST_ASSERT_EQUAL_INT(BLOB_UNLOCK_DOWN, blob_unlock(NULL));
    TEST_ASSERT_FALSE(blob_unlock_matches(NULL, path));
    TEST_ASSERT_FALSE(blob_create_unlock(NULL, path));
}

static void test_blob_sweep_temp_age(void) {
    char dirpath[PATH_MAX];
    char old_path[PATH_MAX];
    char edge_path[PATH_MAX];
    char new_path[PATH_MAX];
    char note_path[PATH_MAX];
    char dir_part[PATH_MAX];
    time_t now = 1700000000;
    time_t limit = 24 * 3600;
    struct timespec ts[2];
    struct stat st;
    int fd;

    TEST_ASSERT_TRUE(blob_ensure_store_dirs(&g_store));
    TEST_ASSERT_TRUE(blob_join(dirpath, sizeof(dirpath), g_root, "tmp"));
    TEST_ASSERT_TRUE(blob_join(old_path, sizeof(old_path), dirpath, "old.part"));
    TEST_ASSERT_TRUE(blob_join(edge_path, sizeof(edge_path), dirpath, "edge.part"));
    TEST_ASSERT_TRUE(blob_join(new_path, sizeof(new_path), dirpath, "new.part"));
    TEST_ASSERT_TRUE(blob_join(note_path, sizeof(note_path), dirpath, "note.txt"));
    TEST_ASSERT_TRUE(blob_join(dir_part, sizeof(dir_part), dirpath, "dir.part"));
    fd = open(old_path, O_CREAT | O_WRONLY, 0640);
    TEST_ASSERT_TRUE(fd >= 0);
    close(fd);
    fd = open(edge_path, O_CREAT | O_WRONLY, 0640);
    TEST_ASSERT_TRUE(fd >= 0);
    close(fd);
    fd = open(new_path, O_CREAT | O_WRONLY, 0640);
    TEST_ASSERT_TRUE(fd >= 0);
    close(fd);
    fd = open(note_path, O_CREAT | O_WRONLY, 0640);
    TEST_ASSERT_TRUE(fd >= 0);
    close(fd);
    TEST_ASSERT_EQUAL_INT(0, mkdir(dir_part, 0750));
    ts[0].tv_sec = 0;
    ts[0].tv_nsec = UTIME_OMIT;
    ts[1].tv_nsec = 0;
    ts[1].tv_sec = now - limit - 5;
    TEST_ASSERT_EQUAL_INT(0, utimensat(AT_FDCWD, old_path, ts, 0));
    ts[1].tv_sec = now - limit;
    TEST_ASSERT_EQUAL_INT(0, utimensat(AT_FDCWD, edge_path, ts, 0));
    ts[1].tv_sec = now;
    TEST_ASSERT_EQUAL_INT(0, utimensat(AT_FDCWD, new_path, ts, 0));
    TEST_ASSERT_TRUE(blob_sweep_temp(&g_store, now));
    TEST_ASSERT_TRUE(lstat(old_path, &st) != 0);
    TEST_ASSERT_EQUAL_INT(0, lstat(edge_path, &st));
    TEST_ASSERT_EQUAL_INT(0, lstat(new_path, &st));
    TEST_ASSERT_EQUAL_INT(0, lstat(note_path, &st));
    TEST_ASSERT_EQUAL_INT(0, lstat(dir_part, &st));
    g_store.TempMaxAgeHours = 0;
    TEST_ASSERT_FALSE(blob_sweep_temp(&g_store, now));
    TEST_ASSERT_FALSE(blob_sweep_temp(NULL, now));
}

static void test_blob_stores_open_ready_flag(void) {
    BlobsConfig config;
    char missing[PATH_MAX];
    struct stat st;

    memset(&config, 0, sizeof(config));
    TEST_ASSERT_TRUE(blob_join(missing, sizeof(missing), g_root, "missing"));
    config.Enabled = false;
    config.StoreCount = 1;
    config.Stores[0] = g_store;
    config.Stores[0].Root = missing;
    blob_stores_open(&config);
    TEST_ASSERT_FALSE(blob_store_is_ready(0));
    TEST_ASSERT_TRUE(lstat(missing, &st) != 0);

    config.Enabled = true;
    config.Stores[0].Root = g_root;
    blob_stores_open(&config);
    TEST_ASSERT_TRUE(blob_store_is_ready(0));
    TEST_ASSERT_FALSE(blob_store_is_ready(1));
    TEST_ASSERT_FALSE(blob_store_is_ready(BLOBS_MAX_STORES));
    blob_stores_open(NULL);
    TEST_ASSERT_FALSE(blob_store_is_ready(0));
}

static void test_blob_guards_and_symlink(void) {
    const unsigned char plain[] = "accounts";
    const unsigned char other[] = "password";
    char id[BLOB_ID_TEXT_LEN + 1];
    char path[PATH_MAX];
    char tree[PATH_MAX];
    char quarantine[PATH_MAX];
    char nested[PATH_MAX];
    char small[PATH_MAX];
    char empty_name[1] = { '\0' };
    char relative[] = "relative";
    unsigned char cipher[sizeof(other) - 1 + BLOB_OVERHEAD];
    unsigned char back[16];
    unsigned char *got = NULL;
    BlobStoreConfig blank;
    struct stat st;
    size_t cipher_len = 0;
    size_t back_len = 0;
    int fd;

    TEST_ASSERT_EQUAL_STRING("(unnamed)", blob_store_label(NULL));
    blank = g_store;
    blank.Name = NULL;
    TEST_ASSERT_EQUAL_STRING("(unnamed)", blob_store_label(&blank));
    blank.Name = empty_name;
    TEST_ASSERT_EQUAL_STRING("(unnamed)", blob_store_label(&blank));
    TEST_ASSERT_FALSE(blob_fsync_fd(-1));
    TEST_ASSERT_FALSE(blob_mkdir_mode(NULL, 02775));
    TEST_ASSERT_FALSE(blob_mkdir_mode("", 02775));
    TEST_ASSERT_FALSE(blob_ensure_store_dirs(NULL));
    blank.Root = relative;
    TEST_ASSERT_FALSE(blob_ensure_store_dirs(&blank));
    TEST_ASSERT_FALSE(blob_mkdir_fanout(NULL, "nope"));
    TEST_ASSERT_FALSE(blob_mkdir_fanout(&g_store, "nope"));
    TEST_ASSERT_FALSE(blob_read_exact(NULL, 1, &got));
    TEST_ASSERT_FALSE(blob_read_exact(g_root, 0, &got));
    TEST_ASSERT_FALSE(blob_read_exact(g_root, 4, &got));
    TEST_ASSERT_NULL(got);
    TEST_ASSERT_FALSE(blob_write_ciphertext_file(NULL, plain, 1, 0440));
    TEST_ASSERT_FALSE(blob_write_ciphertext_file(g_root, plain, 1, 0440));
    TEST_ASSERT_FALSE(blob_quarantine_move(NULL, g_root));
    TEST_ASSERT_EQUAL_INT(BLOB_EXISTING_ERROR,
                          blob_classify_existing(NULL, g_root, NULL, plain, sizeof(plain) - 1));
    TEST_ASSERT_FALSE(blob_fsync_parent(NULL));
    TEST_ASSERT_FALSE(blob_fsync_parent("noslash"));
    TEST_ASSERT_FALSE(blob_fsync_parent("/"));
    TEST_ASSERT_FALSE(blob_fsync_parent("/no/such/blob-object"));
    TEST_ASSERT_EQUAL_INT(BLOB_PUBLISH_ERROR, blob_commit(NULL, g_root, g_root, plain, sizeof(plain) - 1));
    g_store.TempMaxAgeHours = 169;
    TEST_ASSERT_FALSE(blob_sweep_temp(&g_store, 1700000000));
    g_store.TempMaxAgeHours = 24;
    TEST_ASSERT_FALSE(blob_sweep_temp(&g_store, 1700000000));

    TEST_ASSERT_TRUE(blob_join(nested, sizeof(nested), g_root, "nope/child"));
    TEST_ASSERT_FALSE(blob_mkdir_mode(nested, 02775));
    TEST_ASSERT_TRUE(blob_join(small, sizeof(small), g_root, "small"));
    fd = open(small, O_CREAT | O_WRONLY | O_CLOEXEC, 0640);
    TEST_ASSERT_TRUE(fd >= 0);
    TEST_ASSERT_EQUAL_INT(2, (int)write(fd, "ab", 2));
    TEST_ASSERT_EQUAL_INT(0, close(fd));
    TEST_ASSERT_FALSE(blob_read_exact(small, 4, &got));
    TEST_ASSERT_NULL(got);
    blank = g_store;
    blank.Root = NULL;
    object_of(plain, sizeof(plain) - 1, id, sizeof(id), path);
    TEST_ASSERT_FALSE(blob_mkdir_fanout(&blank, id));

    TEST_ASSERT_EQUAL_INT(BLOB_PUBLISH_STORED, blob_publish(&g_store, id, plain, sizeof(plain) - 1));
    TEST_ASSERT_EQUAL_INT(0, chmod(path, 0600));
    TEST_ASSERT_EQUAL_INT(0, unlink(path));
    TEST_ASSERT_EQUAL_INT(0, symlink("elsewhere", path));
    TEST_ASSERT_EQUAL_INT(BLOB_PUBLISH_STORED, blob_publish(&g_store, id, plain, sizeof(plain) - 1));
    TEST_ASSERT_TRUE(blob_join(quarantine, sizeof(quarantine), g_root, "quarantine"));
    TEST_ASSERT_EQUAL_INT(1, count_symlinks(quarantine));
    TEST_ASSERT_EQUAL_INT(0, lstat(path, &st));
    TEST_ASSERT_TRUE(S_ISREG(st.st_mode));

    TEST_ASSERT_TRUE(blob_encrypt(g_store.Key, other, sizeof(other) - 1,
                                  cipher, sizeof(cipher), &cipher_len));
    TEST_ASSERT_EQUAL_INT(0, chmod(path, 0600));
    fd = open(path, O_WRONLY | O_TRUNC | O_NOFOLLOW | O_CLOEXEC);
    TEST_ASSERT_TRUE(fd >= 0);
    TEST_ASSERT_EQUAL_INT((int)cipher_len, (int)write(fd, cipher, cipher_len));
    TEST_ASSERT_EQUAL_INT(0, close(fd));
    TEST_ASSERT_EQUAL_INT(BLOB_PUBLISH_STORED, blob_publish(&g_store, id, plain, sizeof(plain) - 1));
    TEST_ASSERT_EQUAL_INT(1, count_regular(quarantine));
    TEST_ASSERT_TRUE(blob_read_exact(path, sizeof(plain) - 1 + BLOB_OVERHEAD, &got));
    TEST_ASSERT_TRUE(blob_decrypt(g_store.Key, got, sizeof(plain) - 1 + BLOB_OVERHEAD,
                                  back, sizeof(back), &back_len));
    TEST_ASSERT_EQUAL_MEMORY(plain, back, sizeof(plain) - 1);
    free(got);
    explicit_bzero(cipher, sizeof(cipher));
    explicit_bzero(back, sizeof(back));
    explicit_bzero(blank.Key, sizeof(blank.Key));
    TEST_ASSERT_TRUE(blob_join(tree, sizeof(tree), g_root, "sha256"));
    TEST_ASSERT_EQUAL_INT(1, count_regular(tree));
}

int main(void) {
    UNITY_BEGIN();
    RUN_TEST(test_blob_publish_twice_one_file);
    RUN_TEST(test_blob_publish_size_conflict);
    RUN_TEST(test_blob_publish_quarantines_bad_tag);
    RUN_TEST(test_blob_publish_rejects_bad_input);
    RUN_TEST(test_blob_unlock_create_and_keep_failure);
    RUN_TEST(test_blob_sweep_temp_age);
    RUN_TEST(test_blob_stores_open_ready_flag);
    RUN_TEST(test_blob_guards_and_symlink);
    return UNITY_END();
}
