#ifndef STORAGE_HOST_H
#define STORAGE_HOST_H
#include <stdint.h>

#define STORAGE_FLASH_BYTES (2048u * 1024u)
extern uint8_t storage_flash[STORAGE_FLASH_BYTES];
extern unsigned storage_program_calls;
extern unsigned storage_erase_calls;
extern int storage_fail_program;
extern int storage_fail_erase;
void storage_reset(void);

#endif
