/*
 * micromidp-linuxdev: microMIDP as a plain Linux process on a device's own framebuffer
 * and input devices, or as a Wayland client, with no Android framework underneath.
 *
 * The first target is a KYOCERA KYF31 (MSM8909, ARMv7) running a non-Android userland on
 * its Android-derived 3.10 kernel. Nothing in this directory is specific to it: the
 * device is described by a keymap file and by the display backend's options, and the PC
 * build runs the same code with a simulated panel and line commands in place of the
 * phone's screen, keys and lid. See docs/LINUX-DEVICE.md.
 *
 * Shape, top to bottom:
 *
 *   policy      ldev_policy.c   END and the lid -> exit / pause / blank (host decisions)
 *   session     this file       install, run, exit, relaunch; requests and completions
 *   VM          javacall linux port, slave mode, driven one slice at a time from here
 *   backends    ldev_fbdev.c / ldev_sim.c / ldev_wayland.c (screen),
 *               ldev_evdev.c / ldev_cmd.c / ldev_wayland.c (input)
 *
 * The session logic follows the libretro core's (targets/libretro/src/libretro_core.c),
 * which has paid for most of the lessons in it; the comments there say why each step is
 * needed and are not repeated here.
 */

#include "ldev_audio.h"
#include "ldev_cmd.h"
#include "ldev_display.h"
#include "ldev_dialog.h"
#include "ldev_softkeys.h"
#include "ldev_annunciator.h"
#include "ldev_dialog_protocol.h"
#include "vkvm_dialog_queue.h"
#include "ldev_evdev.h"
#include "ldev_input.h"
#include "ldev_keymap.h"
#include "ldev_log.h"
#include "ldev_policy.h"

#include <midpAMS.h>
#include <midpCommandState.h>
#include <midp_ams_status.h>
#include <suitestore_task_manager.h>
#include <pcsl_string.h>
#include <suitestore_common.h>

#include "vkvm_ams.h"
#include "vkvm_audio.h"
#include "vkvm_audio_synth.h"
#include "vkvm_font.h"
#include "vkvm_javacall.h"
#include "vkvm_lifecycle.h"
#include "ldev_wakeup.h"
#include "vkvm_log.h"
#include "vkvm_media.h"
#include "vkvm_input.h"
#include "vkvm_net.h"
#include "vkvm_platform.h"
#include "vkvm_video.h"

#include <javacall_keypress.h>
#include <javacall_lifecycle.h>

#include <errno.h>
#include <fcntl.h>
#include <getopt.h>
#include <limits.h>
#include <poll.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

extern void javanotify_start_java_with_arbitrary_args(int argc, char *argv[]);
extern void javanotify_shutdown(void);
extern void javanotify_pause(void);
extern void javanotify_resume(void);
extern javacall_int64 javanotify_vm_timeslice(void);

/*
 * The control protocol a launcher speaks with this process; docs/LINUX-DEVICE-LAUNCHER.md.
 * Raised when a command, a notification or an exit code changes meaning.
 */
#define LDEV_PROTOCOL   1

/* Exit codes. A launcher distinguishes "ran and ended" from "could not run". */
#define EXIT_OK         0   /* quit, or the MIDlet ended with --on-exit quit */
#define EXIT_SETUP      1   /* storage, display, keymap or audio spec unusable */
#define EXIT_USAGE      2   /* bad command line */
#define EXIT_SESSION    3   /* install or launch failed (with --on-exit quit, --install-only,
                               --list-suites) */

#define MAX_PATH_LEN    512
#define MAX_EVDEV       8
#define MAX_CMD         4
#define MAX_TAPS        16
#define SRC_CMD_BASE    (LDEV_INPUT_SOURCES - 1)
#define SRC_WAYLAND     MAX_EVDEV

#define INSTALL_TIMEOUT_MS   60000
#define EXIT_TIMEOUT_MS      5000
#define LIFECYCLE_TIMEOUT_MS 3000
#define QUICK_EXIT_MS        3000
#define SHUTDOWN_MAX_SLICES  200

/* Status colours (RGB565), for when there is no MIDlet frame to show. */
#define COLOUR_IDLE    0x2104
#define COLOUR_BUSY    0x0010
#define COLOUR_FAILED  0x8000

/* ------------------------------------------------------------------ configuration */

static struct {
    char lib[MAX_PATH_LEN];
    char appdb[MAX_PATH_LEN];
    char data[MAX_PATH_LEN];
    char cache[MAX_PATH_LEN];
    char font[MAX_PATH_LEN];
    char keymap[MAX_PATH_LEN];
    char log[MAX_PATH_LEN];
    char display[MAX_PATH_LEN];
    char app_id[128];
    char audio[MAX_PATH_LEN];
    char jar[MAX_PATH_LEN];
    char suite[24];
    char remove_suite[24];
    int midlet_ordinal;
    const char *inputs[MAX_EVDEV + MAX_CMD];
    int  ninputs;
    int  screen_w, screen_h;
    ldev_scale_mode scale;
    ldev_end_action end_action;
    ldev_lid_action lid_action;
    enum { ON_EXIT_MANAGER, ON_EXIT_QUIT, ON_EXIT_STAY } on_exit;
    int  heap_kb, pool_kb;
    int  log_raw;
    int  grab;
    int  list_suites;
    int  install_only;
    int  ime_off;
    int  softkeys_off;
    int  softkeys_bar;
    ldev_feedback_mode feedback;
    char vibrator[256];
} cfg;

static ldev_softkeys softkeys_client;
static int softkeys_enabled;
static ldev_dialog dialog_client;
static int dialog_enabled, dialog_fake;
static uint32_t fake_cancel_id;
static int dialog_request(void *user, uint32_t id, int constraints, unsigned max_size,
                          const char *label, const char *text) {
    if (dialog_fake) {
        char line[8193], *tab;
        if (ldev_dialog_edit_line(line, sizeof(line), id, constraints, max_size, label, text) < 0)
            return -1;
        tab = strchr(line, '\t');
        if (tab) *tab = 0;
        ldev_notify("ime %s", line);
        return 0;
    }
    return ldev_dialog_backend.request(user, id, constraints, max_size, label, text);
}
static void dialog_cancel(void *user, uint32_t id) {
    if (dialog_fake) ldev_notify("ime cancelled %u", (unsigned)id);
    else ldev_dialog_backend.cancel(user, id);
}
static int dialog_available(void *user) {
    return dialog_fake || ldev_dialog_backend.available(user);
}
static const vkvm_dialog_backend dialog_backend = { dialog_request, dialog_cancel, dialog_available };
static void dialog_pause(void) {
    if (dialog_enabled && vkvm_dialog_default()->active) {
        uint32_t id = vkvm_dialog_default()->active;
        dialog_cancel(&dialog_client, id);
        if (vkvm_dialog_complete(vkvm_dialog_default(), id, NULL)) fake_cancel_id = id;
    }
}

/* ------------------------------------------------------------------ state */

typedef enum {
    S_IDLE,         /* nothing running; waiting for a launch */
    S_INSTALL,      /* the installer is running */
    S_RUNNING,      /* a MIDlet (or the manager) is running */
    S_QUIT
} session_state;

static const char *const state_names[] = { "idle", "installing", "running", "quit" };

static session_state state = S_IDLE;
static int       vm_active;
static int       manager_mode;
static char      suite_id[24];
static char      content_key[128];
static char      content_url[MAX_PATH_LEN + 16];
static char      content_path[MAX_PATH_LEN];
static char      index_path[MAX_PATH_LEN];
static char      props_path[MAX_PATH_LEN];
static char      manager_jad[MAX_PATH_LEN];
static char      selected_midlet_class[256];
static long long state_since;
static unsigned long frames_at_start;
static char      pending_launch[32];    /* "manager" or a suite id, run once idle */
static int       quit_requested;
static int       exit_status = EXIT_OK;
static int       input_enabled = 1;

static int parse_positive_decimal(const char *text, long *value);

/* The most MIDlets --list-suites lists and --midlet accepts per suite. */
#define MAX_MIDLETS 50

/*
 * Frozen: no time slices at all, so no Java thread runs -- the MIDlet's game loop, its
 * timers and its players all stop where they are. This is what a launcher wants while
 * its own dialog is up. pause is not the same thing: it only calls pauseApp(), and a
 * MIDlet is free to keep running after that.
 */
static int       frozen;
static long long frozen_at;

/* Outstanding host requests: the time each was made, 0 = none. */
static long long exit_requested_at;
static long long pause_requested_at;
static long long resume_requested_at;
static int       midlet_paused;

static ldev_display   *display;
static ldev_keymap     keymap;
static ldev_tracker    tracker;
static ldev_policy     policy;
static ldev_evdev      evdevs[MAX_EVDEV];
static int             nevdev;
static ldev_cmd_source cmds[MAX_CMD];
static int             ncmd;
static ldev_evdev_ctx  evctx;

static struct { ldev_key key; long long at; } taps[MAX_TAPS];

static volatile sig_atomic_t got_signal;

/* ------------------------------------------------------------------ helpers */

/* --grab: hold the evdev devices while input is on (see ldev_evdev.h). */
static void grab_inputs(int on) {
    int i;

    if (!cfg.grab) {
        return;
    }
    for (i = 0; i < nevdev; i++) {
        ldev_evdev_grab(&evdevs[i], on);
    }
}

static void join(char *out, size_t cap, const char *a, const char *b) {
    snprintf(out, cap, "%s/%s", a, b);
}

static int make_dirs(const char *path) {
    char tmp[MAX_PATH_LEN];
    char *p;

    snprintf(tmp, sizeof(tmp), "%s", path);
    for (p = tmp + 1; *p; p++) {
        if (*p == '/') {
            *p = '\0';
            if (mkdir(tmp, 0755) != 0 && errno != EEXIST) {
                return -1;
            }
            *p = '/';
        }
    }
    if (mkdir(tmp, 0755) != 0 && errno != EEXIST) {
        return -1;
    }
    return 0;
}

static long file_size(const char *path) {
    struct stat st;
    return stat(path, &st) == 0 ? (long) st.st_size : -1;
}

