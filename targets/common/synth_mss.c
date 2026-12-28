/*
 * vkvm_synth.h implemented by micro-smaf-synth (mss), the FM synthesiser kept in its own
 * MIT repository. This file is the whole of the glue; the engine is not copied here.
 *
 * Selected with VKVM_SYNTH=mss in the target build, which compiles this file and links the
 * engine. The default (VKVM_SYNTH=psg) leaves it out and uses jsr135_mmapi/synth.c.
 *
 * WHY THIS LIVES IN targets/common AND NOT NEXT TO synth.c
 *
 * jsr135_mmapi/ is compiled wholesale into libjavacall.a by every javacall configuration,
 * and that library is built once per stack. Putting the choice in the target build means
 * switching synthesiser does not rebuild phoneME. The two implementations meet at link
 * time: this object is linked ahead of libjavacall.a and defines every vkvm_synth_*
 * symbol, so the archive member synth.o is never extracted. Leaving a symbol out here does
 * not fall back silently -- synth.o is then pulled in and the link fails with a multiple
 * definition.
 *
 * THREADING. Playback commands go to a ring that mss_render() drains, which is mss's own contract and
 * matches vkvm_synth.h. Loading is the exception: mss rewrites the event list in place, so a
 * load while another core is inside mss_render() is a race. The boards that render on a second
 * core (RP2350 core 1, ESP32-S3 core 1) therefore go through the guard below. A load takes it
 * for as long as the load lasts, and waits for a render in progress to finish (a few ms). A
 * render that finds it taken returns a block of silence instead of waiting, so the audio
 * stream is never held up by the VM core. On a single core the guard is never contended.
 *
 * VOICE DATA. The tables, the voice bank and the drum samples of micro-smaf-synth are one profile
 * (a "MSPF" block, see mss.h). The engine carries its own, designed in that repository; a target
 * can swap it for another block without touching the engine:
 *   - a build can embed a block (targets/common/mss_profile_blob.c, option VKVM_MSS_PROFILE=<file>),
 *     which defines vkvm_mss_profile_blob and its size; the weak references below see it;
 *   - a hosted build (VKVM_MSS_PROFILE_FILE, the libretro core on Linux) reads the file named by the
 *     environment variable VKVM_MSS_PROFILE when the synthesiser is created.
 * A block that does not parse leaves the built-in profile in place (the reason goes to stderr on a
 * hosted build). The block is not copied: it must stay where it is for as long as the synthesiser.
 *
 * MEMORY. vkvm_synth.h gives one arena; mss wants two regions ("fast" for per-block state,
 * "bulk" for patches and the compiled clip). The arena is split: this header, then fast,
 * then everything that is left as bulk. The space left over decides the longest clip.
 */

#include "vkvm_synth.h"

#include <mss/mss.h>

#include <stdatomic.h>
#include <stdint.h>
#include <string.h>

#ifdef VKVM_MSS_PROFILE_FILE
#include <sched.h>
#include <stdio.h>
#include <stdlib.h>
#endif

/* The embedded block, when the target build links one. Weak, so a build without one links as well. */
extern const unsigned char vkvm_mss_profile_blob[] __attribute__((weak));
extern const unsigned int   vkvm_mss_profile_blob_size __attribute__((weak));

/* One flag for the whole file: the targets create one synthesiser at boot and share it. */
static atomic_flag guard = ATOMIC_FLAG_INIT;

static void guard_take(void) {
    while (atomic_flag_test_and_set_explicit(&guard, memory_order_acquire)) {
        /* the render side holds it for one block at most. On a hosted build the render is
         * another thread that the scheduler may have preempted while holding it: give it the
         * CPU rather than spinning through the rest of our time slice. */
#ifdef VKVM_MSS_PROFILE_FILE
        sched_yield();
#endif
    }
}

static void guard_give(void) {
    atomic_flag_clear_explicit(&guard, memory_order_release);
}

struct vkvm_synth {
    mss_synth  *m;
    int         channels;
    atomic_int  master;
    mss_profile prof;   /* parsed from the block that replaces the built-in profile, when there is one */
};

#define ALIGN8(n) (((n) + 7u) & ~(size_t) 7u)

