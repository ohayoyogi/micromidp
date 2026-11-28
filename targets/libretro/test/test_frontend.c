/*
 * A libretro frontend just big enough to drive the vitakvm core on the desktop.
 *
 * RetroArch is not available here, and the Vita build cannot be run at all in this
 * environment, so without something like this "the core builds" would be the entire
 * claim. This loads the .so exactly as a frontend does -- dlopen, wire the five
 * callbacks, retro_init, retro_load_game, then call retro_run at 60 Hz -- and reports
 * what actually came back.
 *
 * It deliberately implements only the environment commands the core asks for, so an
 * unhandled one shows up as a warning rather than being silently accepted.
 *
 * usage: test_frontend <core.so> <system-dir> <content.jar> [frames] [loops] [content2.jar]
 *
 * "loops" repeats load_game/run/unload_game inside one dlopen, which is what a frontend
 * does when the user closes content and opens something else. That path is worth
 * exercising separately: miniJVM keeps a process-global g_jvm, and MIDPath's exit runs
 * through System.exit, so a second VM in the same process is not obviously safe.
 * With content2.jar, later loops load that second path and exercise a real content switch.
 * VITAKVM_RESET_AT requests one retro_reset at that frame in every loop.
 */

#include <dlfcn.h>
#include <stdarg.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#include "libretro.h"

static const char *g_system_dir;

/* scripted input: {first frame, last frame, joypad id} */
struct press { int from, to, id; };
struct key_press { int from, to; unsigned keycode; uint32_t character; };

/*
 * The default script, and a way to replace it without rebuilding.
 *
 *   VITAKVM_KEYS="200:down,240:down,280:b"
 *
 * Each entry presses that button at that frame and holds it five frames. Without the
 * variable the three below are used, which is what most runs want.
 *
 * It exists because anything needing MORE THAN A FEW PRESSES -- walking down a menu until
 * something goes wrong, which is the shape of most reports about the application manager --
 * otherwise means editing and rebuilding this file. That puts reproducing a bug report out
 * of reach of the person who filed it, and out of reach of a script.
 */
#define MAX_SCRIPT 64
static struct press SCRIPT[MAX_SCRIPT] = {
    {120, 124, RETRO_DEVICE_ID_JOYPAD_DOWN},
    {150, 154, RETRO_DEVICE_ID_JOYPAD_DOWN},
    {240, 244, RETRO_DEVICE_ID_JOYPAD_B},
};
static size_t N_SCRIPT = 3;
static struct key_press KEY_SCRIPT[MAX_SCRIPT];
static size_t N_KEY_SCRIPT;
static retro_keyboard_event_t keyboard_cb;
static int g_frame;
static int reset_at = -1;

static int key_id(const char *name) {
    if (!strcmp(name, "up"))     { return RETRO_DEVICE_ID_JOYPAD_UP; }
    if (!strcmp(name, "down"))   { return RETRO_DEVICE_ID_JOYPAD_DOWN; }
    if (!strcmp(name, "left"))   { return RETRO_DEVICE_ID_JOYPAD_LEFT; }
    if (!strcmp(name, "right"))  { return RETRO_DEVICE_ID_JOYPAD_RIGHT; }
    if (!strcmp(name, "a"))      { return RETRO_DEVICE_ID_JOYPAD_A; }
    if (!strcmp(name, "b"))      { return RETRO_DEVICE_ID_JOYPAD_B; }
    if (!strcmp(name, "x"))      { return RETRO_DEVICE_ID_JOYPAD_X; }
    if (!strcmp(name, "y"))      { return RETRO_DEVICE_ID_JOYPAD_Y; }
    if (!strcmp(name, "start"))  { return RETRO_DEVICE_ID_JOYPAD_START; }
    if (!strcmp(name, "select")) { return RETRO_DEVICE_ID_JOYPAD_SELECT; }
    return -1;
}

