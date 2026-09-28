/*
 * Files.
 *
 * Everything MIDP persists comes through here: the suite storage, RMS, the installed
 * jars, the skin resources. It is POSIX open/read/write, and the interesting parts are
 * not the syscalls but three details that have each cost this project real time.
 *
 * 1. Paths arrive as (javacall_utf16*, length) and are NOT nul-terminated.
 *    vkvm_path.h owns the conversion; nothing here may hand a javacall path to libc
 *    directly. See that header for the device-prefix rule that goes with it.
 *
 * 2. javacall_handle is void*, and a descriptor of 0 is a perfectly good fd.
 *    Storing the fd directly in the handle makes stdin's descriptor indistinguishable
 *    from "no handle", so it is stored as fd+1 and translated at the boundary. The
 *    alternative -- allocating a wrapper per open file -- costs an allocation on a path
 *    that MIDP takes constantly.
 *
 * 3. Open for reading must not be able to truncate.
 *    The suite jar can live on read-only media (app0: on the Vita), and a read path that
 *    falls back to a writable mode destroys the content it was asked to read. miniJVM's
 *    InnerRandomAccessFile did exactly that -- "rb+" then "wb+" on failure -- and MIDPath
 *    opened suite jars "rws". Both were bugs. Here the flags are translated literally and
 *    there is no fallback: if the mode the caller asked for cannot be had, it fails.
 */

#include <javacall_file.h>

#include "vkvm_path.h"
#include "vkvm_log.h"

#include <errno.h>
#include <fcntl.h>
#include <string.h>
#include <stdio.h>
#include <sys/stat.h>
#include <sys/types.h>
#include <unistd.h>

/* fd <-> handle. 0 is a valid fd, so the handle is fd+1 and NULL means "none". */
#define FD_TO_HANDLE(fd) ((javacall_handle) (long) ((fd) + 1))
#define HANDLE_TO_FD(h)  ((int) ((long) (h)) - 1)

javacall_result javacall_file_init(void) {
    return JAVACALL_OK;
}

javacall_result javacall_file_finalize(void) {
    return JAVACALL_OK;
}

