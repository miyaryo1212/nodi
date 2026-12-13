/*
 * Host-side unit tests for the lamp state machine (src/lamp.c).
 *
 * The palette, the brightness shares and the lamp's own two displays are
 * read from config.h, so adjusting them there does not break the tests.
 * What the tests insist on is the protocol (docs/protocol.md) and a few
 * things about the configuration that the design depends on: colour 0 is
 * dark, the sixteen colours differ, and "boot" and "unknown" can be told
 * apart from each other.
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

/* the palette, as the tests see it */
struct color {
    unsigned number;
    const char *name;
    uint8_t r, g, b;
};
#define ANSI_AS_TEST_ROW(number, name, r, g, b) { number, #name, r, g, b },
static const struct color palette[] = { ANSI_PALETTE(ANSI_AS_TEST_ROW) };
#define COLORS (sizeof(palette) / sizeof(palette[0]))

static const uint8_t shares[] = BRIGHTNESS_SHARES;

#define TICKS_1S TICK_HZ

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

static uint8_t feature(int index)
{
    uint8_t report[FEATURE_REPORT_SIZE];

    lamp_get_feature(report);
    return report[index];
}

#define flags() feature(FEAT_FLAGS)

static void write_rgb(uint8_t ctrl, uint8_t r, uint8_t g, uint8_t b)
{
    uint8_t data[4] = { ctrl, r, g, b };

    lamp_write_rgb(data);
}

/* sum of the three channels: 0 means dark */
static unsigned light(void)
{
    uint8_t grb[3];

    lamp_render(grb, 0);
    return (unsigned)grb[0] + grb[1] + grb[2];
}

/* What the LED does over `n` ticks from now, one G R B triple per tick. */
static void record(uint8_t *out, int n)
{
    for (int i = 0; i < n; i++) {
        lamp_render(out + 3 * i, 0);
        lamp_tick();
    }
}

static void test_configuration(void)
{
    /* sixteen colours, numbered in order */
    CHECK(COLORS == 16);
    for (unsigned i = 0; i < COLORS; i++) {
        CHECK(palette[i].number == i);
    }
    /* 0 is dark, nothing else is, and no two look the same */
    CHECK(palette[0].r == 0 && palette[0].g == 0 && palette[0].b == 0);
    for (unsigned i = 1; i < COLORS; i++) {
        CHECK(palette[i].r | palette[i].g | palette[i].b);
        for (unsigned j = 0; j < i; j++) {
            CHECK(!(palette[i].r == palette[j].r && palette[i].g == palette[j].g &&
                    palette[i].b == palette[j].b));
            CHECK(strcmp(palette[i].name, palette[j].name) != 0);
        }
    }
    /* the first eight in ANSI order */
    static const char *const ansi[] = { "black", "red", "green", "yellow",
                                        "blue", "magenta", "cyan", "white" };
    for (unsigned i = 0; i < 8; i++) {
        CHECK(strcmp(palette[i].name, ansi[i]) == 0);
        CHECK(strncmp(palette[i + 8].name, "bright_", 7) == 0);
        CHECK(strcmp(palette[i + 8].name + 7, ansi[i]) == 0);
    }
    /* primaries are what they say */
    CHECK(palette[1].r == 255 && palette[1].g == 0 && palette[1].b == 0);
    CHECK(palette[2].r == 0 && palette[2].g == 255 && palette[2].b == 0);
    CHECK(palette[4].r == 0 && palette[4].g == 0 && palette[4].b == 255);

    /* brightness: 25 %, 10 %, 50 %, 100 % of the limit, in field order */
    static const unsigned percent[4] = { 25, 10, 50, 100 };
    CHECK(sizeof(shares) == 4);
    for (int i = 0; i < 4; i++) {
        unsigned actual = ((unsigned)shares[i] + 1) * 1000 / 256; /* 0.1 % */
        CHECK(actual + 5 >= percent[i] * 10 && actual <= percent[i] * 10 + 5);
    }
    CHECK(BRIGHTNESS_STANDARD == 0 && BRIGHTNESS_LOW == 1 &&
          BRIGHTNESS_HIGH == 2 && BRIGHTNESS_MAX == 3);
    CHECK(PATTERN_SOLID == 0 && PATTERN_BLINK == 1 && PATTERN_DOUBLE == 2 &&
          PATTERN_BREATHE == 3);

    /* The whole point: a hung host must not look like a healthy one. The
     * lamp's own two displays are visible, differ from each other, and
     * neither is a steady light. */
    uint8_t boot = (uint8_t)(STATE_BOOT);
    uint8_t unknown = (uint8_t)(STATE_UNKNOWN);
    CHECK(boot != unknown);
    CHECK((boot & ANSI_COLOR_MASK) != 0 && (unknown & ANSI_COLOR_MASK) != 0);
    CHECK((boot & ANSI_COLOR_MASK) != (unknown & ANSI_COLOR_MASK));
    CHECK((boot >> CTRL_PATTERN_SHIFT) != PATTERN_SOLID);
    CHECK((unknown >> CTRL_PATTERN_SHIFT) != PATTERN_SOLID);
    /* same brightness as before the limit existed: 32 of 255 */
    CHECK(DEFAULT_LIMIT * (shares[BRIGHTNESS_STANDARD] + 1) / 256 == 32);
}

