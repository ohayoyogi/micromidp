/*
 * A filesystem for the RP2350, and the POSIX calls the port expects on top of it.
 *
 * WHY A FILESYSTEM AT ALL
 *
 * phoneME does not start without one. It reads jwc_properties.ini on the way up, MIDP
 * keeps its installed suites and their RMS in a directory, and javacall/implementation is
 * written against open/read/lseek/opendir because that is what every other target has.
 * Giving this board the same calls is what lets those files stay target-neutral.
 *
 * WHY LITTLEFS
 *
 * It is designed for raw flash rather than adapted to it. Metadata updates are atomic, so
 * losing power mid-write loses the write and not the filesystem -- which matters on a
 * device whose off switch is unplugging it. It wear-levels, and its RAM use is a fixed few
 * kilobytes rather than proportional to the volume. FAT has none of those three.
 *
 * LAYOUT
 *
 * The filesystem lives at the top of flash, above the program. Reads come from the
 * memory-mapped XIP window and cost a memcpy; writes and erases go through the SDK, which
 * has to disable interrupts and run from RAM while the flash is busy.
 */

#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <stdio.h>
#include <string.h>
#include <sys/stat.h>

#include "hardware/flash.h"
#include "hardware/sync.h"
#include "pico/flash.h"
#include "pico/multicore.h"
#include "pico/stdio.h"
#include "pico/stdlib.h"

#include "lfs.h"

/* The write path and the second core are one subject on this chip: a core 1 that cannot be
 * parked cannot be allowed to run while the flash is busy. See flash_op_run(). */
#include "vkvm_core1.h"
#include "vkvm_fs.h"

/*
 * Where the filesystem goes, derived from one number: the size of the flash.
 *
 * THAT NUMBER IS THE ONE TO GET RIGHT. Flash addresses wrap at the size of the real chip,
 * so an address past the end is not rejected -- it lands silently somewhere else. Three
 * days of failures on this board came from assuming 4 MB on a 2 MB part: 0x10300000
 * wrapped onto the middle of the program and 0x10200000 onto the vector table, so writing
 * the filesystem destroyed the program and the board stopped booting with no serial port
 * to say why.
 *
 * So it is a build parameter with a check behind it, rather than three constants that have
 * to be kept in step by hand:
 *
 *     cmake -DVKVM_FLASH_KB=4096 ...        a Pico 2
 *     cmake -DVKVM_FLASH_KB=16384 ...       a Pico Plus 2
 *
 * The layout, whatever the size:
 *
 *   0x000000 .. __flash_binary_end   the program
 *   0x150000 .. flash - 4K           this filesystem
 *   the last sector                  left free: the SDK's erratum "absolute block" is
 *                                    addressed to 0x10FFFF00, which wraps into it
 *
 * The program is 1.28 MB of which about 1 MB is the romized class image, so 0x150000 is
 * above it with room to grow -- and vkvm_fs_mount checks that at run time against the
 * linker's own idea of where the program ends, because the alternative is finding out when
 * the filesystem overwrites it.
 */
#ifndef VKVM_FLASH_KB
#define VKVM_FLASH_KB 2048
#endif
#define VKVM_FLASH_SIZE ((VKVM_FLASH_KB) * 1024)

#ifndef VKVM_FS_OFFSET
#define VKVM_FS_OFFSET  0x150000
#endif
/* Everything from there to the last sector, which belongs to the erratum block. */
/*
 * The filesystem's length, in bytes.
 *
 * Chosen by the build (see VKVM_FS_KB in CMakeLists.txt) rather than "the rest of the
 * flash", which is right on a 2MB part and wasteful on a 16MB one -- an empty littlefs
 * still occupies everything it was formatted over, and the .uf2 that carries it is twice
 * that again.
 *
 * The fallback keeps the old meaning for anything that compiles this file without the
 * build's definition.
 */
#ifndef VKVM_FS_KB
#define VKVM_FS_SIZE    (VKVM_FLASH_SIZE - VKVM_FS_OFFSET - 4096)
#else
#define VKVM_FS_SIZE    ((VKVM_FS_KB) * 1024)
#endif

