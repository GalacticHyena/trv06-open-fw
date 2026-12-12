/* HC32L130 internal flash erase/program (used by bootloader and application). SPDX-License-Identifier: MIT */
#include "flash.h"
#include "hc32l130.h"

#define OP_READ    0u
#define OP_PROGRAM 1u
#define OP_ERASE   2u

static void bypass(void) { FLASH_BYPASS = 0x5A5A; FLASH_BYPASS = 0xA5A5; }
static void wait_idle(void) { for (uint32_t g = 0; g < 200000 && (FLASH_CR & (1u << 4)); g++) {} }

static void set_op(uint32_t op)
{
    for (int i = 0; i < 100 && (FLASH_CR & 3u) != op; i++) {
        bypass();
        FLASH_CR = (FLASH_CR & ~3u) | op;
    }
}

static void unlock(int on) { bypass(); FLASH_SLOCK = on ? 0xFFFFFFFFu : 0u; }

void flash_erase_sector(uint32_t addr)
{
    irq_disable();
    wait_idle();
    set_op(OP_ERASE);
    unlock(1);
    *(volatile uint32_t *)(addr & ~(FLASH_SECTOR_SIZE - 1u)) = 0;
    wait_idle();
    unlock(0);
    set_op(OP_READ);
    irq_enable();
}

void flash_write(uint32_t addr, const void *data, uint32_t len)   /* addr/len word aligned */
{
    const uint32_t *w = (const uint32_t *)data;
    irq_disable();
    wait_idle();
    set_op(OP_PROGRAM);
    unlock(1);
    for (uint32_t i = 0; i < len / 4u; i++) {
        *(volatile uint32_t *)(addr + 4u * i) = w[i];
        wait_idle();
    }
    unlock(0);
    set_op(OP_READ);
    irq_enable();
}

uint32_t crc32_update(uint32_t crc, const uint8_t *p, uint32_t n)
{
    crc = ~crc;
    while (n--) {
        crc ^= *p++;
        for (int k = 0; k < 8; k++) crc = (crc >> 1) ^ (0xEDB88320u & (0u - (crc & 1u)));
    }
    return ~crc;
}
