/* Low level drivers: clock, tick, GPIO, LPUART0, ADC, SPI0. SPDX-License-Identifier: MIT */
#include "hal.h"
#include "board.h"

/* ---------------- clock / tick ---------------- */
static volatile uint32_t ms_ticks;
void systick_handler(void) { ms_ticks++; }
uint32_t millis(void) { return ms_ticks; }
void delay_ms(uint32_t ms) { uint32_t t = ms_ticks; while (ms_ticks - t < ms) {} }

void clock_init(void)
{
    /* stay on RCH, load the factory 4 MHz trim explicitly */
    SYSCTRL_RCH_CR = (SYSCTRL_RCH_CR & ~0x7FFu) | (RCH_TRIM_4M & 0x7FFu);
    SYSCTRL_PERI_CLKEN |= CLKEN_GPIO | CLKEN_LPUART0 | CLKEN_ADC | CLKEN_SPI0 | CLKEN_PCNT | CLKEN_FLASH;
    SYST_RVR = CORE_HZ / 1000u - 1u;
    SYST_CVR = 0;
    SYST_CSR = 7;   /* core clock, IRQ, enable */
}

/* ---------------- GPIO ---------------- */
void gpio_output(int port, int pin, int level)
{
    GPIO_SEL(port, pin) = 0;
    GPIO_ADS(port) &= ~(1u << pin);
    if (level) GPIO_BSET(port) = 1u << pin; else GPIO_BCLR(port) = 1u << pin;
    GPIO_DIR(port) &= ~(1u << pin);
}
void gpio_write(int port, int pin, int level)
{
    if (level) GPIO_BSET(port) = 1u << pin; else GPIO_BCLR(port) = 1u << pin;
}
void gpio_analog(int port, int pin)
{
    GPIO_SEL(port, pin) = 0;
    GPIO_DIR(port) |= 1u << pin;
    GPIO_PU(port) &= ~(1u << pin);
    GPIO_PD(port) &= ~(1u << pin);
    GPIO_ADS(port) |= 1u << pin;
}
void gpio_func(int port, int pin, int sel, int input)
{
    GPIO_ADS(port) &= ~(1u << pin);
    if (input) GPIO_DIR(port) |= 1u << pin; else GPIO_DIR(port) &= ~(1u << pin);
    GPIO_SEL(port, pin) = (uint32_t)sel;
}

/* ---------------- LPUART0 (Zigbee module link) ---------------- */
#define RXBUF 256
static volatile uint8_t rxbuf[RXBUF];
static volatile uint16_t rx_head, rx_tail;

void lpuart0_handler(void)
{
    uint32_t isr = LPUART0_ISR;
    if (isr & UART_ISR_RC) {
        uint8_t b = (uint8_t)LPUART0_SBUF;
        LPUART0_ICR = ~UART_ISR_RC;
        uint16_t n = (uint16_t)((rx_head + 1) % RXBUF);
        if (n != rx_tail) { rxbuf[rx_head] = b; rx_head = n; }
    }
    if (isr & UART_ISR_FE) LPUART0_ICR = ~UART_ISR_FE;
}

void uart_init(void)
{
    gpio_output(ZB_EN_PORT, ZB_EN_PIN, 0);   /* enable Zigbee module */
    gpio_func(ZB_TX_PORT, ZB_TX_PIN, 3, 0);
    GPIO_PU(ZB_RX_PORT) |= 1u << ZB_RX_PIN;
    gpio_func(ZB_RX_PORT, ZB_RX_PIN, 3, 1);
    /* mode 1 (8N1), REN, RX irq, OVER=1 (/8), clock = PCLK */
    LPUART0_SCON = (1u << 0) | (1u << 4) | (1u << 6) | (1u << 9);
    LPUART0_SCNT = CORE_HZ / (8u * 9600u);   /* 52 -> 9615 baud */
    LPUART0_ICR = 0;
    NVIC_ISER = 1u << IRQ_LPUART0;
}

int uart_getc(void)
{
    if (rx_head == rx_tail) return -1;
    uint8_t b = rxbuf[rx_tail];
    rx_tail = (uint16_t)((rx_tail + 1) % RXBUF);
    return b;
}

