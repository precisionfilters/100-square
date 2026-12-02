#include <stdint.h>
#include <stddef.h>
#define FLASH_SECTOR_SIZE 4096u
#define FLASH_PAGE_SIZE 256u
#define PICO_FLASH_SIZE_BYTES 65536u
extern uint8_t stub_flash[65536];
#define XIP_BASE ((uintptr_t)stub_flash)
void flash_range_erase(uint32_t, size_t); void flash_range_program(uint32_t, const uint8_t *, size_t);
