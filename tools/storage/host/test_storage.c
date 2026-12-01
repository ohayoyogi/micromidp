#include "storage_host.h"
#include <errno.h>
#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

int vkvm_fs_mount(void);
int _open(const char *name, int flags, ...);
int _close(int fd);
int _read(int fd, char *buf, int len);
int _write(int fd, char *buf, int len);
int rename(const char *from, const char *to);
int mkdir(const char *name, mode_t mode);
int _stat(const char *name, struct stat *st);

#define FS_OFFSET 0x150000u
#define FS_SIZE (STORAGE_FLASH_BYTES - FS_OFFSET - 4096u)
#define CHECK(x) do { if (!(x)) { fprintf(stderr, "FAIL:%s:%d: %s (errno=%d)\n", __FILE__, __LINE__, #x, errno); return 1; } } while (0)

static int put_file(const char *name, const char *text) {
    int fd = _open(name, O_WRONLY | O_CREAT | O_TRUNC);
    CHECK(fd >= 0);
    CHECK(_write(fd, (char *)text, (int)strlen(text)) == (int)strlen(text));
    CHECK(_close(fd) == 0);
    return 0;
}

static int get_file(const char *name, char *out, size_t cap) {
    int fd = _open(name, O_RDONLY);
    int n;
    CHECK(fd >= 0);
    n = _read(fd, out, (int)cap - 1);
    CHECK(n >= 0);
    out[n] = '\0';
    CHECK(_close(fd) == 0);
    return n;
}

static int mount_blank(void) {
    storage_reset();
    CHECK(vkvm_fs_mount() == 0);
    CHECK(storage_erase_calls > 0);
    return 0;
}

static int test_blank(void) {
    return mount_blank();
}

static int test_preserve(const char *self) {
    unsigned char before[STORAGE_FLASH_BYTES];
    char path[] = "/tmp/rp2350-storage-fixture-XXXXXX";
    FILE *fixture;
    int fixture_fd;
    CHECK(mount_blank() == 0);
    CHECK(put_file("keep", "persistent") == 0);
    memcpy(before, storage_flash, sizeof(before));
    /* A second mount is a no-op and must not format or erase a valid filesystem. */
    storage_program_calls = storage_erase_calls = 0;
    CHECK(vkvm_fs_mount() == 0);
    CHECK(storage_program_calls == 0 && storage_erase_calls == 0);
    CHECK(memcmp(before, storage_flash, sizeof(before)) == 0);
    fixture_fd = mkstemp(path);
    CHECK(fixture_fd >= 0);
    fixture = fdopen(fixture_fd, "wb");
    CHECK(fixture != NULL);
    CHECK(fwrite(before, 1, sizeof(before), fixture) == sizeof(before));
    CHECK(fclose(fixture) == 0);
    execl(self, self, "reload", path, (char *)NULL);
    perror("exec reload");
    return 1;
}

static int test_reload(const char *path) {
    char text[32];
    FILE *fixture;
    storage_reset();
    fixture = fopen(path, "rb");
    CHECK(fixture != NULL);
    CHECK(fread(storage_flash, 1, sizeof(storage_flash), fixture) == sizeof(storage_flash));
    CHECK(fclose(fixture) == 0);
    CHECK(unlink(path) == 0);
    CHECK(vkvm_fs_mount() == 0);
    CHECK(storage_program_calls == 0 && storage_erase_calls == 0);
    CHECK(get_file("keep", text, sizeof(text)) == 10 && strcmp(text, "persistent") == 0);
    return 0;
}

static int test_corrupt(const char *self) {
    unsigned char before[STORAGE_FLASH_BYTES];
    char path[] = "/tmp/rp2350-storage-corrupt-XXXXXX";
    FILE *fixture;
    int fixture_fd;
    CHECK(mount_blank() == 0);
    CHECK(put_file("valid", "metadata") == 0);
    memset(storage_flash + FS_OFFSET, 0xff, 4096);
    storage_flash[FS_OFFSET + 4096 + 8] ^= 0x01;
    memcpy(before, storage_flash, sizeof(before));
    fixture_fd = mkstemp(path);
    CHECK(fixture_fd >= 0);
    fixture = fdopen(fixture_fd, "wb");
    CHECK(fixture != NULL);
    CHECK(fwrite(before, 1, sizeof(before), fixture) == sizeof(before));
    CHECK(fclose(fixture) == 0);
    execl(self, self, "corrupt-reload", path, (char *)NULL);
    perror("exec corrupt reload");
    return 1;
}

static int test_corrupt_reload(const char *path) {
    unsigned char before[STORAGE_FLASH_BYTES];
    FILE *fixture;
    storage_reset();
    fixture = fopen(path, "rb");
    CHECK(fixture != NULL);
    CHECK(fread(storage_flash, 1, sizeof(storage_flash), fixture) == sizeof(storage_flash));
    CHECK(fclose(fixture) == 0);
    CHECK(unlink(path) == 0);
    memcpy(before, storage_flash, sizeof(before));
    CHECK(vkvm_fs_mount() != 0);
    CHECK(storage_program_calls == 0 && storage_erase_calls == 0);
    CHECK(memcmp(before, storage_flash, sizeof(before)) == 0);
    return 0;
}

