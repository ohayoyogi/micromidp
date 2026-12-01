/*
 * The board's filesystem, as the rest of the application sees it.
 *
 * Everything else about it -- littlefs, the flash geometry, the POSIX layer -- is private
 * to lfs_flash.c. What the application needs is to get it mounted and to be able to say
 * whether that worked, because a VM that cannot read jwc_properties.ini fails several
 * steps later with a message about a missing property.
 */

#ifndef VKVM_FS_H
#define VKVM_FS_H

/** Mount, formatting only an entirely erased filesystem region. Returns 0 on success. */
int  vkvm_fs_mount(void);

/** Print where the filesystem is and how much of it is in use. */
void vkvm_fs_report(void);

/** List a directory to stdout -- the only way to see what is on the board. */
void vkvm_fs_list(const char *path);

#endif /* VKVM_FS_H */