static int keyboard_key(const char *name, unsigned *keycode, uint32_t *character) {
    *character = 0;
    if (!strcmp(name, "up")) *keycode = RETROK_UP;
    else if (!strcmp(name, "down")) *keycode = RETROK_DOWN;
    else if (!strcmp(name, "left")) *keycode = RETROK_LEFT;
    else if (!strcmp(name, "right")) *keycode = RETROK_RIGHT;
    else if (!strcmp(name, "return")) *keycode = RETROK_RETURN;
    else if (!strcmp(name, "kp_enter")) *keycode = RETROK_KP_ENTER;
    else if (!strcmp(name, "backspace")) *keycode = RETROK_BACKSPACE;
    else if (!strcmp(name, "f1")) *keycode = RETROK_F1;
    else if (!strcmp(name, "f2")) *keycode = RETROK_F2;
    else if (!strcmp(name, "kp_multiply")) *keycode = RETROK_KP_MULTIPLY;
    else if (!strcmp(name, "kp_divide")) *keycode = RETROK_KP_DIVIDE;
    else if (!strcmp(name, "*")) { *keycode = RETROK_UNKNOWN; *character = '*'; }
    else if (!strcmp(name, "#")) { *keycode = RETROK_UNKNOWN; *character = '#'; }
    else if (strlen(name) == 1 && name[0] >= '0' && name[0] <= '9') {
        *keycode = RETROK_0 + (unsigned) (name[0] - '0');
    } else return 0;
    return 1;
}

static void load_script(void) {
    const char *spec = getenv("VITAKVM_KEYS");
    char  buf[1024];
    char *tok, *save = NULL;
    size_t n = 0;

    if (spec == NULL) {
        return;
    }
    snprintf(buf, sizeof(buf), "%s", spec);
    for (tok = strtok_r(buf, ",", &save); tok != NULL && n < MAX_SCRIPT;
         tok = strtok_r(NULL, ",", &save)) {
        char name[32];
        int  frame;

        if (sscanf(tok, "%d:%31s", &frame, name) != 2) {
            fprintf(stderr, "[FE] bad VITAKVM_KEYS entry \"%s\"\n", tok);
            continue;
        }
        if (key_id(name) < 0) {
            fprintf(stderr, "[FE] unknown key \"%s\"\n", name);
            continue;
        }
        SCRIPT[n].from = frame;
        SCRIPT[n].to   = frame + 4;
        SCRIPT[n].id   = key_id(name);
        n++;
    }
    N_SCRIPT = n;
    fprintf(stderr, "[FE] script: %lu presses from VITAKVM_KEYS\n", (unsigned long) n);
}

static void load_keyboard_script(void) {
    const char *spec = getenv("VITAKVM_KEYBOARD");
    char buf[1024], *tok, *save = NULL;
    size_t n = 0;
    if (!spec) return;
    snprintf(buf, sizeof(buf), "%s", spec);
    for (tok = strtok_r(buf, ",", &save); tok && n < MAX_SCRIPT;
         tok = strtok_r(NULL, ",", &save)) {
        int frame;
        char name[32];
        if (sscanf(tok, "%d:%31s", &frame, name) != 2 ||
            !keyboard_key(name, &KEY_SCRIPT[n].keycode, &KEY_SCRIPT[n].character)) {
            fprintf(stderr, "[FE] bad VITAKVM_KEYBOARD entry \"%s\"\n", tok);
            continue;
        }
        KEY_SCRIPT[n].from = frame;
        KEY_SCRIPT[n].to = frame + 4;
        n++;
    }
    N_KEY_SCRIPT = n;
    fprintf(stderr, "[FE] script: %lu keyboard taps from VITAKVM_KEYBOARD\n", (unsigned long)n);
}

static void drive_keyboard_script(void) {
    size_t i;
    if (!keyboard_cb) return;
    for (i = 0; i < N_KEY_SCRIPT; i++) {
        if (g_frame == KEY_SCRIPT[i].from) {
            keyboard_cb(true, KEY_SCRIPT[i].keycode, KEY_SCRIPT[i].character, 0);
        } else if (g_frame == KEY_SCRIPT[i].to) {
            keyboard_cb(false, KEY_SCRIPT[i].keycode, 0, 0);
        }
    }
}

