/*
 * The event pipe, and MIDP's event-queue lock.
 *
 * These are two unrelated mechanisms that happen to share the word "event", and reading
 * them as one thing produces a deadlock that is very hard to see:
 *
 *   javacall_event_send / javacall_event_receive
 *       The pipe from the platform into the VM. Whoever produces input -- a key, a
 *       pointer, a lifecycle change -- calls send from its own thread; the VM's event
 *       thread sits in receive. Messages are opaque byte blobs; only MIDP knows the
 *       layout.
 *
 *   javacall_{create,destroy,wait_and_lock,unlock}_event_queue
 *       A plain recursive-free mutex guarding MIDP's OWN queue, which lives above this
 *       layer. MIDP calls these through midp_eventqueue_md.c. It has nothing to do with
 *       the pipe above and must NOT be the same lock: MIDP holds this one across calls
 *       that end up sending events, and sharing the lock would deadlock the first time
 *       a key arrived while MIDP was draining its queue.
 *
 * pthreads is the right primitive for both, and is available on every target this has to
 * reach -- including the Vita, where VitaSDK ships libpthread. But this project has been
 * bitten three times by pthreads-embedded behaving differently from glibc while exporting
 * the same symbols (cnd_wait not releasing the monitor; mtx_timedlock taking an absolute
 * time; recursion counting), so this file sticks to the narrowest possible use:
 * mutex + condition variable, one wait with an absolute deadline, no recursion, no
 * try-lock spinning. Everything unusual is confined to compute_deadline().
 */

#include <javacall_events.h>
#include "vkvm_log.h"
#include <javacall_eventqueue.h>

#include <errno.h>
/*
 * Threads are optional here, and on one target they do not exist.
 *
 * A bare newlib -- the RP2350's -- declares the pthread TYPES and provides no scheduler
 * underneath them. That is not a limitation to work around, because the shape of this port
 * already assumes single-threaded execution: slave mode runs one timeslice per call and
 * returns, so the VM, the event queue and the caller are the same thread. The lock exists
 * for the OTHER callers -- a UI thread on a desktop, the frontend on a Vita -- and where
 * there are none, it has nothing to exclude.
 *
 * The names below are this port's own rather than pthreads' because newlib defines
 * pthread_mutex_t whether or not it can do anything with it, so redefining that name is a
 * conflict rather than a substitution.
 */
#include <errno.h>

#if defined(VKVM_NO_THREADS)

typedef int vkvm_mutex_t;
typedef int vkvm_cond_t;
#define VKVM_MUTEX_INIT   0
#define VKVM_COND_INIT    0

/* Expressions, not statements: one caller checks the result. */
#define vkvm_mutex_lock(m)      ((void) (m), 0)
#define vkvm_mutex_unlock(m)    ((void) (m), 0)
#define vkvm_mutex_setup(m)     ((*(m) = 0), 0)
#define vkvm_mutex_teardown(m)  ((void) (m))
#define vkvm_cond_signal(c)     ((void) (c))
#define vkvm_cond_wait(c, m)    ((void) (c), (void) (m))
/* Returns "timed out" at once: with one thread there is nobody who could make the
 * condition true while this one is blocked, so blocking would be a deadlock, not a wait.
 * The caller polls instead, which is what a single-threaded device does anyway. */
#define vkvm_cond_timedwait(c, m, t)  (ETIMEDOUT)

#else

#include <pthread.h>

typedef pthread_mutex_t vkvm_mutex_t;
typedef pthread_cond_t  vkvm_cond_t;
#define VKVM_MUTEX_INIT   PTHREAD_MUTEX_INITIALIZER
#define VKVM_COND_INIT    PTHREAD_COND_INITIALIZER

#define vkvm_mutex_lock(m)      pthread_mutex_lock(m)
#define vkvm_mutex_unlock(m)    pthread_mutex_unlock(m)
#define vkvm_mutex_setup(m)     pthread_mutex_init((m), NULL)
#define vkvm_mutex_teardown(m)  pthread_mutex_destroy(m)
#define vkvm_cond_signal(c)     pthread_cond_signal(c)
#define vkvm_cond_wait(c, m)    pthread_cond_wait((c), (m))
#define vkvm_cond_timedwait(c, m, t)  pthread_cond_timedwait((c), (m), (t))

