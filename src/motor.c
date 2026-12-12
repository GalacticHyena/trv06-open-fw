/*
 * Valve motor control.
 *
 * The TRV has no position sensor. Position is tracked as motor run time measured from the
 * fully-open end stop (spindle retracted). End stops are detected by the motor current rising
 * (stall). A calibration run measures the open -> closed travel time; positions in between are
 * reached by timed moves and re-synchronised whenever an end stop is hit.
 *
 * Position is expressed as "percent closed": 0 = fully open, 100 = fully closed.
 * SPDX-License-Identifier: MIT
 */
#include "motor.h"
#include "hal.h"
#include "board.h"

#define INRUSH_MS      350    /* ignore current while the motor spins up */
#define STALL_LEVEL    650    /* ADC counts; free run ~270-460, stall > 750 */
#define STALL_MS       40     /* consecutive ms above the level to call it a stall */
#define MAX_RUN_MS     45000  /* safety limit for one run */
#define MIN_MOVE_MS    120    /* smaller moves are skipped */
#define RESYNC_MOVES   12     /* timed moves allowed before re-homing at the open stop */
#define JUMP_FACTOR_X10 18    /* also a stall: current > 1.8x the free-running average ... */
#define JUMP_MIN       150    /* ... and at least this many counts above it */
#define END_MARGIN_MS  2000   /* to-stall runs may exceed the calibrated travel by 30 % + this */

enum run_mode { RUN_NONE, RUN_TO_STALL, RUN_TIMED };
enum cal_step { CAL_NONE, CAL_OPEN, CAL_CLOSE };

static struct {
    int reversed;          /* swap motor wires in software */
    int32_t full_ms;       /* calibrated open->closed travel time, 0 = not calibrated */
    int32_t pos_ms;        /* current position from the open stop, -1 = unknown */
    int32_t target_ms;     /* wanted position */
    int target_pct;
    int moves_since_sync;
    int last_dir;
    enum cal_step cal;
    int error;
    /* active run */
    enum run_mode mode;
    int dir;               /* +1 closing, -1 opening */
    uint32_t t_start;
    int32_t run_ms;        /* duration for timed runs */
    int32_t pos_at_start;
    int stall_cnt;
    uint16_t peak;
    uint32_t avg_x16;      /* running average of free-run current, x16 */
    int32_t limit_ms;      /* per-run time limit */
} m;

static void drive(int dir)
{
    int a = 0, b = 0;
    if (dir) {
        int open_pin_a = !m.reversed;          /* opening drives pin A unless reversed */
        int opening = dir < 0;
        a = (opening == open_pin_a);
        b = !a;
    }
    gpio_write(MOT_A_PORT, MOT_A_PIN, 0);
    gpio_write(MOT_B_PORT, MOT_B_PIN, 0);
    if (a) gpio_write(MOT_A_PORT, MOT_A_PIN, 1);
    if (b) gpio_write(MOT_B_PORT, MOT_B_PIN, 1);
}

static void start_run(int dir, enum run_mode mode, int32_t ms)
{
    m.dir = dir; m.mode = mode; m.run_ms = ms;
    m.t_start = millis(); m.pos_at_start = m.pos_ms;
    m.stall_cnt = 0; m.peak = 0; m.avg_x16 = 0;
    m.last_dir = dir;
    /* once calibrated, a run can never legitimately take much longer than the full travel */
    m.limit_ms = (m.full_ms > 0 && m.cal == CAL_NONE) ? m.full_ms * 13 / 10 + END_MARGIN_MS : MAX_RUN_MS;
    if (m.limit_ms > MAX_RUN_MS) m.limit_ms = MAX_RUN_MS;
    drive(dir);
}

static void stop_run(void)
{
    drive(0);
    m.mode = RUN_NONE;
}

void motor_init(int reversed)
{
    gpio_output(MOT_A_PORT, MOT_A_PIN, 0);
    gpio_output(MOT_B_PORT, MOT_B_PIN, 0);
    m.reversed = reversed;
    m.pos_ms = -1;
    m.full_ms = 0;
    m.target_pct = 0;
    m.cal = CAL_NONE;
}

void motor_set_reversed(int r) { if (m.mode == RUN_NONE) m.reversed = r; }
int  motor_reversed(void) { return m.reversed; }

void motor_calibrate(void)
{
    if (m.mode != RUN_NONE) stop_run();
    m.error = 0;
    m.cal = CAL_OPEN;
}

void motor_set_target(int pct)
{
    if (pct < 0) pct = 0;
    if (pct > 100) pct = 100;
    m.target_pct = pct;
}

