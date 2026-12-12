/* Rotary knob (quadrature, software decoded) and push buttons. SPDX-License-Identifier: MIT */
#include "input.h"
#include "hal.h"
#include "board.h"

static uint8_t q_prev;
static int q_acc;
static volatile int steps;
static int btn_down, btn_long_fired;
static uint32_t btn_t0, last_activity;
static int ev_short, ev_long;

/* quadrature transition table: index = prev<<2 | cur, value = -1/0/+1 */
static const int8_t qtab[16] = { 0, -1, 1, 0, 1, 0, 0, -1, -1, 0, 0, 1, 0, 1, -1, 0 };

static uint8_t q_read(void)
{
    return (uint8_t)(gpio_read(KNOB_S0_PORT, KNOB_S0_PIN) << 1 | gpio_read(KNOB_S1_PORT, KNOB_S1_PIN));
}

void input_init(void)
{
    gpio_input_pullup(KNOB_S0_PORT, KNOB_S0_PIN);
    gpio_input_pullup(KNOB_S1_PORT, KNOB_S1_PIN);
    gpio_input_pullup(BTN1_PORT, BTN1_PIN);
    q_prev = q_read();
}

/* call every millisecond */
void input_tick(void)
{
    uint8_t q = q_read();
    if (q != q_prev) {
        q_acc += qtab[(q_prev << 2) | q];
        q_prev = q;
        last_activity = millis();
        if (q == 3) {                       /* detent position: report whole steps */
            if (q_acc >= 2) steps++;
            else if (q_acc <= -2) steps--;
            q_acc = 0;
        }
    }

    int down = !gpio_read(BTN1_PORT, BTN1_PIN);
    uint32_t now = millis();
    if (down && !btn_down) { btn_down = 1; btn_t0 = now; btn_long_fired = 0; last_activity = now; }
    if (down && btn_down && !btn_long_fired && now - btn_t0 >= 5000) { btn_long_fired = 1; ev_long = 1; }
    if (!down && btn_down) {
        btn_down = 0;
        if (!btn_long_fired && now - btn_t0 >= 30) ev_short = 1;
        last_activity = now;
    }
}

int input_take_steps(void) { int s = steps; steps = 0; return s; }
int input_take_short(void) { int e = ev_short; ev_short = 0; return e; }
int input_take_long(void) { int e = ev_long; ev_long = 0; return e; }
uint32_t input_last_activity(void) { return last_activity; }
int input_busy(void) { return btn_down; }
