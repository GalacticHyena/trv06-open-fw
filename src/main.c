/*
 * Open firmware for the AVATTO TRV06 (Tuya TS0601 _TZE200_hvaxb2tc) thermostatic radiator valve.
 *
 * Datapoints (Tuya Zigbee MCU protocol):
 *   2  system_mode     enum   0 auto, 1 heat, 2 off            (rw)
 *   3  running_state   enum   0 heat, 1 idle                   (ro)
 *   4  setpoint        value  tenths of degC, 50..350          (rw)
 *   5  local_temp      value  tenths of degC                   (ro)
 *   6  battery         value  0..100 %                         (ro)
 *   7  child_lock      bool                                    (rw)
 *  28..34 schedule     raw    Wed(28)..Tue(34), 1+6*4 bytes    (rw)
 *  35  fault           bitmap bit0 motor error, bit1 batt_low  (ro)
 *  36  frost_prot      bool   open <5 C, close >=8 C in off    (rw)
 *  39  scale_prot      bool   anti-calcification every 14 days (rw)
 *  47  temp_calib      value  tenths of degC, -90..90          (rw)
 * 101  heating_demand  value  valve opening %, 100 = fully open (ro)
 * 102  valve_position  value  0..100 %, 0 = fully open, 100 = closed (rw)
 *                             writing it switches to MANUAL VALVE mode, overriding all
 *                             automatic logic (regulation, schedule, frost, scale).
 * 103  manual_valve    bool   1 while in manual valve mode; write 0 to resume regulation
 * 104  calibrate       bool   write 1 to re-run the end-stop calibration
 * 105  motor_reversed  bool   swap motor direction (non-polarised motor connector)
 *
 * Local UI: knob = setpoint in 0.5 degC steps (leaves manual valve mode), short press = show valve
 * opening %, 5 s hold = Zigbee pairing. The display switches off after 10 s of inactivity.
 *
 * SPDX-License-Identifier: MIT
 */
#include "hal.h"
#include "board.h"
#include "display.h"
#include "motor.h"
#include "tuya.h"
#include "ota.h"
#include "input.h"
#include "settings.h"
#include <math.h>

enum { MODE_AUTO = 0, MODE_HEAT = 1, MODE_OFF = 2 };

#define SCALE_INTERVAL_MS (14u * 24u * 3600u * 1000u)
#define SCALE_DURATION_MS 30000u

static struct {
    int mode;
    int setpoint;        /* tenths */
    int child_lock;
    int calib;           /* tenths */
    int manual;          /* manual valve mode active: overrides all auto logic */
    int manual_pct;      /* percent closed in manual mode */
    int frost_prot;      /* frost protection in MODE_OFF */
    int scale_prot;      /* anti-calcification every 14 days */
    struct sched_point sched[7][6];
} cfg = {
    MODE_HEAT, 210, 0, 0, 0, 0, 1, 1,
    { { {360,210},{480,180},{720,180},{840,210},{1020,220},{1320,170} } }
};

static int temp_now = -1;       /* tenths, calibrated */
static int batt_pct = 100;
static int batt_low = 0;
static int frost_active = 0;
static int32_t integ;           /* PI integral, percent * 16 */
static int demand_open = 0;     /* regulator output, percent open */
static uint32_t pairing_until;  /* show pairing indication until this time */
volatile uint32_t dbg_sleeps;
static uint32_t disp_until, setp_until, valve_until, save_due, reg_due;
static uint32_t scale_until, last_full_open_ms;
static int last_sched_temp = -1;

#define DISPLAY_ON_MS   10000u
#define SAVE_DELAY_MS   10000u

static void init_default_sched(void)
{
    for (int d = 1; d < 7; d++)
        for (int i = 0; i < 6; i++)
            cfg.sched[d][i] = cfg.sched[0][i];
}

static void config_changed(void) { save_due = millis() + SAVE_DELAY_MS; if (!save_due) save_due = 1; }