static void test_power_up(void)
{
    uint8_t report[FEATURE_REPORT_SIZE];

    memset(report, 0xEE, sizeof(report));
    lamp_init();
    lamp_get_feature(report);
    CHECK(report[FEAT_ID] == REPORT_ID_FEATURE);
    CHECK(report[FEAT_PROTOCOL] == PROTOCOL_VERSION);
    CHECK(PROTOCOL_VERSION == 3);
    CHECK(report[FEAT_FLAGS] == LAMP_FLAG_BOOT);
    CHECK(report[FEAT_IGNORED] == 0);
    CHECK(report[FEAT_MODE] == 0);
    CHECK(report[FEAT_LAST] == 0);
    CHECK(report[FEAT_R] == 0 && report[FEAT_G] == 0 && report[FEAT_B] == 0);
    CHECK(report[FEAT_LIMIT] == DEFAULT_LIMIT);
    CHECK(report[FEAT_TIMEOUT_L] == (DEFAULT_TIMEOUT_S & 0xFF));
    CHECK(report[FEAT_TIMEOUT_H] == (DEFAULT_TIMEOUT_S >> 8));
    /* a report read back never carries the bootloader magic */
    CHECK(report[FEAT_COMMAND_A] == 0 && report[FEAT_COMMAND_B] == 0);
    /* the stack figures are not this module's: it leaves them at zero for
     * main.c to fill in */
    CHECK(report[FEAT_STACK_USED] == 0 && report[FEAT_STACK_TOTAL] == 0);

    /* the boot display is what STATE_BOOT says, and it is visible */
    uint8_t own[3 * BREATHE_PERIOD];
    uint8_t asked[3 * BREATHE_PERIOD];
    record(own, BREATHE_PERIOD);
    lamp_init();
    lamp_write_ansi((uint8_t)(STATE_BOOT));
    record(asked, BREATHE_PERIOD);
    CHECK(memcmp(own, asked, sizeof(own)) == 0);
    unsigned total = 0;
    for (size_t i = 0; i < sizeof(own); i++) {
        total += own[i];
    }
    CHECK(total > 0);
}

