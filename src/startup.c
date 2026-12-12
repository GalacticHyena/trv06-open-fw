/* Vector table + reset handler for HC32L130. SPDX-License-Identifier: MIT */
#include <stdint.h>

extern uint32_t _estack, _etext, _sdata, _edata, _sbss, _ebss;
int main(void);
void systick_handler(void);
void lpuart0_handler(void);
void porta_handler(void);
void portb_handler(void);
void lptim_handler(void);

static void default_handler(void) { for (;;) {} }
void hardfault_handler(void) { *(volatile uint32_t *)0xE000ED0Cu = 0x05FA0004u; for (;;) {} }   /* reset, never hang */

void reset_handler(void)
{
    uint32_t *src = &_etext, *dst = &_sdata;
    while (dst < &_edata) *dst++ = *src++;
    for (dst = &_sbss; dst < &_ebss; ) *dst++ = 0;
    main();
    for (;;) {}
}

#define D default_handler
__attribute__((section(".vectors"), used))
void (*const vectors[16 + 32])(void) = {
    (void (*)(void))&_estack, reset_handler, D, hardfault_handler,
    D, D, D, D, D, D, D, D, D, D, D, systick_handler,
    /* 0 PORTA */ porta_handler, /* 1 PORTB */ portb_handler, D, D, D, D, D, D,
    /* 8 LPUART0 */ lpuart0_handler,
    /* 9..16 */ D, D, D, D, D, D, D, D,
    /* 17 LPTIM */ lptim_handler,
    /* 18..31 */ D, D, D, D, D, D, D, D, D, D, D, D, D, D,
};
