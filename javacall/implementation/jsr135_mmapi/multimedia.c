/*
 * JSR-135 (MMAPI): a real player, driving the synthesiser in synth.c.
 *
 * This was a null player -- every entry point accepted its arguments and discarded them --
 * because the alternative at the time was JAVACALL_NOT_IMPLEMENTED, which reaches Java as a
 * MediaException out of Manager.createPlayer and kills a MIDlet at the line where it tried
 * to make a noise. Accepting everything and playing nothing at least behaved like a device
 * with the volume down. It is now a device with the volume up.
 *
 * It shadows javacall/implementation/stubs/jsr135_mmapi/multimedia.c through VPATH, which
 * is why it defines all 88 entry points rather than the dozen that do something.
 *
 * WHERE THE CONTENT ACTUALLY LIVES, AND WHY THE OLD ONE COULD NOT HAVE WORKED
 *
 * MIDP does not hand this layer a buffer. It ASKS THIS LAYER FOR ONE --
 * javacall_media_get_buffer_address() -- and then copies the jar's bytes into it with
 * KNI_GetRawArrayRegion before calling do_buffering to say how many arrived
 * (KNIMediaDownload.c:110). The null player returned JAVACALL_OK from get_buffer_address
 * without writing through the out parameter, so the caller read an uninitialised pointer,
 * found it null, and skipped the copy entirely. No content ever reached this file. That is
 * a second, independent reason nothing played, and it would have survived any amount of
 * work on the synthesiser.
 *
 * So each player owns a block of the pool below, MIDP fills it directly, and the completed
 * bytes are handed to the synthesiser once.
 *
 * ONE SYNTHESISER MEANS ONE PLAYING PLAYER
 *
 * The configuration reports supportMixing = FALSE for that reason, and MIDP then stops one
 * player before starting another. Manager.playTone() is the exception and does mix: it is a
 * one-shot voice that deliberately does not disturb a loaded clip, because MIDlets use it
 * for interface blips over background music.
 *
 * THE SYNTHESISER REPEATS THE CLIP, MIDP STILL DECIDES
 *
 * END_OF_MEDIA is delivered after every pass, setLoopCount(-1) included: HighLevelPlayer
 * marks the player PREFETCHED, notifies every listener and only then calls doLoop(). It
 * used to start the clip again from there, which left the music silent for as long as the
 * event took to get through the VM -- 10 to 20 ms on a PC, at every seam.
 *
 * So MIDP says beforehand how many passes it wants (javacall_media_set_loop_count), the
 * synthesiser plays them back to back, and doLoop() asks whether the next one is on its way
 * (javacall_media_continue_loop). When MIDP does not go on, because a listener stopped the
 * player or changed the count, that call stops the pass that had begun.
 */

#include "javacall_multimedia.h"
#include "javanotify_multimedia.h"

#include "vkvm_media.h"
#include "vkvm_synth.h"
#include "vkvm_log.h"

/*
 * Whether MIDP on this target was built with JSR-135, and so whether
 * javanotify_on_media_notification exists at all.
 *
 * IT IS A LINK-TIME FACT, NOT A PREFERENCE. The notifier lives in MIDP behind
 * ENABLE_JSR_135 (javanotify_midp_jsr.c:645), and this file being compiled says nothing
 * about it -- every target compiles this file. An RP2350 cannot afford JSR-135 at all
 * (+165KB against 24KB spare, docs/AUDIO.md), so it builds with this at 0 and the calls
 * below disappear rather than failing to link.
 *
 * Each javacall configuration states it. There is no default on purpose: a target that
 * forgot would either fail to link, which is loud, or silently never end a clip, which is
 * the bug this file exists to fix -- so attach() says which mode it is in.
 */
#ifndef VKVM_MMAPI_EVENTS
#error "VKVM_MMAPI_EVENTS must be 0 or 1; set it in javacall/configuration/<target>/environment.gmk"
#endif

#include <stddef.h>
#include <string.h>

/* Playback from memory is what a player that discards its input can honestly accept. */
static javacall_media_caps null_caps[] = {
    { JAVACALL_MEDIA_FORMAT_TONE, "audio/x-tone-seq", JAVACALL_MEDIA_MEMORY_PROTOCOL, 0 },
    { JAVACALL_MEDIA_FORMAT_MIDI, "audio/midi",       JAVACALL_MEDIA_MEMORY_PROTOCOL, 0 },
    { NULL, NULL, 0, 0 }
};

/* The same, plus SMAF, for a synthesiser that can play it (vkvm_synth_supports_smaf). */
static javacall_media_caps smaf_caps[] = {
    { JAVACALL_MEDIA_FORMAT_TONE, "audio/x-tone-seq", JAVACALL_MEDIA_MEMORY_PROTOCOL, 0 },
    { JAVACALL_MEDIA_FORMAT_MIDI, "audio/midi",       JAVACALL_MEDIA_MEMORY_PROTOCOL, 0 },
    { "SMAF", "application/vnd.smaf audio/mmf audio/x-smaf", JAVACALL_MEDIA_MEMORY_PROTOCOL, 0 },
    { NULL, NULL, 0, 0 }
};

static javacall_media_configuration null_config = {
    /*
     * No mixing. There is one synthesiser, so two clips at once is not something this can
     * do, and saying so lets MIDP stop the first player rather than leaving both believing
     * they are playing.
     */
    JAVACALL_FALSE,
    JAVACALL_FALSE,     /* recording */
    NULL, NULL, NULL,   /* capture encodings */
    JAVACALL_TRUE,      /* device tone */
    JAVACALL_TRUE,      /* device MIDI */
    JAVACALL_FALSE,     /* capture radio */
    null_caps
};

/*
 * Handles come from a fixed table rather than malloc: a player leak in a MIDlet would
 * otherwise leak here too, and a table makes the ceiling visible.
 */
#define MAX_PLAYERS 16

