/*
 * See vkvm_ams.h. This file knows about MIDP and about files, and about nothing else --
 * no display, no frontend, no main loop.
 *
 * Messages go through vkvm_log_printf rather than printf, so they interleave with what the
 * VM itself prints. That matters more than it sounds: "installing x.jar" followed by MIDP's
 * exception, in the order they happened, is the whole diagnosis. Two logs is not.
 */

#include "vkvm_ams.h"
#include "vkvm_log.h"

#include <stdio.h>
#include <string.h>

#include "javacall_properties.h"

#if defined(_WIN32) || defined(__linux__)
extern void JVM_Initialize(void);
extern int JVM_ParseOneArg(int argc, char **argv);

void vkvm_ams_init_pc_vm(void) {
    /* microMIDP: leave time for presentation and input between VM slices. The
     * JavaCall default of 30 ms exceeds a 60 Hz frontend's 16.7 ms frame interval. */
    char tick_interval[] = "=TickInterval8";
    char *vm_options[] = { tick_interval };

    JVM_Initialize();
    (void) JVM_ParseOneArg(1, vm_options);
}
#endif

int vkvm_ams_load_properties(const char *ini_path, int pool_kb) {
    javacall_utf16 wide[256];
    char           pool[24];
    int            i;

    /* ASCII widened by hand. Every path this is given is ASCII -- a device prefix, a
     * frontend's directory, a littlefs mount -- and a converter would be a dependency
     * bought for nothing. */
    for (i = 0; i < (int) (sizeof(wide) / sizeof(wide[0])) - 1 && ini_path[i] != '\0'; i++) {
        wide[i] = (javacall_utf16) ini_path[i];
    }
    if (javacall_initialize_configurations_from_file(wide, i) != JAVACALL_OK) {
        vkvm_log_printf("[vkvm] cannot read %s -- is lib/ installed?\n", ini_path);
        return 0;
    }
    /* Formatted rather than stringified: the preprocessor cannot multiply, and
     * VKVM_STR(VKVM_POOL_KB * 1024) yields the text "(288 * 1024)". */
    snprintf(pool, sizeof(pool), "%d", pool_kb * 1024);
    javacall_set_property("MAIN_MEMORY_CHUNK_SIZE", pool, 1, JAVACALL_INTERNAL_PROPERTY);
    return 1;
}

int vkvm_ams_seed_manager(const char *from_dir, const char *to_dir) {
    /*
     * The twelve the manager loads, and only those.
     *
     * An earlier comment on one of the copies of this list said they do not fit in a 2MB
     * board's filesystem. They do: that figure was the whole appdb directory, 100KB of
     * which is two splash screens nothing loads. These twelve come to 25KB, measured.
     */
    static const char *files[] = {
        "_ch_single.png", "_ch_suite.png", "_ch_disabled.png", "_ch_hilight_bg.png",
        "_ch_fg_requested.png", "_single8.png", "_suite8.png", "_ack8.png",
        "_dukeok8.png", "Folder.png", "trustedmidlet_icon.png", "_main.ks"
    };
    unsigned i;
    int      copied = 0;

    for (i = 0; i < sizeof(files) / sizeof(files[0]); i++) {
        char   src[256], dst[256], buf[512];
        FILE  *in, *out;
        size_t n;

        snprintf(dst, sizeof(dst), "%s/%s", to_dir, files[i]);
        out = fopen(dst, "rb");
        if (out != NULL) {
            fclose(out);
            continue;                   /* already there */
        }
        snprintf(src, sizeof(src), "%s/%s", from_dir, files[i]);
        in = fopen(src, "rb");
        if (in == NULL) {
            continue;                   /* a build with no manager does not ship them */
        }
        out = fopen(dst, "wb");
        if (out != NULL) {
            while ((n = fread(buf, 1, sizeof(buf), in)) > 0) {
                fwrite(buf, 1, n, out);
            }
            fclose(out);
            copied++;
        }
        fclose(in);
    }
    if (copied > 0) {
        vkvm_log_printf("[vkvm] seeded %d manager resources into %s\n", copied, to_dir);
    }
    return copied;
}

void vkvm_ams_boot_content_url(char *url, size_t capacity, const char *storage_root) {
    char path[128];
    const char *name = "app.jar";
    snprintf(path, sizeof(path), "%s/app.kjx", storage_root);
    FILE *container = fopen(path, "rb");
    if (container != NULL) {
        fclose(container);
        name = "app.kjx";
    }
    snprintf(url, capacity, "file:///%s/%s", storage_root, name);
}

char *vkvm_ams_heap_arg(int heap_kb) {
    static char buf[32];

    snprintf(buf, sizeof(buf), "=HeapCapacity%dK", heap_kb);
    return buf;
}

int vkvm_ams_argv_install(char **argv, int heap_kb, const char *url) {
    int argc = 0;

    argv[argc++] = (char *) "runMidlet";
    argv[argc++] = vkvm_ams_heap_arg(heap_kb);
    /* "-1" is the internal suite: the one built into the VM rather than installed. The
     * installer is one of its MIDlets. "I" is install; the URL is what to install. */
    argv[argc++] = (char *) "-1";
    argv[argc++] = (char *) "com.sun.midp.scriptutil.CommandLineInstaller";
    argv[argc++] = (char *) "I";
    argv[argc++] = (char *) url;
    return argc;
}

int vkvm_ams_argv_manager(char **argv, int heap_kb, const char *jad_path) {
    int argc = 0;

    argv[argc++] = (char *) "runMidlet";
    argv[argc++] = vkvm_ams_heap_arg(heap_kb);
    argv[argc++] = (char *) "-1";
    argv[argc++] = (char *) "com.sun.midp.appmanager.Manager";
    if (jad_path != NULL && jad_path[0] != '\0') {
        argv[argc++] = (char *) jad_path;
    }
    return argc;
}

int vkvm_ams_argv_suite(char **argv, int heap_kb, const char *suite_id) {
    int argc = 0;

    argv[argc++] = (char *) "runMidlet";
    argv[argc++] = vkvm_ams_heap_arg(heap_kb);   /* VM arguments precede runMidlet's own */
    if (suite_id != NULL && suite_id[0] != '\0') {
        /* runMidlet reads an all-digits first argument as a suite ID. */
        argv[argc++] = (char *) suite_id;
    } else {
        argv[argc++] = (char *) "-ordinal";
        argv[argc++] = (char *) "1";
    }
    return argc;
}