typedef char vkvm_fs_fits[(VKVM_FS_SIZE >= 64 * 1024) ? 1 : -1];

/* The linker knows where the program ends; nothing else does. */
extern char __flash_binary_end;

#define FS_BLOCK_SIZE  4096         /* the erase sector */
#define FS_PROG_SIZE   256          /* the program page */

/* ------------------------------------------------------------------ block device */

static int bd_read(const struct lfs_config *c, lfs_block_t block,
                   lfs_off_t off, void *buffer, lfs_size_t size) {
    (void) c;
    /* Straight out of the XIP window: on this chip flash is readable as memory, and the
     * cache in front of it makes this as fast as anything else. */
    memcpy(buffer,
           (const uint8_t *) (XIP_BASE + VKVM_FS_OFFSET + block * FS_BLOCK_SIZE + off),
           size);
    return 0;
}

/*
 * WRITING FLASH WHILE THE OTHER CORE IS RUNNING.
 *
 * The flash cannot be read while it is being written, and on this chip "read the flash"
 * includes fetching the next instruction -- so anything executing from flash during the
 * command faults. That has always been true of interrupts on this core, and the two
 * functions below used to handle it by disabling them.
 *
 * IT IS ALSO TRUE OF THE OTHER CORE, and that is not something disabling interrupts here
 * can reach. The SDK says it plainly (hardware/flash.h:111): executing flash code on the
 * second core concurrently is FATAL, not slow. Until core 1 was started this could not
 * happen and the simpler version was correct; the moment audio moved there it stopped
 * being, and the symptom would have been a crash when a MIDlet saved a high score --
 * with no visible connection to either the second core or the save.
 *
 * flash_safe_execute() is the SDK's answer and does both halves: interrupts off here, and
 * core 1 parked in a handler that lives in RAM (multicore.c's multicore_lockout_handler is
 * __not_in_flash_func) for as long as the command takes. Core 1 registers as its victim in
 * vkvm_core1_start(); when core 1 was never started the SDK notices and does only the
 * interrupt half, so a single-core build is unchanged.
 *
 * THE COST IS THAT CORE 1 STOPS FOR THE DURATION, and on this board core 1 is what feeds
 * the audio DMA. A page program is short. A sector erase is tens of milliseconds on some
 * parts, which is longer than the buffered depth -- so a save may be audible as a gap.
 * That is the trade docs/AUDIO.md rule 5 describes as option (B), and it is the one to
 * take first: it is correct wherever core 1's code happens to live. Option (A), moving
 * core 1's whole call graph into RAM, removes the gap and has to be exhaustive to be
 * right, down to the compiler's own __aeabi_* helpers.
 *
 * The callbacks must not live in flash themselves, hence __not_in_flash_func.
 */
typedef struct {
    uint32_t    off;            /* from the start of flash, not from XIP_BASE */
    const void *data;
    size_t      len;
} flash_op;

static void __not_in_flash_func(do_prog)(void *p) {
    const flash_op *op = (const flash_op *) p;

    flash_range_program(op->off, (const uint8_t *) op->data, op->len);
}

static void __not_in_flash_func(do_erase)(void *p) {
    const flash_op *op = (const flash_op *) p;

    flash_range_erase(op->off, op->len);
}

/*
 * A second is far longer than either operation needs; it is the wait for the OTHER core to
 * acknowledge, and on a cooperative loop that answers in microseconds it should never be
 * approached.
 */
#define FLASH_LOCKOUT_MS 1000

