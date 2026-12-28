/*
 * The synthesiser: bytes of MIDI in, PCM out.
 *
 * Portable C. No board, no phoneME, no operating system, no floating point. It can be
 * built and heard on a desktop before any of this project's hardware is involved, and that
 * is the point -- "no sound" otherwise has three possible layers (synthesis, transport,
 * MMAPI state) and separating them after the fact is expensive.
 *
 * WHY SYNTHESIS AND NOT PLAYBACK
 *
 * J2ME game audio is overwhelmingly MIDI and MMAPI tone sequences, which is to say it is
 * computed, not stored. That is why it fits a spare core so well: it costs CPU at a
 * constant rate and touches nothing else. Sampled audio would be a memory-bandwidth
 * problem instead, and a much less interesting one.
 *
 * THREADING: THIS FILE OWNS THE WHOLE STORY
 *
 * vkvm_synth_render() is called from the audio core. EVERY OTHER FUNCTION HERE is called
 * from the VM core. That is two threads on one object, and rather than push the problem
 * outward, the implementation absorbs it: the control functions do not mutate playback
 * state directly. They post commands to an internal single-producer ring which render() drains at
 * the top of each block. Master volume is sampled separately so the latest level wins.
 *
 * The consequence for callers is that control is asynchronous -- vkvm_synth_stop() returns
 * before the sound stops, up to one block later. MMAPI tolerates this; a Player.stop() that
 * takes 20ms is indistinguishable from one that does not.
 *
 * The consequence for the implementer is that concurrency lives in one file, written and
 * tested by one person, on a host with two threads and a sanitiser. Nowhere else in this
 * design are two cores allowed to touch the same object.
 *
 * MEMORY IS THE CALLER'S, AND VISIBLE
 *
 * No malloc. The caller supplies an arena and the ceiling is therefore a number someone
 * chose rather than a number that emerges. On an RP2350 there are 43KB free in the whole
 * machine, so a synthesiser that silently grew would take the frame buffer with it.
 */

#ifndef VKVM_SYNTH_H
#define VKVM_SYNTH_H

#include <stddef.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef struct vkvm_synth vkvm_synth;

/*
 * How much arena a given voice count needs. Lets a caller size a static buffer without
 * knowing the layout, and lets the two boards choose differently: an ESP32-S3 with PSRAM
 * can afford voices an RP2350 cannot.
 */
size_t vkvm_synth_arena_size(int max_voices);

/*
 * mem must stay valid for the object's life and be at least vkvm_synth_arena_size(voices).
 * Returns NULL if it is too small. rate_hz and channels must match what the sink was
 * opened with -- there is no resampler here.
 */
vkvm_synth *vkvm_synth_create(int rate_hz, int channels, int max_voices,
                              void *mem, size_t mem_size);

/* ---- VM core only, below, except where marked ---- */

/*
 * Hand over a clip. The bytes are COPIED into the arena, because the caller's buffer is a
 * Java array that a compacting GC will move (see vkvm_core1.h). Returns 0, or -1 if the
 * data is not a format this understands or does not fit.
 *
 * A Standard MIDI File, format 0 or 1. Format 2 may be rejected: MIDlets do not use it.
 */
int vkvm_synth_load_midi(vkvm_synth *s, const unsigned char *smf, size_t len);

/*
 * An MMAPI tone sequence (javax.microedition.media.control.ToneControl), including the
 * version-1 tempo, resolution, volume, repeat, and block opcodes. The native loader checks
 * the complete grammar before replacing the current clip. Block calls bind to the last
 * complete definition before the call position and use a fixed stack sized from the clip capacity.
 * A separate entry point rather than a format sniff, because the caller already knows which
 * one it has -- MMAPI's content type said so.
 */
int vkvm_synth_load_tone_seq(vkvm_synth *s, const unsigned char *seq, size_t len);

/*
 * A SMAF file (.mmf, "MMMD"). Returns -1 from a synthesiser that cannot play SMAF, which
 * is every synthesiser except the micro-smaf-synth one; vkvm_synth_supports_smaf() says
 * which, so MMAPI can decline the content type up front instead of creating a silent Player.
 */
int vkvm_synth_load_smaf(vkvm_synth *s, const unsigned char *mmf, size_t len);
int vkvm_synth_supports_smaf(void);

/*
 * Manager.playTone(): one note, no clip. Takes effect immediately and does not disturb a
 * loaded clip, because MIDlets use it for interface blips over background music.
 * note is a MIDI note number, volume is 0..100.
 */
int vkvm_synth_play_tone(vkvm_synth *s, int note, int duration_ms, int volume);

/*
 * loop_count: 1 plays once, n plays n times, -1 repeats until stopped (MMAPI's
 * Player.setLoopCount(-1) means indefinite).
 */
void vkvm_synth_start(vkvm_synth *s, int loop_count);
void vkvm_synth_stop(vkvm_synth *s);
void vkvm_synth_rewind(vkvm_synth *s);

/* 0..100, MMAPI's VolumeControl range. */
void vkvm_synth_set_volume(vkvm_synth *s, int level);

/* -1 when unknown, which is a legal MMAPI answer (Player.TIME_UNKNOWN). */
long vkvm_synth_duration_ms(const vkvm_synth *s);
long vkvm_synth_position_ms(const vkvm_synth *s);

/*
 * Nonzero once the clip has finished and will not resume. Polled by the VM core, which
 * turns it into JAVACALL_EVENT_MEDIA_END_OF_MEDIA -- the synth must not post that itself,
 * for the reason in vkvm_core1.h. Clears on the next start().
 */
int vkvm_synth_finished(const vkvm_synth *s);

/*
 * How many times a clip has reached its end, repeats included. It only counts up, over
 * loads and starts too, so the VM core compares it with the count it saw before to report
 * every pass of a loop that the synthesiser repeats itself.
 */
unsigned int vkvm_synth_passes(const vkvm_synth *s);

/* ---- audio core only ---- */

/*
 * Render exactly this many frames. Returns frames written; a synth with nothing to play
 * writes silence and returns the full count, so that the sink's underrun counter keeps
 * meaning "too slow".
 *
 * This is the function with a deadline. At 22050Hz and 256-frame blocks it is called every
 * 11.6ms and must finish well inside that.
 */
size_t vkvm_synth_render(vkvm_synth *s, short *out, size_t frames);

#ifdef __cplusplus
}
#endif

#endif /* VKVM_SYNTH_H */