void uart_write(const uint8_t *d, int n)
{
    while (n--) {
        LPUART0_SBUF = *d++;
        for (uint32_t g = 0; g < 20000 && !(LPUART0_ISR & UART_ISR_TC); g++) {}
        LPUART0_ICR = ~UART_ISR_TC;
    }
}

/* ---------------- ADC ---------------- */
void adc_init(void)
{
    gpio_analog(PORT_A, 2);
    gpio_analog(PORT_A, 4);
    gpio_analog(PORT_A, 5);
    BGR_CR |= 1u;                         /* bandgap needed by ADC */
    delay_ms(1);
    /* EN, CLKDIV=/8, REF=AVCC, SAM=12 cycles */
    ADC_CR0 = 1u | (3u << 2) | (3u << 9) | (3u << 12);
    ADC_CR1 = 0;                          /* single conversion mode */
    delay_ms(1);
}

static int adc_on = 1;
void adc_power(int on)
{
    if (on == adc_on) return;
    if (on) { BGR_CR |= 1u; ADC_CR0 |= 1u; for (volatile int i = 0; i < 200; i++) {} }
    else { ADC_CR0 &= ~1u; BGR_CR &= ~1u; }
    adc_on = on;
}

uint16_t adc_read(int ch)
{
    adc_power(1);
    ADC_CR0 = (ADC_CR0 & ~(0x1Fu << 4)) | ((uint32_t)ch << 4);
    ADC_ICR = 0;
    ADC_SGLSTART = 1;
    uint32_t guard = 10000;
    while (!(ADC_IFR & 1u) && --guard) {}
    return (uint16_t)(ADC_RESULT & 0xFFFu);
}

uint32_t adc_read_vcc_mv(void)
{
    adc_power(1);
    uint32_t cr0 = ADC_CR0;
    ADC_CR0 = (cr0 & ~(0x1Fu << 4)) | (29u << 4) | (1u << 11);   /* ch29 = 1.2 V BGR, BUFEN=1 */
    delay_ms(1);
    uint32_t acc = 0;
    for (int i = 0; i < 8; i++) {
        ADC_ICR = 0;
        ADC_SGLSTART = 1;
        uint32_t guard = 10000;
        while (!(ADC_IFR & 1u) && --guard) {}
        acc += ADC_RESULT & 0xFFFu;
    }
    ADC_CR0 = cr0;
    return acc ? (4915200u * 8u) / acc : 0;   /* 1.2 V * 4096 * 8 / acc */
}

/* ---------------- SPI0 (display) ---------------- */
void spi_init(void)
{
    gpio_func(DISP_DIO_PORT, DISP_DIO_PIN, 6, 0);
    gpio_func(DISP_CLK_PORT, DISP_CLK_PIN, 1, 0);
    gpio_func(DISP_STB_PORT, DISP_STB_PIN, 1, 0);
    SPI0_SSN = 1;
    /* master, CPOL=1, CPHA=1, clk/8, enable (same mode the stock firmware used) */
    SPI0_CR = (1u << 1) | (1u << 2) | (1u << 3) | (1u << 4) | (1u << 6);
}

void spi_cs(int active)
{
    if (!active) for (volatile int i = 0; i < 40; i++) {}   /* let the last bits clock out */
    SPI0_SSN = active ? 0 : 1;
}

void spi_tx(uint8_t b)
{
    for (uint32_t g = 0; g < 20000 && !(SPI0_STAT & SPI_STAT_TXE); g++) {}
    SPI0_DATA = b;
    for (uint32_t g = 0; g < 20000 && (SPI0_STAT & SPI_STAT_BUSY); g++) {}
}

void gpio_input_pullup(int port, int pin)
{
    GPIO_SEL(port, pin) = 0;
    GPIO_ADS(port) &= ~(1u << pin);
    GPIO_PD(port) &= ~(1u << pin);
    GPIO_PU(port) |= 1u << pin;
    GPIO_DIR(port) |= 1u << pin;
}
int gpio_read(int port, int pin) { return (GPIO_IN(port) >> pin) & 1u; }