static int copy_file(const char *from, const char *to) {
    FILE *in = fopen(from, "rb"), *out;
    char buf[4096];
    size_t n;
    int ok = 1;

    if (in == NULL) {
        return -1;
    }
    out = fopen(to, "wb");
    if (out == NULL) {
        fclose(in);
        return -1;
    }
    while ((n = fread(buf, 1, sizeof(buf), in)) > 0) {
        if (fwrite(buf, 1, n, out) != n) {
            ok = 0;
            break;
        }
    }
    fclose(in);
    if (fclose(out) != 0) {
        ok = 0;
    }
    return ok ? 0 : -1;
}

static void set_state(session_state s) {
    if (s != state) {
        ldev_notify("state %s", state_names[s]);
    }
    state = s;
    state_since = ldev_now_ms();
}

/*
 * Something that was meant to run did not. With nobody to show a red screen to -- a
 * launcher waiting for the process to end, or an install-only run -- that ends the
 * process with EXIT_SESSION; otherwise the frontend stays up, idle and red.
 */
static void session_failed(void) {
    ldev_presenter_status(COLOUR_FAILED);
    if (cfg.on_exit == ON_EXIT_QUIT || cfg.install_only) {
        exit_status = EXIT_SESSION;
        set_state(S_QUIT);
    } else {
        set_state(S_IDLE);
    }
}

/* ------------------------------------------------------------------ suite index */

/*
 * JAR basename -> suite ID hint. Every hit is checked against the suite store and exact
 * installed JAR bytes before it can reuse an ID; changed bytes go to the installer.
 * Same file format as the libretro core's.
 */
static int index_lookup(const char *key, char *id, size_t idlen) {
    FILE *f = fopen(index_path, "r");
    char line[256];

    if (f == NULL) {
        return 0;
    }
    while (fgets(line, sizeof(line), f) != NULL) {
        char got_id[24], got_key[128];
        if (sscanf(line, "%23s %127[^\r\n]", got_id, got_key) == 2 &&
            strcmp(got_key, key) == 0) {
            snprintf(id, idlen, "%s", got_id);
            fclose(f);
            return 1;
        }
    }
    fclose(f);
    return 0;
}

/* A filename is only a lookup hint; verify its stable ID and exact JAR contents. */
static int index_matches_source(const char *id_text, const char *source_path) {
    char *end;
    long value;
    SuiteIdType *ids = NULL;
    int n = 0, i, found = 0, result = -2;
    pcsl_string jar_path = PCSL_STRING_NULL;
    char installed_path[MAX_PATH_LEN];
    jsize path_len = 0;

    if (id_text[0] == 0) return -2;
    for (i = 0; id_text[i] != 0; i++) if (id_text[i] < '0' || id_text[i] > '9') return -2;
    value = strtol(id_text, &end, 10);
    if (id_text[0] == 0 || *end != 0 || value < 0 || value > 2147483647L) return -2;
    if (!vkvm_ams_load_properties(props_path, cfg.pool_kb)) return -2;
    midpSetAppDir(cfg.data);
    midpSetConfigDir(cfg.lib);
    if (midpInitialize() != 0) return -2;
    if (midp_get_suite_ids(&ids, &n) != ALL_OK) goto done;
    for (i = 0; i < n; i++) if (ids[i] == (SuiteIdType)value) { found = 1; break; }
    midp_free_suite_ids(ids, n);
    ids = NULL;
    if (!found) { result = -1; goto done; }
    if (midp_suite_get_class_path((SuiteIdType)value, INTERNAL_STORAGE_ID, 1,
                                  &jar_path) != ALL_OK) goto done;
    if (pcsl_string_convert_to_utf8(&jar_path, (jbyte *)installed_path,
                                    sizeof(installed_path), &path_len) != PCSL_STRING_OK ||
        path_len <= 0 || (size_t)path_len >= sizeof(installed_path)) goto done;
    installed_path[path_len] = '\0';
    {
        FILE *source = fopen(source_path, "rb");
        FILE *installed = fopen(installed_path, "rb");
        unsigned char source_buf[8192], installed_buf[8192];
        if (source != NULL && installed != NULL) {
            result = 1;
            for (;;) {
                size_t source_len = fread(source_buf, 1, sizeof(source_buf), source);
                size_t installed_len = fread(installed_buf, 1, sizeof(installed_buf), installed);
                if (source_len != installed_len || memcmp(source_buf, installed_buf, source_len) != 0) {
                    result = 0;
                    break;
                }
                if (source_len == 0) {
                    if (ferror(source) || ferror(installed)) result = -2;
                    break;
                }
            }
        }
        if (source != NULL) fclose(source);
        if (installed != NULL) fclose(installed);
    }
done:
    if (ids != NULL) midp_free_suite_ids(ids, n);
    pcsl_string_free(&jar_path);
    midpFinalize();
    return result;
}

static void index_write(const char *key, const char *id) {
    char tmp[MAX_PATH_LEN + 8];
    char line[256];
    FILE *in, *out;

    snprintf(tmp, sizeof(tmp), "%s.new", index_path);
    out = fopen(tmp, "w");
    if (out == NULL) {
        return;
    }
    in = fopen(index_path, "r");
    if (in != NULL) {
        while (fgets(line, sizeof(line), in) != NULL) {
            char got_id[24], got_key[128];
            if (sscanf(line, "%23s %127[^\r\n]", got_id, got_key) == 2 &&
                strcmp(got_key, key) != 0) {
                fprintf(out, "%s %s\n", got_id, got_key);
            }
        }
        fclose(in);
    }
    if (id != NULL) {
        fprintf(out, "%s %s\n", id, key);
    }
    fclose(out);
    rename(tmp, index_path);
}

/* The installer prints "installed, ID: n"; nothing else returns the ID. */
static void watch_installer(const char *text) {
    static char line[192];
    static size_t used;
    size_t i;

    if (text == NULL || suite_id[0] != '\0') {
        return;
    }
    for (i = 0; text[i] != '\0'; i++) {
        char c = text[i];
        const char *at;

        if (c != '\n' && c != '\r' && used < sizeof(line) - 1) {
            line[used++] = c;
            continue;
        }
        line[used] = '\0';
        used = 0;
        at = strstr(line, "installed, ID:");
        if (at != NULL) {
            size_t n = 0;
            at += strlen("installed, ID:");
            while (*at == ' ') {
                at++;
            }
            while (at[n] >= '0' && at[n] <= '9' && n < sizeof(suite_id) - 1) {
                suite_id[n] = at[n];
                n++;
            }
            suite_id[n] = '\0';
            if (n > 0) {
                return;
            }
        }
    }
}

/* ------------------------------------------------------------------ the VM session */

static void on_lifecycle(int st, int status, void *user) {
    (void) user;

    switch ((javacall_lifecycle_state) st) {
    case JAVACALL_LIFECYCLE_MIDLET_PAUSED:
        ldev_annunciator_stop();
        dialog_pause();
        if (softkeys_enabled) ldev_softkeys_foreground(&softkeys_client, 0);
        midlet_paused = 1;
        if (pause_requested_at != 0) {
            ldev_notify("pause done (status %d)", status);
            pause_requested_at = 0;
        } else {
            ldev_notify("midlet paused (status %d)", status);
        }
        break;
    case JAVACALL_LIFECYCLE_MIDLET_RESUMED:
        if (softkeys_enabled) ldev_softkeys_foreground(&softkeys_client, 1);
        midlet_paused = 0;
        if (resume_requested_at != 0) {
            ldev_notify("resume done (status %d)", status);
            resume_requested_at = 0;
        } else {
            ldev_notify("midlet resumed (status %d)", status);
        }
        break;
    case JAVACALL_LIFECYCLE_MIDLET_STARTED:
        ldev_notify("midlet started (status %d)", status);
        break;
    default:
        break;
    }
}

static int start_session(int argc, char **argv) {
    if (!vkvm_ams_load_properties(props_path, cfg.pool_kb)) {
        ldev_notify("error cannot load properties from %s", props_path);
        return 0;
    }
    /* The finished VM cannot receive releases for keys held at shutdown. */
    vkvm_clear_key_bits();
    vkvm_ams_init_pc_vm();
    javanotify_start_java_with_arbitrary_args(argc, argv);
    vm_active = 1;
    midlet_paused = 0;
    exit_requested_at = pause_requested_at = resume_requested_at = 0;
    frames_at_start = ldev_presenter_frames();
    ldev_tracker_release_all(&tracker);
    ldev_policy_session_reset(&policy);
    return 1;
}

static void start_install(void) {
    char *argv[VKVM_AMS_MAX_ARGV];
    int argc = vkvm_ams_argv_install(argv, cfg.heap_kb, content_url);

    ldev_log("installing %s\n", content_url);
    suite_id[0] = '\0';
    vkvm_log_set_watch(watch_installer);
    if (start_session(argc, argv)) {
        set_state(S_INSTALL);
        ldev_presenter_status(COLOUR_BUSY);
    } else {
        session_failed();
    }
}

static int suite_midlet_info(SuiteIdType id, int ordinal, char *label, size_t label_cap, char *class_name, size_t class_cap);

static void start_midlet(void) {
    char *argv[VKVM_AMS_MAX_ARGV];
    int argc;

    if (manager_mode) {
        argc = vkvm_ams_argv_manager(argv, cfg.heap_kb, manager_jad[0] ? manager_jad : NULL);
    } else if (cfg.midlet_ordinal > 0) {
        char label[256], *end;
        long id = strtol(suite_id, &end, 10);
        if (suite_id[0] == 0 || *end != 0 || id < 0 || id > 2147483647L ||
            !vkvm_ams_load_properties(props_path, cfg.pool_kb)) {
            ldev_notify("error invalid suite or property database");
            session_failed();
            return;
        }
        midpSetAppDir(cfg.data);
        midpSetConfigDir(cfg.lib);
        if (midpInitialize() != 0) {
            ldev_notify("error suite %s MIDlet %d is unavailable", suite_id, cfg.midlet_ordinal);
            session_failed();
            return;
        }
        {
            int found = suite_midlet_info((SuiteIdType)id, cfg.midlet_ordinal, label, sizeof(label),
                                          selected_midlet_class, sizeof(selected_midlet_class));
            midpFinalize();
            if (found != 1) {
                ldev_notify("error suite %s MIDlet %d is unavailable", suite_id, cfg.midlet_ordinal);
                session_failed();
                return;
            }
        }
        argv[0] = "runMidlet";
        argv[1] = vkvm_ams_heap_arg(cfg.heap_kb);
        argv[2] = suite_id;
        argv[3] = selected_midlet_class;
        argc = 4;
    } else {
        argc = vkvm_ams_argv_suite(argv, cfg.heap_kb, suite_id);
    }
    ldev_notify("launch %s", manager_mode ? "manager"
                                          : (suite_id[0] ? suite_id : "first-suite"));
    if (start_session(argc, argv)) {
        set_state(S_RUNNING);
    } else {
        session_failed();
    }
}

