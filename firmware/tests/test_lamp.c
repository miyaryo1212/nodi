/*
 * Host-side unit tests for the lamp state machine (src/lamp.c).
 *
 * The tests read the pattern table from config.h, so adding rows there
 * does not break them. They do insist on a few things about the table:
 * rows 0..4 are the basic colours, and STATE_BOOT / STATE_UNKNOWN exist
 * and cannot be mistaken for "off" or "ok".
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

/* the table, as the tests see it */
struct row {
    uint8_t number;
    const char *name;
    uint8_t r, g, b;
    uint8_t mode;
};
#define PATTERN_AS_TEST_ROW(number, name, color, mode) \
    { number, #name, COLOR_##color, MODE_##mode },
static const struct row table[] = { PATTERN_TABLE(PATTERN_AS_TEST_ROW) };
#define ROWS (sizeof(table) / sizeof(table[0]))

static const struct row *row_of(uint8_t number)
{
    for (size_t i = 0; i < ROWS; i++) {
        if (table[i].number == number) {
            return &table[i];
        }
    }
    return NULL;
}

/* first row with this mode and some light in it, or NULL */
static const struct row *row_with_mode(uint8_t mode)
{
    for (size_t i = 0; i < ROWS; i++) {
        if (table[i].mode == mode && (table[i].r | table[i].g | table[i].b)) {
            return &table[i];
        }
    }
    return NULL;
}

/* a number that has no row */
static uint8_t undefined_number(void)
{
    for (int n = 0xFD; n > 0; n--) {
        if (!row_of((uint8_t)n)) {
            return (uint8_t)n;
        }
    }
    return 0;
}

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

static void test_table(void)
{
    /* every number at most once */
    for (size_t i = 0; i < ROWS; i++) {
        for (size_t j = i + 1; j < ROWS; j++) {
            CHECK(table[i].number != table[j].number);
            CHECK(strcmp(table[i].name, table[j].name) != 0);
        }
    }

    /* 0..4: off, green, blue, yellow, red, all steady */
    for (uint8_t n = 0; n <= 4; n++) {
        CHECK(row_of(n) != NULL);
        if (row_of(n)) {
            CHECK(row_of(n)->mode == MODE_SOLID);
        }
    }
    const struct row *row = row_of(0);
    CHECK(row && row->r == 0 && row->g == 0 && row->b == 0);
    row = row_of(1);
    CHECK(row && row->r == 0 && row->g == 255 && row->b == 0);
    row = row_of(2);
    CHECK(row && row->r == 0 && row->g == 0 && row->b == 255);
    row = row_of(3);
    CHECK(row && row->r == 255 && row->g > 0 && row->b == 0);
    row = row_of(4);
    CHECK(row && row->r == 255 && row->g == 0 && row->b == 0);

    /* The whole point: a hung host must not look like a healthy one, and
     * neither of the lamp's own patterns may be mistaken for a normal one. */
    const struct row *boot = row_of(STATE_BOOT);
    const struct row *unknown = row_of(STATE_UNKNOWN);
    CHECK(boot != NULL);
    CHECK(unknown != NULL);
    CHECK(STATE_BOOT != STATE_UNKNOWN);
    CHECK(STATE_BOOT == 0xFE && STATE_UNKNOWN == 0xFF); /* docs/protocol.md */
    if (boot && unknown) {
        CHECK(boot->r | boot->g | boot->b);
        CHECK(unknown->r | unknown->g | unknown->b);
        for (size_t i = 0; i < ROWS; i++) {
            const struct row *other = &table[i];

            if (other != unknown) {
                CHECK(!(other->r == unknown->r && other->g == unknown->g &&
                        other->b == unknown->b && other->mode == unknown->mode));
            }
            if (other != boot) {
                CHECK(!(other->r == boot->r && other->g == boot->g &&
                        other->b == boot->b && other->mode == boot->mode));
            }
        }
    }
    CHECK(undefined_number() != 0); /* the tests below need a free number */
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
    CHECK(PROTOCOL_VERSION == 2);
    /* a report read back must never carry the bootloader magic */
    CHECK(!(report[FEAT_PROTOCOL] == BOOTLOADER_MAGIC_6 &&
            report[FEAT_COMMAND] == BOOTLOADER_MAGIC_7));
    CHECK(lamp_shown_state() == STATE_BOOT);
    CHECK(light() > 0); /* the boot display is visible */
}

/* Every row shows its own colour, in its own rhythm. */
static void test_every_row(void)
{
    uint8_t grb[3];

    lamp_init();
    lamp_set_brightness(255);
    lamp_set_timeout(0);

    for (size_t i = 0; i < ROWS; i++) {
        const struct row *row = &table[i];
        int lit = 0;
        int changes = 0;
        int previous = -1;
        unsigned peak[3] = { 0, 0, 0 };

        lamp_link_reset();
        lamp_host_write(row->number);
        CHECK(lamp_shown_state() == row->number);
        CHECK(flags() == 0);

        for (int t = 0; t < 2 * BREATHE_PERIOD; t++) {
            lamp_render(grb, 0);
            int now = (grb[0] | grb[1] | grb[2]) != 0;
            lit += now;
            if (previous >= 0 && now != previous) {
                changes++;
            }
            previous = now;
            for (int c = 0; c < 3; c++) {
                if (grb[c] > peak[c]) {
                    peak[c] = grb[c];
                }
            }
            /* never a colour the row does not have (wire order G R B) */
            CHECK(grb[0] <= row->g && grb[1] <= row->r && grb[2] <= row->b);
            lamp_tick();
        }

        int has_light = (row->r | row->g | row->b) != 0;
        if (!has_light) {
            CHECK(lit == 0);
            continue;
        }
        switch (row->mode) {
        case MODE_SOLID:
            CHECK(lit == 2 * BREATHE_PERIOD);
            CHECK(peak[0] == row->g && peak[1] == row->r && peak[2] == row->b);
            break;
        case MODE_BLINK:
        case MODE_FAST:
            /* on half of the time, at full colour, and it does blink */
            CHECK(lit > 2 * BREATHE_PERIOD * 4 / 10);
            CHECK(lit < 2 * BREATHE_PERIOD * 6 / 10);
            CHECK(changes >= 2 * BREATHE_PERIOD / BLINK_PERIOD);
            CHECK(peak[0] == row->g && peak[1] == row->r && peak[2] == row->b);
            break;
        case MODE_BREATHE:
            CHECK(lit == 2 * BREATHE_PERIOD); /* never fully dark */
            CHECK(peak[0] + peak[1] + peak[2] > 200);
            break;
        default:
            CHECK(!"row with an unknown mode");
            break;
        }
    }
}

static void test_undefined_numbers(void)
{
    uint8_t report[FEATURE_REPORT_SIZE];
    uint8_t free_number = undefined_number();
    uint8_t expected[3];
    uint8_t grb[3];

    lamp_init();
    lamp_set_brightness(255);

    /* what "unknown" looks like at its start */
    lamp_host_write(STATE_UNKNOWN);
    lamp_render(expected, 0);

    /* every number without a row looks exactly like that, and says so */
    for (int n = 0; n < 256; n++) {
        if (row_of((uint8_t)n)) {
            continue;
        }
        lamp_link_reset();
        lamp_host_write((uint8_t)n);
        lamp_get_feature(report);
        CHECK(report[FEAT_STATE] == n);            /* what was written  */
        CHECK(report[FEAT_SHOWN] == STATE_UNKNOWN); /* what is shown     */
        CHECK(report[FEAT_FLAGS] == LAMP_FLAG_UNDEFINED);
        lamp_render(grb, 0);
        CHECK(memcmp(grb, expected, 3) == 0);
    }

    /* it still counts as a sign of life: the timeout restarts ... */
    lamp_init();
    lamp_host_write(PATTERN_ok);
    seconds(DEFAULT_TIMEOUT_S - 1);
    lamp_host_write(free_number);
    seconds(DEFAULT_TIMEOUT_S - 1);
    CHECK(flags() == LAMP_FLAG_UNDEFINED);
    /* ... and runs out as usual */
    seconds(1);
    CHECK(flags() == (LAMP_FLAG_UNDEFINED | LAMP_FLAG_STALE));
    CHECK(lamp_shown_state() == STATE_UNKNOWN);

    /* a proper write clears it */
    lamp_host_write(PATTERN_ok);
    CHECK(flags() == 0);
    CHECK(lamp_shown_state() == PATTERN_ok);
}

static void test_brightness(void)
{
    uint8_t grb[3];

    lamp_init();
    lamp_host_write(PATTERN_ok); /* green, steady */

    lamp_set_brightness(0);
    CHECK(light() == 0);

    lamp_set_brightness(DEFAULT_BRIGHTNESS);
    lamp_render(grb, 0);
    CHECK(grb[0] == DEFAULT_BRIGHTNESS && grb[1] == 0 && grb[2] == 0);

    /* brightness is monotonic */
    unsigned previous = 0;
    for (int b = 0; b < 256; b++) {
        lamp_set_brightness((uint8_t)b);
        CHECK(light() >= previous);
        previous = light();
    }
    CHECK(previous == 255);
}

static void test_timeout(void)
{
    lamp_init();
    lamp_host_write(PATTERN_ok);
    CHECK(flags() == 0);

    ticks(DEFAULT_TIMEOUT_S * TICK_HZ - 1);
    CHECK(flags() == 0);
    CHECK(lamp_shown_state() == PATTERN_ok);
    ticks(1);
    CHECK(flags() == LAMP_FLAG_STALE);
    CHECK(lamp_shown_state() == STATE_UNKNOWN);

    /* stays unknown for as long as nobody writes */
    seconds(3600);
    CHECK(lamp_shown_state() == STATE_UNKNOWN);

    /* the next write brings it back */
    lamp_host_write(PATTERN_error);
    CHECK(flags() == 0);
    CHECK(lamp_shown_state() == PATTERN_error);
}

static void test_regular_writes_never_time_out(void)
{
    lamp_init();
    for (int i = 0; i < 1000; i++) {
        lamp_host_write(PATTERN_ok);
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
    lamp_host_write(PATTERN_ok);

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

    lamp_host_write(PATTERN_ok);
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
    lamp_host_write(PATTERN_error);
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

static void test_blink_timing(void)
{
    const struct row *blink = row_with_mode(MODE_BLINK);
    const struct row *fast = row_with_mode(MODE_FAST);

    lamp_init();
    lamp_set_timeout(0);
    if (blink) {
        lamp_host_write(blink->number);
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
    }
    if (fast) {
        lamp_host_write(fast->number);
        int on = 0;
        for (int i = 0; i < FAST_PERIOD * 10; i++) {
            on += light() > 0;
            lamp_tick();
        }
        CHECK(on == FAST_PERIOD * 5);
    }
    CHECK(blink != NULL); /* STATE_UNKNOWN blinks, at the very least */
}

static void test_rewrite_does_not_restart_animation(void)
{
    const struct row *blink = row_with_mode(MODE_BLINK);

    if (!blink) {
        return;
    }
    lamp_init();
    lamp_set_timeout(0);
    lamp_host_write(blink->number);
    ticks(BLINK_PERIOD / 2 + 10); /* in the dark half */
    CHECK(light() == 0);
    lamp_host_write(blink->number);
    CHECK(light() == 0); /* still there */
    lamp_host_write(PATTERN_ok);
    lamp_host_write(blink->number);
    CHECK(light() > 0); /* a change of pattern starts from the beginning */
}

static void test_breathe(void)
{
    const struct row *breathe = row_of(STATE_BOOT);
    unsigned low = 255;
    unsigned high = 0;
    int direction_changes = 0;
    int rising = 1;
    unsigned previous = 0;

    if (!breathe || breathe->mode != MODE_BREATHE) {
        breathe = row_with_mode(MODE_BREATHE);
    }
    if (!breathe) {
        return;
    }
    lamp_init();
    lamp_set_brightness(255);
    lamp_set_timeout(0);
    lamp_host_write(breathe->number);
    for (int i = 0; i < BREATHE_PERIOD; i++) {
        unsigned now = light();

        if (now < low) {
            low = now;
        }
        if (now > high) {
            high = now;
        }
        if (i > 0 && now != previous) {
            int now_rising = now > previous;
            if (now_rising != rising) {
                direction_changes++;
                rising = now_rising;
            }
        }
        previous = now;
        lamp_tick();
    }
    CHECK(low > 0);                /* never fully dark */
    CHECK(low < high / 8);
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
    unsigned first = light();
    ticks(BREATHE_PERIOD);
    CHECK(light() == first);
}

static void test_suspend(void)
{
    uint8_t grb[3];

    lamp_init();
    lamp_host_write(PATTERN_ok);
    lamp_render(grb, 1);
    CHECK(grb[0] == 0 && grb[1] == 0 && grb[2] == 0);
    lamp_render(grb, 0);
    CHECK(grb[0] > 0);
}

int main(void)
{
    test_table();
    test_power_up();
    test_every_row();
    test_undefined_numbers();
    test_brightness();
    test_timeout();
    test_regular_writes_never_time_out();
    test_boot_times_out_too();
    test_timeout_setting();
    test_link_reset();
    test_blink_timing();
    test_rewrite_does_not_restart_animation();
    test_breathe();
    test_suspend();

    printf("test_lamp: %d checks, %d failed\n", checks, failures);
    return failures ? 1 : 0;
}
