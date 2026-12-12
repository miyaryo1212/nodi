/*
 * Host-side test of the stack high-water mark (src/stack.c).
 *
 * The test supplies the 256 bytes of internal RAM, the address where the
 * stack begins and the stack pointer, and then plays the firmware: it
 * "pushes" by writing bytes and moving the stack pointer, and checks what
 * stack_used() makes of it.
 *
 * SPDX-License-Identifier: MIT
 */
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "stack.h"

uint8_t test_iram[256];
uint8_t test_stack_start;
uint8_t test_sp;
unsigned test_reads;

static int failures;
static int checks;

#define CHECK(cond)                                                      \
    do {                                                                 \
        checks++;                                                        \
        if (!(cond)) {                                                   \
            failures++;                                                  \
            printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond);       \
        }                                                                \
    } while (0)

/* The start-up: variables end below `start`, main() is entered with an
 * empty stack and calls stack_fill(), which costs two bytes of return
 * address while it runs. Memory starts out as garbage. */
static void boot(uint8_t start)
{
    for (int i = 0; i < 256; i++) {
        test_iram[i] = (uint8_t)(i * 37 + 11);
    }
    test_stack_start = start;
    test_sp = (uint8_t)(start - 1);     /* empty                          */
    test_iram[++test_sp] = 0x12;        /* lcall stack_fill: return addr  */
    test_iram[++test_sp] = 0x34;
    stack_fill();
    test_sp = (uint8_t)(start - 1);     /* ret                            */
}

/* Enough polls for a whole pass from the top, and then some. */
static void settle(void)
{
    for (int i = 0; i < 2 * (256 / STACK_SCAN_STEP + 2); i++) {
        stack_poll();
    }
}

/* Use the stack up to `depth` bytes, with these values, and come back. */
static void excursion(unsigned depth, uint8_t value)
{
    for (unsigned i = 0; i < depth; i++) {
        test_iram[test_stack_start + i] = value;
    }
}

static void test_fill(void)
{
    for (int start = 0x08; start <= 0xFD; start++) {
        boot((uint8_t)start);
        /* everything below the stack is untouched */
        for (int i = 0; i < start; i++) {
            CHECK(test_iram[i] == (uint8_t)(i * 37 + 11));
        }
        /* the two bytes in use during the call are left alone ... */
        CHECK(test_iram[start] == 0x12 && test_iram[start + 1] == 0x34);
        /* ... and everything above them, up to and including 0xFF, is filled */
        for (int i = start + 2; i <= 0xFF; i++) {
            CHECK(test_iram[i] == STACK_FILL);
        }
        CHECK(stack_total() == 256 - start);
        /* the call itself already used two bytes */
        CHECK(stack_used() == 2);
        settle();
        CHECK(stack_used() == 2);
    }
    /* a stack pointer already at the top: nothing to fill, nothing breaks */
    boot(0xFE);
    CHECK(stack_total() == 2 && stack_used() == 2);
    settle();
    CHECK(stack_used() == 2);
}

static void test_counts_the_deepest_use(void)
{
    boot(0x76);
    CHECK(stack_total() == 138);

    /* a call chain 40 bytes deep, long over by the time we look */
    excursion(40, 0x00);
    settle();
    CHECK(stack_used() == 40);

    /* shallower use afterwards does not lower it */
    excursion(10, 0x77);
    settle();
    CHECK(stack_used() == 40);

    /* deeper use raises it, byte by byte */
    for (unsigned depth = 41; depth <= 138; depth++) {
        excursion(depth, (uint8_t)depth);
        settle();
        CHECK(stack_used() == depth);
        CHECK(stack_low() == (138 - depth < STACK_LOW_MARGIN));
    }
    /* full: nothing more to learn, and polling stays harmless */
    CHECK(stack_used() == stack_total());
    settle();
    CHECK(stack_used() == 138);
}

static void test_low_flag(void)
{
    boot(0x76);
    CHECK(!stack_low());
    excursion(138 - STACK_LOW_MARGIN, 0);     /* exactly the margin left */
    settle();
    CHECK(stack_used() == 138 - STACK_LOW_MARGIN);
    CHECK(!stack_low());
    excursion(138 - STACK_LOW_MARGIN + 1, 0); /* one byte into the margin */
    settle();
    CHECK(stack_low());
    /* a stack too small to have a margin is low from the start */
    boot(0xF8);
    CHECK(stack_total() == 8);
    CHECK(stack_low());
}