/* Drive the VM to its end after javanotify_shutdown, for quit. */
static void stop_vm(void) {
    int i;

    if (!vm_active) {
        return;
    }
    javanotify_shutdown();
    for (i = 0; i < SHUTDOWN_MAX_SLICES; i++) {
        vkvm_timers_poll();
        vkvm_media_poll();
        vkvm_net_poll();
        if (javanotify_vm_timeslice() == -2) {
            vm_active = 0;
            ldev_log("VM stopped after %d slices\n", i + 1);
            return;
        }
        vkvm_sleep_ms(5);
    }
    ldev_log("VM did not stop after %d slices\n", SHUTDOWN_MAX_SLICES);
}

static void launch(const char *what) {
    if (strcmp(what, "manager") == 0) {
        manager_mode = 1;
        suite_id[0] = '\0';
    } else {
        manager_mode = 0;
        snprintf(suite_id, sizeof(suite_id), "%s", what);
    }
    start_midlet();
}

/* The VM returned -2. Decide what runs next. */
static void session_ended(void) {
    long long ran = ldev_now_ms() - state_since;
    int drew = ldev_presenter_frames() != frames_at_start;
    int by_request = exit_requested_at != 0;
    SuiteIdType next;

    vm_active = 0;
    ldev_tracker_release_all(&tracker);
    ldev_policy_session_reset(&policy);
    if (by_request) {
        ldev_notify("exit done after %lld ms", ldev_now_ms() - exit_requested_at);
        exit_requested_at = 0;
    }

    if (state == S_INSTALL) {
        char suites[MAX_PATH_LEN];

        vkvm_log_set_watch(NULL);
        join(suites, sizeof(suites), vkvm_get_storage_root(), "_suites.dat");
        if (file_size(suites) < 0 || suite_id[0] == '\0') {
            ldev_notify("error install failed (see the log)");
            session_failed();
            return;
        }
        ldev_notify("installed suite %s", suite_id);
        index_write(content_key, suite_id);
        if (cfg.install_only) {
            set_state(S_QUIT);
            return;
        }
        manager_mode = 0;
        start_midlet();
        return;
    }

    ldev_notify("midlet exited after %lld ms%s", ran, drew ? "" : " without drawing");

    /* The manager in a single-VM build launches by recording a suite and exiting. */
    next = midpGetNextSuiteToRun();
    if (next != UNUSED_SUITE_ID) {
        char id[24];
        midpClearNextSuiteToRun();
        snprintf(id, sizeof(id), "%d", (int) next);
        ldev_log("MIDP asked for suite %s next\n", id);
        launch(id);
        return;
    }

    if (!manager_mode && content_key[0] != '\0' && !drew && ran < QUICK_EXIT_MS) {
        /* A recorded suite that exits at once drawing nothing was probably removed. */
        ldev_log("suite %s drew nothing; forgetting it for %s\n", suite_id, content_key);
        index_write(content_key, NULL);
    }

    if (quit_requested || cfg.on_exit == ON_EXIT_QUIT) {
        set_state(S_QUIT);
        return;
    }
    if (pending_launch[0] != '\0') {
        set_state(S_IDLE);
        return;
    }
    if (cfg.on_exit == ON_EXIT_MANAGER) {
        if (manager_mode && !by_request && ran < QUICK_EXIT_MS) {
            /* The manager itself failed to start; relaunching it would loop. */
            ldev_notify("error the application manager exited at once; staying idle");
            session_failed();
            return;
        }
        if (manager_mode && !by_request) {
            /* The user left the manager on purpose: that is the end of the session. */
            set_state(S_QUIT);
            return;
        }
        launch("manager");
        return;
    }
    set_state(S_IDLE);
    ldev_presenter_status(COLOUR_IDLE);
}

/* ------------------------------------------------------------------ host requests */

static void freeze_vm(void) {
    if (!vm_active) {
        ldev_notify("freeze rejected: nothing is running");
        return;
    }
    ldev_annunciator_stop();
    if (frozen) {
        ldev_notify("freeze already");
        return;
    }
    frozen = 1;
    frozen_at = ldev_now_ms();
    ldev_audio_set_frozen(1);
    ldev_notify("freeze");
}

static void thaw_vm(void) {
    long long d;

    if (!frozen) {
        ldev_notify("thaw rejected: not frozen");
        return;
    }
    d = ldev_now_ms() - frozen_at;
    frozen = 0;
    ldev_audio_set_frozen(0);
    /* Time spent frozen does not count against requests or the installer. */
    if (exit_requested_at != 0)   { exit_requested_at += d; }
    if (pause_requested_at != 0)  { pause_requested_at += d; }
    if (resume_requested_at != 0) { resume_requested_at += d; }
    state_since += d;
    ldev_notify("thaw after %lld ms", d);
}

static void request_exit(void) {
    if (!vm_active) {
        ldev_notify("exit rejected: nothing is running");
        return;
    }
    if (exit_requested_at != 0) {
        ldev_notify("exit already requested");
        return;
    }
    if (frozen) {
        thaw_vm();      /* the VM has to run to shut down */
    }
    exit_requested_at = ldev_now_ms();
    ldev_tracker_release_all(&tracker);
    javanotify_shutdown();
    ldev_notify("exit requested");
}

static void request_pause(void) {
    if (state != S_RUNNING) {
        ldev_notify("pause rejected: no MIDlet is running");
        return;
    }
    dialog_pause();
    pause_requested_at = ldev_now_ms();
    ldev_tracker_release_all(&tracker);
    javanotify_pause();
    ldev_notify("pause requested");
}

static void request_resume(void) {
    if (state != S_RUNNING) {
        ldev_notify("resume rejected: no MIDlet is running");
        return;
    }
    resume_requested_at = ldev_now_ms();
    javanotify_resume();
    ldev_notify("resume requested");
}

/* Requests whose completion never came. Reported, not acted on: forcing is the host's call. */
/* Written from any thread when MIDP asks for a slice; the main loop polls its read end. */
static ldev_wakeup wake = { -1, -1, 0 };

static void wake_notify(void) {
    ldev_wakeup_signal(&wake);
}

/* Polled sources (end of media, sockets) have no descriptor: poll them at this rate. */
#define BUSY_POLL_MS 10

static void check_request_timeouts(long long now) {
    if (exit_requested_at != 0 && now - exit_requested_at > EXIT_TIMEOUT_MS) {
        ldev_notify("exit no-response after %d ms", EXIT_TIMEOUT_MS);
        exit_requested_at = 0;
        policy.exit_requested = 0;
    }
    if (pause_requested_at != 0 && now - pause_requested_at > LIFECYCLE_TIMEOUT_MS) {
        ldev_notify("pause no-response after %d ms", LIFECYCLE_TIMEOUT_MS);
        pause_requested_at = 0;
    }
    if (resume_requested_at != 0 && now - resume_requested_at > LIFECYCLE_TIMEOUT_MS) {
        ldev_notify("resume no-response after %d ms", LIFECYCLE_TIMEOUT_MS);
        resume_requested_at = 0;
    }
}

static void apply_actions(unsigned act, const char *why) {
    char buf[128];

    if (act & ~LDEV_ACT_FORWARD) {
        ldev_log("policy: %s -> %s\n", why, ldev_policy_actions_str(act, buf, sizeof(buf)));
    }
    if (act & LDEV_ACT_RELEASE_ALL) {
        ldev_tracker_release_all(&tracker);
    }
    if (act & LDEV_ACT_PAUSE) {
        request_pause();
    }
    if (act & LDEV_ACT_BLANK) {
        ldev_presenter_set_blank(1);
    }
    if (act & LDEV_ACT_UNBLANK) {
        ldev_presenter_set_blank(0);
    }
    if (act & LDEV_ACT_REDRAW) {
        ldev_presenter_redraw();
    }
    if (act & LDEV_ACT_RESUME) {
        request_resume();
    }
    if (act & LDEV_ACT_EXIT) {
        request_exit();
    }
}

/* ------------------------------------------------------------------ input */

static void on_key(ldev_key key, ldev_key_state st, int source, int code, void *user) {
    unsigned act;
    int jkey;

    (void) user; (void) code;
    if (!input_enabled) {
        return;     /* the host has the keys; see LDEV_CMD_INPUT */
    }
    act = ldev_policy_key(&policy, key, st);
    if (cfg.log_raw || (act & ~LDEV_ACT_FORWARD)) {
        ldev_log("key %s %s (source %d) -> %s\n", ldev_key_name(key),
                 ldev_key_state_name(st), source,
                 (act & LDEV_ACT_FORWARD) ? "midlet" : "host");
    }
    if (act & LDEV_ACT_FORWARD) {
        /* session_ended() releases the held keys after the VM has finalized its event
         * queues but before the state leaves S_RUNNING; a release sent then would be
         * stored into freed queues. Launching from the manager with OK still held does
         * exactly that. */
        if (state != S_RUNNING || !vm_active) {
            return;
        }
        if (!ldev_key_to_javacall(key, &jkey)) {
            ldev_log("key %s has no MIDP equivalent; dropped\n", ldev_key_name(key));
            return;
        }
        vkvm_send_key((javacall_key) jkey,
                      st == LDEV_DOWN ? JAVACALL_KEYPRESSED :
                      st == LDEV_UP   ? JAVACALL_KEYRELEASED : JAVACALL_KEYREPEATED);
    }
    apply_actions(act & ~LDEV_ACT_FORWARD, ldev_key_name(key));
}

