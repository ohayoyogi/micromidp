/*
 * The synthesiser. See vkvm_synth.h for the contract; this file is the whole of W1.
 *
 * WHAT KIND OF SYNTHESISER THIS IS
 *
 * A beeper with an envelope: square, triangle and noise, no filter, no samples, no
 * wavetable. That is a deliberate match to the material rather than a shortcut. J2ME game
 * audio is short MIDI files and MMAPI tone sequences written for phones whose synthesisers
 * were themselves crude, and the alternative -- a sampled GM set -- costs flash this
 * project does not have (an RP2350 image has 24KB spare) and would still not sound like the
 * phone the MIDlet was written for.
 *
 * The cost is honest and worth stating: this does not reproduce General MIDI. A track
 * written for a piano and a track written for a trumpet come out as the same waveform at
 * different pitches. Melody, rhythm and dynamics survive; timbre does not.
 *
 * NO FLOAT, NO MALLOC, NO STATE OUTSIDE THE ARENA
 *
 * Not stylistic. Xtensa LX7 and Cortex-M33 disagree about single precision, and a
 * synthesiser whose output depends on the board cannot be tested on a host -- which is the
 * only place this file is ever tested. Everything is fixed point and every byte is in the
 * caller's arena, so vkvm_synth_arena_size() is the complete memory story.
 *
 * TWO CORES, ONE OBJECT, AND WHERE THE SEAM IS
 *
 * render() runs on the audio core; everything else runs on the VM core. The control
 * functions post commands to a single-producer ring drained at the top of each render().
 * Master volume is shared separately so a burst cannot fill the ring or lose its last value.
 *
 * ONE EXCEPTION, AND IT IS DELIBERATE: load_midi() and load_tone_seq() write the clip
 * buffer directly, because a ring entry cannot carry eight kilobytes. Loading while
 * playing is therefore the one race here. It is bounded rather than eliminated: render()
 * reads clip_len once per call into a local, and every clip read is bounds-checked against
 * that local, so the worst case is one block of musical nonsense and never a read outside
 * the arena. MMAPI does not do this -- a Player is realized before it is started -- and
 * making it impossible would cost a second clip buffer, which on an RP2350 is 8KB that
 * would buy nothing.
 */

#include "vkvm_synth.h"

#include <string.h>
#include <stdint.h>

/*
 * How much clip storage every synth carries.
 *
 * Fixed rather than passed in, because arena_size() takes only a voice count and the
 * caller has to be able to size a static buffer before it has seen any content. 8KB holds
 * the kind of MIDI a MIDlet ships -- a game loop is typically one or two -- and a clip that
 * does not fit is refused rather than truncated.
 */
#ifndef VKVM_SYNTH_CLIP_BYTES
#define VKVM_SYNTH_CLIP_BYTES 8192
#endif
#if VKVM_SYNTH_CLIP_BYTES > 65535
#error "VKVM_SYNTH_CLIP_BYTES must fit the ToneControl cursor stack offsets"
#endif

/* Format 1 files put each instrument on its own track. Sixteen channels means there is no
 * point reading more tracks than this, and the cursors are 16 bytes each. */
#define MAX_TRACKS 24

/* Power of two: the ring index arithmetic below depends on it. */
#define CMD_RING 32

#define WAVE_SQUARE   0
#define WAVE_TRIANGLE 1
#define WAVE_NOISE    2

#define ST_IDLE    0
#define ST_ATTACK  1
#define ST_SUSTAIN 2
#define ST_RELEASE 3

#define MODE_NONE 0
#define MODE_SMF  1
#define MODE_TONE 2
#define TONE_STACK_MAX ((VKVM_SYNTH_CLIP_BYTES / 6u) + 1u)

#define CMD_START  1
#define CMD_STOP   2
#define CMD_REWIND 3
#define CMD_TONE   4

/*
 * Peak amplitude of one voice, so four together reach full scale.
 *
 * A synthesiser that scaled by the number of ACTIVE voices would avoid clipping entirely
 * and would also breathe audibly every time a note started, which is worse. MIDlet music
 * rarely holds more than four notes; beyond that this clips, and clipping a square wave is
 * close to inaudible.
 */
#define VOICE_PEAK 8192

typedef struct {
    unsigned char active;
    unsigned char chan;
    unsigned char note;
    unsigned char wave;
    unsigned char stage;
    unsigned char vel;          /* 0..127 */
    unsigned char percussive;   /* one-shot: decays on its own, ignores note-off */
    unsigned char tone_voice;   /* owned by the ToneControl sequence */
    int           decay_step;   /* the decay applied once the attack finishes */
    int           gain;         /* Q8; 256 is unity. See the note on balance. */
    unsigned int  phase;        /* full 32-bit range is one cycle */
    unsigned int  phase_inc;
    unsigned int  noise;        /* LFSR state, noise voices only */
    int           env;          /* Q16, 0..65536 */
    int           env_step;     /* per-sample delta in attack and release */
    unsigned long age;          /* for stealing: lowest is oldest */
    long          ttl;          /* frames left for play_tone voices; -1 = until note off */
} voice;

typedef struct {
    unsigned int  pos;          /* offset of the track's first delta, for rewinding */
    unsigned int  cur;          /* offset of the next thing to read */
    unsigned int  end;
    unsigned int  next_tick;    /* absolute tick this event happens at */
    unsigned char running;      /* MIDI running status */
    unsigned char done;
} track;

typedef struct {
    unsigned char op;
    short         a;
    short         b;
    int           c;
} cmd;

struct vkvm_synth {
    int rate;
    int channels;
    int max_voices;

    voice         *voices;
    unsigned char *clip;
    unsigned int  *note_inc;    /* 128 phase increments, computed once for this rate */

    /* Written by the VM core, read by the audio core. clip_len last, after the bytes. */
    volatile unsigned int clip_len;
    volatile unsigned char mode;

    int master;                 /* atomic, 0..100 */

    /* SPSC ring. head is the producer's, tail is the consumer's. */
    cmd ring[CMD_RING];
    volatile unsigned int ring_head;
    volatile unsigned int ring_tail;

    /* ---- audio core only, below ---- */

    int playing;
    int pending_rewind;
    int finished;
    unsigned int passes;        /* ends of the clip; read by the VM core */
    int loop_left;              /* -1 is forever */

