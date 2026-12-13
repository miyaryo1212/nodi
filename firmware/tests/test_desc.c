/*
 * Host-side checks of the USB descriptors (src/usb_desc.h): the lengths
 * that have to agree with each other, and what the HID report descriptor
 * actually declares for each Report ID.
 *
 * SPDX-License-Identifier: MIT
 */
#include <stdint.h>
#include <stdio.h>

#include "usb_desc.h"

static int failures;
static int checks;

#define CHECK(cond)                                                      \
    do {                                                                 \
        checks++;                                                        \
        if (!(cond)) {                                                   \
            failures++;                                                  \
            printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond);       \
        }                                                                \
    } while (0)

/* Bits declared per Report ID (index 0 = main items without an ID). */
struct report_sizes {
    unsigned input_bits[256];
    unsigned output_bits[256];
    unsigned feature_bits[256];
    unsigned usage_page;
    int ids_seen;
    int depth;
    int ok;
};

/* Minimal HID short-item parser: enough for a flat descriptor. */
static struct report_sizes parse_report_desc(const uint8_t *d, unsigned len)
{
    static struct report_sizes r;
    unsigned size = 0;
    unsigned count = 0;
    unsigned id = 0;
    unsigned i = 0;

    r.ok = 1;
    while (i < len) {
        uint8_t prefix = d[i++];
        unsigned n = prefix & 0x03;
        uint32_t value = 0;

        if (n == 3) {
            n = 4;
        }
        if (prefix == 0xFE || i + n > len) { /* long item, or truncated */
            r.ok = 0;
            break;
        }
        for (unsigned k = 0; k < n; k++) {
            value |= (uint32_t)d[i + k] << (8 * k);
        }
        i += n;

        switch (prefix & 0xFC) {
        case 0x04: r.usage_page = value; break;      /* Usage Page   */
        case 0x74: size = value; break;              /* Report Size  */
        case 0x94: count = value; break;             /* Report Count */
        case 0x84:                                   /* Report ID    */
            id = value;
            r.ids_seen++;
            if (id == 0 || id > 255) {
                r.ok = 0; /* 0 is not a valid Report ID */
                id = 0;
            }
            break;
        case 0x80: r.input_bits[id] += size * count; break;
        case 0x90: r.output_bits[id] += size * count; break;
        case 0xB0: r.feature_bits[id] += size * count; break;
        case 0xA0: r.depth++; break;                 /* Collection   */
        case 0xC0: r.depth--; break;                 /* End Coll.    */
        default: break;
        }
    }
    return r;
}