static void on_lid(ldev_lid lid, void *user) {
    unsigned act;

    (void) user;
    act = ldev_policy_lid(&policy, lid);
    ldev_notify("lid %s", ldev_lid_name(lid));
    apply_actions(act, "lid");
}

static void schedule_tap_release(ldev_key key, int ms) {
    int i;

    for (i = 0; i < MAX_TAPS; i++) {
        if (taps[i].key == LDEV_KEY_NONE) {
            taps[i].key = key;
            taps[i].at = ldev_now_ms() + ms;
            return;
        }
    }
    /* No slot: release at once rather than leave the key held. */
    ldev_tracker_raw(&tracker, SRC_CMD_BASE, key, key, LDEV_UP);
}

/*
 * Every command source shares one tracker source, so a key pressed from one and released
 * from another (a script and an interactive stdin) is still one key.
 */
static void on_command(const ldev_cmd *c, void *user) {
    (void) user;

    switch (c->type) {
    case LDEV_CMD_KEY:
        ldev_tracker_raw(&tracker, SRC_CMD_BASE, c->key, c->key, c->state);
        break;
    case LDEV_CMD_TAP:
        ldev_tracker_raw(&tracker, SRC_CMD_BASE, c->key, c->key, LDEV_DOWN);
        schedule_tap_release(c->key, c->ms);
        break;
    case LDEV_CMD_LID:
        on_lid(c->lid, NULL);
        break;
    case LDEV_CMD_SNAP:
        if (ldev_presenter_snapshot(c->arg) == 0) {
            ldev_notify("snap %s", c->arg);
        } else {
            ldev_notify("error snap %s: %s", c->arg, strerror(errno));
        }
        break;
    case LDEV_CMD_PAUSE:
        request_pause();
        break;
    case LDEV_CMD_RESUME:
        request_resume();
        break;
    case LDEV_CMD_EXIT:
        request_exit();
        break;
    case LDEV_CMD_LAUNCH:
        snprintf(pending_launch, sizeof(pending_launch), "%s", c->arg);
        if (vm_active) {
            ldev_notify("launch %s queued until the running MIDlet exits", c->arg);
        }
        break;
    case LDEV_CMD_INPUT:
        if (!c->on && input_enabled) {
            ldev_annunciator_stop();
            /* Release first, while the releases can still reach the MIDlet. Let go of the
             * devices before the notice, so a launcher can grab them once it sees it. */
            ldev_tracker_release_all(&tracker);
            input_enabled = 0;
            grab_inputs(0);
        } else if (c->on && !input_enabled) {
            /* Keys pressed meanwhile were never delivered; forget them silently. */
            ldev_tracker_release_all(&tracker);
            input_enabled = 1;
            grab_inputs(1);
        }
        ldev_notify("input %s", input_enabled ? "on" : "off");
        break;
    case LDEV_CMD_DISPLAY:
        if (!c->on) ldev_annunciator_stop();
        ldev_presenter_set_hold(!c->on);
        ldev_notify("display %s", c->on ? "on" : "off");
        break;
    case LDEV_CMD_FREEZE:
        freeze_vm();
        break;
    case LDEV_CMD_THAW:
        thaw_vm();
        break;
    case LDEV_CMD_REDRAW:
        ldev_presenter_redraw();
        ldev_notify("redraw");
        break;
    case LDEV_CMD_STATUS:
        ldev_notify("status state=%s lid=%s paused=%d frozen=%d blanked=%d display=%s "
                    "input=%s frames=%lu suite=%s",
                    state_names[state], ldev_lid_name(policy.lid), midlet_paused, frozen,
                    ldev_presenter_blanked(), ldev_presenter_held() ? "off" : "on",
                    input_enabled ? "on" : "off", ldev_presenter_frames(),
                    manager_mode ? "manager" : (suite_id[0] ? suite_id : "-"));
        break;
    case LDEV_CMD_IME:
        if (!dialog_enabled) {
            ldev_notify("ime disabled");
        } else if (!strcmp(c->arg, "dialog on") || !strcmp(c->arg, "dialog off")) {
            if (vkvm_dialog_default()->active) {
                ldev_notify("ime busy");
            } else {
                ldev_dialog_close(&dialog_client);
                dialog_fake = !strcmp(c->arg, "dialog on");
                ldev_notify("ime dialog %s", dialog_fake ? "on" : "off");
            }
        } else if (dialog_fake && (!strcmp(c->arg, "cancel") || !strcmp(c->arg, "done") ||
                                   !strncmp(c->arg, "done ", 5))) {
            const char *text = !strcmp(c->arg, "cancel") ? NULL :
                               (!strcmp(c->arg, "done") ? "" : c->arg + 5);
            if (vkvm_dialog_complete(vkvm_dialog_default(), vkvm_dialog_default()->active, text))
                ldev_notify("ime completion rejected");
            else ldev_notify("ime completion queued");
        } else ldev_notify("ime invalid command");
        break;
    case LDEV_CMD_ECHO:
        ldev_notify("echo %s", c->arg);
        break;
    case LDEV_CMD_QUIT:
        quit_requested = 1;
        ldev_notify("quit requested");
        break;
    default:
        break;
    }
}

static int open_inputs(void) {
    char err[256];
    int i;

    evctx.tracker = &tracker;
    evctx.lid = on_lid;
    evctx.user = NULL;
    evctx.log_raw = cfg.log_raw;

    if (display->set_input != NULL) {
        display->set_input(display, &tracker, &keymap, SRC_WAYLAND, cfg.log_raw,
                           &input_enabled);
    }

    for (i = 0; i < cfg.ninputs; i++) {
        const char *spec = cfg.inputs[i];

        if (strncmp(spec, "cmd", 3) == 0 && (spec[3] == '\0' || spec[3] == ':')) {
            if (ncmd >= MAX_CMD) {
                fprintf(stderr, "too many cmd inputs\n");
                return -1;
            }
            if (ldev_cmd_open(&cmds[ncmd], spec[3] ? spec + 4 : "-", err, sizeof(err)) != 0) {
                fprintf(stderr, "%s\n", err);
                return -1;
            }
            ldev_log("input: commands from %s\n", cmds[ncmd].label);
            ncmd++;
        } else if (strcmp(spec, "evdev") == 0) {
            int n = ldev_evdev_discover("/dev/input", evdevs + nevdev, MAX_EVDEV - nevdev,
                                        nevdev, &keymap);
            if (n == 0) {
                ldev_log("input: evdev found no device with a mapped key or lid switch\n");
            }
            nevdev += n;
        } else if (strncmp(spec, "evdev:", 6) == 0) {
            if (nevdev >= MAX_EVDEV) {
                fprintf(stderr, "too many evdev inputs\n");
                return -1;
            }
            if (ldev_evdev_open(&evdevs[nevdev], spec + 6, nevdev, &keymap, 1,
                                err, sizeof(err)) != 0) {
                fprintf(stderr, "%s\n", err);
                return -1;
            }
            nevdev++;
        } else if (strncmp(spec, "evdev-replay:", 13) == 0) {
            int fd;
            if (nevdev >= MAX_EVDEV) {
                fprintf(stderr, "too many evdev inputs\n");
                return -1;
            }
            fd = open(spec + 13, O_RDONLY | O_NONBLOCK | O_CLOEXEC);
            if (fd < 0) {
                fprintf(stderr, "evdev-replay: %s: %s\n", spec + 13, strerror(errno));
                return -1;
            }
            ldev_evdev_attach_fd(&evdevs[nevdev], fd, spec + 13, nevdev, &keymap);
            ldev_log("input: replaying input_event records from %s\n", spec + 13);
            nevdev++;
        } else {
            fprintf(stderr, "unknown input '%s' (expected evdev, evdev:<path>, "
                            "evdev-replay:<path> or cmd[:<path>])\n", spec);
            return -1;
        }
    }
    for (i = 0; i < nevdev; i++) {
        ldev_evdev_sync(&evdevs[i], &evctx);    /* the lid's state at start */
    }
    grab_inputs(1);
    return 0;
}

/* ------------------------------------------------------------------ setup */

static void usage(FILE *f) {
    fprintf(f,
        "usage: micromidp-linuxdev [options] [app.jar]\n"
        "\n"
        "  app.jar             install (once) and run; without it the application manager runs\n"
        "  --suite ID          run an installed suite instead\n"
        "  --list-suites       print the installed suites and exit\n"
        "  --install-only      install app.jar, print its suite ID and exit\n"
        "  --midlet ORDINAL    with --suite, run that MIDlet instead of the first\n"
        "  --remove-suite ID   uninstall a suite and its saved data by stable ID\n"
        "\n"
        "  --lib DIR           MIDP runtime data: jwc_properties.ini, skin, manager.jad\n"
        "  --appdb DIR         manager resources (default: lib/../appdb)\n"
        "  --data DIR          writable: suites and RMS (default ./data)\n"
        "  --cache DIR         writable: log and temporary files (default ./cache)\n"
        "  --font FILE         unifont.hex for non-Latin text (default lib/unifont.hex if present)\n"
        "\n"
        "  --display SPEC      fbdev[:PATH][,update=none|pan][,blank=0|1]   (default fbdev)\n"
        "                      sim[:WxH][,format=rgb565|xrgb8888|argb8888|abgr8888|rgb888][,stride=N]\n"
        "                      wayland[:fullscreen] (optional at build time; includes keyboard)\n"
        "  --app-id ID          Wayland toplevel app ID (default micromidp)\n"
        "  --ime MODE          auto | off (default auto)\n"
        "  --softkeys MODE     auto | bar | off (default auto; bar gives the soft key row\n"
        "                      to the shell's bar, so a Canvas gets the whole screen)\n"
        "  --feedback MODE     auto (feedbackd, follows manner mode) | evdev (direct, ignores\n"
        "                      manner mode) | none (default auto)\n"
        "  --vibrator PATH     evdev FF device for --feedback evdev (default: find by name)\n"
        "  --screen WxH        the screen size MIDlets see (default 240x320)\n"
        "  --scale MODE        integer | fit | none | FACTOR (output pixels per MIDP\n"
        "                      pixel, e.g. 2 or 1.5; shrinks to fit if too large)\n"
        "                      (default integer)\n"
        "  --audio SPEC        alsa[,channels=1|2][,buffer_ms=N][:DEVICE] | wav:FILE | none\n"
        "                      (default alsa:default; silent with a message if it cannot open)\n"
        "  --input SPEC        evdev | evdev:PATH | evdev-replay:FILE | cmd[:PATH|-]  (repeatable;\n"
        "                      default evdev; Wayland display defaults to its seat keyboard)\n"
        "  --keymap FILE       raw code -> logical key (see targets/linuxdev/keymaps/)\n"
        "  --log-raw           log every raw input event with its mapping\n"
        "  --grab              hold evdev devices (EVIOCGRAB) while input is on, so their keys\n"
        "                      do not also reach the console; let go during `input off`\n"
        "\n"
        "  --end ACTION        exit | ignore (default exit)\n"
        "  --lid ACTION        pause | blank | none (default pause)\n"
        "  --on-exit ACTION    manager | quit | stay (default manager)\n"
        "  --heap KB --pool KB Java heap and VM pool (default 2048 / 4096)\n"
        "  --log FILE          also write the log here (default cache/linuxdev.log)\n");
}

