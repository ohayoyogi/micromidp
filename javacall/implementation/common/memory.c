/*
 * Memory.
 *
 * javacall_malloc/free are plain allocation. javacall_memory_heap_allocate is different:
 * it hands the VM the single block it will run the Java heap out of, and the VM commits
 * all of it up front -- measured on this project, phoneME's resident size tracks
 * HeapCapacity almost exactly (1 MB -> 5.5 MB resident, 8 MB -> 12.8 MB). So this
 * allocation is not a ceiling that is rarely touched; it is what the process will hold.
 *
 * It is allowed to give back less than asked, through outSize. Doing so is the whole
 * point on a constrained target: the VM asks for HeapCapacity and takes what it gets,
 * rather than failing to start. That fallback is why this is not just a malloc wrapper.
 */

#include <javacall_memory.h>

#include "vkvm_log.h"
#include "vkvm_weak.h"

#include <stdlib.h>

void *javacall_malloc(unsigned int size) {
    return malloc(size);
}

void javacall_free(void *ptr) {
    free(ptr);
}

/*
 * A board may have somewhere better to put the VM's heap than wherever malloc draws from.
 *
 * Weak, so that a board which does not care needs to do nothing and this file stays free
 * of per-machine knowledge. The RP2350 overrides it to hand back PSRAM, which is the whole
 * reason the memory was brought up; every other target leaves it alone.
 */
VKVM_WEAK void *vkvm_platform_heap_pool(long size) {
    (void) size;
    return NULL;
}

/*
 * What the platform gave us, if it gave us anything.
 *
 * Kept so that the matching deallocate does not hand it to free(). It came from somewhere
 * malloc has never heard of -- PSRAM, on the board this exists for -- and free() on such a
 * pointer corrupts the allocator's own structures. Not immediately, and not visibly: the
 * first VM session ran to completion and the second stopped partway through, with no
 * message from anything.
 */
static void *platform_pool;

void *javacall_memory_heap_allocate(long size, long *outSize) {
    void *p;

    if (size <= 0) {
        if (outSize != NULL) {
            *outSize = 0;
        }
        return NULL;
    }

    p = vkvm_platform_heap_pool(size);
    platform_pool = p;
    if (p == NULL) {
        p = malloc((size_t) size);
    }
    if (p != NULL) {
        if (outSize != NULL) {
            *outSize = size;
        }
        vkvm_log_printf("[vkvm] heap pool %ld bytes at %p\n", size, p);
        return p;
    }
    vkvm_log_printf("[vkvm] heap pool: %ld bytes refused\n", size);

    /*
     * Halve until it fits, and tell the VM what it actually got.
     *
     * The floor is 1 MB. That was chosen when nothing smaller had been tried; the measured
     * floor is far lower -- MIDPath's demos run in 192KB and the heaviest of them in 384KB
     * (docs/BACKLOG.md) -- so on a board that asks for less than a megabyte this loop does
     * not run at all and the refusal is reported instead, which is the right outcome: a
     * silent halving on a device with 520KB of RAM would leave a heap nobody chose. Returning NULL here produces the VM's own
     * "Could not allocate VM heap, try smaller HeapCapacity", which is the message a
     * person can act on.
     */
    while (size > (1024 * 1024)) {
        size /= 2;
        p = malloc((size_t) size);
        if (p != NULL) {
            if (outSize != NULL) {
                *outSize = size;
            }
            return p;
        }
    }

    if (outSize != NULL) {
        *outSize = 0;
    }
    return NULL;
}

void javacall_memory_heap_deallocate(void *heap) {
    /*
     * The platform's block is the platform's to release, and this one does not release it
     * at all -- the VM asks for a pool per session and gives it back between sessions, so
     * the same memory is handed out again next time.
     */
    if (heap != NULL && heap == platform_pool) {
        return;
    }
    free(heap);
}