javacall_result javacall_file_open(const javacall_utf16 *unicodeFileName,
                                   int fileNameLen, int flags,
                                   javacall_handle *handle) {
    char path[VKVM_PATH_MAX];
    int  oflags = 0;
    int  fd;

    if (handle == NULL) {
        return JAVACALL_FAIL;
    }
    *handle = NULL;

    if (vkvm_path_from_utf16(unicodeFileName, fileNameLen,
                             path, sizeof(path)) != JAVACALL_OK) {
        return JAVACALL_FAIL;
    }

    /*
     * Translated one for one. The JAVACALL_FILE_O_* values happen to match the Linux
     * O_* values, but they are a separate interface and a target whose libc numbers them
     * differently would break silently -- in the worst way, by opening for write what was
     * meant to be read. So the mapping is written out.
     */
    if ((flags & JAVACALL_FILE_O_RDWR) == JAVACALL_FILE_O_RDWR) {
        oflags = O_RDWR;
    } else if ((flags & JAVACALL_FILE_O_WRONLY) == JAVACALL_FILE_O_WRONLY) {
        oflags = O_WRONLY;
    } else {
        oflags = O_RDONLY;
    }
    if (flags & JAVACALL_FILE_O_CREAT)  { oflags |= O_CREAT;  }
    if (flags & JAVACALL_FILE_O_TRUNC)  { oflags |= O_TRUNC;  }
    if (flags & JAVACALL_FILE_O_APPEND) { oflags |= O_APPEND; }

    /*
     * The MinGW CRT opens descriptors in text mode by default. That mode treats
     * 0x1a as EOF, which truncates binary resources such as skin.bin and JARs even
     * though stat() reports their complete size. O_BINARY is absent on POSIX
     * targets, so this keeps the shared implementation portable.
     */
#ifdef O_BINARY
    oflags |= O_BINARY;
#endif

    fd = open(path, oflags, 0666);

    /*
     * O_CREAT on its own does not create a file on SPIFFS.
     *
     * ESP-IDF's spiffs_mode_conv() (components/spiffs/esp_spiffs.c) honours O_CREAT only
     * when O_EXCL or O_TRUNC is set with it:
     *
     *     if ((m & O_CREAT) && (m & O_EXCL))       -> CREAT | EXCL
     *     else if ((m & O_CREAT) && (m & O_TRUNC)) -> CREAT | TRUNC
     *
     * A plain O_RDWR|O_CREAT therefore becomes a plain open, and a file that does not
     * exist yet fails with ENOENT. MIDP's installer opens its scratch file exactly that
     * way, so installing anything reported
     *
     *     storage_open(): No such file or directory, /spiffs/installer.tmp
     *
     * which names a missing file while asking for it to be created, and reads as a
     * filesystem that is full or read-only.
     *
     * Retrying with O_EXCL is safe precisely because the first attempt returned ENOENT:
     * nothing is there to collide with. O_TRUNC would also work and would be wrong, since
     * O_CREAT means "create if absent, otherwise open what is there" -- on a filesystem
     * that honours it, this retry never runs.
     */
    if (fd < 0 && errno == ENOENT &&
        (oflags & O_CREAT) && !(oflags & (O_EXCL | O_TRUNC))) {
        fd = open(path, oflags | O_EXCL, 0666);
    }

    if (fd < 0) {
        /*
         * Say which file, and in which mode.
         *
         * MIDP reports every failure to read an archive as CORRUPT_JAR and every failure
         * to install as a reason code, so from above the layer a missing directory, a
         * read-only medium and a malformed zip are indistinguishable. One line here names
         * the file and the mode and settles it.
         *
         * Probing for a file that does not exist is normal and common -- MIDP does it
         * before most opens -- so a plain "does not exist" on a read is not worth a line.
         * Anything that asked to CREATE or to WRITE was expected to succeed, and its
         * failure always is.
         */
        int expected = (flags & (JAVACALL_FILE_O_CREAT | JAVACALL_FILE_O_WRONLY |
                                 JAVACALL_FILE_O_RDWR)) != 0;
        if (expected || errno != ENOENT) {
            vkvm_log_printf("[vkvm] open failed: %s (flags 0x%x -> 0x%x): %s\n",
                            path, flags, oflags, strerror(errno));
        }
        /* No retry with weaker flags. See the file comment. */
        return JAVACALL_FAIL;
    }

    *handle = FD_TO_HANDLE(fd);
    return JAVACALL_OK;
}

javacall_result javacall_file_close(javacall_handle handle) {
    int fd = HANDLE_TO_FD(handle);

    if (handle == NULL || fd < 0) {
        return JAVACALL_FAIL;
    }
    return (close(fd) == 0) ? JAVACALL_OK : JAVACALL_FAIL;
}

long javacall_file_read(javacall_handle handle, unsigned char *buf, long size) {
    int     fd = HANDLE_TO_FD(handle);
    long    done = 0;

    if (handle == NULL || fd < 0 || buf == NULL || size < 0) {
        return -1;
    }

    /*
     * Loop. A short read is legal and MIDP treats the return value as the whole answer,
     * so returning it directly turns a perfectly normal short read into a truncated
     * class file. Only a real zero (end of file) ends the loop.
     */
    while (done < size) {
        ssize_t n = read(fd, buf + done, (size_t) (size - done));
        if (n < 0) {
            return (done > 0) ? done : -1;
        }
        if (n == 0) {
            break;
        }
        done += n;
    }
    return done;
}

long javacall_file_write(javacall_handle handle, const unsigned char *buf, long size) {
    int  fd = HANDLE_TO_FD(handle);
    long done = 0;

    if (handle == NULL || fd < 0 || buf == NULL || size < 0) {
        return -1;
    }

    while (done < size) {
        ssize_t n = write(fd, buf + done, (size_t) (size - done));
        if (n <= 0) {
            return (done > 0) ? done : -1;
        }
        done += n;
    }
    return done;
}

