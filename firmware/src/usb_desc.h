/*
 * usb_desc.h - USB descriptors
 *
 * Included by usb.c (firmware) and by tests/test_desc.c (host), so that the
 * bytes the device will send are the bytes the tests check. Include it from
 * one .c file only: the tables are static.
 *
 * SPDX-License-Identifier: MIT
 */
#ifndef USB_DESC_H
#define USB_DESC_H

#include <stdint.h>
#include "config.h"
#include "protocol.h"

#ifdef __SDCC
#define DESC_ROM __code
#else
#define DESC_ROM
#endif

/* 16 rather than 8, so that the Feature report (16 bytes with its Report
 * ID) fits in one packet of the control endpoint, which usb.c relies on
 * for both reading and writing it. It fills that packet exactly: the next
 * field added to it needs a larger EP0_SIZE or multi-packet reports. */
#define EP0_SIZE 16
#define EP1_SIZE 8

/* Vendor-defined HID with three numbered reports in one collection:
 *
 *   ID 0x01  Output   1 byte   ANSI 16-colour mode
 *   ID 0x02  Output   4 bytes  full-colour RGB mode
 *   ID 0x03  Feature  15 bytes status and settings
 *
 * (sizes here without the Report ID byte, as the descriptor counts them).
 * Every field is a plain byte array, which is what Linux hidraw, Windows
 * (HidD_SetOutputReport / HidD_GetFeature) and hidapi expect of a vendor
 * device. There is no Input report. */
static const uint8_t DESC_ROM hid_report_desc[] = {
    0x06, 0x00, 0xFF,          /* Usage Page (Vendor 0xFF00)             */
    0x09, 0x01,                /* Usage (1)                              */
    0xA1, 0x01,                /* Collection (Application)               */
    0x15, 0x00,                /*   Logical Minimum (0)                  */
    0x26, 0xFF, 0x00,          /*   Logical Maximum (255)                */
    0x75, 0x08,                /*   Report Size (8)                      */

    0x85, REPORT_ID_ANSI,      /*   Report ID (1)                        */
    0x95, ANSI_REPORT_SIZE - 1, /*  Report Count (1)                     */
    0x09, 0x02,                /*   Usage (2): ANSI colour mode          */
    0x91, 0x02,                /*   Output (Data, Var, Abs)              */

    0x85, REPORT_ID_RGB,       /*   Report ID (2)                        */
    0x95, RGB_REPORT_SIZE - 1, /*   Report Count (4)                     */
    0x09, 0x03,                /*   Usage (3): RGB colour mode           */
    0x91, 0x02,                /*   Output (Data, Var, Abs)              */

    0x85, REPORT_ID_FEATURE,   /*   Report ID (3)                        */
    0x95, FEATURE_REPORT_SIZE - 1, /* Report Count (15)                  */
    0x09, 0x04,                /*   Usage (4): status and settings       */
    0xB1, 0x02,                /*   Feature (Data, Var, Abs)             */
    0xC0                       /* End Collection                         */
};

static const uint8_t DESC_ROM device_desc[18] = {
    18,                        /* bLength                                */
    0x01,                      /* bDescriptorType: device                */
    0x10, 0x01,                /* bcdUSB 1.10 (full speed)               */
    0x00, 0x00, 0x00,          /* class / subclass / protocol: interface */
    EP0_SIZE,                  /* bMaxPacketSize0                        */
    USB_VID & 0xFF, USB_VID >> 8,
    USB_PID & 0xFF, USB_PID >> 8,
    USB_BCD_DEVICE & 0xFF, USB_BCD_DEVICE >> 8,
    1,                         /* iManufacturer                          */
    2,                         /* iProduct                               */
    0,                         /* iSerialNumber: none                    */
    1                          /* bNumConfigurations                     */
};

#define CONFIG_DESC_SIZE 34
#define HID_DESC_OFFSET  18 /* of the HID descriptor inside config_desc   */
#define HID_DESC_SIZE    9

static const uint8_t DESC_ROM config_desc[CONFIG_DESC_SIZE] = {
    /* configuration */
    9, 0x02, CONFIG_DESC_SIZE, 0,
    1,                         /* bNumInterfaces                         */
    1,                         /* bConfigurationValue                    */
    0,                         /* iConfiguration                         */
    0x80,                      /* bus powered, no remote wakeup          */
    USB_MAX_POWER_MA / 2,      /* bMaxPower, 2 mA units                  */
    /* interface 0: HID, no boot protocol */
    9, 0x04, 0, 0,
    1,                         /* bNumEndpoints                          */
    0x03, 0x00, 0x00,          /* HID / no subclass / no protocol        */
    0,                         /* iInterface                             */
    /* HID */
    HID_DESC_SIZE, 0x21, 0x11, 0x01,
    0x00,                      /* bCountryCode                           */
    1,                         /* bNumDescriptors                        */
    0x22, sizeof(hid_report_desc), 0,
    /* endpoint 1 IN, interrupt. HID needs one; it always answers NAK
     * because there is no Input report. */
    7, 0x05, 0x81, 0x03, EP1_SIZE, 0,
    100                        /* bInterval, ms                          */
};

static const uint8_t DESC_ROM lang_desc[4] = { 4, 0x03, 0x09, 0x04 };

/* Strings are kept as ASCII and expanded to UTF-16LE while sending. */
static const char DESC_ROM str_manufacturer[] = USB_STR_MANUFACTURER;
static const char DESC_ROM str_product[] = USB_STR_PRODUCT;

#endif /* USB_DESC_H */