static int test_tail(void) {
    unsigned char before[STORAGE_FLASH_BYTES];
    storage_reset();
    storage_flash[FS_OFFSET + FS_SIZE - 1] = 0x00;
    memcpy(before, storage_flash, sizeof(before));
    CHECK(vkvm_fs_mount() != 0);
    CHECK(storage_program_calls == 0 && storage_erase_calls == 0);
    CHECK(memcmp(before, storage_flash, sizeof(before)) == 0);
    return 0;
}

static int test_rename(void) {
    char text[32];
    struct stat st;
    CHECK(mount_blank() == 0);
    CHECK(put_file("source", "new") == 0);
    CHECK(put_file("dest", "old") == 0);
    CHECK(rename("source", "dest") == 0);
    CHECK(get_file("dest", text, sizeof(text)) == 3 && strcmp(text, "new") == 0);
    CHECK(_open("source", O_RDONLY) < 0 && errno == ENOENT);
    CHECK(put_file("same", "same") == 0);
    CHECK(rename("same", "same") == 0);
    CHECK(get_file("same", text, sizeof(text)) == 4 && strcmp(text, "same") == 0);
    CHECK(mkdir("dir", 0755) == 0);
    CHECK(rename("missing", "dest") < 0);
    CHECK(get_file("dest", text, sizeof(text)) == 3 && strcmp(text, "new") == 0);
    CHECK(rename("dest", "dir") < 0);
    CHECK(_stat("dir", &st) == 0 && S_ISDIR(st.st_mode));
    CHECK(get_file("dest", text, sizeof(text)) == 3 && strcmp(text, "new") == 0);
    return 0;
}

static int test_rename_fail(const char *self) {
    char path[] = "/tmp/rp2350-storage-rename-XXXXXX";
    FILE *fixture;
    int fixture_fd;
    CHECK(mount_blank() == 0);
    CHECK(put_file("source", "new") == 0);
    CHECK(put_file("dest", "old") == 0);
    storage_fail_program = 1;
    CHECK(rename("source", "dest") < 0);
    storage_fail_program = 0;
    fixture_fd = mkstemp(path);
    CHECK(fixture_fd >= 0);
    fixture = fdopen(fixture_fd, "wb");
    CHECK(fixture != NULL);
    CHECK(fwrite(storage_flash, 1, sizeof(storage_flash), fixture) == sizeof(storage_flash));
    CHECK(fclose(fixture) == 0);
    execl(self, self, "rename-reload", path, (char *)NULL);
    perror("exec rename reload");
    return 1;
}

static int test_rename_reload(const char *path) {
    char text[32];
    FILE *fixture;
    storage_reset();
    fixture = fopen(path, "rb");
    CHECK(fixture != NULL);
    CHECK(fread(storage_flash, 1, sizeof(storage_flash), fixture) == sizeof(storage_flash));
    CHECK(fclose(fixture) == 0);
    CHECK(unlink(path) == 0);
    CHECK(vkvm_fs_mount() == 0);
    CHECK(get_file("dest", text, sizeof(text)) == 3 && strcmp(text, "old") == 0);
    CHECK(get_file("source", text, sizeof(text)) == 3 && strcmp(text, "new") == 0);
    return 0;
}

static int test_close_failure(void) {
    int fd, reused;
    CHECK(mount_blank() == 0);
    fd = _open("close-failure", O_WRONLY | O_CREAT | O_TRUNC);
    CHECK(fd >= 0);
    CHECK(_write(fd, "pending", 7) == 7);
    storage_fail_program = 1;
    errno = 0;
    CHECK(_close(fd) < 0 && errno == EIO);
    storage_fail_program = 0;
    reused = _open("reused", O_WRONLY | O_CREAT | O_TRUNC);
    CHECK(reused == fd);
    CHECK(_close(reused) == 0);
    return 0;
}

int main(int argc, char **argv) {
    if (argc < 2 || argc > 3 || (argc == 3 && strcmp(argv[1], "reload") != 0 && strcmp(argv[1], "corrupt-reload") != 0 && strcmp(argv[1], "rename-reload") != 0)) return 2;
    if (strcmp(argv[1], "blank") == 0) return test_blank();
    if (strcmp(argv[1], "preserve") == 0) return test_preserve(argv[0]);
    if (strcmp(argv[1], "reload") == 0 && argc == 3) return test_reload(argv[2]);
    if (strcmp(argv[1], "corrupt-reload") == 0 && argc == 3) return test_corrupt_reload(argv[2]);
    if (strcmp(argv[1], "tail") == 0) return test_tail();
    if (strcmp(argv[1], "rename-fail") == 0) return test_rename_fail(argv[0]);
    if (strcmp(argv[1], "rename-reload") == 0 && argc == 3) return test_rename_reload(argv[2]);
    if (strcmp(argv[1], "corrupt") == 0) return test_corrupt(argv[0]);
    if (strcmp(argv[1], "rename") == 0) return test_rename();
    if (strcmp(argv[1], "close") == 0) return test_close_failure();
    return 2;
}