/* Mode 1: every value of the byte. */
static void test_ansi_mode(void)
{
    uint8_t report[FEATURE_REPORT_SIZE];
    uint8_t grb[3];

    lamp_init();
    lamp_set_limit(255);
    lamp_set_timeout(0);

    for (int value = 0; value < 256; value++) {
        const struct color *color = &palette[value & 0x0F];
        unsigned pattern = (unsigned)value >> 6;
        unsigned brightness = ((unsigned)value >> 4) & 3;

        lamp_link_reset();
        lamp_write_ansi((uint8_t)value);
        lamp_get_feature(report);
        CHECK(report[FEAT_FLAGS] == 0);
        CHECK(report[FEAT_MODE] == REPORT_ID_ANSI);
        CHECK(report[FEAT_LAST] == value);
        CHECK(report[FEAT_R] == color->r && report[FEAT_G] == color->g &&
              report[FEAT_B] == color->b);

        /* every pattern starts lit, at the asked share of the limit */
        lamp_render(grb, 0);
        unsigned share = (unsigned)shares[brightness] + 1;
        const uint8_t full[3] = { color->g, color->r, color->b };
        for (int c = 0; c < 3; c++) {
            if (pattern == PATTERN_BREATHE) {
                CHECK(grb[c] <= 1); /* a breath starts at its dimmest */
            } else {
                /* within rounding of colour x share (three roundings) */
                unsigned ideal = full[c] * share / 256;
                CHECK(grb[c] <= ideal + 1 && (unsigned)grb[c] + 3 >= ideal);
            }
            if (full[c] == 0) {
                CHECK(grb[c] == 0); /* never a colour that was not asked for */
            }
        }
    }

    /* the example in the protocol document: 0x32 = steady, max, green */
    lamp_link_reset();
    lamp_write_ansi(0x32);
    lamp_render(grb, 0);
    CHECK(grb[0] == 255 && grb[1] == 0 && grb[2] == 0);
    lamp_set_limit(128);
    lamp_render(grb, 0);
    CHECK(grb[0] == 128 && grb[1] == 0 && grb[2] == 0);
    /* colour 0 is dark whatever the rest of the byte says */
    for (int ctrl = 0; ctrl < 16; ctrl++) {
        lamp_write_ansi((uint8_t)(ctrl << 4));
        for (int t = 0; t < BREATHE_PERIOD; t++) {
            CHECK(light() == 0);
            lamp_tick();
        }
    }
}

/* Mode 2. */
static void test_rgb_mode(void)
{
    uint8_t report[FEATURE_REPORT_SIZE];
    uint8_t grb[3];

    lamp_init();
    lamp_set_limit(255);
    lamp_set_timeout(0);

    /* the example in the protocol document: 30 FF 80 00 */
    write_rgb(0x30, 0xFF, 0x80, 0x00);
    lamp_get_feature(report);
    CHECK(report[FEAT_FLAGS] == 0);
    CHECK(report[FEAT_MODE] == REPORT_ID_RGB);
    CHECK(report[FEAT_LAST] == 0x30);
    CHECK(report[FEAT_R] == 0xFF && report[FEAT_G] == 0x80 && report[FEAT_B] == 0x00);
    lamp_render(grb, 0);
    CHECK(grb[0] == 0x80 && grb[1] == 0xFF && grb[2] == 0x00); /* wire order G R B */

    /* each channel on its own, at both ends of its range */
    static const uint8_t ends[] = { 0x00, 0x01, 0x7F, 0x80, 0xFE, 0xFF };
    for (size_t i = 0; i < sizeof(ends); i++) {
        write_rgb(0x30, ends[i], 0, 0);
        lamp_render(grb, 0);
        CHECK(grb[1] == ends[i] && grb[0] == 0 && grb[2] == 0);
        write_rgb(0x30, 0, ends[i], 0);
        lamp_render(grb, 0);
        CHECK(grb[0] == ends[i] && grb[1] == 0 && grb[2] == 0);
        write_rgb(0x30, 0, 0, ends[i]);
        lamp_render(grb, 0);
        CHECK(grb[2] == ends[i] && grb[0] == 0 && grb[1] == 0);
    }

    /* the reserved low nibble of the first byte is ignored: same light,
     * and the Feature report shows the byte without it */
    for (int ctrl = 0; ctrl < 16; ctrl++) {
        uint8_t plain[3 * 120];
        uint8_t noisy[3 * 120];

        lamp_link_reset();
        write_rgb((uint8_t)(ctrl << 4), 200, 100, 50);
        record(plain, 120);
        for (int low = 1; low < 16; low++) {
            lamp_link_reset();
            write_rgb((uint8_t)((ctrl << 4) | low), 200, 100, 50);
            CHECK(feature(FEAT_LAST) == (ctrl << 4));
            record(noisy, 120);
            CHECK(memcmp(plain, noisy, sizeof(plain)) == 0);
        }
    }

    /* black is dark in every pattern and brightness */
    for (int ctrl = 0; ctrl < 16; ctrl++) {
        write_rgb((uint8_t)(ctrl << 4), 0, 0, 0);
        for (int t = 0; t < BREATHE_PERIOD; t++) {
            CHECK(light() == 0);
            lamp_tick();
        }
    }

    /* a colour that is not black never rounds down to dark while its
     * pattern is in an "on" phase: the faintest red, lowest brightness */
    lamp_set_limit(DEFAULT_LIMIT);
    write_rgb(CTRL(PATTERN_SOLID, BRIGHTNESS_LOW), 1, 0, 0);
    lamp_render(grb, 0);
    CHECK(grb[1] == 1 && grb[0] == 0 && grb[2] == 0);
    write_rgb(CTRL(PATTERN_SOLID, BRIGHTNESS_LOW), 0, 2, 3);
    lamp_render(grb, 0);
    CHECK(grb[2] == 1 && grb[0] == 0 && grb[1] == 0); /* the strongest channel */
    lamp_set_limit(1);
    write_rgb(CTRL(PATTERN_SOLID, BRIGHTNESS_LOW), 255, 255, 255);
    CHECK(light() > 0);
}

