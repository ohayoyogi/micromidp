/*
 * Renders two seconds of a one-note-and-one-drum Standard MIDI File through the glue of
 * targets/common/synth_mss.c (vkvm_synth_*) and prints a hash of the samples. tests/test_mss_profile.py
 * runs it with different VKVM_MSS_PROFILE settings and compares the hashes.
 */
#include "vkvm_synth.h"

#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>

static const unsigned char smf[] = {
    'M', 'T', 'h', 'd', 0, 0, 0, 6, 0, 0, 0, 1, 0, 96,
    'M', 'T', 'r', 'k', 0, 0, 0, 25,
    0x00, 0xC0, 24,                 /* program 24 (nylon guitar) on channel 0 */
    0x00, 0x90, 60, 100,            /* note on */
    0x00, 0x99, 38, 110,            /* a snare on channel 10 */
    0x60, 0x80, 60, 0,              /* note off after one beat */
    0x60, 0x99, 36, 110,            /* a kick */
    0x60, 0xFF, 0x2F, 0x00,
};

int main(void) {
    enum { RATE = 22050, VOICES = 8, FRAMES = 2 * RATE };
    size_t arena = vkvm_synth_arena_size(VOICES) + 65536;
    void *mem = aligned_alloc(8, (arena + 7u) & ~(size_t) 7u);
    vkvm_synth *s = vkvm_synth_create(RATE, 1, VOICES, mem, arena);
    static short pcm[FRAMES];
    uint32_t h = 2166136261u;

    if (s == NULL || vkvm_synth_load_midi(s, smf, sizeof smf) != 0) {
        fprintf(stderr, "cannot create the synthesiser or load the clip\n");
        return 1;
    }
    vkvm_synth_start(s, 1);
    for (size_t done = 0; done < FRAMES; done += 256) {
        vkvm_synth_render(s, pcm + done, 256);
    }
    for (size_t i = 0; i < FRAMES; ++i) {
        h = (h ^ (uint16_t) pcm[i]) * 16777619u;
    }
    printf("%08x\n", (unsigned) h);
    return 0;
}
