/*
 * micromidp -- a libretro core that runs J2ME (MIDP 2.0) applications.
 *
 * The second core in this project. The first one (../core) embeds miniJVM and MIDPath;
 * this one embeds phoneME Feature -- CLDC HI plus Sun's MIDP -- through the javacall
 * porting interface in ../javacall. Neither needs a JVM installed on the machine: the VM
 * is inside the core.
 *
 * WHY THIS ONE IS SMALL
 *
 * MIDP's javacall configuration runs in slave mode: javanotify_vm_timeslice() executes
 * one time slice and returns, and its return value says how long the VM may be left alone
 * for. That is exactly retro_run's contract -- called once per frame, must return -- so
 * the whole of "drive the VM" is one call.
 *
 * The other core cannot do that. miniJVM owns its thread, so ../core has to attach an
 * external thread, keep every native call short, and work around a stop-the-world
 * collector that deadlocks if a native does not return (B-13). None of that appears here.
 * It is not that this core is better written; it is that the VM underneath makes a
 * different shape possible.
 *
 * WHAT IS ACTUALLY TARGET-SPECIFIC
 *
 * Nothing in this file is Vita-specific, and that is the point. The port talks to the
 * outside world through two function pointers -- vkvm_video.h for frames out,
 * vkvm_input.h for keys in -- and this file connects them to libretro. A different
 * frontend replaces this file and nothing else.
 *
 * STORAGE
 *
 * One storage directory per content file, under the frontend's save directory. MIDP has
 * to install a suite before it can run it, and "is this one installed?" is only
 * answerable if each piece of content has its own storage. It also means RMS -- save
 * games -- persists per game, which is what a player expects, and that a second game does
 * not have to be told apart from the first by name and vendor.
 */

#include "libretro.h"

/* MIDP internals, for the command state only; see the VM-exit path in retro_run. */
#include <midpCommandState.h>
#include <suitestore_common.h>

#include "keypad.h"
#include "vkvm_net.h"
#include "vkvm_font.h"
#include "font_japanese_pack.h"
#include "vkvm_input.h"
#include "vkvm_javacall.h"
#include "vkvm_platform.h"
#include "vkvm_lifecycle.h"
#include "vkvm_log.h"
#include "vkvm_ams.h"
#include "vkvm_audio.h"
#include "vkvm_audio_synth.h"
#include "vkvm_media.h"
#include "libretro_input.h"

/*
 * Implemented by this target's audio.c. Not in vkvm_audio.h because it exists only where
 * there is no audio core to pull samples -- a board would never call it, and putting it in
 * the shared header would invite one to.
 */
size_t vkvm_audio_pump(short *out, size_t frames);

/*
 * microMIDP: the rate the core reports and renders at, set by the Makefile (AUDIO_RATE).
 * One retro_run is one 60 Hz frame, so the rate has to divide by 60.
 */
#ifndef VKVM_AUDIO_RATE
#define VKVM_AUDIO_RATE 44100
#endif
#if VKVM_AUDIO_RATE % 60 != 0
#error "VKVM_AUDIO_RATE must be a multiple of 60 (one block per 60 Hz retro_run)"
#endif
#define AUDIO_FRAMES (VKVM_AUDIO_RATE / 60)
#include "vkvm_video.h"

#include <javacall_lifecycle.h>
#include <javacall_properties.h>

#include <inttypes.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/stat.h>
#include <sys/types.h>
#include <unistd.h>
#include <malloc.h>
#include <time.h>

#if !defined(_WIN32) && !defined(__linux__)
extern void JVM_Initialize(void);
#endif

#define CORE_NAME    "micromidp (J2ME)"
#define CORE_VERSION "0.1"

/*
 * The screen.
 *
 * MIDP follows whatever javacall_lcd reports -- verified by running the same MIDlet at
 * 240x320 and watching Canvas.getWidth() follow -- so this is a setting, not a build
 * constant. That matters because J2ME content was written for a specific handset and
 * comes in everything from 128x128 to 240x320; a fixed screen either crops the content
 * or wastes the display.
 *
 * The canvas size is fixed for one MIDlet session. Read the frontend's options when
 * loading content so a game override or a change in the quick menu applies on reload.
 */
#define SCREEN_MAX_W 320
#define SCREEN_MAX_H 320

/*
 * The frame is WIDER than the canvas, and always has the display's shape.
 *
 * A J2ME canvas is roughly square; the Vita's screen is 960x544, which is not. Handing
 * the frontend a 240x320 frame and asking it to fit that on a 960x544 panel means asking
 * it to letterbox -- and RetroArch only recomputes its viewport when something raises
 * CMD_EVENT_VIDEO_SET_ASPECT_RATIO, which nothing does at content load. Until the user
 * opens the quick menu the picture is simply stretched to the panel, which is 1.32x too
 * wide at 240x320 and makes text run together.
 *
 * So the core letterboxes instead of asking the frontend to. The frame is padded out to
 * the display's aspect with the canvas centred in it, which means the frame's shape never
 * changes no matter which screen size is selected -- and a shape that never changes needs
 * no recomputation at all.
 *
 * The miniJVM core does the same thing (core/src/core_video.c, vkvm_frame_width) and for
 * the same reason. The spare width is black, or the on-screen keypad when that option is
 * on (keypad.c).
 */
#define DISPLAY_ASPECT_W 960
#define DISPLAY_ASPECT_H 544

/* Big enough for either mode: the display itself, or a canvas padded to its aspect. */
#define FRAME_MAX_W 960
#define FRAME_MAX_H 544

static int screen_w = 176;      /* what MIDP draws into */
static int screen_h = 210;
static int frame_w  = 176;      /* what the frontend receives */
static int frame_h  = 210;
static int frame_x  = 0;        /* where the canvas sits inside it */
static int frame_y  = 0;
static int dot_by_dot = 0;
static int keypad_on  = 0;      /* on-screen keypad requested (core option) */

/*
 * Two ways to fill the panel, and the difference is worth being able to choose.
 *
 * "Fit" pads the canvas out to the display's aspect, so the frontend scales it up to the
 * whole panel without distorting it. That is what you want to look at.
 *
 * "Dot by dot" makes the frame the size of the panel and puts the canvas in the middle of
 * it at 1:1, so one MIDP pixel is one panel pixel and no scaling happens anywhere. That is
 * what you want when the question is whether something is being rendered correctly at all:
 * a scaled picture cannot answer it, because resampling removes thin strokes on its own
 * and every missing line has two possible explanations.
 */
static void compute_frame(void) {
    /*
     * With the keypad on, the frame is canvas + keypad and the keypad takes the columns
     * that would otherwise be black, so the canvas is not scaled down any further than
     * fitting the display already requires. In dot-by-dot mode the frame is the whole
     * panel: the canvas is centred in what the keypad leaves and the keypad is flush right.
     */
    int kp_w = keypad_on ? keypad_width(screen_w, screen_h, DISPLAY_ASPECT_W,
                                        DISPLAY_ASPECT_H, FRAME_MAX_W)
                         : 0;

    if (dot_by_dot) {
        frame_w = FRAME_MAX_W;
        frame_h = FRAME_MAX_H;
    } else {
        int wanted = screen_h * DISPLAY_ASPECT_W / DISPLAY_ASPECT_H;

        frame_w = (wanted > screen_w + kp_w) ? wanted : screen_w + kp_w;
        if (frame_w > FRAME_MAX_W) {
            frame_w = FRAME_MAX_W;
        }
        frame_h = screen_h;
    }
    if (frame_h < screen_h) {
        frame_h = screen_h;
    }
    frame_x = (frame_w - kp_w - screen_w) / 2;
    frame_y = (frame_h - screen_h) / 2;
    if (frame_x < 0) { frame_x = 0; }
    if (frame_y < 0) { frame_y = 0; }
    keypad_set_region(frame_w - kp_w, frame_y, kp_w, screen_h);
}

#define MAX_PATH_LEN 512

static retro_environment_t   env_cb;
static retro_video_refresh_t video_cb;
static retro_input_poll_t    input_poll_cb;
static retro_input_state_t   input_state_cb;
static retro_audio_sample_t  audio_cb;
static retro_audio_sample_batch_t audio_batch_cb;
static retro_log_printf_t    log_cb;
static vkvm_input           core_input;
static int                  keyboard_callback_available;

static void emit_input_key(javacall_key key, javacall_keypress_type type, void *opaque) {
    (void) opaque;
    vkvm_send_key(key, type);
}

static void keyboard_event(bool down, unsigned keycode, uint32_t character,
                           uint16_t modifiers) {
    vkvm_input_keyboard(&core_input, down, keycode, character, modifiers);
}

static const unsigned core_pad_ids[VKVM_PAD_COUNT] = {
    RETRO_DEVICE_ID_JOYPAD_UP, RETRO_DEVICE_ID_JOYPAD_DOWN,
    RETRO_DEVICE_ID_JOYPAD_LEFT, RETRO_DEVICE_ID_JOYPAD_RIGHT,
    RETRO_DEVICE_ID_JOYPAD_A, RETRO_DEVICE_ID_JOYPAD_B,
    RETRO_DEVICE_ID_JOYPAD_X, RETRO_DEVICE_ID_JOYPAD_Y,
    RETRO_DEVICE_ID_JOYPAD_L, RETRO_DEVICE_ID_JOYPAD_R,
    RETRO_DEVICE_ID_JOYPAD_L2, RETRO_DEVICE_ID_JOYPAD_R2,
    RETRO_DEVICE_ID_JOYPAD_START, RETRO_DEVICE_ID_JOYPAD_SELECT
};

static void core_input_poll(void *opaque) {
    (void) opaque;
    input_poll_cb();
}

static int core_input_state(unsigned id, void *opaque) {
    (void) opaque;
    return input_state_cb(0, RETRO_DEVICE_JOYPAD, 0, core_pad_ids[id]) != 0;
}

static int core_keyboard_state(unsigned keycode, void *opaque) {
    (void) opaque;
    return input_state_cb(0, RETRO_DEVICE_KEYBOARD, 0, keycode) != 0;
}