/* A mode 1 colour and the same RGB value in mode 2 are the same light. */
static void test_modes_agree(void)
{
    uint8_t ansi[3 * 2 * BREATHE_PERIOD];
    uint8_t rgb[3 * 2 * BREATHE_PERIOD];

    lamp_init();
    lamp_set_timeout(0);
    for (int value = 0; value < 256; value++) {
        const struct color *color = &palette[value & 0x0F];

        lamp_link_reset();
        lamp_write_ansi((uint8_t)value);
        record(ansi, 2 * BREATHE_PERIOD);
        lamp_link_reset();
        write_rgb((uint8_t)(value & 0xF0), color->r, color->g, color->b);
        record(rgb, 2 * BREATHE_PERIOD);
        CHECK(memcmp(ansi, rgb, sizeof(ansi)) == 0);
    }
}

static void test_patterns(void)
{
    uint8_t frames[3 * 2 * BREATHE_PERIOD];
    int on[2 * BREATHE_PERIOD];

    lamp_init();
    lamp_set_limit(255);
    lamp_set_timeout(0);

    for (int pattern = 0; pattern < 4; pattern++) {
        lamp_link_reset();
        write_rgb((uint8_t)CTRL(pattern, BRIGHTNESS_MAX), 255, 255, 255);
        record(frames, 2 * BREATHE_PERIOD);
        for (int t = 0; t < 2 * BREATHE_PERIOD; t++) {
            on[t] = frames[3 * t] != 0;
            /* white stays white */
            CHECK(frames[3 * t] == frames[3 * t + 1] &&
                  frames[3 * t] == frames[3 * t + 2]);
        }

        switch (pattern) {
        case PATTERN_SOLID:
            for (int t = 0; t < 2 * BREATHE_PERIOD; t++) {
                CHECK(frames[3 * t] == 255);
            }
            break;
        case PATTERN_BLINK:
            /* 1 Hz: half a second on at full, half a second dark */
            CHECK(BLINK_PERIOD == TICKS_1S);
            for (int t = 0; t < 10 * BLINK_PERIOD; t++) {
                int expect = (t % BLINK_PERIOD) < BLINK_PERIOD / 2;
                CHECK(frames[3 * t] == (expect ? 255 : 0));
            }
            break;
        case PATTERN_DOUBLE: {
            /* every second: two short flashes, then dark */
            CHECK(DOUBLE_PERIOD == TICKS_1S);
            for (int cycle = 0; cycle < 10; cycle++) {
                int flashes = 0;
                int lit = 0;

                for (int t = 0; t < DOUBLE_PERIOD; t++) {
                    int now = on[cycle * DOUBLE_PERIOD + t];
                    int before = t ? on[cycle * DOUBLE_PERIOD + t - 1] : 0;

                    flashes += now && !before;
                    lit += now;
                    if (now) {
                        CHECK(frames[3 * (cycle * DOUBLE_PERIOD + t)] == 255);
                    }
                }
                CHECK(flashes == 2);
                CHECK(lit == 2 * DOUBLE_ON);
                CHECK(lit * 3 <= DOUBLE_PERIOD); /* mostly dark */
                CHECK(on[cycle * DOUBLE_PERIOD] == 1); /* starts with a flash */
                /* both flashes in the first half: reads as a pair */
                for (int t = DOUBLE_PERIOD / 2; t < DOUBLE_PERIOD; t++) {
                    CHECK(on[cycle * DOUBLE_PERIOD + t] == 0);
                }
            }
            break;
        }
        case PATTERN_BREATHE: {
            /* one smooth rise and fall per period, never dark */
            int direction_changes = 0;
            int rising = 1;
            unsigned low = 255;
            unsigned high = 0;

            for (int t = 0; t < BREATHE_PERIOD; t++) {
                unsigned now = frames[3 * t];

                CHECK(now > 0);
                if (now < low) {
                    low = now;
                }
                if (now > high) {
                    high = now;
                }
                if (t > 0 && now != frames[3 * (t - 1)]) {
                    int now_rising = now > frames[3 * (t - 1)];
                    if (now_rising != rising) {
                        direction_changes++;
                        rising = now_rising;
                    }
                }
            }
            CHECK(direction_changes == 1);
            CHECK(low < 8 && high > 240);
            /* about 5 s, and it repeats exactly */
            CHECK(BREATHE_PERIOD >= 4 * TICKS_1S && BREATHE_PERIOD <= 6 * TICKS_1S);
            CHECK(memcmp(frames, frames + 3 * BREATHE_PERIOD, 3 * BREATHE_PERIOD) == 0);
            break;
        }
        }
    }

    /* at the default limit and the lowest brightness a breath still never
     * goes dark: the boot display must not look like "off" */
    lamp_set_limit(DEFAULT_LIMIT);
    for (int brightness = 0; brightness < 4; brightness++) {
        lamp_write_ansi((uint8_t)ANSI_BYTE(PATTERN_BREATHE, brightness, ANSI_green));
        for (int t = 0; t < BREATHE_PERIOD; t++) {
            CHECK(light() > 0);
            lamp_tick();
        }
    }
}

