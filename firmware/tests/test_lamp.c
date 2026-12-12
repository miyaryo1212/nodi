/*
 * Host-side unit tests for the lamp state machine (src/lamp.c).
 *
 * SPDX-License-Identifier: MIT
 */
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#include "config.h"
#include "lamp.h"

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

static void ticks(uint32_t n)
{
    while (n--) {
        lamp_tick();
    }
}

static void seconds(uint32_t n)
{
    ticks(n * TICK_HZ);
}

static uint8_t flags(void)
{
    uint8_t report[FEATURE_REPORT_SIZE];

    lamp_get_feature(report);
    return report[FEAT_FLAGS];
}

/* sum of the three channels: 0 means dark */
static unsigned light(void)
{
    uint8_t grb[3];

    lamp_render(grb, 0);
    return (unsigned)grb[0] + grb[1] + grb[2];
}

static void test_power_up(void)
{
    uint8_t report[FEATURE_REPORT_SIZE];

    lamp_init();
    lamp_get_feature(report);
    CHECK(report[FEAT_STATE] == 0);
    CHECK(report[FEAT_SHOWN] == STATE_BOOT);
    CHECK(report[FEAT_FLAGS] == LAMP_FLAG_BOOT);
    CHECK(report[FEAT_BRIGHTNESS] == DEFAULT_BRIGHTNESS);
    CHECK(report[FEAT_TIMEOUT_L] == (DEFAULT_TIMEOUT_S & 0xFF));
    CHECK(report[FEAT_TIMEOUT_H] == (DEFAULT_TIMEOUT_S >> 8));
    CHECK(report[FEAT_PROTOCOL] == PROTOCOL_VERSION);
    /* a report read back must never carry the bootloader magic */
    CHECK(!(report[FEAT_PROTOCOL] == BOOTLOADER_MAGIC_6 &&
            report[FEAT_COMMAND] == BOOTLOADER_MAGIC_7));
    CHECK(lamp_shown_state() == STATE_BOOT);
    CHECK(light() > 0); /* the boot display is visible */
}

static void test_colors(void)
{
    uint8_t grb[3];

    lamp_init();
    lamp_set_brightness(255);

    lamp_host_write(STATE(MODE_SOLID, COLOR_OFF));
    lamp_render(grb, 0);
    CHECK(grb[0] == 0 && grb[1] == 0 && grb[2] == 0);

    lamp_host_write(STATE(MODE_SOLID, COLOR_GREEN));
    lamp_render(grb, 0);
    CHECK(grb[0] == 255 && grb[1] == 0 && grb[2] == 0); /* wire order G R B */

    lamp_host_write(STATE(MODE_SOLID, COLOR_BLUE));
    lamp_render(grb, 0);
    CHECK(grb[0] == 0 && grb[1] == 0 && grb[2] == 255);

    lamp_host_write(STATE(MODE_SOLID, COLOR_YELLOW));
    lamp_render(grb, 0);
    CHECK(grb[0] > 0 && grb[1] == 255 && grb[2] == 0);

    lamp_host_write(STATE(MODE_SOLID, COLOR_RED));
    lamp_render(grb, 0);
    CHECK(grb[0] == 0 && grb[1] == 255 && grb[2] == 0);

    /* every colour index is safe to show; the free ones are dark */
    for (uint8_t color = 9; color < 16; color++) {
        lamp_host_write(STATE(MODE_SOLID, color));
        CHECK(light() == 0);
    }
    /* unknown modes are shown as solid */
    for (uint8_t mode = MODE_COUNT; mode < 16; mode++) {
        lamp_host_write(STATE(mode, COLOR_RED));
        for (int i = 0; i < 600; i++) {
            lamp_render(grb, 0);
            CHECK(grb[1] == 255);
            lamp_tick();
        }
    }
}

static void test_brightness(void)
{
    uint8_t grb[3];

    lamp_init();
    lamp_host_write(STATE(MODE_SOLID, COLOR_WHITE));

    lamp_set_brightness(0);
    CHECK(light() == 0);

    lamp_set_brightness(DEFAULT_BRIGHTNESS);
    lamp_render(grb, 0);
    CHECK(grb[0] == DEFAULT_BRIGHTNESS && grb[1] == DEFAULT_BRIGHTNESS &&
          grb[2] == DEFAULT_BRIGHTNESS);

    /* brightness is monotonic */
    unsigned previous = 0;
    for (int b = 0; b < 256; b++) {
        lamp_set_brightness((uint8_t)b);
        CHECK(light() >= previous);
        previous = light();
    }
    CHECK(previous == 3 * 255);
}

