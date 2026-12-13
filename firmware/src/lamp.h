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

/* Reset everything, including the brightness limit and the timeout, to the
 * defaults. */
void lamp_init(void);

/* The USB link came (back) up: bus reset or resume. Forget the last write
 * and show STATE_BOOT until the host writes again. Keeps limit and timeout. */
void lamp_link_reset(void);

/* The host wrote report 0x01 (ANSI mode): `value` is the byte after the
 * Report ID. */
void lamp_write_ansi(uint8_t value);

/* The host wrote report 0x02 (RGB mode): `data` is the four bytes after
 * the Report ID (control, R, G, B). */
void lamp_write_rgb(const uint8_t *data);

/* The host wrote `count` Output reports that had to be ignored (unknown
 * Report ID, or too short). They do not count as a sign of life. */
void lamp_write_ignored(uint8_t count);

/* Everything the USB side collected since the last call, in the order it
 * arrived: at most one good report (`mode` = its Report ID and `data` the
 * bytes after the ID, or mode 0 for none) and `ignored` bad ones.
 * `ignored_last` tells whether the newest report of the lot was a bad one,
 * which is what LAMP_FLAG_IGNORED reports. */
void lamp_host_batch(uint8_t mode, const uint8_t *data, uint8_t ignored,
                     uint8_t ignored_last);

void lamp_set_limit(uint8_t limit);
void lamp_set_timeout(uint16_t seconds);

/* Call every 10 ms. */
void lamp_tick(void);

/* Current colour for a WS2812, in wire order (G, R, B). When `suspended`
 * is non-zero the result is dark. */
void lamp_render(uint8_t *grb, uint8_t suspended);

/* Fill the Feature report (FEATURE_REPORT_SIZE bytes, Report ID first). */
void lamp_get_feature(uint8_t *report);

#endif /* LAMP_H */