static void test_work_per_call_is_bounded(void)
{
    boot(0x76);
    excursion(30, 0);

    /* one call looks at no more than STACK_SCAN_STEP bytes ... */
    for (int i = 0; i < 100; i++) {
        test_reads = 0;
        stack_poll();
        CHECK(test_reads <= STACK_SCAN_STEP);
    }
    CHECK(stack_used() == 30);

    /* ... so a change far from the top is not seen at once, but within
     * one pass */
    boot(0x76);
    excursion(30, 0);
    stack_poll();
    CHECK(stack_used() == 2);
    int calls = 1;
    while (stack_used() != 30 && calls < 1000) {
        stack_poll();
        calls++;
    }
    CHECK(stack_used() == 30);
    CHECK(calls <= 138 / STACK_SCAN_STEP + 2);

    /* once settled, a pass keeps costing the same: the scan never goes
     * below the mark */
    unsigned total_reads = 0;
    test_reads = 0;
    for (int i = 0; i < 100; i++) {
        stack_poll();
    }
    total_reads = test_reads;
    CHECK(total_reads <= 100 * STACK_SCAN_STEP);
    for (int i = 0x76; i < 0x76 + 30; i++) {
        test_iram[i] = 0xEE; /* in use below the mark: irrelevant */
    }
    settle();
    CHECK(stack_used() == 30);
}

static void test_current_stack_pointer_is_a_floor(void)
{
    /* Bytes in use right now count even when they happen to hold the fill
     * value (which the scan cannot tell from unused). */
    boot(0x76);
    for (int i = 0; i < 25; i++) {
        test_iram[0x76 + i] = STACK_FILL;
    }
    test_sp = 0x76 + 25 - 1; /* 25 bytes deep while polling */
    stack_poll();
    CHECK(stack_used() == 25);
    test_sp = 0x75;
    settle();
    CHECK(stack_used() == 25);
}

static void test_fill_valued_bytes_are_the_known_blind_spot(void)
{
    /* An excursion that is over, whose topmost byte held the fill value:
     * reported one short. Documented in stack.c; this pins it down. */
    boot(0x76);
    excursion(20, 0x00);
    test_iram[0x76 + 19] = STACK_FILL;
    settle();
    CHECK(stack_used() == 19);
    /* a fill-valued byte below the top of the excursion changes nothing */
    boot(0x76);
    excursion(20, 0x00);
    test_iram[0x76 + 7] = STACK_FILL;
    settle();
    CHECK(stack_used() == 20);
}

/* Interrupts push and pop at any moment, also between two reads of one
 * stack_poll(). Modelled by changing memory between polls: whatever
 * happens, the mark never passes the true maximum, never goes down, and
 * catches up once things are quiet. */
static void test_with_interrupts(void)
{
    srand(12345);
    for (int round = 0; round < 200; round++) {
        unsigned deepest = 2;
        uint8_t previous;

        boot(0x76);
        previous = stack_used();
        for (int step = 0; step < 300; step++) {
            if (rand() % 3 == 0) {
                unsigned depth = 1 + (unsigned)(rand() % 120);
                uint8_t value;

                do {
                    value = (uint8_t)rand();
                } while (value == STACK_FILL);
                excursion(depth, value);
                if (depth > deepest) {
                    deepest = depth;
                }
            }
            /* the main loop itself is somewhere on the stack while polling */
            test_sp = (uint8_t)(0x75 + rand() % 6);
            if (test_sp >= 0x76 && (unsigned)(test_sp - 0x76 + 1) > deepest) {
                deepest = (unsigned)(test_sp - 0x76 + 1);
            }
            stack_poll();
            CHECK(stack_used() <= deepest);
            CHECK(stack_used() >= previous);
            previous = stack_used();
        }
        settle();
        CHECK(stack_used() == deepest);
    }
}

int main(void)
{
    test_fill();
    test_counts_the_deepest_use();
    test_low_flag();
    test_work_per_call_is_bounded();
    test_current_stack_pointer_is_a_floor();
    test_fill_valued_bytes_are_the_known_blind_spot();
    test_with_interrupts();

    printf("test_stack: %d checks, %d failed\n", checks, failures);
    return failures ? 1 : 0;
}