static int      g_video_calls = 0;
static int      g_real_frames = 0;
static unsigned g_last_sum = 0;
/* Which format the core asked for; both are accepted. Everything that reads pixels
 * branches on it. */
static enum retro_pixel_format g_pixel_format = RETRO_PIXEL_FORMAT_XRGB8888;
static int      g_changes = 0;
static unsigned g_geom_w, g_geom_h;
static int      g_first_midlet_frame = -1;

static void cb_log(enum retro_log_level level, const char *fmt, ...) {
    static const char *tag[] = {"DEBUG", "INFO ", "WARN ", "ERROR"};
    va_list ap;
    fprintf(stderr, "[core %s] ", tag[level <= RETRO_LOG_ERROR ? level : 1]);
    va_start(ap, fmt);
    vfprintf(stderr, fmt, ap);
    va_end(ap);
    fflush(stderr);
}

static bool cb_environment(unsigned cmd, void *data) {
    switch (cmd) {
    case RETRO_ENVIRONMENT_GET_LOG_INTERFACE:
        ((struct retro_log_callback *) data)->log = cb_log;
        return true;
    case RETRO_ENVIRONMENT_GET_SYSTEM_DIRECTORY:
        *(const char **) data = g_system_dir;
        return true;
    case RETRO_ENVIRONMENT_SET_PIXEL_FORMAT: {
        /*
         * Both cores' formats.
         *
         * The miniJVM core reports XRGB8888 because its own boot screen and font are
         * drawn in 32-bit; the phoneME core reports RGB565 because MIDP renders nothing
         * else and converting in the core would be work for no one's benefit. A frontend
         * that accepted only one of them would make this harness unable to run half the
         * project, so it accepts either and remembers which -- everything downstream that
         * reads pixels has to branch on it.
         */
        enum retro_pixel_format f = *(enum retro_pixel_format *) data;
        if (f != RETRO_PIXEL_FORMAT_XRGB8888 && f != RETRO_PIXEL_FORMAT_RGB565) {
            return false;
        }
        g_pixel_format = f;
        return true;
    }
    case RETRO_ENVIRONMENT_SET_SUPPORT_NO_GAME:
    case RETRO_ENVIRONMENT_SET_INPUT_DESCRIPTORS:
        return true;
    case RETRO_ENVIRONMENT_SET_KEYBOARD_CALLBACK:
        if (getenv("VITAKVM_KEYBOARD_CALLBACK") &&
            !strcmp(getenv("VITAKVM_KEYBOARD_CALLBACK"), "0")) {
            keyboard_cb = NULL;
            return false;
        }
        keyboard_cb = ((struct retro_keyboard_callback *) data)->callback;
        return true;
    case RETRO_ENVIRONMENT_SET_VARIABLES: {
        /* Just report them, so a run shows what the core offers and the declarations get
         * eyeballed without a RetroArch to hand. */
        const struct retro_variable *v = (const struct retro_variable *) data;
        for (; v && v->key; v++) {
            printf("[FE] core option %s = %s\n", v->key, v->value);
        }
        return true;
    }
    case RETRO_ENVIRONMENT_GET_VARIABLE: {
        /* Stand in for the RetroArch menu: VITAKVM_OPT_<key> in the environment sets an
         * option, so the override path can be exercised without a frontend. */
        struct retro_variable *v = (struct retro_variable *) data;
        static char name[128];
        const char *val;
        if (!v || !v->key) {
            return false;
        }
        snprintf(name, sizeof(name), "VITAKVM_OPT_%s", v->key);
        val = getenv(name);
        v->value = val;
        return val != NULL;
    }
    case RETRO_ENVIRONMENT_GET_SAVE_DIRECTORY:
        /* Deliberately unanswered unless asked for: exercises the core's fallback. */
        if (!getenv("VITAKVM_SAVE_DIR")) {
            return false;
        }
        *(const char **) data = getenv("VITAKVM_SAVE_DIR");
        return true;
    case RETRO_ENVIRONMENT_SET_SYSTEM_AV_INFO: {
        /* RetroArch copies this without comparing, reinitialises, and recomputes the
         * aspect -- which is why the core uses it once at load rather than SET_GEOMETRY.
         * Modelled here so the harness shows the same sequence a device would. */
        const struct retro_system_av_info *av = (const struct retro_system_av_info *) data;
        g_geom_w = av->geometry.base_width;
        g_geom_h = av->geometry.base_height;
        printf("[FE] SET_SYSTEM_AV_INFO %ux%u aspect %.3f\n",
               g_geom_w, g_geom_h, (double) av->geometry.aspect_ratio);
        return true;
    }
    case RETRO_ENVIRONMENT_SET_GEOMETRY: {
        struct retro_game_geometry *g = (struct retro_game_geometry *) data;
        g_geom_w = g->base_width;
        g_geom_h = g->base_height;
        printf("[FE] SET_GEOMETRY %ux%u\n", g_geom_w, g_geom_h);
        return true;
    }
    default:
        printf("[FE] unhandled environment cmd %u\n", cmd);
        return false;
    }
}