#endif
#include <stdlib.h>
#include <string.h>
#include <time.h>

/* ------------------------------------------------------------------ the event pipe */

typedef struct _Message {
    struct _Message *next;
    int              len;
    unsigned char    data[1];   /* over-allocated to len */
} Message;

static vkvm_mutex_t  pipe_mutex = VKVM_MUTEX_INIT;
static vkvm_cond_t   pipe_cond  = VKVM_COND_INIT;
static Message         *pipe_head;
static Message         *pipe_tail;

#if !defined(VKVM_NO_THREADS)

/*
 * An absolute deadline for vkvm_cond_timedwait.
 *
 * vkvm_cond_timedwait takes an ABSOLUTE time against CLOCK_REALTIME, not a duration.
 * Handing it a relative value is the exact bug this project already found in miniJVM
 * (patch 8): on glibc it degenerated into a try-lock spin and appeared to work, and on
 * the device it expired immediately because the value was interpreted as 1970. It is
 * worth the few lines here to make that impossible.
 */
static void compute_deadline(struct timespec *ts, long millis) {
    clock_gettime(CLOCK_REALTIME, ts);
    ts->tv_sec  += millis / 1000;
    ts->tv_nsec += (millis % 1000) * 1000000L;
    if (ts->tv_nsec >= 1000000000L) {
        ts->tv_nsec -= 1000000000L;
        ts->tv_sec  += 1;
    }
}

#endif /* !VKVM_NO_THREADS: with no other thread the wait never blocks, so there is no
        * deadline to compute -- and clock_gettime is one more thing a bare libc lacks. */


javacall_result javacall_event_send(unsigned char *binaryBuffer,
                                    int binaryBufferLen) {
    Message *m;

#if defined(VKVM_TRACE_EVENTS)
    vkvm_log_printf("[ev] send(%d)\n", binaryBufferLen);
#endif
    if (binaryBuffer == NULL || binaryBufferLen <= 0) {
        return JAVACALL_FAIL;
    }

    /* The caller's buffer is not ours after we return, so copy. */
    m = (Message *) malloc(sizeof(Message) + (size_t) binaryBufferLen);
    if (m == NULL) {
        return JAVACALL_FAIL;
    }
    m->next = NULL;
    m->len  = binaryBufferLen;
    memcpy(m->data, binaryBuffer, (size_t) binaryBufferLen);

    vkvm_mutex_lock(&pipe_mutex);
    if (pipe_tail == NULL) {
        pipe_head = pipe_tail = m;
    } else {
        pipe_tail->next = m;
        pipe_tail = m;
    }
    vkvm_cond_signal(&pipe_cond);
    vkvm_mutex_unlock(&pipe_mutex);

    return JAVACALL_OK;
}

