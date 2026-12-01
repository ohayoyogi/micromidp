#include "storage_host.h"
#include <stdio.h>
#include <stdbool.h>
#include <string.h>
#include <unistd.h>

uint8_t storage_flash[STORAGE_FLASH_BYTES];
unsigned storage_program_calls;
unsigned storage_erase_calls;
int storage_fail_program;
int storage_fail_erase;

void storage_reset(void) {
    memset(storage_flash, 0xff, sizeof(storage_flash));
    storage_program_calls = 0;
    storage_erase_calls = 0;
    storage_fail_program = 0;
    storage_fail_erase = 0;
}

void storage_flash_program(uint32_t offset, const uint8_t *data, size_t size) {
    size_t i;
    storage_program_calls++;
    if (storage_fail_program) return;
    for (i = 0; i < size; i++) storage_flash[offset + i] &= data[i];
}

void storage_flash_erase(uint32_t offset, size_t size) {
    storage_erase_calls++;
    if (!storage_fail_erase) memset(storage_flash + offset, 0xff, size);
}

int multicore_lockout_victim_is_initialized(unsigned int core) {
    (void) core;
    return 0;
}

int flash_safe_execute(void (*fn)(void *), void *param, unsigned int timeout_ms) {
    (void) timeout_ms;
    fn(param);
    return 0;
}

void vkvm_core1_stats(unsigned long long *passes, unsigned long long *jobs,
                      unsigned long long *errors) {
    if (passes) *passes = 0;
    if (jobs) *jobs = 0;
    if (errors) *errors = 0;
}

void vkvm_core1_stop(void) {}
void busy_wait_us(unsigned int us) { (void) us; }
void stdio_put_string(const char *buffer, size_t length, bool crlf, bool show_user) {
    ssize_t ignored;
    (void) crlf; (void) show_user;
    ignored = write(STDOUT_FILENO, buffer, length);
    (void) ignored;
}

char __flash_binary_end;