/* VITAKVM_DUMP=<n> writes frame n as a PPM, so the boot screen can actually be LOOKED
 * at. The font in core_video.c is hand-entered bitmap data and there is no Vita here to
 * check it on. */
static void dump_ppm(const void *px, unsigned w, unsigned h, size_t pitch) {
    const char *name = getenv("VITAKVM_DUMP_FILE");
    FILE *f = fopen(name ? name : "frame.ppm", "wb");
    unsigned y, x;
    if (!f) {
        return;
    }
    fprintf(f, "P6\n%u %u\n255\n", w, h);
    for (y = 0; y < h; y++) {
        const uint8_t *row = (const uint8_t *) px + y * pitch;
        for (x = 0; x < w; x++) {
            unsigned char rgb[3];
            if (g_pixel_format == RETRO_PIXEL_FORMAT_RGB565) {
                unsigned p = ((const uint16_t *) row)[x];
                unsigned r = (p >> 11) & 0x1F, g = (p >> 5) & 0x3F, b = p & 0x1F;
                /* Repeat the high bits into the low ones. Shifting left alone tops out at
                 * 0xF8 and turns white into grey -- the same expansion the framebuffer
                 * sink and the fb_port patch both need. */
                rgb[0] = (unsigned char) ((r << 3) | (r >> 2));
                rgb[1] = (unsigned char) ((g << 2) | (g >> 4));
                rgb[2] = (unsigned char) ((b << 3) | (b >> 2));
            } else {
                uint32_t p = ((const uint32_t *) row)[x];
                rgb[0] = (unsigned char) ((p >> 16) & 0xFF);
                rgb[1] = (unsigned char) ((p >> 8) & 0xFF);
                rgb[2] = (unsigned char) (p & 0xFF);
            }
            fwrite(rgb, 1, 3, f);
        }
    }
    fclose(f);
    printf("[FE] dumped frame %d\n", g_frame);
}

