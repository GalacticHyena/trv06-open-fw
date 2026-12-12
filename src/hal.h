/* SPDX-License-Identifier: MIT */
#pragma once
#include <stdint.h>

void clock_init(void);
uint32_t millis(void);
void delay_ms(uint32_t ms);

void gpio_output(int port, int pin, int level);
void gpio_write(int port, int pin, int level);
void gpio_analog(int port, int pin);
void gpio_func(int port, int pin, int sel, int input);
void gpio_input_pullup(int port, int pin);
int  gpio_read(int port, int pin);

void uart_init(void);
int  uart_getc(void);
void uart_write(const uint8_t *d, int n);

void adc_init(void);
uint16_t adc_read(int ch);
void adc_power(int on);
uint32_t adc_read_vcc_mv(void);

void spi_init(void);
void spi_cs(int active);
void spi_tx(uint8_t b);

#define WAKE_TIMER  1u
#define WAKE_BUTTON 2u
#define WAKE_ZIGBEE 4u
#define WAKE_KNOB   8u
extern volatile uint32_t wake_flags;
void lowpower_init(void);
void deep_sleep(void);
