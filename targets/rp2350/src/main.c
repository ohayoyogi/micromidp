/*
 * phoneME on an RP2350 -- first milestone: prove the toolchain and the logging layer.
 *
 * WHAT THIS DOES AND DOES NOT DO
 *
 * It prints, through javacall_print, which is the function every layer above it uses to
 * say anything. That is a smaller claim than "the VM runs", and it is the one worth making
 * first: it proves the whole stack cross-compiles for a Cortex-M33, links against the Pico
 * SDK, and that the port's own output path reaches a terminal. The VM's boot needs a
 * filesystem for jwc_properties.ini and the MIDlet, which this board does not have yet.
 *
 * WHY THE CLOCK LIVES HERE
 *
 * A bare newlib has no CLOCK_MONOTONIC: an MCU's notion of time is a hardware counter that
 * only the board's own code knows how to read. javacall/implementation/midp/time.c asks
 * the application for it through vkvm_platform_now_ms under VKVM_NO_THREADS, and this is
 * that answer.
 */

#include <stdio.h>
#include <unistd.h>     /* sbrk, for the C heap report at the end of boot */

#include "hardware/sync.h"      /* save_and_disable_interrupts, for the stack paint */
#include "pico/stdlib.h"
#include "pico/time.h"

#include "javacall_defs.h"
#include "javacall_logging.h"

#include "vkvm_net.h"
#include "vkvm_log.h"
#include "vkvm_platform.h"
#include "vkvm_video.h"
#include "vkvm_javacall.h"
#include "vkvm_path.h"
#include "vkvm_fs.h"
#include "vkvm_led.h"
#include "vkvm_lcd.h"
#include "vkvm_keys.h"
#include "vkvm_ams.h"
#include "vkvm_psram.h"
#include "vkvm_keypad.h"
#include "vkvm_pinwalk.h"
#include "vkvm_audio.h"
#include "vkvm_audio_synth.h"
#include "vkvm_core1.h"
#include "vkvm_media.h"
#include "vkvm_watchdog.h"
#include "vkvm_font.h"
/* The board file, for VKVM_HEAP_KB and VKVM_POOL_KB. The drivers each pull this in for
 * their own pins; main.c needs it now that the VM's two sizes live there too. */
#include "vkvm_pins.h"

#include "javacall_properties.h"
#include "javacall_lifecycle.h"

#ifdef VKVM_BOOT_AMS
#include <string.h>
/* MIDP's own headers, not javacall's: the suite the manager recorded, and the id-to-text
 * conversion. midpGetNextSuiteToRun is a microMIDP extension in the phoneME source. */
#include <midpCommandState.h>
#include <suitestore_common.h>
#endif

/* Declared by CLDC; not in any javacall header. */
extern void JVM_Initialize(void);

#define STORAGE_ROOT "/vkvm"
#define CONFIG_ROOT  "/vkvm/lib"

/* Stringify, so the board file's numbers can reach argv and a property value. */
#define VKVM_STR_(x) #x
#define VKVM_STR(x)  VKVM_STR_(x)

/* MCU builds have no environment. Install the one pack selected at compile time before
 * MIDP initializes Font/FontMetrics, so the first Java query observes the native metrics. */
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
 * 176x220: a real Series 40 screen size, and the one StarRaid was clipped against at
 * 128x128. Raised now that a MIDlet has been seen to run -- this project's rule for the
 * smaller number was "until then", not "always".
 *
 * The frame buffer is RAM, and it is the only piece of this board's budget that is a
 * choice rather than a measurement. The rest is fixed: the VM's pool is 288KB
 * (HeapCapacity256K plus the measured 32KB overhead), its static state plus stack is
 * 113KB (measured with arm-none-eabi-size), and the chip has 520KB total. That leaves
 * 119KB for the screen; 176x220 takes 77KB of it, for 43KB to spare. The 240x320 the
 * panel is physically capable of would take 150KB and not fit without cutting the heap
 * that real MIDlets were measured to need (docs/BACKLOG.md, the heap-floor table).
 */
