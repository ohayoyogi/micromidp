/*
 * Start the whole audio stack, or find out that this board has none.
 *
 * One call rather than three, because the order matters (open the sink, create the synth
 * sized to the sink's rate, then let MMAPI see it) and because a board without an amplifier
 * has to take the same path and end up merely silent. See targets/common/audio_synth.c.
 */

#ifndef VKVM_AUDIO_SYNTH_H
#define VKVM_AUDIO_SYNTH_H

#ifdef __cplusplus
extern "C" {
#endif

/* 0 when there is sound, -1 when this board is silent. Never a reason to stop booting. */
int  vkvm_audio_synth_start(void);
void vkvm_audio_synth_stop(void);

#ifdef __cplusplus
}
#endif

#endif /* VKVM_AUDIO_SYNTH_H */
