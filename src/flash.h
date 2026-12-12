/* SPDX-License-Identifier: MIT */
#pragma once
#include <stdint.h>
#define FLASH_SECTOR_SIZE 512u
void flash_erase_sector(uint32_t addr);
void flash_write(uint32_t addr, const void *data, uint32_t len);
uint32_t crc32_update(uint32_t crc, const uint8_t *p, uint32_t n);
