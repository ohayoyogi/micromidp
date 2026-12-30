/*
 * phoneME on an ESP32-S3.
 *
 * The same stack as the Vita core, on a microcontroller, for the reason B-27 gives: the
 * point of this project is not that it runs on a Vita, it is that a single C implementation
 * runs where there is no JVM to be had. An MCU is the extreme end of that claim rather
 * than a different claim, and the extreme end is where it is worth testing.
 *
 * WHY THIS IS PLAUSIBLE HERE AND WAS NOT BEFORE
 *
 * The earlier spike (mcu/esp32s3, B-24) was measuring whether miniJVM's 7MB of class
 * metadata would fit in 8MB of PSRAM, with about 1MB to spare. phoneME does not have that
 * problem: it romizes. The classes are a const image linked into the binary, so they live
 * in flash and are read in place, and RAM is the Java heap plus the VM's own state. On
 * armhf that was 5.7MB resident with a 1MB heap, of which the heap is committed up front.
 *
 * That is a projection, not a measurement, until this runs. It is written down here so
 * that the first person to run it knows what number to be surprised by.
 *
 * THE DISPLAY
 *
 * An SPI panel, which is what present_uart() was always a placeholder for -- that function
 * printed a coarse text picture over the serial line so that a running board and a hung
 * one could be told apart before there was a screen. It is still here, unused, because it
 * is the fallback when a panel has not been wired yet.
 */

#include <stdio.h>
#include <string.h>

#include "esp_heap_caps.h"
#include "esp_spiffs.h"
#include "esp_system.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include <errno.h>
#include <time.h>
#include <dirent.h>
#include <sys/stat.h>

#include "javacall_defs.h"
#include "javacall_lcd.h"
#ifdef VKVM_BOOT_AMS
/*
 * MIDP's own command state -- the only place this file looks inside MIDP rather than at
 * javacall. See the restart loop in app_main for why.
 */
#include <midpCommandState.h>
#include <suitestore_common.h>
#endif

#include "javacall_properties.h"
#include "javacall_memory.h"
#include "javacall_lifecycle.h"

#include "vkvm_net.h"
#include "vkvm_video.h"
#include "vkvm_javacall.h"
#include "vkvm_path.h"
#include "vkvm_lcd.h"
#include "vkvm_keys.h"
#include "vkvm_ams.h"
#include "vkvm_keypad.h"
#include "vkvm_audio.h"
#include "vkvm_audio_synth.h"
#include "vkvm_media.h"
#include "vkvm_led.h"
#include "vkvm_core1.h"
#include "vkvm_splash.h"
#include "vkvm_pins.h"
#include "vkvm_font.h"

/* Stringify, so the board's KB figures can reach the VM's own argument syntax. */
#define VKVM_STR_(x) #x
#define VKVM_STR(x)  VKVM_STR_(x)

/* Declared by CLDC; not in any javacall header. */
extern void JVM_Initialize(void);

#define STORAGE_ROOT "/spiffs"
#define CONFIG_ROOT  "/spiffs/lib"

/* ESP32-S3 has no host environment variable. Load the selected compiled pack before the
 * first MIDP/Font initialization so Java observes the native profile metrics. */
static void load_compiled_font(void) {
#ifdef VKVM_JAPANESE_FONT_PROFILE
    if (vkvm_font_load_japanese(VKVM_JAPANESE_FONT_PROFILE)) {
        printf("[vkvm] font: Japanese bitmap %s\n", VKVM_STR(VKVM_JAPANESE_FONT_PROFILE));
    } else {
        printf("[vkvm] font: compiled Japanese pack unavailable\n");
    }
#endif
}

/*
 * The J2ME screen, from the build (-DVKVM_SCREEN=240x320) or the board's default.
 *
 * The frame buffer comes from PSRAM here -- 77KB at 176x220, 150KB at 240x320 -- so unlike
 * the RP2350, where it competes with the VM for 520KB of SRAM, its size is a choice rather
 * than a constraint.
 *
 * The two worth having are different things, not better and worse:
 *
 *   240x320   exactly the ILI9341's own resolution, so the canvas fills the glass with no
 *             border. Two and a half times the pixels, which the display bus pays for.
 *   176x220   a real Series 40 size. MIDlets of the period were drawn for screens like
 *             this, and one that places things by hand rather than by getWidth() lands
 *             where it meant to. -DVKVM_SCREEN=176x220 selects it.
 *
 * microMIDP: 240x320 is the default. It used to be 176x220, the RP2350's number, which there
 * is set by 520KB of SRAM; every board here has PSRAM, so nothing forced it, and the
 * maximum distribution configuration (docs/DISTRIBUTION.md) asked for 240x320 on every
 * build. A default that the shipped configuration overrides is how the standard procedure
 * and the package came apart on Pico 2.
 */