/* Sized for the largest option: MIDP holds this pointer for the whole run, so it
 * must not move when the geometry changes. */
static uint16_t frame[FRAME_MAX_W * FRAME_MAX_H];
/*
 * Counted in present(), which only MIDP calls.
 *
 * frame_dirty cannot be used for "has the MIDlet drawn yet": the loading screen sets it
 * too, so the first RUNNING frame already looks dirty and the boot time comes out as one
 * frame. Distinguishing "we drew" from "the VM drew" needs its own counter.
 */
static unsigned long midlet_frames;
/* Cleared on every load; see the geometry block in retro_run. */
static int geometry_asserted;
static int      frame_dirty;

/*
 * The load sequence, as a state machine driven from retro_run.
 *
 * MIDP cannot run a suite it has not installed, and installing is itself a MIDlet that
 * has to run to completion before the real one can start. The obvious place to do that is
 * retro_load_game -- and it is the wrong one. RetroArch calls retro_load_game
 * synchronously, with no frames and no input in between, so an install that takes twenty
 * seconds is twenty seconds in which the frontend is indistinguishable from hung. On a
 * Vita, where the only channel back is someone looking at the screen, that is
 * indistinguishable from a crash.
 *
 * Slave mode makes the alternative easy: the VM already runs one slice per call, so the
 * installer can be driven from retro_run exactly like the MIDlet is, and every frame in
 * between is a frame the frontend can show. retro_load_game returns immediately after
 * deciding what needs doing.
 */
typedef enum {
    STATE_IDLE = 0,     /* no content loaded */
    STATE_INSTALL,      /* driving the installer session */
    STATE_START,        /* installer done; start the MIDlet on the next frame */
    STATE_RUNNING,      /* driving the MIDlet */
    STATE_EXITED,       /* the MIDlet finished */
    STATE_FAILED        /* it did not get that far; the screen says why */
} CoreState;

static CoreState state;
static const char *state_message;   /* shown on the loading screen */
/* A CoreState describes what the frontend should draw.  It does not by itself say
 * whether phoneME still owns a live VM, because INSTALL is also used before its first
 * retro_run and EXITED is entered only after the VM has already been finalized. */
static int vm_active;
static int vm_shutdown_requested;
static char loaded_content_path[MAX_PATH_LEN];
static int loaded_content_valid;
static int loaded_content_manager;
/*
 * A second and third line for the failure screen, and they are not decoration.
 *
 * retro_load_game used to return false when it could not find its data. RetroArch answers
 * that with "Failed to load content" and nothing else -- no frame from the core, so
 * nothing the core wanted to say ever reaches the screen. On a device that is the end of
 * the investigation: the only channel back is someone looking at the display.
 *
 * So the core now ALWAYS loads, and a failure becomes a screen that names what was
 * missing and the path it looked in. The frontend log says the same thing, but the log
 * needs to be switched on beforehand and the screen does not.
 */
static char state_detail[2][160];
static int      frames_in_state;    /* animation only -- see INSTALL_TIMEOUT_MS */
static long     state_started_ms;   /* wall clock, for anything that is a timeout */
static char     content_url[MAX_PATH_LEN];
static char     props_path[MAX_PATH_LEN];
static char     log_path[MAX_PATH_LEN];

/*
 * Startup timing and memory, measured by the core itself.
 *
 * Not by a harness: the numbers that decide whether this is usable are the ones from the
 * device, and the device has no harness. Frames are the clock because retro_run is called
 * at a known rate and nothing else here is; wall clock is recorded too, because a
 * frontend that cannot keep up makes those two disagree and the disagreement is itself
 * worth seeing.
 */
static int    load_frame;           /* frame on which the MIDlet first drew */
static int    mem_settled_logged;
static long   load_start_ms;
static size_t mem_at_load;

/*
 * Milliseconds, monotonic.
 *
 * Frames are the wrong clock for this. MIDP in slave mode runs until nothing is runnable
 * and only then returns, so the FIRST call to javanotify_vm_timeslice can execute the
 * entire startup -- the boot then measures as one frame however long it took. Seconds are
 * too coarse the other way: on a desktop the whole thing is under one.
 */
static long now_ms(void) {
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (long) (ts.tv_sec * 1000 + ts.tv_nsec / 1000000);
}

/* An install that never finishes must not hang the frontend forever. 60 seconds at 60 Hz;
 * a real install of a small jar takes a second or two on this hardware. */
/*
 * How long the installer gets, IN MILLISECONDS RATHER THAN FRAMES.
 *
 * It was 3600 frames, written as (60 * 60) to mean "sixty seconds at sixty hertz". That
 * assumption is the frontend's to make, not ours: a RetroArch built without a video
 * driver runs the loop uncapped, and this one measured 11,363 Hz -- so the budget expired
 * in 317ms, about 190x early, and the install was abandoned before it had done anything.
 *
 * The symptom was "install did not finish" on a machine fast enough to do it in a
 * fraction of the intended time, which reads as a broken installer rather than a stopwatch
 * that runs at the wrong speed.
 *
 * FRAMES ARE NOT TIME. They are only time when something is pacing them, and nothing here
 * has any say in whether that is true.
 */
#define INSTALL_TIMEOUT_MS 60000

/*
 * The core's own messages go to the frontend AND to the port's log file.
 *
 * Both, not either. The frontend's log has to be switched on before the run that fails,
 * which is the run nobody knew was going to fail; the file is always there. And having
 * them in ONE file with everything MIDP printed is what makes an exception readable --
 * "installing", then the VM's output, then the stack trace, in the order they happened.
 */
static void core_log(enum retro_log_level level, const char *fmt, ...) {
    char buf[512];
    va_list ap;

    va_start(ap, fmt);
    vsnprintf(buf, sizeof(buf), fmt, ap);
    va_end(ap);

    if (log_cb) {
        log_cb(level, "%s", buf);
    } else {
        fputs(buf, stderr);
    }
    if (vkvm_log_have_file()) {
        vkvm_log_printf("%s", buf);
    }
}

/*
 * Report a file's size, or -1.
 *
 * Used to tell "the jar could not be copied" from "the jar is not a jar". MIDP copies the
 * content into its own storage and then reads the copy back, so a failure to read it is
 * reported as CORRUPT_JAR whichever of the two went wrong -- and on a device those two
 * need completely different fixes.
 */
/*
 * Bytes currently handed out by malloc.
 *
 * newlib's mallinfo, which both this desktop and VitaSDK provide. It counts the C heap,
 * which is where MIDP's pool and the VM's Java heap both come from, so it is the number
 * that says whether a given pool/heap setting actually fits. It does NOT count static
 * data or the romized image -- those are in the binary, and on an embedded target in
 * flash rather than RAM.
 */
static size_t heap_used(void) {
#if defined(_WIN32)
    /*
     * The Windows CRT has no mallinfo and no cheap stand-in: HeapWalk reports individual
     * blocks and needs the heap locked, which is the wrong shape and the wrong cost for a
     * number read once a frame. This figure is diagnostic -- it reaches the on-screen
     * status line and the log, nothing branches on it -- so Windows reports zero rather
     * than carrying a second implementation that would have to be kept honest.
     */
    return 0;
#else
    struct mallinfo mi = mallinfo();
    /*
     * uordblks AND hblkhd.
     *
     * uordblks counts only what came out of the brk arena. A large allocation -- MIDP's
     * pool and the VM's Java heap are megabytes -- is served by mmap instead and appears
     * in hblkhd, so uordblks alone reported 86 KB for a process holding six megabytes.
     * On a target whose malloc has no mmap path hblkhd is zero and the sum is still
     * right.
     */
    return (size_t) mi.uordblks + (size_t) mi.hblkhd;
#endif
}

static long file_size(const char *path) {
    struct stat st;
    return (stat(path, &st) == 0) ? (long) st.st_size : -1L;
}

/* Core options are read where they are needed and declared here because the loader and
 * the session starter both want them. */
static int opt_mb(const char *key, int fallback);
static void opt_screen(int *w, int *h);
static int  opt_dot_by_dot(void);
static int  opt_keypad(void);
static int  opt_kb(const char *key, int fallback_kb);

/* --------------------------------------------------------------------------- video */

/*
 * MIDP's frame, on its way to the frontend.
 *
 * MIDP renders RGB565 and libretro's RETRO_PIXEL_FORMAT_RGB565 is the same layout, so
 * this is a copy and not a conversion. It is still a copy rather than handing the
 * frontend MIDP's own buffer: MIDP keeps drawing into that buffer between our frames, and
 * a frontend that reads it asynchronously would show a half-drawn screen.
 *
 * yStart/yEnd are ignored on purpose. MIDP flushes only the dirty rectangle, but libretro
 * has no partial update -- every retro_run submits a whole frame -- so the rest of the
 * screen has to come from somewhere, and the cheapest correct answer is to keep a
 * complete copy here.
 */
static void present(const javacall_pixel *pixels, int width, int height,
                    int yStart, int yEnd, void *user) {
    (void) yStart;
    (void) yEnd;
    (void) user;

    if (pixels == NULL || width != screen_w || height != screen_h) {
        return;
    }
    /* Row by row, into the middle of a wider frame. The padding is left as it was --
     * cleared once when the frame size was chosen -- so it costs nothing per frame. */
    {
        int y;
        for (y = 0; y < height; y++) {
            memcpy(frame + (size_t) (frame_y + y) * frame_w + frame_x,
                   pixels + (size_t) y * width,
                   (size_t) width * sizeof(javacall_pixel));
        }
    }
    frame_dirty = 1;
    midlet_frames++;
}

/* --------------------------------------------------------------------------- input */

/*
 * The input adapter keeps the map and source state in libretro_input.c. The descriptors
 * below advertise the gamepad subset of that map. START and SELECT remain unmapped;
 * the adapter also suppresses L/R while the complete Vita menu chord is held.
 */
static void poll_input(void) {
    if (input_poll_cb && input_state_cb) {
        vkvm_input_poll(&core_input, core_input_poll, core_input_state, NULL);
        if (!keyboard_callback_available) {
            vkvm_input_poll_keyboard(&core_input, core_keyboard_state, NULL);
        }
        keypad_poll(input_state_cb, frame_w, frame_h);
    }
}

