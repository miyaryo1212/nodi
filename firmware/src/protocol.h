/*
 * protocol.h - the HID reports, as seen from the host (docs/protocol.md)
 *
 * SPDX-License-Identifier: MIT
 */
#ifndef PROTOCOL_H
#define PROTOCOL_H

/* Version 2: the Output report is a pattern number. (Version 1 packed a
 * colour and a mode into the byte.) */
#define PROTOCOL_VERSION    2

/* Output report, 1 byte: the number of a row in the pattern table
 * (PATTERN_TABLE in config.h). */
#define OUTPUT_REPORT_SIZE  1

/* Feature report, 8 bytes. */
#define FEATURE_REPORT_SIZE 8
#define FEAT_STATE          0 /* R   last Output report                    */
#define FEAT_SHOWN          1 /* R   pattern on the LED right now          */
#define FEAT_FLAGS          2 /* R   LAMP_FLAG_*                           */
#define FEAT_BRIGHTNESS     3 /* R/W 0..255                                */
#define FEAT_TIMEOUT_L      4 /* R/W seconds, little endian, 0 = never     */
#define FEAT_TIMEOUT_H      5
#define FEAT_PROTOCOL       6 /* R   PROTOCOL_VERSION; W: magic, see below */
#define FEAT_COMMAND        7 /* R   0;                W: magic, see below */

#define LAMP_FLAG_STALE     0x01 /* timeout elapsed: showing STATE_UNKNOWN  */
#define LAMP_FLAG_BOOT      0x02 /* no Output report since power-up / reset */
#define LAMP_FLAG_UNDEFINED 0x04 /* the last Output report has no table row */

/* Writing a Feature report whose bytes 6 and 7 are these restarts the chip
 * into its USB bootloader. A report read back from the device never has
 * them, so read-modify-write is safe. */
#define BOOTLOADER_MAGIC_6  0x07
#define BOOTLOADER_MAGIC_7  0xB0

#endif /* PROTOCOL_H */