/* Overridable, because a smaller panel needs a smaller canvas: an ST7735S module is
 * 128x160 and asking MIDP for 176x220 on one would draw most of the screen off the glass.
 * Set with -DVKVM_SCREEN=128x160; the CMakeLists checks the shape. */
#ifndef SCREEN_W
#define SCREEN_W 176
#endif
#ifndef SCREEN_H
#define SCREEN_H 220
#endif

/*
 * The sample rate, which is also what sets BCLK: 22050 x 32 x 2 slots is 1.41 MHz. It has
 * to agree with the one audio_synth.c builds the synthesiser at, and both take this default
 * from the same number for that reason.
 */
#ifndef VKVM_AUDIO_RATE
#define VKVM_AUDIO_RATE 22050
#endif

/*
 * CORE 0'S STACK, MEASURED RATHER THAN ASSUMED.
 *
 * PICO_STACK_SIZE is 32KB here because the C interpreter turns every Java call into a C
 * call and the SDK's 2KB default failed -- the VM started, ran, and then could not install
 * a suite. 32KB was the number that stopped the failure. It has never been the number the
 * interpreter needs.
 *
 * That matters more than it looks. The C heap may only grow to __StackBottom, and
 * __StackBottom is __StackTop minus PICO_STACK_SIZE, so EVERY UNUSED BYTE OF THE STACK IS A
 * BYTE THE HEAP CANNOT HAVE. On this board the heap is where the VM's pool, the frame
 * buffer and the panel's staging buffer all come from, and the staging buffer is the
 * difference between a full-screen repaint costing 0.4ms and costing 19ms.
 *
 * So it is painted and read back, the same way core 1's is. The answer is a number in the
 * boot log, and lowering PICO_STACK_SIZE by what it says is free memory.
 *
 * PAINTED WITH INTERRUPTS OFF, and stopping well short of the current stack pointer: an
 * interrupt pushes its frame BELOW sp, so painting up to sp would scribble on a frame that
 * is about to be returned into. The slack is generous because this runs once.
 */
#define CORE0_PAINT 0xc0c0c0c0u

/*
 * Declared as arrays, not as chars.
 *
 * `extern char __StackBottom;` makes the symbol a one-byte object as far as the compiler is
 * concerned, so the paint loop below -- which it turns into a memset -- draws
 * "writing 4 or more bytes into a region of size 1". The warning is right about what it can
 * see and wrong about the program; an unsized array says what a linker symbol actually is.
 */
extern char __StackBottom[], __StackTop[];

static void paint_core0_stack(void) {
    uint32_t   *p = (uint32_t *) (void *) __StackBottom;
    uint32_t   *sp;
    uint32_t    ints;

    __asm volatile ("mov %0, sp" : "=r" (sp));
    ints = save_and_disable_interrupts();
    while (p + 256 < sp) {          /* 1KB of slack below the live frame */
        *p++ = CORE0_PAINT;
    }
    restore_interrupts(ints);
}

static int core0_stack_used(void) {
    uint32_t   *p   = (uint32_t *) (void *) __StackBottom;
    uint32_t   *top = (uint32_t *) (void *) __StackTop;

    while (p < top && *p == CORE0_PAINT) {
        p++;
    }
    return (int) ((char *) top - (char *) p);
}

