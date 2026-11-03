#define _GNU_SOURCE     /* dl_iterate_phdr, the register names in ucontext_t */

#include "ldev_log.h"

#include <link.h>
#include <signal.h>
#include <stdarg.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <time.h>
#include <ucontext.h>
#include <unistd.h>

static FILE     *log_file;
static int       log_fd = -1;   /* log_file's descriptor, for the crash handler */
static long long t0 = -1;

long long ldev_now_ms(void) {
    struct timespec ts;

    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (long long) ts.tv_sec * 1000 + ts.tv_nsec / 1000000;
}

void ldev_log_set_file(const char *path) {
    if (log_file != NULL) {
        fclose(log_file);
        log_file = NULL;
        log_fd = -1;
    }
    if (path != NULL) {
        log_file = fopen(path, "a");
        if (log_file != NULL) {
            log_fd = fileno(log_file);
        }
    }
}

void ldev_log(const char *fmt, ...) {
    va_list ap;
    long long t;

    if (t0 < 0) {
        t0 = ldev_now_ms();
    }
    t = ldev_now_ms() - t0;

    va_start(ap, fmt);
    fprintf(stderr, "[ldev %6lld.%03lld] ", t / 1000, t % 1000);
    vfprintf(stderr, fmt, ap);
    va_end(ap);
    if (log_file != NULL) {
        va_start(ap, fmt);
        fprintf(log_file, "[ldev %6lld.%03lld] ", t / 1000, t % 1000);
        vfprintf(log_file, fmt, ap);
        va_end(ap);
        fflush(log_file);
    }
}

void ldev_notify(const char *fmt, ...) {
    va_list ap;

    fputs("[ldev] ", stdout);
    va_start(ap, fmt);
    vfprintf(stdout, fmt, ap);
    va_end(ap);
    fputc('\n', stdout);
    fflush(stdout);

    if (log_file != NULL) {
        fputs("[ldev] notify: ", log_file);
        va_start(ap, fmt);
        vfprintf(log_file, fmt, ap);
        va_end(ap);
        fputc('\n', log_file);
        fflush(log_file);
    }
}

int ldev_opt(const char *args, const char *key, char *out, size_t outlen) {
    const char *p = args;

    while (p != NULL && *p != '\0') {
        const char *end = strchr(p, ',');
        size_t len = end ? (size_t) (end - p) : strlen(p);
        const char *eq = memchr(p, '=', len);

        if (key == NULL && eq == NULL) {
            snprintf(out, outlen, "%.*s", (int) len, p);
            return 1;
        }
        if (key != NULL && eq != NULL && (size_t) (eq - p) == strlen(key) &&
            strncmp(p, key, (size_t) (eq - p)) == 0) {
            snprintf(out, outlen, "%.*s", (int) (len - (size_t) (eq - p) - 1), eq + 1);
            return 1;
        }
        p = end ? end + 1 : NULL;
    }
    return 0;
}

/* ------------------------------------------------------------------ crash report */

/*
 * A fault in the VM or the frontend leaves the last frame on the panel, and from the
 * outside that looks like a hang. The handler says what happened -- "crash signal=N" on
 * stdout for the launcher, the faulting address and registers in the log for a person --
 * and then dies by the same signal, so the exit status still reports it. Only write()
 * and plain stores here: the process state is not trustworthy.
 */

static uintptr_t exe_base, exe_end;
static char      crash_stack[16384];

static int first_object(struct dl_phdr_info *info, size_t size, void *data) {
    int i;

    (void) size; (void) data;
    exe_base = (uintptr_t) info->dlpi_addr;     /* the executable comes first */
    for (i = 0; i < info->dlpi_phnum; i++) {
        const ElfW(Phdr) *ph = &info->dlpi_phdr[i];
        uintptr_t end = exe_base + ph->p_vaddr + ph->p_memsz;

        if (ph->p_type == PT_LOAD && end > exe_end) {
            exe_end = end;
        }
    }
    return 1;
}

static char *put_str(char *p, char *end, const char *s) {
    while (*s != '\0' && p < end) {
        *p++ = *s++;
    }
    return p;
}

static char *put_dec(char *p, char *end, unsigned long v) {
    char tmp[24];
    int n = 0;

    do {
        tmp[n++] = (char) ('0' + v % 10);
        v /= 10;
    } while (v != 0);
    while (n > 0 && p < end) {
        *p++ = tmp[--n];
    }
    return p;
}