/*
 * Content storage for every player at once.
 *
 * Static, because rule 3 in docs/AUDIO.md forbids malloc: on an RP2350 there are 43KB free
 * in the whole machine and a heap here would make the ceiling something that emerges rather
 * than something someone chose. Blocks are taken with first fit and returned on close, and
 * a player whose content does not fit is given no content -- it plays silence and says so
 * once, rather than throwing, because a missing sound effect should not end a game.
 */
#ifndef VKVM_MEDIA_POOL_BYTES
#define VKVM_MEDIA_POOL_BYTES 16384
#endif

/* When MIDP does not say how big the content is, assume this much and grow no further. */
#ifndef VKVM_MEDIA_CLIP_DEFAULT
#define VKVM_MEDIA_CLIP_DEFAULT 4096
#endif

static unsigned char pool[VKVM_MEDIA_POOL_BYTES];

typedef struct {
    int in_use;
    unsigned generation;        /* see the handle encoding below */
    int player_id;
    int appID;

    /* Content, as a block of pool[]. */
    long buf_off;               /* -1 when none is held */
    long buf_cap;
    long buf_fill;

    int  started;
    int  acquired;
    int  volume;                /* 0..100 */
    int  muted;
    int  saved_volume;
    int  eom_pending;           /* set by poll() so it is posted exactly once */
    int  loop_count;            /* passes the next start() asks for, -1 for no end */
    int  loops_left;            /* passes of this start(), the current one included; -1 */
    int  loop_wait;             /* END_OF_MEDIA is out for a pass and MIDP has not answered */
    unsigned int passes_seen;   /* vkvm_synth_passes() up to the last one reported */
    int  tone_device;           /* device://tone is a sequence player, not playTone() */
    /*
     * NOT javacall_media_format_type. That type is a STRING -- the JAVACALL_MEDIA_FORMAT_*
     * constants are string literals -- so holding one and comparing it with == compares
     * pointers, which the compiler warns about and which is unspecified even when the
     * literals happen to be pooled. Kept as an enum here and converted to the string only
     * where the interface demands one.
     */
    int  format;
} player;

#define FMT_UNKNOWN 0
#define FMT_MIDI    1
#define FMT_TONE    2
#define FMT_SMAF    3

static player players[MAX_PLAYERS];

/* The one synthesiser, and which player's clip it currently holds. */
static struct vkvm_synth *synth;
static player            *synth_owner;

/*
 * First fit over pool[], with the block list held in the players themselves.
 *
 * Twenty lines instead of an allocator because there are at most sixteen blocks and they
 * are handed out at Player.realize() time, which is not a hot path. Returns an offset
 * rather than a pointer so that "none" is a value rather than a special case.
 */
static long pool_alloc(long want) {
    long candidate = 0;

    if (want <= 0 || want > (long) sizeof(pool)) {
        return -1;
    }
    for (;;) {
        long end = candidate + want;
        int  i, moved = 0;

        if (end > (long) sizeof(pool)) {
            return -1;
        }
        for (i = 0; i < MAX_PLAYERS; i++) {
            player *p = &players[i];

            if (p->buf_off < 0) {
                continue;
            }
            /* Overlaps an existing block: restart above it. */
            if (candidate < p->buf_off + p->buf_cap && p->buf_off < end) {
                candidate = p->buf_off + p->buf_cap;
                moved     = 1;
                break;
            }
        }
        if (!moved) {
            return candidate;
        }
    }
}

/*
 * Give the block back. DOES NOT DISOWN THE SYNTHESISER, and that is the whole point.
 *
 * MIDP calls clear_buffer as soon as the content has been handed over -- it is releasing
 * the Java-side copy, not cancelling playback -- and an earlier version of this cleared
 * synth_owner there. The clip went on playing, because the synthesiser has its own copy,
 * but nothing was watching for its end any more, so END_OF_MEDIA was never posted and
 * every MIDlet that waits for a clip hung. Which is exactly the bug this file was written
 * to fix, reintroduced one function away from it.
 *
 * Ownership is cleared where the player actually goes away: close() and destroy().
 */
static void pool_release(player *p) {
    p->buf_off  = -1;
    p->buf_cap  = 0;
    p->buf_fill = 0;
}

/*
 * A HANDLE IS AN INDEX AND A GENERATION, NOT A POINTER.
 *
 * javacall_media_destroy() is called from com_sun_mmedia_DirectPlayer_finalize
 * (KNIDirectPlayer.c:551) and NOWHERE ELSE. Player.close() reaches javacall_media_close
 * and stops there, so a slot freed only on destroy is a slot held until the collector gets
 * round to the object -- which on CLDC HotSpot may be much later and may be never. A MIDlet
 * that opens and closes a sound effect in a loop therefore runs out after sixteen, having
 * closed every one of them. That is not a hypothetical: it is what the acceptance test did.
 *
 * So close() frees the slot. Which creates the opposite hazard -- the finalizer arrives
 * later with a handle to a slot that has since been given to somebody else, and destroys
 * the wrong player. The generation makes that harmless: a stale handle no longer resolves,
 * and every entry point that takes one already copes with NULL.
 */
static javacall_handle handle_of(int index, unsigned generation) {
    return (javacall_handle) (unsigned long) (((generation & 0xffffffu) << 8)
                                              | ((unsigned) index + 1u));
}

static javacall_handle player_alloc(int appID, int player_id) {
    int i;

    for (i = 0; i < MAX_PLAYERS; i++) {
        if (!players[i].in_use) {
            unsigned gen = players[i].generation + 1u;

            memset(&players[i], 0, sizeof(players[i]));
            players[i].generation   = gen;
            players[i].in_use       = 1;
            players[i].player_id    = player_id;
            players[i].appID        = appID;
            players[i].buf_off      = -1;
            players[i].volume       = 100;
            players[i].saved_volume = 100;
            players[i].format       = FMT_UNKNOWN;
            players[i].loop_count   = 1;
            players[i].loops_left   = 1;
            return handle_of(i, gen);
        }
    }
    return NULL;
}