int main(void)
{
    /* device descriptor */
    CHECK(sizeof(device_desc) == 18);
    CHECK(device_desc[0] == 18 && device_desc[1] == 0x01);
    CHECK(device_desc[7] == EP0_SIZE);
    CHECK((device_desc[8] | (device_desc[9] << 8)) == USB_VID);
    CHECK((device_desc[10] | (device_desc[11] << 8)) == USB_PID);
    CHECK(device_desc[17] == 1);

    /* configuration: the chain of bLength fields covers it exactly */
    CHECK(sizeof(config_desc) == CONFIG_DESC_SIZE);
    CHECK((config_desc[2] | (config_desc[3] << 8)) == CONFIG_DESC_SIZE);
    unsigned offset = 0;
    unsigned hid_at = 0;
    unsigned endpoints = 0;
    unsigned interfaces = 0;
    while (offset < sizeof(config_desc) && config_desc[offset] != 0) {
        uint8_t type = config_desc[offset + 1];

        if (type == 0x21) {
            hid_at = offset;
        } else if (type == 0x05) {
            endpoints++;
            CHECK(config_desc[offset + 2] == 0x81);       /* EP1 IN     */
            CHECK((config_desc[offset + 3] & 0x03) == 3); /* interrupt  */
            CHECK(config_desc[offset + 4] == EP1_SIZE);
        } else if (type == 0x04) {
            interfaces++;
            CHECK(config_desc[offset + 4] == 1);    /* bNumEndpoints */
            CHECK(config_desc[offset + 5] == 0x03); /* HID           */
        }
        offset += config_desc[offset];
    }
    CHECK(offset == sizeof(config_desc));
    CHECK(interfaces == 1 && endpoints == 1);
    CHECK(config_desc[4] == interfaces);
    CHECK(config_desc[7] & 0x80);                    /* must be set  */
    CHECK(config_desc[8] * 2 == USB_MAX_POWER_MA);

    /* HID descriptor: where usb.c expects it, pointing at the report */
    CHECK(hid_at == HID_DESC_OFFSET);
    CHECK(config_desc[hid_at] == HID_DESC_SIZE);
    CHECK(config_desc[hid_at + 6] == 0x22);
    CHECK((config_desc[hid_at + 7] | (config_desc[hid_at + 8] << 8)) ==
          sizeof(hid_report_desc));

    /* report descriptor: three numbered reports, nothing else */
    struct report_sizes r =
        parse_report_desc(hid_report_desc, sizeof(hid_report_desc));
    CHECK(r.ok);
    CHECK(r.depth == 0);
    CHECK(r.usage_page == 0xFF00);                  /* vendor defined */
    CHECK(r.ids_seen == 3);
    for (unsigned id = 0; id < 256; id++) {
        unsigned output = 0;
        unsigned feature = 0;

        /* the descriptor counts the bytes after the Report ID */
        if (id == REPORT_ID_ANSI) {
            output = 8 * (ANSI_REPORT_SIZE - 1);
        } else if (id == REPORT_ID_RGB) {
            output = 8 * (RGB_REPORT_SIZE - 1);
        } else if (id == REPORT_ID_FEATURE) {
            feature = 8 * (FEATURE_REPORT_SIZE - 1);
        }
        CHECK(r.input_bits[id] == 0);
        CHECK(r.output_bits[id] == output);
        CHECK(r.feature_bits[id] == feature);
    }
    /* what the protocol document promises */
    CHECK(REPORT_ID_ANSI == 1 && ANSI_REPORT_SIZE == 2);
    CHECK(REPORT_ID_RGB == 2 && RGB_REPORT_SIZE == 5);
    CHECK(REPORT_ID_FEATURE == 3 && FEATURE_REPORT_SIZE == 16);
    /* every report fits in one endpoint 0 packet (usb.c relies on it), and
     * the packet size is one USB allows for a full-speed device */
    CHECK(ANSI_REPORT_SIZE <= EP0_SIZE && RGB_REPORT_SIZE <= EP0_SIZE &&
          FEATURE_REPORT_SIZE <= EP0_SIZE);
    CHECK(EP0_SIZE == 8 || EP0_SIZE == 16 || EP0_SIZE == 32 || EP0_SIZE == 64);
    /* the Feature report's fields are inside it and do not overlap */
    CHECK(FEAT_ID == 0 && FEAT_PROTOCOL == 1 && FEAT_FLAGS == 2 &&
          FEAT_IGNORED == 3 && FEAT_MODE == 4 && FEAT_LAST == 5 &&
          FEAT_R == 6 && FEAT_G == 7 && FEAT_B == 8 && FEAT_LIMIT == 9 &&
          FEAT_TIMEOUT_L == 10 && FEAT_TIMEOUT_H == 11 &&
          FEAT_COMMAND_A == 12 && FEAT_COMMAND_B == 13 &&
          FEAT_STACK_USED == 14 && FEAT_STACK_TOTAL == 15);
    CHECK(FEAT_STACK_TOTAL == FEATURE_REPORT_SIZE - 1);
    /* the report only grows at the end: what a reader of the first 14
     * bytes relies on has not moved */
    CHECK(FEATURE_REPORT_MIN == 14 && FEAT_COMMAND_B == FEATURE_REPORT_MIN - 1);

    /* strings: plain ASCII, short enough for a one-byte bLength */
    CHECK(sizeof(str_manufacturer) - 1 <= 126);
    CHECK(sizeof(str_product) - 1 <= 126);
    for (unsigned k = 0; k + 1 < sizeof(str_product); k++) {
        CHECK(str_product[k] >= 0x20 && str_product[k] < 0x7F);
    }
    CHECK(lang_desc[0] == sizeof(lang_desc));

    printf("test_desc: %d checks, %d failed\n", checks, failures);
    return failures ? 1 : 0;
}
