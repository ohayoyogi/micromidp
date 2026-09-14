/*
 * Directories, and the two roots MIDP builds every path from.
 *
 * javacall_dir_get_root_path and javacall_dir_get_config_path are asked once, early, and
 * everything MIDP ever opens is underneath one of them. That makes this file the place
 * where a target's storage layout is decided -- and the reason the two are separate
 * functions is that they are usually different media: writable storage on one side,
 * read-only application content on the other. See vkvm_javacall.h.
 */

#include <javacall_dir.h>

#include "vkvm_javacall.h"
#include "vkvm_path.h"

/*
 * Directory enumeration is optional, because on some targets there is no such call.
 *
 * A bare newlib -- the RP2350's, and any other libc built for a device whose filesystem is
 * a flash partition -- ships a <dirent.h> that is a #error. The port supplies opendir and
 * friends itself on those targets; until it does, VKVM_NO_DIRENT compiles the enumeration
 * out and it reports an empty directory.
 *
 * What that costs: MIDP uses this to enumerate its suite storage. Installed suites are
 * found through _suites.dat rather than by listing, so a MIDlet still installs and runs --
 * but anything that walks the directory sees nothing.
 */
#if !defined(VKVM_NO_DIRENT)
#include <dirent.h>
#endif
#include <stdlib.h>
#include <string.h>
/*
 * statvfs is POSIX but not universal: the ESP32-S3's newlib does not have it, and neither
 * does any other libc built for a device whose filesystem is a flash partition of fixed
 * size. The call is only ever used to answer "will this install fit", and the fallback
 * below already answers that well enough, so its absence is a missing convenience rather
 * than a missing capability.
 */
#if defined(__has_include)
#  if __has_include(<sys/statvfs.h>)
#    define VKVM_HAVE_STATVFS 1
#  endif
#elif !defined(ESP32S3)
#  define VKVM_HAVE_STATVFS 1
#endif

#if defined(VKVM_HAVE_STATVFS)
#include <sys/statvfs.h>
#endif

#define VKVM_DEFAULT_STORAGE_ROOT "./appdb"
#define VKVM_DEFAULT_CONFIG_ROOT  "./lib"

static char storage_root[VKVM_PATH_MAX];
static char config_root[VKVM_PATH_MAX];

/* ------------------------------------------------------------------- the two roots */

static void set_root(char *dst, const char *path, const char *envName,
                     const char *fallback) {
    const char *src = path;

    if (src == NULL) {
        src = getenv(envName);
    }
    if (src == NULL) {
        src = fallback;
    }
    /* Truncation here would silently relocate every file MIDP owns, so refuse it and
     * leave the previous value in place. */
    if (strlen(src) < (size_t) VKVM_PATH_MAX) {
        strcpy(dst, src);
    }
}

void vkvm_set_storage_root(const char *path) {
    set_root(storage_root, path, "VKVM_STORAGE_ROOT", VKVM_DEFAULT_STORAGE_ROOT);
}

void vkvm_set_config_root(const char *path) {
    set_root(config_root, path, "VKVM_CONFIG_ROOT", VKVM_DEFAULT_CONFIG_ROOT);
}

const char *vkvm_get_storage_root(void) {
    if (storage_root[0] == '\0') {
        vkvm_set_storage_root(NULL);
    }
    return storage_root;
}

const char *vkvm_get_config_root(void) {
    if (config_root[0] == '\0') {
        vkvm_set_config_root(NULL);
    }
    return config_root;
}

javacall_result javacall_dir_get_root_path(javacall_utf16 *rootPath,
                                           int *rootPathLen) {
    return vkvm_path_to_utf16(vkvm_get_storage_root(), rootPath, rootPathLen);
}

javacall_result javacall_dir_get_config_path(javacall_utf16 *configPath,
                                             int *configPathLen) {
    return vkvm_path_to_utf16(vkvm_get_config_root(), configPath, configPathLen);
}

