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

#endif /* LDEV_AUDIO_H */
