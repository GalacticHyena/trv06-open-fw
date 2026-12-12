/*
 * AVATTO TRV06 (Tuya TS0601 _TZE200_hvaxb2tc) board definitions, HC32L130F8UA MCU.
 * Pin map established by measurement on real hardware.
 * SPDX-License-Identifier: MIT
 */
#pragma once
#include "hc32l130.h"

#define CORE_HZ          4000000u

/* Zigbee module (Tuya ZT5) link: LPUART0, 9600 8N1 */
#define ZB_TX_PORT  PORT_B
#define ZB_TX_PIN   0      /* PB00, SEL 3 = LPUART0_TXD */
#define ZB_RX_PORT  PORT_B
#define ZB_RX_PIN   11     /* PB11, SEL 3 = LPUART0_RXD */

#define ZB_EN_PORT  PORT_A
#define ZB_EN_PIN   7      /* PA07, LOW = Zigbee module enabled/awake (active low) */

/* Valve motor H-bridge */
#define MOT_A_PORT  PORT_A
#define MOT_A_PIN   8      /* PA08 */
#define MOT_B_PORT  PORT_A
#define MOT_B_PIN   9      /* PA09 */

/* Analog inputs (ADC channel = AINx) */
#define ADC_CH_BATT_REF  2   /* PA02 */
#define ADC_CH_NTC       4   /* PA04, 10k NTC (B3950) divider, R25 == divider resistor */
#define NTC_PWR_PORT     PORT_B
#define NTC_PWR_PIN      4   /* PB04, HIGH = NTC divider powered (only while measuring) */
#define ADC_CH_MOTOR     5   /* PA05, motor current shunt */

/* LED display driver AiP1616 (TM1616 compatible) on SPI0 */
#define DISP_DIO_PORT PORT_A
#define DISP_DIO_PIN  12   /* PA12, SEL 6 = SPI0_MOSI */
#define DISP_CLK_PORT PORT_B
#define DISP_CLK_PIN  3    /* PB03, SEL 1 = SPI0_SCK */
#define DISP_STB_PORT PORT_A
#define DISP_STB_PIN  15   /* PA15, SEL 1 = SPI0_CS */

#define DISP_PWR_PORT PORT_A
#define DISP_PWR_PIN  11   /* PA11, LOW = display driver/LED supply on (active low) */

/* Button (input with pull-up, active low) */
#define BTN1_PORT PORT_A
#define BTN1_PIN  10     /* PA10 */

/* Zigbee module -> MCU wake request (input, active low). MCU -> module "awake" is ZB_EN (PA07). */
#define ZB_WAKE_PORT PORT_B
#define ZB_WAKE_PIN  1   /* PB01 */

/* Rotary knob (quadrature) on PCNT */
#define KNOB_S0_PORT PORT_B
#define KNOB_S0_PIN  5     /* PB05, SEL 6 = PCNT_S0 */
#define KNOB_S1_PORT PORT_B
#define KNOB_S1_PIN  7     /* PB07, SEL 7 = PCNT_S1 */