#ifndef SCREEN_W
#define SCREEN_W 240
#endif
#ifndef SCREEN_H
#define SCREEN_H 320
#endif

/* ---- what ESP-IDF's newlib does not have -------------------------------------------- */

int nanosleep(const struct timespec *req, struct timespec *rem) {
    uint32_t ms;

    if (req == NULL) {
        errno = EINVAL;
        return -1;
    }
    ms = (uint32_t) (req->tv_sec * 1000 + req->tv_nsec / 1000000);
    vTaskDelay(ms > 0 ? pdMS_TO_TICKS(ms) : 1);
    if (rem != NULL) {
        rem->tv_sec = 0;
        rem->tv_nsec = 0;
    }
    return 0;
}

/* ---- the frame sink ----------------------------------------------------------------- */

/*
 * A 32x16 text rendering of the frame, at most every half second.
 *
 * Not a debugging aid that can be removed later: it is the only evidence channel this
 * board has. A still picture cannot distinguish a MIDlet that has stopped drawing from a
 * VM that has stopped running, so the frame counter and the elapsed time are printed with
 * it -- if those advance and the picture does not, the MIDlet is idle, and if none of them
 * advance, the VM is stuck.
 */
__attribute__((unused))
static void present_uart(const javacall_pixel *pixels, int width, int height,
                         int yStart, int yEnd, void *user) {
    static int64_t last_us;
    static long    frames;
    static const char RAMP[] = " .:-=+*#%@";

    int64_t now = esp_timer_get_time();
    int     row, col;

    (void) yStart; (void) yEnd; (void) user;
    frames++;

    if (pixels == NULL || width <= 0 || height <= 0) {
        return;
    }
    if (last_us != 0 && now - last_us < 500000) {
        return;
    }
    last_us = now;

    printf("\n--- frame %ld  t=%lldms  free=%u/%u ---\n", frames, now / 1000,
           (unsigned) heap_caps_get_free_size(MALLOC_CAP_SPIRAM),
           (unsigned) heap_caps_get_free_size(MALLOC_CAP_INTERNAL));

    for (row = 0; row < 16; row++) {
        char line[33];

        for (col = 0; col < 32; col++) {
            /* Average the block this character stands for, in green -- the channel with
             * the most bits in RGB565 and the one the eye weighs heaviest anyway. */
            int x0 = col * width / 32, x1 = (col + 1) * width / 32;
            int y0 = row * height / 16, y1 = (row + 1) * height / 16;
            int x, y, sum = 0, n = 0;

            for (y = y0; y < y1; y++) {
                for (x = x0; x < x1; x++) {
                    sum += (pixels[y * width + x] >> 5) & 0x3F;
                    n++;
                }
            }
            line[col] = RAMP[(n > 0 ? (sum / n) : 0) * 9 / 63];
        }
        line[32] = 0;
        printf("|%s|\n", line);
    }
    fflush(stdout);
}

/* ---- storage ------------------------------------------------------------------------ */

static int mount_storage(void) {
    esp_vfs_spiffs_conf_t conf;
    size_t total = 0, used = 0;
    esp_err_t err;

    memset(&conf, 0, sizeof(conf));
    conf.base_path              = STORAGE_ROOT;
    conf.partition_label        = "storage";
    conf.max_files              = 12;   /* MIDP holds several at once during an install */
    conf.format_if_mount_failed = true;

    err = esp_vfs_spiffs_register(&conf);
    if (err != ESP_OK) {
        printf("[vkvm] spiffs mount failed: %s\n", esp_err_to_name(err));
        return 0;
    }
    if (esp_spiffs_info("storage", &total, &used) == ESP_OK) {
        printf("[vkvm] spiffs %u/%u bytes used\n", (unsigned) used, (unsigned) total);
    }
    return 1;
}

/* ---- boot --------------------------------------------------------------------------- */

/*
 * Install first, then run. Two VM sessions, exactly as the RP2350 target and the libretro
 * core do it.
 *
 * The earlier version of this file passed the jar's path straight to runMidlet. That is a
 * real path in that program -- an argv that is not a suite ID gets added to the classpath
 * and run without installing, and runMidlet.c calls it "useful for internal test and
 * development purposes" -- and on hardware it reaches MIDP and stops with
 *
 *     1010 - AMS - ERROR - 0 - Could not find the first MIDlet
 *
 * because the suite has no properties: nothing read the manifest. The RP2350 target hit
 * exactly this and was fixed by installing; this file predated that and never was.
 *
 * Installing is also what a device does: the suite gets a home, an ID, and somewhere to
 * keep its RMS.
 */

