/*
 * vkvm_audio.h for micromidp-linuxdev: a thread that pulls PCM from the synthesiser and
 * hands it to an output.
 *
 *   none                            no output; MIDlets run silent (vkvm_audio_open fails,
 *                                   which audio_synth.c treats as a board without audio)
 *   alsa[,channels=1|2][,buffer_ms=N][:DEVICE]
 *                                   ALSA PCM playback. DEVICE defaults to "default" and is
 *                                   everything after the first colon, taken verbatim, since
 *                                   ALSA names contain commas and '=' ("plughw:1,0",
 *                                   "file:FILE=x.raw"). channels defaults to 2, the mono
 *                                   synth duplicated, because hardware devices often refuse
 *                                   mono
 *   wav:FILE                        a WAV file, written in real time; for the PC
 *
 * The pull model is the boards' (see vkvm_audio.h): the synthesiser is asked for samples
 * from a thread that is not the VM's, so a garbage collection pause in the VM does not
 * stop the sound. On the boards that thread is the second core; here it is a pthread.
 *
 * ALSA IS LOADED AT RUN TIME. libasound.so.2 is dlopen()ed rather than linked, so the
 * build needs no ALSA headers or armhf library, and the same binary starts on a userland
 * without ALSA -- silent, and saying why. Only six alsa-lib functions are used, all of them
 * part of its stable ABI since 1.0.
 *
 * The thread paces itself against CLOCK_MONOTONIC as well. A real device blocks in
 * snd_pcm_writei and the pacing never engages; an output that never blocks (alsa-lib's
 * null or file plugins, the WAV writer) would otherwise drain the synthesiser as fast as
 * the CPU allows.
 */

#include "ldev_audio.h"
#include "ldev_log.h"
#include "vkvm_audio.h"

#include <dlfcn.h>
#include <errno.h>
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

/* ------------------------------------------------------------------ alsa-lib, by hand */

typedef struct _snd_pcm snd_pcm_t;

/* Values from alsa/pcm.h; part of the library's ABI. */
#define SND_PCM_STREAM_PLAYBACK        0
#define SND_PCM_FORMAT_S16_LE          2
#define SND_PCM_ACCESS_RW_INTERLEAVED  3

static struct {
    void *lib;
    int  (*open)(snd_pcm_t **pcm, const char *name, int stream, int mode);
    int  (*set_params)(snd_pcm_t *pcm, int format, int access, unsigned channels,
                       unsigned rate, int soft_resample, unsigned latency_us);
    int  (*get_params)(snd_pcm_t *pcm, unsigned long *buffer_size,
                       unsigned long *period_size);
    long (*writei)(snd_pcm_t *pcm, const void *buffer, unsigned long frames);
    int  (*recover)(snd_pcm_t *pcm, int err, int silent);
    int  (*close)(snd_pcm_t *pcm);
    const char *(*strerror)(int errnum);
} alsa;

static int alsa_load(char *err, size_t errlen) {
    if (alsa.lib != NULL) {
        return 0;
    }
    alsa.lib = dlopen("libasound.so.2", RTLD_NOW | RTLD_LOCAL);
    if (alsa.lib == NULL) {
        snprintf(err, errlen, "libasound.so.2 not loadable: %s", dlerror());
        return -1;
    }
#define SYM(field, name) \
    if ((*(void **) &alsa.field = dlsym(alsa.lib, name)) == NULL) { \
        snprintf(err, errlen, "libasound.so.2 has no %s", name); \
        dlclose(alsa.lib); \
        alsa.lib = NULL; \
        return -1; \
    }
    SYM(open,       "snd_pcm_open")
    SYM(set_params, "snd_pcm_set_params")
    SYM(get_params, "snd_pcm_get_params")
    SYM(writei,     "snd_pcm_writei")
    SYM(recover,    "snd_pcm_recover")
    SYM(close,      "snd_pcm_close")
    SYM(strerror,   "snd_strerror")
#undef SYM
    return 0;
}

/* ------------------------------------------------------------------ state */

typedef enum { OUT_NONE, OUT_ALSA, OUT_WAV } out_kind;

static struct {
    out_kind   kind;
    char       device[512];     /* ALSA device or WAV path */
    int        channels;        /* output channels; the source is mono */
    int        buffer_ms;
} conf = { OUT_NONE, "default", 2, 80 };

static pthread_mutex_t     lock = PTHREAD_MUTEX_INITIALIZER;
static vkvm_audio_fill_fn  fill_fn;
static void               *fill_user;

static pthread_t           thread;
static volatile int        running;
static volatile int        frozen;
static int                 rate;
static snd_pcm_t          *pcm;
static FILE               *wav;
static unsigned long       period_frames;
static unsigned long long  frames_out, underruns, write_errors;

