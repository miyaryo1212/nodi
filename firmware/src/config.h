/*
 * config.h - everything you are likely to want to change
 *
 * パターンの表 (番号 → 色と光り方)・既定のタイムアウト・明るさ・「不明」と
 * 起動直後の表示はすべてこのファイルにある。変えたら `make` し直して書き込む。
 *
 * SPDX-License-Identifier: MIT
 */
#ifndef CONFIG_H
#define CONFIG_H

/* ---- USB identity ------------------------------------------------------
 * 0x1209:0x0001 is the pid.codes *test* PID. It is not unique and must not
 * be used on devices that are sold or redistributed. See README (今後).
 */
#define USB_VID            0x1209
#define USB_PID            0x0001
#define USB_BCD_DEVICE     0x0020 /* firmware 0.2.0 */
#define USB_STR_MANUFACTURER "usb-status-lamp"
#define USB_STR_PRODUCT      "USB Status Lamp"
#define USB_MAX_POWER_MA   100


/* ---- LED pin: P1.7 (CH552E pin 4) --------------------------------------
 * LED_PIN_ADDR is the bit address of the port bit (P1 = 0x90, so P1.7 = 0x97).
 */
#define LED_PIN_ADDR       0x97
#define LED_PORT_MASK      0x80   /* bit 7 of P1 */

/* ---- defaults (volatile: back to these on every power-up) --------------- */
#define DEFAULT_BRIGHTNESS 32     /* 0..255 */
#define DEFAULT_TIMEOUT_S  60     /* seconds without an Output report before
                                     the lamp shows STATE_UNKNOWN; 0 = never */

/* ---- pattern table ---------------------------------------------------------
 * The host writes one byte: the number of a row in this table. A row is a
 * colour and a way of lighting it. To add a pattern, add a row (any free
 * number from 0x00 to 0xFD); nothing else in the firmware needs to change.
 * Give the same row to host/usb_status_lamp.py (PATTERNS) so that the
 * command line knows its name; the host tests fail if the two differ.
 *
 * Rows 0..4 are the basic colours and stay as they are. 0xFE and 0xFF are
 * the two patterns the firmware shows by itself (STATE_BOOT, STATE_UNKNOWN
 * below). A number that has no row is shown as STATE_UNKNOWN, so a host that
 * writes nonsense is noticed.
 *
 *          number  name         colour  mode        meaning
 */
#define PATTERN_TABLE(PATTERN)                                                \
    PATTERN(0x00, off,         OFF,    SOLID)   /* dark                    */ \
    PATTERN(0x01, ok,          GREEN,  SOLID)   /* all is well             */ \
    PATTERN(0x02, maintenance, BLUE,   SOLID)   /* being worked on         */ \
    PATTERN(0x03, warning,     YELLOW, SOLID)   /* worth a look            */ \
    PATTERN(0x04, error,       RED,    SOLID)   /* something failed        */ \
    PATTERN(0x05, critical,    RED,    FAST)    /* needs someone now       */ \
    PATTERN(0x06, attention,   YELLOW, BLINK)   /* needs someone soon      */ \
    PATTERN(0x07, busy,        BLUE,   BREATHE) /* update or backup running */ \
    PATTERN(0x08, standby,     GREEN,  BREATHE) /* idle, waiting           */ \
    PATTERN(0xFE, boot,        WHITE,  BREATHE) /* no word from the host yet */ \
    PATTERN(0xFF, unknown,     PURPLE, BLINK)   /* the host went quiet     */

/* Shown from power-up / USB reset / resume until the first Output report. */
#define STATE_BOOT         PATTERN_boot

/* Shown when no Output report arrived for the timeout: the host stopped
 * talking (hung OS, dead service), so the last pattern can not be trusted.
 * Also shown for a number that has no row. */
#define STATE_UNKNOWN      PATTERN_unknown

/* colours: R, G, B at full brightness */
#define COLOR_OFF            0,   0,   0
#define COLOR_GREEN          0, 255,   0
#define COLOR_BLUE           0,   0, 255
#define COLOR_YELLOW       255, 150,   0
#define COLOR_RED          255,   0,   0
#define COLOR_PURPLE       160,   0, 255
#define COLOR_WHITE        255, 255, 255
#define COLOR_CYAN           0, 255, 255
#define COLOR_ORANGE       255,  60,   0

/* modes */
#define MODE_SOLID         0
#define MODE_BLINK         1      /* 1 Hz */
#define MODE_FAST          2      /* about 4 Hz */
#define MODE_BREATHE       3      /* about 5 s per breath */

/* PATTERN_<name> = number, for every row */
#define PATTERN_AS_ENUM(number, name, color, mode) PATTERN_##name = number,
enum { PATTERN_TABLE(PATTERN_AS_ENUM) PATTERN_END_ };

/* ---- animation timing, in 10 ms ticks ----------------------------------- */
#define TICK_HZ            100
#define BLINK_PERIOD       100    /* 1 Hz, half on / half off */
#define FAST_PERIOD        24     /* ~4 Hz */
#define BREATHE_PERIOD     512    /* must stay 512 (uses an 8-bit ramp) */

#endif /* CONFIG_H */