static int parse_args(int argc, char **argv) {
    enum { O_LIB = 256, O_APPDB, O_DATA, O_CACHE, O_FONT, O_DISPLAY, O_SCREEN, O_SCALE,
           O_INPUT, O_KEYMAP, O_LOGRAW, O_END, O_LID, O_ONEXIT, O_HEAP, O_POOL, O_LOG,
           O_SUITE, O_AUDIO, O_LIST, O_INSTALL_ONLY, O_REMOVE, O_MIDLET, O_GRAB, O_HELP, O_APP_ID, O_IME, O_SOFTKEYS, O_FEEDBACK, O_VIBRATOR };
    static const struct option opts[] = {
        { "lib", 1, 0, O_LIB },         { "appdb", 1, 0, O_APPDB },
        { "data", 1, 0, O_DATA },       { "cache", 1, 0, O_CACHE },
        { "font", 1, 0, O_FONT },       { "display", 1, 0, O_DISPLAY },
        { "screen", 1, 0, O_SCREEN },   { "scale", 1, 0, O_SCALE },
        { "input", 1, 0, O_INPUT },     { "keymap", 1, 0, O_KEYMAP },
        { "log-raw", 0, 0, O_LOGRAW },  { "end", 1, 0, O_END },
        { "lid", 1, 0, O_LID },         { "on-exit", 1, 0, O_ONEXIT },
        { "heap", 1, 0, O_HEAP },       { "pool", 1, 0, O_POOL },
        { "log", 1, 0, O_LOG },         { "suite", 1, 0, O_SUITE },
        { "audio", 1, 0, O_AUDIO },     { "grab", 0, 0, O_GRAB },
        { "list-suites", 0, 0, O_LIST }, { "install-only", 0, 0, O_INSTALL_ONLY },
        { "remove-suite", 1, 0, O_REMOVE }, { "midlet", 1, 0, O_MIDLET },
        { "app-id", 1, 0, O_APP_ID }, { "ime", 1, 0, O_IME },
        { "softkeys", 1, 0, O_SOFTKEYS },
        { "feedback", 1, 0, O_FEEDBACK }, { "vibrator", 1, 0, O_VIBRATOR },
        { "help", 0, 0, O_HELP },       { 0, 0, 0, 0 }
    };
    int c;

    snprintf(cfg.lib, sizeof(cfg.lib), "lib");
    snprintf(cfg.data, sizeof(cfg.data), "data");
    snprintf(cfg.cache, sizeof(cfg.cache), "cache");
    snprintf(cfg.display, sizeof(cfg.display), "fbdev");
    snprintf(cfg.app_id, sizeof(cfg.app_id), "micromidp");
    snprintf(cfg.audio, sizeof(cfg.audio), "alsa:default");
    cfg.screen_w = 240;
    cfg.screen_h = 320;
    cfg.heap_kb = 2048;
    cfg.pool_kb = 4096;
    cfg.on_exit = ON_EXIT_MANAGER;

    while ((c = getopt_long(argc, argv, "h", opts, NULL)) != -1) {
#define COPY(field) snprintf(cfg.field, sizeof(cfg.field), "%s", optarg)
        switch (c) {
        case O_LIB:     COPY(lib);     break;
        case O_APPDB:   COPY(appdb);   break;
        case O_DATA:    COPY(data);    break;
        case O_CACHE:   COPY(cache);   break;
        case O_FONT:    COPY(font);    break;
        case O_DISPLAY: COPY(display); break;
        case O_AUDIO:   COPY(audio);   break;
        case O_LIST:    cfg.list_suites = 1;  break;
        case O_INSTALL_ONLY: cfg.install_only = 1; break;
        case O_REMOVE: {
            long value;
            if (parse_positive_decimal(optarg, &value) != 0) { fprintf(stderr, "--remove-suite expects a positive decimal suite ID\n"); return -1; }
            snprintf(cfg.remove_suite, sizeof(cfg.remove_suite), "%ld", value);
            break;
        }
        case O_MIDLET: {
            long value;
            if (parse_positive_decimal(optarg, &value) != 0 || value > MAX_MIDLETS) { fprintf(stderr, "--midlet expects an ordinal from 1 to 50\n"); return -1; }
            cfg.midlet_ordinal = (int) value;
            break;
        }
        case O_KEYMAP:  COPY(keymap);  break;
        case O_LOG:     COPY(log);     break;
        case O_SUITE: {
            long value;
            if (parse_positive_decimal(optarg, &value) != 0) { fprintf(stderr, "--suite expects a positive decimal suite ID\n"); return -1; }
            snprintf(cfg.suite, sizeof(cfg.suite), "%ld", value);
            break;
        }
        case O_SOFTKEYS:
            cfg.softkeys_off = !strcmp(optarg, "off");
            cfg.softkeys_bar = !strcmp(optarg, "bar");
            if (!cfg.softkeys_off && !cfg.softkeys_bar && strcmp(optarg, "auto")) {
                fprintf(stderr, "--softkeys: expected auto, bar or off\n"); return -1;
            }
            break;
        case O_FEEDBACK:
            if (ldev_feedback_parse_mode(optarg, &cfg.feedback) != 0) {
                fprintf(stderr, "--feedback: expected auto, evdev or none\n");
                return -1;
            }
            break;
        case O_VIBRATOR: COPY(vibrator); break;
        case O_IME:
            if (!strcmp(optarg, "auto")) cfg.ime_off = 0;
            else if (!strcmp(optarg, "off")) cfg.ime_off = 1;
            else { fprintf(stderr, "--ime: expected auto or off\n"); return -1; }
            break;
        case O_APP_ID:
            if (strlen(optarg) == 0 || strlen(optarg) >= sizeof(cfg.app_id)) { fprintf(stderr, "--app-id is empty or too long\n"); return -1; }
            COPY(app_id);
            break;
        case O_SCREEN:
            if (sscanf(optarg, "%dx%d", &cfg.screen_w, &cfg.screen_h) != 2 ||
                cfg.screen_w < 16 || cfg.screen_h < 16 ||
                cfg.screen_w > 1024 || cfg.screen_h > 1024) {
                fprintf(stderr, "--screen: expected WxH, got '%s'\n", optarg);
                return -1;
            }
            break;
        case O_SCALE:
            if (strcmp(optarg, "integer") == 0) {
                cfg.scale = LDEV_SCALE_INTEGER;
            } else if (strcmp(optarg, "fit") == 0) {
                cfg.scale = LDEV_SCALE_FIT;
            } else if (strcmp(optarg, "none") == 0) {
                cfg.scale = LDEV_SCALE_NONE;
            } else {
                /* A number: that many output pixels per MIDP pixel (2, 1.5, ...). */
                char *end;
                double f = strtod(optarg, &end);
                if (end == optarg || *end != '\0' || !(f >= 0.25 && f <= 16)) {
                    fprintf(stderr, "--scale: expected integer, fit, none or a factor "
                            "from 0.25 to 16, got '%s'\n", optarg);
                    return -1;
                }
                cfg.scale = (ldev_scale_mode) (LDEV_SCALE_FIXED + (int) (f * 100 + 0.5));
            }
            break;
        case O_INPUT:
            if (cfg.ninputs >= MAX_EVDEV + MAX_CMD) {
                fprintf(stderr, "too many --input options\n");
                return -1;
            }
            cfg.inputs[cfg.ninputs++] = optarg;
            break;
        case O_LOGRAW:
            cfg.log_raw = 1;
            break;
        case O_GRAB:
            cfg.grab = 1;
            break;
        case O_END:
            if (ldev_policy_parse_end(optarg, &cfg.end_action) != 0) {
                fprintf(stderr, "--end: expected exit or ignore\n");
                return -1;
            }
            break;
        case O_LID:
            if (ldev_policy_parse_lid(optarg, &cfg.lid_action) != 0) {
                fprintf(stderr, "--lid: expected pause, blank or none\n");
                return -1;
            }
            break;
        case O_ONEXIT:
            if (strcmp(optarg, "manager") == 0) {
                cfg.on_exit = ON_EXIT_MANAGER;
            } else if (strcmp(optarg, "quit") == 0) {
                cfg.on_exit = ON_EXIT_QUIT;
            } else if (strcmp(optarg, "stay") == 0) {
                cfg.on_exit = ON_EXIT_STAY;
            } else {
                fprintf(stderr, "--on-exit: expected manager, quit or stay\n");
                return -1;
            }
            break;
        case O_HEAP:
            cfg.heap_kb = atoi(optarg);
            break;
        case O_POOL:
            cfg.pool_kb = atoi(optarg);
            break;
        case 'h':
        case O_HELP:
            usage(stdout);
            exit(0);
        default:
            usage(stderr);
            return -1;
        }
#undef COPY
    }
    if (optind < argc) {
        snprintf(cfg.jar, sizeof(cfg.jar), "%s", argv[optind++]);
    }
    if (optind < argc) {
        fprintf(stderr, "only one jar may be given\n");
        return -1;
    }
    if (cfg.install_only && cfg.jar[0] == '\0') {
        fprintf(stderr, "--install-only needs a jar\n");
        return -1;
    }
    if (cfg.jar[0] != '\0' && cfg.suite[0] != '\0') {
        fprintf(stderr, "give a jar or --suite, not both\n");
        return -1;
    }
    if (cfg.midlet_ordinal > 0 && cfg.suite[0] == 0) {
        fprintf(stderr, "--midlet requires --suite ID\n");
        return -1;
    }
    if (cfg.remove_suite[0] != 0 &&
        (cfg.list_suites || cfg.install_only || cfg.jar[0] != 0 || cfg.suite[0] != 0 ||
         cfg.midlet_ordinal > 0)) {
        fprintf(stderr, "--remove-suite is a standalone action\n");
        return -1;
    }
    if (cfg.list_suites && (cfg.install_only || cfg.jar[0] != 0 || cfg.suite[0] != 0)) {
        fprintf(stderr, "--list-suites is a standalone action\n");
        return -1;
    }
    if (strcmp(cfg.display, "wayland") == 0 || strncmp(cfg.display, "wayland:", 8) == 0) {
        int i;
        if (cfg.grab) {
            fprintf(stderr, "--grab cannot be used with a Wayland display\n");
            return -1;
        }
        for (i = 0; i < cfg.ninputs; i++) {
            if (strncmp(cfg.inputs[i], "cmd", 3) != 0 ||
                (cfg.inputs[i][3] != '\0' && cfg.inputs[i][3] != ':')) {
                fprintf(stderr, "Wayland display accepts only additional cmd inputs; "
                                "the compositor owns device input\n");
                return -1;
            }
        }
    } else if (cfg.ninputs == 0) {
        cfg.inputs[cfg.ninputs++] = "evdev";
    }
    if (cfg.heap_kb <= 0 || cfg.pool_kb <= cfg.heap_kb) {
        fprintf(stderr, "--pool must be larger than --heap (about 32 KB more is needed)\n");
        return -1;
    }
    return 0;
}