static void set_input_descriptors(void) {
    static const struct retro_input_descriptor desc[] = {
        { 0, RETRO_DEVICE_JOYPAD, 0, RETRO_DEVICE_ID_JOYPAD_UP, "Up" },
        { 0, RETRO_DEVICE_JOYPAD, 0, RETRO_DEVICE_ID_JOYPAD_DOWN, "Down" },
        { 0, RETRO_DEVICE_JOYPAD, 0, RETRO_DEVICE_ID_JOYPAD_LEFT, "Left" },
        { 0, RETRO_DEVICE_JOYPAD, 0, RETRO_DEVICE_ID_JOYPAD_RIGHT, "Right" },
        { 0, RETRO_DEVICE_JOYPAD, 0, RETRO_DEVICE_ID_JOYPAD_B, "Select" },
        { 0, RETRO_DEVICE_JOYPAD, 0, RETRO_DEVICE_ID_JOYPAD_A, "9" },
        { 0, RETRO_DEVICE_JOYPAD, 0, RETRO_DEVICE_ID_JOYPAD_X, "3" },
        { 0, RETRO_DEVICE_JOYPAD, 0, RETRO_DEVICE_ID_JOYPAD_Y, "1" },
        { 0, RETRO_DEVICE_JOYPAD, 0, RETRO_DEVICE_ID_JOYPAD_L, "Left soft key" },
        { 0, RETRO_DEVICE_JOYPAD, 0, RETRO_DEVICE_ID_JOYPAD_R, "Right soft key" },
        { 0, RETRO_DEVICE_JOYPAD, 0, RETRO_DEVICE_ID_JOYPAD_L2, "7" },
        { 0, RETRO_DEVICE_JOYPAD, 0, RETRO_DEVICE_ID_JOYPAD_R2, "0" },
        { 0, RETRO_DEVICE_JOYPAD, 0, RETRO_DEVICE_ID_JOYPAD_START, "Numeric modifier (hold)" },
        { 0, 0, 0, 0, NULL }
    };

    if (env_cb) {
        env_cb(RETRO_ENVIRONMENT_SET_INPUT_DESCRIPTORS, (void *) desc);
    }
}

/* --------------------------------------------------------------------------- paths */

static void join(char *out, size_t cap, const char *a, const char *b) {
    snprintf(out, cap, "%s/%s", a, b);
}

/*
 * mkdir takes a permission mode everywhere this port has run so far and a single argument
 * on Windows, whose CRT has no POSIX mode bits to take. Wrapped once rather than
 * #ifdef'd at both call sites below -- they are the same call, in the loop and after it.
 *
 * The component split below stays '/'-only on purpose. A Windows save directory arrives
 * as C:\...\saves and is concatenated with '/' separators, and the CRT accepts either,
 * so the mixed path walks correctly without teaching this loop a second separator.
 */
#if defined(_WIN32)
#define vkvm_mkdir(path) mkdir(path)
#else
#define vkvm_mkdir(path) mkdir((path), 0777)
#endif

/*
 * mkdir -p, for the storage tree.
 *
 * Written out rather than shelled out: there is no shell on the targets this is heading
 * for, and the frontend's save directory may itself not exist yet on first run.
 */
static int make_dirs(const char *path) {
    char tmp[MAX_PATH_LEN];
    char *p;

    if (strlen(path) >= sizeof(tmp)) {
        return -1;
    }
    strcpy(tmp, path);

    /* Start at 1 so a leading '/' is not treated as an empty component to create. A
     * device prefix like "ux0:/" has no leading slash and is skipped by the same rule --
     * its first '/' comes after the colon. */
    for (p = tmp + 1; *p != '\0'; p++) {
        if (*p == '/') {
            *p = '\0';
            vkvm_mkdir(tmp);    /* already-exists is fine and is the common case */
            *p = '/';
        }
    }
    vkvm_mkdir(tmp);
    return 0;
}

/* --------------------------------------------------------------- running the VM */

/*
 * Run one VM session to completion, here and now.
 *
 * Used for installing: the installer is itself a MIDlet, it finishes, and only then can
 * the real one start. Blocking retro_load_game for a few seconds is the right trade --
 * frontends expect loading to take time, and the alternative is a core that returns
 * before its content exists.
 */
/*
 * Load the property file, by explicit path.
 *
 * Called before EVERY session, not once.
 *
 * javacall_initialize_configurations() looks for jwc_properties.ini in the CURRENT
 * DIRECTORY, which for a core is wherever the frontend was started -- so a core can only
 * use the _from_file form. And the VM's shutdown calls javacall_finalize_configurations(),
 * which throws the database away: after the install session ends, the properties are gone
 * and the next session dies with "Missing MAIN_MEMORY_CHUNK_SIZE property. System will
 * exit!", which names a property rather than the fact that nothing was loaded at all.
 */
static int load_properties(const char *path) {
    /*
     * The pool is a frontend setting rather than something edited inside the core's data
     * directory, because it is a property of the machine rather than of the content.
     *
     * The catch, which is why the path handed in is a WRITABLE COPY: javacall_set_property
     * marks the database dirty, and javacall_finalize_configurations then writes the whole
     * thing back over the file it came from. On a device that file is inside the vpk,
     * reached through app0:, which is read only -- so every session used to end with
     * "javacall_configdb_dump_ini(): ERROR - Can't open the dump file!" in the log.
     * Harmless, but it is noise in the one file someone reads when something is wrong.
     */
    int ok = vkvm_ams_load_properties(path, opt_kb("micromidp_pool", 4096));

    if (ok) {
        core_log(RETRO_LOG_INFO, "[micromidp] pool %d KB, heap %d MB\n",
                 opt_kb("micromidp_pool", 4096),
                 opt_kb("micromidp_heap", 2048) / 1024);
    } else {
        core_log(RETRO_LOG_ERROR,
                 "[micromidp] could not read %s -- is the core's lib/ installed in the "
                 "system directory?\n", path);
    }
    return ok;
}

/*
 * Start a session. Does not wait for it: the caller drives the slices.
 *
 * The property database has to be loaded first, EVERY time -- the VM's shutdown calls
 * javacall_finalize_configurations() and throws it away, so the session after an install
 * starts with nothing and dies reporting "Missing MAIN_MEMORY_CHUNK_SIZE property",
 * which names one property rather than saying that none were read.
 */
static int start_session(int argc, char **argv) {
    if (!load_properties(props_path)) {
        return 0;
    }
#if defined(_WIN32) || defined(__linux__)
    vkvm_ams_init_pc_vm();
#else
    JVM_Initialize();
#endif
    javanotify_start_java_with_arbitrary_args(argc, argv);
    vm_active = 1;
    vm_shutdown_requested = 0;
    return 1;
}

/*
 * Stop the current slave-mode VM from the libretro thread.
 *
 * JVM_Stop() cannot be called here: its stack transfer is valid only while the VM is
 * executing native code.  javanotify_shutdown() is the platform API for this context; it
 * queues the END event and wakes the VM, so a normal time slice can perform JVM_CleanUp
 * and midpFinalize before another session is started.
 */
#define VM_SHUTDOWN_MAX_SLICES 120

static int stop_vm_session(void) {
    int i;

    if (!vm_active) {
        return 1;
    }

    /* The event queue may be finalized by the next slice.  Do not emit releases into it. */
    vkvm_input_set_active(&core_input, 0);
    if (!vm_shutdown_requested) {
        javanotify_shutdown();
        vm_shutdown_requested = 1;
    }

    for (i = 0; i < VM_SHUTDOWN_MAX_SLICES; i++) {
        vkvm_timers_poll();
        vkvm_media_poll();
        vkvm_net_poll();
        if (javanotify_vm_timeslice() == -2) {
            vm_active = 0;
            vm_shutdown_requested = 0;
            vkvm_log_set_watch(NULL);
            core_log(RETRO_LOG_INFO, "[micromidp] VM stopped after %d slices\n", i + 1);
            return 1;
        }
    }

    core_log(RETRO_LOG_ERROR,
             "[micromidp] VM shutdown did not finish after %d slices\n",
             VM_SHUTDOWN_MAX_SLICES);
    /* A later unload/load attempt may retry the platform event if the queue was
     * temporarily unavailable.  Keep vm_active set so it cannot be mistaken for a
     * finalized VM in the meantime. */
    vm_shutdown_requested = 0;
    return 0;
}

/*
 * The VM's heap argument, shared by both sessions.
 *
 * The installer is a MIDlet too and runs in its own VM, so it needs the same heap as the
 * one that follows. Giving it only to the second session leaves the installer asking for
 * the VM's built-in default, which does not fit in a pool the user has made smaller --
 * and the failure is "Could not allocate VM heap" during INSTALLING, which reads as the
 * heap option being wrong when it was never applied.
 *
 * Static because the VM keeps the pointer past the call.
 */
static char *heap_arg(void) {
    return vkvm_ams_heap_arg(opt_kb("micromidp_heap", 2048));
}

/*
 * The suite store is shared by everything this core runs, and an index maps content back
 * to what was installed from it.
 *
 * It used to be one store per content file, which made "installed" a per-file idea and
 * let the launch be "-ordinal 1" -- there was only ever one suite in there. That is tidy
 * and it is also why there was nothing for a manager to manage: a list of installed
 * applications only means something if they are in the same place. A device has one store.
 *
 * Two things follow. The launch has to name the suite rather than take the only one, so
 * the ID is recorded here when the installer reports it. And the record can go stale --
 * the manager can remove a suite this file still has an entry for -- so a session that
 * exits without drawing anything drops its entry and installs again. That recovery is the
 * reason it is safe to keep a cache of something another program can delete.
 */
static char index_path[MAX_PATH_LEN];
static char content_key[sizeof("v3:0123456789abcdef")];
static char suite_id[24];       /* empty = not known, install first */
static int  manager_mode;
static char manager_jad[MAX_PATH_LEN];