static char *put_hex(char *p, char *end, uintptr_t v) {
    char tmp[2 * sizeof(v)];
    int n = 0;

    do {
        tmp[n++] = "0123456789abcdef"[v & 15];
        v >>= 4;
    } while (v != 0);
    p = put_str(p, end, "0x");
    while (n > 0 && p < end) {
        *p++ = tmp[--n];
    }
    return p;
}

/*
 * "name=0x... (+0x...)": the offset is what addr2line wants for a PIE executable. An
 * address outside the executable (libc, the stack) is printed bare.
 */
static char *put_code_addr(char *p, char *end, const char *name, uintptr_t a) {
    p = put_str(p, end, " ");
    p = put_str(p, end, name);
    p = put_str(p, end, "=");
    p = put_hex(p, end, a);
    if (a >= exe_base && a < exe_end) {
        p = put_str(p, end, " (+");
        p = put_hex(p, end, a - exe_base);
        p = put_str(p, end, ")");
    }
    return p;
}

static const char *signal_name(int sig) {
    switch (sig) {
    case SIGSEGV: return "SIGSEGV";
    case SIGBUS:  return "SIGBUS";
    case SIGILL:  return "SIGILL";
    case SIGFPE:  return "SIGFPE";
    case SIGABRT: return "SIGABRT";
    default:      return "?";
    }
}

static void on_crash(int sig, siginfo_t *si, void *ctx) {
    char line[256];
    char *end = line + sizeof(line) - 1;
    char *p = line;
    uintptr_t pc = 0, lr = 0;
    ucontext_t *uc = ctx;

#if defined(__arm__)
    pc = (uintptr_t) uc->uc_mcontext.arm_pc;
    lr = (uintptr_t) uc->uc_mcontext.arm_lr;
#elif defined(__i386__)
    pc = (uintptr_t) uc->uc_mcontext.gregs[REG_EIP];
#elif defined(__x86_64__)
    pc = (uintptr_t) uc->uc_mcontext.gregs[REG_RIP];
#else
    (void) uc;
#endif

    p = put_str(p, end, "[ldev] crash signal=");
    p = put_dec(p, end, (unsigned long) sig);
    p = put_str(p, end, " (");
    p = put_str(p, end, signal_name(sig));
    p = put_str(p, end, ")\n");
    if (write(STDOUT_FILENO, line, (size_t) (p - line)) < 0) {
        /* nothing more can be done about it */
    }

    p = line;
    p = put_str(p, end, "[ldev] crash signal=");
    p = put_dec(p, end, (unsigned long) sig);
    p = put_str(p, end, " (");
    p = put_str(p, end, signal_name(sig));
    p = put_str(p, end, ") addr=");
    p = put_hex(p, end, (uintptr_t) si->si_addr);
    if (pc != 0) {
        p = put_code_addr(p, end, "pc", pc);
    }
    if (lr != 0) {
        p = put_code_addr(p, end, "lr", lr);
    }
    p = put_str(p, end, " base=");
    p = put_hex(p, end, exe_base);
    p = put_str(p, end, "\n");
    if (write(STDERR_FILENO, line, (size_t) (p - line)) < 0) {
        /* as above */
    }
    if (log_fd >= 0 && write(log_fd, line, (size_t) (p - line)) < 0) {
        /* as above */
    }

    signal(sig, SIG_DFL);
    raise(sig);
}

void ldev_log_catch_crashes(void) {
    static const int sigs[] = { SIGSEGV, SIGBUS, SIGILL, SIGFPE, SIGABRT };
    struct sigaction sa;
    stack_t ss;
    size_t i;

    dl_iterate_phdr(first_object, NULL);

    /* An overflowed stack cannot run the handler; give it one of its own. */
    ss.ss_sp = crash_stack;
    ss.ss_size = sizeof(crash_stack);
    ss.ss_flags = 0;
    sigaltstack(&ss, NULL);

    memset(&sa, 0, sizeof(sa));
    sa.sa_sigaction = on_crash;
    sa.sa_flags = SA_SIGINFO | SA_ONSTACK | SA_RESETHAND;
    sigemptyset(&sa.sa_mask);
    for (i = 0; i < sizeof(sigs) / sizeof(sigs[0]); i++) {
        sigaction(sigs[i], &sa, NULL);
    }
}
