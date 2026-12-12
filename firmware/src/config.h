/*
 * config.h - everything you are likely to want to change
 *
 * ANSI 16 色のパレット・明るさの上限と 4 段階の割合・既定のタイムアウト・
 * 「不明」と起動直後の表示はすべてこのファイルにある。変えたら `make` し直して
 * 書き込む。レポートの形 (ホストとの約束) は protocol.h にある。
 *
 * SPDX-License-Identifier: MIT
 */
#ifndef CONFIG_H
#define CONFIG_H

#include "protocol.h"

/* ---- USB identity ------------------------------------------------------
 * 0x1209:0x0001 is the pid.codes *test* PID. It is not unique and must not
 * be used on devices that are sold or redistributed. See README (今後).
 */
#define USB_VID            0x1209
#define USB_PID            0x0001
#define USB_BCD_DEVICE     0x0030 /* firmware 0.3.0 */
#define USB_STR_MANUFACTURER "usb-status-lamp"
#define USB_STR_PRODUCT      "USB Status Lamp"
#define USB_MAX_POWER_MA   100


/* ---- LED pin: P1.7 (CH552E pin 4) --------------------------------------
 * LED_PIN_ADDR is the bit address of the port bit (P1 = 0x90, so P1.7 = 0x97).
 */
#define LED_PIN_ADDR       0x97
#define LED_PORT_MASK      0x80   /* bit 7 of P1 */

/* ---- defaults (volatile: back to these on every power-up) --------------- */

/* Brightness limit, 0..255: the LED level that the brightness field's
 * "100 %" stands for. A WS2812B at full drive is far too bright to look at
 * on the front of a machine, so the default is half. The host can change it
 * (Feature report), for example to dim everything at night. */
#define DEFAULT_LIMIT      128

/* Seconds without an Output report before the lamp shows STATE_UNKNOWN.
 * 0 = never. */
#define DEFAULT_TIMEOUT_S  60

/* ---- brightness field -------------------------------------------------------
 * The two brightness bits of a report select a share of the limit. Each
 * entry is that share as (n + 1) / 256, in the order of the field's values:
 *
 *                              00 standard  01 low  10 high  11 max
 *                                  25 %      10 %    50 %    100 %
 */
#define BRIGHTNESS_SHARES        {  63,        25,     127,    255  }

/* ---- the lamp's own displays -------------------------------------------------
 * Written like a mode 1 report: pattern, brightness, ANSI colour.
 */

/* Shown from power-up / USB reset / resume until the first Output report. */
#define STATE_BOOT \
    ANSI_BYTE(PATTERN_BREATHE, BRIGHTNESS_STANDARD, ANSI_white)

/* Shown when no Output report arrived for the timeout: the host stopped
 * talking (hung OS, dead service), so the last colour can not be trusted. */
#define STATE_UNKNOWN \
    ANSI_BYTE(PATTERN_BLINK, BRIGHTNESS_STANDARD, ANSI_magenta)

/* ---- ANSI palette: colour number -> R, G, B at full drive ------------------
 * These are not the RGB values a terminal uses. A terminal's "bright"
 * colours differ from the normal ones mostly in brightness, which here is
 * the job of the brightness field; so the upper eight are given a hue or
 * tint of their own that can be told apart on one LED behind translucent
 * plastic. 0 (black) is dark.
 *
 * Starting values, chosen on paper: to be adjusted once seen on the real
 * LED (docs/verification.md).
 *
 *         number  name            R    G    B
 */
#define ANSI_PALETTE(COLOR)                                                   \
    COLOR( 0, black,            0,   0,   0)  /* off                       */ \
    COLOR( 1, red,            255,   0,   0)                                  \
    COLOR( 2, green,            0, 255,   0)                                  \
    COLOR( 3, yellow,         255, 110,   0)  /* amber                     */ \
    COLOR( 4, blue,             0,   0, 255)                                  \
    COLOR( 5, magenta,        170,   0, 255)  /* purple                    */ \
    COLOR( 6, cyan,             0, 255, 255)                                  \
    COLOR( 7, white,          255, 220, 180)  /* soft white                */ \
    COLOR( 8, bright_black,    70,  70,  70)  /* faint white               */ \
    COLOR( 9, bright_red,     255,  80,  70)  /* salmon                    */ \
    COLOR(10, bright_green,   120, 255, 120)  /* mint                      */ \
    COLOR(11, bright_yellow,  255, 190,   0)  /* yellow                    */ \
    COLOR(12, bright_blue,     90, 140, 255)  /* light blue                */ \
    COLOR(13, bright_magenta, 255,  60, 180)  /* pink                      */ \
    COLOR(14, bright_cyan,    140, 255, 255)  /* pale aqua                 */ \
    COLOR(15, bright_white,   255, 255, 255)  /* cold white                */

/* ANSI_<name> = number, for every colour */
#define ANSI_AS_ENUM(number, name, r, g, b) ANSI_##name = number,
enum { ANSI_PALETTE(ANSI_AS_ENUM) ANSI_COLORS_ };

/* ---- animation timing, in 10 ms ticks ----------------------------------- */
#define TICK_HZ            100
#define BLINK_PERIOD       100    /* slow blink: 1 Hz, half on / half off */
#define DOUBLE_PERIOD      100    /* double flash: every second ...       */
#define DOUBLE_ON          8      /* ... two flashes of 80 ms ...         */
#define DOUBLE_GAP         12     /* ... 120 ms apart                     */
#define BREATHE_PERIOD     512    /* must stay 512 (uses an 8-bit ramp)   */

#endif /* CONFIG_H */