javacall_utf16 javacall_get_file_separator(void) {
    /*
     * '/' on every target this port reaches, the Vita included -- its device prefixes
     * change what an absolute path looks like, not what separates the components.
     * This is NOT the path-list separator; conflating the two is what broke miniJVM's
     * class path on the Vita, where a path contains a colon.
     */
    return (javacall_utf16) '/';
}

/* --------------------------------------------------------------------- enumeration */

typedef struct {
#if defined(VKVM_NO_DIRENT)
    void           *dir;
#else
    DIR            *dir;
#endif
    /* The returned name has to stay valid until the next call, so it lives here rather
     * than in a local. One entry, reused: the interface is a cursor, not a snapshot. */
    javacall_utf16  name[VKVM_PATH_MAX];
} DirHandle;

javacall_handle javacall_dir_open(const javacall_utf16 *path, int pathLen) {
    char       buf[VKVM_PATH_MAX];
    DirHandle *h;

    if (vkvm_path_from_utf16(path, pathLen, buf, sizeof(buf)) != JAVACALL_OK) {
        return NULL;
    }

    h = (DirHandle *) malloc(sizeof(DirHandle));
    if (h == NULL) {
        return NULL;
    }
#if defined(VKVM_NO_DIRENT)
    (void) buf;
    free(h);
    return NULL;            /* see the note at the include */
#else
    h->dir = opendir(buf);
    if (h->dir == NULL) {
        free(h);
        return NULL;
    }
    return (javacall_handle) h;
#endif
}

void javacall_dir_close(javacall_handle handle) {
    DirHandle *h = (DirHandle *) handle;

    if (h == NULL) {
        return;
    }
    if (h->dir != NULL) {
#if !defined(VKVM_NO_DIRENT)
        closedir(h->dir);
#endif
    }
    free(h);
}

javacall_utf16 *javacall_dir_get_next(javacall_handle handle,
                                      int *outFilenameLength) {
    DirHandle     *h = (DirHandle *) handle;
#if defined(VKVM_NO_DIRENT)
    (void) handle; (void) outFilenameLength;
    return NULL;
}
#else
    struct dirent *e;
    int            len;

    if (outFilenameLength != NULL) {
        *outFilenameLength = 0;
    }
    if (h == NULL || h->dir == NULL) {
        return NULL;
    }

    for (;;) {
        e = readdir(h->dir);
        if (e == NULL) {
            return NULL;
        }
        /* "." and ".." are never entries as far as MIDP is concerned; letting them
         * through makes suite enumeration recurse into itself. */
        if (strcmp(e->d_name, ".") == 0 || strcmp(e->d_name, "..") == 0) {
            continue;
        }
        len = VKVM_PATH_MAX;
        if (vkvm_path_to_utf16(e->d_name, h->name, &len) != JAVACALL_OK) {
            /* A name this port cannot represent is skipped rather than fatal: it is not
             * a name MIDP wrote, so it is not one MIDP is looking for. */
            continue;
        }
        if (outFilenameLength != NULL) {
            *outFilenameLength = len;
        }
        return h->name;
    }
}
#endif

javacall_int64 javacall_dir_get_free_space_for_java(void) {
#if defined(VKVM_HAVE_STATVFS)
    struct statvfs st;

    if (statvfs(vkvm_get_storage_root(), &st) != 0) {
        /*
         * Not an error the caller can do anything with. MIDP uses this to decide whether
         * an install will fit, and a target with no such notion (a fixed partition, a
         * flash filesystem without the call) should not therefore refuse every install.
         * Reporting a large figure keeps installs working and leaves the real out-of-
         * space failure to the write that actually runs out.
         */
        return (javacall_int64) 64 * 1024 * 1024;
    }
    return (javacall_int64) st.f_bavail * (javacall_int64) st.f_frsize;
#else
    /* See above: no way to ask, so do not let that refuse every install. */
    return (javacall_int64) 64 * 1024 * 1024;
#endif
}
