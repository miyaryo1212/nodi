/*
 * ws2812.c - bit-banged WS2812B driver for the CH552 at Fsys = 16 MHz
 *
 * WS2812B-2020 timing (datasheet): a bit is a high pulse followed by a low
 * time; the length of the high pulse is the value.
 *
 *     0 bit: high 220..380 ns, low 580..1000 ns
 *     1 bit: high 580..1000 ns, low 580..1000 ns
 *     bit period >= 1.25 us, latch after >= 280 us low
 *
 * One clock at 16 MHz is 62.5 ns. On the CH552 a one-byte instruction takes
 * one clock and the two-byte bit instructions used here (SETB, CLR,
 * MOV bit,C) take two; a taken DJNZ takes a few more (4 to 6). The pin
 * changes at the end of each bit instruction, so:
 *
 *     0 bit high = 3 NOP + MOV bit,C           =  5 clocks = 312 ns
 *     1 bit high = that + 4 NOP + CLR          = 11 clocks = 688 ns
 *     1 bit low  = 2 NOP + DJNZ + RLC + SETB   = 9..11 clocks = 562..688 ns
 *     0 bit low  = 6 clocks more than that     = 15..17 clocks = 0.94..1.06 us
 *
 * The high times are the ones the LED measures, and they are made only of
 * NOPs and bit instructions. The uncertain DJNZ time only stretches the low
 * time, where the LED tolerates anything well short of the 280 us latch.
 *
 * Not yet verified on hardware or with a logic analyser.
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

void ws2812_init(void)
{
    LED_PIN = 0;
    P1_MOD_OC &= (uint8_t)~LED_PORT_MASK; /* push-pull ...  */
    P1_DIR_PU |= LED_PORT_MASK;           /* ... output     */
}

/* The byte arrives in DPL (SDCC mcs51 calling convention). */
static void send_byte(uint8_t value) __naked
{
    (void)value;
    __asm
        mov   a, dpl
        mov   r7, #8
    00001$:
        rlc   a                 ; 1  next bit into carry, MSB first
        setb  _LED_PIN          ; 2  rising edge
        nop                     ; 1
        nop                     ; 1
        nop                     ; 1
        mov   _LED_PIN, c       ; 2  a 0 bit falls here
        nop                     ; 1
        nop                     ; 1
        nop                     ; 1
        nop                     ; 1
        clr   _LED_PIN          ; 2  a 1 bit falls here
        nop                     ; 1
        nop                     ; 1
        djnz  r7, 00001$        ; 2, more when taken
        ret
    __endasm;
}

void ws2812_send(const uint8_t *grb)
{
    uint8_t g = grb[0];
    uint8_t r = grb[1];
    uint8_t b = grb[2];
    __bit was_enabled = EA;

    EA = 0;
    send_byte(g);
    send_byte(r);
    send_byte(b);
    EA = was_enabled;
}
