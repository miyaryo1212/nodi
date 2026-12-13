/*
 * ws2812.c - one WS2812-type LED on a GPIO pin, CH552 at Fsys = 16 MHz
 *
 * A bit is a high pulse followed by a low time; the length of the high
 * pulse is the value. The LED on the board (XL-2020RGBC-WS2812B) wants:
 *
 *     0 bit: high at most 470 ns (typically 250 ns)
 *     1 bit: high 580 ns .. 1 us  (typically 850 ns)
 *     bit period at least 1.2 us; 80 us of low latches the 24 bits
 *
 * All 24 bits are sent by one straight run of code: no loop, no call and
 * no return between the first rising edge and the last falling edge, so
 * every bit, including the first and last bit of each byte, takes exactly
 * the same number of clocks. The three bytes are first spread over 24 bit
 * variables, and each bit is then fetched by its own address:
 *
 *     mov  c, bit       2 clocks
 *     setb LED          2    rising edge at the end of this instruction
 *     3 x nop           3
 *     mov  LED, c       2    falling edge of a 0 bit
 *     5 x nop           5
 *     clr  LED          2    falling edge of a 1 bit
 *     6 x nop           6
 *                      --
 *                      22 clocks = 1375 ns at 16 MHz (62.5 ns per clock)
 *
 *     0 bit: high  5 clocks = 312.5 ns, low 17 clocks = 1062.5 ns
 *     1 bit: high 12 clocks = 750 ns,   low 10 clocks =  625 ns
 *
 * The clock counts assume what the CH552 datasheet says of its core (one
 * clock per instruction byte for instructions that do not branch); there
 * are only NOPs and two-byte bit instructions here. tools/ws2812_timing.py
 * recomputes these numbers from the assembler listing of every build and
 * fails if they leave the LED's limits; docs/hardware.md has the table.
 *
 * Not yet measured on hardware.
 *
 * SPDX-License-Identifier: MIT
 */
#include "ws2812.h"
#include "ch552.h"
#include "config.h"

#ifndef F_CPU
#error "F_CPU is not defined"
#elif F_CPU != 16000000
#error "the WS2812 timing below is written for F_CPU = 16000000"
#endif

__sbit __at(LED_PIN_ADDR) LED_PIN;

/* The 24 bits being sent, each a bit variable with an address of its own
 * (SDCC keeps them in the bit-addressable bytes from 0x20 on). ws_b23 goes
 * out first: G7..G0, R7..R0, B7..B0. */
static __bit ws_b23, ws_b22, ws_b21, ws_b20, ws_b19, ws_b18, ws_b17, ws_b16;
static __bit ws_b15, ws_b14, ws_b13, ws_b12, ws_b11, ws_b10, ws_b9, ws_b8;
static __bit ws_b7, ws_b6, ws_b5, ws_b4, ws_b3, ws_b2, ws_b1, ws_b0;

void ws2812_init(void)
{
    LED_PIN = 0;
    P1_MOD_OC &= (uint8_t)~LED_PORT_MASK; /* push-pull ...  */
    P1_DIR_PU |= LED_PORT_MASK;           /* ... output     */
}

/* One bit: 22 clocks. Written as one string per bit because the
 * assembler's own macros do not work inside a C function. */
#define WS_BIT(bit)                                                       \
    __asm__("mov c, _" #bit "\n"         /* 2                         */ \
            "setb _LED_PIN\n"            /* 2  rising edge            */ \
            "nop\n nop\n nop\n"          /* 3                         */ \
            "mov _LED_PIN, c\n"          /* 2  a 0 bit falls here     */ \
            "nop\n nop\n nop\n nop\n nop\n" /* 5                      */ \
            "clr _LED_PIN\n"             /* 2  a 1 bit falls here     */ \
            "nop\n nop\n nop\n nop\n nop\n nop") /* 6                 */

/* Sends ws_b23 .. ws_b0. The two labels are for tools/ws2812_timing.py. */
static void send_frame(void) __naked
{
    __asm__("ws2812_frame_start:");
    WS_BIT(ws_b23); WS_BIT(ws_b22); WS_BIT(ws_b21); WS_BIT(ws_b20);
    WS_BIT(ws_b19); WS_BIT(ws_b18); WS_BIT(ws_b17); WS_BIT(ws_b16);
    WS_BIT(ws_b15); WS_BIT(ws_b14); WS_BIT(ws_b13); WS_BIT(ws_b12);
    WS_BIT(ws_b11); WS_BIT(ws_b10); WS_BIT(ws_b9);  WS_BIT(ws_b8);
    WS_BIT(ws_b7);  WS_BIT(ws_b6);  WS_BIT(ws_b5);  WS_BIT(ws_b4);
    WS_BIT(ws_b3);  WS_BIT(ws_b2);  WS_BIT(ws_b1);  WS_BIT(ws_b0);
    __asm__("ws2812_frame_end:\n ret");
}

void ws2812_send(const uint8_t *grb)
{
    uint8_t value;
    __bit was_enabled = EA;

    /* Spread the three bytes over the 24 bits first, so that nothing but
     * the bits themselves happens between the edges. */
    value = grb[0];
    ws_b23 = value & 0x80; ws_b22 = value & 0x40;
    ws_b21 = value & 0x20; ws_b20 = value & 0x10;
    ws_b19 = value & 0x08; ws_b18 = value & 0x04;
    ws_b17 = value & 0x02; ws_b16 = value & 0x01;
    value = grb[1];
    ws_b15 = value & 0x80; ws_b14 = value & 0x40;
    ws_b13 = value & 0x20; ws_b12 = value & 0x10;
    ws_b11 = value & 0x08; ws_b10 = value & 0x04;
    ws_b9 = value & 0x02;  ws_b8 = value & 0x01;
    value = grb[2];
    ws_b7 = value & 0x80; ws_b6 = value & 0x40;
    ws_b5 = value & 0x20; ws_b4 = value & 0x10;
    ws_b3 = value & 0x08; ws_b2 = value & 0x04;
    ws_b1 = value & 0x02; ws_b0 = value & 0x01;

    EA = 0;
    send_frame();
    EA = was_enabled;
}
