/*
 * Build a littlefs image on the host, for flashing to a board.
 *
 * The alternative was to embed the files in the firmware and have the board write them out
 * on first boot, which costs the space twice -- once in .rodata and once in the filesystem
 * -- on a part that has 4 MB for everything including a megabyte of romized classes.
 *
 * The geometry has to match src/lfs_flash.c exactly. It is not derived from a shared
 * header because that header is full of RP2350 register definitions; the four numbers are
 * repeated instead, and getting them wrong produces an image that mounts and is empty.
 */

#include <dirent.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>

#include "lfs.h"

#define FS_BLOCK_SIZE 4096
#define FS_PROG_SIZE  256

static unsigned char *image;
static long           image_size;

static int bd_read(const struct lfs_config *c, lfs_block_t block,
                   lfs_off_t off, void *buffer, lfs_size_t size) {
    (void) c;
    memcpy(buffer, image + (long) block * FS_BLOCK_SIZE + off, size);
    return 0;
}

static int bd_prog(const struct lfs_config *c, lfs_block_t block,
                   lfs_off_t off, const void *buffer, lfs_size_t size) {
    (void) c;
    memcpy(image + (long) block * FS_BLOCK_SIZE + off, buffer, size);
    return 0;
}

static int bd_erase(const struct lfs_config *c, lfs_block_t block) {
    (void) c;
    /* 0xFF, because that is what erased NOR flash reads as, and littlefs is entitled to
     * assume it. An image erased to zero mounts on the host and not on the board. */
    memset(image + (long) block * FS_BLOCK_SIZE, 0xFF, FS_BLOCK_SIZE);
    return 0;
}

static int bd_sync(const struct lfs_config *c) {
    (void) c;
    return 0;
}

static lfs_t lfs;
static struct lfs_config cfg;

static int copy_tree(const char *host_dir, const char *fs_dir) {
    DIR *d = opendir(host_dir);
    struct dirent *e;

    if (d == NULL) {
        fprintf(stderr, "cannot read %s\n", host_dir);
        return -1;
    }
    while ((e = readdir(d)) != NULL) {
        char host_path[4096], fs_path[512];
        struct stat st;

        if (strcmp(e->d_name, ".") == 0 || strcmp(e->d_name, "..") == 0) {
            continue;
        }
        snprintf(host_path, sizeof(host_path), "%s/%s", host_dir, e->d_name);
        snprintf(fs_path, sizeof(fs_path), "%s/%s", fs_dir, e->d_name);
        if (stat(host_path, &st) != 0) {
            continue;
        }

        if (S_ISDIR(st.st_mode)) {
            lfs_mkdir(&lfs, fs_path);
            if (copy_tree(host_path, fs_path) != 0) {
                closedir(d);
                return -1;
            }
        } else {
            FILE *in = fopen(host_path, "rb");
            lfs_file_t f;
            char buf[4096];
            size_t n;

            if (in == NULL) {
                continue;
            }
            if (lfs_file_open(&lfs, &f, fs_path, LFS_O_WRONLY | LFS_O_CREAT) < 0) {
                fprintf(stderr, "cannot create %s in the image\n", fs_path);
                fclose(in);
                closedir(d);
                return -1;
            }
            while ((n = fread(buf, 1, sizeof(buf), in)) > 0) {
                if (lfs_file_write(&lfs, &f, buf, (lfs_size_t) n) < 0) {
                    fprintf(stderr, "out of space writing %s\n", fs_path);
                    lfs_file_close(&lfs, &f);
                    fclose(in);
                    closedir(d);
                    return -1;
                }
            }
            lfs_file_close(&lfs, &f);
            fclose(in);
            printf("  %-40s %ld\n", fs_path, (long) st.st_size);
        }
    }
    closedir(d);
    return 0;
}

int main(int argc, char **argv) {
    FILE *out;

    if (argc != 4) {
        fprintf(stderr, "usage: mklfs <source-dir> <image> <size-bytes>\n");
        return 2;
    }
    image_size = strtol(argv[3], NULL, 0);
    image = malloc((size_t) image_size);
    if (image == NULL) {
        return 1;
    }
    memset(image, 0xFF, (size_t) image_size);

    memset(&cfg, 0, sizeof(cfg));
    cfg.read = bd_read; cfg.prog = bd_prog; cfg.erase = bd_erase; cfg.sync = bd_sync;
    cfg.read_size      = FS_PROG_SIZE;
    cfg.prog_size      = FS_PROG_SIZE;
    cfg.block_size     = FS_BLOCK_SIZE;
    cfg.block_count    = (lfs_size_t) (image_size / FS_BLOCK_SIZE);
    cfg.block_cycles   = 500;
    cfg.cache_size     = FS_PROG_SIZE;
    cfg.lookahead_size = 32;

    if (lfs_format(&lfs, &cfg) != 0 || lfs_mount(&lfs, &cfg) != 0) {
        fprintf(stderr, "cannot format the image\n");
        return 1;
    }
    if (copy_tree(argv[1], "") != 0) {
        return 1;
    }
    printf("  used %ld of %ld blocks\n", (long) lfs_fs_size(&lfs), (long) cfg.block_count);
    lfs_unmount(&lfs);

    out = fopen(argv[2], "wb");
    if (out == NULL) {
        return 1;
    }
    fwrite(image, 1, (size_t) image_size, out);
    fclose(out);
    return 0;
}