static player *as_player(javacall_handle handle) {
    unsigned long v = (unsigned long) handle;
    unsigned      index, gen;

    if (v == 0) {
        return NULL;
    }
    index = (unsigned) (v & 0xffu);
    gen   = (unsigned) (v >> 8);
    if (index == 0 || index > MAX_PLAYERS) {
        return NULL;
    }
    index--;
    if (!players[index].in_use || players[index].generation != gen) {
        return NULL;            /* a handle from a player that has already gone */
    }
    return &players[index];
}

/*
 * The finalizer's turn. Usually a no-op, because close() already gave the slot back and
 * the generation in this handle no longer matches -- which is the point. It still does the
 * work for a Player that was finalized without being closed.
 */
static void player_free(javacall_handle handle) {
    player *p = as_player(handle);

    if (p != NULL) {
        if (synth_owner == p) {
            synth_owner = NULL;
        }
        pool_release(p);
        p->in_use = 0;
    }
}

/*
 * Recognise the content from its first bytes rather than from the MIME type.
 *
 * Manager.createPlayer() is often given a stream with no type at all, and the two formats
 * that matter are trivially distinguishable: a Standard MIDI File starts with "MThd", and
 * an MMAPI tone sequence starts with ToneControl.VERSION, which is -2.
 */
static int sniff(const unsigned char *b, long n) {
    if (n >= 4 && memcmp(b, "MThd", 4) == 0) {
        return FMT_MIDI;
    }
    if (n >= 4 && memcmp(b, "MMMD", 4) == 0) {
        return FMT_SMAF;
    }
    if (n >= 2 && (signed char) b[0] == -2) {
        return FMT_TONE;
    }
    return FMT_UNKNOWN;
}

/* Put this player's clip into the synthesiser, if it is not already there. */
static int make_current(player *p) {
    const unsigned char *bytes;

    if (synth == NULL || p->buf_off < 0 || p->buf_fill <= 0) {
        return 0;
    }
    if (synth_owner == p) {
        return 1;
    }
    bytes = pool + p->buf_off;
    if (p->format == FMT_MIDI) {
        if (vkvm_synth_load_midi(synth, bytes, (size_t) p->buf_fill) != 0) {
            return 0;
        }
    } else if (p->format == FMT_TONE) {
        if (vkvm_synth_load_tone_seq(synth, bytes, (size_t) p->buf_fill) != 0) {
            return 0;
        }
    } else if (p->format == FMT_SMAF) {
        if (vkvm_synth_load_smaf(synth, bytes, (size_t) p->buf_fill) != 0) {
            return 0;
        }
    } else {
        return 0;
    }
    synth_owner = p;
    return 1;
}

void vkvm_media_attach(struct vkvm_synth *s) {
    synth       = s;
    synth_owner = NULL;
#if VKVM_MMAPI_EVENTS
    vkvm_log_printf("[vkvm] mmapi: %s\n",
                    (s != NULL) ? "playing through the synthesiser"
                                : "no audio device; Players will run and be silent");
#else
    (void) s;
    vkvm_log_printf("[vkvm] mmapi: built without JSR-135; "
                    "clips will not report END_OF_MEDIA\n");
#endif
}

int vkvm_media_busy(void) {
    int i;

    for (i = 0; i < MAX_PLAYERS; i++) {
        if (players[i].in_use && players[i].eom_pending) {
            return 1;
        }
    }
    return synth != NULL && synth_owner != NULL && synth_owner->started;
}

void vkvm_media_poll(void) {
    int i;

    /*
     * Players that ended without ever reaching the synthesiser: a board with no amplifier,
     * or content in a format this does not read. They still have to END, or a MIDlet that
     * waits for END_OF_MEDIA before moving on waits forever on exactly the machines where
     * that is hardest to diagnose.
     */
    for (i = 0; i < MAX_PLAYERS; i++) {
        player *p = &players[i];

        if (p->in_use && p->eom_pending) {
            p->eom_pending = 0;
            p->started     = 0;
#if VKVM_MMAPI_EVENTS
            javanotify_on_media_notification(JAVACALL_EVENT_MEDIA_END_OF_MEDIA,
                                             p->appID, p->player_id,
                                             JAVACALL_OK, NULL);
#endif
        }
    }

    if (synth == NULL || synth_owner == NULL || !synth_owner->started) {
        return;
    }
    if (synth_owner->loop_wait) {
        return;                 /* one END_OF_MEDIA at a time */
    }
    if (synth_owner->loops_left != 1) {
        /* A pass that is not the last. A clip shorter than MIDP's answer can be ahead by
         * several; without an end to count down to, those are not worth reporting late. */
        player *p = synth_owner;
        unsigned int passes = vkvm_synth_passes(synth);

        if (passes != p->passes_seen) {
            if (p->loops_left < 0) {
                p->passes_seen = passes;
            } else {
                p->passes_seen++;
                p->loops_left--;
            }
            p->loop_wait = 1;
#if VKVM_MMAPI_EVENTS
            javanotify_on_media_notification(JAVACALL_EVENT_MEDIA_END_OF_MEDIA,
                                             p->appID, p->player_id,
                                             JAVACALL_OK, NULL);
#endif
        }
        return;
    }
    if (vkvm_synth_finished(synth)) {
        player *p = synth_owner;

        /*
         * Cleared before the event, not after. HighLevelPlayer restarts the clip from
         * inside its own listener when looping (HighLevelPlayer.java:1827), so start() runs
         * before this function returns -- and if started were cleared afterwards it would
         * clear the flag the restart had just set, and the loop would play once and stop.
         */
        p->started = 0;
#if VKVM_MMAPI_EVENTS
        javanotify_on_media_notification(JAVACALL_EVENT_MEDIA_END_OF_MEDIA,
                                         p->appID, p->player_id,
                                         JAVACALL_OK, NULL);
#endif
    }
}

