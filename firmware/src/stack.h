/*
 * stack.h - how deep the stack has been (high-water mark)
 *
 * The 8051 stack grows upwards from the end of the variables to the top of
 * internal RAM (0xFF), and nothing stops it there: past 0xFF it wraps to
 * address 0 and runs over the registers. This module makes the margin
 * visible: the unused part is filled with a known value at start-up, and
 * the main loop looks for the highest byte that no longer holds it.
 *
 * SPDX-License-Identifier: MIT
 */
#ifndef STACK_H
#define STACK_H

#include <stdint.h>

#define STACK_FILL       0xA5 /* what unused stack holds                  */
#define STACK_SCAN_STEP  16   /* bytes looked at per stack_poll()         */
#define STACK_LOW_MARGIN 16   /* fewer free bytes than this is "low"      */

/* Fill the unused stack (everything above the stack pointer) with
 * STACK_FILL. Call once, first thing in main(), with interrupts off. */
void stack_fill(void);

/* Look at the next few bytes. Call regularly from the main loop; a whole
 * pass over the stack takes total / STACK_SCAN_STEP calls. */
void stack_poll(void);

/* Bytes of stack that have been in use at some point since stack_fill(). */
uint8_t stack_used(void);

/* Bytes of stack there are: from the first byte after the variables to
 * 0xFF. */
uint8_t stack_total(void);

/* Non-zero when fewer than STACK_LOW_MARGIN bytes have never been used. */
uint8_t stack_low(void);

#endif /* STACK_H */