/*
 * WHAT THIS IMAGE WAS BUILT WITH, PRINTED AS THE COMPILER SAW IT.
 *
 * Four settings in one week reached the build, or did not, without anybody noticing:
 *
 *   VKVM_PANEL_BAUD   deleted by its own cache entry; the board asked for 62.5 MHz and got 32
 *   VKVM_HEAP_KB      passed on the command line and redefined by the board header
 *   VKVM_AUDIO        added to the CMakeLists and not to the script that forwards options
 *   PANEL_MADCTL      documented as an override, #defined unconditionally, never applied
 *
 * ALL FOUR WERE CAUGHT BY THE BOARD PRINTING A VALUE IT ACTUALLY HELD, and every one had
 * already cost a hardware round trip by then. So the configuration is now reported on the
 * way up rather than inferred from behaviour.
 *
 * THE VALUES ARE THE MACROS, NOT WHAT CMAKE PASSED, and that distinction is the whole
 * point. Reporting the CMake side would have shown VKVM_HEAP_KB=256 in the exact build
 * that ran a 208KB heap -- the header redefined it afterwards, and only the preprocessor
 * knows who won.
 *
 * WHAT IS NOT HERE lives where its macros do and says so itself: the panel reports its
 * controller, geometry and clock from panel.c once the canvas is known, and the audio its
 * rate, slot width and block size from audio.c when the device opens. Both already carry
 * the "[vkvm]" prefix, so grepping the log for one word still collects the lot.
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
    printf("[vkvm] build: flash %d KB, filesystem from %d KB\n",
           VKVM_FLASH_KB, VKVM_FS_OFFSET / 1024);
    /*
     * Audio is named even when it is absent, because "no sound" is a configuration here
     * rather than a fault -- and a silent board that says nothing about why is the one
     * people file bugs against.
     */
    printf("[vkvm] build: audio %s, core 1 stack %d, stack guards %s\n",
           VKVM_HAS_AUDIO ? "on" : "off",
           PICO_CORE1_STACK_SIZE,
           PICO_USE_STACK_GUARDS ? "on" : "off");
}

/*
 * The two hooks a board with no operating system owes the port. See vkvm_platform.h.
 */

javacall_int64 vkvm_platform_now_ms(void) {
    return (javacall_int64) (time_us_64() / 1000);
}

void vkvm_platform_sleep_ms(int ms) {
    /* sleep_ms, not a spin on the clock: the SDK's version puts the core into WFE until a
     * timer alarm fires, and the VM sleeps whenever the MIDlet has nothing to do -- which
     * on a menu screen is most of the time. */
    if (ms > 0) {
        sleep_ms((uint32_t) ms);
    }
}

/*
 * Install first, then run. Two VM sessions, exactly as the libretro core does it.
 *
 * The first attempt passed the jar's path straight to runMidlet, which is a real path in
 * that program -- argv[1] that is not a suite ID is added to the classpath and run without
 * installing -- and runMidlet.c calls it "useful for internal test and development
 * purposes". On this board it reached MIDP and got "Could not find the first MIDlet": the
 * suite has no properties because nothing read the manifest.
 *
 * Installing is the path the Vita has been using since it worked, and it is also what the
 * device does: a suite gets a home, an ID and somewhere to keep its RMS.
 */

/* The property database has to be loaded before EVERY session: the VM's shutdown calls
 * javacall_finalize_configurations() and throws it away, so the session after an install
 * would start with nothing and die reporting one missing property rather than none. */
static int load_properties(void) {
    char path[192];

    snprintf(path, sizeof(path), "%s/jwc_properties.ini", CONFIG_ROOT);
    return vkvm_ams_load_properties(path, VKVM_POOL_KB);
}

/* Drive slices until the session ends. Returns the number run. */
static long run_session(const char *what, long limit) {
    long slices = 0;

    for (;;) {
        int r;

        vkvm_timers_poll();
        /* Where core 1's findings become MIDP events, and the only place they may. See the
         * rule at the top of vkvm_core1.h. */
        vkvm_mailbox_drain();
        /*
         * The network's pending work, on the thread that drives the slices. A null check
         * where no network implementation is compiled in, which is every target but
         * Linux today -- and here anyway, because a driver that forgets it deadlocks the
         * VM the moment one is: see wait_for_work in javacall/implementation/midp/main.c.
         */
        vkvm_net_poll();
        r = javanotify_vm_timeslice();
        slices++;
        if (r == -2) {
            printf("[vkvm] %s finished after %ld slices (%d ms)\n",
                   what, slices, (int) vkvm_platform_now_ms());
            return slices;
        }
        /* The heartbeat, and the key scan with it. This does nothing when core 1 has them
         * -- beating from both cores would be twice the rate and would hide the very
         * failure the heartbeat exists to show. */
        vkvm_core1_poll();
        if (limit > 0 && slices >= limit) {
            printf("[vkvm] %s did not finish in %ld slices\n", what, limit);
            return slices;
        }
        if (r > 0) {
            vkvm_platform_sleep_ms(r > 20 ? 20 : r);
        }
    }
}