javacall_result javacall_media_initialize(void) {
    return JAVACALL_OK;
}

javacall_result javacall_media_finalize(void) {
    return JAVACALL_OK;
}

javacall_result javacall_media_get_configuration(
                    const javacall_media_configuration* /*OUT*/*configuration) {
    if (configuration == NULL) {
        return JAVACALL_INVALID_ARGUMENT;
    }
    null_config.mediaCaps = vkvm_synth_supports_smaf() ? smaf_caps : null_caps;
    *configuration = &null_config;
    return JAVACALL_OK;
}

javacall_result javacall_media_create(int appID,
                                      int playerId,
                                      javacall_const_utf16_string uri,
                                      long uriLength,
                                      /*OUT*/javacall_handle *handle) {
    static const char tone_device_uri[] = "device://tone";
    int i;

    if (handle == NULL) {
        return JAVACALL_INVALID_ARGUMENT;
    }
    *handle = player_alloc(appID, playerId);
    if (*handle != NULL && uri != NULL && uriLength == 13) {
        player *p = as_player(*handle);
        int matches = 1;

        for (i = 0; i < uriLength; i++) {
            if (uri[i] != (unsigned char) tone_device_uri[i]) {
                matches = 0;
                break;
            }
        }
        p->tone_device = matches;
    }
    return (*handle != NULL) ? JAVACALL_OK : JAVACALL_FAIL;
}

javacall_result javacall_media_get_event_data(javacall_handle handle,
                    int eventType, void *pResult, int numArgs, void *args[]) {
    (void) handle;
    (void) eventType;
    (void) pResult;
    (void) numArgs;
    (void) args;
    return JAVACALL_OK;
}

javacall_result javacall_media_get_format(javacall_handle handle,
                              javacall_media_format_type /*OUT*/*format) {
    player *p = as_player(handle);

    if (format == NULL) {
        return JAVACALL_INVALID_ARGUMENT;
    }
    if (p == NULL || p->format == FMT_UNKNOWN) {
        *format = JAVACALL_MEDIA_FORMAT_UNKNOWN;
    } else {
        *format = (p->format == FMT_MIDI) ? JAVACALL_MEDIA_FORMAT_MIDI
                : (p->format == FMT_SMAF) ? "SMAF"
                                          : JAVACALL_MEDIA_FORMAT_TONE;
    }
    return JAVACALL_OK;
}

javacall_result javacall_media_get_player_controls(javacall_handle handle,
                              int /*OUT*/*controls) {
    player *p = as_player(handle);

    if (controls == NULL) {
        return JAVACALL_INVALID_ARGUMENT;
    }
    *controls = 0;
    if (p == NULL) {
        return JAVACALL_INVALID_ARGUMENT;
    }
    *controls |= JAVACALL_MEDIA_CTRL_VOLUME;
    if (p->tone_device || p->format == FMT_TONE) {
        *controls |= JAVACALL_MEDIA_CTRL_TONE;
    }
    return JAVACALL_OK;
}

/*
 * Player.close(). The slot goes back here rather than in destroy(); see handle_of().
 */
javacall_result javacall_media_close(javacall_handle handle) {
    player *p = as_player(handle);

    if (p != NULL) {
        if (p->started && synth_owner == p && synth != NULL) {
            vkvm_synth_stop(synth);
        }
        p->started  = 0;
        p->acquired = 0;
        if (synth_owner == p) {
            synth_owner = NULL;
        }
        pool_release(p);
        p->in_use = 0;
    }
    return JAVACALL_OK;
}

javacall_result javacall_media_destroy(javacall_handle handle) {
    player_free(handle);
    return JAVACALL_OK;
}

javacall_result javacall_media_acquire_device(javacall_handle handle) {
    player *p = as_player(handle);

    if (p != NULL) {
        p->acquired = 1;
    }
    return JAVACALL_OK;
}

javacall_result javacall_media_release_device(javacall_handle handle) {
    player *p = as_player(handle);

    if (p != NULL) {
        if (p->started && synth_owner == p && synth != NULL) {
            vkvm_synth_stop(synth);
        }
        p->started  = 0;
        p->loop_wait = 0;
        p->acquired = 0;
    }
    return JAVACALL_OK;
}

javacall_result javacall_media_download_handled_by_device(javacall_handle handle,
                                                  /*OUT*/javacall_bool* isHandled) {
    (void) handle;
    (void) isHandled;
    return JAVACALL_OK;
}

/*
 * How much MIDP should read at a time.
 *
 * A page rather than the whole clip: the Java-side array is allocated on the VM heap, and
 * on these boards a 4KB allocation at Player.realize() time is a real risk of failing a
 * MIDlet for no gain. The bytes end up in pool[] either way.
 */
javacall_result javacall_media_get_java_buffer_size(javacall_handle handle,
                                 long /*OUT*/*java_buffer_size,
                                 long /*OUT*/*first_data_size) {
    (void) handle;
    if (java_buffer_size != NULL) { *java_buffer_size = 1024; }
    if (first_data_size  != NULL) { *first_data_size  = 1024; }
    return JAVACALL_OK;
}

/*
 * The one chance to size the block exactly.
 *
 * MIDP calls this before it starts downloading when it knows the length, which for content
 * out of a jar it does. Taking the exact size here is what lets a 16KB pool hold half a
 * dozen sound effects instead of two.
 */