static void cb_video(const void *data, unsigned width, unsigned height, size_t pitch) {
    const uint8_t *px = (const uint8_t *) data;
    unsigned sum = 0, y, x;
    unsigned bpp = (g_pixel_format == RETRO_PIXEL_FORMAT_RGB565) ? 2 : 4;

    g_video_calls++;
    {
        const char *want = getenv("VITAKVM_DUMP");
        if (want && px && g_frame == atoi(want)) {
            dump_ppm(px, width, height, pitch);
        }
    }
    if (!px) {
        return;
    }
    for (y = 0; y < height; y++) {
        const uint8_t *row = px + y * pitch;
        for (x = 0; x < width; x++) {
            unsigned v = (bpp == 2) ? ((const uint16_t *) row)[x]
                                    : ((const uint32_t *) row)[x];
            sum = sum * 31u + v;
        }
    }
    if (sum != g_last_sum) {
        g_last_sum = sum;
        g_changes++;
    }
    /* The core draws its own boot screen until MIDPath produces a frame, and that screen
     * is animated -- so "first frame" cannot be detected by change alone. The boot screen
     * is flat 0xFF101018 except for the text and the sweeping bar; a real MIDlet frame is
     * not. Cheap discriminator: the boot screen's top-left pixel is always the background
     * colour. */
    if (g_first_midlet_frame < 0 && px && bpp == 4 &&
        (((const uint32_t *) px)[0] & 0x00FFFFFFu) != 0x00101018u) {
        g_first_midlet_frame = g_frame;
        printf("[FE] first MIDlet frame at retro_run #%d (~%.1fs at 60Hz)\n",
               g_frame, g_frame / 60.0);
    }
}

static void cb_input_poll(void) { }

/*
 * VITAKVM_COMBO_AT=<frame> holds L+R+START+SELECT for a quarter of a second.
 *
 * That is RetroArch's menu shortcut on a PS Vita (config.def.h picks
 * INPUT_COMBO_L1_R1_START_SELECT there), and the frontend passes those buttons through to
 * the core while it works out that a combo is being pressed. Whatever the core maps them
 * to therefore reaches the MIDlet every time the menu is opened, so it had better not be
 * anything that quits.
 */
static int combo_pressed(unsigned id) {
    static int at = -2;
    if (at == -2) {
        const char *v = getenv("VITAKVM_COMBO_AT");
        at = v ? atoi(v) : -1;
    }
    if (at < 0 || g_frame < at || g_frame > at + 15) {
        return 0;
    }
    return id == RETRO_DEVICE_ID_JOYPAD_L || id == RETRO_DEVICE_ID_JOYPAD_R
        || id == RETRO_DEVICE_ID_JOYPAD_START || id == RETRO_DEVICE_ID_JOYPAD_SELECT;
}

/*
 * VITAKVM_TOUCH="frame:xpermille:ypermille" holds one touch for 15 frames.
 *
 * Coordinates are given per-mille of the reported geometry so a test does not have to
 * know the canvas size, and are converted here into the -0x7fff..0x7fff span libretro
 * uses. This stands in for the Vita's touchscreen, which RetroArch surfaces as
 * RETRO_DEVICE_POINTER.
 */
static int touch_state(unsigned id, int16_t *out) {
    static int parsed = 0;
    static int at = -1, xm = 0, ym = 0;
    if (!parsed) {
        const char *v = getenv("VITAKVM_TOUCH");
        parsed = 1;
        if (v) {
            sscanf(v, "%d:%d:%d", &at, &xm, &ym);
        }
    }
    if (at < 0 || g_frame < at || g_frame > at + 15) {
        return 0;
    }
    switch (id) {
        case RETRO_DEVICE_ID_POINTER_PRESSED: *out = 1; return 1;
        case RETRO_DEVICE_ID_POINTER_X: *out = (int16_t) (xm * 0xfffe / 1000 - 0x7fff); return 1;
        case RETRO_DEVICE_ID_POINTER_Y: *out = (int16_t) (ym * 0xfffe / 1000 - 0x7fff); return 1;
        default: return 0;
    }
}

static int16_t cb_input_state(unsigned port, unsigned device, unsigned index, unsigned id) {
    unsigned i;
    if (port == 0 && device == RETRO_DEVICE_POINTER) {
        int16_t v = 0;
        if (touch_state(id, &v)) {
            return v;
        }
        return 0;
    }
    if (port != 0 || device != RETRO_DEVICE_JOYPAD) {
        if (port == 0 && device == RETRO_DEVICE_KEYBOARD) {
            unsigned i;
            for (i = 0; i < N_KEY_SCRIPT; i++) {
                if (KEY_SCRIPT[i].keycode == id && g_frame >= KEY_SCRIPT[i].from &&
                    g_frame < KEY_SCRIPT[i].to) return 1;
            }
        }
        return 0;
    }
    (void) index;
    if (combo_pressed(id)) {
        return 1;
    }
    for (i = 0; i < (int) N_SCRIPT; i++) {
        if ((int) id == SCRIPT[i].id && g_frame >= SCRIPT[i].from && g_frame <= SCRIPT[i].to) {
            return 1;
        }
    }
    return 0;
}