/* The property database has to be loaded before EVERY session: the VM's shutdown calls
 * javacall_finalize_configurations() and throws it away, so the session after an install
 * would start with nothing and die reporting one missing property rather than none. */
static int load_properties(void) {
    char path[256];

    snprintf(path, sizeof(path), "%s/jwc_properties.ini", CONFIG_ROOT);
    /* The pool comes from the board header rather than from what is available.
     * jwc_properties.ini ships MAIN_MEMORY_CHUNK_SIZE at 8MB, and leaving it there would
     * not fail on a smaller board: javacall's allocator halves its request until one
     * succeeds, so the VM would come up at a size nothing chose and nothing printed. */
    return vkvm_ams_load_properties(path, VKVM_POOL_KB);
}

/* Drive slices until the session ends. Returns the number run. */
static long run_session(const char *what, long limit) {
    long slices = 0;

    for (;;) {
        /*
         * The network's pending work, on the thread that drives the slices. A null check
         * where no network implementation is compiled in, which is every target but
         * Linux today -- and here anyway, because a driver that forgets it deadlocks the
         * VM the moment one is: see wait_for_work in javacall/implementation/midp/main.c.
         */
        vkvm_net_poll();
        int r = javanotify_vm_timeslice();

        slices++;
        if (r == -2) {
            printf("[vkvm] %s finished after %ld slices\n", what, slices);
            return slices;
        }
        if (limit > 0 && slices >= limit) {
            printf("[vkvm] %s did not finish in %ld slices\n", what, limit);
            return slices;
        }
        if (r > 0) {
            vTaskDelay(pdMS_TO_TICKS(r > 20 ? 20 : r));
        } else {
            taskYIELD();
        }
    }
}

static int install_suite(const char *jar_url);

/*
 * The core-1 jobs. Thin on purpose: a job must return, and anything that needs to wait
 * belongs somewhere else.
 */
static void core1_heartbeat(void *user) {
    (void) user;
    vkvm_led_beat();
}

static void core1_keys(void *user) {
    (void) user;
    vkvm_keys_poll();
}

#ifdef VKVM_BOOT_AMS
/*
 * Install every JAR or KJX the content manifest names.
 *
 * apps.txt is written by scripts/build-content.sh and lists one filename per line. A
 * directory listing would do the same job, and SPIFFS has no real directories -- a file
 * naming what shipped works on any filesystem and says what was meant to be there, which
 * a listing of whatever happens to be present does not.
 *
 * Each installation uses its own VM session, because the installer runs as a MIDlet and
 * the VM does not survive it.
 */
static int install_all(void) {
    char  manifest[256];
    char  line[128];
    FILE *f;
    int   n = 0;
    int   total = 0;

    snprintf(manifest, sizeof(manifest), "%s/apps.txt", STORAGE_ROOT);
    f = fopen(manifest, "r");
    if (f == NULL) {
        printf("[vkvm] no %s -- nothing to install\n", manifest);
        return 0;
    }
    /*
     * Counted first, so the bar has a denominator.
     *
     * A bar that only ever grows is nearly as bad as no bar: the question being asked is
     * "how much longer", and "seven of nine" answers it where "seven" does not. The file
     * is small and read twice rather than held in memory.
     */
    {
        char probe[128];
        while (fgets(probe, sizeof(probe), f) != NULL) {
            if (probe[0] != '\0' && probe[0] != '#' && probe[0] != '\n' && probe[0] != '\r') {
                total++;
            }
        }
        rewind(f);
    }
    vkvm_splash_begin();
    vkvm_splash_line(0, "Installing applications");
    vkvm_splash_progress(0, total);

    while (fgets(line, sizeof(line), f) != NULL) {
        char url[256];
        char *nl = strpbrk(line, "\r\n");

        if (nl != NULL) {
            *nl = '\0';
        }
        if (line[0] == '\0' || line[0] == '#') {
            continue;
        }
        /*
         * Four slashes. FileInstaller.getUrlPath() strips "file:///" as eight characters,
         * so a three-slash URL loses the path's leading slash and looks for a relative
         * one. Same trap as URL.getFile() on the Vita, hit three times there.
         */
        snprintf(url, sizeof(url), "file:///%s/%s", STORAGE_ROOT, line);
        if (install_suite(url)) {
            n++;
        }
        vkvm_splash_progress(n, total);
    }
    fclose(f);
    vkvm_splash_line(1, "");
    vkvm_splash_line(0, "Starting");
    vkvm_splash_end();
    printf("[vkvm] installed %d suite(s)\n", n);
    return n;
}
#endif  /* VKVM_BOOT_AMS */

