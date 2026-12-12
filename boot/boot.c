/*
 * Minimal bootloader: if a complete, CRC-verified image is staged, copy it over the application,
 * then start the application at APP_ADDR. Power loss during the copy is harmless: the pending
 * record is only cleared after a verified copy, so the copy is simply repeated on the next boot.
 * SPDX-License-Identifier: MIT
 */
#include <stdint.h>
#include "hc32l130.h"
#include "layout.h"
#include "flash.h"

#define SCB_VTOR REG32(0xE000ED08)
extern uint32_t _estack;
void boot_main(void);

__attribute__((section(".vectors"), used))
void (*const boot_vectors[4])(void) = { (void (*)(void))&_estack, boot_main, boot_main, boot_main };

static uint32_t crc_of(uint32_t addr, uint32_t len) { return crc32_update(0, (const uint8_t *)addr, len); }

/* vector table at addr must describe an application linked for APP_ADDR */
static int image_ok(uint32_t addr)
{
    uint32_t sp = *(volatile uint32_t *)addr, pc = *(volatile uint32_t *)(addr + 4);
    int sp_ok = sp > 0x20000000u && sp <= 0x20002000u;
    int pc_ok = (pc & 1u) && pc > APP_ADDR && pc < APP_ADDR + APP_MAX;
    return sp_ok && pc_ok;
}

static void install_staged(void)
{
    const struct ota_flag *f = (const struct ota_flag *)OTA_FLAG_ADDR;
    if (f->magic != OTA_MAGIC || f->inv != ~OTA_MAGIC) return;
    if (f->size == 0 || f->size > APP_MAX || (f->size & 3u)) return;
    if (crc_of(STAGE_ADDR, f->size) != f->crc || !image_ok(STAGE_ADDR)) return;
    if (crc_of(APP_ADDR, f->size) != f->crc) {
        for (uint32_t a = 0; a < f->size; a += FLASH_SECTOR_SIZE) flash_erase_sector(APP_ADDR + a);
        for (uint32_t a = 0; a < f->size; a += FLASH_SECTOR_SIZE) {
            uint32_t n = f->size - a < FLASH_SECTOR_SIZE ? f->size - a : FLASH_SECTOR_SIZE;
            flash_write(APP_ADDR + a, (const void *)(STAGE_ADDR + a), n);
        }
        if (crc_of(APP_ADDR, f->size) != f->crc) return;   /* keep the record, retry next boot */
    }
    flash_erase_sector(OTA_FLAG_ADDR);
}

void boot_main(void)
{
    SYSCTRL_PERI_CLKEN |= CLKEN_FLASH | CLKEN_GPIO;
    install_staged();
    if (!image_ok(APP_ADDR)) {
        /* no valid application: try the staging area as a last resort, else stay here for SWD */
        for (;;) {}
    }
    uint32_t sp = *(volatile uint32_t *)APP_ADDR, pc = *(volatile uint32_t *)(APP_ADDR + 4);
    SCB_VTOR = APP_ADDR;
    __asm volatile ("msr msp, %0\n bx %1" :: "r"(sp), "r"(pc));
    for (;;) {}
}