/*
 * THE APPLICATION MANAGER, WHICH NO RP2350 COULD RUN UNTIL NOW
 *
 * Three things stood in the way, and this file's earlier comment named only some of them.
 * Recorded together because the list is the useful part:
 *
 *   1. ICONS. The manager reads them from the suite store, not from lib/, and a static
 *      initialiser throws NullPointerException before it has a screen if they are missing
 *      -- so the failure arrives as a stack trace from a class with nothing to do with
 *      icons. seed_manager() below copies the twelve it needs.
 *
 *      AN EARLIER VERSION OF THIS COMMENT SAID THEY DO NOT FIT. THEY DO. It cited 156KB
 *      against 132KB free; 156KB is the whole appdb directory and 100KB of that is two
 *      splash screens nothing loads. The twelve come to 25KB. Measured 2026-08-26.
 *
 *   2. SOFT KEYS. Its menus live on them, and the verified board wires five keys with no
 *      pins left. Not a software problem and not fixable in software: on that board those
 *      two pins do not exist. The RP2350B boards have 48 GPIO and wire both.
 *
 *   3. FLASH. Not for the icons -- see above -- but the 2MB board leaves about 24KB
 *      between the program and the filesystem, and the manager's path drags in more of
 *      MIDP than a single-MIDlet boot does.
 *
 * So this is not code that was missing; it is code that had no board to run on. Which is
 * why it is compiled in only when asked for (VKVM_BOOT_MODE=ams) and why the default is
 * still the single-MIDlet boot: a board without soft keys can build it and never use it.
 */

static int install_suite(const char *url) {
    char *argv[VKVM_AMS_MAX_ARGV];
    int   argc;

    if (!load_properties()) {
        return 0;
    }
    argc = vkvm_ams_argv_install(argv, VKVM_HEAP_KB, url);

    printf("[vkvm] installing %s\n", url);
    vkvm_led_set_stage(VKVM_LED_INSTALL);
    JVM_Initialize();
    javanotify_start_java_with_arbitrary_args(argc, argv);
    run_session("install", 20000);
    return 1;
}

#ifdef VKVM_BOOT_AMS
/*
 * The manager's own resources, copied out of appdb/ into the suite store where it looks.
 * See the list of three obstacles above; this is the first of them.
 */
static void seed_manager(void) {
    char appdb[192];

    snprintf(appdb, sizeof(appdb), "%s/appdb", STORAGE_ROOT);
    vkvm_ams_seed_manager(appdb, STORAGE_ROOT);
}

/*
 * Install every JAR or KJX the content manifest names.
 *
 * apps.txt is written by scripts/build-content.sh and lists one filename per line. A
 * directory listing would do the same job -- littlefs, unlike SPIFFS, has real directories
 * -- but a file naming what shipped says what was MEANT to be there, which a listing of
 * whatever happens to be present does not.
 *
 * Each installation uses its own VM session: the installer runs as a MIDlet and the VM
 * does not survive it.
 */
static int install_all(void) {
    char  manifest[192];
    char  line[128];
    FILE *f;
    int   n = 0;

    snprintf(manifest, sizeof(manifest), "%s/apps.txt", STORAGE_ROOT);
    f = fopen(manifest, "r");
    if (f == NULL) {
        printf("[vkvm] no %s -- nothing to install\n", manifest);
        return 0;
    }
    while (fgets(line, sizeof(line), f) != NULL) {
        char  url[192];
        char *nl = strpbrk(line, "\r\n");

        if (nl != NULL) {
            *nl = '\0';
        }
        if (line[0] == '\0' || line[0] == '#') {
            continue;
        }
        /* Four slashes; see install_suite(). */
        snprintf(url, sizeof(url), "file:///%s/%s", STORAGE_ROOT, line);
        if (install_suite(url)) {
            n++;
        }
    }
    fclose(f);
    printf("[vkvm] installed %d suite(s)\n", n);
    return n;
}