static void absolute(char *path, size_t cap) {
    char buf[PATH_MAX];

    if (path[0] != '\0' && path[0] != '/' && realpath(path, buf) != NULL) {
        snprintf(path, cap, "%s", buf);
    }
}

/* Paths, storage, properties, font. Mirrors retro_load_game in the libretro core. */
static int setup_storage(void) {
    char probe[MAX_PATH_LEN];
    const char *slash;

    if (make_dirs(cfg.data) != 0 || make_dirs(cfg.cache) != 0) {
        fprintf(stderr, "cannot create %s or %s: %s\n", cfg.data, cfg.cache, strerror(errno));
        return -1;
    }
    absolute(cfg.lib, sizeof(cfg.lib));
    absolute(cfg.data, sizeof(cfg.data));
    absolute(cfg.cache, sizeof(cfg.cache));
    if (cfg.appdb[0] == '\0') {
        snprintf(cfg.appdb, sizeof(cfg.appdb), "%s", cfg.lib);
        slash = strrchr(cfg.appdb, '/');
        if (slash != NULL) {
            snprintf(cfg.appdb + (slash - cfg.appdb), sizeof(cfg.appdb) - (size_t) (slash - cfg.appdb),
                     "/appdb");
        }
    }

    if (cfg.log[0] == '\0') {
        join(cfg.log, sizeof(cfg.log), cfg.cache, "linuxdev.log");
    }
    ldev_log_set_file(cfg.log);
    vkvm_log_set_file(cfg.log);
    ldev_log("lib %s\n", cfg.lib);
    ldev_log("appdb %s\n", cfg.appdb);
    ldev_log("data %s\n", cfg.data);
    ldev_log("cache %s\n", cfg.cache);

    join(probe, sizeof(probe), cfg.lib, "jwc_properties.ini");
    join(props_path, sizeof(props_path), cfg.data, "jwc_properties.ini");
    /* A writable copy every start: the VM writes the database back at shutdown. */
    if (copy_file(probe, props_path) != 0) {
        fprintf(stderr, "cannot copy %s to %s\n", probe, props_path);
        return -1;
    }

    vkvm_set_config_root(cfg.lib);
    vkvm_set_storage_root(cfg.data);
    vkvm_ams_seed_manager(cfg.appdb, cfg.data);

    join(manager_jad, sizeof(manager_jad), cfg.lib, "manager.jad");
    if (file_size(manager_jad) < 0) {
        manager_jad[0] = '\0';
    }
    join(index_path, sizeof(index_path), cfg.data, "micromidp-index.txt");

    if (cfg.font[0] == '\0') {
        join(cfg.font, sizeof(cfg.font), cfg.lib, "unifont.hex");
        if (file_size(cfg.font) < 0) {
            cfg.font[0] = '\0';
        }
    }
    if (cfg.font[0] != '\0') {
        ldev_log("font %s: %s\n", cfg.font,
                 vkvm_font_load_unifont(cfg.font) ? "loaded" : "NOT loaded");
    } else {
        ldev_log("font: MIDP's built-in (Latin only); give --font for Japanese\n");
    }
    return 0;
}

/* Decide the first session. */
static void plan_start(void) {
    if (cfg.suite[0] != '\0') {
        manager_mode = 0;
        snprintf(suite_id, sizeof(suite_id), "%s", cfg.suite);
        start_midlet();
        return;
    }
    if (cfg.jar[0] == '\0') {
        manager_mode = 1;
        start_midlet();
        return;
    }

    {
        const char *base = strrchr(cfg.jar, '/');
        char abs[PATH_MAX];
        char *dot;

        if (strlen(base ? base + 1 : cfg.jar) >= sizeof(content_key)) {
            ldev_notify("error JAR filename is too long");
            session_failed();
            return;
        }
        snprintf(content_key, sizeof(content_key), "%s", base ? base + 1 : cfg.jar);
        dot = strrchr(content_key, '.');
        if (dot != NULL) {
            *dot = '\0';
        }
        if (realpath(cfg.jar, abs) == NULL) {
            ldev_notify("error %s: %s", cfg.jar, strerror(errno));
            session_failed();
            return;
        }
        if (strlen(abs) >= sizeof(content_path)) {
            ldev_notify("error JAR path is too long");
            session_failed();
            return;
        }
        snprintf(content_path, sizeof(content_path), "%s", abs);
        /* Four slashes: see vkvm_ams_argv_install. */
        snprintf(content_url, sizeof(content_url), "file:///%s", abs);
    }
    manager_mode = 0;
    if (index_lookup(content_key, suite_id, sizeof(suite_id))) {
        int same = index_matches_source(suite_id, content_path);
        if (same == 1) {
            ldev_log("%s is suite %s already (JAR contents match)\n", content_key, suite_id);
            if (cfg.install_only) {
                ldev_notify("installed suite %s", suite_id);
                set_state(S_QUIT);
                return;
            }
            start_midlet();
        } else if (same == 0) {
            /* New bytes under a known filename: hand them to the installer. The same
             * MIDlet-Name and -Vendor update that suite in place, keeping its ID and RMS
             * (CommandLineInstaller answers keepRMS with yes); another suite installs
             * beside it under a new ID, and the index then points at that one. */
            ldev_log("%s changed since suite %s was installed; installing it\n", content_key, suite_id);
            start_install();
        } else if (same == -1) {
            /* The legacy filename hint points to a removed suite; forget it and install. */
            index_write(content_key, NULL);
            start_install();
        } else {
            ldev_notify("error the existing suite could not be checked; leaving it unchanged");
            session_failed();
        }
    } else {
        start_install();
    }
}

/* ------------------------------------------------------------------ suite list */

PCSL_DEFINE_STATIC_ASCII_STRING_LITERAL_START(PROP_NAME)
    {'M','I','D','l','e','t','-','N','a','m','e','\0'}
PCSL_DEFINE_STATIC_ASCII_STRING_LITERAL_END(PROP_NAME);
PCSL_DEFINE_STATIC_ASCII_STRING_LITERAL_START(PROP_VENDOR)
    {'M','I','D','l','e','t','-','V','e','n','d','o','r','\0'}
PCSL_DEFINE_STATIC_ASCII_STRING_LITERAL_END(PROP_VENDOR);
PCSL_DEFINE_STATIC_ASCII_STRING_LITERAL_START(PROP_VERSION)
    {'M','I','D','l','e','t','-','V','e','r','s','i','o','n','\0'}
PCSL_DEFINE_STATIC_ASCII_STRING_LITERAL_END(PROP_VERSION);

/* A property as UTF-8, with tabs and newlines replaced so it fits in one field. */
static void prop_utf8(MidpProperties *props, const pcsl_string *key, char *out, int cap) {
    const pcsl_string *v = midp_find_property(props, key);
    jsize len = 0;
    int i;

    out[0] = '\0';
    if (v == NULL || pcsl_string_length(v) <= 0 ||
        pcsl_string_convert_to_utf8(v, (jbyte *) out, cap, &len) != PCSL_STRING_OK) {
        out[0] = '\0';
        return;
    }
    for (i = 0; out[i] != '\0'; i++) {
        if (out[i] == '\t' || out[i] == '\n' || out[i] == '\r') {
            out[i] = ' ';
        }
    }
}