static void load_config(void)
{
    init_default_sched();
    struct settings st;
    if (!settings_load(&st)) return;
    if (st.mode >= 0 && st.mode <= 2) cfg.mode = st.mode;
    if (st.setpoint >= 50 && st.setpoint <= 350) cfg.setpoint = st.setpoint;
    cfg.child_lock = st.child_lock ? 1 : 0;
    if (st.calib >= -90 && st.calib <= 90) cfg.calib = st.calib;
    cfg.manual = st.manual ? 1 : 0;
    if (st.manual_pct >= 0 && st.manual_pct <= 100) cfg.manual_pct = st.manual_pct;
    motor_set_reversed(st.reversed ? 1 : 0);
    cfg.frost_prot = st.frost_prot ? 1 : 0;
    cfg.scale_prot = st.scale_prot ? 1 : 0;
    for (int d = 0; d < 7; d++)
        for (int i = 0; i < 6; i++)
            if (st.sched[d][i].min < 1440 && st.sched[d][i].temp >= 50 && st.sched[d][i].temp <= 350)
                cfg.sched[d][i] = st.sched[d][i];
}

static void save_config(void)
{
    struct settings st = {
        (int16_t)cfg.mode, (int16_t)cfg.setpoint, (int16_t)cfg.child_lock, (int16_t)cfg.calib,
        (int16_t)cfg.manual, (int16_t)cfg.manual_pct, (int16_t)motor_reversed(),
        (int16_t)cfg.frost_prot, (int16_t)cfg.scale_prot, 0, { { { 0, 0 } } }
    };
    for (int d = 0; d < 7; d++)
        for (int i = 0; i < 6; i++)
            st.sched[d][i] = cfg.sched[d][i];
    settings_save(&st);
}

static void wake_display(void) { disp_until = millis() + DISPLAY_ON_MS; }

/* ---------- Zigbee link wake / sleep ---------- */
static int zb_awake = 1;              /* PA07 low = module may talk */
static uint32_t last_uart_ms, last_rx_ms;
static int sleep_disabled;           /* comms watchdog tripped: never deep sleep again until reset */

static void zb_wake(void)
{
    if (!zb_awake) { gpio_write(ZB_EN_PORT, ZB_EN_PIN, 0); zb_awake = 1; delay_ms(20); }
}

static void before_send(void)
{
    zb_wake();
    last_uart_ms = millis();
}

/* ---------- sensors ---------- */
static int read_temp(void)
{
    uint32_t acc = 0;
    adc_power(1);
    gpio_write(NTC_PWR_PORT, NTC_PWR_PIN, 1);
    delay_ms(2);
    for (int i = 0; i < 16; i++) acc += adc_read(ADC_CH_NTC);
    gpio_write(NTC_PWR_PORT, NTC_PWR_PIN, 0);
    if (!motor_busy()) adc_power(0);
    float r = (float)acc / (16.0f * 4096.0f);
    if (r < 0.01f || r > 0.99f) return -1;
    float rel = r / (1.0f - r);                       /* R_ntc / R_pullup, R25 == R_pullup */
    float invT = 1.0f / 298.15f + logf(rel) / 3950.0f;
    float c = 1.0f / invT - 273.15f;
    return (int)lroundf(c * 10.0f);
}

static void read_battery(void)
{
    if (motor_busy()) return;
    uint32_t mv = adc_read_vcc_mv();
    if (!motor_busy()) adc_power(0);
    if (mv == 0) return;
    int pct = (int)((mv <= 2100u) ? 0 : (mv >= 3000u) ? 100 : ((mv - 2100u) * 100u) / 900u);
    batt_pct = pct;
    batt_low = mv < 2300u ? 1 : 0;
}

/* ---------- reporting ---------- */
static uint8_t fault_bitmap(void)
{
    return (uint8_t)((motor_error() ? 1u : 0u) | (batt_low ? 2u : 0u));
}

static void report_valve(void)
{
    int pos = motor_position();
    if (pos >= 0) {
        tuya_report_value(102, pos);
        tuya_report_value(101, 100 - pos);
        tuya_report_enum(3, (100 - pos) > 0 ? 0 : 1);
    }
}

