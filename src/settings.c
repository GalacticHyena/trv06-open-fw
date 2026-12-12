/* Persistent settings in one flash sector, CRC protected. SPDX-License-Identifier: MIT */
#include "settings.h"
#include "flash.h"
#include "layout.h"
#include <string.h>

#define SETTINGS_MAGIC 0x54525632u   /* "TRV1" */

struct rec { uint32_t magic; struct settings s; uint32_t crc; };

int settings_load(struct settings *out)
{
    const struct rec *r = (const struct rec *)SETTINGS_ADDR;
    if (r->magic != SETTINGS_MAGIC) return 0;
    if (crc32_update(0, (const uint8_t *)&r->s, sizeof r->s) != r->crc) return 0;
    memcpy(out, &r->s, sizeof *out);
    return 1;
}

void settings_save(const struct settings *in)
{
    struct rec r;
    if (sizeof r % 4) return;
    const struct rec *cur = (const struct rec *)SETTINGS_ADDR;
    if (cur->magic == SETTINGS_MAGIC && memcmp(&cur->s, in, sizeof *in) == 0) return;   /* unchanged */
    r.magic = SETTINGS_MAGIC;
    memcpy(&r.s, in, sizeof r.s);
    r.crc = crc32_update(0, (const uint8_t *)&r.s, sizeof r.s);
    flash_erase_sector(SETTINGS_ADDR);
    flash_write(SETTINGS_ADDR, &r, sizeof r);
}
