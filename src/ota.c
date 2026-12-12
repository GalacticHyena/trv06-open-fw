/*
 * MCU firmware update over Zigbee (Tuya MCU-OTA, serial commands 0x0B..0x0E).
 * The new image is fetched from the Zigbee module in 48-byte blocks into the staging area,
 * CRC-checked, flagged for the bootloader, and the MCU restarts into the bootloader which
 * installs it.
 * SPDX-License-Identifier: MIT
 */
#include "ota.h"
#include "tuya.h"
#include "flash.h"
#include "layout.h"
#include "hal.h"
#include "hc32l130.h"
#include <string.h>

#define BLOCK      48u
#define TIMEOUT_MS 4000u
#define MAX_RETRY  15

static const uint8_t PID[8] = { 'h', 'v', 'a', 'x', 'b', '2', 't', 'c' };

static struct {
    int active;
    uint8_t ver;
    uint32_t size, crc, offset;
    uint32_t t_req;
    int retries;
    int result;          /* last result: 0 none, 1 ok, 2 failed */
} o;

static void put32(uint8_t *p, uint32_t v) { p[0] = (uint8_t)(v >> 24); p[1] = (uint8_t)(v >> 16); p[2] = (uint8_t)(v >> 8); p[3] = (uint8_t)v; }
static uint32_t get32(const uint8_t *p) { return (uint32_t)p[0] << 24 | (uint32_t)p[1] << 16 | (uint32_t)p[2] << 8 | p[3]; }

static void request(void)
{
    /* 14 bytes per the Tuya spec + 3 zero bytes: older zigbee-herdsman versions (<= 10.10) decode the
       trailing "size" as uint32 LE and drop the frame otherwise; the padding is harmless for newer ones */
    uint8_t d[17] = { 0 };
    uint32_t left = o.size - o.offset;
    memcpy(d, PID, 8);
    d[8] = o.ver;
    put32(d + 9, o.offset);
    d[13] = (uint8_t)(left < BLOCK ? left : BLOCK);
    tuya_send(0x0D, d, 17);
    o.t_req = millis();
}

static void finish(int ok)
{
    uint8_t d[10];
    d[0] = ok ? 0x00 : 0x01;
    memcpy(d + 1, PID, 8);
    d[9] = o.ver;
    o.active = 0;
    o.result = ok ? 1 : 2;
    tuya_send(0x0E, d, 10);
    if (ok) {
        delay_ms(300);
        SCB_AIRCR = 0x05FA0004u;      /* reset -> bootloader installs the staged image */
    }
}

/* 0x0C from module: PID(8) version(1) size(4) checksum(4) */
void ota_begin(const uint8_t *d, int n)
{
    uint8_t ok = 0;
    if (n >= 17 && memcmp(d, PID, 8) == 0) {
        uint32_t size = get32(d + 9);
        if (size > 0 && size <= STAGE_MAX) {
            o.ver = d[8]; o.size = size; o.crc = get32(d + 13);
            o.offset = 0; o.retries = 0; o.active = 1; o.result = 0;
            for (uint32_t a = 0; a < size; a += FLASH_SECTOR_SIZE) flash_erase_sector(STAGE_ADDR + a);
            flash_erase_sector(OTA_FLAG_ADDR);
            ok = 1;
        }
    }
    tuya_send(0x0C, &ok, 1);
    if (ok) request();
}

/* 0x0D from module: result(1) PID(8) version(1) offset(4) data(n) */
void ota_block(const uint8_t *d, int n)
{
    if (!o.active || n < 14) return;
    if (d[0] != 0 || memcmp(d + 1, PID, 8) != 0 || get32(d + 10) != o.offset) return;   /* retried on timeout */
    uint32_t len = (uint32_t)(n - 14);
    uint32_t want = o.size - o.offset < BLOCK ? o.size - o.offset : BLOCK;
    if (len != want) return;
    uint32_t buf[BLOCK / 4];
    memset(buf, 0xFF, sizeof buf);
    memcpy(buf, d + 14, len);
    flash_write(STAGE_ADDR + o.offset, buf, (len + 3u) & ~3u);
    if (memcmp((const void *)(STAGE_ADDR + o.offset), d + 14, len) != 0) { finish(0); return; }
    o.offset += len;
    o.retries = 0;
    if (o.offset < o.size) { request(); return; }

    uint32_t padded = (o.size + 3u) & ~3u;
    uint32_t crc = crc32_update(0, (const uint8_t *)STAGE_ADDR, o.size);
    if (crc != o.crc) { finish(0); return; }
    struct ota_flag f = { OTA_MAGIC, padded, crc32_update(0, (const uint8_t *)STAGE_ADDR, padded), ~OTA_MAGIC };
    flash_write(OTA_FLAG_ADDR, &f, sizeof f);
    finish(1);
}

void ota_poll(void)
{
    if (!o.active) return;
    if (millis() - o.t_req >= TIMEOUT_MS) {
        if (++o.retries > MAX_RETRY) { finish(0); return; }
        request();
    }
}

int ota_active(void) { return o.active; }
int ota_progress(void) { return o.active && o.size ? (int)(o.offset * 100u / o.size) : -1; }
