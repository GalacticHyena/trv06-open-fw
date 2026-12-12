/* SPDX-License-Identifier: MIT */
#pragma once
#include <stdint.h>

#ifndef FW_VERSION
#define FW_VERSION "2.0.0"
#endif
#ifndef FW_VER_BYTE
#define FW_VER_BYTE 0x80   /* xx.yy.zzzz */
#endif

#define TUYA_RAW    0
#define TUYA_BOOL   1
#define TUYA_VALUE  2
#define TUYA_STRING 3
#define TUYA_ENUM   4
#define TUYA_BITMAP 5

#define TUYA_EV_NETWORK 1
#define TUYA_EV_QUERY   2

typedef void (*tuya_dp_cb)(uint8_t dp, uint8_t type, int32_t value, const uint8_t *raw, int len);
typedef void (*tuya_event_cb)(int ev);

void tuya_send(uint8_t cmd, const uint8_t *data, int n);
void dbg_boot(void);
void tuya_init(tuya_dp_cb dp, tuya_event_cb ev);
void tuya_poll(void);
int  tuya_joined(void);
void tuya_start_pairing(void);
void tuya_report_value(uint8_t dp, int32_t v);
void tuya_report_enum(uint8_t dp, uint8_t v);
void tuya_report_bool(uint8_t dp, int v);
void tuya_report_bitmap(uint8_t dp, uint8_t v);
void tuya_report_raw(uint8_t dp, const uint8_t *d, int n);
void tuya_request_time(void);
uint32_t tuya_local_time(void);
extern volatile uint32_t tuya_rx_frames;
extern void (*tuya_before_send)(void);
