/*
 * Audio output selection. The output itself is vkvm_audio.h, implemented in ldev_audio.c;
 * this is only how the frontend chooses which one before the synthesiser opens it.
 */

#ifndef LDEV_AUDIO_H
#define LDEV_AUDIO_H

#include <stddef.h>

/**
 * none | alsa[,channels=1|2][,buffer_ms=N][:DEVICE] | wav:FILE
 *
 * @return 0, or -1 with the reason in err for a malformed spec. Whether the output can
 *         actually be opened is found out later, by vkvm_audio_open.
 */
int ldev_audio_configure(const char *spec, char *err, size_t errlen);

/**
 * While frozen, the output keeps running on silence and the synthesiser is not asked for
 * samples, so a note that was sounding resumes where it was when thawed rather than having
 * played out while the VM was stopped.
 */
void ldev_audio_set_frozen(int frozen);

#endif /* LDEV_AUDIO_H */