static int suite_midlet_info(SuiteIdType id, int ordinal, char *label, size_t label_cap,
                             char *class_name, size_t class_cap) {
    MidpProperties props = midp_get_suite_properties(id);
    pcsl_string key = PCSL_STRING_NULL;
    char key_text[32], value[512], *first, *last;
    const pcsl_string *property;
    int result = -1;
    if (OUT_OF_MEM_PROPERTY_STATUS(props) || CORRUPTED_PROPERTY_STATUS(props) ||
        READ_ERROR_PROPERTY_STATUS(props)) { midp_free_properties(&props); return -1; }
    snprintf(key_text, sizeof(key_text), "MIDlet-%d", ordinal);
    if (pcsl_string_convert_from_utf8((const jbyte *)key_text, (jsize)strlen(key_text), &key) != PCSL_STRING_OK) { midp_free_properties(&props); return -1; }
    property = midp_find_property(&props, &key);
    if (property == NULL || pcsl_string_length(property) <= 0) { result = 0; goto done; }
    {
        jsize len = 0;
        if (pcsl_string_convert_to_utf8(property, (jbyte *)value, sizeof(value), &len) != PCSL_STRING_OK ||
            len <= 0 || (size_t)len >= sizeof(value)) goto done;
        value[len] = 0;
    }
    first = strchr(value, ',');
    last = strrchr(value, ',');
    if (first == NULL || last == NULL || first == last || last[1] == 0) goto done;
    *first = 0;
    if (strlen(value) >= label_cap) goto done;
    snprintf(label, label_cap, "%s", value);
    while (*label == ' ') memmove(label, label + 1, strlen(label));
    if (strlen(last + 1) >= class_cap) goto done;
    snprintf(class_name, class_cap, "%s", last + 1);
    while (*class_name == ' ') memmove(class_name, class_name + 1, strlen(class_name));
    while (strlen(class_name) > 0 &&
           (class_name[strlen(class_name) - 1] == ' ' || class_name[strlen(class_name) - 1] == '\t' ||
            class_name[strlen(class_name) - 1] == '\r' || class_name[strlen(class_name) - 1] == '\n'))
        class_name[strlen(class_name) - 1] = 0;
    {
        char *field;
        for (field = label; *field != 0; field++)
            if (*field == '\t' || *field == '\n' || *field == '\r') *field = ' ';
        for (field = class_name; *field != 0; field++)
            if (*field == '\t' || *field == '\n' || *field == '\r') *field = ' ';
    }
    if (label[0] == 0) snprintf(label, label_cap, "%s", class_name);
    result = class_name[0] != 0 ? 1 : -1;
done:
    pcsl_string_free(&key);
    midp_free_properties(&props);
    return result;
}

static int parse_positive_decimal(const char *text, long *value) {
    const unsigned char *p = (const unsigned char *) text;
    long n = 0;
    if (text == NULL || *text == 0) return -1;
    for (; *p != 0; p++) {
        if (*p < '0' || *p > '9' || n > (2147483647L - (*p - '0')) / 10) return -1;
        n = n * 10 + (*p - '0');
    }
    if (n == 0) return -1;
    *value = n;
    return 0;
}

/*
 * --list-suites: the installed suites, without starting the VM.
 *
 * The same calls as phoneME's own listMidlets (midp/src/ams/example/nams/native/
 * listMidlets.c). One "suite" line per suite, fields separated by tabs, then a "suites N"
 * line, so a launcher can tell an empty store from a failure.
 */
static int list_suites(void) {
    SuiteIdType *ids = NULL;
    int n = 0, i, listed = 0;

    if (!vkvm_ams_load_properties(props_path, cfg.pool_kb)) {
        ldev_notify("error cannot load properties from %s", props_path);
        return EXIT_SESSION;
    }
    /*
     * midpInit refuses to start without these, though the javacall storage underneath
     * takes its paths from vkvm_set_storage_root/_config_root. The session path never
     * needs them: it initialises through javanotify_start_java_with_arbitrary_args.
     */
    midpSetAppDir(cfg.data);
    midpSetConfigDir(cfg.lib);
    if (midpInitialize() != 0) {
        ldev_notify("error the suite store could not be opened");
        return EXIT_SESSION;
    }
    if (midp_get_suite_ids(&ids, &n) != ALL_OK) {
        ldev_notify("error the suite list could not be read");
        midpFinalize();
        return EXIT_SESSION;
    }
    for (i = 0; i < n; i++) {
        MidpProperties props = midp_get_suite_properties(ids[i]);
        char name[256], vendor[256], version[64], label[256], class_name[256];
        int ordinal, count = 0, got = 0;

        /* A broken suite is reported and skipped, so the others stay reachable (and the
         * broken one can still be removed by its ID). */
        if (OUT_OF_MEM_PROPERTY_STATUS(props) || CORRUPTED_PROPERTY_STATUS(props) ||
            READ_ERROR_PROPERTY_STATUS(props)) {
            ldev_notify("error suite %d: properties unreadable", (int) ids[i]);
            midp_free_properties(&props);
            continue;
        }
        prop_utf8(&props, &PROP_NAME, name, sizeof(name));
        prop_utf8(&props, &PROP_VENDOR, vendor, sizeof(vendor));
        prop_utf8(&props, &PROP_VERSION, version, sizeof(version));
        midp_free_properties(&props);
        /* Check the MIDlet list first: a listed suite always comes with its MIDlets. */
        for (ordinal = 1; ordinal <= MAX_MIDLETS + 1; ordinal++) {
            got = suite_midlet_info(ids[i], ordinal, label, sizeof(label),
                                    class_name, sizeof(class_name));
            if (got != 1) break;
            count++;
        }
        if (got < 0 || count == 0 || count > MAX_MIDLETS) {
            ldev_notify("error suite %d: %s", (int) ids[i],
                        got < 0 ? "MIDlet properties unreadable" :
                        count == 0 ? "invalid MIDlet list" : "more than 50 MIDlets");
            continue;
        }
        ldev_notify("suite %d\t%s\t%s\t%s", (int) ids[i], name, vendor, version);
        for (ordinal = 1; ordinal <= count; ordinal++) {
            if (suite_midlet_info(ids[i], ordinal, label, sizeof(label),
                                  class_name, sizeof(class_name)) == 1)
                ldev_notify("midlet %d\t%d\t%s\t%s", (int) ids[i], ordinal, label, class_name);
        }
        ldev_notify("midlets %d %d", (int) ids[i], count);
        listed++;
    }
    midp_free_suite_ids(ids, n);
    midpFinalize();
    ldev_notify("suites %d", listed);
    return EXIT_OK;
}

/* Remove one installed suite through MIDP so RMS, icons, and suite metadata follow the store API. */
static int remove_suite_by_id(const char *text) {
    char *end;
    long value;
    SuiteIdType *ids = NULL;
    int n = 0, i, found = 0;
    FILE *in, *out;
    char line[256], tmp[MAX_PATH_LEN + 8];

    errno = 0;
    value = strtol(text, &end, 10);
    if (errno != 0 || text[0] == '\0' || *end != '\0' || value < 0 || value > 2147483647L) {
        ldev_notify("error invalid suite ID");
        return EXIT_USAGE;
    }
    if (!vkvm_ams_load_properties(props_path, cfg.pool_kb)) {
        ldev_notify("error cannot load properties from %s", props_path);
        return EXIT_SESSION;
    }
    midpSetAppDir(cfg.data);
    midpSetConfigDir(cfg.lib);
    if (midpInitialize() != 0) {
        ldev_notify("error the suite store could not be opened");
        return EXIT_SESSION;
    }
    if (midp_get_suite_ids(&ids, &n) != ALL_OK) {
        ldev_notify("error the suite list could not be read");
        midpFinalize();
        return EXIT_SESSION;
    }
    for (i = 0; i < n; i++) {
        if (ids[i] == (SuiteIdType)value) { found = 1; break; }
    }
    midp_free_suite_ids(ids, n);
    if (!found) {
        ldev_notify("error suite %ld not found", value);
        midpFinalize();
        return EXIT_SESSION;
    }
    if (midp_remove_suite((SuiteIdType)value) != ALL_OK) {
        ldev_notify("error suite %ld could not be removed", value);
        midpFinalize();
        return EXIT_SESSION;
    }
    midpFinalize();

    /* Drop filename hints for this ID; the suite store remains the source of truth. */
    snprintf(tmp, sizeof(tmp), "%s.new", index_path);
    in = fopen(index_path, "r");
    if (in != NULL) {
        out = fopen(tmp, "w");
        if (out == NULL) { fclose(in); ldev_notify("error suite removed but launch index could not be updated"); return EXIT_SESSION; }
        while (fgets(line, sizeof(line), in) != NULL) {
            char got_id[24], key[128];
            if (sscanf(line, "%23s %127[^\r\n]", got_id, key) == 2 && strtol(got_id, NULL, 10) != value)
                fprintf(out, "%s %s\n", got_id, key);
        }
        fclose(in);
        if (fclose(out) != 0 || rename(tmp, index_path) != 0) {
            unlink(tmp);
            ldev_notify("error suite removed but launch index could not be updated");
            return EXIT_SESSION;
        }
    }
    ldev_notify("removed suite %ld", value);
    return EXIT_OK;
}
/* A setup failure: on stderr for a person, and as a notification for a launcher. */
static int setup_failed(const char *msg) {
    fprintf(stderr, "%s\n", msg);
    ldev_notify("error setup: %s", msg);
    return EXIT_SETUP;
}

static void on_signal(int sig) {
    (void) sig;
    got_signal = 1;
}

/* ------------------------------------------------------------------ main loop */

