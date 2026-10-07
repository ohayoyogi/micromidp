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
 * THREADING is mss's own and matches vkvm_synth.h: control calls post to a ring that
 * mss_render() drains. The one difference is loading. mss rewrites the event list in
 * place, so a load while another thread is inside mss_render() is a race; the targets
 * that call render from a second core need the handoff described in docs/AUDIO.md before
 * they can select this file. The libretro core renders on the VM's own thread, where the
 * problem does not exist.
 *
 * MEMORY. vkvm_synth.h gives one arena; mss wants two regions ("fast" for per-block state,
 * "bulk" for patches and the compiled clip). The arena is split: this header, then fast,
 * then everything that is left as bulk. The space left over decides the longest clip.
 */

#include "vkvm_synth.h"

#include <mss/mss.h>

#include <stdint.h>

struct vkvm_synth {
    mss_synth *m;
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
    s->m = mss_create(&cfg, base + head, fast, base + head + fast, mem_size - head - fast);
    return (s->m != NULL) ? s : NULL;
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
    if (s == NULL || smf == NULL) {
        return -1;
    }
    return after_load(s, mss_load_midi(s->m, smf, len));
}

int vkvm_synth_load_tone_seq(vkvm_synth *s, const unsigned char *seq, size_t len) {
    if (s == NULL || seq == NULL) {
        return -1;
    }
    return after_load(s, mss_load_tone_seq(s->m, seq, len));
}

int vkvm_synth_load_smaf(vkvm_synth *s, const unsigned char *mmf, size_t len) {
    if (s == NULL || mmf == NULL) {
        return -1;
    }
    return after_load(s, mss_load_smaf(s->m, mmf, len));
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
        mss_set_volume(s->m, level);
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

size_t vkvm_synth_render(vkvm_synth *s, short *out, size_t frames) {
    if (s == NULL || out == NULL) {
        return 0;
    }
    /* short and int16_t are the same type on every target this builds for. */
    return mss_render(s->m, (int16_t *) out, frames);
}