    /* SMF */
    track tracks[MAX_TRACKS];
    int   ntracks;
    unsigned int division;      /* ticks per quarter note */
    unsigned int tempo;         /* microseconds per quarter note */
    unsigned int spt_q16;       /* samples per tick, Q16 */
    unsigned long long to_event_q16;
    unsigned int cur_tick;
    unsigned char chan_vol[16];
    unsigned char chan_prog[16];

    /* Tone sequence */
    unsigned int tone_pos;
    unsigned int tone_res;
    unsigned int tone_tempo;    /* MMAPI units: BPM / 4 */
    int          tone_vol;
    long         tone_left;     /* frames left in the current note or rest */
    unsigned int tone_repeat_left;
    unsigned char tone_repeat_note;
    unsigned char tone_repeat_dur;
    uint64_t     tone_time_rem;
    unsigned short tone_depth;
    unsigned short tone_ret[TONE_STACK_MAX];
    unsigned char tone_def_summary[TONE_STACK_MAX]; /* bit7 timed; low7 final volume or 127 */
    unsigned short tone_latest_def[128];
    unsigned short tone_def_count;
    unsigned char tone_main_timed;

    unsigned long clock;        /* voice ages */
    /*
     * Written by the audio core and read by vkvm_synth_position_ms() on the VM core, so it
     * is the one piece of playback state that crosses the seam. Relaxed atomics rather than
     * a plain long: the value only has to be recent, but a torn or elided read is still
     * undefined behaviour, and ThreadSanitizer says so.
     */
    volatile long total_frames;
};

/* ------------------------------------------------------------------ arena */

static size_t align8(size_t n) {
    return (n + 7u) & ~(size_t) 7u;
}

size_t vkvm_synth_arena_size(int max_voices) {
    if (max_voices < 1) {
        max_voices = 1;
    }
    return align8(sizeof(struct vkvm_synth))
         + align8((size_t) max_voices * sizeof(voice))
         + align8(128u * sizeof(unsigned int))
         + VKVM_SYNTH_CLIP_BYTES;
}

/*
 * MIDI note to phase increment, without a float and without a 128-entry constant table.
 *
 * Note 69 is 440Hz, and each semitone up multiplies by the twelfth root of two. That factor
 * is applied as a Q16 multiply repeated per semitone from a Q16 table of the octave's
 * twelve ratios, so the whole thing is integer and the table is 48 bytes of .rodata.
 */
static void build_note_table(unsigned int *inc, int rate) {
    /* 2^(n/12) in Q16, n = 0..11. */
    static const unsigned int ratio[12] = {
        65536, 69433, 73562, 77936, 82570, 87480,
        92682, 98193, 104032, 110218, 116772, 123715
    };
    int n;

    for (n = 0; n < 128; n++) {
        /*
         * Frequency in Q8 Hz. MIDI note 21 is A0 at 27.5Hz -- note 9 is an octave below it,
         * and putting the anchor there produced a scale that was exactly twice as high and
         * still perfectly in tune with itself, which is why this is spelled out. Whole
         * octaves are a shift and the twelve semitones come from the table, so nothing
         * accumulates rounding.
         */
        int octave     = (n - 21) / 12;
        int semi       = (n - 21) - octave * 12;
        unsigned long long f_q8;

        if (semi < 0) {          /* C notation below A0 */
            semi   += 12;
            octave -= 1;
        }
        f_q8 = (7040ull * ratio[semi]) >> 16;      /* 7040 = 27.5Hz in Q8 */
        if (octave >= 0) {
            f_q8 <<= octave;
        } else {
            f_q8 >>= -octave;
        }
        /* phase_inc = f * 2^32 / rate, with f in Q8 -> f * 2^24 / rate. */
        inc[n] = (unsigned int) ((f_q8 << 24) / (unsigned long long) rate);
    }
}

vkvm_synth *vkvm_synth_create(int rate_hz, int channels, int max_voices,
                              void *mem, size_t mem_size) {
    struct vkvm_synth *s;
    unsigned char *p = (unsigned char *) mem;
    int i;

    if (mem == NULL || rate_hz <= 0 || channels < 1 || channels > 2) {
        return NULL;
    }
    /*
     * REFUSE A MISALIGNED ARENA rather than quietly building the object on top of it.
     *
     * Every offset inside is aligned with align8(), which assumes the base is too. On the
     * hosts this is developed on, a base off by a byte costs nothing and the mistake is
     * invisible; on Xtensa and Cortex-M an unaligned word access is a fault or, worse,
     * silently the wrong data -- which reaches the speaker as white noise and reads as a
     * broken synthesiser. Callers hold the arena as a static array, so this is a build-time
     * property and failing here costs a caller nothing but a declaration.
     */
    if ((((unsigned long) (size_t) mem) & 7u) != 0u) {
        return NULL;
    }
    if (max_voices < 1) {
        max_voices = 1;
    }
    if (mem_size < vkvm_synth_arena_size(max_voices)) {
        return NULL;
    }

    memset(mem, 0, vkvm_synth_arena_size(max_voices));
    s = (struct vkvm_synth *) p;
    p += align8(sizeof(struct vkvm_synth));
    s->voices = (voice *) p;
    p += align8((size_t) max_voices * sizeof(voice));
    s->note_inc = (unsigned int *) p;
    p += align8(128u * sizeof(unsigned int));
    s->clip = p;

    s->rate       = rate_hz;
    s->channels   = channels;
    s->max_voices = max_voices;
    s->master     = 100;
    s->mode       = MODE_NONE;
    s->tone_res   = 64;
    s->tone_tempo = 30;
    s->tone_vol   = 100;
    s->division   = 96;
    s->tempo      = 500000;

    build_note_table(s->note_inc, rate_hz);
    for (i = 0; i < 16; i++) {
        s->chan_vol[i] = 100;
    }
    return s;
}

/* ------------------------------------------------------------- command ring */

/* Post from the VM core. A full ring drops the new command. */
static int post(struct vkvm_synth *s, unsigned char op, int a, int b, int c) {
    unsigned int head = __atomic_load_n(&s->ring_head, __ATOMIC_RELAXED);
    unsigned int tail = __atomic_load_n(&s->ring_tail, __ATOMIC_ACQUIRE);
    unsigned int next = (head + 1u) & (CMD_RING - 1u);

    if (next == (tail & (CMD_RING - 1u))) {
        return -1;
    }
    s->ring[head & (CMD_RING - 1u)].op = op;
    s->ring[head & (CMD_RING - 1u)].a  = (short) a;
    s->ring[head & (CMD_RING - 1u)].b  = (short) b;
    s->ring[head & (CMD_RING - 1u)].c  = c;
    __atomic_store_n(&s->ring_head, next, __ATOMIC_RELEASE);
    return 0;
}

