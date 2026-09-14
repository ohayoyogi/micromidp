/*
 * <dirent.h> for a target whose libc does not have one.
 *
 * newlib's version for this configuration is a single #error: directory enumeration is not
 * something a C library can provide when there is no filesystem underneath it. On this
 * board there is one -- littlefs, in lfs_flash.c -- so the header it needs is supplied
 * here, ahead of the system include path.
 *
 * Only the four calls javacall/implementation/common/dir.c uses, and only the one field of
 * struct dirent it reads. A wider imitation would be a promise this port cannot keep.
 */

#ifndef VKVM_DIRENT_H
#define VKVM_DIRENT_H

#ifdef __cplusplus
extern "C" {
#endif

/* littlefs's own limit; a name longer than this cannot exist in the filesystem. */
#define NAME_MAX 255

struct dirent {
    char d_name[NAME_MAX + 1];
};

typedef struct vkvm_DIR DIR;

DIR           *opendir(const char *name);
struct dirent *readdir(DIR *dirp);
int            closedir(DIR *dirp);

#ifdef __cplusplus
}
#endif

#endif /* VKVM_DIRENT_H */