int ldev_audio_configure(const char *spec, char *err, size_t errlen) {
    const char *colon = strchr(spec, ':');
    char head[128];
    char *comma, *opts = NULL;
    char val[32];

    /* Options belong to the part before the first colon; the rest is the device name. */
    snprintf(head, sizeof(head), "%.*s", (int) (colon ? colon - spec : (long) strlen(spec)),
             spec);
    comma = strchr(head, ',');
    if (comma != NULL) {
        *comma = '\0';
        opts = comma + 1;
    }

    if (strcmp(head, "none") == 0) {
        conf.kind = OUT_NONE;
        return 0;
    }
    if (strcmp(head, "alsa") == 0) {
        conf.kind = OUT_ALSA;
        snprintf(conf.device, sizeof(conf.device), "%s",
                 colon && colon[1] ? colon + 1 : "default");
        if (opts && ldev_opt(opts, "channels", val, sizeof(val))) {
            conf.channels = atoi(val);
            if (conf.channels != 1 && conf.channels != 2) {
                snprintf(err, errlen, "alsa: channels must be 1 or 2");
                return -1;
            }
        }
        if (opts && ldev_opt(opts, "buffer_ms", val, sizeof(val))) {
            conf.buffer_ms = atoi(val);
            if (conf.buffer_ms < 10 || conf.buffer_ms > 1000) {
                snprintf(err, errlen, "alsa: buffer_ms must be 10..1000");
                return -1;
            }
        }
        return 0;
    }
    if (strcmp(head, "wav") == 0) {
        conf.kind = OUT_WAV;
        conf.channels = 1;
        if (colon == NULL || colon[1] == '\0') {
            snprintf(err, errlen, "wav: expected wav:FILE");
            return -1;
        }
        snprintf(conf.device, sizeof(conf.device), "%s", colon + 1);
        return 0;
    }
    snprintf(err, errlen, "unknown audio output '%s' (expected none, alsa or wav)", head);
    return -1;
}

/* ------------------------------------------------------------------ WAV */

static void put_le(unsigned char *p, unsigned v, int n) {
    int i;
    for (i = 0; i < n; i++) {
        p[i] = (unsigned char) (v >> (8 * i));
    }
}

static void wav_header(FILE *f, unsigned data_bytes) {
    unsigned char h[44];

    memcpy(h, "RIFF", 4);
    put_le(h + 4, 36 + data_bytes, 4);
    memcpy(h + 8, "WAVEfmt ", 8);
    put_le(h + 16, 16, 4);
    put_le(h + 20, 1, 2);                                   /* PCM */
    put_le(h + 22, (unsigned) conf.channels, 2);
    put_le(h + 24, (unsigned) rate, 4);
    put_le(h + 28, (unsigned) (rate * conf.channels * 2), 4);
    put_le(h + 32, (unsigned) (conf.channels * 2), 2);
    put_le(h + 34, 16, 2);
    memcpy(h + 36, "data", 4);
    put_le(h + 40, data_bytes, 4);
    fseek(f, 0, SEEK_SET);
    fwrite(h, 1, sizeof(h), f);
}

/* ------------------------------------------------------------------ the thread */

static long long now_us(void) {
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (long long) ts.tv_sec * 1000000 + ts.tv_nsec / 1000;
}

static int write_block(const short *buf, unsigned long frames) {
    if (conf.kind == OUT_WAV) {
        size_t n = fwrite(buf, (size_t) conf.channels * 2, frames, wav);
        return n == frames ? 0 : -1;
    }
    while (frames > 0) {
        long n = alsa.writei(pcm, buf, frames);
        if (n < 0) {
            /* An underrun (-EPIPE) or a suspend (-ESTRPIPE): recover and carry on. */
            if (alsa.recover(pcm, (int) n, 1) < 0) {
                return -1;
            }
            write_errors++;
            continue;
        }
        buf += (size_t) n * (size_t) conf.channels;
        frames -= (unsigned long) n;
    }
    return 0;
}