/*
 * WHICH WAY TO WRITE, DECIDED PER CALL AND NOT AT BUILD TIME.
 *
 * flash_safe_execute() is only willing to do anything when the other core is a REGISTERED
 * LOCKOUT VICTIM. Read its default helper (pico_flash/flash.c): if the other core has not
 * called multicore_lockout_victim_init(), it does not quietly fall back to disabling
 * interrupts -- it returns PICO_ERROR_NOT_PERMITTED and writes nothing.
 *
 * That is a reasonable thing for a library to do and it is a trap here, because this
 * firmware has both states. Core 1 runs when the audio is up and does not when the probe in
 * vkvm_core1_start() rejected it, when a board registers no jobs, or when a build turns it
 * off. Calling flash_safe_execute() unconditionally makes every write fail in exactly those
 * cases -- and a failed write during boot is "Error installing the suite: I/O error", which
 * names the filesystem and says nothing about cores.
 *
 * So the test is the same one the SDK makes, asked at the same moment: if core 1 can be
 * parked, park it; if there is no core 1 to park, disabling interrupts here is the whole of
 * what safety means, which is what this file did before core 1 existed.
 *
 * THE FAILURE IS REPORTED ONCE, WITH THE NUMBER. littlefs turns a write error into
 * LFS_ERR_IO, our POSIX layer turns that into EIO, and MIDP turns EIO into a Java exception
 * about storage -- by which point the reason is three translations away. -2 is a timeout
 * (core 1 did not answer), -4 is not-permitted.
 */
static int flash_reported;

static int flash_op_run(void (*fn)(void *), flash_op *op) {
    if (multicore_lockout_victim_is_initialized(1)) {
        int rc = flash_safe_execute(fn, op, FLASH_LOCKOUT_MS);

        if (rc == PICO_OK) {
            return 0;
        }
        /*
         * THE LOCKOUT STOPPED WORKING. WITHDRAW CORE 1 AND FINISH THE WRITE.
         *
         * Returning an error here was the first answer and it is the wrong one: littlefs
         * turns it into LFS_ERR_IO, and a board that cannot write flash cannot install a
         * suite or save a high score. It is also a one-second wait per attempt, so a failed
         * install takes a minute to say so.
         *
         * A core 1 that cannot be parked has to go, and once it is gone disabling
         * interrupts is again the whole of what safety means -- so the write can simply
         * proceed. vkvm_core1_stop() resets it, which also clears its lockout
         * registration, so every later write takes the branch below without asking again.
         * The heartbeat, the keys and the audio refill move to the slice loop, which is
         * where they ran before any of this and is merely worse.
         *
         * WHAT THE REPORT SAYS, AND WHY IT SAMPLES TWICE.
         *
         * Two completely different faults produce rc -2. Core 1 may be dead -- faulted,
         * hung, stuck in a job -- or perfectly alive with its FIFO interrupt not arriving.
         * They need opposite investigations and look identical from here, so the counter is
         * read, a moment is allowed to pass, and it is read again. A number that moved
         * means core 1 is running and did not answer; a number that did not means core 1
         * stopped.
         *
         * This was skipped once already and cost a hardware round trip, which is the whole
         * argument for spending eight lines on it.
         */
        if (!flash_reported) {
            unsigned long long before = 0, after = 0;

            flash_reported = 1;
            vkvm_core1_stats(&before, NULL, NULL);
            busy_wait_us(2000);
            vkvm_core1_stats(&after, NULL, NULL);
            printf("[vkvm] flash: the core 1 lockout failed (rc %d; -2 timeout, "
                   "-4 not permitted). core 1 %s (%llu -> %llu passes in 2 ms). "
                   "Withdrawing it: jobs move to the VM core and writes continue\n",
                   rc, (after != before) ? "IS STILL RUNNING" : "HAS STOPPED",
                   before, after);
        }
        vkvm_core1_stop();
        /* fall through and write with interrupts off, which is now sufficient */
    }
    {
        /*
         * No core 1 to park. Interrupts off is sufficient and is what this did before:
         * the flash cannot be read while it is being written, and on this chip "read the
         * flash" includes fetching the next instruction, so an interrupt whose handler
         * lives in flash would fault. The SDK's own routines run from RAM; a handler that
         * interrupts them might not.
         */
        uint32_t ints = save_and_disable_interrupts();

        fn(op);
        restore_interrupts(ints);
    }
    return 0;
}