javacall_result javacall_media_set_whole_content_size(javacall_handle handle,
                                 long whole_content_size) {
    player *p = as_player(handle);

    if (p == NULL || whole_content_size <= 0) {
        return JAVACALL_OK;
    }
    /*
     * A SECOND CALL MEANS A SECOND DOWNLOAD, so the fill resets even when the block is
     * reused. MIDP calls this again after deallocate() and re-prefetch(); without the
     * reset the block is still full, get_buffer_address refuses, and the MIDlet gets
     * "Data buffering failed in native" on a Player that had been working a moment before.
     */
    if (p->buf_off >= 0 && p->buf_cap >= whole_content_size) {
        p->buf_fill = 0;
        return JAVACALL_OK;
    }
    pool_release(p);
    p->buf_off = pool_alloc(whole_content_size);
    if (p->buf_off >= 0) {
        p->buf_cap = whole_content_size;
    }
    return JAVACALL_OK;
}

/*
 * WRITE THROUGH BOTH OUT PARAMETERS OR NOTHING IS EVER DOWNLOADED.
 *
 * KNIMediaDownload.c:110 reads the pointer, checks it against NULL, and skips the copy if
 * it is null -- so returning JAVACALL_OK without setting it, which is what this file used
 * to do, silently discards the content while every call reports success.
 */
javacall_result javacall_media_get_buffer_address(javacall_handle handle,
                                 const void** /*OUT*/buffer,
                                 long /*OUT*/*max_size) {
    player *p = as_player(handle);

    if (buffer == NULL || max_size == NULL) {
        return JAVACALL_INVALID_ARGUMENT;
    }
    *buffer   = NULL;
    *max_size = 0;
    if (p == NULL) {
        return JAVACALL_FAIL;
    }
    if (p->buf_off < 0) {
        /* No set_whole_content_size(), so the length is not known in advance. */
        p->buf_off = pool_alloc(VKVM_MEDIA_CLIP_DEFAULT);
        if (p->buf_off < 0) {
            return JAVACALL_FAIL;       /* pool full: this player gets no content */
        }
        p->buf_cap  = VKVM_MEDIA_CLIP_DEFAULT;
        p->buf_fill = 0;
    }
    if (p->buf_fill >= p->buf_cap) {
        return JAVACALL_FAIL;           /* content longer than declared */
    }
    *buffer   = pool + p->buf_off + p->buf_fill;
    *max_size = p->buf_cap - p->buf_fill;
    return JAVACALL_OK;
}

/*
 * A chunk has landed in the block, or the download is over.
 *
 * MIDP signals the end by passing a null buffer (KNIMediaDownload.c:133), which is where
 * the format is decided and the clip handed to the synthesiser -- once, rather than
 * re-parsing on every start().
 */
javacall_result javacall_media_do_buffering(javacall_handle handle,
                                 const void* buffer,
                                 /* INOUT */ long *length,
                                 javacall_bool *need_more_data,
                                 long /*OUT*/*min_data_size) {
    player *p = as_player(handle);

    if (need_more_data != NULL) { *need_more_data = JAVACALL_FALSE; }
    if (min_data_size  != NULL) { *min_data_size  = 0; }
    if (p == NULL) {
        return JAVACALL_FAIL;
    }

    if (buffer != NULL && length != NULL && *length > 0) {
        /* The bytes are already in pool[]: MIDP copied them into the address handed out
         * above, so there is nothing to move here, only to count. */
        long room = (p->buf_off >= 0) ? p->buf_cap - p->buf_fill : 0;

        if (*length > room) {
            *length = room;
        }
        p->buf_fill += *length;
        if (need_more_data != NULL) {
            *need_more_data = (p->buf_fill < p->buf_cap) ? JAVACALL_TRUE : JAVACALL_FALSE;
        }
        if (min_data_size != NULL) {
            *min_data_size = 1024;
        }
        return JAVACALL_OK;
    }

    /* End of data. */
    if (length != NULL) {
        *length = 0;
    }
    if (p->buf_off >= 0 && p->buf_fill > 0) {
        p->format = sniff(pool + p->buf_off, p->buf_fill);
        (void) make_current(p);
    }
    return JAVACALL_OK;
}

javacall_result javacall_media_clear_buffer(javacall_handle handle) {
    player *p = as_player(handle);


    if (p != NULL) {
        pool_release(p);
        p->format = FMT_UNKNOWN;
    }
    return JAVACALL_OK;
}

javacall_result javacall_media_realize(javacall_handle handle,
                                      javacall_const_utf16_string mime,
                                      long mimeLength) {
    (void) handle;
    (void) mime;
    (void) mimeLength;
    return JAVACALL_OK;
}

javacall_result javacall_media_prefetch(javacall_handle handle) {
    (void) handle;
    return JAVACALL_OK;
}

javacall_result javacall_media_start(javacall_handle handle) {
    player *p = as_player(handle);

    if (p == NULL) {
        return JAVACALL_FAIL;
    }
    p->loops_left = 1;
    p->loop_wait  = 0;
    if (synth == NULL) {
        /* A board with no amplifier. The Player works, it is simply inaudible -- and it
         * must still end, or a MIDlet waiting on END_OF_MEDIA hangs on a silent machine. */
        p->started     = 1;
        p->eom_pending = 1;
        return JAVACALL_OK;
    }
    if (!make_current(p)) {
        p->started     = 1;
        p->eom_pending = 1;      /* unrecognised or absent content: end it immediately */
        return JAVACALL_OK;
    }
    vkvm_synth_set_volume(synth, p->muted ? 0 : p->volume);
#if VKVM_MMAPI_EVENTS
    p->loops_left  = p->loop_count;
#endif
    p->passes_seen = vkvm_synth_passes(synth);
    vkvm_synth_start(synth, p->loops_left);
    p->started = 1;
    return JAVACALL_OK;
}

void javacall_media_set_loop_count(javacall_handle handle, int count) {
    player *p = as_player(handle);

    if (p != NULL) {
        p->loop_count = (count == -1 || count > 1) ? count : 1;
    }
}

javacall_bool javacall_media_continue_loop(javacall_handle handle, int count) {
    player *p = as_player(handle);

    if (p == NULL || !p->loop_wait) {
        return JAVACALL_FALSE;
    }
    p->loop_wait = 0;
    if (p->started && synth != NULL && synth_owner == p) {
        if (count != 0 && p->loops_left == count) {
            return JAVACALL_TRUE;
        }
        vkvm_synth_stop(synth);
    }
    p->started = 0;
    return JAVACALL_FALSE;
}