static void test_brightness(void)
{
    uint8_t grb[3];

    lamp_init();
    lamp_set_timeout(0);

    /* default limit 128: standard 32, low 13, high 64, max 128 */
    static const uint8_t at_default[4] = { 32, 13, 64, 128 };
    CHECK(DEFAULT_LIMIT == 128);
    for (int brightness = 0; brightness < 4; brightness++) {
        lamp_write_ansi((uint8_t)ANSI_BYTE(PATTERN_SOLID, brightness, ANSI_bright_white));
        lamp_render(grb, 0);
        CHECK(grb[0] == at_default[brightness] && grb[1] == at_default[brightness] &&
              grb[2] == at_default[brightness]);
        /* the same bits mean the same in mode 2 */
        write_rgb((uint8_t)CTRL(PATTERN_SOLID, brightness), 255, 255, 255);
        lamp_render(grb, 0);
        CHECK(grb[0] == at_default[brightness]);
    }

    /* the four steps are in order at every limit, and the limit itself is
     * monotonic and reaches full drive */
    for (int brightness = 0; brightness < 4; brightness++) {
        unsigned previous = 0;

        write_rgb((uint8_t)CTRL(PATTERN_SOLID, brightness), 255, 255, 255);
        for (int limit = 0; limit < 256; limit++) {
            lamp_set_limit((uint8_t)limit);
            CHECK(light() >= previous);
            previous = light();
            if (limit > 0) {
                CHECK(light() > 0); /* any limit above 0 gives some light */
            }
        }
    }
    for (int limit = 1; limit < 256; limit++) {
        unsigned step[4];

        lamp_set_limit((uint8_t)limit);
        for (int brightness = 0; brightness < 4; brightness++) {
            write_rgb((uint8_t)CTRL(PATTERN_SOLID, brightness), 255, 255, 255);
            step[brightness] = light();
        }
        CHECK(step[BRIGHTNESS_LOW] <= step[BRIGHTNESS_STANDARD]);
        CHECK(step[BRIGHTNESS_STANDARD] <= step[BRIGHTNESS_HIGH]);
        CHECK(step[BRIGHTNESS_HIGH] <= step[BRIGHTNESS_MAX]);
        CHECK(step[BRIGHTNESS_MAX] == 3u * (unsigned)limit);
    }

    /* limit 0 is dark, whatever is asked */
    lamp_set_limit(0);
    for (int value = 0; value < 256; value++) {
        lamp_write_ansi((uint8_t)value);
        CHECK(light() == 0);
    }
    CHECK(feature(FEAT_LIMIT) == 0);
    lamp_set_limit(200);
    CHECK(feature(FEAT_LIMIT) == 200);
}

