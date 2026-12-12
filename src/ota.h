/* SPDX-License-Identifier: MIT */
#pragma once
#include <stdint.h>
void ota_begin(const uint8_t *d, int n);
void ota_block(const uint8_t *d, int n);
void ota_poll(void);
int  ota_active(void);
int  ota_progress(void);