javacall_result javacall_media_stop(javacall_handle handle) {
    player *p = as_player(handle);

    if (p != NULL) {
        if (synth != NULL && synth_owner == p) {
            vkvm_synth_stop(synth);
        }
        p->started     = 0;
        p->loop_wait   = 0;
        p->eom_pending = 0;
    }
    return JAVACALL_OK;
}

/*
 * MMAPI has no pause; Player.stop() is a pause that keeps the media time, and this is what
 * MIDP calls for it. The synthesiser keeps its cursor when stopped, so resume() picks up
 * where it left off without anything extra here.
 */
javacall_result javacall_media_pause(javacall_handle handle) {
    player *p = as_player(handle);

    if (p != NULL) {
        if (synth != NULL && synth_owner == p) {
            vkvm_synth_stop(synth);
        }
        p->started   = 0;
        p->loop_wait = 0;
    }
    return JAVACALL_OK;
}

javacall_result javacall_media_resume(javacall_handle handle) {
    return javacall_media_start(handle);
}

javacall_result javacall_media_get_time(javacall_handle handle, /*OUT*/ long *ms ) {
    player *p = as_player(handle);

    if (ms == NULL) {
        return JAVACALL_INVALID_ARGUMENT;
    }
    *ms = (synth != NULL && p != NULL && synth_owner == p)
        ? vkvm_synth_position_ms(synth) : 0;
    return JAVACALL_OK;
}

/*
 * Only one destination is supported, and it is the one MIDlets use: back to the start.
 * Seeking into the middle of a MIDI file means replaying every event up to that point to
 * get the tempo and the note state right, and the answer to "what does it cost" is
 * unbounded work on the VM core.
 */
javacall_result javacall_media_set_time(javacall_handle handle, /*INOUT*/long *ms) {
    player *p = as_player(handle);

    if (ms == NULL) {
        return JAVACALL_INVALID_ARGUMENT;
    }
    if (synth != NULL && p != NULL && synth_owner == p && *ms <= 0) {
        vkvm_synth_rewind(synth);
        *ms = 0;
        return JAVACALL_OK;
    }
    *ms = (synth != NULL && p != NULL && synth_owner == p)
        ? vkvm_synth_position_ms(synth) : 0;
    return JAVACALL_OK;
}

javacall_result javacall_media_get_duration(javacall_handle handle, /*OUT*/long *ms) {
    player *p = as_player(handle);

    /* -1 is MMAPI's "unknown": the answer whenever the synthesiser does not hold this clip
     * or cannot tell its length (the PSG synthesiser answers -1 itself). */
    if (ms != NULL) {
        *ms = (synth != NULL && p != NULL && synth_owner == p)
            ? vkvm_synth_duration_ms(synth) : -1;
    }
    return JAVACALL_OK;
}

javacall_result javacall_media_get_volume(javacall_handle handle, /*OUT*/ long *volume) {
    player *p = as_player(handle);

    if (volume != NULL) { *volume = (p != NULL) ? p->volume : 100; }
    return JAVACALL_OK;
}

javacall_result javacall_media_set_volume(javacall_handle handle, /*INOUT*/ long* level) {
    player *p = as_player(handle);

    if (level == NULL) {
        return JAVACALL_INVALID_ARGUMENT;
    }
    if (*level < 0)   { *level = 0; }
    if (*level > 100) { *level = 100; }
    if (p != NULL) {
        p->volume = (int) *level;
        if (synth != NULL && synth_owner == p && !p->muted) {
            vkvm_synth_set_volume(synth, p->volume);
        }
    }
    return JAVACALL_OK;
}

javacall_result javacall_media_is_mute(javacall_handle handle, /*OUT*/ javacall_bool* mute) {
    player *p = as_player(handle);

    if (mute != NULL) {
        *mute = (p != NULL && p->muted) ? JAVACALL_TRUE : JAVACALL_FALSE;
    }
    return JAVACALL_OK;
}

javacall_result javacall_media_set_mute(javacall_handle handle, javacall_bool mute) {
    player *p = as_player(handle);

    if (p != NULL) {
        p->muted = (mute == JAVACALL_TRUE);
        if (synth != NULL && synth_owner == p) {
            vkvm_synth_set_volume(synth, p->muted ? 0 : p->volume);
        }
    }
    return JAVACALL_OK;
}

/*
 * Manager.playTone(): a note with no Player behind it.
 *
 * It deliberately mixes over whatever clip is loaded rather than taking the device, because
 * that is what MIDlets use it for -- a blip on a menu move while the music keeps going.
 */
javacall_result javacall_media_play_tone(int appID, long note, long duration, long volume) {
    (void) appID;
    if (synth == NULL) {
        return JAVACALL_OK;
    }
    vkvm_synth_play_tone(synth, (int) note, (int) duration, (int) volume);
    return JAVACALL_OK;
}

/*
 * There is nothing to cancel: a tone is a voice with a lifetime in frames, already handed
 * to the audio core, and it will end on its own within the duration that was asked for.
 */
javacall_result javacall_media_stop_tone(int appID) {
    (void) appID;
    return JAVACALL_OK;
}

javacall_result javacall_media_set_video_color_key(javacall_handle handle,
    javacall_bool on, javacall_pixel color) {
    (void) handle;
    (void) on;
    (void) color;
    return JAVACALL_OK;
}

javacall_result javacall_media_get_video_size(javacall_handle handle,
                                              /*OUT*/ long* width, /*OUT*/ long* height) {
    (void) handle;
    (void) width;
    (void) height;
    return JAVACALL_OK;
}

