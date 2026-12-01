#ifndef STORAGE_HOST_FLASH_H
#define STORAGE_HOST_FLASH_H
#include <stddef.h>
#include <stdint.h>

void storage_flash_program(uint32_t offset, const uint8_t *data, size_t size);
void storage_flash_erase(uint32_t offset, size_t size);
#define flash_range_program storage_flash_program
#define flash_range_erase storage_flash_erase

#endif