static void test_timeout(void)
{
    uint8_t own[3 * BLINK_PERIOD * 3];
    uint8_t asked[3 * BLINK_PERIOD * 3];

    lamp_init();
    lamp_write_ansi(0x02);
    CHECK(flags() == 0);

    ticks(DEFAULT_TIMEOUT_S * TICK_HZ - 1);
    CHECK(flags() == 0);
    ticks(1);
    CHECK(flags() == LAMP_FLAG_STALE);
    /* the Feature report still tells what the host last said */
    CHECK(feature(FEAT_MODE) == REPORT_ID_ANSI && feature(FEAT_LAST) == 0x02);

    /* what is shown now is STATE_UNKNOWN, from its beginning */
    record(own, 3 * BLINK_PERIOD);
    lamp_init();
    lamp_write_ansi((uint8_t)(STATE_UNKNOWN));
    record(asked, 3 * BLINK_PERIOD);
    CHECK(memcmp(own, asked, sizeof(own)) == 0);
    /* ... but the flags tell the two apart: this time the host asked */
    CHECK(flags() == 0);

    /* stays unknown for as long as nobody writes */
    lamp_write_ansi(0x02);
    seconds(DEFAULT_TIMEOUT_S);
    CHECK(flags() == LAMP_FLAG_STALE);
    seconds(3600);
    CHECK(flags() == LAMP_FLAG_STALE);

    /* the next write, in either mode, brings it back */
    lamp_write_ansi(0x01);
    CHECK(flags() == 0);
    seconds(DEFAULT_TIMEOUT_S);
    CHECK(flags() == LAMP_FLAG_STALE);
    write_rgb(0x30, 1, 2, 3);
    CHECK(flags() == 0);
    CHECK(feature(FEAT_MODE) == REPORT_ID_RGB);
}

static void test_either_mode_keeps_the_lamp_alive(void)
{
    lamp_init();
    for (int i = 0; i < 300; i++) {
        if (i % 2) {
            lamp_write_ansi(0x02);
        } else {
            write_rgb(0x00, 0, 255, 0);
        }
        seconds(DEFAULT_TIMEOUT_S - 1);
        CHECK(flags() == 0);
    }
    /* mode 2 alone */
    for (int i = 0; i < 300; i++) {
        write_rgb(0x00, 0, 255, 0);
        seconds(DEFAULT_TIMEOUT_S - 1);
        CHECK(flags() == 0);
    }
}

static void test_ignored_writes(void)
{
    uint8_t before[3 * 150];
    uint8_t after[3 * 150];

    /* an ignored report changes nothing that can be seen ... */
    lamp_init();
    lamp_write_ansi((uint8_t)ANSI_BYTE(PATTERN_BLINK, BRIGHTNESS_HIGH, ANSI_red));
    record(before, 150);
    lamp_init();
    lamp_write_ansi((uint8_t)ANSI_BYTE(PATTERN_BLINK, BRIGHTNESS_HIGH, ANSI_red));
    for (int i = 0; i < 150; i++) {
        lamp_render(after + 3 * i, 0);
        lamp_write_ignored(1);
        lamp_tick();
    }
    CHECK(memcmp(before, after, sizeof(before)) == 0);
    /* ... it is only counted, and flagged as the latest thing received */
    CHECK(feature(FEAT_IGNORED) == 150);
    CHECK(flags() == LAMP_FLAG_IGNORED);
    CHECK(feature(FEAT_MODE) == REPORT_ID_ANSI);

    /* the next good report clears the flag, not the count */
    lamp_write_ansi(0x02);
    CHECK(flags() == 0);
    CHECK(feature(FEAT_IGNORED) == 150);

    /* the count stops at 255 */
    lamp_write_ignored(100);
    CHECK(feature(FEAT_IGNORED) == 250);
    lamp_write_ignored(5);
    CHECK(feature(FEAT_IGNORED) == 255);
    lamp_write_ignored(1);
    lamp_write_ignored(255);
    CHECK(feature(FEAT_IGNORED) == 255);
    lamp_write_ignored(0);
    CHECK(feature(FEAT_IGNORED) == 255);

    /* ignored reports are not a sign of life: the timeout runs on */
    lamp_init();
    lamp_write_ansi(0x02);
    for (int s = 0; s < DEFAULT_TIMEOUT_S; s++) {
        CHECK(!(flags() & LAMP_FLAG_STALE));
        lamp_write_ignored(1);
        seconds(1);
    }
    CHECK(flags() == (LAMP_FLAG_STALE | LAMP_FLAG_IGNORED));

    /* and they do not end the boot display either */
    lamp_init();
    lamp_write_ignored(3);
    CHECK(flags() == (LAMP_FLAG_BOOT | LAMP_FLAG_IGNORED));
    CHECK(feature(FEAT_MODE) == 0);
    /* a new link starts the count again */
    lamp_link_reset();
    CHECK(feature(FEAT_IGNORED) == 0);
    CHECK(flags() == LAMP_FLAG_BOOT);
}