static uint64_t hash_bytes(uint64_t hash, const unsigned char *bytes, size_t length) {
    size_t i;

    for (i = 0; i < length; i++) {
        hash = (hash ^ bytes[i]) * UINT64_C(1099511628211);
    }
    return hash;
}

/* Self-contained JAR and KJX files keep the same key when moved. A standalone JAD
 * can resolve its JAR relative to its location, so its key still includes the path. */
static int identify_content(void) {
    unsigned char buffer[4096];
    const char *path = content_url + strlen("file:///");
    const char *extension = strrchr(path, '.');
    const char *kind = NULL;
    uint64_t hash = UINT64_C(14695981039346656037);
    FILE *file = fopen(path, "rb");
    size_t count;
    int ok;

    if (file == NULL) {
        return 0;
    }
    if (extension != NULL) {
        if (strcasecmp(extension, ".jar") == 0) {
            kind = "jar";
        } else if (strcasecmp(extension, ".kjx") == 0) {
            kind = "kjx";
        }
    }
    if (kind != NULL) {
        hash = hash_bytes(hash, (const unsigned char *) kind, strlen(kind) + 1);
    } else {
        hash = hash_bytes(hash, (const unsigned char *) path, strlen(path) + 1);
    }
    while ((count = fread(buffer, 1, sizeof(buffer), file)) != 0) {
        hash = hash_bytes(hash, buffer, count);
    }
    ok = !ferror(file);
    fclose(file);
    if (ok) {
        snprintf(content_key, sizeof(content_key), "v%d:%016" PRIx64,
                 kind != NULL ? 3 : 2, hash);
    }
    return ok;
}

static int index_lookup(const char *key, char *id, size_t idlen) {
    FILE *f = fopen(index_path, "r");
    char  line[256];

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

static void index_write(const char *key, const char *id) {
    /* Reinstalling a suite with the same MIDlet-Vendor and MIDlet-Name overwrites
     * its archive in place. Keep only the key for the content now stored at its ID. */
    char  tmp[MAX_PATH_LEN];
    FILE *in, *out;
    char  line[256];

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
                strcmp(got_key, key) != 0 && (id == NULL || strcmp(got_id, id) != 0)) {
                fprintf(out, "%s %s\n", got_id, got_key);
            }
        }
        fclose(in);
    }
    if (id != NULL) {
        fprintf(out, "%s %s\n", id, key);
    }
    fclose(out);
    remove(index_path);
    rename(tmp, index_path);
}

/*
 * Read the installer's own output for the ID it just assigned.
 *
 * Nothing returns it. See vkvm_log_set_watch.
 */
static void watch_installer(const char *text) {
    /*
     * Assembled into lines first, because the text does not arrive in them.
     *
     * MIDP's System.out reaches javacall_print_chars in whatever pieces the PrintStream
     * hands over -- in practice a character at a time -- so a search for a phrase in each
     * piece finds nothing and finds it silently. The buffer is flushed on the newline and
     * whenever it fills, so a very long line cannot run past the end of it.
     */
    static char line[192];
    static size_t used;
    size_t i;

    /*
     * One answer, then stop looking.
     *
     * Without this the match repeats -- the buffer keeps being refilled from a stream that
     * does not stop -- and each repeat logs a line, which floods the frontend's log
     * callback badly enough that the install does not finish inside its frame budget. The
     * symptom was an install that simply never completed, which points at the installer.
     */
    if (text == NULL || suite_id[0] != '\0') {
        return;
    }
    for (i = 0; text[i] != '\0'; i++) {
        char c = text[i];

        if (c != '\n' && c != '\r' && used < sizeof(line) - 1) {
            line[used++] = c;
            continue;
        }
        line[used] = 0;
        if (used > 0) {
            const char *at = strstr(line, "installed, ID:");

            if (at != NULL) {
                at += strlen("installed, ID:");
                while (*at == ' ') {
                    at++;
                }
                if (*at >= '1' && *at <= '9') {
                    size_t n = 0;
                    while (at[n] >= '0' && at[n] <= '9' && n < sizeof(suite_id) - 1) {
                        suite_id[n] = at[n];
                        n++;
                    }
                    suite_id[n] = 0;
                    used = 0;
                    core_log(RETRO_LOG_INFO, strstr(line, "already installed, ID:") != NULL ?
                             "[micromidp] reusing installed suite %s\n" :
                             "[micromidp] installed as suite %s\n",
                             suite_id);
                    return;
                }
            }
        }
        used = 0;
    }
}

/*
 * Seed the store with MIDP's own resources, once.
 *
 * The application manager loads its icons through getImageFromInternalStorage, which reads
 * from the SUITE STORE rather than from lib/ -- the directory phoneME's own build calls
 * appdb. Without them the manager throws a NullPointerException out of a static
 * initialiser before it has a screen, and the only thing on the display is MIDP saying
 * "This application does not use the screen and runs in the background", which describes
 * the symptom and not the cause.
 *
 * Copied rather than read in place because the store has to be writable anyway and this
 * keeps every path MIDP takes inside one directory. Existing files are left alone: they
 * may be a suite the user installed, and one of them, _suites.dat, IS the store.
 */
static void seed_storage(const char *from, const char *to) {
    vkvm_ams_seed_manager(from, to);
}

static void start_install(void) {
    char *argv[VKVM_AMS_MAX_ARGV];
    int   argc = vkvm_ams_argv_install(argv, opt_kb("micromidp_heap", 2048), content_url);

    argv[argc++] = (char *) "reuse";
    core_log(RETRO_LOG_INFO, "[micromidp] checking or installing %s\n", content_url);
    if (start_session(argc, argv)) {
        state = STATE_INSTALL;
        state_message = "INSTALLING";
    } else {
        state = STATE_FAILED;
        state_message = "NO PROPERTIES";
    }
}

static void start_midlet(void) {
    char *argv[VKVM_AMS_MAX_ARGV];
    int   heap_kb = opt_kb("micromidp_heap", 2048);
    int   argc;

    if (manager_mode) {
        /*
         * No content: run MIDP's own application manager, which is built into this VM and
         * already does everything that was going to be written -- list what is installed,
         * launch it, show its details, remove it.
         */
        argc = vkvm_ams_argv_manager(argv, heap_kb, manager_jad);
    } else {
        /* suite_id empty means nothing was recorded, and vkvm_ams_argv_suite then takes
         * the only suite in the store -- right exactly when there is one, which is the
         * state a store that has just been created is in. */
        argc = vkvm_ams_argv_suite(argv, heap_kb, suite_id);
    }

    load_frame    = 0;
    midlet_frames = 0;
    load_start_ms = now_ms();
    mem_at_load   = heap_used();

    if (start_session(argc, argv)) {
        state = STATE_RUNNING;
        state_message = "STARTING";
        vkvm_input_set_active(&core_input, 1);
    } else {
        state = STATE_FAILED;
        state_message = "NO PROPERTIES";
    }
    core_log(RETRO_LOG_INFO, "[micromidp] started %s\n",
             manager_mode ? "the application manager"
                          : (suite_id[0] ? suite_id : "the only suite"));
}

/*
 * Fail visibly.
 *
 * Sets the screen up and returns true from retro_load_game regardless, so that retro_run
 * gets called and the message is actually displayed. See state_detail.
 */
static void fail(const char *what, const char *detail1, const char *detail2) {
    state = STATE_FAILED;
    state_message = what;
    snprintf(state_detail[0], sizeof(state_detail[0]), "%s", detail1 ? detail1 : "");
    snprintf(state_detail[1], sizeof(state_detail[1]), "%s", detail2 ? detail2 : "");
    frames_in_state = 0;
    state_started_ms = now_ms();
    core_log(RETRO_LOG_ERROR, "[micromidp] %s: %s %s\n", what,
             detail1 ? detail1 : "", detail2 ? detail2 : "");
}

/* ------------------------------------------------------------------ loading screen */

/*
 * What the frontend shows while the VM is not yet drawing.
 *
 * Two requirements, both learned on hardware rather than reasoned out:
 *
 *   it must say what it is doing   "installing" and "failed" look identical otherwise,
 *                                  and the person holding the device cannot read a log.
 *
 *   it must MOVE                   a still screen is how both "working" and "hung" look.
 *                                  Without something animated there is no way to tell
 *                                  them apart from a photograph, and this project has had
 *                                  a report of exactly that ambiguity.
 *
 * The text needs a glyph source -- the system font on a Vita, whatever unifont.hex was
 * staged on a desktop. When there is none the bar alone still answers the second
 * question, so the screen degrades to "something is happening" rather than to nothing.
 */
static void draw_loading_screen(void) {
    const uint16_t bg     = 0x0841;  /* near-black, distinct from a MIDlet's own black */
    const uint16_t fg     = 0xFFFF;
    const uint16_t accent = 0xFD20;  /* orange */
    int i, x;

    for (i = 0; i < frame_w * frame_h; i++) {
        frame[i] = bg;
    }

    vkvm_font_draw_ascii(frame, frame_w, frame_h, frame_x + 4, frame_y + 40, fg,
                         "micromidp / phoneME");
    if (state_message != NULL) {
        vkvm_font_draw_ascii(frame, frame_w, frame_h, frame_x + 4, frame_y + 64, accent,
                             state_message);
    }

    /*
     * The heartbeat: a block sweeping left to right.
     *
     * Deliberately not a percentage. MIDP's installer reports no progress, and a bar that
     * pretends to know how far along it is would be a lie that stops moving exactly when
     * knowing would matter.
     */
    x = frame_x + (frames_in_state * 2) % (screen_w - 12);
    for (i = 0; i < 12; i++) {
        int row;
        for (row = 0; row < 6; row++) {
            frame[(frame_y + 96 + row) * frame_w + x + i] = accent;
        }
    }

    if (state == STATE_FAILED || state == STATE_EXITED) {
        /* The path is usually longer than the screen. Wrapped rather than truncated: the
         * interesting part of a path is the end, and a line that stops at "ux0:/data/re"
         * says nothing. */
        int line, y = 116;
        for (line = 0; line < 2; line++) {
            const char *t = state_detail[line];
            int off = 0;
            while (*t != '\0' && off < 3) {
                char chunk[23];
                int n = 0;
                while (n < 22 && t[n] != '\0') {
                    chunk[n] = t[n];
                    n++;
                }
                chunk[n] = '\0';
                vkvm_font_draw_ascii(frame, frame_w, frame_h, frame_x + 2, frame_y + y, fg,
                                     chunk);
                y += 14;
                t += n;
                off++;
            }
        }
    }
    frame_dirty = 1;
}