javacall_result javacall_file_delete(const javacall_utf16 *unicodeFileName,
                                     int fileNameLen) {
    char path[VKVM_PATH_MAX];

    if (vkvm_path_from_utf16(unicodeFileName, fileNameLen,
                             path, sizeof(path)) != JAVACALL_OK) {
        return JAVACALL_FAIL;
    }
    return (unlink(path) == 0) ? JAVACALL_OK : JAVACALL_FAIL;
}

javacall_result javacall_file_truncate(javacall_handle handle, javacall_int64 size) {
    int fd = HANDLE_TO_FD(handle);

    if (handle == NULL || fd < 0 || size < 0) {
        return JAVACALL_FAIL;
    }
    return (ftruncate(fd, (off_t) size) == 0) ? JAVACALL_OK : JAVACALL_FAIL;
}

javacall_int64 javacall_file_seek(javacall_handle handle, javacall_int64 offset,
                                  javacall_file_seek_flags flag) {
    int   fd = HANDLE_TO_FD(handle);
    int   whence;
    off_t pos;

    if (handle == NULL || fd < 0) {
        return -1;
    }
    switch (flag) {
    case JAVACALL_FILE_SEEK_SET: whence = SEEK_SET; break;
    case JAVACALL_FILE_SEEK_CUR: whence = SEEK_CUR; break;
    case JAVACALL_FILE_SEEK_END: whence = SEEK_END; break;
    default:                     return -1;
    }

    pos = lseek(fd, (off_t) offset, whence);
    return (pos == (off_t) -1) ? -1 : (javacall_int64) pos;
}

javacall_int64 javacall_file_sizeofopenfile(javacall_handle handle) {
    int         fd = HANDLE_TO_FD(handle);
    struct stat st;

    if (handle == NULL || fd < 0) {
        return -1;
    }
    if (fstat(fd, &st) != 0) {
        return -1;
    }
    return (javacall_int64) st.st_size;
}

javacall_int64 javacall_file_sizeof(const javacall_utf16 *fileName, int fileNameLen) {
    char        path[VKVM_PATH_MAX];
    struct stat st;

    if (vkvm_path_from_utf16(fileName, fileNameLen,
                             path, sizeof(path)) != JAVACALL_OK) {
        return -1;
    }
    if (stat(path, &st) != 0) {
        return -1;
    }
    return (javacall_int64) st.st_size;
}

javacall_result javacall_file_exist(const javacall_utf16 *fileName, int fileNameLen) {
    char        path[VKVM_PATH_MAX];
    struct stat st;

    if (vkvm_path_from_utf16(fileName, fileNameLen,
                             path, sizeof(path)) != JAVACALL_OK) {
        return JAVACALL_FAIL;
    }
    /* A directory is not a file here: MIDP asks this before opening, and answering yes
     * for a directory turns a clean "missing" into an open() that fails later. */
    if (stat(path, &st) != 0 || !S_ISREG(st.st_mode)) {
        return JAVACALL_FAIL;
    }
    return JAVACALL_OK;
}

javacall_result javacall_file_rename(const javacall_utf16 *unicodeOldFilename,
                                     int oldNameLen,
                                     const javacall_utf16 *unicodeNewFilename,
                                     int newNameLen) {
    char oldPath[VKVM_PATH_MAX];
    char newPath[VKVM_PATH_MAX];

    if (vkvm_path_from_utf16(unicodeOldFilename, oldNameLen,
                             oldPath, sizeof(oldPath)) != JAVACALL_OK) {
        return JAVACALL_FAIL;
    }
    if (vkvm_path_from_utf16(unicodeNewFilename, newNameLen,
                             newPath, sizeof(newPath)) != JAVACALL_OK) {
        return JAVACALL_FAIL;
    }
    if (rename(oldPath, newPath) != 0) {
        vkvm_log_printf("[vkvm] rename failed: %s -> %s: %s\n",
                        oldPath, newPath, strerror(errno));
        return JAVACALL_FAIL;
    }
    return JAVACALL_OK;
}