javacall_result javacall_media_set_video_location(javacall_handle handle,
                                                  long x, long y, long w, long h) {
    (void) handle;
    (void) x;
    (void) y;
    (void) w;
    (void) h;
    return JAVACALL_OK;
}

javacall_result javacall_media_set_video_visible(javacall_handle handle, javacall_bool visible) {
    (void) handle;
    (void) visible;
    return JAVACALL_OK;
}

javacall_result javacall_media_start_video_snapshot(javacall_handle handle,
                                                    const javacall_utf16* imageType, long length) {
    (void) handle;
    (void) imageType;
    (void) length;
    return JAVACALL_OK;
}

javacall_result javacall_media_get_video_snapshot_data_size(javacall_handle handle,
                                                            /*OUT*/ long* size) {
    (void) handle;
    (void) size;
    return JAVACALL_OK;
}

javacall_result javacall_media_get_video_snapshot_data(javacall_handle handle,
                                                       /*OUT*/ char* buffer, long size) {
    (void) handle;
    (void) buffer;
    (void) size;
    return JAVACALL_OK;
}

javacall_result javacall_media_set_video_full_screen_mode(javacall_handle handle, javacall_bool fullScreenMode) {
    (void) handle;
    (void) fullScreenMode;
    return JAVACALL_OK;
}

javacall_result javacall_media_map_frame_to_time(javacall_handle handle,
                                                 long frameNum, /*OUT*/ long* ms) {
    (void) handle;
    (void) frameNum;
    (void) ms;
    return JAVACALL_OK;
}

javacall_result javacall_media_map_time_to_frame(javacall_handle handle,
                                                 long ms, /*OUT*/ long* frameNum) {
    (void) handle;
    (void) ms;
    (void) frameNum;
    return JAVACALL_OK;
}

javacall_result javacall_media_seek_to_frame(javacall_handle handle,
                                             long frameNum, /*OUT*/ long* actualFrameNum) {
    (void) handle;
    (void) frameNum;
    (void) actualFrameNum;
    return JAVACALL_OK;
}

javacall_result javacall_media_skip_frames(javacall_handle handle,
                                           /* INOUT */ long *nFrames) {
    (void) handle;
    (void) nFrames;
    return JAVACALL_OK;
}

javacall_result javacall_media_get_metadata_key_counts(javacall_handle handle,
                                                       /*OUT*/ long* keyCounts) {
    (void) handle;
    (void) keyCounts;
    return JAVACALL_OK;
}

javacall_result javacall_media_get_metadata_key(javacall_handle handle,
                                                long index,
                                                long bufLength,
                                                /*OUT*/ javacall_utf16* keyBuf) {
    (void) handle;
    (void) index;
    (void) bufLength;
    (void) keyBuf;
    return JAVACALL_OK;
}

javacall_result javacall_media_get_metadata(javacall_handle handle,
                                            const javacall_utf16* key,
                                            long bufLength,
                                            /*OUT*/ javacall_utf16* dataBuf) {
    (void) handle;
    (void) key;
    (void) bufLength;
    (void) dataBuf;
    return JAVACALL_OK;
}

javacall_result javacall_media_get_channel_volume(javacall_handle handle,
                                                  long channel, /*OUT*/ long* volume) {
    (void) handle;
    (void) channel;
    (void) volume;
    return JAVACALL_OK;
}

javacall_result javacall_media_set_channel_volume(javacall_handle handle,
                                                  long channel, long volume) {
    (void) handle;
    (void) channel;
    (void) volume;
    return JAVACALL_OK;
}

javacall_result javacall_media_set_program(javacall_handle handle,
                                           long channel, long bank, long program) {
    (void) handle;
    (void) channel;
    (void) bank;
    (void) program;
    return JAVACALL_OK;
}

javacall_result javacall_media_short_midi_event(javacall_handle handle,
                                                long type, long data1, long data2) {
    (void) handle;
    (void) type;
    (void) data1;
    (void) data2;
    return JAVACALL_OK;
}

javacall_result javacall_media_long_midi_event(javacall_handle handle,
                                               const char* data, long offset, /*INOUT*/ long* length) {
    (void) handle;
    (void) data;
    (void) offset;
    (void) length;
    return JAVACALL_OK;
}

javacall_result javacall_media_is_midibank_query_supported(javacall_handle handle,
                                             long* supported) {
    (void) handle;
    (void) supported;
    return JAVACALL_OK;
}

javacall_result javacall_media_get_midibank_list(javacall_handle handle,
                                             long custom,
                                             /*OUT*/short* banklist,
                                             /*INOUT*/long* numlist) {
    (void) handle;
    (void) custom;
    (void) banklist;
    (void) numlist;
    return JAVACALL_OK;
}

javacall_result javacall_media_get_midibank_key_name(javacall_handle handle,
                                            long bank,
                                            long program,
                                            long key,
                                            /*OUT*/javacall_ascii_string keyname,
                                            /*INOUT*/long* keynameLen) {
    (void) handle;
    (void) bank;
    (void) program;
    (void) key;
    (void) keyname;
    (void) keynameLen;
    return JAVACALL_OK;
}

javacall_result javacall_media_get_midibank_program_name(javacall_handle handle,
                                                long bank,
                                                long program,
                                                /*OUT*/javacall_ascii_string progname,
                                                /*INOUT*/long* prognameLen) {
    (void) handle;
    (void) bank;
    (void) program;
    (void) progname;
    (void) prognameLen;
    return JAVACALL_OK;
}

javacall_result javacall_media_get_midibank_program_list(javacall_handle handle,
                                                long bank,
                                                /*OUT*/javacall_ascii_string proglist,
                                                /*INOUT*/long* proglistLen) {
    (void) handle;
    (void) bank;
    (void) proglist;
    (void) proglistLen;
    return JAVACALL_OK;
}

javacall_result javacall_media_get_midibank_program(javacall_handle handle,
                                                long channel,
                                                /*OUT*/long* prog) {
    (void) handle;
    (void) channel;
    (void) prog;
    return JAVACALL_OK;
}

