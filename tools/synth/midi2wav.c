/*
 * Hear the synthesiser without any hardware: a .mid or a tone sequence in, a .wav out.
 *
 * This exists because "no sound" on a board has three possible causes -- synthesis,
 * transport, MMAPI state -- and only this one can be checked by listening. It links
 * synth.c and nothing else: no phoneME, no javacall, no board.
 *
 *   midi2wav song.mid out.wav [seconds] [rate] [voices]
 *   midi2wav --tone out.wav                  a built-in tone sequence
 *   midi2wav --scale out.wav                 twelve semitones, for checking tuning
 */

#include "vkvm_synth.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static void put32(FILE *f, unsigned int v) {
    fputc(v & 0xff, f); fputc((v >> 8) & 0xff, f);
    fputc((v >> 16) & 0xff, f); fputc((v >> 24) & 0xff, f);
}
static void put16(FILE *f, unsigned int v) {
    fputc(v & 0xff, f); fputc((v >> 8) & 0xff, f);
}

static void wav_header(FILE *f, int rate, int channels, unsigned int data_bytes) {
    fwrite("RIFF", 1, 4, f); put32(f, 36 + data_bytes);
    fwrite("WAVEfmt ", 1, 8, f); put32(f, 16);
    put16(f, 1); put16(f, (unsigned) channels);
    put32(f, (unsigned) rate);
    put32(f, (unsigned) (rate * channels * 2));
    put16(f, (unsigned) (channels * 2)); put16(f, 16);
    fwrite("data", 1, 4, f); put32(f, data_bytes);
}

int main(int argc, char **argv) {
    static unsigned char clip[65536];
    static short block[512 * 2];
    unsigned char *arena;
    vkvm_synth *s;
    FILE *in, *out;
    size_t clip_len = 0, total = 0;
    const char *inpath = NULL, *outpath = NULL;
    int seconds = 10, rate = 22050, voices = 8, channels = 1;
    int mode_tone = 0, mode_scale = 0, i;

    if (argc >= 3 && strcmp(argv[1], "--tone") == 0) {
        mode_tone = 1; outpath = argv[2];
    } else if (argc >= 3 && strcmp(argv[1], "--scale") == 0) {
        mode_scale = 1; outpath = argv[2];
    } else if (argc >= 3) {
        inpath = argv[1]; outpath = argv[2];
        if (argc > 3) { seconds = atoi(argv[3]); }
        if (argc > 4) { rate    = atoi(argv[4]); }
        if (argc > 5) { voices  = atoi(argv[5]); }
    } else {
        fprintf(stderr, "usage: midi2wav in.mid out.wav [secs] [rate] [voices]\n"
                        "       midi2wav --tone|--scale out.wav\n");
        return 2;
    }

    arena = malloc(vkvm_synth_arena_size(voices));   /* the HOST may malloc; synth.c may not */
    if (arena == NULL) { return 1; }
    s = vkvm_synth_create(rate, channels, voices, arena, vkvm_synth_arena_size(voices));
    if (s == NULL) { fprintf(stderr, "create failed\n"); return 1; }

    if (mode_scale) {
        /* A chromatic octave from A4, half a second per note, as a tone sequence. */
        clip[0] = (unsigned char) -2; clip[1] = 1;
        clip[2] = (unsigned char) -3; clip[3] = 30;    /* TEMPO 30 -> 120bpm */
        clip[4] = (unsigned char) -4; clip[5] = 64;    /* RESOLUTION */
        clip_len = 6;
        for (i = 0; i <= 12; i++) {
            clip[clip_len++] = (unsigned char) (69 + i);
            clip[clip_len++] = 16;                     /* one quarter note = 500ms */
        }
        seconds = 8; /* 13 notes take 6.5 seconds; leave a little tail. */
        if (vkvm_synth_load_tone_seq(s, clip, clip_len) != 0) {
            fprintf(stderr, "tone seq rejected\n"); return 1;
        }
    } else if (mode_tone) {
        static const unsigned char seq[] = {
            (unsigned char) -2, 1, (unsigned char) -3, 30, (unsigned char) -4, 64,
            60, 16, 62, 16, 64, 16, 65, 16, 67, 32, (unsigned char) -1, 16, 67, 32
        };
        seconds = 6;
        if (vkvm_synth_load_tone_seq(s, seq, sizeof(seq)) != 0) {
            fprintf(stderr, "tone seq rejected\n"); return 1;
        }
    } else {
        in = fopen(inpath, "rb");
        if (in == NULL) { perror(inpath); return 1; }
        clip_len = fread(clip, 1, sizeof(clip), in);
        fclose(in);
        if (vkvm_synth_load_midi(s, clip, clip_len) != 0) {
            fprintf(stderr, "%s: not a MIDI file this understands "
                            "(format 0/1, ticks-per-quarter, <= 8KB)\n", inpath);
            return 1;
        }
    }

    out = fopen(outpath, "wb");
    if (out == NULL) { perror(outpath); return 1; }
    wav_header(out, rate, channels, 0);

    vkvm_synth_start(s, 1);
    while (total < (size_t) (rate * seconds)) {
        size_t n = vkvm_synth_render(s, block, 512);

        fwrite(block, sizeof(short), n * (size_t) channels, out);
        total += n;
        if (vkvm_synth_finished(s)) {
            break;
        }
    }

    /* Rewrite the sizes now that the length is known. */
    fseek(out, 0, SEEK_SET);
    wav_header(out, rate, channels, (unsigned int) (total * channels * 2));
    fclose(out);

    printf("%s  %lu frames  %.2fs  %s\n", outpath, (unsigned long) total,
           (double) total / rate, vkvm_synth_finished(s) ? "reached end" : "cut off");
    return 0;
}
