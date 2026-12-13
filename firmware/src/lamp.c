/*
 * lamp.c - lamp state machine
 *
 * Pure logic: what the host last wrote, whether that is still fresh, and
 * which colour that means right now. No registers are touched here, so the
 * same file is compiled with gcc for the unit tests in firmware/tests.
 *
 * SPDX-License-Identifier: MIT
 */
#include "lamp.h"
#include "config.h"

/* The CH552 has 120 bytes of directly addressed RAM, shared with every
 * other module's variables. SLOW puts variables that are not touched on
 * every tick into the indirectly addressed upper half instead. */
#ifdef __SDCC
#define ROM __code
#define SLOW __idata
#else
#define ROM
#define SLOW
#endif

#define ANSI_AS_ROW(number, name, r, g, b) { r, g, b },
static const uint8_t ROM palette[16][3] = { ANSI_PALETTE(ANSI_AS_ROW) };

static const uint8_t ROM brightness_shares[4] = BRIGHTNESS_SHARES;

/* What to show: the control field (pattern and brightness, low nibble 0)
 * and a colour. */
struct display {
    uint8_t ctrl;
    uint8_t r;
    uint8_t g;
    uint8_t b;
};

static SLOW struct display written; /* last accepted Output report, decoded */
static SLOW uint8_t  written_mode;  /* its Report ID, 0 = none yet          */
static SLOW uint8_t  written_first; /* its first byte, for the Feature report */
static SLOW uint8_t  ignored;       /* ignored Output reports, saturating   */
static SLOW uint16_t timeout_s;     /* 0 = never time out                   */
static SLOW uint16_t idle_s;        /* whole seconds since the last write   */
static SLOW struct display before;  /* see remember()                       */
static struct display now;          /* see load_shown()                     */
static uint8_t  flags;              /* LAMP_FLAG_*                          */
static uint8_t  limit;              /* brightness limit                     */
static uint8_t  idle_ticks;         /* 0..TICK_HZ-1                         */
static uint16_t phase;              /* animation position, in ticks         */

/* Decode a mode 1 byte into `now`. */
static void load_ansi(uint8_t value)
{
    uint8_t color = value & ANSI_COLOR_MASK;

    now.ctrl = value & CTRL_MASK;
    now.r = palette[color][0];
    now.g = palette[color][1];
    now.b = palette[color][2];
}

/* Put what the LED is showing into `now`: the lamp's own display while it
 * has nothing trustworthy from the host, else the last write. */
static void load_shown(void)
{
    if (flags & LAMP_FLAG_STALE) {
        load_ansi((uint8_t)(STATE_UNKNOWN));
    } else if (flags & LAMP_FLAG_BOOT) {
        load_ansi((uint8_t)(STATE_BOOT));
    } else {
        now.ctrl = written.ctrl;
        now.r = written.r;
        now.g = written.g;
        now.b = written.b;
    }
}

/* remember() before a change and restart_if_changed() after it: the
 * animation starts over only when what is shown actually changes, so a
 * host that rewrites the same value every few seconds does not make a
 * blink or a breath stutter. */
static void remember(void)
{
    load_shown();
    before.ctrl = now.ctrl;
    before.r = now.r;
    before.g = now.g;
    before.b = now.b;
}

static void restart_if_changed(void)
{
    load_shown();
    if (before.ctrl != now.ctrl || before.r != now.r || before.g != now.g ||
        before.b != now.b) {
        phase = 0;
    }
}

void lamp_link_reset(void)
{
    written.ctrl = 0;
    written.r = 0;
    written.g = 0;
    written.b = 0;
    written_mode = 0;
    written_first = 0;
    flags = LAMP_FLAG_BOOT;
    ignored = 0;
    idle_ticks = 0;
    idle_s = 0;
    phase = 0;
}

void lamp_init(void)
{
    limit = DEFAULT_LIMIT;
    timeout_s = DEFAULT_TIMEOUT_S;
    lamp_link_reset();
}

/* An Output report was accepted and is in `written`. */
static void accepted(uint8_t mode, uint8_t first)
{
    written_mode = mode;
    written_first = first;
    flags = 0;
    idle_ticks = 0;
    idle_s = 0;
    restart_if_changed();
}

void lamp_write_ansi(uint8_t value)
{
    remember();
    load_ansi(value);
    written.ctrl = now.ctrl;
    written.r = now.r;
    written.g = now.g;
    written.b = now.b;
    accepted(REPORT_ID_ANSI, value);
}

void lamp_write_rgb(const uint8_t *data)
{
    remember();
    written.ctrl = data[0] & CTRL_MASK; /* the reserved bits are ignored */
    written.r = data[1];
    written.g = data[2];
    written.b = data[3];
    accepted(REPORT_ID_RGB, written.ctrl);
}

void lamp_write_ignored(uint8_t count)
{
    if (count == 0) {
        return;
    }
    ignored = (ignored > 255 - count) ? 255 : ignored + count;
    /* Nothing else changes: not the display, and not the timeout, because
     * a host that only sends things the lamp cannot use has not told it
     * anything. */
    flags |= LAMP_FLAG_IGNORED;
}

static void write_good(uint8_t mode, const uint8_t *data)
{
    if (mode == REPORT_ID_ANSI) {
        lamp_write_ansi(data[0]);
    } else if (mode == REPORT_ID_RGB) {
        lamp_write_rgb(data);
    }
}