/* ------------------------------------------------------------------ libretro API */

static void configure_video(void) {
    screen_w = 176;
    screen_h = 210;
    opt_screen(&screen_w, &screen_h);
    dot_by_dot = opt_dot_by_dot();
    keypad_on  = opt_keypad();
    compute_frame();
    vkvm_set_screen_size(screen_w, screen_h);
    memset(frame, 0, sizeof(frame));
    frame_dirty = 1;
    geometry_asserted = 0;
}

void retro_init(void) {
    configure_video();
    vkvm_set_present(present, NULL);
    vkvm_input_init(&core_input, emit_input_key, NULL);
}

void retro_deinit(void) {
    stop_vm_session();
    vkvm_input_set_active(&core_input, 0);
    vkvm_audio_synth_stop();
    state = STATE_IDLE;
    state_message = NULL;
    loaded_content_valid = 0;
    loaded_content_manager = 0;
    loaded_content_path[0] = '\0';
}

unsigned retro_api_version(void) {
    return RETRO_API_VERSION;
}

void retro_get_system_info(struct retro_system_info *info) {
    memset(info, 0, sizeof(*info));
    info->library_name     = CORE_NAME;
    info->library_version  = CORE_VERSION;
    info->valid_extensions = "jar|jad|kjx";
    /* The content is opened by path, not handed over as a buffer: MIDP installs from a
     * URL and reads the file itself. block_extract keeps the frontend from unpacking a
     * JAR or KJX. */
    info->need_fullpath    = true;
    info->block_extract    = true;
}

void retro_get_system_av_info(struct retro_system_av_info *info) {
    memset(info, 0, sizeof(*info));
    info->geometry.base_width   = frame_w;
    info->geometry.base_height  = frame_h;
    /* The maximum, not the current: a frontend allocates its texture from these and a
     * later SET_GEOMETRY cannot grow past them. */
    info->geometry.max_width    = FRAME_MAX_W;
    info->geometry.max_height   = FRAME_MAX_H;
    info->geometry.aspect_ratio = (float) frame_w / (float) frame_h;
    info->timing.fps            = 60.0;
    info->timing.sample_rate    = (double) VKVM_AUDIO_RATE;
}

/*
 * Core options.
 *
 * Two numbers, and they are not independent: MIDP allocates its native pool first, and
 * the Java heap comes OUT of that pool. A heap as large as the pool cannot be satisfied
 * and the VM says "Could not allocate VM heap, try smaller HeapCapacity" -- which names
 * the heap when the thing that is too small is the pool. Measured on this project:
 *
 *   pool 2 MB / heap 1 MB   works. About 2.6 MB of RAM once the read-only text, which
 *                           lives in flash on an embedded target, is taken out
 *   pool 4 MB / heap 2 MB   3.8 MB
 *   pool 8 MB / heap 4 MB   5.8 MB
 *   pool 4 MB / heap 4 MB   fails
 *
 * The defaults are the middle row: enough for a real MIDlet, and not the 8 MB the stock
 * jwc_properties.ini asks for.
 */
static const struct retro_variable CORE_OPTIONS[] = {
    { "micromidp_heap",
      "Java heap; 2 MB|4 MB|1 MB|768 KB|512 KB|8 MB" },
    { "micromidp_font",
      "Text font; system|Japanese-compact|Japanese-standard|Japanese-roomy|Unifont (8x16, fixed pitch)|MIDP built-in (Latin only)" },
    { "micromidp_screen",
      "Screen size (applies on load); 176x210|128x128|128x160|176x220|240x320|240x260|320x240" },
    { "micromidp_fontsize",
      "System font size; 16 px|14 px|12 px|20 px" },
    { "micromidp_scale",
      "Scaling (applies on load); Fit screen|Dot by dot (1:1)" },
    { "micromidp_keypad",
      "On-screen keypad (touch, applies on load); disabled|enabled" },
    { "micromidp_pool",
      "MIDP memory pool (must exceed the heap); 4 MB|8 MB|3 MB|2 MB|1536 KB|1280 KB|16 MB" },
    { NULL, NULL }
};

/*
 * The screen option, parsed as WxH.
 *
 * Clamped to the buffer rather than trusted: the value comes from a text file the user
 * can edit, and a geometry larger than the buffer is a write past the end of it on the
 * first frame -- which would appear as damage somewhere else entirely.
 */
static void opt_screen(int *w, int *h) {
    struct retro_variable v;
    int pw = 0, ph = 0;

    v.key   = "micromidp_screen";
    v.value = NULL;
    if (env_cb && env_cb(RETRO_ENVIRONMENT_GET_VARIABLE, &v) && v.value != NULL &&
        sscanf(v.value, "%dx%d", &pw, &ph) == 2 &&
        pw > 0 && ph > 0 && pw <= SCREEN_MAX_W && ph <= SCREEN_MAX_H) {
        *w = pw;
        *h = ph;
    }
}

/* 1:1 asked for? Anything but the exact "Dot by dot" value means fit, including a
 * missing frontend -- fitting is the mode you want unless you are diagnosing. */
static int opt_dot_by_dot(void) {
    struct retro_variable v;

    v.key   = "micromidp_scale";
    v.value = NULL;
    if (env_cb && env_cb(RETRO_ENVIRONMENT_GET_VARIABLE, &v) && v.value != NULL) {
        return strncmp(v.value, "Dot by dot", 10) == 0;
    }
    return 0;
}

/* Anything but the exact "enabled" is off, including a missing frontend. */
static int opt_keypad(void) {
    struct retro_variable v;

    v.key   = "micromidp_keypad";
    v.value = NULL;
    if (env_cb && env_cb(RETRO_ENVIRONMENT_GET_VARIABLE, &v) && v.value != NULL) {
        return strcmp(v.value, "enabled") == 0;
    }
    return 0;
}

/*
 * The system font's nominal size.
 *
 * Offered because 16 is not obviously the right answer. Sun's MIDP font, which is what
 * MIDlets of the period were laid out against, is 9 wide and 14 tall with fixed advances;
 * the Vita's system font at 16 needs an 18-row line and gives a capital M a 14-pixel
 * advance. 14 brings the line back to roughly what MIDP expects; 12 is smaller than it and
 * fits more on a 240x320 screen than the handset did.
 */
static int opt_font_px(void) {
    struct retro_variable v;
    int px = 0;

    v.key   = "micromidp_fontsize";
    v.value = NULL;
    if (env_cb && env_cb(RETRO_ENVIRONMENT_GET_VARIABLE, &v) && v.value != NULL &&
        sscanf(v.value, "%d", &px) == 1 && px >= 8 && px <= 24) {
        return px;
    }
    return 16;
}

/*
 * A size option, in KB, written as "2 MB" or "768 KB".
 *
 * Whole megabytes were enough while every target had memory to spare. They are not enough
 * for a board with 2MB of PSRAM, where the difference between a pool that fits and one
 * that does not is a quarter of a megabyte -- and where the allocator's response to asking
 * for too much is to halve the request silently, so the failure appears as a heap size
 * nobody chose.
 */
static int opt_kb(const char *key, int fallback_kb) {
    struct retro_variable v;
    int  n = 0;
    char unit[8];

    v.key   = key;
    v.value = NULL;
    if (env_cb && env_cb(RETRO_ENVIRONMENT_GET_VARIABLE, &v) && v.value != NULL) {
        unit[0] = '\0';
        if (sscanf(v.value, "%d %7s", &n, unit) >= 1 && n > 0) {
            if (unit[0] == 'K' || unit[0] == 'k') {
                return n;
            }
            return n * 1024;        /* MB, and the bare form means MB too */
        }
    }
    return fallback_kb;
}

static int opt_mb(const char *key, int fallback) {
    struct retro_variable v;
    int mb = 0;

    v.key   = key;
    v.value = NULL;
    if (env_cb && env_cb(RETRO_ENVIRONMENT_GET_VARIABLE, &v) && v.value != NULL) {
        if (sscanf(v.value, "%d", &mb) == 1 && mb > 0) {
            return mb;
        }
    }
    return fallback;
}

void retro_set_environment(retro_environment_t cb) {
    bool supports_no_game = true;
    struct retro_keyboard_callback keyboard;

    env_cb = cb;
    cb(RETRO_ENVIRONMENT_SET_VARIABLES, (void *) CORE_OPTIONS);
    cb(RETRO_ENVIRONMENT_SET_SUPPORT_NO_GAME, &supports_no_game);
    keyboard.callback = keyboard_event;
    keyboard_callback_available = cb(RETRO_ENVIRONMENT_SET_KEYBOARD_CALLBACK, &keyboard) ? 1 : 0;
}

void retro_set_video_refresh(retro_video_refresh_t cb)      { video_cb = cb; }
void retro_set_audio_sample(retro_audio_sample_t cb)        { audio_cb = cb; }
void retro_set_audio_sample_batch(retro_audio_sample_batch_t cb) { audio_batch_cb = cb; }
void retro_set_input_poll(retro_input_poll_t cb)            { input_poll_cb = cb; }
void retro_set_input_state(retro_input_state_t cb)          { input_state_cb = cb; }

