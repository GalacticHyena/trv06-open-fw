/* Flash layout shared by bootloader and application. SPDX-License-Identifier: MIT */
#pragma once
#define FLASH_SECTOR      512u
#define BOOT_ADDR         0x00000000u
#define APP_ADDR          0x00001000u
#define APP_MAX           0x00007000u   /* 28 KB */
#define STAGE_ADDR        0x00008000u
#define STAGE_MAX         0x00007000u   /* 28 KB */
#define OTA_FLAG_ADDR     0x0000F000u   /* one sector: pending-update record */
#define SETTINGS_ADDR     0x0000F200u   /* settings sectors */
#define OTA_MAGIC         0x3141544Fu   /* "OTA1" */

struct ota_flag {
    unsigned int magic;
    unsigned int size;
    unsigned int crc;      /* CRC-32 (IEEE, zlib) of the staged image */
    unsigned int inv;      /* ~magic, guards against half-written records */
};
