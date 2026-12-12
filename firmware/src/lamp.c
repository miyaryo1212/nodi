/*
 * lamp.c - lamp state machine
 *
 * Pure logic: what the host last said, whether that is still fresh, and
 * which colour that means right now. No registers are touched here, so the
 * same file is compiled with gcc for the unit tests in firmware/tests.
 *
 * SPDX-License-Identifier: MIT
 */
#include "lamp.h"
#include "config.h"

#ifdef __SDCC
#define ROM __code
#else
#define ROM
#endif

static const uint8_t ROM color_table[16][3] = { COLOR_TABLE };

static uint8_t  host_state;  /* last Output report                         */
static uint8_t  flags;       /* LAMP_FLAG_*                                */
static uint8_t  brightness;
static uint16_t timeout_s;   /* 0 = never time out                         */
static uint8_t  idle_ticks;  /* 0..TICK_HZ-1                               */
static uint16_t idle_s;      /* whole seconds since the last Output report */
static uint16_t phase;       /* animation position, in ticks               */

static void restart_clock(void)
{
    idle_ticks = 0;
    idle_s = 0;
    phase = 0;
}

void lamp_link_reset(void)
{
    host_state = 0;
    flags = LAMP_FLAG_BOOT;
    restart_clock();
}

void lamp_init(void)
{
    brightness = DEFAULT_BRIGHTNESS;
    timeout_s = DEFAULT_TIMEOUT_S;
    lamp_link_reset();
}

uint8_t lamp_shown_state(void)
{
    if (flags & LAMP_FLAG_STALE) {
        return STATE_UNKNOWN;
    }
    if (flags & LAMP_FLAG_BOOT) {
        return STATE_BOOT;
    }
    return host_state;
}

void lamp_host_write(uint8_t state)
{
    /* Restart the animation only when what is shown actually changes, so a
     * host that rewrites the same state every few seconds does not make a
     * blink or a breath stutter. */
    uint8_t before = lamp_shown_state();

    host_state = state;
    flags = 0;
    idle_ticks = 0;
    idle_s = 0;
    if (state != before) {
        phase = 0;
    }
}

void lamp_set_brightness(uint8_t value)
{
    brightness = value;
}

void lamp_set_timeout(uint16_t seconds)
{
    timeout_s = seconds;
    /* A shorter timeout can already be over; a longer or disabled one can
     * bring a stale lamp back to what the host last said. */
    if (seconds != 0 && idle_s >= seconds) {
        if (!(flags & LAMP_FLAG_STALE)) {
            flags |= LAMP_FLAG_STALE;
            phase = 0;
        }
    } else if (flags & LAMP_FLAG_STALE) {
        flags &= (uint8_t)~LAMP_FLAG_STALE;
        phase = 0;
    }
}

static uint16_t period_of(uint8_t mode)
{
    switch (mode) {
    case MODE_BLINK:
        return BLINK_PERIOD;
    case MODE_BLINK_FAST:
        return BLINK_FAST_PERIOD;
    case MODE_BREATHE:
        return BREATHE_PERIOD;
    default:
        return 1;
    }
}

void lamp_tick(void)
{
    if (++phase >= period_of(lamp_shown_state() >> 4)) {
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

/* Brightness of the current animation frame, 0..255. */
static uint8_t level_of(uint8_t mode)
{
    uint8_t ramp;

    switch (mode) {
    case MODE_BLINK:
        return (phase < BLINK_PERIOD / 2) ? 255 : 0;
    case MODE_BLINK_FAST:
        return (phase < BLINK_FAST_PERIOD / 2) ? 255 : 0;
    case MODE_BREATHE:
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
    uint8_t state = lamp_shown_state();
    uint8_t color = state & 0x0F;
    uint8_t gain;

    if (suspended) {
        grb[0] = 0;
        grb[1] = 0;
        grb[2] = 0;
        return;
    }
    gain = scale(level_of(state >> 4), brightness);
    /* A breath never goes fully dark. The floor is applied after the
     * brightness, because at a low brightness the bottom of the ramp would
     * otherwise round down to nothing. */
    if (gain == 0 && (state >> 4) == MODE_BREATHE && brightness != 0) {
        gain = 1;
    }
    grb[0] = scale(color_table[color][1], gain);
    grb[1] = scale(color_table[color][0], gain);
    grb[2] = scale(color_table[color][2], gain);
}

void lamp_get_feature(uint8_t *report)
{
    report[FEAT_STATE] = host_state;
    report[FEAT_SHOWN] = lamp_shown_state();
    report[FEAT_FLAGS] = flags;
    report[FEAT_BRIGHTNESS] = brightness;
    report[FEAT_TIMEOUT_L] = (uint8_t)timeout_s;
    report[FEAT_TIMEOUT_H] = (uint8_t)(timeout_s >> 8);
    report[FEAT_PROTOCOL] = PROTOCOL_VERSION;
    report[FEAT_COMMAND] = 0;
}