javacall_result javacall_event_receive(long timeToWaitInMillisec,
                                       unsigned char *binaryBuffer,
                                       int binaryBufferMaxLen,
                                       int *outEventLen) {
    Message        *m;
    javacall_result result;
    int             copied;

    if (outEventLen != NULL) {
        *outEventLen = 0;
    }
    if (binaryBuffer == NULL || binaryBufferMaxLen <= 0) {
        return JAVACALL_FAIL;
    }

#if defined(VKVM_TRACE_EVENTS)
    vkvm_log_printf("[ev] receive(wait=%d) head=%s\n",
                    timeToWaitInMillisec, pipe_head ? "yes" : "no");
#endif
    vkvm_mutex_lock(&pipe_mutex);

    if (pipe_head == NULL && timeToWaitInMillisec != 0) {
        if (timeToWaitInMillisec < 0) {
            /* Block until something arrives. */
            while (pipe_head == NULL) {
                vkvm_cond_wait(&pipe_cond, &pipe_mutex);
            }
#if defined(VKVM_NO_THREADS)
        } else {
            /*
             * Nothing to wait for and nobody to wait on.
             *
             * With one thread, the queue can only be filled by this thread, so a wait of
             * any length returns exactly what is already here. The caller polls; that is
             * what the timeslice loop does anyway.
             */
            (void) timeToWaitInMillisec;
        }
#else
        } else {
            struct timespec deadline;
            compute_deadline(&deadline, timeToWaitInMillisec);
            /* A loop, not a single wait: condition variables wake spuriously, and a
             * spurious wake read as "an event arrived" would hand the VM garbage. */
            while (pipe_head == NULL) {
                if (vkvm_cond_timedwait(&pipe_cond, &pipe_mutex,
                                           &deadline) == ETIMEDOUT) {
                    break;
                }
            }
        }
#endif
    }

    m = pipe_head;
    if (m == NULL) {
        /* Also the answer for timeToWaitInMillisec == 0: poll, nothing there. */
        vkvm_mutex_unlock(&pipe_mutex);
        return JAVACALL_FAIL;
    }
    pipe_head = m->next;
    if (pipe_head == NULL) {
        pipe_tail = NULL;
    }
    vkvm_mutex_unlock(&pipe_mutex);

    /*
     * An oversized event is truncated and reported, not dropped and not grown: the
     * interface says copy the first binaryBufferMaxLen bytes and return
     * JAVACALL_OUT_OF_MEMORY. outEventLen gets what was copied, so the caller cannot
     * read past its own buffer on the strength of it.
     */
    if (m->len > binaryBufferMaxLen) {
        copied = binaryBufferMaxLen;
        result = JAVACALL_OUT_OF_MEMORY;
    } else {
        copied = m->len;
        result = JAVACALL_OK;
    }
    memcpy(binaryBuffer, m->data, (size_t) copied);
    if (outEventLen != NULL) {
        *outEventLen = copied;
    }
    free(m);

    return result;
}

javacall_result javacall_events_init(void) {
    return JAVACALL_OK;
}

javacall_result javacall_events_finalize(void) {
    Message *m;

    vkvm_mutex_lock(&pipe_mutex);
    m = pipe_head;
    while (m != NULL) {
        Message *next = m->next;
        free(m);
        m = next;
    }
    pipe_head = pipe_tail = NULL;
    vkvm_mutex_unlock(&pipe_mutex);

    return JAVACALL_OK;
}

/* ----------------------------------------------------- MIDP's event-queue lock */

static vkvm_mutex_t midp_queue_mutex;
static int             midp_queue_mutex_ready;

javacall_result javacall_create_event_queue_lock(void) {
    if (midp_queue_mutex_ready) {
        return JAVACALL_OK;
    }
    if (vkvm_mutex_setup(&midp_queue_mutex) != 0) {
        return JAVACALL_FAIL;
    }
    midp_queue_mutex_ready = 1;
    return JAVACALL_OK;
}

javacall_result javacall_destroy_event_queue_lock(void) {
    if (!midp_queue_mutex_ready) {
        return JAVACALL_OK;
    }
    midp_queue_mutex_ready = 0;
    vkvm_mutex_teardown(&midp_queue_mutex);
    return JAVACALL_OK;
}

javacall_result javacall_wait_and_lock_event_queue(void) {
    /*
     * Tolerating "not created yet" rather than asserting: MIDP's shutdown path can reach
     * the unlock side after the lock has been destroyed, and turning that into a crash
     * would replace an orderly exit with a stack trace in the wrong place.
     */
    if (!midp_queue_mutex_ready) {
        return JAVACALL_FAIL;
    }
    if (vkvm_mutex_lock(&midp_queue_mutex) != 0) {
        return JAVACALL_FAIL;
    }
    return JAVACALL_OK;
}

javacall_result javacall_unlock_event_queue(void) {
    if (!midp_queue_mutex_ready) {
        return JAVACALL_FAIL;
    }
    if (vkvm_mutex_unlock(&midp_queue_mutex) != 0) {
        return JAVACALL_FAIL;
    }
    return JAVACALL_OK;
}
