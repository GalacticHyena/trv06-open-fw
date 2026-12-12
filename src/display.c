/*
 * 2-digit 7-segment LED display through an AiP1616 (TM1616 compatible) driver.
 * TM1616 expects LSB-first data; the SPI peripheral is MSB-first, so bytes are bit-reversed.
 * Segment bits: a=0 b=1 c=2 d=3 e=4 f=5 g=6 dp=7. Digits at grid addresses 0 and 2.
 * SPDX-License-Identifier: MIT
 */
#include "display.h"
#include "hal.h"
#include "board.h"

static uint8_t rev8(uint8_t b)
{
    b = (uint8_t)((b & 0xF0) >> 4 | (b & 0x0F) << 4);
    b = (uint8_t)((b & 0xCC) >> 2 | (b & 0x33) << 2);
    b = (uint8_t)((b & 0xAA) >> 1 | (b & 0x55) << 1);
    return b;
}

static void cmd(uint8_t c) { spi_cs(1); spi_tx(rev8(c)); spi_cs(0); }

static void cmd2(uint8_t c, uint8_t d) { spi_cs(1); spi_tx(rev8(c)); spi_tx(rev8(d)); spi_cs(0); }

static const uint8_t digits[10] = { 0x3F, 0x06, 0x5B, 0x4F, 0x66, 0x6D, 0x7D, 0x07, 0x7F, 0x6F };

uint8_t disp_glyph(char c)
{
    if (c >= '0' && c <= '9') return digits[c - '0'];
    switch (c) {
    case 'A': return 0x77; case 'b': return 0x7C; case 'C': return 0x39; case 'c': return 0x58;
    case 'd': return 0x5E; case 'E': return 0x79; case 'F': return 0x71; case 'H': return 0x76;
    case 'L': return 0x38; case 'n': return 0x54; case 'o': return 0x5C; case 'P': return 0x73;
    case 'r': return 0x50; case 't': return 0x78; case 'U': return 0x3E; case '-': return 0x40;
    case '_': return 0x08; default:  return 0x00;
    }
}

static uint8_t shown[3] = { 0xFF, 0xFF, 0xFF };
static uint8_t brightness = 3;

void disp_raw(const uint8_t seg[3])
{
    if (seg[0] == shown[0] && seg[1] == shown[1] && seg[2] == shown[2]) return;
    cmd(0x00);                 /* display mode */
    cmd(0x44);                 /* data write, fixed address */
    for (int i = 0; i < 3; i++) { cmd2((uint8_t)(0xC0 + 2 * i), seg[i]); shown[i] = seg[i]; }
    cmd2(0xC6, 0x00);
    cmd((uint8_t)(0x88 | brightness));   /* display on */
}

void disp_text(const char *t)
{
    uint8_t s[3] = { 0, 0, 0 };
    for (int i = 0; i < 3 && t[i]; i++) s[i] = disp_glyph(t[i]);
    disp_raw(s);
}

/* tenths of a degree -> whole degrees on 2 digits; the right decimal point marks "+0.5" */
void disp_temp(int tenths)
{
    if (tenths < 0) { disp_text("LO"); return; }
    if (tenths >= 995) { disp_text("HI"); return; }
    int half = (tenths + 2) / 5;          /* round to 0.5 degC */
    int whole = half / 2;
    uint8_t s[3] = { 0, 0, 0 };
    s[0] = whole >= 10 ? disp_glyph((char)('0' + whole / 10)) : 0;
    s[1] = disp_glyph((char)('0' + whole % 10));
    if (half & 1) s[1] |= 0x80;
    disp_raw(s);
}

void disp_number(int v)   /* 0..99 */
{
    char t[3] = "  ";
    if (v < 0) v = 0;
    if (v > 99) v = 99;
    t[1] = (char)('0' + v % 10);
    if (v >= 10) t[0] = (char)('0' + v / 10);
    disp_text(t);
}

void disp_off(void)
{
    cmd(0x80);
    shown[0] = shown[1] = shown[2] = 0xFF;
}

static int powered = 1;

void disp_power(int on)
{
    if (on == powered) return;
    if (on) {
        gpio_write(DISP_PWR_PORT, DISP_PWR_PIN, 0);      /* active low */
        delay_ms(3);
        shown[0] = shown[1] = shown[2] = 0xFF;          /* force a full rewrite */
    } else {
        cmd(0x80);                                      /* display off */
        gpio_write(DISP_PWR_PORT, DISP_PWR_PIN, 1);
    }
    powered = on;
}

int disp_powered(void) { return powered; }

void disp_init(void)
{
    gpio_output(DISP_PWR_PORT, DISP_PWR_PIN, 0);   /* active low */
    delay_ms(5);
    spi_init();
    disp_text("   ");
}
