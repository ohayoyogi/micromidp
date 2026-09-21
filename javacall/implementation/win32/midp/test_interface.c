/*
 * Copyright 2026 microMIDP contributors.
 *
 * Opt-in native test interface.  Commands are files published by rename in a
 * private directory.  It intentionally has no listener and accepts only the
 * small set of events used by bounded Windows smoke tests.
 */
#include <windows.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <errno.h>

#include "javacall_defs.h"
#include "javacall_keypress.h"
#include "javacall_lifecycle.h"
#include "javacall_lcd.h"
#include "test_interface.h"

static char test_dir[MAX_PATH];
static char state_path[MAX_PATH];
static volatile LONG enabled;
static unsigned long sequence;
static CRITICAL_SECTION frame_lock;
static CRITICAL_SECTION io_lock;
static int frame_lock_ready;
static javacall_pixel* frame_pixels;
static int frame_width;
static int frame_height;
static unsigned long frame_number;

/* microMIDP: opted-in control failures must never look like successful tests. */
static void io_failure(const char* operation) {
    fprintf(stderr, "TEST_INTERFACE_ERROR %s (win32=%lu)\n", operation,
            (unsigned long)GetLastError());
    fflush(stderr);
    ExitProcess(2);
}

static void publish_file(const char* temporary, const char* destination) {
    int attempt;
    DWORD error;
    /* microMIDP: readers/indexers can briefly keep the previous Windows file
       open during replacement. Retry only sharing/access conflicts, bounded
       to 100ms; persistent I/O failure remains an explicit failed test. */
    for (attempt = 0; attempt < 20; ++attempt) {
        if (MoveFileExA(temporary, destination, MOVEFILE_REPLACE_EXISTING)) return;
        error = GetLastError();
        if (error != ERROR_ACCESS_DENIED && error != ERROR_SHARING_VIOLATION) break;
        Sleep(5);
    }
    SetLastError(error);
    io_failure("file-publish");
}

static void write_state(const char* phase) {
    char tmp[MAX_PATH];
    FILE* f;
    int width, height;
    unsigned long frame;
    EnterCriticalSection(&io_lock);
    EnterCriticalSection(&frame_lock);
    width = frame_width; height = frame_height; frame = frame_number;
    if (!enabled) phase = "closed";
    LeaveCriticalSection(&frame_lock);
    sprintf(tmp, "%s\\state.tmp", test_dir);
    f = fopen(tmp, "wb");
    if (!f) io_failure("state-open");
    fprintf(f, "{\"ready\":true,\"phase\":\"%s\",\"frame\":%lu,\"width\":%d,\"height\":%d}\n",
            phase, frame, width, height);
    if (fclose(f) != 0) io_failure("state-write");
    publish_file(tmp, state_path);
    LeaveCriticalSection(&io_lock);
}

static void response_at_frame(const char* name, int ok, const char* detail, unsigned long frame) {
    char path[MAX_PATH];
    char tmp[MAX_PATH];
    FILE* f;
    sprintf(path, "%s\\response-%s.json", test_dir, name);
    sprintf(tmp, "%s.tmp", path);
    EnterCriticalSection(&io_lock);
    f = fopen(tmp, "wb");
    if (!f) io_failure("response-open");
    fprintf(f, "{\"ok\":%s,\"detail\":\"%s\",\"frame\":%lu}\n",
            ok ? "true" : "false", detail, frame);
    if (fclose(f) != 0) io_failure("response-write");
    publish_file(tmp, path);
    LeaveCriticalSection(&io_lock);
}

static void response(const char* name, int ok, const char* detail) {
    unsigned long frame;
    EnterCriticalSection(&frame_lock);
    frame = frame_number;
    LeaveCriticalSection(&frame_lock);
    response_at_frame(name, ok, detail, frame);
}