static int start_manager(void) {
    char       *argv[VKVM_AMS_MAX_ARGV];
    static char jad[192];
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

/*
 * Start whatever MIDP recorded, or the manager if it recorded nothing.
 *
 * This is the half of the VM-cycling mechanism that lives outside the VM. MIDP's own
 * master-mode loop does exactly this (midp_run.c, the do/while on commandState->suiteId);
 * in slave mode that loop cannot work, because midpRunVm returns as soon as JVM_Start has
 * set things up rather than blocking until the VM ends.
 *
 * Passing the manager's arguments again would not do: midp_run.c writes argv into the
 * command state unconditionally, so restarting with "-1 Manager" overwrites the very
 * selection being acted on and the manager reappears as though the key did nothing.
 */
static int start_recorded_or_manager(void) {
    /*
     * NOT commandState->suiteId. By the time we can look, the state has been finalized and
     * midpGetCommandState() has zeroed it -- correct right up to that point and gone a
     * moment early. Master mode never sees this because its cycling loop reads the state
     * before anything is finalized. midpGetNextSuiteToRun() is the copy taken as MIDP
     * saved it (see midpCommandState.c in the directly managed phoneME source).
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
    /* midp_suiteid2chars returns MIDP's own buffer; argv outlives this call. */
    snprintf(id, sizeof(id), "%s", midp_suiteid2chars(next));
    argc = vkvm_ams_argv_suite(argv, VKVM_HEAP_KB, id);

    printf("[vkvm] MIDP recorded suite %s; starting it\n", id);
    vkvm_led_set_stage(VKVM_LED_RUNNING);
    JVM_Initialize();
    javanotify_start_java_with_arbitrary_args(argc, argv);
    return 1;
}

#endif  /* VKVM_BOOT_AMS */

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

/*
 * The second core, and everything that has to be in place before it may be started.
 *
 * ORDER IS LOAD-BEARING HERE, in both directions:
 *
 *   before core 1   every job has to be registered, because the table is fixed once the
 *                   loop is running so that it needs no lock. The audio driver registers
 *                   its own refill inside vkvm_audio_open(), which is why the sound is
 *                   opened here rather than when a MIDlet first asks for it.
 *   before flash    the caller mounts a filesystem and installs suites immediately after
 *                   this returns, and every one of those writes parks core 1. The lockout
 *                   has to be armed first; vkvm_core1_start() waits for it.
 *
 * AND THE HEARTBEAT IS THE POINT OF ALL OF IT. Called from the slice loop it stops when the
 * VM stops -- at the one moment anybody needs it, a hung board and a working board look
 * identical. On core 1 it keeps going, and the stillness of the SCREEN becomes the signal
 * instead. samples/HangMIDlet.java is the test.
 */
static void start_core1_and_audio(void) {
    vkvm_core1_add(core1_heartbeat, NULL, 20000, "heartbeat");
    /* 5ms, so the debounce counts milliseconds. It used to count SLICES, which is not a
     * unit of time -- a slice is however long the interpreter took. */
    vkvm_core1_add(core1_keys, NULL, 5000, "keys");
    /*
     * And the watchdog, which is the only job here that exists to report on the OTHER core.
     * A quarter of a second is far finer than it needs -- it declares nothing until three
     * seconds have passed -- and it costs a comparison.
     */
    vkvm_core1_add(vkvm_vm_stall_watch, NULL, 250000, "stall");

    /*
     * Sound, opened at startup rather than on demand, so that a wiring fault is reported
     * here beside the other subsystems instead of at the moment a game tries to play
     * something -- by then there is a MIDlet on the screen and the failure looks like the
     * MIDlet's.
     *
     * A board with no amplifier takes the same path and ends up merely silent. That is not
     * a failure to boot (rule 6 in docs/AUDIO.md), and it is the state every RP2350 board
     * was in until now.
     */
#ifdef VKVM_AUDIO_TONE_HZ
    /*
     * The diagnostic build: one tone, for ever. It takes the sink and never gives it back,
     * so MIDlets are silent -- which is the point. It answers "does the amplifier work at
     * all" with nothing above it that could be at fault, and it is how the wiring gets
     * checked before anybody tries to judge a synthesiser by ear.
     */
    if (vkvm_audio_open(VKVM_AUDIO_RATE, 1, 40) == 0) {
        vkvm_audio_tone_start(VKVM_AUDIO_RATE, VKVM_AUDIO_TONE_HZ, 40);
        printf("[vkvm] audio: playing %d Hz until reset (VKVM_AUDIO_TONE_HZ); "
               "MIDlet audio is disabled in this build\n", VKVM_AUDIO_TONE_HZ);
    }
    vkvm_media_attach(NULL);
#else
    vkvm_audio_synth_start();
#endif

    vkvm_core1_start();
}

int main(void) {
    int  i;
    long slices = 0;

    paint_core0_stack();
    stdio_init_all();
    vkvm_led_init();
    vkvm_lcd_init();
    vkvm_keys_init();
    /* Not fatal: a board with no expander keeps its seven GPIO keys and says so once. */
#ifdef VKVM_KEYPAD_ADDR
    vkvm_keypad_init(VKVM_KEYPAD_ADDR);
#endif

    /*
     * USB CDC takes a moment to enumerate, and anything printed before the host has opened
     * the port is gone. Waiting for a connection would hang a board running standalone, so
     * this waits a bounded time instead -- long enough to catch the first line when
     * somebody is watching, short enough not to matter when nobody is.
     */
    for (i = 0; i < 30 && !stdio_usb_connected(); i++) {
        sleep_ms(100);
    }

    printf("\n[vkvm] phoneME on RP2350 -- stdout milestone\n");
    build_banner();

#ifdef VKVM_PIN_WALK
    vkvm_pinwalk();             /* never returns */
#endif

    /*
     * Through javacall_print, not printf. printf proves the SDK works; this proves the
     * port's own logging layer was compiled for this chip and reached the terminal, which
     * is the thing that has to work before any diagnosis of anything else is possible.
     */
    javacall_print("[vkvm] javacall_print works\n");
    vkvm_log_printf("[vkvm] vkvm_log_printf works: uptime %d ms\n",
                    (int) vkvm_platform_now_ms());

    /* Before anything wants memory, and before the filesystem so its result is next to the
     * other one-line facts about this board. Reports 0 on a board without the part. */
    vkvm_psram_init();

    start_core1_and_audio();

    if (vkvm_fs_mount() != 0) {
        vkvm_led_set_stage(VKVM_LED_FAILED);
        printf("[vkvm] no filesystem; stopping\n");
        for (;;) {
            sleep_ms(1000);
        }
    }
    vkvm_led_set_stage(VKVM_LED_FS);
    vkvm_fs_report();
    vkvm_fs_list("/");
    vkvm_fs_list(STORAGE_ROOT);

    vkvm_set_config_root(CONFIG_ROOT);
    vkvm_set_storage_root(STORAGE_ROOT);
    vkvm_set_screen_size(SCREEN_W, SCREEN_H);
    /* The panel, in place of the built-in framebuffer sink. Must be installed before the
     * VM starts: MIDP asks for the screen once, on the way up. */
    vkvm_set_present(vkvm_lcd_present, NULL);
    load_compiled_font();

    {
        char  suites[192];
        FILE *f;
        int   ok;

        snprintf(suites, sizeof(suites), "%s/_suites.dat", STORAGE_ROOT);
        f = fopen(suites, "rb");
        if (f != NULL) {
            fclose(f);
            printf("[vkvm] already installed\n");
        } else {
#ifdef VKVM_BOOT_AMS
            seed_manager();
            ok = install_all() > 0;
#else
            char url[128];
            vkvm_ams_boot_content_url(url, sizeof(url), STORAGE_ROOT);
            ok = install_suite(url) != 0;
#endif
            if (!ok) {
                for (;;) {
                    sleep_ms(1000);
                    printf("[vkvm] halted %d s\n", (int) (vkvm_platform_now_ms() / 1000));
                }
            }
        }
    }

#ifdef VKVM_BOOT_AMS
    if (!start_manager()) {
#else
    if (!start_midlet()) {
#endif
        vkvm_led_set_stage(VKVM_LED_FAILED);
        for (;;) {
            sleep_ms(1000);
            printf("[vkvm] halted %d s\n", (int) (vkvm_platform_now_ms() / 1000));
        }
    }

    /*
     * WHAT IS LEFT OF THE C HEAP, SAID OUT LOUD, ONCE EVERYTHING BIG HAS BEEN TAKEN.
     *
     * There are two heaps on this board and only one of them has ever had a number next to
     * it. The Java heap is reported everywhere; the C heap -- which the VM's pool and the
     * frame buffer are BOTH carved out of -- was invisible until it ran out, and then the
     * SDK's malloc said "*** PANIC *** Out of memory" with no file, no size, and no way to
     * tell which heap was meant. Sound cost this board 44KB of static RAM and the answer
     * was off by 7KB, which is a number nobody could see.
     *
     * AND THE CEILING IS NOT WHAT THE SDK SAYS. Its malloc will happily grow to
     * __StackLimit, which on this target is 24KB INSIDE core 0's stack: PICO_STACK_SIZE is
     * 32KB here because the C interpreter turns every Java call into a C call, and the
     * SDK's linker script assumes a stack that fits in the 4KB of SCRATCH_Y. So the real
     * ceiling is __StackBottom, and crossing it does not fail -- it corrupts, later,
     * somewhere else. That is the same arrangement that killed core 1, one layer down.
     */
    {
        void        *top  = sbrk(0);
        long         free = (long) (__StackBottom - (char *) top);

        printf("[vkvm] ram: C heap to %p, core 0 stack from %p, %ld bytes between them\n",
               top, (void *) __StackBottom, free);
        /*
         * And how much of that stack is real. Every byte of PICO_STACK_SIZE that the
         * interpreter never touches is a byte the heap above is not allowed to use.
         */
        printf("[vkvm] ram: core 0 stack %d of %d bytes used so far\n",
               core0_stack_used(), (int) (__StackTop - __StackBottom));
        if (free < 0) {
            printf("[vkvm] ram: THE HEAP IS INSIDE THE STACK by %ld bytes. Lower "
                   "VKVM_HEAP_KB or VKVM_SCREEN; this corrupts rather than fails\n", -free);
        } else if (free < 16 * 1024) {
            printf("[vkvm] ram: under 16 KB of slack -- the VM allocates as it runs, and "
                   "running out is a malloc panic with no context\n");
        }
    }

    printf("[vkvm] booted in %d ms; entering the slice loop\n",
           (int) vkvm_platform_now_ms());

    /*
     * Slave mode: one slice per call, the same loop the libretro core runs. There is no VM
     * thread and no scheduler to share the chip with, which is the property that lets this
     * stack fit a microcontroller at all.
     *
     * AND, IN AMS MODE, START THE VM AGAIN WHEN IT ENDS.
     *
     * That outer loop is not a nicety, it is how a single-isolate MIDP switches
     * applications. phoneME's own SVM manager says so where it launches something:
     *
     *     Give the new MIDlet the screen by destroy our self, because we are running
     *     in a limited VM and must restart the VM let the select suite run.
     *
     * So selecting an entry does not run it in place. The manager records what to run
     * next, records itself to run after that, and exits -- and the native side is expected
     * to start the VM again, at which point MIDP honours what was recorded. Without the
     * restart, pressing select looks like it does nothing: the VM quietly ends and the
     * board sits there. Which is exactly what happened on the ESP32-S3.
     *
     * A MIDlet that exits comes back the same way, and the manager returns.
     */
    for (;;) {
    int  session_start = (int) vkvm_platform_now_ms();
    long session_slices = 0;
#ifdef VKVM_BOOT_AMS
    static int quick_exits = 0;
#endif

    for (;;) {
        int r;

        vkvm_timers_poll();
        /*
         * Core 1's findings, turned into MIDP events on the core that owns the VM. The one
         * place javanotify_* may be called on their behalf; see vkvm_core1.h.
         *
         * The keypad stays here and is not a core-1 job, because it does not go through the
         * mailbox at all -- keypad.c calls vkvm_send_key() directly, which is correct
         * exactly as long as it runs on this core. Moving it would make two producers of a
         * single-producer ring.
         */
        vkvm_mailbox_drain();
        vkvm_vm_mark("keypad");
        vkvm_keypad_poll();
        /*
         * Turn a finished clip into END_OF_MEDIA. On the VM core, because the audio side
         * must not call MIDP -- the synthesiser knows the clip ended, and this is where
         * that fact is allowed to become a Java event.
         */
        vkvm_vm_mark("media poll");
        vkvm_media_poll();
        /* The breadcrumb that matters: everything MIDP does, including every javacall the
         * VM makes, happens inside this one call. "timeslice" in a stall report means the
         * fault is above this file. */
        vkvm_vm_mark("timeslice");
        /*
         * The network's pending work, on the thread that drives the slices. A null check
         * where no network implementation is compiled in, which is every target but
         * Linux today -- and here anyway, because a driver that forgets it deadlocks the
         * VM the moment one is: see wait_for_work in javacall/implementation/midp/main.c.
         */
        vkvm_net_poll();
        r = javanotify_vm_timeslice();
        /* No-ops when core 1 has the heartbeat and the key scan, which is the usual case. */
        vkvm_core1_poll();
        session_slices++;
        if (++slices % 2000 == 0) {
            {
                /* Slices and frames together. Slices alone say the VM is being driven;
                 * frames say the MIDlet is still drawing, which is the question. */
                int                ms = (int) vkvm_platform_now_ms();
                unsigned long long busy = 0, bytes = 0;

                vkvm_lcd_stats(&busy, &bytes);
                /*
                 * The panel's share of wall time. The transfer blocks -- there is one
                 * frame buffer and the VM must not redraw it mid-transfer -- so this is
                 * time the interpreter did not get, and it decides whether moving the
                 * transfer anywhere else would buy anything.
                 */
                printf("[vkvm] %ld slices, %lu frames, %d ms (%.1f fps), "
                       "panel %llu ms (%.0f%%, %llu KB)\n",
                       slices, vkvm_lcd_frames(), ms,
                       ms > 0 ? (double) vkvm_lcd_frames() * 1000.0 / ms : 0.0,
                       busy / 1000,
                       ms > 0 ? (double) busy / 10.0 / ms : 0.0,
                       bytes / 1024);
            }
            /*
             * And what the other core did with the same interval.
             *
             * Reported rather than left to be inferred, for the reason this project keeps
             * relearning: a second core that silently misses every deadline looks exactly
             * like one that is working, and audio that has stopped leaving sounds the same
             * over a serial cable as audio nobody asked for. Underruns and overruns are the
             * deliverable here, not a nicety -- docs/AUDIO.md rule 4.
             */
            vkvm_audio_report();
            {
                unsigned long long it = 0, ov = 0, dr = 0;

                vkvm_core1_stats(&it, &ov, &dr);
                /*
                 * The stack figure is here because of how core 1 died the first time:
                 * silently, with the first complaint arriving from MIDP about a file. A
                 * number that creeps towards the size is a warning; the alternative is
                 * finding out when it has already happened.
                 */
                printf("[vkvm] core1: %s, %llu passes, %llu overruns, %llu dropped, "
                       "stack %d; core 0 stack %d\n",
                       vkvm_core1_running() ? "on core 1" : "on the VM core (fallback)",
                       it, ov, dr, vkvm_core1_stack_used(), core0_stack_used());
            }
        }
        if (r == -2) {
            break;
        }
        if (r > 0) {
            vkvm_platform_sleep_ms(r > 20 ? 20 : r);
        }
    }

    {
        int ran_ms = (int) vkvm_platform_now_ms() - session_start;

        printf("[vkvm] VM finished after %ld slices (%d ms)\n", session_slices, ran_ms);

#ifndef VKVM_BOOT_AMS
        /* One MIDlet, nothing to go back to. */
        break;
#else
        /*
         * Stop if it is not going anywhere.
         *
         * A VM that ends immediately, twice running, is not switching applications -- it
         * is failing to start one, and restarting forever would hide that behind a board
         * that looks busy. 300ms is far below any real session, the manager's own first
         * paint included.
         */
        if (ran_ms < 300) {
            if (++quick_exits >= 2) {
                printf("[vkvm] the VM keeps ending immediately; stopping so the reason "
                       "above stays readable\n");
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
    printf("[vkvm] done; reset to run again\n");
    for (;;) {
        sleep_ms(1000);
    }
}