static int bd_prog(const struct lfs_config *c, lfs_block_t block,
                   lfs_off_t off, const void *buffer, lfs_size_t size) {
    flash_op op;

    (void) c;
    op.off  = VKVM_FS_OFFSET + block * FS_BLOCK_SIZE + off;
    op.data = buffer;
    op.len  = size;
    if (flash_op_run(do_prog, &op) != 0) {
        return LFS_ERR_IO;
    }
    return 0;
}

static int bd_erase(const struct lfs_config *c, lfs_block_t block) {
    flash_op op;

    (void) c;
    op.off  = VKVM_FS_OFFSET + block * FS_BLOCK_SIZE;
    op.data = NULL;
    op.len  = FS_BLOCK_SIZE;
    if (flash_op_run(do_erase, &op) != 0) {
        return LFS_ERR_IO;
    }
    return 0;
}

static int bd_sync(const struct lfs_config *c) {
    (void) c;
    return 0;               /* flash_range_program does not return until it has landed */
}

/* ------------------------------------------------------------------ the filesystem */

static lfs_t     lfs;
static int       lfs_ready;

static uint8_t   read_buf[FS_PROG_SIZE];
static uint8_t   prog_buf[FS_PROG_SIZE];
static uint8_t   look_buf[32];

static const struct lfs_config cfg = {
    .read  = bd_read,
    .prog  = bd_prog,
    .erase = bd_erase,
    .sync  = bd_sync,

    .read_size      = FS_PROG_SIZE,
    .prog_size      = FS_PROG_SIZE,
    .block_size     = FS_BLOCK_SIZE,
    .block_count    = VKVM_FS_SIZE / FS_BLOCK_SIZE,
    .block_cycles   = 500,
    .cache_size     = FS_PROG_SIZE,
    .lookahead_size = sizeof(look_buf),

    .read_buffer      = read_buf,
    .prog_buffer      = prog_buf,
    .lookahead_buffer = look_buf,
};

/* microMIDP: a failed mount does not establish that the storage is empty.
 * Check every byte before permitting automatic formatting. */
static int fs_region_erased(void) {
    const uint8_t *p = (const uint8_t *) (XIP_BASE + VKVM_FS_OFFSET);
    size_t i;

    for (i = 0; i < VKVM_FS_SIZE; i++) {
        if (p[i] != 0xFF) {
            return 0;
        }
    }
    return 1;
}

/* A short flash preview helps diagnose mount failures; only fs_region_erased()
 * can establish that the entire configured filesystem region is blank. */
static void report_raw(void) {
    const uint8_t *p = (const uint8_t *) (XIP_BASE + VKVM_FS_OFFSET);
    int i, blank = 1;

    printf("[vkvm] flash at 0x%08x:", (unsigned) VKVM_FS_OFFSET);
    for (i = 0; i < 16; i++) {
        printf(" %02x", p[i]);
        if (p[i] != 0xFF) {
            blank = 0;
        }
    }
    printf("\n");

    if (blank) {
        printf("[vkvm]   first 16 bytes are 0xFF; remaining storage not checked yet\n");
        return;
    }
    for (i = 0; i < 512; i++) {
        if (memcmp(p + i, "littlefs", 8) == 0) {
            printf("[vkvm]   a littlefs superblock (at +%d)\n", i);
            return;
        }
    }
    printf("[vkvm]   written, but not a littlefs superblock\n");
}