/* ------------------------------------------------------------------ voices */

static void all_notes_off(struct vkvm_synth *s) {
    int i;

    for (i = 0; i < s->max_voices; i++) {
        s->voices[i].active = 0;
        s->voices[i].stage  = ST_IDLE;
    }
}

static voice *voice_alloc(struct vkvm_synth *s) {
    int i, best = 0;
    unsigned long oldest = ~0ul;

    for (i = 0; i < s->max_voices; i++) {
        if (!s->voices[i].active) {
            return &s->voices[i];
        }
    }
    /* Steal the oldest. Stealing the quietest sounds better and needs a pass over the
     * envelopes every time; at these voice counts it is not worth it. */
    for (i = 0; i < s->max_voices; i++) {
        if (s->voices[i].age < oldest) {
            oldest = s->voices[i].age;
            best   = i;
        }
    }
    return &s->voices[best];
}

static int ms_to_frames(const struct vkvm_synth *s, int ms) {
    return (int) (((long long) s->rate * ms) / 1000);
}

/*
 * How loud a drum is, relative to a melody note. Q8, so 256 would be equal.
 *
 * WHY DRUMS NEED TURNING DOWN AND MELODY DOES NOT.
 *
 * Every voice here is a square, a triangle or noise at the same peak amplitude, so equal
 * numbers do not mean equal loudness: broadband noise at a given peak sounds far louder
 * than a triangle at the same peak, because it occupies the whole spectrum instead of one
 * partial. A drum pattern also hits far more often than the tune moves. Left equal, the
 * kit buries the melody -- which is what a listener reported, and it is a synthesiser
 * problem rather than an amplifier one.
 *
 * These are the numbers, not a formula, because the right values come from listening.
 */
#define GAIN_UNITY      256
#define GAIN_NOISE_DRUM  90     /* hats, snare, cymbals: the loudest per unit of peak */
#define GAIN_TONE_DRUM  150     /* kick and low toms: a pitched thump, less piercing */

/*
 * How long a drum takes to die away, by GM note number.
 *
 * Percussion is ONE-SHOT: a real drum decays on its own and a note-off means nothing,
 * because the sound was over long before it arrived. Treating it as a sustained voice is
 * what turned a hi-hat pattern into a continuous hiss -- a MIDI file that gates the drum
 * channel note-on/note-off with no gap, which is entirely normal, then holds white noise
 * for the length of the song. It is the whole of what "sounds like white noise" was.
 */
static int perc_decay_ms(int note) {
    if (note >= 42 && note <= 46) {
        return 70;              /* hi-hats */
    }
    if (note >= 49) {
        return 320;             /* cymbals ring */
    }
    return 140;                 /* kick, snare, toms */
}

static void note_on(struct vkvm_synth *s, int chan, int note, int vel, long ttl,
                    int tone_voice) {
    voice *v;
    int attack_frames;

    if (note < 0 || note > 127 || vel <= 0) {
        return;
    }
    v = voice_alloc(s);
    v->active    = 1;
    v->chan      = (unsigned char) chan;
    v->note      = (unsigned char) note;
    v->vel       = (unsigned char) (vel > 127 ? 127 : vel);
    v->phase     = 0;
    v->phase_inc = s->note_inc[note];
    v->noise     = 0x1234567u ^ (unsigned int) (note * 2654435761u);
    v->age       = ++s->clock;
    v->ttl       = ttl;
    v->tone_voice = (unsigned char) (tone_voice != 0);
    v->env       = 0;
    v->stage     = ST_ATTACK;

    v->percussive = 0;
    v->decay_step = 0;
    v->gain       = GAIN_UNITY;
    if (chan == 9) {                    /* GM percussion, zero-based */
        int decay_frames = ms_to_frames(s, perc_decay_ms(note));

        /*
         * Kick and low toms as a pitched thump rather than noise. A kick drum has almost no
         * high-frequency content, and rendering one as white noise is most of why a drum
         * track sounds like hiss on a small speaker -- which reproduces the hiss far better
         * than it reproduces the thump.
         */
        if (note <= 41 || note == 43 || note == 45 || note == 47) {
            v->wave      = WAVE_TRIANGLE;
            v->phase_inc = s->note_inc[36];      /* about 65Hz */
            v->gain      = GAIN_TONE_DRUM;
        } else {
            v->wave = WAVE_NOISE;
            v->gain = GAIN_NOISE_DRUM;
        }
        v->percussive = 1;
        if (decay_frames < 1) {
            decay_frames = 1;
        }
        v->decay_step = -(65536 / decay_frames);
    } else {
        v->wave = (s->chan_prog[chan & 15] < 8) ? WAVE_TRIANGLE : WAVE_SQUARE;
    }

    /* 4ms attack. Long enough that a note-on is not a click, short enough that a
     * sixteenth note at 200bpm still has a shape. */
    attack_frames = ms_to_frames(s, 4);
    if (attack_frames < 1) {
        attack_frames = 1;
    }
    v->env_step = 65536 / attack_frames;
}

static void note_off(struct vkvm_synth *s, int chan, int note) {
    int i, release_frames;

    release_frames = ms_to_frames(s, 30);
    if (release_frames < 1) {
        release_frames = 1;
    }
    for (i = 0; i < s->max_voices; i++) {
        voice *v = &s->voices[i];

        /* Percussion ignores note-off; see perc_decay_ms(). */
        if (v->active && !v->percussive && v->chan == chan && v->note == note
            && v->stage != ST_RELEASE) {
            v->stage    = ST_RELEASE;
            v->env_step = -(65536 / release_frames);
        }
    }
}

static void tone_notes_off(struct vkvm_synth *s) {
    int i;
    for (i = 0; i < s->max_voices; i++) {
        if (s->voices[i].active && s->voices[i].tone_voice) {
            s->voices[i].active = 0;
            s->voices[i].stage = ST_IDLE;
        }
    }
}

/* ------------------------------------------------------------------- clips */

static unsigned int rd32(const unsigned char *p) {
    return ((unsigned int) p[0] << 24) | ((unsigned int) p[1] << 16)
         | ((unsigned int) p[2] << 8)  |  (unsigned int) p[3];
}