void lamp_host_batch(uint8_t mode, const uint8_t *data, uint8_t ignored,
                     uint8_t ignored_last)
{
    if (ignored != 0 && ignored_last) {
        /* good one first, bad ones after it: "the latest was ignored" */
        write_good(mode, data);
        lamp_write_ignored(ignored);
    } else {
        /* bad ones first: the good one that followed clears the flag */
        lamp_write_ignored(ignored);
        write_good(mode, data);
    }
}

void lamp_set_limit(uint8_t value)
{
    limit = value;
}

void lamp_set_timeout(uint16_t seconds)
{
    remember();
    timeout_s = seconds;
    /* A shorter timeout can already be over; a longer or disabled one can
     * bring a stale lamp back to what the host last said. */
    if (seconds != 0 && idle_s >= seconds) {
        flags |= LAMP_FLAG_STALE;
    } else {
        flags &= (uint8_t)~LAMP_FLAG_STALE;
    }
    restart_if_changed();
}

static uint16_t period_of(uint8_t pattern)
{
    switch (pattern) {
    case PATTERN_BLINK:
        return BLINK_PERIOD;
    case PATTERN_DOUBLE:
        return DOUBLE_PERIOD;
    case PATTERN_BREATHE:
        return BREATHE_PERIOD;
    default:
        return 1;
    }
}

void lamp_tick(void)
{
    load_shown();
    if (++phase >= period_of(now.ctrl >> CTRL_PATTERN_SHIFT)) {
        phase = 0;
    }

    if (++idle_ticks < TICK_HZ) {
        return;
    }
    idle_ticks = 0;
    if (idle_s != 0xFFFF) {
        idle_s++;
    }
    if (timeout_s != 0 && idle_s >= timeout_s && !(flags & LAMP_FLAG_STALE)) {
        flags |= LAMP_FLAG_STALE;
        phase = 0;
    }
}

/* Level of the current animation frame, 0..255. */
static uint8_t level_of(uint8_t pattern)
{
    uint8_t ramp;

    switch (pattern) {
    case PATTERN_BLINK:
        return (phase < BLINK_PERIOD / 2) ? 255 : 0;
    case PATTERN_DOUBLE:
        if (phase < DOUBLE_ON) {
            return 255;
        }
        if (phase >= DOUBLE_ON + DOUBLE_GAP &&
            phase < 2 * DOUBLE_ON + DOUBLE_GAP) {
            return 255;
        }
        return 0;
    case PATTERN_BREATHE:
        /* triangle 0..255..0 over 512 ticks, squared so that it looks even */
        ramp = (phase < 256) ? (uint8_t)phase : (uint8_t)(511 - phase);
        return (uint8_t)(((uint16_t)ramp * ramp) >> 8);
    default:
        return 255;
    }
}

static uint8_t scale(uint8_t value, uint8_t by)
{
    return (uint8_t)(((uint16_t)value * ((uint16_t)by + 1)) >> 8);
}

void lamp_render(uint8_t *grb, uint8_t suspended)
{
    uint8_t pattern;
    uint8_t gain;
    uint8_t r;
    uint8_t g;
    uint8_t b;

    grb[0] = 0;
    grb[1] = 0;
    grb[2] = 0;
    if (suspended) {
        return;
    }
    load_shown();
    pattern = now.ctrl >> CTRL_PATTERN_SHIFT;

    /* limit x the share picked by the brightness field x the animation */
    gain = scale(limit, brightness_shares[(now.ctrl >> CTRL_BRIGHTNESS_SHIFT) & 3]);
    if (gain == 0 && limit != 0) {
        gain = 1;
    }
    gain = scale(level_of(pattern), gain);
    /* A breath never goes fully dark: the bottom of the ramp would
     * otherwise round down to nothing and look like "off". */
    if (gain == 0 && pattern == PATTERN_BREATHE && limit != 0) {
        gain = 1;
    }
    if (gain == 0) {
        return;
    }

    r = scale(now.r, gain);
    g = scale(now.g, gain);
    b = scale(now.b, gain);
    /* A colour that is not black must not round down to dark either: keep
     * its strongest channel just alight. */
    if ((r | g | b) == 0 && (now.r | now.g | now.b) != 0) {
        if (now.r >= now.g && now.r >= now.b) {
            r = 1;
        } else if (now.g >= now.b) {
            g = 1;
        } else {
            b = 1;
        }
    }
    grb[0] = g;
    grb[1] = r;
    grb[2] = b;
}

void lamp_get_feature(uint8_t *report)
{
    report[FEAT_ID] = REPORT_ID_FEATURE;
    report[FEAT_PROTOCOL] = PROTOCOL_VERSION;
    report[FEAT_FLAGS] = flags;
    report[FEAT_IGNORED] = ignored;
    report[FEAT_MODE] = written_mode;
    report[FEAT_LAST] = written_first;
    report[FEAT_R] = written.r;
    report[FEAT_G] = written.g;
    report[FEAT_B] = written.b;
    report[FEAT_LIMIT] = limit;
    report[FEAT_TIMEOUT_L] = (uint8_t)timeout_s;
    report[FEAT_TIMEOUT_H] = (uint8_t)(timeout_s >> 8);
    report[FEAT_COMMAND_A] = 0;
    report[FEAT_COMMAND_B] = 0;
    /* filled in by the caller, who knows about the hardware (main.c) */
    report[FEAT_STACK_USED] = 0;
    report[FEAT_STACK_TOTAL] = 0;
}