javacall_result javacall_media_get_tempo(javacall_handle handle, /*OUT*/ long* tempo) {
    (void) handle;
    (void) tempo;
    return JAVACALL_OK;
}

javacall_result javacall_media_set_tempo(javacall_handle handle, long tempo) {
    (void) handle;
    (void) tempo;
    return JAVACALL_OK;
}

javacall_result javacall_media_get_max_pitch(javacall_handle handle, /*OUT*/ long* maxPitch) {
    (void) handle;
    (void) maxPitch;
    return JAVACALL_OK;
}

javacall_result javacall_media_get_min_pitch(javacall_handle handle, /*OUT*/ long* minPitch) {
    (void) handle;
    (void) minPitch;
    return JAVACALL_OK;
}

javacall_result javacall_media_set_pitch(javacall_handle handle, long pitch) {
    (void) handle;
    (void) pitch;
    return JAVACALL_OK;
}

javacall_result javacall_media_get_pitch(javacall_handle handle, /*OUT*/ long* pitch) {
    (void) handle;
    (void) pitch;
    return JAVACALL_OK;
}

javacall_result javacall_media_get_max_rate(javacall_handle handle, /*OUT*/ long* maxRate) {
    (void) handle;
    (void) maxRate;
    return JAVACALL_OK;
}

javacall_result javacall_media_get_min_rate(javacall_handle handle, /*OUT*/ long* minRate) {
    (void) handle;
    (void) minRate;
    return JAVACALL_OK;
}

javacall_result javacall_media_set_rate(javacall_handle handle, long rate) {
    (void) handle;
    (void) rate;
    return JAVACALL_OK;
}

javacall_result javacall_media_get_rate(javacall_handle handle, /*OUT*/ long* rate) {
    (void) handle;
    (void) rate;
    return JAVACALL_OK;
}

javacall_result javacall_media_supports_recording(javacall_handle handle) {
    (void) handle;
    return JAVACALL_OK;
}

javacall_result javacall_media_set_recordsize_limit_supported(javacall_handle handle,
                                                    /*OUT*/ javacall_bool *supported) {
    (void) handle;
    (void) supported;
    return JAVACALL_OK;
}

javacall_result javacall_media_set_recordsize_limit(javacall_handle handle, /*INOUT*/ long* size) {
    (void) handle;
    (void) size;
    return JAVACALL_OK;
}

javacall_result javacall_media_recording_handled_by_native(javacall_handle handle,
                                                           const javacall_utf16* locator,
                                                           long locatorLength) {
    (void) handle;
    (void) locator;
    (void) locatorLength;
    return JAVACALL_OK;
}

javacall_result javacall_media_start_recording(javacall_handle handle) {
    (void) handle;
    return JAVACALL_OK;
}

javacall_result javacall_media_pause_recording(javacall_handle handle) {
    (void) handle;
    return JAVACALL_OK;
}

javacall_result javacall_media_stop_recording(javacall_handle handle) {
    (void) handle;
    return JAVACALL_OK;
}

javacall_result javacall_media_reset_recording(javacall_handle handle) {
    (void) handle;
    return JAVACALL_OK;
}

javacall_result javacall_media_commit_recording(javacall_handle handle) {
    (void) handle;
    return JAVACALL_OK;
}

javacall_result javacall_media_get_recorded_data_size(javacall_handle handle, /*OUT*/ long* size) {
    (void) handle;
    (void) size;
    return JAVACALL_OK;
}

javacall_result javacall_media_get_recorded_data(javacall_handle handle,
                                                 /*OUT*/ char* buffer, long offset, long size) {
    (void) handle;
    (void) buffer;
    (void) offset;
    (void) size;
    return JAVACALL_OK;
}

javacall_result javacall_media_get_record_content_type_length(javacall_handle handle,
                                                              /*OUT*/int *length) {
    (void) handle;
    (void) length;
    return JAVACALL_OK;
}

javacall_result javacall_media_get_record_content_type(javacall_handle handle,
                                           /*OUT*/ javacall_utf16* contentTypeBuf,
                                           /*INOUT*/ int* length) {
    (void) handle;
    (void) contentTypeBuf;
    (void) length;
    return JAVACALL_OK;
}

javacall_result javacall_media_close_recording(javacall_handle handle) {
    (void) handle;
    return JAVACALL_OK;
}

javacall_result javacall_media_to_foreground(const javacall_handle handle,
                                             const int appID) {
    (void) handle;
    (void) appID;
    return JAVACALL_OK;
}

javacall_result javacall_media_to_background(const javacall_handle handle,
                                             const int appID) {
    (void) handle;
    (void) appID;
    return JAVACALL_OK;
}

javacall_result javacall_media_encode_start(javacall_uint8* rgb888,
                                            javacall_uint8 width,
                                            javacall_uint8 height,
                                            javacall_encoder_type encode,
                                            javacall_uint8 quality,
                                            javacall_uint8** result_buffer,
                                            javacall_uint32* result_buffer_len,
                                            javacall_handle* context) {
    (void) rgb888;
    (void) width;
    (void) height;
    (void) encode;
    (void) quality;
    (void) result_buffer;
    (void) result_buffer_len;
    (void) context;
    return JAVACALL_OK;
}

javacall_result javacall_media_encode_finish(javacall_handle context,
                                             javacall_uint8** result_buffer,
                                             javacall_uint32* result_buffer_len) {
    (void) context;
    (void) result_buffer;
    (void) result_buffer_len;
    return JAVACALL_OK;
}

void javacall_media_release_data(javacall_uint8* result_buffer, javacall_uint32 result_buffer_len) {
    (void) result_buffer;
    (void) result_buffer_len;
}

javacall_result javacall_media_get_system_volume(/*OUT*/ javacall_int32 *volume) {
    if (volume != NULL) { *volume = 100; }
    return JAVACALL_OK;
}