static unsigned int rd16(const unsigned char *p) {
    return ((unsigned int) p[0] << 8) | (unsigned int) p[1];
}

/* A MIDI variable-length quantity. Advances *pos, bounded by end. */
static unsigned int read_vlq(const unsigned char *clip, unsigned int *pos, unsigned int end) {
    unsigned int v = 0;
    int n = 0;

    while (*pos < end && n < 4) {
        unsigned char b = clip[(*pos)++];

        v = (v << 7) | (unsigned int) (b & 0x7f);
        n++;
        if (!(b & 0x80)) {
            break;
        }
    }
    return v;
}

static void recompute_spt(struct vkvm_synth *s) {
    unsigned long long n;

    if (s->division == 0) {
        s->division = 96;
    }
    n = ((unsigned long long) s->rate * s->tempo) << 16;
    s->spt_q16 = (unsigned int) (n / ((unsigned long long) s->division * 1000000ull));
    if (s->spt_q16 == 0) {
        s->spt_q16 = 1;
    }
}

int vkvm_synth_load_midi(vkvm_synth *s, const unsigned char *smf, size_t len) {
    unsigned int pos, hdrlen, format, ntrks, division;

    if (s == NULL || smf == NULL || len < 14 || len > VKVM_SYNTH_CLIP_BYTES) {
        return -1;
    }
    if (memcmp(smf, "MThd", 4) != 0) {
        return -1;
    }
    hdrlen   = rd32(smf + 4);
    if (hdrlen < 6 || 8 + hdrlen > len) {
        return -1;
    }
    format   = rd16(smf + 8);
    ntrks    = rd16(smf + 10);
    division = rd16(smf + 12);

    /*
     * Format 2 is a set of independent sequences rather than one song, and nothing in J2ME
     * emits it. SMPTE division (high bit set) means frames per second rather than ticks per
     * quarter and is likewise absent from MIDlet content; both are refused rather than
     * approximated, so a file that would have played wrongly fails audibly instead.
     */
    if (format > 1 || ntrks == 0 || (division & 0x8000u) != 0 || division == 0) {
        return -1;
    }

    __atomic_store_n(&s->mode, (unsigned char) MODE_NONE, __ATOMIC_RELAXED);
    __atomic_store_n(&s->clip_len, 0u, __ATOMIC_RELEASE);
    post(s, CMD_STOP, 0, 0, 0);

    memcpy(s->clip, smf, len);
    s->division = division;
    s->tempo    = 500000;

    /* Locate the tracks once, here, so render() never scans. */
    s->ntracks = 0;
    pos = 8 + hdrlen;
    while (pos + 8 <= (unsigned int) len && s->ntracks < MAX_TRACKS) {
        unsigned int tlen = rd32(s->clip + pos + 4);

        if (memcmp(s->clip + pos, "MTrk", 4) != 0) {
            break;
        }
        pos += 8;
        if (tlen > (unsigned int) len - pos) {
            tlen = (unsigned int) len - pos;      /* truncated file: play what is there */
        }
        s->tracks[s->ntracks].pos = pos;
        s->tracks[s->ntracks].end = pos + tlen;
        s->ntracks++;
        pos += tlen;
    }
    if (s->ntracks == 0) {
        return -1;
    }

    __atomic_store_n(&s->clip_len, (unsigned int) len, __ATOMIC_RELEASE);
    __atomic_store_n(&s->mode, (unsigned char) MODE_SMF, __ATOMIC_RELEASE);
    post(s, CMD_REWIND, 0, 0, 0);
    return 0;
}

static int tone_is_note(int x) { return x == -1 || (x >= 0 && x <= 127); }

static int tone_event_valid(const unsigned char *p, unsigned int len,
                            unsigned int *pos, const unsigned char *defined) {
    int a;
    if (*pos >= len) return -1;
    a = (signed char) p[(*pos)++];
    if (a == -7) {
        if (*pos >= len || p[*pos] > 127 || !defined[p[*pos]]) return -1;
        *pos += 1;
    } else if (a == -8) {
        if (*pos >= len || p[*pos] > 100) return -1;
        *pos += 1;
    } else if (a == -9) {
        if (*pos + 2 >= len || p[*pos] < 2 || p[*pos] > 127 ||
            !tone_is_note((signed char) p[*pos + 1]) || p[*pos + 2] < 1 ||
            p[*pos + 2] > 127) return -1;
        *pos += 3;
    } else if (tone_is_note(a)) {
        if (*pos >= len || p[*pos] < 1 || p[*pos] > 127) return -1;
        *pos += 1;
    } else {
        return -1;
    }
    return 0;
}

static int tone_validate(const unsigned char *p, unsigned int len,
                         unsigned int *main_pos) {
    unsigned char defined[128] = {0};
    unsigned int pos = 2;
    int a, id, count;
    if (len < 3 || (signed char) p[0] != -2 || p[1] != 1) return -1;
    if (pos + 1 < len && (signed char) p[pos] == -3) {
        if (p[pos + 1] < 5 || p[pos + 1] > 127) return -1;
        pos += 2;
    }
    if (pos + 1 < len && (signed char) p[pos] == -4) {
        if (p[pos + 1] < 1 || p[pos + 1] > 127) return -1;
        pos += 2;
    }
    while (pos < len && (signed char) p[pos] == -5) {
        if (pos + 1 >= len || p[pos + 1] > 127) return -1;
        id = p[pos + 1]; pos += 2; count = 0;
        while (pos < len && (signed char) p[pos] != -6) {
            if (tone_event_valid(p, len, &pos, defined) != 0) return -1;
            count++;
        }
        if (pos + 1 >= len || p[pos + 1] != id || count == 0) return -1;
        defined[id] = 1; pos += 2;
    }
    *main_pos = pos;
    count = 0;
    while (pos < len) {
        a = (signed char) p[pos];
        if (a == -3 || a == -4 || a == -5 || a == -6) return -1;
        if (tone_event_valid(p, len, &pos, defined) != 0) return -1;
        count++;
    }
    return count ? 0 : -1;
}

