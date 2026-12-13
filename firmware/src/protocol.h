/*
 * protocol.h - the HID reports, as seen from the host (docs/protocol.md)
 *
 * Three reports, told apart by their Report ID. On the wire and in every
 * host API the ID is the first byte of the report; the sizes and offsets
 * below include it.
 *
 *   0x01  Output   2 bytes   ANSI 16-colour mode
 *   0x02  Output   5 bytes   full-colour RGB mode
 *   0x03  Feature 16 bytes   status and settings
 *
 * SPDX-License-Identifier: MIT
 */
#ifndef PROTOCOL_H
#define PROTOCOL_H

/* Version 3: two colour modes selected by Report ID. (Version 1 packed a
 * colour and a mode into one byte without Report IDs; version 2 used a
 * pattern table.) */
#define PROTOCOL_VERSION      3

#define REPORT_ID_ANSI        0x01
#define REPORT_ID_RGB         0x02
#define REPORT_ID_FEATURE     0x03

/* ---- control field: the high nibble of the first byte after the ID, the
 * same in both modes -------------------------------------------------------
 *
 *   bit 7-6  pattern        bit 5-4  brightness
 */
#define CTRL_PATTERN_SHIFT    6
#define CTRL_BRIGHTNESS_SHIFT 4
#define CTRL_MASK             0xF0

#define PATTERN_SOLID         0 /* steady                                  */
#define PATTERN_BLINK         1 /* slow blink, 1 Hz                        */
#define PATTERN_DOUBLE        2 /* two short flashes every second          */
#define PATTERN_BREATHE       3 /* about 5 s per breath                    */

#define BRIGHTNESS_STANDARD   0 /* 25 % of the brightness limit            */
#define BRIGHTNESS_LOW        1 /* 10 %                                    */
#define BRIGHTNESS_HIGH       2 /* 50 %                                    */
#define BRIGHTNESS_MAX        3 /* 100 %                                   */

#define CTRL(pattern, brightness) \
    (((pattern) << CTRL_PATTERN_SHIFT) | ((brightness) << CTRL_BRIGHTNESS_SHIFT))

/* ---- report 0x01: ANSI 16-colour mode -------------------------------------
 *   byte 0  Report ID (0x01)
 *   byte 1  bit 7-6 pattern, bit 5-4 brightness, bit 3-0 ANSI colour 0..15
 */
#define ANSI_REPORT_SIZE      2
#define ANSI_COLOR_MASK       0x0F
#define ANSI_BYTE(pattern, brightness, color) \
    (CTRL(pattern, brightness) | (color))

/* ---- report 0x02: full-colour RGB mode ------------------------------------
 *   byte 0  Report ID (0x02)
 *   byte 1  bit 7-6 pattern, bit 5-4 brightness, bit 3-0 reserved (ignored)
 *   byte 2  R      byte 3  G      byte 4  B
 */
#define RGB_REPORT_SIZE       5

/* ---- report 0x03: Feature ---------------------------------------------------
 * R = read by the host, W = written by the host (other bytes are ignored
 * when written).
 */
#define FEATURE_REPORT_SIZE   16
#define FEAT_ID               0  /*     Report ID (0x03)                    */
#define FEAT_PROTOCOL         1  /* R   PROTOCOL_VERSION                    */
#define FEAT_FLAGS            2  /* R   LAMP_FLAG_*                         */
#define FEAT_IGNORED          3  /* R   Output reports ignored so far, 255 = 255 or more */
#define FEAT_MODE             4  /* R   Report ID of the last accepted Output report, 0 = none yet */
#define FEAT_LAST             5  /* R   its first byte (mode 2: reserved bits cleared) */
#define FEAT_R                6  /* R   its colour: as written (mode 2) or  */
#define FEAT_G                7  /*     from the firmware's palette (mode 1) */
#define FEAT_B                8
#define FEAT_LIMIT            9  /* R/W brightness limit 0..255: what "100 %" means */
#define FEAT_TIMEOUT_L        10 /* R/W seconds, little endian, 0 = never    */
#define FEAT_TIMEOUT_H        11
#define FEAT_COMMAND_A        12 /* R   0;  W: magic, see below             */
#define FEAT_COMMAND_B        13 /* R   0;  W: magic, see below             */
#define FEAT_STACK_USED       14 /* R   most stack ever in use, bytes       */
#define FEAT_STACK_TOTAL      15 /* R   stack there is, bytes               */

/* Fields are only ever added at the end. A reader that asks for the first
 * 14 bytes still gets what it always got, so this did not need a new
 * protocol version; a reader must accept a report longer than it knows and
 * treat fields beyond the end of a shorter one as "not reported". */
#define FEATURE_REPORT_MIN    14

#define LAMP_FLAG_STALE       0x01 /* timeout elapsed: showing STATE_UNKNOWN */
#define LAMP_FLAG_BOOT        0x02 /* no Output report since power-up / reset: showing STATE_BOOT */
#define LAMP_FLAG_IGNORED     0x04 /* the most recent Output report was ignored (unknown ID or too short) */
#define LAMP_FLAG_STACK_LOW   0x08 /* fewer than 16 bytes of stack have never been used */

/* Writing a Feature report whose command bytes are these restarts the chip
 * into its USB bootloader. A report read back from the device never has
 * them, so read-modify-write is safe. */
#define BOOTLOADER_MAGIC_A    0xB0
#define BOOTLOADER_MAGIC_B    0x07

#endif /* PROTOCOL_H */
