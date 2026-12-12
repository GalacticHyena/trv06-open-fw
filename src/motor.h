/* SPDX-License-Identifier: MIT */
#pragma once
#include <stdint.h>

#define MOTOR_ERR_NO_OPEN_STOP 1   /* never reached the open end stop */
#define MOTOR_ERR_NO_VALVE     2   /* never reached the closed end stop (not mounted?) */

void motor_init(int reversed);
void motor_set_reversed(int r);
int  motor_reversed(void);
void motor_calibrate(void);
void motor_set_target(int pct_closed);   /* 0 = fully open, 100 = fully closed */
int  motor_target(void);
int  motor_position(void);               /* percent closed, -1 unknown */
int  motor_busy(void);
int  motor_calibrated(void);
int  motor_error(void);
int32_t motor_full_ms(void);
void motor_tick(void);
