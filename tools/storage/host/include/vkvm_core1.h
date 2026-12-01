#ifndef STORAGE_HOST_CORE1_H
#define STORAGE_HOST_CORE1_H
#include <stddef.h>
int multicore_lockout_victim_is_initialized(unsigned int core);
int flash_safe_execute(void (*fn)(void *), void *param, unsigned int timeout_ms);
void vkvm_core1_stats(unsigned long long *passes, unsigned long long *jobs,
                      unsigned long long *errors);
void vkvm_core1_stop(void);
#endif
