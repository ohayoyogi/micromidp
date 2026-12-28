/*
 * Looping Players (multimedia.c) against a synthesiser that only counts: one END_OF_MEDIA
 * per pass, one at a time, and the clip goes on by itself exactly when MIDP wants it to.
 */
#include <stdio.h>
#include <string.h>

#include "javacall_multimedia.h"
#include "javanotify_multimedia.h"
#include "vkvm_media.h"
#include "vkvm_synth.h"
#include "vkvm_log.h"

static int failures;
#define CHECK(x) do { if (!(x)) { printf("media-loop-test.c:%d: %s\n", __LINE__, #x); failures++; } } while (0)

struct vkvm_synth { int playing, left, finished, starts, stops; unsigned int passes; };
static struct vkvm_synth syn;
static int eoms;

/* ---- the synthesiser: pass() plays the clip to its end once */
static void pass(void) {
    if (!syn.playing) { return; }
    syn.passes++;
    if (syn.left > 0 && --syn.left == 0) { syn.playing = 0; syn.finished = 1; }
}
void vkvm_synth_start(vkvm_synth *s, int n) { s->playing = 1; s->left = n; s->finished = 0; s->starts++; }
void vkvm_synth_stop(vkvm_synth *s) { s->playing = 0; s->stops++; }
void vkvm_synth_rewind(vkvm_synth *s) { (void) s; }
int vkvm_synth_finished(const vkvm_synth *s) { return s->finished; }
unsigned int vkvm_synth_passes(const vkvm_synth *s) { return s->passes; }
int vkvm_synth_load_midi(vkvm_synth *s, const unsigned char *b, size_t n) { (void) s; (void) b; (void) n; return 0; }
int vkvm_synth_load_tone_seq(vkvm_synth *s, const unsigned char *b, size_t n) { return vkvm_synth_load_midi(s, b, n); }
int vkvm_synth_load_smaf(vkvm_synth *s, const unsigned char *b, size_t n) { return vkvm_synth_load_midi(s, b, n); }
int vkvm_synth_supports_smaf(void) { return 1; }
int vkvm_synth_play_tone(vkvm_synth *s, int n, int d, int v) { (void) s; (void) n; (void) d; (void) v; return 0; }
void vkvm_synth_set_volume(vkvm_synth *s, int v) { (void) s; (void) v; }
long vkvm_synth_duration_ms(const vkvm_synth *s) { (void) s; return 1000; }
long vkvm_synth_position_ms(const vkvm_synth *s) { (void) s; return 0; }
void vkvm_log_printf(const char *f, ...) { (void) f; }
void javanotify_on_media_notification(javacall_media_notification_type t, int app, int player,
                                      javacall_result r, void *d) {
    (void) app; (void) player; (void) r; (void) d;
    if (t == JAVACALL_EVENT_MEDIA_END_OF_MEDIA) { eoms++; }
}

static javacall_handle player_with(int loops) {
    static const unsigned char midi[] = "MThd----";
    javacall_handle h = NULL;
    const void *buf = NULL;
    long max = 0, n = 8;

    memset(&syn, 0, sizeof(syn));
    syn.passes = 0xfffffffeu;           /* the count may wrap */
    eoms = 0;
    vkvm_media_attach(&syn);
    CHECK(javacall_media_create(0, 1, NULL, 0, &h) == JAVACALL_OK);
    javacall_media_set_whole_content_size(h, n);
    CHECK(javacall_media_get_buffer_address(h, &buf, &max) == JAVACALL_OK && max >= n);
    memcpy((void *) buf, midi, (size_t) n);
    javacall_media_do_buffering(h, buf, &n, NULL, NULL);
    javacall_media_do_buffering(h, NULL, NULL, NULL, NULL);
    javacall_media_set_loop_count(h, loops);
    CHECK(javacall_media_start(h) == JAVACALL_OK);
    CHECK(syn.playing && syn.left == loops);
    vkvm_media_poll();
    CHECK(eoms == 0);
    return h;
}
static int polled(void) { int before = eoms; vkvm_media_poll(); vkvm_media_poll(); return eoms - before; }

int main(void) {
    javacall_handle h = player_with(3);

    pass();
    CHECK(polled() == 1);
    CHECK(javacall_media_continue_loop(h, 2) == JAVACALL_TRUE);
    pass();
    CHECK(polled() == 1);
    pass();                             /* the last pass ends before MIDP has answered */
    CHECK(polled() == 0);
    CHECK(javacall_media_continue_loop(h, 1) == JAVACALL_TRUE);
    CHECK(polled() == 1);
    CHECK(javacall_media_continue_loop(h, 0) == JAVACALL_FALSE);
    CHECK(syn.starts == 1 && syn.stops == 0 && polled() == 0);
    javacall_media_close(h);

    h = player_with(-1);                /* no end; a clip that outruns MIDP */
    pass(); pass(); pass(); pass();
    CHECK(polled() == 1);
    CHECK(javacall_media_continue_loop(h, -1) == JAVACALL_TRUE);
    CHECK(polled() == 0 && syn.playing);
    pass();
    CHECK(polled() == 1);
    CHECK(javacall_media_continue_loop(h, 0) == JAVACALL_FALSE); /* a listener stopped it */
    CHECK(!syn.playing && syn.stops == 1 && polled() == 0);
    javacall_media_close(h);

    h = player_with(-1);                /* a listener changed the count: MIDP starts again */
    pass();
    CHECK(polled() == 1);
    CHECK(javacall_media_continue_loop(h, 4) == JAVACALL_FALSE && !syn.playing);
    javacall_media_set_loop_count(h, 4);
    javacall_media_start(h);
    CHECK(syn.playing && syn.left == 4 && polled() == 0);
    javacall_media_pause(h);            /* stopped and resumed in mid pass */
    pass();
    CHECK(polled() == 0);
    javacall_media_resume(h);
    pass();
    CHECK(polled() == 1);
    javacall_media_pause(h);            /* an answer that comes too late */
    CHECK(javacall_media_continue_loop(h, 3) == JAVACALL_FALSE);
    javacall_media_close(h);

    h = player_with(1);
    pass();
    CHECK(polled() == 1 && syn.starts == 1);
    CHECK(javacall_media_continue_loop(h, 0) == JAVACALL_FALSE && syn.stops == 0);
    javacall_media_close(h);

    if (failures) { printf("%d check(s) failed\n", failures); return 1; }
    puts("Player loop tests passed");
    return 0;
}
