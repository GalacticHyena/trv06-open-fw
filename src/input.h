/* SPDX-License-Identifier: MIT */
#pragma once
#include <stdint.h>
void input_init(void);
void input_tick(void);
int  input_take_steps(void);    /* knob detents since last call (+ clockwise) */
int  input_take_short(void);    /* short button press happened */
int  input_take_long(void);     /* 5 s button hold happened */
uint32_t input_last_activity(void);
int  input_busy(void);
