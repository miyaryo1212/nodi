/*
 * lamp.h - lamp state machine (no hardware access; also built on the host
 * by firmware/tests)
 *
 * SPDX-License-Identifier: MIT
 */
#ifndef LAMP_H
#define LAMP_H

#include <stdint.h>
#include "protocol.h"

/* Reset everything, including brightness and timeout, to the defaults. */
void lamp_init(void);

/* The USB link came (back) up: bus reset or resume. Forget the last pattern
 * and show STATE_BOOT until the host writes again. Keeps brightness/timeout. */
void lamp_link_reset(void);

/* The host wrote an Output report: `state` is a pattern number (a row of
 * PATTERN_TABLE in config.h). A number without a row is shown as
 * STATE_UNKNOWN and sets LAMP_FLAG_UNDEFINED. */
void lamp_host_write(uint8_t state);

void lamp_set_brightness(uint8_t brightness);
void lamp_set_timeout(uint16_t seconds);

/* Call every 10 ms. */
void lamp_tick(void);

/* Current colour for a WS2812, in wire order (G, R, B). When `suspended`
 * is non-zero the result is dark. */
void lamp_render(uint8_t *grb, uint8_t suspended);

/* The pattern number being shown right now: what the host wrote, or
 * STATE_BOOT / STATE_UNKNOWN when the lamp decides for itself. */
uint8_t lamp_shown_state(void);

/* Fill the Feature report (FEATURE_REPORT_SIZE bytes). */
void lamp_get_feature(uint8_t *report);

#endif /* LAMP_H */