int vkvm_fs_mount(void) {
    int err;
    unsigned long prog_end;

    if (lfs_ready) {
        return 0;
    }

    /*
     * Does the program actually end below the filesystem?
     *
     * Checked here rather than assumed, because the way this fails is that the filesystem
     * quietly erases the end of the program and the board stops booting -- at which point
     * there is no way to report anything at all.
     */
    prog_end = (unsigned long) &__flash_binary_end - XIP_BASE;
    printf("[vkvm] program ends at 0x%06lx, fs starts at 0x%06x\n",
           prog_end, (unsigned) VKVM_FS_OFFSET);
    if (prog_end > VKVM_FS_OFFSET) {
        printf("[vkvm] THE PROGRAM OVERLAPS THE FILESYSTEM -- raise VKVM_FS_OFFSET\n");
        return -1;
    }

    report_raw();
    err = lfs_mount(&lfs, &cfg);
    if (err != 0) {
        /* A format is safe only when every byte of the configured region is erased. */
        if (!fs_region_erased()) {
            printf("[vkvm] mount failed at 0x%08x (%d); preserving nonblank storage\n",
                   (unsigned) VKVM_FS_OFFSET, err);
            return err;
        }
        printf("[vkvm] no filesystem at 0x%08x (%d); blank region, formatting\n",
               (unsigned) VKVM_FS_OFFSET, err);
        err = lfs_format(&lfs, &cfg);
        if (err != 0) {
            printf("[vkvm] format failed: %d\n", err);
            return err;
        }
        err = lfs_mount(&lfs, &cfg);
        if (err != 0) {
            printf("[vkvm] mount after format failed: %d\n", err);
            return err;
        }
    }
    lfs_ready = 1;
    return 0;
}

void vkvm_fs_report(void) {
    lfs_ssize_t used = lfs_ready ? lfs_fs_size(&lfs) : -1;

    printf("[vkvm] fs at 0x%08x, %u KB of a %u KB flash, %ld/%u blocks used\n",
           (unsigned) VKVM_FS_OFFSET, (unsigned) (VKVM_FS_SIZE / 1024),
           (unsigned) (VKVM_FLASH_SIZE / 1024),
           (long) used, (unsigned) cfg.block_count);
}

void vkvm_fs_list(const char *path) {
    lfs_dir_t       dir;
    struct lfs_info info;
    int             n = 0;

    if (!lfs_ready || lfs_dir_open(&lfs, &dir, path) < 0) {
        printf("[vkvm] %s: cannot list\n", path);
        return;
    }
    printf("[vkvm] %s:\n", path);
    while (lfs_dir_read(&lfs, &dir, &info) > 0) {
        if (strcmp(info.name, ".") == 0 || strcmp(info.name, "..") == 0) {
            continue;
        }
        printf("[vkvm]   %-28s %s %u\n", info.name,
               (info.type == LFS_TYPE_DIR) ? "dir " : "file",
               (unsigned) info.size);
        n++;
    }
    lfs_dir_close(&lfs, &dir);
    if (n == 0) {
        printf("[vkvm]   (empty)\n");
    }
}

/* ------------------------------------------------------------------ POSIX on top */

/*
 * File descriptors, with the first three left to the SDK.
 *
 * newlib routes open/read/write through _open/_read/_write, which the Pico SDK defines as
 * weak symbols so that a program can replace them -- but its stdout still has to work,
 * because the only diagnostic channel this board has is printf. So descriptors 0, 1 and 2
 * are handed back to the SDK and everything above them is ours.
 */
#define FD_BASE   3
#define MAX_FILES 8

static struct {
    int      used;
    lfs_file_t file;
    struct lfs_file_config fcfg;
    uint8_t  cache[FS_PROG_SIZE];
} files[MAX_FILES];

static int fd_alloc(void) {
    int i;

    for (i = 0; i < MAX_FILES; i++) {
        if (!files[i].used) {
            return i;
        }
    }
    return -1;
}

int _open(const char *name, int flags, ...) {
    int slot, lflags = 0, err;

    if (!lfs_ready || name == NULL) {
        errno = ENOENT;
        return -1;
    }
    slot = fd_alloc();
    if (slot < 0) {
        errno = EMFILE;
        return -1;
    }

    /* O_RDONLY is 0, so it cannot be tested with &. */
    if ((flags & O_ACCMODE) == O_RDONLY)      { lflags = LFS_O_RDONLY; }
    else if ((flags & O_ACCMODE) == O_WRONLY) { lflags = LFS_O_WRONLY; }
    else                                      { lflags = LFS_O_RDWR;   }
    if (flags & O_CREAT)  { lflags |= LFS_O_CREAT;  }
    if (flags & O_TRUNC)  { lflags |= LFS_O_TRUNC;  }
    if (flags & O_APPEND) { lflags |= LFS_O_APPEND; }
    if (flags & O_EXCL)   { lflags |= LFS_O_EXCL;   }

    memset(&files[slot].fcfg, 0, sizeof(files[slot].fcfg));
    files[slot].fcfg.buffer = files[slot].cache;

    err = lfs_file_opencfg(&lfs, &files[slot].file, name, lflags, &files[slot].fcfg);
    if (err != 0) {
        errno = (err == LFS_ERR_NOENT) ? ENOENT : EIO;
        return -1;
    }
    files[slot].used = 1;
    return FD_BASE + slot;
}

