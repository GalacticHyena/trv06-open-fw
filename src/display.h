/* SPDX-License-Identifier: MIT */
#pragma once
#include <stdint.h>
void disp_init(void);
uint8_t disp_glyph(char c);
void disp_raw(const uint8_t seg[3]);
void disp_text(const char *t);
void disp_temp(int tenths);
void disp_number(int v);
void disp_off(void);
void disp_power(int on);
int disp_powered(void);