/* vkvm_synth_arena_size() is asked before the rate is known. mss sizes neither region by
 * rate or channel count, so any valid pair gives the same answer. */
static int sizes(int max_voices, size_t *fast, size_t *bulk) {
    mss_config cfg;

    cfg.rate_hz   = 22050;
    cfg.channels  = 1;
    cfg.fm_voices = max_voices;
    return mss_memory_needed(&cfg, fast, bulk);
}

/*
 * The minimum: header, fast, and bulk with room for no clip. A caller that passes only
 * this much gets a synth that refuses every clip, which is what the smallest number means.
 */
size_t vkvm_synth_arena_size(int max_voices) {
    size_t fast, bulk;

    if (sizes(max_voices, &fast, &bulk) != MSS_OK) {
        return 0;
    }
    return ALIGN8(sizeof(struct vkvm_synth)) + ALIGN8(fast) + bulk;
}

#ifdef VKVM_MSS_PROFILE_FILE
/* The file named by VKVM_MSS_PROFILE, read once and kept for the life of the process (the profile
 * points into it). Eight-byte aligned, as the block needs four. */
static const void *profile_file(size_t *len) {
    static void  *blob;
    static size_t blob_len;
    static int    tried;
    const char   *path;
    FILE         *f;
    long          n;

    if (!tried) {
        tried = 1;
        path  = getenv("VKVM_MSS_PROFILE");
        if (path != NULL && path[0] != '\0') {
            f = fopen(path, "rb");
            if (f == NULL) {
                fprintf(stderr, "[mss] cannot open the profile %s; using the built-in one\n", path);
            } else {
                if (fseek(f, 0, SEEK_END) == 0 && (n = ftell(f)) > 0 && fseek(f, 0, SEEK_SET) == 0 &&
                    posix_memalign(&blob, 8, (size_t) n) == 0) {
                    if (fread(blob, 1, (size_t) n, f) == (size_t) n) {
                        blob_len = (size_t) n;
                    } else {
                        free(blob);
                        blob = NULL;
                    }
                }
                fclose(f);
                if (blob == NULL) {
                    fprintf(stderr, "[mss] cannot read the profile %s; using the built-in one\n", path);
                }
            }
        }
    }
    *len = blob_len;
    return blob;
}
#endif

/* Puts the embedded or the named profile in place, right after mss_create and before anything loads. */
static void profile_install(vkvm_synth *s) {
    const void *blob = NULL;
    size_t      len  = 0;

    if (&vkvm_mss_profile_blob_size != NULL && vkvm_mss_profile_blob_size != 0) {
        blob = vkvm_mss_profile_blob;
        len  = vkvm_mss_profile_blob_size;
    }
#ifdef VKVM_MSS_PROFILE_FILE
    if (blob == NULL) {
        blob = profile_file(&len);
    }
#endif
    if (blob == NULL) {
        return;
    }
    if (mss_profile_parse(blob, len, &s->prof) != MSS_OK || mss_set_profile(s->m, &s->prof) != MSS_OK) {
#ifdef VKVM_MSS_PROFILE_FILE
        fprintf(stderr, "[mss] the profile is not a valid MSPF block (version 3 or 4); using the built-in one\n");
#endif
    }
}

vkvm_synth *vkvm_synth_create(int rate_hz, int channels, int max_voices,
                              void *mem, size_t mem_size) {
    mss_config     cfg;
    size_t         fast, bulk, head;
    unsigned char *base = (unsigned char *) mem;
    vkvm_synth    *s;

    if (mem == NULL || ((uintptr_t) mem & 7u) != 0) {
        return NULL;
    }
    if (sizes(max_voices, &fast, &bulk) != MSS_OK) {
        return NULL;
    }
    head = ALIGN8(sizeof(struct vkvm_synth));
    fast = ALIGN8(fast);
    if (mem_size < head + fast + bulk) {
        return NULL;
    }
    cfg.rate_hz   = rate_hz;
    cfg.channels  = channels;
    cfg.fm_voices = max_voices;

    s = (vkvm_synth *) base;
    s->channels = channels;
    atomic_init(&s->master, 100);
    s->m = mss_create(&cfg, base + head, fast, base + head + fast, mem_size - head - fast);
    if (s->m == NULL) {
        return NULL;
    }
    profile_install(s);
    return s;
}