/*
 * VITAKVM_WAV=<path> records everything the core plays.
 *
 * The counterpart of VITAKVM_DUMP for sound. Without it "does the MIDlet make a noise" can
 * only be answered on hardware by someone holding a speaker, which puts the whole audio
 * stack -- synthesiser, MMAPI state machine, transport -- behind a hardware round trip.
 * With it the answer is a file, on any machine.
 *
 * The header is written with a zero length and rewritten at the end, because the length is
 * not known until the run finishes.
 */
static FILE    *wav_file;
static size_t   wav_frames;
static unsigned wav_rate = 44100;    /* the core's av_info rate, set before wav_open() */

static void wav_header(FILE *f, unsigned rate, unsigned channels, unsigned data_bytes) {
    unsigned char h[44];
    unsigned byte_rate  = rate * channels * 2;
    unsigned block_size = channels * 2;

    memcpy(h, "RIFF", 4);
    h[4] = (unsigned char) ((36 + data_bytes)      );
    h[5] = (unsigned char) ((36 + data_bytes) >>  8);
    h[6] = (unsigned char) ((36 + data_bytes) >> 16);
    h[7] = (unsigned char) ((36 + data_bytes) >> 24);
    memcpy(h + 8, "WAVEfmt ", 8);
    h[16] = 16; h[17] = h[18] = h[19] = 0;
    h[20] = 1;  h[21] = 0;
    h[22] = (unsigned char) channels; h[23] = 0;
    h[24] = (unsigned char) (rate); h[25] = (unsigned char) (rate >> 8);
    h[26] = (unsigned char) (rate >> 16); h[27] = (unsigned char) (rate >> 24);
    h[28] = (unsigned char) (byte_rate); h[29] = (unsigned char) (byte_rate >> 8);
    h[30] = (unsigned char) (byte_rate >> 16); h[31] = (unsigned char) (byte_rate >> 24);
    h[32] = (unsigned char) block_size; h[33] = 0;
    h[34] = 16; h[35] = 0;
    memcpy(h + 36, "data", 4);
    h[40] = (unsigned char) (data_bytes); h[41] = (unsigned char) (data_bytes >> 8);
    h[42] = (unsigned char) (data_bytes >> 16); h[43] = (unsigned char) (data_bytes >> 24);
    fwrite(h, 1, sizeof(h), f);
}

static void wav_open(void) {
    const char *path = getenv("VITAKVM_WAV");

    if (path == NULL) {
        return;
    }
    wav_file = fopen(path, "wb");
    if (wav_file == NULL) {
        fprintf(stderr, "[FE] cannot write %s\n", path);
        return;
    }
    wav_header(wav_file, wav_rate, 2, 0);
}

static void wav_close(void) {
    if (wav_file == NULL) {
        return;
    }
    fseek(wav_file, 0, SEEK_SET);
    wav_header(wav_file, wav_rate, 2, (unsigned) (wav_frames * 4));
    fclose(wav_file);
    printf("[FE] wrote %s (%lu frames, %.2fs)\n", getenv("VITAKVM_WAV"),
           (unsigned long) wav_frames, (double) wav_frames / (double) wav_rate);
    wav_file = NULL;
}

static size_t cb_audio_batch(const int16_t *data, size_t frames) {
    if (wav_file != NULL && data != NULL) {
        fwrite(data, sizeof(int16_t) * 2, frames, wav_file);
        wav_frames += frames;
    }
    return frames;
}

static void cb_audio_sample(int16_t l, int16_t r) { (void) l; (void) r; }

