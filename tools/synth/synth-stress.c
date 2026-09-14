/*
 * The two-core arrangement, on a host, under a sanitiser.
 *
 * One thread does nothing but render (that is the audio core); the other hammers every
 * control entry point (that is the VM core). It is the only test that can find the class of
 * bug this design is shaped to avoid, and it has to run under ThreadSanitizer to be worth
 * anything -- without it the race is real and the output is merely wrong.
 *
 *   make tsan && ./synth-stress 60
 */

#include "vkvm_synth.h"

#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

static vkvm_synth  *synth;
static int          stop_flag;      /* touched with atomics; see below */
static unsigned long long rendered; /* audio thread only, read after join */

static void *audio_core(void *arg) {
    static short block[256];

    (void) arg;
    while (!__atomic_load_n(&stop_flag, __ATOMIC_ACQUIRE)) {
        rendered += vkvm_synth_render(synth, block, 256);
    }
    return NULL;
}

int main(int argc, char **argv) {
    static const unsigned char seq[] = {
        (unsigned char) -2, 1, (unsigned char) -3, 30,
        60, 8, 62, 8, 64, 8, (unsigned char) -1, 8, 67, 16
    };
    unsigned char *arena;
    pthread_t t;
    int seconds = (argc > 1) ? atoi(argv[1]) : 5;
    time_t end;
    unsigned long n = 0;

    arena = malloc(vkvm_synth_arena_size(8));
    synth = vkvm_synth_create(22050, 1, 8, arena, vkvm_synth_arena_size(8));
    if (synth == NULL) { return 1; }
    vkvm_synth_load_tone_seq(synth, seq, sizeof(seq));

    pthread_create(&t, NULL, audio_core, NULL);
    end = time(NULL) + seconds;
    while (time(NULL) < end) {
        vkvm_synth_start(synth, (n % 7 == 0) ? -1 : 2);
        vkvm_synth_set_volume(synth, (int) (n % 101));
        vkvm_synth_play_tone(synth, 60 + (int) (n % 24), 40, 80);
        (void) vkvm_synth_position_ms(synth);
        (void) vkvm_synth_finished(synth);
        if (n % 3 == 0) { vkvm_synth_stop(synth); }
        if (n % 5 == 0) { vkvm_synth_rewind(synth); }
        n++;
    }
    __atomic_store_n(&stop_flag, 1, __ATOMIC_RELEASE);
    pthread_join(t, NULL);

    printf("%lu control rounds, %llu frames rendered, no crash\n", n, rendered);
    return 0;
}