/*
 * vkvm_synth.h says a load leaves the clip stopped at its start. mss loaders replace the
 * events without touching the play cursor, so the stop and rewind are posted here; they
 * are applied at the top of the next render, before any event of the new clip is read.
 */
static int after_load(vkvm_synth *s, int r) {
    mss_stop(s->m);
    mss_rewind(s->m);
    return (r == MSS_OK) ? 0 : -1;
}

int vkvm_synth_load_midi(vkvm_synth *s, const unsigned char *smf, size_t len) {
    int r;

    if (s == NULL || smf == NULL) {
        return -1;
    }
    guard_take();
    r = mss_load_midi(s->m, smf, len);
    r = after_load(s, r);
    guard_give();
    return r;
}

int vkvm_synth_load_tone_seq(vkvm_synth *s, const unsigned char *seq, size_t len) {
    int r;

    if (s == NULL || seq == NULL) {
        return -1;
    }
    guard_take();
    r = mss_load_tone_seq(s->m, seq, len);
    r = after_load(s, r);
    guard_give();
    return r;
}

int vkvm_synth_load_smaf(vkvm_synth *s, const unsigned char *mmf, size_t len) {
    int r;

    if (s == NULL || mmf == NULL) {
        return -1;
    }
    guard_take();
    r = mss_load_smaf(s->m, mmf, len);
    r = after_load(s, r);
    guard_give();
    return r;
}

int vkvm_synth_supports_smaf(void) {
    return 1;
}

int vkvm_synth_play_tone(vkvm_synth *s, int note, int duration_ms, int volume) {
    if (s == NULL) {
        return -1;
    }
    /* MMAPI allows a zero duration (nothing to hear); mss rejects it as an argument. */
    if (duration_ms <= 0) {
        return 0;
    }
    if (volume < 0) {
        volume = 0;
    } else if (volume > 100) {
        volume = 100;
    }
    return (mss_play_tone(s->m, note, duration_ms, volume) == MSS_OK) ? 0 : -1;
}

void vkvm_synth_start(vkvm_synth *s, int loop_count) {
    if (s != NULL) {
        mss_start(s->m, loop_count);
    }
}

void vkvm_synth_stop(vkvm_synth *s) {
    if (s != NULL) {
        mss_stop(s->m);
    }
}

void vkvm_synth_rewind(vkvm_synth *s) {
    if (s != NULL) {
        mss_rewind(s->m);
    }
}

void vkvm_synth_set_volume(vkvm_synth *s, int level) {
    if (s != NULL) {
        if (level < 0)   { level = 0; }
        if (level > 100) { level = 100; }
        atomic_store_explicit(&s->master, level, memory_order_relaxed);
    }
}

long vkvm_synth_duration_ms(const vkvm_synth *s) {
    return (s != NULL) ? mss_duration_ms(s->m) : -1;
}

long vkvm_synth_position_ms(const vkvm_synth *s) {
    return (s != NULL) ? mss_position_ms(s->m) : -1;
}

int vkvm_synth_finished(const vkvm_synth *s) {
    return (s != NULL) ? mss_finished(s->m) : 0;
}

unsigned int vkvm_synth_passes(const vkvm_synth *s) {
    return (s != NULL) ? mss_passes(s->m) : 0;
}

size_t vkvm_synth_render(vkvm_synth *s, short *out, size_t frames) {
    size_t n;
    int master;

    if (s == NULL || out == NULL) {
        return 0;
    }

    /* short and int16_t are the same type on every target this builds for. */
    if (atomic_flag_test_and_set_explicit(&guard, memory_order_acquire)) {
        memset(out, 0, frames * sizeof out[0] * (size_t) s->channels);
        return frames;
    }
    n = mss_render(s->m, (int16_t *) out, frames);
    guard_give();

    /* mss_set_volume queues a droppable command. Scale the PCM here, sampling
     * after mss_render drains START so its first block sees a pre-start set. */
    master = atomic_load_explicit(&s->master, memory_order_relaxed);
    if (master != 100) {
        size_t samples = n * (size_t) s->channels;
        for (size_t i = 0; i < samples; ++i) {
            out[i] = (short) (out[i] * master / 100);
        }
    }
    return n;
}