bool retro_load_game(const struct retro_game_info *info) {
    struct retro_log_callback logging;
    enum retro_pixel_format fmt = RETRO_PIXEL_FORMAT_RGB565;
    const char *system_dir = NULL;
    const char *save_dir   = NULL;
    char storage[MAX_PATH_LEN];
    char config[MAX_PATH_LEN];

    /* A frontend normally unloads first, but loading a second path directly is legal
     * enough that it must not leave the first VM running underneath the new one. */
    if (!stop_vm_session()) {
        core_log(RETRO_LOG_ERROR,
                 "[micromidp] refusing to load content while the previous VM is alive\n");
        return false;
    }
    state = STATE_IDLE;
    state_message = NULL;
    vkvm_input_set_active(&core_input, 0);
    vkvm_audio_synth_stop();
    configure_video();

    loaded_content_valid = 1;
    loaded_content_manager = (info == NULL || info->path == NULL);
    if (loaded_content_manager) {
        loaded_content_path[0] = '\0';
    } else {
        snprintf(loaded_content_path, sizeof(loaded_content_path), "%s", info->path);
    }

    if (env_cb && env_cb(RETRO_ENVIRONMENT_GET_LOG_INTERFACE, &logging)) {
        log_cb = logging.log;
    }

    /* RGB565 is not a preference: MIDP renders nothing else, and a frontend that refuses
     * it would need a conversion this core has no reason to carry. */
    if (env_cb && !env_cb(RETRO_ENVIRONMENT_SET_PIXEL_FORMAT, &fmt)) {
        fail("NO RGB565", "frontend refused the pixel format", NULL);
        draw_loading_screen();
        return true;
    }
    set_input_descriptors();

    /*
     * No content is a mode, not a failure.
     *
     * SET_SUPPORT_NO_GAME was already declared, so a frontend can start this core with
     * nothing selected; it just had nothing to do afterwards. Now it runs the application
     * manager, which is where the list of what is installed lives.
     */
    manager_mode = (info == NULL || info->path == NULL);

    if (env_cb) {
        env_cb(RETRO_ENVIRONMENT_GET_SYSTEM_DIRECTORY, &system_dir);
        env_cb(RETRO_ENVIRONMENT_GET_SAVE_DIRECTORY, &save_dir);
    }
    if (system_dir == NULL) {
        system_dir = ".";
    }
    if (save_dir == NULL) {
        save_dir = system_dir;      /* better than failing; some frontends set neither */
    }

    /*
     * The log, opened before anything else can fail.
     *
     * In the frontend's system directory, which is writable and is where a user already
     * looks for a core's files. Deliberately NOT in the save directory: that is per
     * content, and the log wanted after a failure is usually the one from the content
     * that would not load.
     */
    {
        join(log_path, sizeof(log_path), system_dir, "micromidp.log");
        vkvm_log_set_file(log_path);
        core_log(RETRO_LOG_INFO, "[micromidp] log %s\n", log_path);
    }

    /*
     * Read-only: the skin images and the property file, shipped with the core.
     *
     * The frontend's system directory first, which is where a core's data belongs and
     * where a manual installation would put it. Then app0:, because on a Vita the vpk IS
     * the installation -- app0: is the read-only mount of the running application, and a
     * single-core vpk that carried its own data would otherwise still need the user to
     * copy files into ux0:data/retroarch/system by hand before it would start.
     *
     * app0: is checked by looking for the property file rather than the directory: a
     * directory can exist and be empty, and the failure that produces is
     * "Missing MAIN_MEMORY_CHUNK_SIZE" three steps later.
     */
    join(config, sizeof(config), system_dir, "micromidp/lib");
    {
        char probe[MAX_PATH_LEN];
        FILE *pf;

        join(probe, sizeof(probe), config, "jwc_properties.ini");
        pf = fopen(probe, "rb");
        if (pf != NULL) {
            fclose(pf);
        } else {
            /*
             * Two spellings of app0:.
             *
             * The Vita accepts both "app0:/x" and "app0:x" and different parts of the
             * system produce different ones -- RetroArch's own defaults use
             * "ux0:/data/retroarch/" with the slash, while much Vita code writes
             * "ux0:data/...". Trying both here costs one fopen and removes a whole class
             * of "the file is right there and it still cannot find it".
             */
            static const char *candidates[] = {
                "app0:/micromidp/lib",
                "app0:micromidp/lib"
            };
            unsigned c;

            core_log(RETRO_LOG_INFO, "[micromidp] not in system dir: %s\n", probe);
            for (c = 0; c < sizeof(candidates) / sizeof(candidates[0]); c++) {
                join(probe, sizeof(probe), candidates[c], "jwc_properties.ini");
                pf = fopen(probe, "rb");
                core_log(RETRO_LOG_INFO, "[micromidp] trying %s -> %s\n",
                         probe, pf ? "found" : "no");
                if (pf != NULL) {
                    fclose(pf);
                    snprintf(config, sizeof(config), "%s", candidates[c]);
                    break;
                }
            }
        }
    }

    /* Writable, and shared by everything. See the note above index_path. */
    content_key[0] = '\0';
    snprintf(storage, sizeof(storage), "%s/micromidp/suites", save_dir);
    if (make_dirs(storage) != 0) {
        fail("BAD SAVE DIR", storage, NULL);
        draw_loading_screen();
        return true;
    }

    vkvm_set_config_root(config);
    vkvm_set_storage_root(storage);
    /* Logged unconditionally and early. When this core fails it is almost always because
     * a path is not where it expected, and these three lines answer that without needing
     * a second run. */
    /*
     * The content, its size, and its first four bytes.
     *
     * Show the container before installation so the log distinguishes a JAR from a KJX.
     */
    if (!manager_mode) {
        unsigned char magic[4] = { 0, 0, 0, 0 };
        FILE *cf = fopen(info->path, "rb");

        if (cf != NULL) {
            fread(magic, 1, sizeof(magic), cf);
            fclose(cf);
        }
        core_log(RETRO_LOG_INFO,
                 "[micromidp] content %s (%ld bytes, starts %02X %02X %02X %02X%s)\n",
                 info->path, file_size(info->path),
                 magic[0], magic[1], magic[2], magic[3],
                 (magic[0] == 'P' && magic[1] == 'K' && magic[2] == 3 && magic[3] == 4)
                     ? " = zip" : (memcmp(magic, "KJX", 3) == 0 ? " = KJX" : ""));
    }
    {
        FILE *jf;

        join(manager_jad, sizeof(manager_jad), config, "manager.jad");
        jf = fopen(manager_jad, "rb");
        if (jf != NULL) {
            fclose(jf);
        } else {
            manager_jad[0] = '\0';
        }
    }
    core_log(RETRO_LOG_INFO, "[micromidp] config  %s\n", config);
    core_log(RETRO_LOG_INFO, "[micromidp] storage %s\n", storage);

    {
        /* appdb sits beside lib, wherever lib turned out to be. */
        char appdb[MAX_PATH_LEN];
        size_t n = strlen(config);

        snprintf(appdb, sizeof(appdb), "%s", config);
        if (n >= 3 && strcmp(appdb + n - 3, "lib") == 0) {
            snprintf(appdb + n - 3, sizeof(appdb) - (n - 3), "appdb");
            seed_storage(appdb, storage);
        }
    }

    /*
     * Properties, by explicit path.
     *
     * javacall_initialize_configurations() looks for jwc_properties.ini in the CURRENT
     * DIRECTORY, which for a core is wherever the frontend happened to start. The
     * _from_file form takes a path, and is the only one a core can use.
     */
    /*
     * A writable copy of the property file. See load_properties() for why.
     */
    {
        char src[MAX_PATH_LEN];
        FILE *in, *out;

        join(src, sizeof(src), config, "jwc_properties.ini");
        join(props_path, sizeof(props_path), storage, "jwc_properties.ini");

        in = fopen(src, "rb");
        if (in != NULL) {
            out = fopen(props_path, "wb");
            if (out != NULL) {
                char   buf[4096];
                size_t n;
                while ((n = fread(buf, 1, sizeof(buf), in)) > 0) {
                    fwrite(buf, 1, n, out);
                }
                fclose(out);
            } else {
                /* Could not write the copy -- read the original instead. The write-back
                 * will fail and say so, which is worse than this but still runs. */
                snprintf(props_path, sizeof(props_path), "%s", src);
            }
            fclose(in);
        } else {
            snprintf(props_path, sizeof(props_path), "%s", src);
        }
    }
    if (!load_properties(props_path)) {
        fail("NO DATA", "not found:", props_path);
        draw_loading_screen();
        return true;
    }

    /*
     * The font, if one is installed alongside the core.
     *
     * Optional on purpose. With no unifont.hex present MIDP keeps its own bitmap font and
     * the core behaves exactly as it did before -- readable, Latin-only. Shipping the
     * 3.7 MB file with the core is a decision for whoever packages it; on the Vita this
     * is replaced by the system font through ScePvf and nothing is shipped at all.
     */
    {
        char fontpath[MAX_PATH_LEN];

        /*
         * The machine's own font first, then a file, then nothing.
         *
         * On a Vita the system font is the right answer -- wider coverage than anything
         * this core could ship, and nothing to bundle. Elsewhere there is none, and
         * unifont.hex is used if it was staged. With neither, MIDP keeps its own
         * 256-glyph font: readable English and no Japanese, which is a worse outcome but
         * a far better one than a font that renders half the characters as blanks.
         */
        struct retro_variable v;
        int want_system  = 1;
        int want_unifont = 0;
        const char *japanese_profile = NULL;

        /*
         * A way back to the font that is known to work.
         *
         * MIDP's own font is 256 glyphs and Latin only, but it is the one this port has
         * always been able to draw with. A system font that opens and then places its
         * glyphs somewhere invisible takes ALL of a MIDlet's text away with no error, and
         * without a switch the only way back is a new build. This is that switch.
         */
        v.key   = "micromidp_font";
        v.value = NULL;
        if (env_cb && env_cb(RETRO_ENVIRONMENT_GET_VARIABLE, &v) && v.value != NULL) {
            if (strncmp(v.value, "MIDP", 4) == 0) {
                want_system = 0;
            } else if (strncmp(v.value, "Unifont", 7) == 0) {
                want_system = 0;
                want_unifont = 1;
            } else if (strncmp(v.value, "Japanese-compact", 16) == 0) {
                want_system = 0;
                japanese_profile = "compact";
            } else if (strncmp(v.value, "Japanese-standard", 17) == 0) {
                want_system = 0;
                japanese_profile = "standard";
            } else if (strncmp(v.value, "Japanese-roomy", 14) == 0) {
                want_system = 0;
                japanese_profile = "roomy";
            }
        }

        join(fontpath, sizeof(fontpath), config, "unifont.hex");
        if (japanese_profile != NULL) {
            core_log(RETRO_LOG_INFO, "[micromidp] font: Japanese bitmap %s\n", japanese_profile);
            vkvm_font_install_bitmap(vkvm_font_japanese_default_pack(japanese_profile));
            if (!vkvm_font_load_japanese(japanese_profile)) {
                core_log(RETRO_LOG_ERROR,
                         "[micromidp] Japanese bitmap profile %s is not in this build\n",
                         japanese_profile);
            }
        } else if (want_unifont) {
            /*
             * The era's dimensions exactly: 8x16 half-width, 16x16 full-width, fixed pitch.
             * That is what the 16-dot fonts on those handsets were, so a MIDlet that places
             * text by hand lands where it was drawn to land. The system font is better
             * looking and proportional, which is the problem.
             */
            if (vkvm_font_load_unifont(fontpath)) {
                core_log(RETRO_LOG_INFO, "[micromidp] font: Unifont %s\n", fontpath);
            } else {
                core_log(RETRO_LOG_INFO,
                         "[micromidp] font: %s not found; using MIDP's built-in\n", fontpath);
            }
        } else if (!want_system) {
            core_log(RETRO_LOG_INFO,
                     "[micromidp] font: MIDP's built-in, by core option\n");
        } else if (vkvm_font_set_size(opt_font_px()), vkvm_font_load_system()) {
            core_log(RETRO_LOG_INFO, "[micromidp] font: the system font\n");
        } else if (vkvm_font_load_unifont(fontpath)) {
            core_log(RETRO_LOG_INFO, "[micromidp] font %s\n", fontpath);
        } else {
            core_log(RETRO_LOG_INFO,
                     "[micromidp] no system font and no %s; using MIDP's built-in font "
                     "(Latin only)\n", fontpath);
        }
    }

    /*
     * Decide what has to happen, then return. The work itself is done from retro_run.
     *
     * Three outcomes: run the manager, run a suite this core installed before, or install
     * first. The middle one is why the index exists -- reinstalling on every load would
     * work and would throw away the suite's RMS, which is the player's save data.
     */
    join(index_path, sizeof(index_path), storage, "micromidp-index.txt");
    suite_id[0] = '\0';

    if (manager_mode) {
        state = STATE_START;
        state_message = "MANAGER";
        core_log(RETRO_LOG_INFO, "[micromidp] no content: starting the application manager "
                                 "(suites in %s)\n", storage);
    } else {
        /*
         * Four slashes. FileInstaller.getUrlPath() strips "file:///" as eight characters,
         * so a three-slash URL loses the leading slash of the path and becomes relative.
         * Same shape as the device-prefix bugs on the other core.
         *
         * Absolute, always: the frontend may hand over a relative path -- the other core
         * in this project was caught by exactly that -- and MIDP resolves the URL against
         * nothing in particular. A device prefix like "ux0:/..." is already absolute even
         * though it does not start with a slash, so it must be left alone; that
         * distinction is the one this project has got wrong three times on the miniJVM
         * side.
         */
        {
            const char *p = info->path;
            int absolute = (p[0] == '/');
            int i;

            for (i = 0; !absolute && p[i] != '\0' && i < 8; i++) {
                if (p[i] == ':') {
                    absolute = 1;       /* a device prefix */
                    break;
                }
                if (!((p[i] >= 'a' && p[i] <= 'z') || (p[i] >= 'A' && p[i] <= 'Z') ||
                      (p[i] >= '0' && p[i] <= '9'))) {
                    break;
                }
            }
            if (absolute) {
                snprintf(content_url, sizeof(content_url), "file:///%s", p);
            } else {
                char cwd[MAX_PATH_LEN];
                if (getcwd(cwd, sizeof(cwd)) != NULL) {
                    snprintf(content_url, sizeof(content_url), "file:///%s/%s", cwd, p);
                } else {
                    snprintf(content_url, sizeof(content_url), "file:///%s", p);
                }
            }
        }
        state = STATE_INSTALL;      /* identify and install content in retro_run */
        state_message = "LOADING";
    }
    /*
     * Audio, started here rather than in retro_init because the synthesiser is sized from
     * the rate and the rate is this core's own constant -- and because a core that has been
     * loaded but has no content should not be holding an audio device.
     */
    vkvm_audio_synth_start();

    frames_in_state   = 0;
    state_started_ms  = now_ms();
    draw_loading_screen();
    return true;
}