static void test_timeout(void)
{
    lamp_init();
    lamp_host_write(STATE(MODE_SOLID, COLOR_GREEN));
    CHECK(flags() == 0);

    ticks(DEFAULT_TIMEOUT_S * TICK_HZ - 1);
    CHECK(flags() == 0);
    CHECK(lamp_shown_state() == STATE(MODE_SOLID, COLOR_GREEN));
    ticks(1);
    CHECK(flags() == LAMP_FLAG_STALE);
    CHECK(lamp_shown_state() == STATE_UNKNOWN);

    /* stays unknown for as long as nobody writes */
    seconds(3600);
    CHECK(lamp_shown_state() == STATE_UNKNOWN);

    /* the next write brings it back */
    lamp_host_write(STATE(MODE_SOLID, COLOR_RED));
    CHECK(flags() == 0);
    CHECK(lamp_shown_state() == STATE(MODE_SOLID, COLOR_RED));
}

static void test_regular_writes_never_time_out(void)
{
    lamp_init();
    for (int i = 0; i < 1000; i++) {
        lamp_host_write(STATE(MODE_SOLID, COLOR_GREEN));
        seconds(DEFAULT_TIMEOUT_S - 1);
        CHECK(flags() == 0);
    }
}

static void test_boot_times_out_too(void)
{
    lamp_init();
    seconds(DEFAULT_TIMEOUT_S - 1);
    CHECK(lamp_shown_state() == STATE_BOOT);
    seconds(1);
    CHECK(lamp_shown_state() == STATE_UNKNOWN);
    CHECK(flags() == (LAMP_FLAG_BOOT | LAMP_FLAG_STALE));
}

static void test_timeout_setting(void)
{
    uint8_t report[FEATURE_REPORT_SIZE];

    lamp_init();
    lamp_host_write(STATE(MODE_SOLID, COLOR_GREEN));

    /* 0 = never */
    lamp_set_timeout(0);
    seconds(70000); /* more than 16 bits of seconds: the counter saturates */
    CHECK(flags() == 0);

    /* a timeout that is already over applies at once ... */
    lamp_set_timeout(300);
    CHECK(flags() == LAMP_FLAG_STALE);
    /* ... and switching it off again trusts the host's last word */
    lamp_set_timeout(0);
    CHECK(flags() == 0);

    lamp_set_timeout(0x1234);
    lamp_get_feature(report);
    CHECK(report[FEAT_TIMEOUT_L] == 0x34 && report[FEAT_TIMEOUT_H] == 0x12);

    lamp_host_write(STATE(MODE_SOLID, COLOR_GREEN));
    lamp_set_timeout(5);
    seconds(4);
    CHECK(flags() == 0);
    seconds(1);
    CHECK(flags() == LAMP_FLAG_STALE);
    lamp_set_timeout(10); /* longer than the silence so far */
    CHECK(flags() == 0);
    seconds(5);
    CHECK(flags() == LAMP_FLAG_STALE);
}

static void test_link_reset(void)
{
    uint8_t report[FEATURE_REPORT_SIZE];

    lamp_init();
    lamp_set_brightness(200);
    lamp_set_timeout(30);
    lamp_host_write(STATE(MODE_SOLID, COLOR_RED));
    seconds(40);
    CHECK(flags() == LAMP_FLAG_STALE);

    lamp_link_reset();
    lamp_get_feature(report);
    CHECK(report[FEAT_STATE] == 0);
    CHECK(report[FEAT_FLAGS] == LAMP_FLAG_BOOT);
    CHECK(report[FEAT_SHOWN] == STATE_BOOT);
    CHECK(report[FEAT_BRIGHTNESS] == 200); /* settings survive */
    CHECK(report[FEAT_TIMEOUT_L] == 30);
    seconds(29);
    CHECK(lamp_shown_state() == STATE_BOOT); /* and the clock restarted */
}