/*
 * Two link modes.
 *
 * By default this dlopen()s the core, which is what a desktop frontend does and is the
 * only way to exercise the loader path. With -DVITAKVM_STATIC_CORE it is linked against
 * the core directly and calls the retro_* symbols as ordinary functions.
 *
 * The static mode is not a convenience: Vita cores ARE static -- there is no dlopen, so
 * RetroArch links one core into its own binary -- and the phoneME core is built that way
 * on the desktop too, because MIDP, CLDC and pcsl are compiled without -fPIC and folding
 * them into a shared object would mean rebuilding four projects with different flags to
 * test something the real target never does.
 *
 * argv[1] is still the core path in both modes, and is simply ignored when static, so the
 * two are driven by the same command line and the same scripts.
 */
#ifdef VITAKVM_STATIC_CORE
#define SYM(name) ((void) 0)
#else
#define SYM(name) do {                                                      \
        *(void **) (&name) = dlsym(h, #name);                               \
        if (!name) { fprintf(stderr, "missing symbol: %s\n", #name); return 2; } \
    } while (0)
#endif

int main(int argc, char **argv) {
    void *h;
    int frames, i, loops, loop;
    struct retro_system_info sysinfo;
    struct retro_system_av_info av;
    struct retro_game_info game;

#ifndef VITAKVM_STATIC_CORE
    void     (*retro_set_environment)(retro_environment_t);
    void     (*retro_set_video_refresh)(retro_video_refresh_t);
    void     (*retro_set_audio_sample)(retro_audio_sample_t);
    void     (*retro_set_audio_sample_batch)(retro_audio_sample_batch_t);
    void     (*retro_set_input_poll)(retro_input_poll_t);
    void     (*retro_set_input_state)(retro_input_state_t);
    void     (*retro_init)(void);
    void     (*retro_deinit)(void);
    unsigned (*retro_api_version)(void);
    void     (*retro_get_system_info)(struct retro_system_info *);
    void     (*retro_get_system_av_info)(struct retro_system_av_info *);
    bool     (*retro_load_game)(const struct retro_game_info *);
    void     (*retro_unload_game)(void);
    void     (*retro_run)(void);
    void     (*retro_reset)(void);
#endif

    if (argc < 4) {
        fprintf(stderr,
                "usage: %s <core.so> <system-dir> <content.jar> [frames] [loops] "
                "[content2.jar]\n", argv[0]);
        return 2;
    }
    g_system_dir = argv[2];
    frames = argc > 4 ? atoi(argv[4]) : 300;
    loops  = argc > 5 ? atoi(argv[5]) : 1;
    {
        const char *reset = getenv("VITAKVM_RESET_AT");
        reset_at = reset ? atoi(reset) : -1;
    }

#ifdef VITAKVM_STATIC_CORE
    h = NULL;                   /* argv[1] is accepted and ignored; see above */
    (void) h;
#else
    h = dlopen(argv[1], RTLD_NOW);
    if (!h) {
        fprintf(stderr, "dlopen: %s\n", dlerror());
        return 2;
    }
#endif

    SYM(retro_set_environment);
    SYM(retro_set_video_refresh);
    SYM(retro_set_audio_sample);
    SYM(retro_set_audio_sample_batch);
    SYM(retro_set_input_poll);
    SYM(retro_set_input_state);
    SYM(retro_init);
    SYM(retro_deinit);
    SYM(retro_api_version);
    SYM(retro_get_system_info);
    SYM(retro_get_system_av_info);
    SYM(retro_load_game);
    SYM(retro_unload_game);
    SYM(retro_run);
    SYM(retro_reset);

    printf("[FE] retro_api_version = %u\n", retro_api_version());

    retro_get_system_info(&sysinfo);
    printf("[FE] %s %s  ext=%s need_fullpath=%d block_extract=%d\n",
           sysinfo.library_name, sysinfo.library_version,
           sysinfo.valid_extensions ? sysinfo.valid_extensions : "(null)",
           (int) sysinfo.need_fullpath, (int) sysinfo.block_extract);

    /* Order matters and matches RetroArch: environment first, so the core can refuse
     * a pixel format or ask for the log interface before anything else happens. */
    retro_set_environment(cb_environment);
    retro_set_video_refresh(cb_video);
    retro_set_audio_sample(cb_audio_sample);
    retro_set_audio_sample_batch(cb_audio_batch);
    retro_set_input_poll(cb_input_poll);
    retro_set_input_state(cb_input_state);

    retro_init();

    for (loop = 0; loop < loops; loop++) {
        const char *content = (loop > 0 && argc > 6) ? argv[6] : argv[3];
        int reset_done = 0;

        if (loops > 1) {
            printf("[FE] ===== load #%d of %d =====\n", loop + 1, loops);
        }
        g_video_calls = 0;
        g_changes = 0;
        g_first_midlet_frame = -1;
        g_last_sum = 0;

        /*
         * av_info BEFORE the content, because that is what RetroArch does.
         *
         * runloop_event_init_core() calls retro_init() and then runloop_event_load_core(),
         * which queries retro_get_system_av_info(); core_load_game() -- and with it
         * retro_load_game() -- happens afterwards. This harness used to ask afterwards,
         * which hid a real bug: the core latched its screen size in retro_load_game, so
         * the frontend was told the default and scaled every frame to the wrong geometry.
         * Nothing here reproduced it until the order matched.
         */
        retro_get_system_av_info(&av);
        printf("[FE] av (before load): %ux%u (max %ux%u) fps=%.1f rate=%.0f\n",
               av.geometry.base_width, av.geometry.base_height,
               av.geometry.max_width, av.geometry.max_height,
               av.timing.fps, av.timing.sample_rate);
        g_geom_w = av.geometry.base_width;
        g_geom_h = av.geometry.base_height;
        wav_rate = (unsigned) av.timing.sample_rate;

        load_script();
        load_keyboard_script();

        memset(&game, 0, sizeof(game));
        game.path = content;
        /* "-" means no content, the way a frontend that supports SET_SUPPORT_NO_GAME
         * starts a core with nothing selected. There is no other way to reach that path
         * from a command line, and it is the path the application manager runs on. */
        wav_open();
        if (strcmp(content, "-") == 0) {
            printf("[FE] retro_load_game(NULL)\n");
            if (!retro_load_game(NULL)) {
                fprintf(stderr, "[FE] retro_load_game FAILED\n");
                retro_deinit();
                return 1;
            }
        } else {
        printf("[FE] retro_load_game(%s)\n", game.path);
        if (!retro_load_game(&game)) {
            fprintf(stderr, "[FE] retro_load_game FAILED\n");
            retro_deinit();
            return 1;
        }
        }

        for (i = 0; i < frames; i++) {
            struct timespec ts;
            g_frame = i;
            if (!reset_done && reset_at >= 0 && i == reset_at) {
                printf("[FE] retro_reset() at frame %d\n", i);
                retro_reset();
                reset_done = 1;
            }
            drive_keyboard_script();
            retro_run();
            ts.tv_sec = 0;
            ts.tv_nsec = 16 * 1000 * 1000;   /* ~60 Hz, as a frontend would pace it */
            nanosleep(&ts, NULL);
        }
        g_real_frames = g_changes;

        printf("[FE] --- after %d retro_run calls ---\n", frames);
        printf("[FE] video_cb calls   : %d\n", g_video_calls);
        printf("[FE] distinct frames  : %d\n", g_real_frames);
        printf("[FE] final geometry   : %ux%u\n",
               g_geom_w ? g_geom_w : av.geometry.base_width,
               g_geom_h ? g_geom_h : av.geometry.base_height);

        printf("[FE] retro_unload_game()\n");
        retro_unload_game();
        wav_close();
    }
    retro_deinit();
    printf("[FE] done\n");
#ifndef VITAKVM_STATIC_CORE
    dlclose(h);
#endif
    return 0;
}