int vkvm_synth_load_tone_seq(vkvm_synth *s, const unsigned char *seq, size_t len) {
    unsigned int main_pos;
    if (s == NULL || seq == NULL || len > VKVM_SYNTH_CLIP_BYTES ||
        tone_validate(seq, (unsigned int) len, &main_pos) != 0) return -1;

    __atomic_store_n(&s->mode, (unsigned char) MODE_NONE, __ATOMIC_RELAXED);
    __atomic_store_n(&s->clip_len, 0u, __ATOMIC_RELEASE);
    post(s, CMD_STOP, 0, 0, 0);

    memcpy(s->clip, seq, len);
    __atomic_store_n(&s->clip_len, (unsigned int) len, __ATOMIC_RELEASE);
    __atomic_store_n(&s->mode, (unsigned char) MODE_TONE, __ATOMIC_RELEASE);
    post(s, CMD_REWIND, 0, 0, 0);
    return 0;
}

/* -------------------------------------------------------------- VM-core API */

int vkvm_synth_play_tone(vkvm_synth *s, int note, int duration_ms, int volume) {
    if (s == NULL || note < 0 || note > 127) {
        return -1;
    }
    return post(s, CMD_TONE, note, volume, duration_ms);
}

void vkvm_synth_start(vkvm_synth *s, int loop_count) {
    if (s != NULL) {
        post(s, CMD_START, 0, 0, loop_count);
    }
}

void vkvm_synth_stop(vkvm_synth *s) {
    if (s != NULL) {
        post(s, CMD_STOP, 0, 0, 0);
    }
}

void vkvm_synth_rewind(vkvm_synth *s) {
    if (s != NULL) {
        post(s, CMD_REWIND, 0, 0, 0);
    }
}

void vkvm_synth_set_volume(vkvm_synth *s, int level) {
    if (s != NULL) {
        if (level < 0)   { level = 0; }
        if (level > 100) { level = 100; }
        __atomic_store_n(&s->master, level, __ATOMIC_RELAXED);
    }
}

/* No SMAF here (vkvm_synth.h): MMAPI does not declare the type, so nothing reaches these. */
int vkvm_synth_load_smaf(vkvm_synth *s, const unsigned char *mmf, size_t len) {
    (void) s;
    (void) mmf;
    (void) len;
    return -1;
}

int vkvm_synth_supports_smaf(void) {
    return 0;
}

/*
 * Duration without playing the file.
 *
 * MIDI does not record it: the length is the sum of the deltas, in ticks that change
 * meaning every time a tempo event goes by. Walking the whole file here would be the only
 * place in this synth that does unbounded work on the VM core, and MMAPI is explicitly
 * allowed not to know (Player.TIME_UNKNOWN), so it does not know.
 */
long vkvm_synth_duration_ms(const vkvm_synth *s) {
    (void) s;
    return -1;
}

long vkvm_synth_position_ms(const vkvm_synth *s) {
    if (s == NULL || s->rate <= 0) {
        return -1;
    }
    return (long) (((long long) __atomic_load_n(&s->total_frames, __ATOMIC_RELAXED) * 1000)
                   / s->rate);
}

int vkvm_synth_finished(const vkvm_synth *s) {
    return (s != NULL) ? __atomic_load_n(&s->finished, __ATOMIC_ACQUIRE) : 0;
}

unsigned int vkvm_synth_passes(const vkvm_synth *s) {
    return (s != NULL) ? __atomic_load_n(&s->passes, __ATOMIC_ACQUIRE) : 0;
}

/* ------------------------------------------------------------ audio core */

static void tone_prepare_blocks(struct vkvm_synth *s, unsigned int clip_len);

static void rewind_clip(struct vkvm_synth *s) {
    int i;

    all_notes_off(s);
    s->cur_tick     = 0;
    s->to_event_q16 = 0;
    __atomic_store_n(&s->total_frames, 0L, __ATOMIC_RELAXED);
    s->tempo        = 500000;
    recompute_spt(s);

    for (i = 0; i < 16; i++) {
        s->chan_vol[i]  = 100;
        s->chan_prog[i] = 0;
    }
    /* Track cursors are re-primed by prime_tracks(), which needs clip_len. */
    s->tone_pos   = 2;      /* past VERSION, 1 */
    s->tone_res   = 64;
    s->tone_tempo = 30;
    s->tone_vol   = 100;
    s->tone_left  = 0;
    s->tone_repeat_left = 0;
    s->tone_time_rem = 0;
    s->tone_depth = 0;
    if (s->mode == MODE_TONE) {
        if (s->tone_pos + 1 < s->clip_len && (signed char) s->clip[s->tone_pos] == -3) {
            s->tone_tempo = s->clip[s->tone_pos + 1];
            s->tone_pos += 2;
        }
        if (s->tone_pos + 1 < s->clip_len && (signed char) s->clip[s->tone_pos] == -4) {
            s->tone_res = s->clip[s->tone_pos + 1];
            s->tone_pos += 2;
        }
        tone_prepare_blocks(s, s->clip_len);
    }
}

/*
 * Re-read each track's first delta.
 *
 * Separate from rewind_clip() because it needs the track start offsets, which load_midi
 * recorded as "offset of the first delta" -- so priming both rewinds the cursor and reads
 * the delta, and the two must not be done twice.
 */
static void prime_tracks(struct vkvm_synth *s, unsigned int clip_len) {
    int i;

    for (i = 0; i < s->ntracks; i++) {
        track *t = &s->tracks[i];
        unsigned int p = t->pos;
        unsigned int end = t->end < clip_len ? t->end : clip_len;

        t->running   = 0;
        t->next_tick = read_vlq(s->clip, &p, end);
        t->cur       = p;
        t->done      = (p >= end);
    }
}

static void drain(struct vkvm_synth *s);

/*
 * One MIDI event from one track. Returns after leaving the cursor on the next delta.
 */