/* What the USB side hands over in one go: at most one good report and some
 * ignored ones, with a note of which came last. */
static void test_batches(void)
{
    uint8_t green[4] = { 0x02, 0, 0, 0 };
    uint8_t orange[4] = { 0x30, 0xFF, 0x80, 0x00 };

    /* good, then bad: the latest report was an ignored one */
    lamp_init();
    lamp_host_batch(REPORT_ID_ANSI, green, 1, 1);
    CHECK(flags() == LAMP_FLAG_IGNORED);
    CHECK(feature(FEAT_MODE) == REPORT_ID_ANSI && feature(FEAT_LAST) == 0x02);
    CHECK(feature(FEAT_IGNORED) == 1);

    /* bad, then good: the good one is the latest, the flag is clear */
    lamp_init();
    lamp_host_batch(REPORT_ID_ANSI, green, 1, 0);
    CHECK(flags() == 0);
    CHECK(feature(FEAT_MODE) == REPORT_ID_ANSI && feature(FEAT_LAST) == 0x02);
    CHECK(feature(FEAT_IGNORED) == 1);

    /* the same two orders with an RGB report and several bad ones */
    lamp_init();
    lamp_host_batch(REPORT_ID_RGB, orange, 3, 1);
    CHECK(flags() == LAMP_FLAG_IGNORED);
    CHECK(feature(FEAT_MODE) == REPORT_ID_RGB && feature(FEAT_R) == 0xFF);
    CHECK(feature(FEAT_IGNORED) == 3);
    lamp_host_batch(REPORT_ID_RGB, orange, 2, 0);
    CHECK(flags() == 0);
    CHECK(feature(FEAT_IGNORED) == 5);

    /* either way the good report is a sign of life and is shown */
    lamp_init();
    seconds(DEFAULT_TIMEOUT_S);
    CHECK(flags() == (LAMP_FLAG_BOOT | LAMP_FLAG_STALE));
    lamp_host_batch(REPORT_ID_ANSI, green, 1, 1);
    CHECK(flags() == LAMP_FLAG_IGNORED);
    CHECK(light() > 0);

    /* only bad ones: nothing but the count and the flag */
    lamp_init();
    lamp_host_batch(0, green, 2, 1);
    CHECK(flags() == (LAMP_FLAG_BOOT | LAMP_FLAG_IGNORED));
    CHECK(feature(FEAT_MODE) == 0 && feature(FEAT_IGNORED) == 2);
    /* only a good one: a stale "last was ignored" note from an earlier
     * batch must not bring the flag back */
    lamp_host_batch(REPORT_ID_ANSI, green, 0, 1);
    CHECK(flags() == 0);
    CHECK(feature(FEAT_IGNORED) == 2);
    /* nothing at all */
    lamp_host_batch(0, green, 0, 0);
    lamp_host_batch(0, green, 0, 1);
    CHECK(flags() == 0);
    CHECK(feature(FEAT_MODE) == REPORT_ID_ANSI);
}

static void test_boot_times_out_too(void)
{
    lamp_init();
    seconds(DEFAULT_TIMEOUT_S - 1);
    CHECK(flags() == LAMP_FLAG_BOOT);
    seconds(1);
    CHECK(flags() == (LAMP_FLAG_BOOT | LAMP_FLAG_STALE));
}