static void report_sched_day(int d)
{
    uint8_t buf[25];
    buf[0] = (uint8_t)(d + 1);
    for (int i = 0; i < 6; i++) {
        buf[1 + 4 * i] = (uint8_t)(cfg.sched[d][i].min / 60u);
        buf[2 + 4 * i] = (uint8_t)(cfg.sched[d][i].min % 60u);
        buf[3 + 4 * i] = (uint8_t)(cfg.sched[d][i].temp >> 8);
        buf[4 + 4 * i] = (uint8_t)(cfg.sched[d][i].temp & 0xFF);
    }
    tuya_report_raw((uint8_t)(28 + d), buf, 25);
}

static void report_all(void)
{
    tuya_report_enum(2, (uint8_t)cfg.mode);
    tuya_report_value(4, cfg.setpoint);
    if (temp_now >= 0) tuya_report_value(5, temp_now);
    tuya_report_value(6, batt_pct);
    tuya_report_bool(7, cfg.child_lock);
    tuya_report_bitmap(35, fault_bitmap());
    tuya_report_bool(36, cfg.frost_prot);
    tuya_report_bool(39, cfg.scale_prot);
    tuya_report_value(47, cfg.calib);
    tuya_report_bool(103, cfg.manual);
    tuya_report_bool(105, motor_reversed());
    for (int d = 0; d < 7; d++) report_sched_day(d);
    report_valve();
}

/* ---------- schedule & regulation ---------- */
static int sched_target_temp(uint32_t local_ts)
{
    uint32_t days = local_ts / 86400u;
    int day = (int)((days + 1u) % 7u);                 /* 0=Wed .. 6=Tue (1970-01-01 = Thu -> 1) */
    uint16_t min_now = (uint16_t)((local_ts % 86400u) / 60u);
    int best_min = -1, best_temp = -1;
    for (int i = 0; i < 6; i++) {
        if (cfg.sched[day][i].min <= min_now && (int)cfg.sched[day][i].min >= best_min) {
            best_min = cfg.sched[day][i].min;
            best_temp = cfg.sched[day][i].temp;
        }
    }
    if (best_temp >= 0) return best_temp;
    int prev = (day + 6) % 7;
    for (int i = 0; i < 6; i++) {
        if ((int)cfg.sched[prev][i].min >= best_min) {
            best_min = cfg.sched[prev][i].min;
            best_temp = cfg.sched[prev][i].temp;
        }
    }
    return best_temp >= 0 ? best_temp : cfg.setpoint;
}

static void apply_target(void)
{
    if (cfg.manual) { motor_set_target(cfg.manual_pct); return; }
    if (scale_until) { motor_set_target(0); return; }
    if (cfg.mode == MODE_OFF) { motor_set_target(frost_active ? 0 : 100); return; }
    motor_set_target(100 - demand_open);
}

/* called once a minute */
static void regulate(void)
{
    if (cfg.manual) { integ = 0; frost_active = 0; apply_target(); return; }

    if (cfg.mode == MODE_AUTO) {
        uint32_t ts = tuya_local_time();
        if (ts) {
            int st = sched_target_temp(ts);
            if (st != last_sched_temp) {
                last_sched_temp = st;
                if (st != cfg.setpoint) {
                    cfg.setpoint = st;
                    tuya_report_value(4, cfg.setpoint);
                }
            }
        }
    } else {
        last_sched_temp = -1;
    }

    if (cfg.mode == MODE_OFF) {
        integ = 0;
        if (cfg.frost_prot && temp_now >= 0) {
            if (temp_now < 50) frost_active = 1;
            else if (temp_now >= 80) frost_active = 0;
        } else {
            frost_active = 0;
        }
        apply_target();
        return;
    }

    frost_active = 0;
    if (temp_now < 0) { integ = 0; apply_target(); return; }

    int err = cfg.setpoint - temp_now;                  /* tenths, positive = too cold */
    integ += err * 16 / 6;                              /* ~50 % per degC per 30 min */
    if (integ < 0) integ = 0;
    if (integ > 100 * 16) integ = 100 * 16;
    int d = err * 5 + integ / 16;                       /* 50 % per degC proportional */
    if (d < 0) d = 0;
    if (d > 100) d = 100;
    d = (d + 2) / 5 * 5;                                /* 5 % steps */
    /* avoid motor chatter: only move on a 10 % change or when hitting an end */
    if (d == 0 || d == 100 || d - demand_open >= 10 || demand_open - d >= 10) demand_open = d;
    apply_target();
}