static void step_track(struct vkvm_synth *s, track *t, unsigned int clip_len) {
    unsigned int end = t->end < clip_len ? t->end : clip_len;
    unsigned char st;
    unsigned int p = t->cur;

    if (p >= end) {
        t->done = 1;
        return;
    }
    st = s->clip[p];
    if (st & 0x80) {
        p++;
        if (st < 0xf0) {
            t->running = st;
        }
    } else {
        st = t->running;
        if (st == 0) {          /* data byte with no status ever seen: give up on it */
            t->done = 1;
            return;
        }
    }

    if (st == 0xff) {                       /* meta */
        unsigned char type;
        unsigned int  mlen;

        if (p >= end) { t->done = 1; return; }
        type = s->clip[p++];
        mlen = read_vlq(s->clip, &p, end);
        if (type == 0x51 && mlen == 3 && p + 3 <= end) {
            s->tempo = ((unsigned int) s->clip[p] << 16)
                     | ((unsigned int) s->clip[p + 1] << 8)
                     |  (unsigned int) s->clip[p + 2];
            if (s->tempo == 0) {
                s->tempo = 500000;
            }
            recompute_spt(s);
        } else if (type == 0x2f) {
            t->done = 1;
            return;
        }
        p += mlen;
        if (p > end) { p = end; }
    } else if (st == 0xf0 || st == 0xf7) {  /* sysex: length-prefixed, skipped whole */
        unsigned int mlen = read_vlq(s->clip, &p, end);

        p += mlen;
        if (p > end) { p = end; }
    } else {
        unsigned char hi   = (unsigned char) (st & 0xf0);
        int           chan = st & 0x0f;
        unsigned char d1   = 0, d2 = 0;

        if (p < end) { d1 = s->clip[p++]; }
        if (hi != 0xc0 && hi != 0xd0) {
            if (p < end) { d2 = s->clip[p++]; }
        }
        switch (hi) {
        case 0x90:
            if (d2 > 0) {
                int vel = (d2 * s->chan_vol[chan]) / 100;
                note_on(s, chan, d1, vel, -1, 0);
            } else {
                note_off(s, chan, d1);
            }
            break;
        case 0x80:
            note_off(s, chan, d1);
            break;
        case 0xb0:
            if (d1 == 7) {                          /* channel volume */
                s->chan_vol[chan] = (unsigned char) ((d2 * 100) / 127);
            } else if (d1 == 120 || d1 == 123) {    /* all sound / all notes off */
                int i;
                for (i = 0; i < s->max_voices; i++) {
                    if (s->voices[i].active && s->voices[i].chan == chan) {
                        note_off(s, chan, s->voices[i].note);
                    }
                }
            }
            break;
        case 0xc0:
            s->chan_prog[chan] = d1;
            break;
        default:
            break;                                  /* aftertouch, bend: not rendered */
        }
    }

    /* Next delta. */
    if (p < end) {
        unsigned int d = read_vlq(s->clip, &p, end);

        t->next_tick += d;
        t->cur = p;
        if (p >= end) {
            /* The delta was the last thing in the track; there is no event after it. */
            t->done = 1;
        }
    } else {
        t->cur  = end;
        t->done = 1;
    }
}


/* Ticks until the earliest pending event, or -1 when none are pending. */
static long next_event_delta(const struct vkvm_synth *s) {
    long best = -1;
    int i;

    for (i = 0; i < s->ntracks; i++) {
        const track *t = &s->tracks[i];
        long d;

        if (t->done) {
            continue;
        }
        d = (long) t->next_tick - (long) s->cur_tick;
        if (d < 0) {
            d = 0;
        }
        if (best < 0 || d < best) {
            best = d;
        }
    }
    return best;
}

/* A load and a store: the audio core is the only writer, and Cortex-M0+ has no atomic add. */
static void count_pass(struct vkvm_synth *s) {
    __atomic_store_n(&s->passes, __atomic_load_n(&s->passes, __ATOMIC_RELAXED) + 1u,
                     __ATOMIC_RELEASE);
}

static void clip_ended(struct vkvm_synth *s, unsigned int clip_len) {
    count_pass(s);
    if (s->loop_left > 0) {
        s->loop_left--;
    }
    if (s->loop_left == 0) {
        s->playing = 0;
        all_notes_off(s);
        __atomic_store_n(&s->finished, 1, __ATOMIC_RELEASE);
        return;
    }
    rewind_clip(s);
    if (s->mode == MODE_SMF) {
        prime_tracks(s, clip_len);
    }
}

/* Build summaries on the audio core after a rewind. Definitions are ordered, so a block
 * can consult the summary of every block it is allowed to call without recursion. */
static void tone_prepare_blocks(struct vkvm_synth *s, unsigned int clip_len) {
    unsigned int p = 2, q;
    int i;
    memset(s->tone_def_summary, 0, sizeof(s->tone_def_summary));
    memset(s->tone_latest_def, 0xff, sizeof(s->tone_latest_def));
    s->tone_def_count = 0;
    while (p + 1 < clip_len && ((signed char) s->clip[p] == -3 ||
                                (signed char) s->clip[p] == -4)) p += 2;
    while (p + 1 < clip_len && (signed char) s->clip[p] == -5) {
        int id = s->clip[p + 1];
        unsigned int def = s->tone_def_count;
        unsigned char timed = 0, vol_set = 0, vol = 100;
        p += 2; q = p;
        while (q + 1 < clip_len && (signed char) s->clip[q] != -6) {
            int a = (signed char) s->clip[q++];
            if (a == -7) {
                int called = s->clip[q++];
                if (called < 128 && s->tone_latest_def[called] != 0xffffu) {
                    unsigned int prior = s->tone_latest_def[called];
                    timed |= (s->tone_def_summary[prior] & 0x80u) != 0;
                    if ((s->tone_def_summary[prior] & 0x7fu) != 127u) {
                        vol_set = 1; vol = s->tone_def_summary[prior] & 0x7fu;
                    }
                }
            } else if (a == -8) {
                vol = s->clip[q++]; vol_set = 1;
            } else if (a == -9) {
                q += 3; timed = 1;
            } else {
                q += 1; timed = 1;
            }
        }
        if (def < TONE_STACK_MAX) {
            s->tone_def_summary[def] = (unsigned char) (timed ? 0x80u : 0u);
            s->tone_def_summary[def] |= (unsigned char) (vol_set ? vol : 127);
            if (id < 128) s->tone_latest_def[id] = (unsigned short) def;
            s->tone_def_count++;
        }
        p = q + 2;
    }
    s->tone_main_timed = 0;
    for (i = (int) p; i + 1 < (int) clip_len; ) {
        int a = (signed char) s->clip[i++];
        if (a == -7) {
            int id = s->clip[i++];
            if (id < 128 && s->tone_latest_def[id] != 0xffffu) {
                unsigned int def = s->tone_latest_def[id];
                s->tone_main_timed |= (s->tone_def_summary[def] & 0x80u) != 0;
            }
        } else if (a == -8) {
            i++;
        } else if (a == -9) {
            i += 3; s->tone_main_timed = 1;
        } else {
            i += 1; s->tone_main_timed = 1;
        }
    }
    s->tone_pos = p;
}