/*
 * What is actually in the filesystem, printed at boot.
 *
 * The RP2350 target has done this since its first day (vkvm_fs_list) and this one never
 * did, which is why "already installed" could be believed for a filesystem that did not
 * contain what that phrase implies. A listing is four lines of code and removes a whole
 * class of guessing from the far side of a serial cable.
 */
static void list_storage(void) {
    static const char *dirs[] = { STORAGE_ROOT, STORAGE_ROOT "/lib", STORAGE_ROOT "/appdb" };
    unsigned d;

    for (d = 0; d < sizeof(dirs) / sizeof(dirs[0]); d++) {
        DIR           *dir = opendir(dirs[d]);
        struct dirent *e;
        int            n = 0;
        long           bytes = 0;

        if (dir == NULL) {
            printf("[vkvm] %s: cannot open\n", dirs[d]);
            continue;
        }
        printf("[vkvm] %s:", dirs[d]);
        while ((e = readdir(dir)) != NULL) {
            char        path[320];
            struct stat st;

            snprintf(path, sizeof(path), "%s/%s", dirs[d], e->d_name);
            if (stat(path, &st) == 0) {
                bytes += st.st_size;
                /* Only the top level is named. lib/ and appdb/ are ours and uninteresting
                 * one file at a time; what matters there is that they are not empty. */
                if (d == 0) {
                    printf(" %s(%ld)", e->d_name, (long) st.st_size);
                }
            }
            n++;
        }
        closedir(dir);
        printf("%s %d files, %ld bytes\n", d == 0 ? "" : "", n, bytes);
    }
}

static int install_suite(const char *jar_url) {
    char *argv[VKVM_AMS_MAX_ARGV];
    int   argc;
    const char *name;

    if (!load_properties()) {
        return 0;
    }
    argc = vkvm_ams_argv_install(argv, VKVM_HEAP_KB, jar_url);

    /* The file name, not the URL: the URL is mostly the storage path and would not fit. */
    name = strrchr(jar_url, '/');
    name = (name != NULL) ? name + 1 : jar_url;
    vkvm_splash_line(1, name);

    printf("[vkvm] installing %s\n", jar_url);
    vkvm_led_set_stage(VKVM_LED_INSTALL);
    JVM_Initialize();
    javanotify_start_java_with_arbitrary_args(argc, argv);
    run_session("install", 20000);
    return 1;
}

#ifdef VKVM_BOOT_AMS
/*
 * The application manager's own resources.
 *
 * It reads its icons from the suite store rather than from lib/, and a static initialiser
 * throws NullPointerException before it has a screen if they are missing -- so the failure
 * is a stack trace from a class that has nothing to do with icons.
 *
 * Twelve files, 25KB. An earlier note in this project claimed they did not fit on a small
 * board by citing the whole appdb directory at 156KB; 100KB of that is two splash screens
 * that nothing here loads.
 */
static void seed_manager(void) {
    char appdb[256];

    snprintf(appdb, sizeof(appdb), "%s/appdb", STORAGE_ROOT);
    vkvm_ams_seed_manager(appdb, STORAGE_ROOT);
}

/*
 * Start whatever MIDP recorded, or the manager if it recorded nothing.
 *
 * This is the half of the VM-cycling mechanism that lives outside the VM. MIDP's own
 * master-mode loop does exactly this (midp_run.c, the do/while on commandState->suiteId);
 * in slave mode that loop cannot work, because midpRunVm returns as soon as JVM_Start has
 * set things up rather than blocking until the VM ends.
 *
 * Passing the manager's arguments again would not do: midp_run.c writes argv into the
 * command state unconditionally --
 *
 *     commandState->suiteId = suiteId;
 *
 * -- so restarting with "-1 Manager" overwrites the very selection being acted on, and the
 * manager reappears as though the key had done nothing.
 */
static int start_manager(void);