int motor_target(void) { return m.target_pct; }
int motor_busy(void) { return m.mode != RUN_NONE || m.cal != CAL_NONE; }
int motor_calibrated(void) { return m.full_ms > 0; }
int motor_error(void) { return m.error; }
int32_t motor_full_ms(void) { return m.full_ms; }

int motor_position(void)
{
    if (m.full_ms <= 0 || m.pos_ms < 0) return -1;
    int32_t p = m.pos_ms * 100 / m.full_ms;
    return p < 0 ? 0 : p > 100 ? 100 : (int)p;
}

static void on_run_finished(int stalled, int32_t elapsed)
{
    if (m.cal == CAL_OPEN) {
        if (!stalled) { m.error = MOTOR_ERR_NO_OPEN_STOP; m.cal = CAL_NONE; return; }
        m.pos_ms = 0;
        m.cal = CAL_CLOSE;
        return;
    }
    if (m.cal == CAL_CLOSE) {
        m.cal = CAL_NONE;
        if (!stalled) { m.error = MOTOR_ERR_NO_VALVE; m.full_ms = 0; m.pos_ms = -1; return; }
        m.full_ms = elapsed;
        m.pos_ms = elapsed;
        m.moves_since_sync = 0;
        return;
    }
    if (stalled) {
        /* hit an end stop: re-synchronise */
        if (m.dir < 0) { m.pos_ms = 0; m.moves_since_sync = 0; }
        else { m.pos_ms = m.full_ms; }
    } else if (m.mode == RUN_TO_STALL) {
        m.error = (m.dir < 0) ? MOTOR_ERR_NO_OPEN_STOP : MOTOR_ERR_NO_VALVE;
        m.pos_ms = -1;
    } else {
        int32_t p = m.pos_at_start + m.dir * elapsed;
        m.pos_ms = p < 0 ? 0 : (p > m.full_ms ? m.full_ms : p);
        m.moves_since_sync++;
    }
}

/* call every millisecond */
void motor_tick(void)
{
    if (m.mode != RUN_NONE) {
        int32_t el = (int32_t)(millis() - m.t_start);
        uint16_t cur = adc_read(ADC_CH_MOTOR);
        if (el > INRUSH_MS) {
            if (cur > m.peak) m.peak = cur;
            uint32_t avg = m.avg_x16 / 16u;
            int jump = avg && cur * 10u > avg * JUMP_FACTOR_X10 && cur > avg + JUMP_MIN;
            int hi = cur > STALL_LEVEL || jump;
            m.stall_cnt = hi ? m.stall_cnt + 1 : 0;
            if (!hi) {   /* track the free-running level (slow average, seeded quickly) */
                if (!m.avg_x16) m.avg_x16 = (uint32_t)cur * 16u;
                else m.avg_x16 = m.avg_x16 - m.avg_x16 / 64u + cur / 4u;
            }
        }
        int stalled = m.stall_cnt >= STALL_MS;
        int timeout = el >= m.limit_ms;
        /* a calibrated to-stall run that times out is assumed to have reached its end stop
           (e.g. weak batteries limiting the stall current) */
        if (timeout && m.mode == RUN_TO_STALL && m.cal == CAL_NONE && m.full_ms > 0) stalled = 1;
        int done = stalled || timeout || (m.mode == RUN_TIMED && el >= m.run_ms);
        if (done) {
            enum run_mode mode = m.mode;
            stop_run();
            m.mode = mode;               /* keep for on_run_finished */
            on_run_finished(stalled, el);
            m.mode = RUN_NONE;
        }
        return;
    }

    /* idle: plan the next move */
    if (m.cal == CAL_OPEN)  { start_run(-1, RUN_TO_STALL, 0); return; }
    if (m.cal == CAL_CLOSE) { start_run(+1, RUN_TO_STALL, 0); return; }
    if (m.error || m.full_ms <= 0) return;

    if (m.pos_ms < 0 || m.moves_since_sync >= RESYNC_MOVES) {   /* position lost: re-home */
        start_run(-1, RUN_TO_STALL, 0);
        return;
    }
    m.target_ms = m.full_ms * m.target_pct / 100;
    if (m.target_pct == 0 && m.pos_ms > 0)          { start_run(-1, RUN_TO_STALL, 0); return; }
    if (m.target_pct == 100 && m.pos_ms < m.full_ms) { start_run(+1, RUN_TO_STALL, 0); return; }
    int32_t d = m.target_ms - m.pos_ms;
    if (d > MIN_MOVE_MS)  start_run(+1, RUN_TIMED, d);
    else if (d < -MIN_MOVE_MS) start_run(-1, RUN_TIMED, -d);
}