/* Advance the SMF cursor by exactly the events due now. */
static void smf_events_due(struct vkvm_synth *s, unsigned int clip_len) {
    int guard = 0;

    for (;;) {
        long d = next_event_delta(s);
        int i;

        if (d < 0) {
            clip_ended(s, clip_len);
            return;
        }
        if (d > 0) {
            s->to_event_q16 += (unsigned long long) d * s->spt_q16;
            s->cur_tick     += (unsigned int) d;
            return;
        }
        /* Everything at this tick, in track order. */
        for (i = 0; i < s->ntracks; i++) {
            if (!s->tracks[i].done && s->tracks[i].next_tick <= s->cur_tick) {
                step_track(s, &s->tracks[i], clip_len);
            }
        }
        if (++guard > 4096) {
            /* A malformed file with a cycle of zero-length events. Stop rather than hang
             * the audio core, which would take the whole board with it. */
            clip_ended(s, clip_len);
            return;
        }
    }
}

/* -------------------------------------------------------- tone sequences */

static int tone_find_block(const struct vkvm_synth *s, unsigned int before,
                           int id, unsigned int *start, unsigned int *def_index) {
    unsigned int p = 2, q;
    unsigned int n = 0;
    int found = 0;
    while (p + 1 < before && ((signed char) s->clip[p] == -3 ||
                              (signed char) s->clip[p] == -4)) p += 2;
    while (p < before && p + 1 < before && (signed char) s->clip[p] == -5) {
        int bid = s->clip[p + 1];
        p += 2; q = p;
        while (q + 1 < before && (signed char) s->clip[q] != -6) {
            int a = (signed char) s->clip[q++];
            if (a == -9) q += 3;
            else if (a == -7 || a == -8 || a >= -1) q += 1;
            else return 0;
        }
        if (q + 1 >= before || (signed char) s->clip[q] != -6) break;
        if (bid == id) { *start = p; *def_index = n; found = 1; }
        p = q + 2; n++;
    }
    return found;
}

static void tone_next(struct vkvm_synth *s, unsigned int clip_len) {
    for (;;) {
        signed char a, b;
        unsigned int start, def = TONE_STACK_MAX;
        if (s->tone_depth > 0 && (s->tone_pos >= clip_len ||
                                  (signed char) s->clip[s->tone_pos] == -6)) {
            s->tone_pos = s->tone_ret[--s->tone_depth];
            continue;
        }
        if (s->tone_repeat_left > 0) {
            a = (signed char) s->tone_repeat_note;
            b = (signed char) s->tone_repeat_dur;
            goto tone_event;
        }
        if (s->tone_pos >= clip_len) {
            if (s->tone_depth == 0 && !s->tone_main_timed) {
                count_pass(s);
                if (s->loop_left < 0) {
                    s->tone_left = 1;
                    return;
                }
                s->playing = 0;
                all_notes_off(s);
                __atomic_store_n(&s->finished, 1, __ATOMIC_RELEASE);
                return;
            }
            clip_ended(s, clip_len); return;
        }
        if (s->tone_pos + 1 >= clip_len) {
            clip_ended(s, clip_len); return;
        }
        a = (signed char) s->clip[s->tone_pos];
        if (a == -7) {
            int id;
            if (s->tone_pos + 1 >= clip_len || s->tone_depth >= TONE_STACK_MAX) {
                clip_ended(s, clip_len); return;
            }
            id = s->clip[s->tone_pos + 1];
            if (!tone_find_block(s, s->tone_pos, id, &start, &def)) {
                clip_ended(s, clip_len); return;
            }
            {
                if (def < TONE_STACK_MAX && !(s->tone_def_summary[def] & 0x80u)) {
                    if ((s->tone_def_summary[def] & 0x7fu) != 127u)
                        s->tone_vol = s->tone_def_summary[def] & 0x7fu;
                    s->tone_pos += 2;
                    continue;
                }
            }
            s->tone_ret[s->tone_depth] = (unsigned short) (s->tone_pos + 2);
            s->tone_depth++;
            s->tone_pos = start;
            continue;
        }
        if (a == -3 || a == -4 || a == -8) {
            if (s->tone_pos + 1 >= clip_len) { clip_ended(s, clip_len); return; }
            b = (signed char) s->clip[s->tone_pos + 1];
            if (a == -3) { s->tone_tempo = (unsigned int) b; s->tone_time_rem = 0; }
            else if (a == -4) { s->tone_res = (unsigned int) b; s->tone_time_rem = 0; }
            else s->tone_vol = b;
            s->tone_pos += 2;
            continue;
        }
        if (a == -9) {
            if (s->tone_pos + 3 >= clip_len) { clip_ended(s, clip_len); return; }
            s->tone_repeat_left = s->clip[s->tone_pos + 1];
            s->tone_repeat_note = s->clip[s->tone_pos + 2];
            s->tone_repeat_dur = s->clip[s->tone_pos + 3];
            s->tone_pos += 4;
            a = (signed char) s->tone_repeat_note;
            b = (signed char) s->tone_repeat_dur;
        } else {
            if (s->tone_pos + 1 >= clip_len) { clip_ended(s, clip_len); return; }
            b = (signed char) s->clip[s->tone_pos + 1];
            s->tone_pos += 2;
        }
tone_event:
        {
            uint64_t den = (uint64_t) s->tone_res * s->tone_tempo;
            uint64_t num = (uint64_t) s->rate * (unsigned int) b * 60u + s->tone_time_rem;
            long frames = (long) (num / den);
            s->tone_time_rem = num % den;
            if (frames < 1) frames = 1;
            tone_notes_off(s);
            s->tone_left = frames;
            if (a >= 0) note_on(s, 0, a, (s->tone_vol * 127) / 100, frames, 1);
            if (s->tone_repeat_left > 0) s->tone_repeat_left--;
            return;
        }
    }
}

/* ------------------------------------------------------------- rendering */

