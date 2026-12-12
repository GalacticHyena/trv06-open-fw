/* SPDX-License-Identifier: MIT */
#pragma once
#include <stdint.h>

struct sched_point {
    uint16_t min;    /* minutes since midnight (0..1439) */
    int16_t  temp;   /* tenths of degC (50..350) */
};

struct settings {
    int16_t mode;
    int16_t setpoint;      /* tenths of degC */
    int16_t child_lock;
    int16_t calib;         /* tenths of degC */
    int16_t manual;
    int16_t manual_pct;
    int16_t reversed;
    int16_t frost_prot;
    int16_t scale_prot;
    int16_t reserved;
    struct sched_point sched[7][6];   /* day 0..6 = Wed..Tue (Tuya dayNum 1..7) */
};

int  settings_load(struct settings *out);   /* 1 = valid record found */
void settings_save(const struct settings *in);
