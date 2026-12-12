/*
 * Tuya Zigbee-module <-> MCU serial protocol (MCU side).
 * Frame: 55 AA | ver | seq(2) | cmd | len(2) | data | sum8
 * SPDX-License-Identifier: MIT
 */
#include "tuya.h"
#include "hal.h"
#include "ota.h"
#include <string.h>
#include "hc32l130.h"

#define PROTO_VER 0x02

static uint16_t tx_seq;
static uint8_t frame[128];
static int flen;
static int net_joined;
static tuya_dp_cb dp_cb;
static tuya_event_cb ev_cb;
volatile uint32_t tuya_rx_frames;

void (*tuya_before_send)(void);

void tuya_send(uint8_t cmd, const uint8_t *data, int n)
{
    if (tuya_before_send) tuya_before_send();
    uint8_t h[8] = { 0x55, 0xAA, PROTO_VER, (uint8_t)(tx_seq >> 8), (uint8_t)tx_seq, cmd,
                     (uint8_t)(n >> 8), (uint8_t)n };
    tx_seq++;
    uint8_t sum = 0;
    for (int i = 0; i < 8; i++) sum += h[i];
    for (int i = 0; i < n; i++) sum += data[i];
    uart_write(h, 8);
    if (n) uart_write(data, n);
    uart_write(&sum, 1);
}

static void report(uint8_t dp, uint8_t type, const uint8_t *v, int n)
{
    uint8_t d[4 + 32];
    if (n > 32) n = 32;
    d[0] = dp; d[1] = type; d[2] = 0; d[3] = (uint8_t)n;
    memcpy(d + 4, v, (size_t)n);
    tuya_send(0x06, d, 4 + n);
}

void tuya_report_value(uint8_t dp, int32_t v)
{
    uint8_t b[4] = { (uint8_t)(v >> 24), (uint8_t)(v >> 16), (uint8_t)(v >> 8), (uint8_t)v };
    report(dp, TUYA_VALUE, b, 4);
}
void tuya_report_enum(uint8_t dp, uint8_t v) { report(dp, TUYA_ENUM, &v, 1); }
void tuya_report_bool(uint8_t dp, int v) { uint8_t b = v ? 1 : 0; report(dp, TUYA_BOOL, &b, 1); }
void tuya_report_bitmap(uint8_t dp, uint8_t v) { report(dp, TUYA_BITMAP, &v, 1); }
void tuya_report_raw(uint8_t dp, const uint8_t *d, int n) { report(dp, TUYA_RAW, d, n); }

static uint32_t time_base_s, time_sync_ms;
static int time_valid;

void tuya_request_time(void) { tuya_send(0x24, 0, 0); }

uint32_t tuya_local_time(void)
{
    return time_valid ? time_base_s + (millis() - time_sync_ms) / 1000u : 0;
}

int tuya_joined(void) { return net_joined; }

void tuya_start_pairing(void) { uint8_t d = 0x01; tuya_send(0x03, &d, 1); }

/* debug trace that survives a reset (inspect over SWD) */
__attribute__((section(".noinit"))) struct { uint32_t magic, boots, reset_flags, nlog; uint8_t log[8][24]; } dbg;

void dbg_boot(void)
{
    if (dbg.magic != 0xDB6D0001u) { memset(&dbg, 0, sizeof dbg); dbg.magic = 0xDB6D0001u; }
    dbg.boots++;
    dbg.reset_flags = REG32(0x4000201Cu);
    REG32(0x4000201Cu) = 0;
}

static void dbg_log(uint8_t cmd, const uint8_t *d, int n)
{
    uint8_t *e = dbg.log[dbg.nlog++ % 8];
    e[0] = cmd; e[1] = (uint8_t)n; e[2] = (uint8_t)(n >> 8);
    for (int i = 0; i < 21; i++) e[3 + i] = i < n ? d[i] : 0;
}

static void handle(uint8_t cmd, const uint8_t *d, int n)
{
    if (cmd != 0x06) dbg_log(cmd, d, n);
    switch (cmd) {
    case 0x01: {   /* product info */
        static const char info[] = "{\"p\":\"hvaxb2tc\",\"v\":\"" FW_VERSION "\"}";
        tuya_send(0x01, (const uint8_t *)info, (int)sizeof(info) - 1);
        break;
    }
    case 0x02:     /* network status from module */
        net_joined = (n > 0 && d[0] == 0x01);
        tuya_send(0x02, 0, 0);
        if (ev_cb) ev_cb(TUYA_EV_NETWORK);
        break;
    case 0x04: {   /* DP command(s) */
        int i = 0;
        while (i + 4 <= n) {
            uint8_t dp = d[i], type = d[i + 1];
            int len = (d[i + 2] << 8) | d[i + 3];
            if (i + 4 + len > n) break;
            const uint8_t *v = d + i + 4;
            int32_t val = 0;
            for (int k = 0; k < len && k < 4; k++) val = (val << 8) | v[k];
            if (dp_cb) dp_cb(dp, type, val, v, len);
            i += 4 + len;
        }
        break;
    }
    case 0x0B: {   /* MCU firmware version query */
        uint8_t v = FW_VER_BYTE;
        tuya_send(0x0B, &v, 1);
        break;
    }
    case 0x0C: ota_begin(d, n); break;   /* MCU OTA: start */
    case 0x0D: ota_block(d, n); break;   /* MCU OTA: data block */
    case 0x24:     /* local time sync response: utc(4) + local(4) */
        if (n >= 8) {
            uint32_t utc = ((uint32_t)d[0] << 24) | ((uint32_t)d[1] << 16) | ((uint32_t)d[2] << 8) | d[3];
            uint32_t loc = ((uint32_t)d[4] << 24) | ((uint32_t)d[5] << 16) | ((uint32_t)d[6] << 8) | d[7];
            time_base_s = loc ? loc : utc;
            time_sync_ms = millis();
            time_valid = (time_base_s != 0);
        }
        break;
    case 0x08:     /* query all DPs */
        if (ev_cb) ev_cb(TUYA_EV_QUERY);
        break;
    default:
        break;
    }
}

void tuya_init(tuya_dp_cb dp, tuya_event_cb ev) { dp_cb = dp; ev_cb = ev; flen = 0; }

void tuya_poll(void)
{
    int c;
    while ((c = uart_getc()) >= 0) {
        uint8_t b = (uint8_t)c;
        if (flen == 0 && b != 0x55) continue;
        if (flen == 1 && b != 0xAA) { flen = (b == 0x55) ? 1 : 0; continue; }
        if (flen < (int)sizeof(frame)) frame[flen++] = b; else { flen = 0; continue; }
        if (flen >= 8) {
            int n = (frame[6] << 8) | frame[7];
            if (n > (int)sizeof(frame) - 9) { flen = 0; continue; }
            if (flen == 9 + n) {
                uint8_t sum = 0;
                for (int i = 0; i < 8 + n; i++) sum += frame[i];
                if (sum == frame[8 + n]) { tuya_rx_frames++; handle(frame[5], frame + 8, n); }
                flen = 0;
            }
        }
    }
}