bool retro_load_game_special(unsigned type, const struct retro_game_info *info,
                             size_t num) {
    (void) type; (void) info; (void) num;
    return false;
}

void retro_unload_game(void) {
    if (!stop_vm_session()) {
        core_log(RETRO_LOG_ERROR,
                 "[micromidp] unload deferred because the VM is still alive\n");
        return;
    }
    state = STATE_IDLE;
    vkvm_input_set_active(&core_input, 0);
    state_message = NULL;
    vkvm_audio_synth_stop();
    loaded_content_valid = 0;
    loaded_content_manager = 0;
    loaded_content_path[0] = '\0';
}

void retro_run(void) {
    frames_in_state++;

    /*
     * Tell the frontend the geometry once, and make it listen.
     *
     * Reporting the right numbers from retro_get_system_av_info is not enough. RetroArch
     * only computes a viewport from the core's aspect when CMD_EVENT_VIDEO_SET_ASPECT_RATIO
     * is raised, and nothing raises it at content load -- so the picture stays at whatever
     * geometry was in force until the user opens the quick menu, which is one of the things
     * that does raise it. Selecting a screen size and seeing nothing change until the menu
     * is opened is exactly that.
     *
     * SET_GEOMETRY raises the event, but its handler compares first and ignores values
     * that match what av_info already holds -- which is precisely our case, because our
     * numbers were right from the start. SET_SYSTEM_AV_INFO is not the answer either: it
     * raises the event only when no driver reinitialisation was needed, and on hardware it
     * took the other branch.
     *
     * So: one call with a deliberately wrong height, guaranteed to differ, then one with
     * the truth. Two O(1) calls, once per content load, with no frame submitted between
     * them.
     *
     * This was diagnosed and solved on the miniJVM core (core/src/libretro_core.c,
     * 2026-08-15) and is reproduced here rather than rediscovered.
     */
    if (!geometry_asserted && state != STATE_IDLE && env_cb != NULL) {
        struct retro_game_geometry geom;

        geometry_asserted = 1;

        memset(&geom, 0, sizeof(geom));
        geom.max_width  = FRAME_MAX_W;
        geom.max_height = FRAME_MAX_H;

        geom.base_width   = (unsigned) frame_w;
        geom.base_height  = (unsigned) (frame_h > 1 ? frame_h - 1 : frame_h + 1);
        geom.aspect_ratio = (float) geom.base_width / (float) geom.base_height;
        env_cb(RETRO_ENVIRONMENT_SET_GEOMETRY, &geom);

        geom.base_height  = (unsigned) frame_h;
        geom.aspect_ratio = (float) frame_w / (float) frame_h;
        env_cb(RETRO_ENVIRONMENT_SET_GEOMETRY, &geom);

        core_log(RETRO_LOG_INFO,
                 "[micromidp] asserted geometry %dx%d (canvas %dx%d at %d,%d)%s\n",
                 frame_w, frame_h, screen_w, screen_h, frame_x, frame_y,
                 dot_by_dot ? " dot-by-dot" : "");
    }

    switch (state) {
    case STATE_INSTALL:
        if (frames_in_state == 1) {
            if (!identify_content()) {
                fail("CANNOT READ CONTENT", loaded_content_path, NULL);
            } else if (index_lookup(content_key, suite_id, sizeof(suite_id))) {
                state = STATE_START;
                state_message = "STARTING";
                frames_in_state = 0;
                state_started_ms = now_ms();
                core_log(RETRO_LOG_INFO, "[micromidp] %s is suite %s already\n",
                         loaded_content_path, suite_id);
            } else {
                vkvm_log_set_watch(watch_installer);
                start_install();
            }
            draw_loading_screen();
            break;
        }
        poll_input();               /* discarded, but keeps the frontend's poll honest */
        vkvm_timers_poll();
        /*
         * The network's pending work, on the thread that drives the slices. A null check
         * where no network implementation is compiled in, which is every target but
         * Linux today -- and here anyway, because a driver that forgets it deadlocks the
         * VM the moment one is: see wait_for_work in javacall/implementation/midp/main.c.
         */
        vkvm_net_poll();
        if (javanotify_vm_timeslice() == -2) {
            vm_active = 0;
            vm_shutdown_requested = 0;
            /*
             * The installer finishing is not the same as the install working: it exits
             * either way. The suite store may already contain games, so require the
             * installer to report the ID it installed in this session.
             */
            char suites[MAX_PATH_LEN];
            char jar[MAX_PATH_LEN];
            long n;

            join(suites, sizeof(suites), vkvm_get_storage_root(), "_suites.dat");
            join(jar, sizeof(jar), vkvm_get_storage_root(), "00000002.jar");
            n = file_size(suites);
            core_log(RETRO_LOG_INFO,
                     "[micromidp] install finished: _suites.dat %ld bytes, "
                     "stored jar %ld bytes\n", n, file_size(jar));

            vkvm_log_set_watch(NULL);
            if (n < 0 || suite_id[0] == '\0') {
                fail("INSTALL FAILED", "see the log for the reason:", log_path);
                draw_loading_screen();
                break;
            }
            core_log(RETRO_LOG_INFO, "[micromidp] content ready\n");
            index_write(content_key, suite_id);
            state = STATE_START;
            state_message = "STARTING";
            frames_in_state = 0;
            state_started_ms = now_ms();
        } else if (state_started_ms != 0 &&
                   now_ms() - state_started_ms > INSTALL_TIMEOUT_MS) {
            core_log(RETRO_LOG_ERROR, "[micromidp] install did not finish\n");
            state = STATE_FAILED;
            state_message = "INSTALL FAILED";
            frames_in_state = 0;
            state_started_ms = now_ms();
        }
        draw_loading_screen();
        break;

    case STATE_START:
        start_midlet();
        frames_in_state = 0;
        state_started_ms = now_ms();
    state_started_ms = now_ms();
        draw_loading_screen();
        break;

    case STATE_RUNNING:
        poll_input();
        /*
         * One slice per frame.
         *
         * The return value says how long the VM could be left alone, and it is ignored:
         * the frontend already paces this at the display rate, and sleeping inside
         * retro_run would stall the frontend rather than yield to it. What the value is
         * good for is knowing when the VM is done.
         */
        if (load_frame > 0 && !mem_settled_logged &&
            now_ms() - load_start_ms > 10000) {
            mem_settled_logged = 1;
            /* Ten seconds after the first frame: startup allocation has stopped and what
             * is left is what the MIDlet actually holds. The peak during startup is the
             * number that has to fit; this is the one that stays. */
            core_log(RETRO_LOG_INFO, "[micromidp] MEM settled heap %lu KB\n",
                     (unsigned long) (heap_used() / 1024));
        }

        vkvm_timers_poll();
        /*
         * A finished clip becomes END_OF_MEDIA here, on the VM's own thread.
         *
         * THIS LOOP AND NOT THE INSTALLER'S. Both call javanotify_vm_timeslice, and
         * putting it in the first one found means the poll runs only while a suite is
         * being installed -- which is a state no MIDlet is playing anything in, so
         * nothing happens and nothing says why.
         */
        vkvm_media_poll();
        /*
         * The network's pending work, on the thread that drives the slices. A null check
         * where no network implementation is compiled in, which is every target but
         * Linux today -- and here anyway, because a driver that forgets it deadlocks the
         * VM the moment one is: see wait_for_work in javacall/implementation/midp/main.c.
         */
        vkvm_net_poll();
        if (javanotify_vm_timeslice() == -2) {
            vm_active = 0;
            vm_shutdown_requested = 0;
            /*
             * Do NOT ask the frontend to shut down.
             *
             * That is what this used to do, and it is why a MIDlet that failed to start
             * looked like the application vanishing with no explanation: RETRO_ENVIRONMENT
             * _SHUTDOWN closes RetroArch, taking the screen -- and anything the core was
             * about to say on it -- with it. On a device that is the whole diagnosis gone.
             *
             * So the core stays up and says what happened. Leaving is the user's to do,
             * through the menu they already know how to open.
             */
            int seconds = frames_in_state / 60;
            vkvm_input_set_active(&core_input, 0);

            state = STATE_EXITED;
            frames_in_state = 0;
        state_started_ms = now_ms();
            state_started_ms = now_ms();
    state_started_ms = now_ms();
            if (seconds < 3) {
                /*
                 * Under three seconds is not a MIDlet someone played and closed; it is one
                 * that did not start. Saying so points at the log rather than leaving the
                 * user to wonder whether that was normal.
                 */
                state_message = "EXITED IMMEDIATELY";
                snprintf(state_detail[0], sizeof(state_detail[0]),
                         "did not start. see:");
                snprintf(state_detail[1], sizeof(state_detail[1]), "%s", log_path);
            } else {
                state_message = "MIDLET EXITED";
                snprintf(state_detail[0], sizeof(state_detail[0]),
                         "ran for %d seconds", seconds);
                state_detail[1][0] = '\0';
            }
            {
                /* What MIDP left behind. In a single-isolate build, choosing an entry in
                 * the manager records the choice here and ends the VM; the native side is
                 * expected to start it again. Printed while the desktop can still be
                 * asked, rather than reasoned about from the source again. */
                /*
                 * NOT commandState->suiteId. By the time an embedder can look, the state
                 * has been finalized and midpGetCommandState() has zeroed it -- the value
                 * is correct until then and gone a moment early. midpGetNextSuiteToRun()
                 * is the copy taken as it was saved.
                 */
                SuiteIdType next = midpGetNextSuiteToRun();
                if (next != UNUSED_SUITE_ID) {
                    core_log(RETRO_LOG_INFO,
                             "[micromidp] MIDP asked for suite %d next\n", (int) next);
                    midpClearNextSuiteToRun();

                    /*
                     * The manager runs in its own VM invocation in SVM mode. Its
                     * selection therefore cannot be handled by the manager itself: the
                     * invocation has already ended by the time this callback observes
                     * the request. Defer the next start to the following retro_run call
                     * so the old VM is fully stopped before a suite is launched.
                     */
                    if (manager_mode) {
                        manager_mode = 0;
                        snprintf(suite_id, sizeof(suite_id), "%d", (int) next);
                        state = STATE_START;
                        state_message = "STARTING";
                        frames_in_state = 0;
                        state_started_ms = now_ms();
                        core_log(RETRO_LOG_INFO,
                                 "[micromidp] starting suite %s selected by the manager\n",
                                 suite_id);
                    }
                }
            }
            core_log(RETRO_LOG_INFO, "[micromidp] the MIDlet exited after %d seconds\n",
                     seconds);
            draw_loading_screen();
        } else if (midlet_frames > 0 && load_frame == 0) {
            /*
             * The first frame the MIDlet drew. This is the number to quote: it includes
             * the VM starting, MIDP coming up, the class loading and the MIDlet's own
             * first paint -- everything a person waiting for the screen is waiting for.
             */
            load_frame = frames_in_state;
            core_log(RETRO_LOG_INFO,
                     "[micromidp] BOOT %ld ms to the first MIDlet frame "
                     "(%d retro_run calls)\n",
                     now_ms() - load_start_ms, load_frame);
            core_log(RETRO_LOG_INFO,
                     "[micromidp] MEM heap %lu KB (was %lu KB before the VM started), "
                     "pool %d MB, java heap %d MB, screen %dx%d\n",
                     (unsigned long) (heap_used() / 1024),
                     (unsigned long) (mem_at_load / 1024),
                     opt_mb("micromidp_pool", 4), opt_mb("micromidp_heap", 2),
                     screen_w, screen_h);
        } else if (!frame_dirty && frames_in_state == 1) {
            /* Nothing drawn yet: keep the loading screen up rather than showing whatever
             * the buffer happened to contain. */
            draw_loading_screen();
        }
        break;

    case STATE_FAILED:
    case STATE_EXITED:
        /*
         * Drop a stale index entry.
         *
         * The manager can remove a suite this core still has recorded, and then the launch
         * by ID exits at once having drawn nothing -- which looks exactly like a MIDlet
         * that quit immediately. Forgetting the entry costs one reinstall on the next load
         * and turns a permanent failure into a delay, so it is worth doing on a signal
         * this weak.
         */
        if (!manager_mode && suite_id[0] != '\0' && midlet_frames == 0) {
            core_log(RETRO_LOG_INFO,
                     "[micromidp] suite %s drew nothing; forgetting it so %s installs "
                     "again\n", suite_id, loaded_content_path);
            index_write(content_key, NULL);
            suite_id[0] = '\0';
        }
        draw_loading_screen();
        break;

    case STATE_IDLE:
    default:
        break;
    }

    /* A frame every call, dirty or not: libretro has no "nothing changed", and a frontend
     * that receives no frame will show the previous one at best and stall at worst. */
    /*
     * MIDP only ever writes the canvas, so the keypad survives from frame to frame; it is
     * repainted when the pressed key changes and whenever the loading screen, which
     * fills the whole frame, has just run.
     */
    if (state != STATE_IDLE && keypad_enabled() &&
        (keypad_needs_draw() || state != STATE_RUNNING)) {
        keypad_draw(frame, frame_w, frame_h);
    }
    if (video_cb) {
        video_cb(frame, frame_w, frame_h, frame_w * sizeof(uint16_t));
    }
    frame_dirty = 0;

    /*
     * One block of audio per frame, always -- silence when nothing is playing, because a
     * frontend that syncs to audio needs the stream to keep running.
     *
     * AUDIO_FRAMES is the rate over 60 (735 at 44100). The synthesiser is mono and
     * libretro wants interleaved stereo, so the block is expanded here rather than making
     * the synthesiser produce two identical channels for every target.
     */
    if (audio_batch_cb) {
        static short   mono[AUDIO_FRAMES];
        static int16_t stereo[AUDIO_FRAMES * 2];
        size_t i;

        vkvm_audio_pump(mono, AUDIO_FRAMES);
        for (i = 0; i < AUDIO_FRAMES; i++) {
            stereo[i * 2]     = mono[i];
            stereo[i * 2 + 1] = mono[i];
        }
        audio_batch_cb(stereo, AUDIO_FRAMES);
    }
}