/* ---------------- low power: RCL + LPTIM (1 s tick in deep sleep), GPIO wake ---------------- */
#define SCB_SCR      REG32(0xE000ED10)
#define LPT_CNT      REG32(0x40000F00)
#define LPT_ARR      REG32(0x40000F04)
#define LPT_CR       REG32(0x40000F0C)
#define LPT_ICLR     REG32(0x40000F14)
#define RCL_CR       REG32(SYSCTRL_BASE + 0x14)
#define RCL_TRIM_38K (*(volatile uint16_t *)0x00100C20)
#define LPT_HZ       38400u
#define LPT_ARR_VAL  (65536u - LPT_HZ)       /* overflow once per second */

static volatile uint32_t lpt_seconds;
volatile uint32_t wake_flags;               /* WAKE_* bits set by interrupts */

void lptim_handler(void) { LPT_ICLR = 0; lpt_seconds++; wake_flags |= WAKE_TIMER; }

static void gpio_irq_clear(void)
{
    REG32(GPIO_BASE + 0x210) = 0;            /* PA_ICLR: write 0 clears */
    REG32(GPIO_BASE + 0x250) = 0;            /* PB_ICLR */
}
void porta_handler(void) { uint32_t st = REG32(GPIO_BASE + 0x200); gpio_irq_clear(); if (st) wake_flags |= WAKE_BUTTON; }
void portb_handler(void)
{
    uint32_t st = REG32(GPIO_BASE + 0x240);
    gpio_irq_clear();
    if (st & (1u << 1)) wake_flags |= WAKE_ZIGBEE;
    if (st & ((1u << 5) | (1u << 7))) wake_flags |= WAKE_KNOB;
}

void lowpower_init(void)
{
    RCL_CR = (RCL_CR & ~0x3FFu) | (RCL_TRIM_38K & 0x3FFu);
    SYSCTRL2 = 0x5A5A; SYSCTRL2 = 0xA5A5;
    SYSCTRL0 |= 1u << 2;                     /* RCL_EN */
    for (uint32_t g = 0; g < 200000 && !(RCL_CR & (1u << 12)); g++) {}
    SYSCTRL_PERI_CLKEN |= 1u << 9;           /* LPTIM */
    LPT_CR = (1u << 1) | (3u << 4);          /* auto reload, RCL clock */
    for (uint32_t g = 0; g < 100000 && !(LPT_CR & (1u << 7)); g++) {}   /* WT_FLAG=1: ARR writable */
    LPT_ARR = LPT_ARR_VAL;
    LPT_CR |= (1u << 10) | 1u;               /* IRQ, run */
    NVIC_ISER = 1u << 17;                    /* LPTIM */

    /* wake sources: PA10 button (falling), PB01 module request (falling), knob PB05/PB07 (both edges) */
    REG32(GPIO_BASE + 0x13C) |= 1u << 10;                    /* PAFIE */
    REG32(GPIO_BASE + 0x17C) |= (1u << 1) | (1u << 5) | (1u << 7);   /* PBFIE */
    REG32(GPIO_BASE + 0x178) |= (1u << 5) | (1u << 7);       /* PBRIE */
    gpio_irq_clear();
    NVIC_ISER = (1u << 0) | (1u << 1);       /* PORTA, PORTB */
}

static uint32_t lpt_now_ticks(void)          /* LPTIM time in 1/38400 s */
{
    uint32_t s1, c;
    do { s1 = lpt_seconds; c = LPT_CNT & 0xFFFFu; } while (s1 != lpt_seconds);
    return s1 * LPT_HZ + (c >= LPT_ARR_VAL ? c - LPT_ARR_VAL : 0);
}

/* enter deep sleep until any interrupt; advances millis() by the time spent asleep */
void deep_sleep(void)
{
    uint32_t t0 = lpt_now_ticks();
    irq_disable();
    if (wake_flags) { irq_enable(); return; }
    SYST_CSR = 0;                            /* SysTick does not run in deep sleep anyway */
    SCB_SCR |= 1u << 2;                      /* SLEEPDEEP */
    wfi();
    SCB_SCR &= ~(1u << 2);
    irq_enable();
    uint32_t dt = lpt_now_ticks() - t0;
    ms_ticks += dt * 1000u / LPT_HZ;
    SYST_CVR = 0;
    SYST_CSR = 7;
}