static void test_timeout_setting(void)
{
    lamp_init();
    lamp_write_ansi(0x02);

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
    CHECK(feature(FEAT_TIMEOUT_L) == 0x34 && feature(FEAT_TIMEOUT_H) == 0x12);

    lamp_write_ansi(0x02);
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
    lamp_init();
    lamp_set_limit(200);
    lamp_set_timeout(30);
    write_rgb(0x30, 9, 8, 7);
    seconds(40);
    CHECK(flags() == LAMP_FLAG_STALE);

    lamp_link_reset();
    CHECK(flags() == LAMP_FLAG_BOOT);
    CHECK(feature(FEAT_MODE) == 0 && feature(FEAT_LAST) == 0);
    CHECK(feature(FEAT_R) == 0 && feature(FEAT_G) == 0 && feature(FEAT_B) == 0);
    CHECK(feature(FEAT_LIMIT) == 200); /* settings survive */
    CHECK(feature(FEAT_TIMEOUT_L) == 30);
    seconds(29);
    CHECK(flags() == LAMP_FLAG_BOOT); /* and the clock restarted */
}

static void test_rewrite_does_not_restart_animation(void)
{
    uint8_t blink = (uint8_t)ANSI_BYTE(PATTERN_BLINK, BRIGHTNESS_HIGH, ANSI_red);

    lamp_init();
    lamp_set_timeout(0);

    /* mode 1 */
    lamp_write_ansi(blink);
    ticks(BLINK_PERIOD / 2 + 10); /* in the dark half */
    CHECK(light() == 0);
    lamp_write_ansi(blink);
    CHECK(light() == 0); /* still there */
    /* any difference starts it from the beginning, so that a change shows
     * at once: another colour, brightness or pattern */
    lamp_write_ansi((uint8_t)ANSI_BYTE(PATTERN_BLINK, BRIGHTNESS_HIGH, ANSI_yellow));
    CHECK(light() > 0);
    ticks(BLINK_PERIOD / 2 + 10);
    lamp_write_ansi((uint8_t)ANSI_BYTE(PATTERN_BLINK, BRIGHTNESS_LOW, ANSI_yellow));
    CHECK(light() > 0);
    ticks(BLINK_PERIOD / 2 + 10);
    lamp_write_ansi((uint8_t)ANSI_BYTE(PATTERN_DOUBLE, BRIGHTNESS_LOW, ANSI_yellow));
    CHECK(light() > 0);

    /* mode 2, including a rewrite that differs only in the reserved bits */
    write_rgb((uint8_t)CTRL(PATTERN_BLINK, BRIGHTNESS_MAX), 10, 20, 30);
    ticks(BLINK_PERIOD / 2 + 10);
    CHECK(light() == 0);
    write_rgb((uint8_t)CTRL(PATTERN_BLINK, BRIGHTNESS_MAX), 10, 20, 30);
    write_rgb((uint8_t)(CTRL(PATTERN_BLINK, BRIGHTNESS_MAX) | 0x0F), 10, 20, 30);
    CHECK(light() == 0);
    write_rgb((uint8_t)CTRL(PATTERN_BLINK, BRIGHTNESS_MAX), 10, 20, 31);
    CHECK(light() > 0);

    /* the same light asked for through the other mode is not a change */
    lamp_write_ansi(blink);
    ticks(BLINK_PERIOD / 2 + 10);
    CHECK(light() == 0);
    write_rgb(blink & 0xF0, palette[ANSI_red].r, palette[ANSI_red].g,
              palette[ANSI_red].b);
    CHECK(light() == 0);
    CHECK(feature(FEAT_MODE) == REPORT_ID_RGB);
}

static void test_suspend(void)
{
    uint8_t grb[3];

    lamp_init();
    lamp_write_ansi(0x32);
    lamp_render(grb, 1);
    CHECK(grb[0] == 0 && grb[1] == 0 && grb[2] == 0);
    lamp_render(grb, 0);
    CHECK(grb[0] > 0);
}

int main(void)
{
    test_configuration();
    test_power_up();
    test_ansi_mode();
    test_rgb_mode();
    test_modes_agree();
    test_patterns();
    test_brightness();
    test_timeout();
    test_either_mode_keeps_the_lamp_alive();
    test_ignored_writes();
    test_batches();
    test_boot_times_out_too();
    test_timeout_setting();
    test_link_reset();
    test_rewrite_does_not_restart_animation();
    test_suspend();

    printf("test_lamp: %d checks, %d failed\n", checks, failures);
    return failures ? 1 : 0;
}