static int start_recorded_or_manager(void) {
    /*
     * NOT commandState->suiteId. By the time we can look, the state has been finalized
     * and midpGetCommandState() has zeroed it: the value is correct right up to that
     * point and gone a moment early. Master mode never sees this because its cycling loop
     * reads the state before anything is finalized. midpGetNextSuiteToRun() is the copy
     * taken as MIDP saved it.
     */
    SuiteIdType next = midpGetNextSuiteToRun();
    static char id[16];
    char       *argv[VKVM_AMS_MAX_ARGV];
    int         argc;

    if (next == UNUSED_SUITE_ID) {
        return start_manager();     /* nothing queued: back to the list */
    }
    midpClearNextSuiteToRun();      /* acted on; do not run it again next time round */

    if (!load_properties()) {
        return 0;
    }
    /* midp_suiteid2chars returns MIDP's own buffer; argv outlives this call. The recorded
     * class name is not passed on: every suite installed here has one MIDlet, and reading
     * it would mean converting a pcsl_string. */
    snprintf(id, sizeof(id), "%s", midp_suiteid2chars(next));
    argc = vkvm_ams_argv_suite(argv, VKVM_HEAP_KB, id);

    printf("[vkvm] MIDP recorded suite %s; starting it\n", id);
    vkvm_led_set_stage(VKVM_LED_RUNNING);
    JVM_Initialize();
    javanotify_start_java_with_arbitrary_args(argc, argv);
    return 1;
}
static int start_manager(void) {
    char       *argv[VKVM_AMS_MAX_ARGV];
    static char jad[256];
    FILE       *f;
    int         argc;

    if (!load_properties()) {
        return 0;
    }
    snprintf(jad, sizeof(jad), "%s/manager.jad", CONFIG_ROOT);
    f = fopen(jad, "rb");
    if (f != NULL) {
        fclose(f);
    } else {
        printf("[vkvm] no manager.jad -- expect a splash screen that does not clear\n");
        jad[0] = '\0';
    }
    argc = vkvm_ams_argv_manager(argv, VKVM_HEAP_KB, jad);

    printf("[vkvm] starting the application manager\n");
    vkvm_led_set_stage(VKVM_LED_RUNNING);
    JVM_Initialize();
    javanotify_start_java_with_arbitrary_args(argc, argv);
    return 1;
}
#endif  /* VKVM_BOOT_AMS */

#ifndef VKVM_BOOT_AMS
static int start_midlet(void) {
    char *argv[VKVM_AMS_MAX_ARGV];
    int   argc;

    if (!load_properties()) {
        return 0;
    }
    /* No ID: the first suite in the store, and there is only ever one here. */
    argc = vkvm_ams_argv_suite(argv, VKVM_HEAP_KB, NULL);

    printf("[vkvm] starting the MIDlet\n");
    vkvm_led_set_stage(VKVM_LED_RUNNING);
    JVM_Initialize();
    javanotify_start_java_with_arbitrary_args(argc, argv);
    return 1;
}
#endif

/*
 * What this image was built with, as the compiler saw it -- the same banner, and the same
 * "[vkvm] build:" lines, that targets/rp2350/src/main.c prints.
 *
 * THE VALUES ARE THE MACROS, NOT WHAT CMAKE PASSED. A board header can redefine what the
 * command line asked for, and only the preprocessor knows who won; this prints the winner.
 * An image also carries no other indication of which source it came from, and -dirty
 * matters more than the hash: edited sources are the image nobody can rebuild.
 *
 * The panel (controller, geometry, clock) and the audio (rate, pins) report themselves from
 * panel.c and audio.c, where their macros live, with the same "[vkvm]" prefix.
 */
static void build_banner(void) {
    printf("[vkvm] build: %s, source %s, %s\n",
           VKVM_BOARD_NAME, VKVM_BUILD_REV,
#ifdef VKVM_BOOT_AMS
           "boot ams"
#else
           "boot midlet"
#endif
           );
    printf("[vkvm] build: canvas %dx%d, heap %d KB, pool %d KB\n",
           SCREEN_W, SCREEN_H, VKVM_HEAP_KB, VKVM_POOL_KB);
    /* The PSRAM size is what ESP-IDF found at boot, not a build setting: a part that does
     * not match the sdkconfig's mode shows up here as 0. */
    printf("[vkvm] build: flash %s, PSRAM %s, %u KB found\n",
           CONFIG_ESPTOOLPY_FLASHSIZE,
#if defined(CONFIG_SPIRAM_MODE_OCT)
           "octal",
#elif defined(CONFIG_SPIRAM_MODE_QUAD)
           "quad",
#else
           "not configured",
#endif
           (unsigned) (heap_caps_get_total_size(MALLOC_CAP_SPIRAM) / 1024));
    /* Audio and the keypad are named even when absent: on these boards that is a
     * configuration, and a board that says nothing about why it is silent is the one
     * people file bugs against. */
    printf("[vkvm] build: audio %s, keypad %s\n",
#if defined(VKVM_AUDIO_TONE_HZ)
           "tone only (VKVM_AUDIO_TONE_HZ)",
#elif defined(VKVM_DISABLE_AUDIO)
           "disabled (VKVM_DISABLE_AUDIO)",
#else
           VKVM_HAS_AUDIO ? "on" : "off",
#endif
#if defined(VKVM_HAS_KEYPAD) && VKVM_HAS_KEYPAD
           "MCP23017"
#else
           "none"
#endif
           );
}