static void leave_manual(void) { cfg.manual = 0; tuya_report_bool(103, 0); }

/* ---------- Zigbee datapoint writes ---------- */
static void on_dp(uint8_t dp, uint8_t type, int32_t v, const uint8_t *raw, int len)
{
    (void)type;
    if (dp >= 28 && dp <= 34 && len >= 25) {
        int d = dp - 28;
        for (int i = 0; i < 6; i++) {
            uint16_t m = (uint16_t)raw[1 + 4 * i] * 60u + raw[2 + 4 * i];
            int16_t t = (int16_t)((raw[3 + 4 * i] << 8) | raw[4 + 4 * i]);
            if (m < 1440 && t >= 50 && t <= 350) { cfg.sched[d][i].min = m; cfg.sched[d][i].temp = t; }
        }
        last_sched_temp = -1;
        report_sched_day(d);
        if (cfg.mode == MODE_AUTO && !cfg.manual) regulate();
        config_changed();
        return;
    }
    switch (dp) {
    case 2:
        if (v >= 0 && v <= 2) cfg.mode = (int)v;
        last_sched_temp = -1;
        leave_manual(); regulate();
        tuya_report_enum(2, (uint8_t)cfg.mode);
        config_changed();
        break;
    case 4:
        if (v < 50) v = 50;
        if (v > 350) v = 350;
        cfg.setpoint = (int)v;
        leave_manual(); regulate();
        tuya_report_value(4, cfg.setpoint);
        config_changed();
        break;
    case 7:
        cfg.child_lock = v ? 1 : 0;
        tuya_report_bool(7, cfg.child_lock);
        config_changed();
        break;
    case 36:
        cfg.frost_prot = v ? 1 : 0;
        tuya_report_bool(36, cfg.frost_prot);
        regulate();
        config_changed();
        break;
    case 39:
        cfg.scale_prot = v ? 1 : 0;
        if (!cfg.scale_prot) scale_until = 0;
        tuya_report_bool(39, cfg.scale_prot);
        apply_target();
        config_changed();
        break;
    case 47:
        if (v < -90) v = -90;
        if (v > 90) v = 90;
        cfg.calib = (int)v;
        tuya_report_value(47, cfg.calib);
        config_changed();
        break;
    case 102:
        if (v < 0) v = 0;
        if (v > 100) v = 100;
        cfg.manual = 1; cfg.manual_pct = (int)v;
        scale_until = 0; frost_active = 0;
        apply_target();
        tuya_report_bool(103, 1);
        tuya_report_value(102, cfg.manual_pct);
        config_changed();
        break;
    case 103:
        if (!v) { leave_manual(); regulate(); }
        else {
            cfg.manual = 1; cfg.manual_pct = motor_target();
            scale_until = 0; frost_active = 0;
            tuya_report_bool(103, 1);
        }
        config_changed();
        break;
    case 104:
        if (v) motor_calibrate();
        tuya_report_bool(104, 0);
        break;
    case 105:
        motor_set_reversed(v ? 1 : 0);
        tuya_report_bool(105, motor_reversed());
        if (v) motor_calibrate();
        config_changed();
        break;
    default:
        break;
    }
}

static void on_event(int ev)
{
    if (ev == TUYA_EV_QUERY || ev == TUYA_EV_NETWORK) {
        tuya_request_time();
        report_all();
    }
}