void retro_reset(void) {
    struct retro_game_info game;
    char path[MAX_PATH_LEN];
    int manager;

    if (!loaded_content_valid) {
        return;
    }

    manager = loaded_content_manager;
    snprintf(path, sizeof(path), "%s", loaded_content_path);
    core_log(RETRO_LOG_INFO, "[micromidp] resetting %s\n",
             manager ? "the application manager" : path);

    if (!stop_vm_session()) {
        core_log(RETRO_LOG_ERROR,
                 "[micromidp] reset deferred because the previous VM is still alive\n");
        return;
    }

    state = STATE_IDLE;
    state_message = NULL;
    vkvm_audio_synth_stop();

    memset(&game, 0, sizeof(game));
    game.path = path;
    if (manager) {
        (void) retro_load_game(NULL);
    } else {
        (void) retro_load_game(&game);
    }
}

size_t retro_serialize_size(void)                    { return 0; }
bool   retro_serialize(void *d, size_t s)            { (void) d; (void) s; return false; }
bool   retro_unserialize(const void *d, size_t s)    { (void) d; (void) s; return false; }
void   retro_cheat_reset(void)                       { }
void   retro_cheat_set(unsigned i, bool e, const char *c) { (void) i; (void) e; (void) c; }
void  *retro_get_memory_data(unsigned id)            { (void) id; return NULL; }
size_t retro_get_memory_size(unsigned id)            { (void) id; return 0; }
unsigned retro_get_region(void)                      { return RETRO_REGION_NTSC; }
void retro_set_controller_port_device(unsigned p, unsigned d) { (void) p; (void) d; }