static void drain(struct vkvm_synth *s) {
    unsigned int tail = __atomic_load_n(&s->ring_tail, __ATOMIC_RELAXED);
    unsigned int head = __atomic_load_n(&s->ring_head, __ATOMIC_ACQUIRE);

    while ((tail & (CMD_RING - 1u)) != (head & (CMD_RING - 1u))) {
        cmd *c = &s->ring[tail & (CMD_RING - 1u)];

        switch (c->op) {
        case CMD_START:
            s->loop_left = c->c;
            __atomic_store_n(&s->finished, 0, __ATOMIC_RELAXED);
            if (!s->playing) {
                s->playing = 1;
            }
            break;
        case CMD_STOP:
            s->playing = 0;
            all_notes_off(s);
            break;
        case CMD_REWIND:
            s->pending_rewind = 1;
            break;
        case CMD_TONE: {
            int frames = ms_to_frames(s, c->c);
            int vol    = c->b;

            if (frames < 1) { frames = 1; }
            if (vol < 0)    { vol = 0; }
            if (vol > 100)  { vol = 100; }
            note_on(s, 0, c->a, (vol * 127) / 100, frames, 0);
            break;
        }
        default:
            break;
        }
        tail = (tail + 1u) & (CMD_RING - 1u);
    }
    __atomic_store_n(&s->ring_tail, tail, __ATOMIC_RELEASE);
}

/* Sum the voices for n frames and write them out. */
static void render_voices(struct vkvm_synth *s, short *out, size_t n) {
    size_t f;
    int i;
    /* The ring acquire in drain() orders a pre-start volume before this load. */
    int master = __atomic_load_n(&s->master, __ATOMIC_RELAXED);

    for (f = 0; f < n; f++) {
        int acc = 0;

        for (i = 0; i < s->max_voices; i++) {
            voice *v = &s->voices[i];
            int sample, amp;

            if (!v->active) {
                continue;
            }
            switch (v->wave) {
            case WAVE_NOISE:
                /* xorshift; one bit is enough for a hi-hat. */
                v->noise ^= v->noise << 13;
                v->noise ^= v->noise >> 17;
                v->noise ^= v->noise << 5;
                sample = (v->noise & 0x10000u) ? VOICE_PEAK : -VOICE_PEAK;
                break;
            case WAVE_TRIANGLE: {
                unsigned int q = v->phase >> 16;            /* 0..65535 */
                int tri;

                if (q < 32768u) {
                    tri = (int) q * 2 - 32768;
                } else {
                    tri = 32768 - ((int) q - 32768) * 2;
                }
                sample = (tri * VOICE_PEAK) >> 15;
                v->phase += v->phase_inc;
                break;
            }
            default:
                sample = (v->phase & 0x80000000u) ? VOICE_PEAK : -VOICE_PEAK;
                v->phase += v->phase_inc;
                break;
            }

            /* Envelope, then velocity. */
            if (v->stage == ST_ATTACK) {
                v->env += v->env_step;
                if (v->env >= 65536) {
                    v->env = 65536;
                    if (v->percussive) {
                        v->stage    = ST_RELEASE;   /* straight into the decay */
                        v->env_step = v->decay_step;
                    } else {
                        v->stage = ST_SUSTAIN;
                    }
                }
            } else if (v->stage == ST_RELEASE) {
                v->env += v->env_step;
                if (v->env <= 0) {
                    v->env    = 0;
                    v->active = 0;
                    v->stage  = ST_IDLE;
                    continue;
                }
            }
            if (v->ttl > 0) {
                if (--v->ttl == 0) {
                    int release_frames = ms_to_frames(s, 20);

                    if (release_frames < 1) { release_frames = 1; }
                    v->stage    = ST_RELEASE;
                    v->env_step = -(65536 / release_frames);
                }
            }

            amp = (sample * v->env) >> 16;
            amp = (amp * v->gain) >> 8;
            acc += (amp * v->vel) >> 7;
        }

        acc = (acc * master) / 100;
        if (acc >  32767) { acc =  32767; }
        if (acc < -32768) { acc = -32768; }

        if (s->channels == 2) {
            *out++ = (short) acc;
            *out++ = (short) acc;
        } else {
            *out++ = (short) acc;
        }
    }
}

size_t vkvm_synth_render(vkvm_synth *s, short *out, size_t frames) {
    /*
     * Read the clip length ONCE. Everything below bounds-checks against this local, so a
     * concurrent load can make the music wrong for one block but cannot make a read leave
     * the arena. See the header comment.
     */
    unsigned int clip_len;
    unsigned char mode;
    size_t remaining = frames;

    if (s == NULL || out == NULL) {
        return 0;
    }
    clip_len = __atomic_load_n(&s->clip_len, __ATOMIC_ACQUIRE);
    mode     = __atomic_load_n(&s->mode, __ATOMIC_ACQUIRE);

    drain(s);
    if (s->pending_rewind) {
        s->pending_rewind = 0;
        rewind_clip(s);
        if (mode == MODE_SMF) {
            prime_tracks(s, clip_len);
        }
    }

    while (remaining > 0) {
        size_t n = remaining;

        if (s->playing && clip_len > 0) {
            if (mode == MODE_SMF) {
                if ((s->to_event_q16 >> 16) == 0) {
                    smf_events_due(s, clip_len);
                }
                if (s->playing) {
                    unsigned long long avail = s->to_event_q16 >> 16;

                    if (avail < n) {
                        n = (size_t) avail;
                    }
                }
            } else if (mode == MODE_TONE) {
                if (s->tone_left <= 0) {
                    tone_next(s, clip_len);
                }
                if (s->playing && (unsigned long) s->tone_left < n) {
                    n = (size_t) s->tone_left;
                }
            }
        }

        if (n == 0) {
            /*
             * Events land on the same sample. Loop again to process them; the guard in
             * smf_events_due() is what stops a malformed file spinning here.
             */
            if (!s->playing) {
                n = remaining;
            } else {
                continue;
            }
        }

        render_voices(s, out, n);
        out           += n * (size_t) s->channels;
        remaining     -= n;
        __atomic_store_n(&s->total_frames,
                         __atomic_load_n(&s->total_frames, __ATOMIC_RELAXED) + (long) n,
                         __ATOMIC_RELAXED);

        if (s->playing) {
            if (mode == MODE_SMF) {
                unsigned long long consumed = (unsigned long long) n << 16;

                s->to_event_q16 = (s->to_event_q16 > consumed)
                                ? s->to_event_q16 - consumed : 0;
            } else if (mode == MODE_TONE) {
                s->tone_left -= (long) n;
                if (s->tone_left <= 0 && s->playing) {
                    tone_next(s, clip_len);
                }
            }
        }
    }
    return frames;
}