/* ---------- display ---------- */
static void update_display(void)
{
    uint32_t now = millis();
    int forced = ota_active() || (int32_t)(pairing_until - now) > 0
                 || (!motor_calibrated() && motor_busy()) || scale_until != 0;
    if (!forced && (int32_t)(disp_until - now) <= 0) { disp_power(0); return; }
    disp_power(1);
    if (ota_active()) { int p = ota_progress(); if ((millis() / 700) & 1) disp_text("UP"); else disp_number(p < 0 ? 0 : p > 99 ? 99 : p); return; }
    if ((int32_t)(pairing_until - millis()) > 0) {
        if ((millis() / 500) & 1) disp_text("PA"); else disp_text("  ");
        return;
    }
    int e = motor_error();
    if (e) { disp_text(e == MOTOR_ERR_NO_VALVE ? "E2" : "E1"); return; }
    if (!motor_calibrated() && motor_busy()) { disp_text("CA"); return; }
    if (scale_until) { disp_text("Ad"); return; }
    if ((int32_t)(valve_until - now) > 0) {
        int pos = motor_position();
        if (pos < 0) disp_text("--"); else disp_number(100 - pos > 99 ? 99 : 100 - pos);   /* opening % */
        return;
    }
    if ((int32_t)(setp_until - now) > 0) {
        if (cfg.child_lock) { disp_text("LO"); return; }
        if ((now / 400) & 1) disp_temp(cfg.setpoint); else disp_text("  ");
        return;
    }
    if (temp_now >= 0) disp_temp(temp_now); else disp_text("Er");
}