static void test_blink(void)
{
    lamp_init();
    lamp_host_write(STATE(MODE_BLINK, COLOR_RED));
    for (int cycle = 0; cycle < 3; cycle++) {
        for (int i = 0; i < BLINK_PERIOD / 2; i++) {
            CHECK(light() > 0);
            lamp_tick();
        }
        for (int i = 0; i < BLINK_PERIOD / 2; i++) {
            CHECK(light() == 0);
            lamp_tick();
        }
    }

    lamp_host_write(STATE(MODE_BLINK_FAST, COLOR_RED));
    int on = 0;
    for (int i = 0; i < BLINK_FAST_PERIOD * 10; i++) {
        on += light() > 0;
        lamp_tick();
    }
    CHECK(on == BLINK_FAST_PERIOD * 5);
}

static void test_rewrite_does_not_restart_animation(void)
{
    lamp_init();
    lamp_host_write(STATE(MODE_BLINK, COLOR_RED));
    ticks(BLINK_PERIOD / 2 + 10); /* in the dark half */
    CHECK(light() == 0);
    lamp_host_write(STATE(MODE_BLINK, COLOR_RED));
    CHECK(light() == 0); /* still there */
    lamp_host_write(STATE(MODE_BLINK, COLOR_GREEN));
    CHECK(light() > 0); /* a different state starts from the beginning */
}

static void test_breathe(void)
{
    uint8_t grb[3];
    unsigned low = 255;
    unsigned high = 0;
    int direction_changes = 0;
    int rising = 1;
    unsigned previous = 0;

    lamp_init();
    lamp_set_brightness(255);
    lamp_host_write(STATE(MODE_BREATHE, COLOR_GREEN));
    for (int i = 0; i < BREATHE_PERIOD; i++) {
        lamp_render(grb, 0);
        if (grb[0] < low) {
            low = grb[0];
        }
        if (grb[0] > high) {
            high = grb[0];
        }
        if (i > 0 && grb[0] != previous) {
            int now_rising = grb[0] > previous;
            if (now_rising != rising) {
                direction_changes++;
                rising = now_rising;
            }
        }
        previous = grb[0];
        lamp_tick();
    }
    CHECK(low > 0);      /* never fully dark */
    CHECK(low < 16);
    CHECK(high >= 250);  /* reaches (nearly) full */
    CHECK(direction_changes == 1); /* one smooth up and down */

    /* at the default brightness too, a breath never goes fully dark:
     * the boot display must not look like "off" */
    lamp_set_brightness(DEFAULT_BRIGHTNESS);
    for (int i = 0; i < BREATHE_PERIOD; i++) {
        CHECK(light() > 0);
        lamp_tick();
    }
    lamp_set_brightness(1);
    for (int i = 0; i < BREATHE_PERIOD; i++) {
        CHECK(light() > 0);
        lamp_tick();
    }
    lamp_set_brightness(0); /* but brightness 0 means dark */
    CHECK(light() == 0);
    lamp_set_brightness(255);

    /* and it repeats exactly */
    lamp_render(grb, 0);
    unsigned first = grb[0];
    ticks(BREATHE_PERIOD);
    lamp_render(grb, 0);
    CHECK(grb[0] == first);
}

static void test_suspend(void)
{
    uint8_t grb[3];

    lamp_init();
    lamp_host_write(STATE(MODE_SOLID, COLOR_GREEN));
    lamp_render(grb, 1);
    CHECK(grb[0] == 0 && grb[1] == 0 && grb[2] == 0);
    lamp_render(grb, 0);
    CHECK(grb[0] > 0);
}

static void test_unknown_and_boot_are_distinct(void)
{
    /* The whole point: a hung host must not look like a healthy one, and
     * neither special display may be mistaken for a normal status colour. */
    CHECK(STATE_UNKNOWN != STATE_BOOT);
    CHECK((STATE_UNKNOWN & 0x0F) != COLOR_OFF);
    CHECK((STATE_UNKNOWN & 0x0F) != COLOR_GREEN);
    CHECK((STATE_BOOT & 0x0F) != COLOR_GREEN);
}

int main(void)
{
    test_power_up();
    test_colors();
    test_brightness();
    test_timeout();
    test_regular_writes_never_time_out();
    test_boot_times_out_too();
    test_timeout_setting();
    test_link_reset();
    test_blink();
    test_rewrite_does_not_restart_animation();
    test_breathe();
    test_suspend();
    test_unknown_and_boot_are_distinct();

    printf("test_lamp: %d checks, %d failed\n", checks, failures);
    return failures ? 1 : 0;
}