static int parse_key(const char* text, int* key, int* action) {
    char event[16];
    char number[16], extra[2], *end;
    long value;
    if (sscanf(text, "key %15s %15s %1s", number, event, extra) != 2) return 0;
    errno = 0;
    value = strtol(number, &end, 10);
    if (errno || end == number || *end || value < -32768 || value > 32767) return 0;
    *key = (int)value;
    if (!((*key >= -8 && *key <= -1) || *key == -10 ||
          (*key >= -20 && *key <= -13) || *key == 8 ||
          *key == '#' || *key == '*' || (*key >= '0' && *key <= '9'))) return 0;
    if (strcmp(event, "pressed") == 0) *action = JAVACALL_KEYPRESSED;
    else if (strcmp(event, "released") == 0) *action = JAVACALL_KEYRELEASED;
    else if (strcmp(event, "repeated") == 0) *action = JAVACALL_KEYREPEATED;
    else return 0;
    return 1;
}

static void snapshot(const char* id) {
    char path[MAX_PATH];
    FILE* f;
    javacall_pixel* copy;
    int width, height;
    int x, y;
    int failed;
    unsigned long captured_frame;
    sprintf(path, "%s\\frame-%s.ppm", test_dir, id);
    EnterCriticalSection(&frame_lock);
    width = frame_width; height = frame_height;
    captured_frame = frame_number;
    if (!frame_pixels || width <= 0 || height <= 0) { LeaveCriticalSection(&frame_lock); response(id, 0, "no-frame"); return; }
    copy = (javacall_pixel*)malloc(width * height * sizeof(javacall_pixel));
    if (copy) memcpy(copy, frame_pixels, width * height * sizeof(javacall_pixel));
    LeaveCriticalSection(&frame_lock);
    if (!copy) { response(id, 0, "snapshot-memory"); return; }
    f = fopen(path, "wb");
    if (!f) { free(copy); response(id, 0, "snapshot-open"); return; }
    fprintf(f, "P6\n%d %d\n255\n", width, height);
    for (y = 0; y < height; ++y) {
        for (x = 0; x < width; ++x) {
            javacall_pixel p = copy[y * width + x];
            fputc((int)GET_RED_FROM_PIXEL(p), f);
            fputc((int)GET_GREEN_FROM_PIXEL(p), f);
            fputc((int)GET_BLUE_FROM_PIXEL(p), f);
        }
    }
    free(copy);
    failed = ferror(f);
    if (fclose(f) != 0) failed = 1;
    if (failed) { response(id, 0, "snapshot-write"); return; }
    response_at_frame(id, 1, "snapshot", captured_frame);
}

void midp_test_interface_init(void) {
    const char* dir = getenv("MICROMIDP_TEST_DIR");
    DWORD pid;
    HANDLE owner;
    char owner_path[MAX_PATH];
    if (!dir || !dir[0]) return;
    if (strlen(dir) >= sizeof(test_dir) - 40) io_failure("directory-too-long");
    strcpy(test_dir, dir);
    if (!CreateDirectoryA(test_dir, NULL) && GetLastError() != ERROR_ALREADY_EXISTS) {
        io_failure("directory-create");
    }
    sprintf(owner_path, "%s\\owner", test_dir);
    owner = CreateFileA(owner_path, GENERIC_WRITE, 0, NULL, CREATE_NEW, FILE_ATTRIBUTE_NORMAL, NULL);
    if (owner == INVALID_HANDLE_VALUE) io_failure("directory-already-used");
    CloseHandle(owner);
    pid = GetCurrentProcessId();
    sprintf(state_path, "%s\\state.json", test_dir);
    InitializeCriticalSection(&frame_lock);
    InitializeCriticalSection(&io_lock);
    frame_lock_ready = 1;
    InterlockedExchange(&enabled, 1);
    write_state("ready");
    { char path[MAX_PATH]; FILE* f; sprintf(path, "%s\\pid", test_dir); f = fopen(path, "wb"); if (f) { fprintf(f, "%lu\n", (unsigned long)pid); fclose(f); } }
}