int main(void)
{
    dbg_boot();
    clock_init();
    uart_init();
    adc_init();
    gpio_output(NTC_PWR_PORT, NTC_PWR_PIN, 0);
    input_init();
    gpio_input_pullup(ZB_WAKE_PORT, ZB_WAKE_PIN);
    tuya_before_send = before_send;
    lowpower_init();
    disp_init();
    motor_init(0);
    load_config();
    read_battery();
    tuya_init(on_dp, on_event);
    irq_enable();

    disp_text("88");
    delay_ms(500);
    wake_display();
    motor_calibrate();
    last_full_open_ms = millis();

    uint32_t last_ms = millis(), last_temp = 0, last_reg = 0, last_disp = 0;
    uint32_t last_batt = 0, last_time_req = 0;
    int last_reported_temp = -1000, last_reported_batt = -1, last_reported_fault = -1, was_busy = 0;

    for (;;) {
        uint32_t now = millis();
        if (now != last_ms) { last_ms = now; if (!ota_active()) motor_tick(); input_tick(); }
        tuya_poll();
        ota_poll();

        static uint32_t last_periodic;
        uint32_t temp_every = disp_powered() ? 2000u : 60000u;
        if (now - last_temp >= temp_every || last_temp == 0) {
            last_temp = now ? now : 1;
            int t = read_temp();
            if (t >= 0) {
                temp_now = t + cfg.calib;
                if (temp_now - last_reported_temp >= 2 || last_reported_temp - temp_now >= 2) {
                    last_reported_temp = temp_now;
                    tuya_report_value(5, temp_now);
                }
            } else {
                temp_now = -1;
            }
        }
        if (now - last_batt >= 3600000u) {
            last_batt = now ? now : 1;
            read_battery();
            if (last_reported_batt < 0 || batt_pct - last_reported_batt >= 5 || last_reported_batt - batt_pct >= 5) {
                last_reported_batt = batt_pct;
                tuya_report_value(6, batt_pct);
            }
        }
        if (tuya_joined() && (now - last_time_req >= 6u * 3600000u || (!tuya_local_time() && now - last_time_req >= 60000u))) {
            last_time_req = now ? now : 1;
            tuya_request_time();
        }
        if (now - last_periodic >= 600000u) {          /* every 10 min: report (its ACK feeds the watchdog) */
            last_periodic = now;
            if (temp_now >= 0) tuya_report_value(5, temp_now);
        }
        if (now - last_reg >= 60000u || last_reg == 0) { last_reg = now ? now : 1; regulate(); }

        /* ---- scale protection (anti-calcification) ---- */
        if (motor_position() == 0) last_full_open_ms = now;
        if (!cfg.manual && cfg.scale_prot && !scale_until && !ota_active() && !motor_busy()
            && (now - last_full_open_ms >= SCALE_INTERVAL_MS)) {
            scale_until = now + SCALE_DURATION_MS;
            if (!scale_until) scale_until = 1;
            wake_display();
            apply_target();
        }
        if (scale_until && (int32_t)(now - scale_until) >= 0) {
            scale_until = 0;
            last_full_open_ms = now;
            apply_target();
        }

        int busy = motor_busy();
        if (was_busy && !busy) {
            adc_power(0);
            report_valve();
        }
        was_busy = busy;

        uint8_t fb = fault_bitmap();
        if ((int)fb != last_reported_fault) {
            last_reported_fault = fb;
            tuya_report_bitmap(35, fb);
        }

        /* ---- local UI ---- */
        int steps = input_take_steps();
        if (steps) {
            int was_on = (int32_t)(disp_until - now) > 0;
            wake_display();
            setp_until = now + 3000;
            if (was_on && !cfg.child_lock && !ota_active()) {
                int sp = cfg.setpoint + steps * 5;
                if (sp < 50) sp = 50;
                if (sp > 350) sp = 350;
                cfg.setpoint = sp;
                if (cfg.mode == MODE_OFF) { cfg.mode = MODE_HEAT; tuya_report_enum(2, (uint8_t)cfg.mode); }
                if (cfg.manual) leave_manual();
                tuya_report_value(4, cfg.setpoint);
                reg_due = now + 3000;          /* move the valve once the user stops turning */
                config_changed();
            }
        }
        if (input_take_short()) { wake_display(); valve_until = now + 2500; setp_until = 0; }
        if (input_take_long()) { tuya_start_pairing(); pairing_until = now + 60000; wake_display(); }
        if (reg_due && (int32_t)(now - reg_due) >= 0) { reg_due = 0; regulate(); }
        if (save_due && (int32_t)(now - save_due) >= 0 && !motor_busy() && !ota_active()) { save_due = 0; save_config(); }
        if (motor_error() && !disp_powered()) { static int last_err; if (motor_error() != last_err) wake_display(); last_err = motor_error(); }

        if (pairing_until && tuya_joined() && (int32_t)(pairing_until - now) > 0 && (int32_t)(pairing_until - now) < 59000)
            pairing_until = now;          /* joined: stop blinking */

        if (now - last_disp >= 100) { last_disp = now; update_display(); }

        /* ---- power management ---- */
        static uint32_t rx_seen;
        if (tuya_rx_frames != rx_seen) { rx_seen = tuya_rx_frames; last_rx_ms = last_uart_ms = now; }
        if (rx_seen && now - last_rx_ms > 30u * 60000u) sleep_disabled = 1;   /* module stopped answering */
        uint32_t wf = wake_flags; wake_flags = 0;
        static uint32_t awake_until;
        if (wf & WAKE_ZIGBEE) { zb_wake(); awake_until = now + 3000; }
        if (!gpio_read(ZB_WAKE_PORT, ZB_WAKE_PIN)) { zb_wake(); awake_until = now + 3000; }
        int can_sleep = !sleep_disabled && now > 60000u && !motor_busy() && !ota_active() && !scale_until
            && !disp_powered() && !input_busy() && !reg_due && !save_due
            && (int32_t)(pairing_until - now) <= 0 && (int32_t)(awake_until - now) <= 0
            && now - last_uart_ms > 1500u && gpio_read(ZB_WAKE_PORT, ZB_WAKE_PIN);
        if (can_sleep) {
            if (zb_awake) { gpio_write(ZB_EN_PORT, ZB_EN_PIN, 1); zb_awake = 0; }   /* tell module: MCU asleep */
            adc_power(0);
            dbg_sleeps++;
            deep_sleep();
        } else {
            if (sleep_disabled) zb_wake();
            wfi();   /* light sleep until the next tick / UART byte */
        }
    }
}
