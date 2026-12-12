/*
 * Minimal register definitions for the HDSC HC32L130 (Cortex-M0+).
 * Written from the public datasheet / reference values; only what this firmware uses.
 * SPDX-License-Identifier: MIT
 */
#pragma once
#include <stdint.h>

#define REG32(a) (*(volatile uint32_t *)(a))

/* ---- Cortex-M0+ core ---- */
#define SYST_CSR   REG32(0xE000E010)
#define SYST_RVR   REG32(0xE000E014)
#define SYST_CVR   REG32(0xE000E018)
#define NVIC_ISER  REG32(0xE000E100)
#define NVIC_ICER  REG32(0xE000E180)
#define SCB_AIRCR  REG32(0xE000ED0C)

static inline void irq_enable(void)  { __asm volatile ("cpsie i" ::: "memory"); }
static inline void irq_disable(void) { __asm volatile ("cpsid i" ::: "memory"); }
static inline void wfi(void)         { __asm volatile ("wfi"); }

/* IRQ numbers */
#define IRQ_LPUART0  8

/* ---- SYSCTRL (0x40002000) ---- */
#define SYSCTRL_BASE      0x40002000u
#define SYSCTRL0          REG32(SYSCTRL_BASE + 0x00)
#define SYSCTRL1          REG32(SYSCTRL_BASE + 0x04)
#define SYSCTRL2          REG32(SYSCTRL_BASE + 0x08)   /* write 0x5A5A then 0xA5A5 to unlock SYSCTRL0/1 */
#define SYSCTRL_RCH_CR    REG32(SYSCTRL_BASE + 0x0C)
#define SYSCTRL_PERI_CLKEN REG32(SYSCTRL_BASE + 0x20)

#define CLKEN_LPUART0  (1u << 2)
#define CLKEN_SPI0     (1u << 6)
#define CLKEN_ADC      (1u << 16)   /* ADC + BGR */
#define CLKEN_PCNT     (1u << 19)
#define CLKEN_GPIO     (1u << 28)
#define CLKEN_FLASH    (1u << 31)

/* factory RCH trim values (16 bit) */
#define RCH_TRIM_8M    (*(volatile uint16_t *)0x00100C06)
#define RCH_TRIM_4M    (*(volatile uint16_t *)0x00100C08)

/* ---- FLASH controller (0x40020000) ---- */
#define FLASH_BASE     0x40020000u
#define FLASH_CR       REG32(FLASH_BASE + 0x20)
#define FLASH_BYPASS   REG32(FLASH_BASE + 0x2C)
#define FLASH_SLOCK    REG32(FLASH_BASE + 0x30)
#define FLASH_TIMING(i) REG32(FLASH_BASE + 4u * (i))

/* ---- GPIO (0x40020C00) ---- */
#define GPIO_BASE      0x40020C00u
/* port offsets: A = 0x000, B = 0x040 for SEL; data regs A = 0x100, B = 0x140 */
#define PORT_A 0
#define PORT_B 1
#define GPIO_SEL(port, pin) REG32(GPIO_BASE + (port) * 0x40u + (pin) * 4u)
#define GPIO_DIR(port)   REG32(GPIO_BASE + 0x100 + (port) * 0x40u)   /* 1 = input */
#define GPIO_IN(port)    REG32(GPIO_BASE + 0x104 + (port) * 0x40u)
#define GPIO_OUT(port)   REG32(GPIO_BASE + 0x108 + (port) * 0x40u)
#define GPIO_ADS(port)   REG32(GPIO_BASE + 0x10C + (port) * 0x40u)   /* 1 = analog */
#define GPIO_BSET(port)  REG32(GPIO_BASE + 0x110 + (port) * 0x40u)
#define GPIO_BCLR(port)  REG32(GPIO_BASE + 0x114 + (port) * 0x40u)
#define GPIO_PU(port)    REG32(GPIO_BASE + 0x120 + (port) * 0x40u)
#define GPIO_PD(port)    REG32(GPIO_BASE + 0x124 + (port) * 0x40u)

/* ---- LPUART0 (0x40000200) ---- */
#define LPUART0_BASE   0x40000200u
#define LPUART0_SBUF   REG32(LPUART0_BASE + 0x00)
#define LPUART0_SCON   REG32(LPUART0_BASE + 0x04)
#define LPUART0_ISR    REG32(LPUART0_BASE + 0x10)
#define LPUART0_ICR    REG32(LPUART0_BASE + 0x14)
#define LPUART0_SCNT   REG32(LPUART0_BASE + 0x18)
#define UART_ISR_RC    (1u << 0)
#define UART_ISR_TC    (1u << 1)
#define UART_ISR_FE    (1u << 2)
#define UART_ISR_TXE   (1u << 3)

/* ---- SPI0 (0x40000800) ---- */
#define SPI0_BASE      0x40000800u
#define SPI0_CR        REG32(SPI0_BASE + 0x00)
#define SPI0_SSN       REG32(SPI0_BASE + 0x04)
#define SPI0_STAT      REG32(SPI0_BASE + 0x08)
#define SPI0_DATA      REG32(SPI0_BASE + 0x0C)
#define SPI_STAT_TXE   (1u << 2)
#define SPI_STAT_BUSY  (1u << 3)

/* ---- BGR / ADC (0x40002400) ---- */
#define ADC_BASE       0x40002400u
#define BGR_CR         REG32(ADC_BASE + 0x00)
#define ADC_CR0        REG32(ADC_BASE + 0x04)
#define ADC_CR1        REG32(ADC_BASE + 0x08)
#define ADC_RESULT     REG32(ADC_BASE + 0xA0)
#define ADC_IFR        REG32(ADC_BASE + 0xB0)
#define ADC_ICR        REG32(ADC_BASE + 0xB4)
#define ADC_SGLSTART   REG32(ADC_BASE + 0xC0)

/* ---- PCNT (0x40005400) ---- */
#define PCNT_BASE      0x40005400u
#define PCNT_RUN       REG32(PCNT_BASE + 0x00)
#define PCNT_CTRL      REG32(PCNT_BASE + 0x04)
#define PCNT_FLT       REG32(PCNT_BASE + 0x08)
#define PCNT_TOCR      REG32(PCNT_BASE + 0x0C)
#define PCNT_CMD       REG32(PCNT_BASE + 0x10)
#define PCNT_CNT       REG32(PCNT_BASE + 0x18)
#define PCNT_TOP       REG32(PCNT_BASE + 0x1C)
#define PCNT_BUF       REG32(PCNT_BASE + 0x20)