static int slot_of(int fd) {
    int slot = fd - FD_BASE;

    if (slot < 0 || slot >= MAX_FILES || !files[slot].used) {
        return -1;
    }
    return slot;
}

int _close(int fd) {
    int slot = slot_of(fd);

    if (slot < 0) {
        return 0;               /* the SDK's descriptors close silently */
    }
    /* littlefs releases the file state even when its final sync fails. */
    if (lfs_file_close(&lfs, &files[slot].file) < 0) {
        files[slot].used = 0;
        errno = EIO;
        return -1;
    }
    files[slot].used = 0;
    return 0;
}

int _read(int fd, char *buf, int len) {
    int slot = slot_of(fd);
    lfs_ssize_t n;

    if (slot < 0) {
        /* Not a file. There is no console input worth reading on this board, and
         * returning 0 -- end of input -- is the answer that does not block. */
        return 0;
    }
    n = lfs_file_read(&lfs, &files[slot].file, buf, (lfs_size_t) len);
    if (n < 0) {
        errno = EIO;
        return -1;
    }
    return (int) n;
}

int _write(int fd, char *buf, int len) {
    int slot = slot_of(fd);
    lfs_ssize_t n;

    if (slot < 0) {
        /*
         * stdout and stderr.
         *
         * The SDK's _write is a WEAK symbol, so defining one here replaces it outright --
         * there is no original left to delegate to. The public entry point underneath it
         * is stdio_put_string, which is what the SDK's own version calls. Getting this
         * wrong costs every printf in the program, including the ones that would report
         * it.
         */
        stdio_put_string(buf, len, false, true);
        return len;
    }
    n = lfs_file_write(&lfs, &files[slot].file, buf, (lfs_size_t) len);
    if (n < 0) {
        errno = EIO;
        return -1;
    }
    return (int) n;
}

off_t _lseek(int fd, off_t pos, int whence) {
    int slot = slot_of(fd);
    lfs_soff_t n;
    int w = LFS_SEEK_SET;

    if (slot < 0) {
        errno = ESPIPE;
        return (off_t) -1;
    }
    if (whence == SEEK_CUR) { w = LFS_SEEK_CUR; }
    if (whence == SEEK_END) { w = LFS_SEEK_END; }

    n = lfs_file_seek(&lfs, &files[slot].file, (lfs_soff_t) pos, w);
    if (n < 0) {
        errno = EIO;
        return (off_t) -1;
    }
    return (off_t) n;
}

int _fstat(int fd, struct stat *st) {
    int slot = slot_of(fd);

    if (st == NULL) {
        errno = EFAULT;
        return -1;
    }
    memset(st, 0, sizeof(*st));
    if (slot < 0) {
        st->st_mode = S_IFCHR;      /* the console */
        return 0;
    }
    st->st_mode = S_IFREG;
    st->st_size = (off_t) lfs_file_size(&lfs, &files[slot].file);
    return 0;
}

int ftruncate(int fd, off_t length) {
    int slot = slot_of(fd);

    if (slot < 0) {
        errno = EINVAL;
        return -1;
    }
    if (lfs_file_truncate(&lfs, &files[slot].file, (lfs_off_t) length) < 0) {
        errno = EIO;
        return -1;
    }
    return 0;
}