int midp_test_interface_is_enabled(void) { return InterlockedCompareExchange(&enabled, 0, 0) != 0; }

void midp_test_interface_frame(const javacall_pixel* pixels, int width, int height) {
    if (!enabled || !frame_lock_ready || !pixels || width <= 0 || height <= 0) return;
    EnterCriticalSection(&frame_lock);
    if (!enabled) { LeaveCriticalSection(&frame_lock); return; }
    if (!frame_pixels || width != frame_width || height != frame_height) {
        free(frame_pixels);
        frame_pixels = (javacall_pixel*)malloc(width * height * sizeof(javacall_pixel));
        frame_width = width; frame_height = height;
    }
    if (frame_pixels) {
        memcpy(frame_pixels, pixels, width * height * sizeof(javacall_pixel));
        ++frame_number;
    }
    LeaveCriticalSection(&frame_lock);
    write_state("frame");
}

void midp_test_interface_poll(void) {
    WIN32_FIND_DATAA data;
    HANDLE find;
    char pattern[MAX_PATH];
    char path[MAX_PATH];
    char id[64];
    char command[128];
    FILE* f;
    int key, action;
    unsigned long request;
    if (!enabled) return;
    sprintf(pattern, "%s\\command-*.cmd", test_dir);
    find = FindFirstFileA(pattern, &data);
    if (find == INVALID_HANDLE_VALUE) return;
    do {
        { int j;
          if (strlen(data.cFileName) != 20 || strncmp(data.cFileName, "command-", 8) != 0 || strcmp(data.cFileName + 16, ".cmd") != 0) continue;
          for (j = 0; j < 8; ++j) if (data.cFileName[8 + j] < '0' || data.cFileName[8 + j] > '9') break;
          if (j != 8) continue;
          memcpy(id, data.cFileName + 8, 8); id[8] = 0;
        }
        sprintf(path, "%s\\%s", test_dir, data.cFileName);
        f = fopen(path, "rb");
        if (!f) continue;
        { size_t length = fread(command, 1, sizeof(command) - 1, f);
          int extra = fgetc(f);
          int bad = ferror(f) || extra != EOF || memchr(command, 0, length) != NULL;
          while (length && (command[length - 1] == '\n' || command[length - 1] == '\r')) --length;
          command[length] = 0;
          if (bad || strpbrk(command, "\r\n") != NULL) command[0] = 0;
        }
        fclose(f);
        if (!DeleteFileA(path)) io_failure("command-remove");
        request = strtoul(id, NULL, 10);
        if (request <= sequence) { response(id, 0, "stale-command"); break; }
        sequence = request;
        if (strcmp(command, "status") == 0) { response(id, 1, "status"); }
        else if (strcmp(command, "rotate") == 0) { javanotify_rotation(javacall_lcd_get_current_hardwareId()); response(id, 1, "rotate-dispatched"); }
        else if (strcmp(command, "shutdown") == 0) { javanotify_shutdown(); response(id, 1, "shutdown-dispatched"); write_state("shutdown"); }
        else if (strcmp(command, "snapshot") == 0) { snapshot(id); }
        else if (parse_key(command, &key, &action)) { javanotify_key_event((javacall_key)key, action); response(id, 1, "key-dispatched"); }
        else { response(id, 0, "malformed-command"); }
        /* One client and one command per timer tick keeps UI dispatch bounded. */
        break;
    } while (FindNextFileA(find, &data));
    FindClose(find);
}

void midp_test_interface_close(void) {
    if (!enabled) return;
    /* The UI message thread may still be returning from RefreshScreen when
       lifecycle teardown runs. Keep the process-lifetime locks valid until
       the process exits instead of destroying them under a possible waiter. */
    EnterCriticalSection(&frame_lock);
    free(frame_pixels);
    frame_pixels = NULL;
    InterlockedExchange(&enabled, 0);
    LeaveCriticalSection(&frame_lock);
    write_state("closed");
}
