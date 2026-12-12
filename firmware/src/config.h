/*
 * config.h - everything you are likely to want to change
 *
 * 色の割り当て・既定のタイムアウト・明るさ・「不明」と起動直後の表示は
 * すべてこのファイルにある。変えたら `make` し直して書き込む。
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
#define USB_BCD_DEVICE     0x0010 /* firmware 0.1.0 */
#define USB_STR_MANUFACTURER "usb-status-lamp"
#define USB_STR_PRODUCT      "USB Status Lamp"
#define USB_MAX_POWER_MA   100

#define FW_VERSION         0x01   /* high nibble = major, low nibble = minor */
#define PROTOCOL_VERSION   1

/* ---- LED pin: P1.7 (CH552E pin 4) --------------------------------------
 * LED_PIN_ADDR is the bit address of the port bit (P1 = 0x90, so P1.7 = 0x97).
 */
#define LED_PIN_ADDR       0x97
#define LED_PORT_MASK      0x80   /* bit 7 of P1 */

/* ---- defaults (volatile: back to these on every power-up) --------------- */
#define DEFAULT_BRIGHTNESS 32     /* 0..255 */
#define DEFAULT_TIMEOUT_S  60     /* seconds without an Output report before
                                     the lamp shows STATE_UNKNOWN; 0 = never */

/* ---- state byte = (mode << 4) | color ----------------------------------- */
#define MODE_SOLID         0x0
#define MODE_BLINK         0x1    /* 1 Hz */
#define MODE_BLINK_FAST    0x2    /* about 4 Hz */
#define MODE_BREATHE       0x3    /* about 5 s per breath */
#define MODE_COUNT         4      /* modes >= MODE_COUNT are shown as solid */

#define COLOR_OFF          0x0
#define COLOR_GREEN        0x1
#define COLOR_BLUE         0x2
#define COLOR_YELLOW       0x3
#define COLOR_RED          0x4
#define COLOR_PURPLE       0x5
#define COLOR_CYAN         0x6
#define COLOR_WHITE        0x7
#define COLOR_ORANGE       0x8

#define STATE(mode, color) (uint8_t)(((mode) << 4) | (color))

/* Shown when no Output report arrived for the timeout: the host stopped
 * talking (hung OS, dead service), so the last colour can not be trusted. */
#define STATE_UNKNOWN      STATE(MODE_BLINK, COLOR_PURPLE)

/* Shown from power-up / USB reset / resume until the first Output report. */
#define STATE_BOOT         STATE(MODE_BREATHE, COLOR_WHITE)

/* ---- colour table: index -> R, G, B at full brightness ------------------
 * 16 entries. Unused ones are dark. Edit freely; the host only sends the
 * index, so host-side names in host/usb_status_lamp.py should follow.
 */
#define COLOR_TABLE                                   \
    {   0,   0,   0 }, /* 0 off      */               \
    {   0, 255,   0 }, /* 1 green    */               \
    {   0,   0, 255 }, /* 2 blue     */               \
    { 255, 150,   0 }, /* 3 yellow   */               \
    { 255,   0,   0 }, /* 4 red      */               \
    { 160,   0, 255 }, /* 5 purple   */               \
    {   0, 255, 255 }, /* 6 cyan     */               \
    { 255, 255, 255 }, /* 7 white    */               \
    { 255,  60,   0 }, /* 8 orange   */               \
    {   0,   0,   0 }, /* 9  (free)  */               \
    {   0,   0,   0 }, /* 10 (free)  */               \
    {   0,   0,   0 }, /* 11 (free)  */               \
    {   0,   0,   0 }, /* 12 (free)  */               \
    {   0,   0,   0 }, /* 13 (free)  */               \
    {   0,   0,   0 }, /* 14 (free)  */               \
    {   0,   0,   0 }  /* 15 (free)  */

/* ---- animation timing, in 10 ms ticks ----------------------------------- */
#define TICK_HZ            100
#define BLINK_PERIOD       100    /* 1 Hz, half on / half off */
#define BLINK_FAST_PERIOD  24     /* ~4 Hz */
#define BREATHE_PERIOD     512    /* must stay 512 (uses an 8-bit ramp) */

#endif /* CONFIG_H */