void app_main(void) {
    int64_t t0 = esp_timer_get_time();
    long    slices = 0;
#ifdef VKVM_BOOT_AMS
    int     quick_exits = 0;
#endif

    printf("\n[vkvm] phoneME on ESP32-S3 -- %s\n", VKVM_BOARD_NAME);
    build_banner();
    vkvm_led_init();
    vkvm_lcd_init();
    vkvm_keys_init();

    /*
     * Core 1, and what goes on it.
     *
     * The heartbeat first, because it is the reason for all of this: called from the slice
     * loop it stops when the VM stops, which is the one moment anyone needs it -- a board
     * that has hung and a board that is working look identical without it. On core 1 it
     * keeps going and the stillness means something.
     *
     * The key scan second, for a smaller reason: its debounce counted SLICES, which is not
     * a unit of time. Five milliseconds is.
     *
     * Both are short and return, which the cooperative loop requires. The audio pump is
     * deliberately not here: it blocks inside the I2S driver, which is how it paces itself.
     */
    vkvm_core1_add(core1_heartbeat, NULL, 20000, "heartbeat");
    vkvm_core1_add(core1_keys,      NULL,  5000, "keys");
    vkvm_core1_start();
    /* Not fatal: a board with no expander keeps its seven GPIO keys and says so once. */
#ifdef VKVM_KEYPAD_ADDR
    vkvm_keypad_init(VKVM_KEYPAD_ADDR);
#endif

    /*
     * Audio, and a tone if asked for.
     *
     * Opened here rather than when a MIDlet first asks for sound, so that a wiring fault
     * is reported at startup next to the other subsystems instead of at the moment a game
     * tries to play something -- by then there is a MIDlet on screen and the failure looks
     * like the MIDlet's.
     *
     * VKVM_AUDIO_TONE_HZ makes it play that frequency forever and is how the amplifier is
     * checked before a synthesiser exists: build with -DVKVM_AUDIO_TONE_HZ=440, listen,
     * then take it out. It is not the default because a board that hums on every boot is
     * worse than one that is silent.
     */
    /* The rate is a build option because it sets BCLK. 22050 x 16 x 2 is 0.706 MHz. */
#ifndef VKVM_AUDIO_RATE
#define VKVM_AUDIO_RATE 22050
#endif
#ifdef VKVM_AUDIO_TONE_HZ
    /*
     * The diagnostic build. It takes the sink and never gives it back, so MIDlets are
     * silent -- which is the point: this is for deciding whether the amplifier works at
     * all, with nothing above it that could be at fault.
     */
    if (vkvm_audio_open(VKVM_AUDIO_RATE, 1, 40) == 0) {
        vkvm_audio_tone_start(VKVM_AUDIO_RATE, VKVM_AUDIO_TONE_HZ, 40);
        printf("[vkvm] audio: playing %d Hz until reset (VKVM_AUDIO_TONE_HZ); "
               "MIDlet audio is disabled in this build\n", VKVM_AUDIO_TONE_HZ);
    }
    vkvm_media_attach(NULL);
#elif defined(VKVM_DISABLE_AUDIO)
    /*
     * No audio at all, for bisecting against the panel.
     *
     * The pump runs at priority 6 -- above the VM -- and blocks inside the I2S driver, so
     * it preempts whatever the VM was doing, including the middle of a panel transfer.
     * This board rendered 240x320 correctly on 2026-08-31 and the panel fault was first
     * seen on an image built from the audio branch, so "does the audio task cause it" is
     * a question worth being able to ask in one flash.
     */
    printf("[vkvm] audio: DISABLED at build time (VKVM_DISABLE_AUDIO)\n");
    vkvm_media_attach(NULL);
#else
    vkvm_audio_synth_start();
#endif
    printf("[vkvm] PSRAM %u free, internal %u free\n",
           (unsigned) heap_caps_get_free_size(MALLOC_CAP_SPIRAM),
           (unsigned) heap_caps_get_free_size(MALLOC_CAP_INTERNAL));

    if (heap_caps_get_free_size(MALLOC_CAP_SPIRAM) == 0) {
        /*
         * Stop here rather than fail obscurely later.
         *
         * With no PSRAM the VM's heap allocation fails inside javacall_memory, which
         * reports it as a property problem -- MAIN_MEMORY_CHUNK_SIZE -- and that names the
         * wrong thing. An N8R2 board, or an sdkconfig without CONFIG_SPIRAM, lands here.
         */
        printf("[vkvm] no PSRAM. Either CONFIG_SPIRAM is off, or the PSRAM mode does "
               "not match the part -- an ESP32-S3-Zero is FH4R2 and needs "
               "CONFIG_SPIRAM_MODE_QUAD, not OCT.\n");
        return;
    }

    if (!mount_storage()) {
        vkvm_led_set_stage(VKVM_LED_FAILED);
        return;
    }
    vkvm_led_set_stage(VKVM_LED_FS);

    vkvm_set_config_root(CONFIG_ROOT);
    vkvm_set_storage_root(STORAGE_ROOT);
    vkvm_set_screen_size(SCREEN_W, SCREEN_H);
    /* The panel, in place of the serial fallback. Installed before the VM starts: MIDP
     * asks for the screen once, on the way up. */
    vkvm_set_present(vkvm_lcd_present, NULL);
    load_compiled_font();
    vkvm_led_set_stage(VKVM_LED_RUNNING);

    /*
     * Two ways to boot, chosen at build time.
     *
     *   VKVM_BOOT_AMS   install everything the manifest names, then hand the screen to
     *                   MIDP's own application manager, which lists what is installed and
     *                   launches it. A machine you choose things on.
     *   otherwise       install and run the first suite. One application, no menu, and
     *                   nothing between power-on and it.
     *
     * The second is what a device built around one program wants, and it is also the only
     * one that works without soft keys -- the manager's menus live on them.
     */
    list_storage();

    {
        char  suites[256];
        FILE *f;

        snprintf(suites, sizeof(suites), "%s/_suites.dat", STORAGE_ROOT);
        f = fopen(suites, "rb");
#ifdef VKVM_FORCE_INSTALL
        /*
         * Reinstall regardless of what is already there.
         *
         * The marker below is a guess about the state of a filesystem this code did not
         * write, and a filesystem can end up holding a suite store whose suites are gone
         * -- half a flash write, or an image swapped under it. The result is an
         * application manager listing an entry that cannot be started, which reports
         * itself as "Could not find the first MIDlet" and looks like a bug in the launch
         * path rather than a bug in the storage.
         *
         * Built with -DVKVM_FORCE_INSTALL=1 this ignores the marker. It does not erase
         * anything; installing over an existing suite is what the installer is for.
         */
        if (f != NULL) {
            fclose(f);
            f = NULL;
            printf("[vkvm] VKVM_FORCE_INSTALL: reinstalling over what is there\n");
        }
#endif
        if (f != NULL) {
            fclose(f);
            printf("[vkvm] already installed -- SKIPPING install. If the manager lists a "
                   "suite it cannot start, this line is why: erase_flash and reflash, or "
                   "build with -DVKVM_FORCE_INSTALL=1\n");
        } else {
#ifdef VKVM_BOOT_AMS
            seed_manager();
            if (install_all() == 0) {
                vkvm_led_set_stage(VKVM_LED_FAILED);
                return;
            }
#else
            char url[128];
            vkvm_ams_boot_content_url(url, sizeof(url), STORAGE_ROOT);
            vkvm_splash_begin();
            vkvm_splash_line(0, "Installing application");
            vkvm_splash_progress(0, 1);
            if (!install_suite(url)) {
                vkvm_splash_line(0, "Install FAILED");
                vkvm_led_set_stage(VKVM_LED_FAILED);
                return;
            }
            vkvm_splash_progress(1, 1);
            vkvm_splash_end();
#endif
        }
    }

#ifdef VKVM_BOOT_AMS
    if (!start_manager()) {
#else
    if (!start_midlet()) {
#endif
        vkvm_led_set_stage(VKVM_LED_FAILED);
        return;
    }

    printf("[vkvm] booted in %lldms; entering the slice loop\n",
           (esp_timer_get_time() - t0) / 1000);

    /*
     * Run the VM, and START IT AGAIN WHEN IT ENDS.
     *
     * That second half is not a nicety, it is how a single-isolate MIDP switches
     * applications. phoneME's own SVM manager says so where it launches something:
     *
     *     Give the new MIDlet the screen by destroy our self, because we are running
     *     in a limited VM and must restart the VM let the select suite run.
     *
     * So selecting an entry does not run it in place. The manager records what to run
     * next, records itself to run after that, and exits -- and the native side is
     * expected to start the VM again, at which point MIDP honours what was recorded.
     *
     * Without the restart, pressing the select key looks like it does nothing: the VM
     * quietly ends and the board sits there. Which is what happened.
     *
     * A MIDlet that exits comes back here the same way, and the manager returns.
     */
    for (;;) {
        int64_t session_start = esp_timer_get_time();
        long    session_slices = 0;
        int     r;

        for (;;) {
            /*
             * Keys and the heartbeat are core 1's now, where there is one. poll() is a
             * no-op then; where there is not, it runs them here exactly as before.
             */
            vkvm_core1_poll();
            vkvm_mailbox_drain();
            /* Once every 2000 slices, the same cadence as the frame report. Cheap, and it
             * is the only way to tell a blocked pump from a silent amplifier. */
            if (slices % 2000 == 0) {
                vkvm_audio_report();
            }
            /* Still on this core: the I2C driver's behaviour across cores is not
             * something this project has measured, and the GPIO keys are the ones whose
             * debounce needed real time. */
            vkvm_keypad_poll();
            /*
             * Turn a finished clip into END_OF_MEDIA. On the VM core, because the audio
             * core is forbidden to call MIDP -- docs/AUDIO.md rule 1. Costs one load when
             * nothing is playing.
             */
            vkvm_media_poll();
            /*
             * The network's pending work, on the thread that drives the slices. A null check
             * where no network implementation is compiled in, which is every target but
             * Linux today -- and here anyway, because a driver that forgets it deadlocks the
             * VM the moment one is: see wait_for_work in javacall/implementation/midp/main.c.
             */
            vkvm_net_poll();
            r = javanotify_vm_timeslice();
            /*
             * Only when core 1 did not take it. Beating from both would be twice the rate
             * and, worse, would hide the very failure this is here to show.
             */
            if (!vkvm_core1_running()) {
                vkvm_led_beat();
            }
            session_slices++;

            if (++slices % 2000 == 0) {
                /* Slices and frames together. Slices alone say the VM is being driven;
                 * frames say the MIDlet is still drawing, which is the question. */
                long long          ms = (esp_timer_get_time() - t0) / 1000;
                unsigned long long busy = 0, bytes = 0;

                vkvm_lcd_stats(&busy, &bytes);
                {
                    unsigned long q = 0, f = 0, r = 0, sh = 0;

                    vkvm_lcd_tx_stats(&q, &f, &r, &sh);
                    {
                        unsigned long long it = 0, ov = 0, dr = 0;

                        vkvm_core1_stats(&it, &ov, &dr);
                        printf("[vkvm] core1: %llu passes, %llu overruns, %llu dropped\n",
                               it, ov, dr);
                    }
                    {
                        int         at = -1;
                        const char *why = vkvm_lcd_tx_error(&at);

                        printf("[vkvm] panel tx: %lu queued, %lu refused, %lu reaped, "
                               "%lu short -- %s at chunk %d\n", q, f, r, sh, why, at);
                    }
                }
                /*
                 * The panel's share of wall time, which is the number that decides whether
                 * moving the transfer off this core would buy anything. The transfer
                 * blocks: there is one frame buffer and the VM must not redraw it while it
                 * is being read, so this is time the interpreter did not get.
                 */
                printf("[vkvm] %ld slices, %lu frames, %lldms (%.1f fps), "
                       "panel %llums (%.0f%%, %llu KB), PSRAM %u free\n",
                       slices, vkvm_lcd_frames(), ms,
                       ms > 0 ? (double) vkvm_lcd_frames() * 1000.0 / (double) ms : 0.0,
                       busy / 1000,
                       ms > 0 ? (double) busy / 10.0 / (double) ms : 0.0,
                       bytes / 1024,
                       (unsigned) heap_caps_get_free_size(MALLOC_CAP_SPIRAM));
            }
            if (r == -2) {
                break;
            }
            if (r > 0) {
                /* The VM asked to be left alone for r milliseconds. Honouring it keeps the
                 * idle loop from spinning; ignoring it costs power and gains nothing. */
                vTaskDelay(pdMS_TO_TICKS(r > 20 ? 20 : r));
            } else {
                taskYIELD();
            }
        }

        {
            long long ran_ms = (esp_timer_get_time() - session_start) / 1000;

            printf("[vkvm] VM finished after %ld slices (%lldms)\n",
                   session_slices, ran_ms);

#ifndef VKVM_BOOT_AMS
            /* One MIDlet, nothing to go back to. */
            break;
#else
            /*
             * Stop if it is not going anywhere.
             *
             * A VM that ends immediately, twice running, is not switching applications --
             * it is failing to start one, and restarting it forever would hide that behind
             * a board that looks busy. 300ms is far below any real session, including the
             * manager's own first paint.
             */
            if (ran_ms < 300) {
                if (++quick_exits >= 2) {
                    printf("[vkvm] the VM keeps ending immediately; stopping so the "
                           "reason above stays readable\n");
                    break;
                }
            } else {
                quick_exits = 0;
            }
            if (!start_recorded_or_manager()) {
                break;
            }
#endif
        }
    }

    vkvm_led_set_stage(VKVM_LED_DONE);
    printf("[vkvm] done. Reset to run again.\n");
}