static void *audio_thread(void *arg) {
    short *mono = (short *) malloc(sizeof(short) * period_frames);
    short *out  = (short *) malloc(sizeof(short) * period_frames * 2);
    long long start = now_us();
    unsigned long long written = 0;
    long long lead_limit_us = (long long) conf.buffer_ms * 1000;

    (void) arg;
    if (mono == NULL || out == NULL) {
        free(mono);
        free(out);
        ldev_log("audio: out of memory\n");
        return NULL;
    }
    while (running) {
        size_t got = 0;
        unsigned long i;
        long long ahead;

        pthread_mutex_lock(&lock);
        if (fill_fn != NULL && !frozen) {
            got = fill_fn(mono, period_frames, fill_user);
        }
        if (got < period_frames) {
            memset(mono + got, 0, (period_frames - got) * sizeof(short));
            if (fill_fn != NULL && !frozen) {
                underruns++;
            }
        }
        pthread_mutex_unlock(&lock);

        if (conf.channels == 2) {
            for (i = 0; i < period_frames; i++) {
                out[2 * i] = out[2 * i + 1] = mono[i];
            }
        } else {
            memcpy(out, mono, sizeof(short) * period_frames);
        }
        if (write_block(out, period_frames) != 0) {
            ldev_log("audio: write to %s failed; output stopped\n", conf.device);
            break;
        }
        frames_out += period_frames;
        written += period_frames;

        /* Never more than one buffer ahead of the wall clock. */
        ahead = (long long) (written * 1000000ULL / (unsigned) rate) - (now_us() - start);
        if (ahead > lead_limit_us) {
            struct timespec ts;
            long long us = ahead - lead_limit_us;
            ts.tv_sec = (time_t) (us / 1000000);
            ts.tv_nsec = (long) (us % 1000000) * 1000;
            nanosleep(&ts, NULL);
        }
    }
    free(mono);
    free(out);
    return NULL;
}

/* ------------------------------------------------------------------ vkvm_audio.h */

int vkvm_audio_open(int rate_hz, int channels, int buffer_ms) {
    char err[256];
    int r;

    (void) buffer_ms;   /* the output's own setting decides; see conf.buffer_ms */
    if (channels != 1) {
        ldev_log("audio: %d-channel source not supported\n", channels);
        return -1;
    }
    rate = rate_hz;
    period_frames = (unsigned long) rate_hz / 100;          /* 10 ms */

    switch (conf.kind) {
    case OUT_NONE:
        ldev_notify("audio none");
        return -1;

    case OUT_WAV:
        wav = fopen(conf.device, "wb");
        if (wav == NULL) {
            ldev_notify("audio unavailable: %s: %s", conf.device, strerror(errno));
            return -1;
        }
        wav_header(wav, 0);
        break;

    case OUT_ALSA:
        if (alsa_load(err, sizeof(err)) != 0) {
            ldev_notify("audio unavailable: %s", err);
            return -1;
        }
        r = alsa.open(&pcm, conf.device, SND_PCM_STREAM_PLAYBACK, 0);
        if (r < 0) {
            ldev_notify("audio unavailable: alsa open %s: %s", conf.device, alsa.strerror(r));
            pcm = NULL;
            return -1;
        }
        r = alsa.set_params(pcm, SND_PCM_FORMAT_S16_LE, SND_PCM_ACCESS_RW_INTERLEAVED,
                            (unsigned) conf.channels, (unsigned) rate_hz, 1,
                            (unsigned) conf.buffer_ms * 1000);
        if (r < 0) {
            ldev_notify("audio unavailable: alsa %s refuses S16_LE %d ch %d Hz: %s",
                        conf.device, conf.channels, rate_hz, alsa.strerror(r));
            alsa.close(pcm);
            pcm = NULL;
            return -1;
        }
        {
            unsigned long buffer_size = 0, period_size = 0;
            if (alsa.get_params(pcm, &buffer_size, &period_size) == 0 && period_size > 0) {
                period_frames = period_size;
            }
            ldev_log("audio: alsa %s S16_LE %d ch %d Hz, buffer %lu frames, period %lu\n",
                     conf.device, conf.channels, rate_hz, buffer_size, period_frames);
        }
        break;
    }

    running = 1;
    if (pthread_create(&thread, NULL, audio_thread, NULL) != 0) {
        running = 0;
        ldev_notify("audio unavailable: cannot start the output thread");
        vkvm_audio_close();
        return -1;
    }
    ldev_notify("audio %s %s %d Hz %d ch", conf.kind == OUT_ALSA ? "alsa" : "wav",
                conf.device, rate_hz, conf.channels);
    return 0;
}

void vkvm_audio_close(void) {
    if (running) {
        running = 0;
        pthread_join(thread, NULL);
    }
    if (pcm != NULL) {
        alsa.close(pcm);
        pcm = NULL;
    }
    if (wav != NULL) {
        long end = ftell(wav);
        wav_header(wav, end > 44 ? (unsigned) (end - 44) : 0);
        fclose(wav);
        wav = NULL;
    }
}

void ldev_audio_set_frozen(int f) {
    frozen = f;
}

void vkvm_audio_set_source(vkvm_audio_fill_fn fill, void *user) {
    pthread_mutex_lock(&lock);
    fill_fn = fill;
    fill_user = user;
    pthread_mutex_unlock(&lock);
}

void vkvm_audio_stats(unsigned long long *out_frames, unsigned long long *out_underruns) {
    if (out_frames != NULL) {
        *out_frames = frames_out;
    }
    if (out_underruns != NULL) {
        *out_underruns = underruns;
    }
}

void vkvm_audio_report(void) {
    ldev_log("audio: %llu frames out, %llu underruns, %llu write errors recovered\n",
             frames_out, underruns, write_errors);
}