int _unlink(const char *name) {
    if (!lfs_ready || lfs_remove(&lfs, name) < 0) {
        errno = ENOENT;
        return -1;
    }
    return 0;
}

/*
 * rename and remove, defined as themselves rather than as newlib's _rename/_unlink.
 *
 * Providing the underscore forms is not enough: this newlib answers rename() from its own
 * stub, which returns ENOSYS without ever reaching them. That is not a hypothetical -- it
 * is what stopped a suite installing on this board, because MIDP updates its suite store
 * by writing _trans.dat.tmp and renaming it over _trans.dat, which is the right way to
 * update a file and the reason the failure was total rather than partial.
 *
 * Defining the public name here wins over the one in libc: an object always beats an
 * archive member.
 */
int rename(const char *from, const char *to) {
    if (!lfs_ready) {
        errno = EIO;
        return -1;
    }
    /* littlefs provides the replacement transaction required by MIDP's temporary files. */
    if (lfs_rename(&lfs, from, to) < 0) {
        errno = EIO;
        return -1;
    }
    return 0;
}

int remove(const char *name) {
    if (!lfs_ready || lfs_remove(&lfs, name) < 0) {
        errno = ENOENT;
        return -1;
    }
    return 0;
}

int _rename(const char *from, const char *to) {
    return rename(from, to);
}

int _stat(const char *name, struct stat *st) {
    struct lfs_info info;

    if (st == NULL || !lfs_ready || lfs_stat(&lfs, name, &info) < 0) {
        errno = ENOENT;
        return -1;
    }
    memset(st, 0, sizeof(*st));
    st->st_mode = (info.type == LFS_TYPE_DIR) ? S_IFDIR : S_IFREG;
    st->st_size = (off_t) info.size;
    return 0;
}

int mkdir(const char *name, mode_t mode) {
    (void) mode;
    if (!lfs_ready) {
        errno = EIO;
        return -1;
    }
    if (lfs_mkdir(&lfs, name) < 0) {
        errno = EEXIST;         /* the caller's only interesting question */
        return -1;
    }
    return 0;
}

/* ------------------------------------------------------------------ directories */

/*
 * Enough of <dirent.h> for javacall's enumeration, which the port compiles out on this
 * target today (VKVM_NO_DIRENT). Provided anyway because it is four functions, and because
 * the alternative is discovering the gap again the first time something needs a listing.
 */
struct vkvm_DIR {
    lfs_dir_t     dir;
    struct dirent ent;
};

static struct vkvm_DIR dirs[2];
static int             dirs_used;

DIR *opendir(const char *name) {
    struct vkvm_DIR *d;

    if (!lfs_ready || dirs_used >= (int) (sizeof(dirs) / sizeof(dirs[0]))) {
        return NULL;
    }
    d = &dirs[dirs_used];
    if (lfs_dir_open(&lfs, &d->dir, name) < 0) {
        return NULL;
    }
    dirs_used++;
    return (DIR *) d;
}

struct dirent *readdir(DIR *dirp) {
    struct vkvm_DIR *d = (struct vkvm_DIR *) dirp;
    struct lfs_info  info;

    if (d == NULL) {
        return NULL;
    }
    for (;;) {
        if (lfs_dir_read(&lfs, &d->dir, &info) <= 0) {
            return NULL;
        }
        /* littlefs reports "." and ".." like a POSIX directory does; the caller skips
         * them, but skipping here too costs nothing and keeps the two in step. */
        if (strcmp(info.name, ".") != 0 && strcmp(info.name, "..") != 0) {
            break;
        }
    }
    memset(&d->ent, 0, sizeof(d->ent));
    strncpy(d->ent.d_name, info.name, sizeof(d->ent.d_name) - 1);
    return &d->ent;
}

int closedir(DIR *dirp) {
    struct vkvm_DIR *d = (struct vkvm_DIR *) dirp;

    if (d == NULL) {
        return -1;
    }
    lfs_dir_close(&lfs, &d->dir);
    if (dirs_used > 0) {
        dirs_used--;
    }
    return 0;
}
