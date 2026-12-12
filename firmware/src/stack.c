/*
 * stack.c - how deep the stack has been (high-water mark)
 *
 * `mark` is the highest address known to have been used. It only ever
 * moves up. stack_poll() walks a cursor down from 0xFF towards the mark, a
 * few bytes per call; the first byte it meets that is no longer STACK_FILL
 * becomes the new mark, and the walk starts again from the top.
 *
 * Interrupts may push onto the stack while this runs. That is harmless:
 * each byte is read once, and whichever value is seen, the mark stays a
 * true lower bound that the next pass corrects. Only the main loop writes
 * `mark` and `cursor`.
 *
 * What it cannot see: a byte that was used but happened to hold STACK_FILL
 * itself. If that is the topmost byte of the deepest excursion, the result
 * is short by that byte (and by further such bytes directly below it).
 *
 * SPDX-License-Identifier: MIT
 */
#include "stack.h"

#define STACK_TOP 0xFF /* last byte of internal RAM */

#ifdef __SDCC

#include "ch552.h"

/* First byte of the stack. The symbol comes from SDCC's start-up code,
 * which sets the stack pointer to one below it. */
extern __idata uint8_t _start__stack;
#define STACK_START   ((uint8_t)(&_start__stack))
#define IRAM(address) (*(__idata uint8_t *)(address))
#define SP_NOW        SP
#define SLOW          __idata

#else /* host-side tests supply the memory (tests/test_stack.c) */

extern uint8_t test_iram[256];
extern uint8_t test_stack_start;
extern uint8_t test_sp;
extern unsigned test_reads;
#define STACK_START   test_stack_start
#define IRAM(address) (*(test_reads++, &test_iram[(uint8_t)(address)]))
#define SP_NOW        test_sp
#define SLOW

#endif

static SLOW uint8_t mark;   /* highest address known to have been used */
static SLOW uint8_t cursor; /* next address to look at                 */

void stack_fill(void)
{
    /* The stack pointer points at the last byte in use (here: the second
     * byte of this call's return address), so filling starts one above. */
    uint8_t address = SP_NOW;

    mark = address;
    while (address != STACK_TOP) {
        address++;
        IRAM(address) = STACK_FILL;
    }
    cursor = STACK_TOP;
}

void stack_poll(void)
{
    uint8_t budget = STACK_SCAN_STEP;
    uint8_t now = SP_NOW;

    /* What is in use this instant is a floor, whatever the bytes hold. */
    if (now > mark) {
        mark = now;
    }
    while (budget != 0) {
        budget--;
        if (cursor <= mark) {
            cursor = STACK_TOP; /* this pass is done: start the next */
            return;
        }
        if (IRAM(cursor) != STACK_FILL) {
            mark = cursor;
            cursor = STACK_TOP;
            return;
        }
        cursor--;
    }
}

uint8_t stack_total(void)
{
    return (uint8_t)(STACK_TOP - STACK_START + 1);
}

uint8_t stack_used(void)
{
    if (mark < STACK_START) {
        return 0;
    }
    return (uint8_t)(mark - STACK_START + 1);
}

uint8_t stack_low(void)
{
    return (uint8_t)(stack_total() - stack_used()) < STACK_LOW_MARGIN;
}
