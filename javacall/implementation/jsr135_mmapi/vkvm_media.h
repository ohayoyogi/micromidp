/*
 * The two calls that join MMAPI to the rest of the machine.
 *
 * multimedia.c is the only file that knows what a Player is, and synth.c is the only file
 * that makes a sound. Neither knows about the other's lifetime, so a target wires them
 * together once at startup and then drives one poll from its slice loop.
 *
 *   vkvm_synth_create(...);
 *   vkvm_audio_set_source(<adapter calling vkvm_synth_render>, synth);
 *   vkvm_media_attach(synth);
 *   ... for (;;) { javanotify_vm_timeslice(); vkvm_media_poll(); }
 *
 * WHY POLLING AND NOT A CALLBACK FROM THE SYNTH
 *
 * The end of a clip is discovered on the audio core, and the audio core is forbidden to
 * call MIDP -- see rule 1 in docs/AUDIO.md, which is not a style preference but a
 * consequence of the event queue's mutex being a no-op on single-core builds and of the VM
 * heap moving objects underneath anyone who is not the mutator. So the audio core sets a
 * flag, and the VM core turns it into an event where it is safe to do so.
 *
 * A BOARD WITH NO AUDIO STILL CALLS BOTH. attach(NULL) is legal and poll() then does
 * nothing, so the slice loop does not need to know whether the board has an amplifier.
 */

#ifndef VKVM_MEDIA_H
#define VKVM_MEDIA_H

#ifdef __cplusplus
extern "C" {
#endif

struct vkvm_synth;

/*
 * Give MMAPI the synthesiser to drive. Call once, before the VM starts. Passing NULL
 * leaves every Player working and silent, which is what a board with no amplifier is.
 */
void vkvm_media_attach(struct vkvm_synth *s);

/*
 * Post JAVACALL_EVENT_MEDIA_END_OF_MEDIA for any player whose clip has finished.
 *
 * Cheap enough for every slice: it is a load of one flag when nothing is playing. Without
 * it a MIDlet that waits for a clip to end waits forever and one that loops never loops --
 * which is what the null player did, and is B-34.
 */
void vkvm_media_poll(void);

/**
 * Non-zero while vkvm_media_poll() has something to watch (a player is playing or an end is
 * pending). End of media is noticed by polling, so a frontend that sleeps must keep polling
 * often while this is true.
 */
int vkvm_media_busy(void);

#ifdef __cplusplus
}
#endif

#endif /* VKVM_MEDIA_H */