int main(int argc, char **argv) {
    char err[256];
    int i;

    setvbuf(stdout, NULL, _IOLBF, 0);
    if (parse_args(argc, argv) != 0) {
        return EXIT_USAGE;
    }
    ldev_notify("hello protocol=%d pid=%d", LDEV_PROTOCOL, (int) getpid());
    ldev_log_catch_crashes();
    signal(SIGINT, on_signal);
    signal(SIGTERM, on_signal);
    signal(SIGPIPE, SIG_IGN);

    if (setup_storage() != 0) {
        return setup_failed("storage directories unusable");
    }
    if (cfg.remove_suite[0] != '\0') {
        int r = remove_suite_by_id(cfg.remove_suite);
        ldev_notify("bye status=%d", r);
        return r;
    }
    if (cfg.list_suites) {
        int r = list_suites();
        ldev_notify("bye status=%d", r);
        return r;
    }

    ldev_keymap_clear(&keymap);
    if (cfg.keymap[0] != '\0') {
        if (ldev_keymap_load(&keymap, cfg.keymap, err, sizeof(err)) != 0) {
            return setup_failed(err);
        }
        ldev_log("keymap %s\n", cfg.keymap);
    }

    display = ldev_display_open(cfg.display, cfg.app_id, err, sizeof(err));
    if (display == NULL) {
        return setup_failed(err);
    }
    if (ldev_presenter_init(display, cfg.screen_w, cfg.screen_h, cfg.scale,
                            err, sizeof(err)) != 0) {
        return setup_failed(err);
    }
    vkvm_set_screen_size(cfg.screen_w, cfg.screen_h);
    vkvm_set_present((vkvm_present_fn) ldev_presenter_present, NULL);
    vkvm_set_lifecycle_listener(on_lifecycle, NULL);
    ldev_annunciator_configure(cfg.feedback, cfg.vibrator, "org.bananui.Micromidp");
    if (!cfg.ime_off) {
        ldev_dialog_init(&dialog_client, vkvm_dialog_default(), cfg.app_id);
        vkvm_dialog_init(vkvm_dialog_default(), &dialog_backend, &dialog_client,
                         vkvm_dialog_queue_sink, NULL);
        dialog_enabled = 1;
    }

    if (!cfg.softkeys_off && (!strncmp(cfg.display, "wayland", 7) || !strncmp(cfg.display, "sim", 3))) {
        ldev_softkeys_init(&softkeys_client, cfg.app_id);
        vkvm_softkeys_register(&ldev_softkeys_backend, &softkeys_client);
        vkvm_softkeys_give_row(cfg.softkeys_bar);
        softkeys_enabled = 1;
    }
    ldev_tracker_init(&tracker, on_key, NULL);
    ldev_policy_init(&policy, cfg.end_action, cfg.lid_action);
    if (open_inputs() != 0) {
        return setup_failed("an --input could not be opened (see above)");
    }

    /*
     * Once, for the life of the process: the synthesiser and its output outlive every VM
     * session, as they do on the boards. A failed open leaves MIDlets running silent.
     */
    if (ldev_audio_configure(cfg.audio, err, sizeof(err)) != 0) {
        return setup_failed(err);
    }
    vkvm_audio_synth_start();

    if (ldev_wakeup_open(&wake, 0) != 0) {
        return setup_failed("cannot create the wake-up descriptor");
    }
    vkvm_set_timeslice_notify(wake_notify);

    plan_start();

    while (state != S_QUIT) {
        struct pollfd fds[MAX_EVDEV + MAX_CMD + 4];
        int owner[MAX_EVDEV + MAX_CMD];
        int display_fd = -1, dialog_fd = -1, softkeys_fd = -1, wake_fd = -1;
        long long now = ldev_now_ms();
        long long deadline;
        long long next_vm = -1;
        int nfds = 0;

        if (got_signal) {
            ldev_notify("signal received; quitting");
            quit_requested = 1;
            got_signal = 0;
        }

        /* Commands and tap releases that are due. */
        if (fake_cancel_id && (vkvm_dialog_default()->active != fake_cancel_id ||
            vkvm_dialog_complete(vkvm_dialog_default(), fake_cancel_id, NULL) == 0))
            fake_cancel_id = 0;
        deadline = now + 1000;
        for (i = 0; i < ncmd; i++) {
            long long t = ldev_cmd_run(&cmds[i], now, on_command, NULL);
            if (t != 0 && t < deadline) {
                deadline = t;
            }
        }
        for (i = 0; i < MAX_TAPS; i++) {
            if (taps[i].key != LDEV_KEY_NONE) {
                if (taps[i].at <= now) {
                    ldev_key k = taps[i].key;
                    taps[i].key = LDEV_KEY_NONE;
                    ldev_tracker_raw(&tracker, SRC_CMD_BASE, k, k, LDEV_UP);
                } else if (taps[i].at < deadline) {
                    deadline = taps[i].at;
                }
            }
        }

        if (quit_requested) {
            if (frozen) {
                thaw_vm();
            }
            stop_vm();
            set_state(S_QUIT);
            break;
        }
        if (state == S_IDLE && !vm_active && pending_launch[0] != '\0') {
            char what[32];
            snprintf(what, sizeof(what), "%s", pending_launch);
            pending_launch[0] = '\0';
            launch(what);
        }

        /* One VM slice, unless frozen. */
        ldev_annunciator_tick();
        if (vm_active && !frozen) {
            vkvm_timers_poll();
            vkvm_media_poll();
            vkvm_net_poll();
            vkvm_clear_timeslice_request();
            next_vm = javanotify_vm_timeslice();
            if (next_vm == -2) {
                if (dialog_enabled) {
                    vkvm_dialog_cancel(vkvm_dialog_default(), vkvm_dialog_default()->active);
                    ldev_dialog_close(&dialog_client);
                }
                if (softkeys_enabled) {
                    ldev_softkeys_close(&softkeys_client);
                    vkvm_softkeys_labels("", "");
                    ldev_softkeys_foreground(&softkeys_client, 1);
                }
                session_ended();
                continue;
            }
            if (state == S_INSTALL && ldev_now_ms() - state_since > INSTALL_TIMEOUT_MS) {
                ldev_notify("error install did not finish in %d ms", INSTALL_TIMEOUT_MS);
                stop_vm();
                session_failed();
                continue;
            }
            check_request_timeouts(ldev_now_ms());
            if (next_vm == 0) {
                deadline = ldev_now_ms();       /* more to do at once */
            } else if (next_vm > 0 && ldev_now_ms() + next_vm < deadline) {
                deadline = ldev_now_ms() + next_vm;
            }
        }

        /*
         * Everything else that is due later. The 1 s ceiling set above stays as a backstop
         * for coarse timeouts (lifecycle requests, install, softkey reconnect).
         */
        if (vm_active && !frozen) {
            javacall_int64 due = vkvm_timers_next_due();
            if (due >= 0) {
                deadline = ldev_deadline_min(deadline, ldev_now_ms() + due);
            }
            if (vkvm_media_busy() || vkvm_net_busy()) {
                deadline = ldev_deadline_min(deadline, ldev_now_ms() + BUSY_POLL_MS);
            }
        }
        deadline = ldev_deadline_min(deadline, ldev_annunciator_deadline());
        if (display->next_deadline != NULL) {
            deadline = ldev_deadline_min(deadline, display->next_deadline(display));
        }

        /* Wait for input, a deadline, or the VM asking for a slice (the wake-up fd). */
        fds[nfds].fd = wake.read_fd;
        fds[nfds].events = POLLIN;
        fds[nfds].revents = 0;
        wake_fd = nfds++;
        for (i = 0; i < nevdev; i++) {
            if (evdevs[i].fd >= 0) {
                fds[nfds].fd = evdevs[i].fd;
                fds[nfds].events = POLLIN;
                owner[nfds++] = i;
            }
        }
        for (i = 0; i < ncmd; i++) {
            if (ldev_cmd_wants_read(&cmds[i])) {
                fds[nfds].fd = cmds[i].fd;
                fds[nfds].events = POLLIN;
                owner[nfds++] = MAX_EVDEV + i;
            }
        }
        if (softkeys_enabled && vm_active && ldev_softkeys_prepare(&softkeys_client, &fds[nfds], now))
            softkeys_fd = nfds++;
        if (dialog_enabled && ldev_dialog_poll_prepare(&dialog_client, &fds[nfds]))
            dialog_fd = nfds++;
        if (display->poll_prepare != NULL) {
            display_fd = nfds;
            if (display->poll_prepare(display, &fds[nfds]) != 0) {
                quit_requested = 1;
                continue;
            }
            nfds++;
        }
        for (;;) {
            /*
             * javacall_schedule_vm_timeslice sets a flag and writes the wake-up fd, so the
             * wait runs to the real deadline: a request made after the check below still
             * ends the poll at once.
             */
            long long left = deadline - ldev_now_ms();
            int step = ldev_deadline_timeout(deadline, ldev_now_ms());
            int r;

            if (vm_active && !frozen && vkvm_timeslice_requested()) {
                if (display_fd < 0 && dialog_fd < 0 && softkeys_fd < 0) {
                    break;
                }
                /* microMIDP: drain ready compositor events even when the VM keeps
                 * requesting immediate slices, without delaying the next slice. */
                step = 0;
            }
            r = poll(fds, (nfds_t) nfds, step);
            if (r > 0) {
                int k;
                for (k = 0; k < nfds; k++) {
                    if (k == wake_fd) {
                        if (fds[k].revents) ldev_wakeup_drain(&wake);
                        continue;
                    }
                    if (k == display_fd || k == dialog_fd || k == softkeys_fd || fds[k].revents == 0) {
                        continue;
                    }
                    if (owner[k] < MAX_EVDEV) {
                        ldev_evdev *e = &evdevs[owner[k]];
                        if (ldev_evdev_read(e, &evctx) != 0) {
                            ldev_log("input: %s closed\n", e->path);
                            ldev_evdev_close(e, &evctx);
                        }
                    } else {
                        ldev_cmd_read(&cmds[owner[k] - MAX_EVDEV]);
                    }
                }
                break;
            }
            if (r < 0 && errno != EINTR) {
                ldev_log("poll: %s\n", strerror(errno));
                break;
            }
            if (left <= 0 || got_signal || display_fd >= 0 || dialog_fd >= 0 || softkeys_fd >= 0) {
                break;
            }
        }
        if (softkeys_fd >= 0)
            ldev_softkeys_dispatch(&softkeys_client, fds[softkeys_fd].revents, ldev_now_ms());
        if (dialog_fd >= 0) {
            uint32_t active = vkvm_dialog_default()->active;
            ldev_dialog_poll_dispatch(&dialog_client, fds[dialog_fd].revents);
            if (active && !vkvm_dialog_default()->active)
                ldev_notify("ime result id=%u", (unsigned)active);
        }
        if (display_fd >= 0 &&
            display->poll_dispatch(display, fds[display_fd].revents) != 0) {
            quit_requested = 1;
        }
    }

    if (dialog_enabled) ldev_dialog_close(&dialog_client);
    if (softkeys_enabled) {
        ldev_softkeys_close(&softkeys_client);
        vkvm_softkeys_give_row(0);
        vkvm_softkeys_register(NULL, NULL);
    }
    vkvm_audio_report();
    vkvm_audio_synth_stop();
    ldev_annunciator_shutdown();
    vkvm_set_timeslice_notify(NULL);
    ldev_wakeup_close(&wake);
    ldev_presenter_shutdown();
    display->close(display);
    for (i = 0; i < nevdev; i++) {
        ldev_evdev_close(&evdevs[i], NULL);
    }
    for (i = 0; i < ncmd; i++) {
        ldev_cmd_close(&cmds[i]);
    }
    ldev_notify("bye status=%d", exit_status);
    return exit_status;
}
