/*
 * Host-side test of the control-transfer logic in src/usb.c.
 *
 * This file plays the USB controller and the host: it puts a packet into
 * the endpoint 0 buffer, sets the registers the way the CH552 datasheet
 * says the controller does, and calls the interrupt handler. It checks the
 * firmware's side of the conversation (packet sizes, DATA0/DATA1, when a
 * request takes effect). The real controller and a real host are not
 * involved, so this does not replace a test on hardware.
 *
 * SPDX-License-Identifier: MIT
 */
#include <stdint.h>
#include <stdio.h>
#include <string.h>

/* Must come first: it has the same include guard as src/ch552.h, so the
 * real register header is skipped when usb.c asks for it. */
#include "mock/ch552.h"

/* the registers */
uint8_t USB_INT_FG, UIF_BUS_RST, UIF_TRANSFER, UIF_SUSPEND, U_TOG_OK;
uint8_t USB_INT_ST, USB_MIS_ST, USB_RX_LEN, USB_INT_EN, USB_CTRL, USB_DEV_AD;
uint8_t UDEV_CTRL, UEP1_CTRL, UEP1_T_LEN, UEP0_CTRL, UEP0_T_LEN;
uint8_t UEP4_1_MOD, UEP2_3_MOD, UEP0_DMA_L, UEP0_DMA_H, UEP1_DMA_L, UEP1_DMA_H;
uint8_t IE_USB;

#include "../src/usb.c" /* gives access to its static buffers */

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

enum { ACK = 0, NAK = -1, STALL = -2 };

static void transfer_interrupt(uint8_t token)
{
    USB_INT_ST = token; /* endpoint 0 */
    UIF_TRANSFER = 1;
    usb_isr();
    CHECK(UIF_TRANSFER == 0);
}

/* SETUP is always accepted, whatever the endpoint was set to answer. */
static void host_setup(uint8_t type, uint8_t request, uint16_t value,
                       uint16_t index, uint16_t length)
{
    ep0_buf[0] = type;
    ep0_buf[1] = request;
    ep0_buf[2] = value & 0xFF;
    ep0_buf[3] = value >> 8;
    ep0_buf[4] = index & 0xFF;
    ep0_buf[5] = index >> 8;
    ep0_buf[6] = length & 0xFF;
    ep0_buf[7] = length >> 8;
    USB_RX_LEN = 8;
    U_TOG_OK = 1;
    transfer_interrupt(UIS_TOKEN_SETUP);
}

/* IN token: returns the packet length, or NAK / STALL. *toggle gets 0/1. */
static int host_in(uint8_t *data, int *toggle)
{
    uint8_t n;

    switch (UEP0_CTRL & MASK_UEP_T_RES) {
    case UEP_T_RES_NAK:
        return NAK;
    case UEP_T_RES_STALL:
        return STALL;
    default:
        break;
    }
    n = UEP0_T_LEN;
    CHECK(n <= EP0_SIZE);
    memcpy(data, ep0_buf, n);
    *toggle = (UEP0_CTRL & bUEP_T_TOG) ? 1 : 0;
    transfer_interrupt(UIS_TOKEN_IN);
    return n;
}

/* OUT token with a DATA0/DATA1 packet. */
static int host_out(const uint8_t *data, uint8_t n, int toggle)
{
    switch (UEP0_CTRL & MASK_UEP_R_RES) {
    case UEP_R_RES_NAK:
        return NAK;
    case UEP_R_RES_STALL:
        return STALL;
    default:
        break;
    }
    if (n) {
        memcpy(ep0_buf, data, n);
    }
    USB_RX_LEN = n;
    U_TOG_OK = (((UEP0_CTRL & bUEP_R_TOG) ? 1 : 0) == toggle);
    transfer_interrupt(UIS_TOKEN_OUT);
    return ACK;
}

/* wValue of the HID report requests: report type, then Report ID */
#define FEATURE_VALUE ((HID_REPORT_FEATURE << 8) | REPORT_ID_FEATURE)
#define ANSI_VALUE ((HID_REPORT_OUTPUT << 8) | REPORT_ID_ANSI)
#define RGB_VALUE ((HID_REPORT_OUTPUT << 8) | REPORT_ID_RGB)

/* A whole control read. Returns the number of bytes, or STALL. */
static int control_read(uint8_t type, uint8_t request, uint16_t value,
                        uint16_t index, uint16_t length, uint8_t *out)
{
    uint8_t packet[EP0_SIZE];
    int total = 0;
    int expected_toggle = 1;
    int toggle = 0;
    int n;

    host_setup(type, request, value, index, length);
    for (;;) {
        n = host_in(packet, &toggle);
        if (n == STALL) {
            return STALL;
        }
        CHECK(n >= 0); /* data must be ready right after SETUP */
        if (n < 0) {
            return n;
        }
        CHECK(toggle == expected_toggle);
        expected_toggle ^= 1;
        CHECK(total + n <= length); /* never more than asked for */
        memcpy(out + total, packet, (size_t)n);
        total += n;
        if (n < EP0_SIZE || total == length) {
            break; /* short packet, or everything asked for */
        }
    }
    /* status stage: zero-length OUT, DATA1 */
    CHECK(host_out(NULL, 0, 1) == ACK);
    /* and after that the endpoint is quiet again */
    CHECK(host_in(packet, &toggle) == NAK);
    return total;
}

/* A whole control write with at most one data packet. */
static int control_write(uint8_t type, uint8_t request, uint16_t value,
                         uint16_t index, const uint8_t *data, uint8_t length)
{
    uint8_t packet[EP0_SIZE];
    int toggle = 0;
    int n;

    host_setup(type, request, value, index, length);
    if (length) {
        n = host_out(data, length, 1);
        if (n != ACK) {
            return n;
        }
    }
    n = host_in(packet, &toggle); /* status stage: zero-length IN, DATA1 */
    if (n < 0) {
        return n;
    }
    CHECK(n == 0);
    CHECK(toggle == 1);
    return ACK;
}

#define GET_DESCRIPTOR(type, index, length, out)                         \
    control_read(0x80, REQ_GET_DESCRIPTOR, (uint16_t)(((type) << 8) | (index)), 0, (length), (out))

static void bus_reset(void)
{
    UIF_BUS_RST = 1;
    usb_isr();
    CHECK(UIF_BUS_RST == 0);
}

static void test_init(void)
{
    usb_init();
    CHECK(USB_CTRL == (bUC_DEV_PU_EN | bUC_INT_BUSY | bUC_DMA_EN));
    CHECK(UDEV_CTRL == (bUD_PD_DIS | bUD_PORT_EN));
    CHECK(USB_INT_EN == (bUIE_SUSPEND | bUIE_TRANSFER | bUIE_BUS_RST));
    CHECK(UEP4_1_MOD == bUEP1_TX_EN);
    CHECK(IE_USB == 1);
    CHECK(USB_DEV_AD == 0);
    /* idle: accept OUT/SETUP, nothing to send */
    CHECK((UEP0_CTRL & MASK_UEP_T_RES) == UEP_T_RES_NAK);
    CHECK((UEP1_CTRL & MASK_UEP_T_RES) == UEP_T_RES_NAK);
    /* the buffers are where the DMA registers point (fixed addresses in the
     * real build; just check the constants are even and do not overlap) */
    CHECK((EP0_BUF_ADDR & 1) == 0 && (EP1_BUF_ADDR & 1) == 0);
    CHECK(EP1_BUF_ADDR >= EP0_BUF_ADDR + sizeof(ep0_buf));
}

static void test_descriptors(void)
{
    uint8_t buf[300];
    int n;

    /* device: Linux first asks for 64 bytes, Windows for 8, then 18 */
    CHECK(device_desc[7] == EP0_SIZE);
    n = GET_DESCRIPTOR(DESC_DEVICE, 0, 64, buf);
    CHECK(n == 18 && memcmp(buf, device_desc, 18) == 0);
    n = GET_DESCRIPTOR(DESC_DEVICE, 0, 8, buf);
    CHECK(n == 8 && memcmp(buf, device_desc, 8) == 0);
    n = GET_DESCRIPTOR(DESC_DEVICE, 0, 18, buf);
    CHECK(n == 18 && memcmp(buf, device_desc, 18) == 0);

    /* configuration: header first, then everything */
    n = GET_DESCRIPTOR(DESC_CONFIG, 0, 9, buf);
    CHECK(n == 9 && memcmp(buf, config_desc, 9) == 0);
    n = GET_DESCRIPTOR(DESC_CONFIG, 0, CONFIG_DESC_SIZE, buf);
    CHECK(n == CONFIG_DESC_SIZE && memcmp(buf, config_desc, CONFIG_DESC_SIZE) == 0);
    n = GET_DESCRIPTOR(DESC_CONFIG, 0, 255, buf);
    CHECK(n == CONFIG_DESC_SIZE && memcmp(buf, config_desc, CONFIG_DESC_SIZE) == 0);
    n = GET_DESCRIPTOR(DESC_CONFIG, 0, 0x1000, buf); /* wLength > 255 */
    CHECK(n == CONFIG_DESC_SIZE);

    /* HID and report descriptors are requested from the interface */
    n = control_read(0x81, REQ_GET_DESCRIPTOR, DESC_HID << 8, 0, 9, buf);
    CHECK(n == HID_DESC_SIZE && memcmp(buf, config_desc + HID_DESC_OFFSET, 9) == 0);
    n = control_read(0x81, REQ_GET_DESCRIPTOR, DESC_HID_REPORT << 8, 0,
                     sizeof(hid_report_desc), buf);
    CHECK(n == (int)sizeof(hid_report_desc) &&
          memcmp(buf, hid_report_desc, sizeof(hid_report_desc)) == 0);
    n = control_read(0x81, REQ_GET_DESCRIPTOR, DESC_HID_REPORT << 8, 0, 255, buf);
    CHECK(n == (int)sizeof(hid_report_desc));

    /* strings */
    n = GET_DESCRIPTOR(DESC_STRING, 0, 255, buf);
    CHECK(n == 4 && buf[0] == 4 && buf[1] == 3 && buf[2] == 0x09 && buf[3] == 0x04);

    const char *expected[] = { NULL, USB_STR_MANUFACTURER, USB_STR_PRODUCT };
    for (int index = 1; index <= 2; index++) {
        size_t chars = strlen(expected[index]);

        /* Linux reads strings with wLength = 255; the result may end on a
         * full packet, which needs a zero-length packet to finish */
        n = GET_DESCRIPTOR(DESC_STRING, index, 255, buf);
        CHECK(n == (int)(2 + 2 * chars));
        CHECK(buf[0] == n && buf[1] == DESC_STRING);
        for (size_t k = 0; k < chars; k++) {
            CHECK(buf[2 + 2 * k] == (uint8_t)expected[index][k]);
            CHECK(buf[3 + 2 * k] == 0);
        }
        /* just the length, as some hosts do first */
        n = GET_DESCRIPTOR(DESC_STRING, index, 2, buf);
        CHECK(n == 2 && buf[0] == 2 + 2 * chars);
        /* exactly the length */
        n = GET_DESCRIPTOR(DESC_STRING, index, (uint16_t)(2 + 2 * chars), buf);
        CHECK(n == (int)(2 + 2 * chars));
    }

    /* things we do not have */
    CHECK(GET_DESCRIPTOR(DESC_STRING, 3, 255, buf) == STALL);
    CHECK(GET_DESCRIPTOR(0x06, 0, 10, buf) == STALL); /* device qualifier */
    /* and a STALL does not outlive the next SETUP */
    CHECK(GET_DESCRIPTOR(DESC_DEVICE, 0, 18, buf) == 18);
}

static void test_zero_length_packet(void)
{
    uint8_t packet[EP0_SIZE];
    int toggle;

    /* The Feature report is exactly one full packet. Asked with a larger
     * wLength, one more, empty packet must follow: it is the only way the
     * host can tell that the reply is over. (No descriptor ends on a full
     * packet any more since the product string became "Nodi", so the
     * report stands in for them; ep0_fit() and the IN handler are shared.) */
    CHECK(FEATURE_REPORT_SIZE == EP0_SIZE);
    host_setup(0xA1, HID_GET_REPORT, FEATURE_VALUE, 0, 255);
    CHECK(host_in(packet, &toggle) == EP0_SIZE);
    CHECK(toggle == 1);
    CHECK(host_in(packet, &toggle) == 0);
    CHECK(toggle == 0);
    CHECK(host_in(packet, &toggle) == NAK);
    CHECK(host_out(NULL, 0, 1) == ACK);

    /* Asked for exactly one packet, no empty packet: the host already knows. */
    host_setup(0xA1, HID_GET_REPORT, FEATURE_VALUE, 0, EP0_SIZE);
    CHECK(host_in(packet, &toggle) == EP0_SIZE);
    CHECK(host_in(packet, &toggle) == NAK);
    CHECK(host_out(NULL, 0, 1) == ACK);
}

static void test_enumeration(void)
{
    uint8_t buf[64];
    uint8_t packet[EP0_SIZE];
    int toggle;

    bus_reset();
    CHECK(USB_DEV_AD == 0);

    /* SET_ADDRESS takes effect only after its status stage */
    host_setup(0x00, REQ_SET_ADDRESS, 37, 0, 0);
    CHECK(USB_DEV_AD == 0);
    CHECK(host_in(packet, &toggle) == 0);
    CHECK(toggle == 1);
    CHECK(USB_DEV_AD == 37);

    CHECK(control_read(0x80, REQ_GET_CONFIGURATION, 0, 0, 1, buf) == 1);
    CHECK(buf[0] == 0);
    CHECK(control_write(0x00, REQ_SET_CONFIGURATION, 1, 0, NULL, 0) == ACK);
    CHECK(control_read(0x80, REQ_GET_CONFIGURATION, 0, 0, 1, buf) == 1);
    CHECK(buf[0] == 1);
    CHECK(control_write(0x00, REQ_SET_CONFIGURATION, 2, 0, NULL, 0) == STALL);

    CHECK(control_read(0x80, REQ_GET_STATUS, 0, 0, 2, buf) == 2);
    CHECK(buf[0] == 0 && buf[1] == 0);
    CHECK(control_read(0x81, REQ_GET_INTERFACE, 0, 0, 1, buf) == 1);
    CHECK(buf[0] == 0);

    /* what Linux usbhid sends while probing */
    CHECK(control_write(0x21, HID_SET_IDLE, 0, 0, NULL, 0) == ACK);

    /* a second reset (the OS re-enumerating) starts from scratch */
    bus_reset();
    CHECK(USB_DEV_AD == 0);
    CHECK(control_read(0x80, REQ_GET_CONFIGURATION, 0, 0, 1, buf) == 1);
    CHECK(buf[0] == 0);
}

static void test_endpoint_halt(void)
{
    uint8_t buf[8];

    CHECK(control_write(0x02, REQ_SET_FEATURE, 0, 0x81, NULL, 0) == ACK);
    CHECK((UEP1_CTRL & MASK_UEP_T_RES) == UEP_T_RES_STALL);
    CHECK(control_read(0x82, REQ_GET_STATUS, 0, 0x81, 2, buf) == 2);
    CHECK(buf[0] == 1);
    CHECK(control_write(0x02, REQ_CLEAR_FEATURE, 0, 0x81, NULL, 0) == ACK);
    CHECK((UEP1_CTRL & MASK_UEP_T_RES) == UEP_T_RES_NAK);
    CHECK(control_read(0x82, REQ_GET_STATUS, 0, 0x81, 2, buf) == 2);
    CHECK(buf[0] == 0);
    /* remote wakeup is not supported */
    CHECK(control_write(0x00, REQ_SET_FEATURE, 1, 0, NULL, 0) == STALL);
}

/* SET_REPORT(Output) the way a host sends a numbered report: the Report ID
 * in wValue and again as the first byte of the data. */
static int write_output(const uint8_t *report, uint8_t length)
{
    return control_write(0x21, HID_SET_REPORT,
                         (uint16_t)((HID_REPORT_OUTPUT << 8) | report[0]), 0,
                         report, length);
}

static void clear_events(void)
{
    usb_events = 0;
    usb_rx_ignored = 0;
    usb_rx_mode = 0;
    memset((void *)usb_rx_data, 0xEE, sizeof(usb_rx_data));
}

static void test_ansi_report(void)
{
    uint8_t report[ANSI_REPORT_SIZE] = { REPORT_ID_ANSI, 0 };

    /* every value of the byte arrives unchanged */
    for (int value = 0; value < 256; value++) {
        report[1] = (uint8_t)value;
        clear_events();
        CHECK(write_output(report, sizeof(report)) == ACK);
        CHECK(usb_events == USB_EVT_WRITE);
        CHECK(usb_rx_mode == REPORT_ID_ANSI);
        CHECK(usb_rx_data[0] == value);
        CHECK(usb_rx_ignored == 0);
    }
}

static void test_rgb_report(void)
{
    static const uint8_t samples[][4] = {
        { 0x00, 0x00, 0x00, 0x00 },
        { 0xFF, 0xFF, 0xFF, 0xFF },
        { 0x30, 0xFF, 0x80, 0x00 }, /* the example in docs/protocol.md */
        { 0xC0, 0x01, 0x02, 0x03 },
        { 0x4F, 0x12, 0x34, 0x56 }, /* reserved bits set: passed on as is */
    };

    for (size_t i = 0; i < sizeof(samples) / sizeof(samples[0]); i++) {
        uint8_t report[RGB_REPORT_SIZE] = { REPORT_ID_RGB };

        memcpy(report + 1, samples[i], 4);
        clear_events();
        CHECK(write_output(report, sizeof(report)) == ACK);
        CHECK(usb_events == USB_EVT_WRITE);
        CHECK(usb_rx_mode == REPORT_ID_RGB);
        CHECK(memcmp((const void *)usb_rx_data, samples[i], 4) == 0);
        CHECK(usb_rx_ignored == 0);
    }
}

static void test_padded_reports_are_accepted(void)
{
    /* Some host stacks send every Output report at the length of the
     * longest one. The extra bytes must not turn a good report into an
     * ignored one. */
    uint8_t ansi[RGB_REPORT_SIZE] = { REPORT_ID_ANSI, 0x32, 0, 0, 0 };
    uint8_t rgb[EP0_SIZE] = { REPORT_ID_RGB, 0x30, 0xFF, 0x80, 0x00 };

    clear_events();
    CHECK(write_output(ansi, sizeof(ansi)) == ACK);
    CHECK(usb_events == USB_EVT_WRITE);
    CHECK(usb_rx_mode == REPORT_ID_ANSI && usb_rx_data[0] == 0x32);

    clear_events();
    CHECK(write_output(rgb, sizeof(rgb)) == ACK);
    CHECK(usb_events == USB_EVT_WRITE);
    CHECK(usb_rx_mode == REPORT_ID_RGB);
    CHECK(usb_rx_data[0] == 0x30 && usb_rx_data[1] == 0xFF &&
          usb_rx_data[2] == 0x80 && usb_rx_data[3] == 0x00);
}

/* One ignored report: acknowledged on the bus, counted, nothing else. */
#define CHECK_IGNORED(expr)                                               \
    do {                                                                  \
        clear_events();                                                   \
        CHECK((expr) == ACK);                                             \
        CHECK(usb_events == USB_EVT_IGNORED);                             \
        CHECK(usb_rx_ignored == 1);                                       \
        CHECK(usb_rx_mode == 0 && usb_rx_data[0] == 0xEE);                \
    } while (0)

static void test_ignored_reports(void)
{
    uint8_t report[EP0_SIZE] = { 0 };

    /* unknown Report IDs, every one of them */
    for (int id = 0; id < 256; id++) {
        if (id == REPORT_ID_ANSI || id == REPORT_ID_RGB) {
            continue;
        }
        report[0] = (uint8_t)id;
        report[1] = 0x32;
        CHECK_IGNORED(write_output(report, RGB_REPORT_SIZE));
    }

    /* too short for its ID */
    report[0] = REPORT_ID_ANSI;
    CHECK_IGNORED(write_output(report, ANSI_REPORT_SIZE - 1));
    report[0] = REPORT_ID_RGB;
    for (uint8_t n = 1; n < RGB_REPORT_SIZE; n++) {
        CHECK_IGNORED(write_output(report, n));
    }

    /* the ID in the request and the ID in the data disagree */
    report[0] = REPORT_ID_RGB;
    CHECK_IGNORED(control_write(0x21, HID_SET_REPORT,
                                (HID_REPORT_OUTPUT << 8) | REPORT_ID_ANSI, 0,
                                report, RGB_REPORT_SIZE));
    report[0] = REPORT_ID_ANSI;
    CHECK_IGNORED(control_write(0x21, HID_SET_REPORT,
                                (HID_REPORT_OUTPUT << 8) | REPORT_ID_RGB, 0,
                                report, RGB_REPORT_SIZE));

    /* an Output report with no data at all */
    CHECK_IGNORED(control_write(0x21, HID_SET_REPORT,
                                (HID_REPORT_OUTPUT << 8) | REPORT_ID_ANSI, 0,
                                NULL, 0));

    /* longer than one packet: cannot even be received, so it is refused
     * on the bus, and counted all the same */
    clear_events();
    host_setup(0x21, HID_SET_REPORT, (HID_REPORT_OUTPUT << 8) | REPORT_ID_RGB,
               0, EP0_SIZE + 1);
    CHECK(host_out(report, EP0_SIZE, 1) == STALL);
    CHECK(usb_events == USB_EVT_IGNORED && usb_rx_ignored == 1);

    /* the count adds up between two visits of the main loop, and stops at
     * 255 instead of wrapping */
    clear_events();
    report[0] = 0x7F;
    for (int i = 0; i < 300; i++) {
        CHECK(write_output(report, 2) == ACK);
        CHECK(usb_rx_ignored == (i < 255 ? i + 1 : 255));
    }

    /* a good report after bad ones: both are reported */
    report[0] = REPORT_ID_ANSI;
    report[1] = 0x02;
    CHECK(write_output(report, ANSI_REPORT_SIZE) == ACK);
    CHECK(usb_events == (USB_EVT_IGNORED | USB_EVT_WRITE));
    CHECK(usb_rx_mode == REPORT_ID_ANSI && usb_rx_data[0] == 0x02);

    /* an Input report does not exist: that is a protocol error, not a
     * report to ignore */
    clear_events();
    CHECK(control_write(0x21, HID_SET_REPORT, (1 << 8) | REPORT_ID_ANSI, 0,
                        report, ANSI_REPORT_SIZE) == STALL);
    CHECK(usb_events == 0);
}

static void test_repeated_data_packet_is_ignored(void)
{
    uint8_t packet[EP0_SIZE];
    uint8_t good[ANSI_REPORT_SIZE] = { REPORT_ID_ANSI, 0x02 };
    uint8_t stale[ANSI_REPORT_SIZE] = { REPORT_ID_ANSI, 0x01 };
    int toggle;

    clear_events();
    host_setup(0x21, HID_SET_REPORT, (HID_REPORT_OUTPUT << 8) | REPORT_ID_ANSI,
               0, ANSI_REPORT_SIZE);
    /* a DATA0 packet where DATA1 is expected is a stale repeat: not even
     * an "ignored report", it simply did not happen */
    CHECK(host_out(stale, sizeof(stale), 0) == ACK);
    CHECK(usb_events == 0);
    CHECK(host_in(packet, &toggle) == NAK); /* still waiting for the data */
    CHECK(host_out(good, sizeof(good), 1) == ACK);
    CHECK(usb_events == USB_EVT_WRITE && usb_rx_data[0] == 0x02);
    CHECK(host_in(packet, &toggle) == 0);
}

/* The host did not see the ACK of its data packet and sends the same
 * packet again (same DATA1). The transfer must still finish: the status
 * packet stays armed, and whatever the report asked for happens once. */
static void test_retransmitted_data_packet(void)
{
    uint8_t packet[EP0_SIZE];
    uint8_t ansi[ANSI_REPORT_SIZE] = { REPORT_ID_ANSI, 0x32 };
    uint8_t unknown[2] = { 0x09, 0x00 };
    uint8_t feature[FEATURE_REPORT_SIZE] = { REPORT_ID_FEATURE };
    int toggle;

    /* an Output report, its data packet delivered three times */
    clear_events();
    host_setup(0x21, HID_SET_REPORT, ANSI_VALUE, 0, sizeof(ansi));
    CHECK(host_out(ansi, sizeof(ansi), 1) == ACK);
    CHECK(usb_events == USB_EVT_WRITE);
    usb_events = 0;
    CHECK(host_out(ansi, sizeof(ansi), 1) == ACK);
    CHECK(host_out(ansi, sizeof(ansi), 1) == ACK);
    CHECK(usb_events == 0);                 /* taken once               */
    CHECK(host_in(packet, &toggle) == 0);   /* status: zero length ...  */
    CHECK(toggle == 1);                     /* ... DATA1                */
    CHECK(host_in(packet, &toggle) == NAK); /* and only once            */
    CHECK(usb_rx_ignored == 0);

    /* a report that is ignored is counted once, not once per copy */
    clear_events();
    host_setup(0x21, HID_SET_REPORT, (HID_REPORT_OUTPUT << 8) | 0x09, 0,
               sizeof(unknown));
    CHECK(host_out(unknown, sizeof(unknown), 1) == ACK);
    CHECK(host_out(unknown, sizeof(unknown), 1) == ACK);
    CHECK(usb_rx_ignored == 1);
    CHECK(host_in(packet, &toggle) == 0);
    CHECK(host_in(packet, &toggle) == NAK);

    /* the bootloader request: armed by the first copy, fired by the
     * status stage, exactly once */
    feature[FEAT_LIMIT] = 128;
    feature[FEAT_TIMEOUT_L] = 60;
    feature[FEAT_COMMAND_A] = BOOTLOADER_MAGIC_A;
    feature[FEAT_COMMAND_B] = BOOTLOADER_MAGIC_B;
    clear_events();
    host_setup(0x21, HID_SET_REPORT, FEATURE_VALUE, 0, FEATURE_REPORT_SIZE);
    CHECK(host_out(feature, FEATURE_REPORT_SIZE, 1) == ACK);
    CHECK(usb_events == USB_EVT_CONFIG);
    CHECK(host_out(feature, FEATURE_REPORT_SIZE, 1) == ACK); /* the repeat */
    CHECK(usb_events == USB_EVT_CONFIG);
    CHECK(host_in(packet, &toggle) == 0);
    CHECK(toggle == 1);
    CHECK(usb_events == (USB_EVT_CONFIG | USB_EVT_BOOTLOADER));
    usb_events = 0;
    CHECK(host_in(packet, &toggle) == NAK);
    CHECK(host_out(feature, FEATURE_REPORT_SIZE, 1) == ACK); /* a late repeat */
    CHECK(usb_events == 0);

    /* the same for the last packet of a read: a repeated status packet
     * (zero-length OUT, DATA1) changes nothing */
    host_setup(0xA1, HID_GET_REPORT, FEATURE_VALUE, 0, FEATURE_REPORT_SIZE);
    CHECK(host_in(packet, &toggle) == FEATURE_REPORT_SIZE);
    CHECK(host_out(NULL, 0, 1) == ACK);
    CHECK(host_out(NULL, 0, 1) == ACK);
    CHECK(host_in(packet, &toggle) == NAK);
    /* and the next request works */
    clear_events();
    CHECK(write_output(ansi, sizeof(ansi)) == ACK);
    CHECK(usb_events == USB_EVT_WRITE);
}

/* SET_REPORT and GET_REPORT must come as what they are: the right
 * direction, to interface 0, with as much data as announced. */
static void test_request_validation(void)
{
    uint8_t packet[EP0_SIZE];
    uint8_t buf[64];
    uint8_t ansi[RGB_REPORT_SIZE] = { REPORT_ID_ANSI, 0x32, 0, 0, 0 };
    uint8_t feature[FEATURE_REPORT_SIZE] = { REPORT_ID_FEATURE };
    int toggle;

    /* direction: a "write" request marked device-to-host, and a "read"
     * request marked host-to-device */
    clear_events();
    host_setup(0xA1, HID_SET_REPORT, ANSI_VALUE, 0, ANSI_REPORT_SIZE);
    CHECK(host_in(packet, &toggle) == STALL);
    CHECK(control_write(0xA1, HID_SET_IDLE, 0, 0, NULL, 0) == STALL);
    CHECK(control_read(0x21, HID_GET_REPORT, FEATURE_VALUE, 0,
                       FEATURE_REPORT_SIZE, buf) == STALL);
    CHECK(usb_events == 0 && usb_rx_ignored == 0);

    /* interface: there is only number 0 (wIndex, both bytes) */
    CHECK(control_write(0x21, HID_SET_REPORT, ANSI_VALUE, 1, ansi,
                        ANSI_REPORT_SIZE) == STALL);
    CHECK(control_write(0x21, HID_SET_REPORT, ANSI_VALUE, 0x0100, ansi,
                        ANSI_REPORT_SIZE) == STALL);
    CHECK(control_write(0x21, HID_SET_REPORT, FEATURE_VALUE, 1, feature,
                        FEATURE_REPORT_SIZE) == STALL);
    CHECK(control_read(0xA1, HID_GET_REPORT, FEATURE_VALUE, 1,
                       FEATURE_REPORT_SIZE, buf) == STALL);
    CHECK(control_write(0x21, HID_SET_IDLE, 0, 2, NULL, 0) == STALL);
    CHECK(usb_events == 0 && usb_rx_ignored == 0);

    /* length: fewer bytes than wLength announced. Not processed, counted
     * (it was meant as an Output report), and refused at the status stage. */
    clear_events();
    host_setup(0x21, HID_SET_REPORT, RGB_VALUE, 0, RGB_REPORT_SIZE);
    ansi[0] = REPORT_ID_RGB;
    CHECK(host_out(ansi, 2, 1) == ACK);
    CHECK(usb_events == USB_EVT_IGNORED && usb_rx_ignored == 1);
    CHECK(host_in(packet, &toggle) == STALL);
    /* more bytes than announced */
    clear_events();
    host_setup(0x21, HID_SET_REPORT, ANSI_VALUE, 0, ANSI_REPORT_SIZE);
    ansi[0] = REPORT_ID_ANSI;
    CHECK(host_out(ansi, RGB_REPORT_SIZE, 1) == ACK);
    CHECK(usb_events == USB_EVT_IGNORED && usb_rx_ignored == 1);
    CHECK(host_in(packet, &toggle) == STALL);
    /* the same for the Feature report, which is not counted */
    clear_events();
    feature[FEAT_LIMIT] = 5;
    host_setup(0x21, HID_SET_REPORT, FEATURE_VALUE, 0, FEATURE_REPORT_SIZE);
    CHECK(host_out(feature, FEATURE_REPORT_MIN, 1) == ACK);
    CHECK(usb_events == 0 && usb_rx_ignored == 0);
    CHECK(host_in(packet, &toggle) == STALL);
    /* a refused transfer does not outlive the next SETUP */
    CHECK(control_read(0xA1, HID_GET_REPORT, FEATURE_VALUE, 0,
                       FEATURE_REPORT_SIZE, buf) == FEATURE_REPORT_SIZE);

    /* what must keep working: an ANSI report padded to the length of the
     * longest Output report (what Windows sends), and a Feature report of
     * the length it had before the stack figures were added */
    clear_events();
    CHECK(control_write(0x21, HID_SET_REPORT, ANSI_VALUE, 0, ansi,
                        RGB_REPORT_SIZE) == ACK);
    CHECK(usb_events == USB_EVT_WRITE && usb_rx_mode == REPORT_ID_ANSI &&
          usb_rx_data[0] == 0x32);
    clear_events();
    CHECK(control_write(0x21, HID_SET_REPORT, FEATURE_VALUE, 0, feature,
                        FEATURE_REPORT_MIN) == ACK);
    CHECK(usb_events == USB_EVT_CONFIG && usb_rx_limit == 5);
}

/* Good and bad reports between two visits of the main loop: the firmware
 * has to know which came last. */
static void test_arrival_order(void)
{
    uint8_t good[ANSI_REPORT_SIZE] = { REPORT_ID_ANSI, 0x02 };
    uint8_t bad[2] = { 0x09, 0x00 };

    clear_events();
    usb_rx_ignored_last = 0;
    CHECK(write_output(good, sizeof(good)) == ACK);
    CHECK(usb_rx_ignored_last == 0);
    CHECK(write_output(bad, sizeof(bad)) == ACK);      /* good, then bad */
    CHECK(usb_events == (USB_EVT_WRITE | USB_EVT_IGNORED));
    CHECK(usb_rx_ignored == 1 && usb_rx_ignored_last == 1);

    clear_events();
    CHECK(write_output(bad, sizeof(bad)) == ACK);
    CHECK(usb_rx_ignored_last == 1);
    CHECK(write_output(good, sizeof(good)) == ACK);    /* bad, then good */
    CHECK(usb_events == (USB_EVT_WRITE | USB_EVT_IGNORED));
    CHECK(usb_rx_ignored == 1 && usb_rx_ignored_last == 0);

    /* an RGB report clears it as well; a Feature report does not touch it */
    CHECK(write_output(bad, sizeof(bad)) == ACK);
    uint8_t feature[FEATURE_REPORT_SIZE] = { REPORT_ID_FEATURE };
    CHECK(control_write(0x21, HID_SET_REPORT, FEATURE_VALUE, 0, feature,
                        FEATURE_REPORT_SIZE) == ACK);
    CHECK(usb_rx_ignored_last == 1);
    uint8_t rgb[RGB_REPORT_SIZE] = { REPORT_ID_RGB, 0x30, 1, 2, 3 };
    CHECK(write_output(rgb, sizeof(rgb)) == ACK);
    CHECK(usb_rx_ignored_last == 0);
}

static void test_feature_report(void)
{
    uint8_t buf[64];
    uint8_t report[FEATURE_REPORT_SIZE] = { REPORT_ID_FEATURE };

    CHECK(FEATURE_REPORT_SIZE <= EP0_SIZE); /* usb.c sends it in one packet */

    /* GET returns what the main loop left in usb_feature, ID first */
    for (int i = 0; i < FEATURE_REPORT_SIZE; i++) {
        usb_feature[i] = (uint8_t)(0xA0 + i);
    }
    usb_feature[FEAT_ID] = REPORT_ID_FEATURE;
    CHECK(control_read(0xA1, HID_GET_REPORT, FEATURE_VALUE, 0,
                       FEATURE_REPORT_SIZE, buf) == FEATURE_REPORT_SIZE);
    CHECK(memcmp(buf, usb_feature, FEATURE_REPORT_SIZE) == 0);
    /* a host may ask for more than the report is long, or for less */
    CHECK(control_read(0xA1, HID_GET_REPORT, FEATURE_VALUE, 0, 64, buf) ==
          FEATURE_REPORT_SIZE);
    CHECK(control_read(0xA1, HID_GET_REPORT, FEATURE_VALUE, 0, EP0_SIZE, buf) ==
          FEATURE_REPORT_SIZE);
    CHECK(control_read(0xA1, HID_GET_REPORT, FEATURE_VALUE, 0, 5, buf) == 5);
    CHECK(memcmp(buf, usb_feature, 5) == 0);

    /* a reader that knows only the first FEATURE_REPORT_MIN bytes (the
     * report has grown at the end since) gets exactly those */
    CHECK(control_read(0xA1, HID_GET_REPORT, FEATURE_VALUE, 0,
                       FEATURE_REPORT_MIN, buf) == FEATURE_REPORT_MIN);
    CHECK(memcmp(buf, usb_feature, FEATURE_REPORT_MIN) == 0);

    /* nothing else can be read */
    for (int id = 0; id < 256; id++) {
        if (id != REPORT_ID_FEATURE) {
            CHECK(control_read(0xA1, HID_GET_REPORT,
                               (uint16_t)((HID_REPORT_FEATURE << 8) | id), 0,
                               FEATURE_REPORT_SIZE, buf) == STALL);
        }
    }
    CHECK(control_read(0xA1, HID_GET_REPORT,
                       (HID_REPORT_OUTPUT << 8) | REPORT_ID_ANSI, 0, 2,
                       buf) == STALL);
    CHECK(control_read(0xA1, HID_GET_REPORT, (1 << 8) | REPORT_ID_ANSI, 0, 2,
                       buf) == STALL);

    /* SET carries the brightness limit and the timeout */
    report[FEAT_LIMIT] = 77;
    report[FEAT_TIMEOUT_L] = 0x2C;
    report[FEAT_TIMEOUT_H] = 0x01; /* 300 s */
    clear_events();
    CHECK(control_write(0x21, HID_SET_REPORT, FEATURE_VALUE, 0, report,
                        FEATURE_REPORT_SIZE) == ACK);
    CHECK(usb_events == USB_EVT_CONFIG);
    CHECK(usb_rx_limit == 77 && usb_rx_timeout == 300);

    /* the last two bytes are optional */
    report[FEAT_LIMIT] = 0;
    report[FEAT_TIMEOUT_L] = 0;
    report[FEAT_TIMEOUT_H] = 0;
    clear_events();
    CHECK(control_write(0x21, HID_SET_REPORT, FEATURE_VALUE, 0, report,
                        FEAT_TIMEOUT_H + 1) == ACK);
    CHECK(usb_events == USB_EVT_CONFIG);
    CHECK(usb_rx_limit == 0 && usb_rx_timeout == 0);
    report[FEAT_LIMIT] = 255;
    report[FEAT_TIMEOUT_L] = 0xFF;
    report[FEAT_TIMEOUT_H] = 0xFF;
    CHECK(control_write(0x21, HID_SET_REPORT, FEATURE_VALUE, 0, report,
                        FEATURE_REPORT_SIZE) == ACK);
    CHECK(usb_rx_limit == 255 && usb_rx_timeout == 0xFFFF);

    /* too short to hold the settings, or not the Feature report's ID:
     * nothing happens (and it is not an ignored Output report either) */
    clear_events();
    CHECK(control_write(0x21, HID_SET_REPORT, FEATURE_VALUE, 0, report,
                        FEAT_TIMEOUT_H) == ACK);
    CHECK(usb_events == 0);
    report[0] = REPORT_ID_ANSI;
    CHECK(control_write(0x21, HID_SET_REPORT, FEATURE_VALUE, 0, report,
                        FEATURE_REPORT_SIZE) == ACK);
    CHECK(control_write(0x21, HID_SET_REPORT,
                        (HID_REPORT_FEATURE << 8) | REPORT_ID_ANSI, 0, report,
                        FEATURE_REPORT_SIZE) == ACK);
    CHECK(usb_events == 0 && usb_rx_ignored == 0);
    report[0] = REPORT_ID_FEATURE;

    /* writing back what was read must not do anything surprising */
    usb_feature[FEAT_COMMAND_A] = 0;
    usb_feature[FEAT_COMMAND_B] = 0;
    clear_events();
    CHECK(control_write(0x21, HID_SET_REPORT, FEATURE_VALUE, 0, usb_feature,
                        FEATURE_REPORT_SIZE) == ACK);
    CHECK(usb_events == USB_EVT_CONFIG);

    /* a report too long for one packet is refused */
    host_setup(0x21, HID_SET_REPORT, FEATURE_VALUE, 0, EP0_SIZE + 1);
    CHECK(host_out(report, EP0_SIZE, 1) == STALL);
    CHECK(usb_rx_ignored == 0); /* counted for Output reports only */
}

static void test_bootloader_request(void)
{
    uint8_t packet[EP0_SIZE];
    uint8_t report[FEATURE_REPORT_SIZE] = { REPORT_ID_FEATURE };
    int toggle;

    report[FEAT_LIMIT] = 128;
    report[FEAT_TIMEOUT_L] = 60;

    /* half the magic is not enough */
    report[FEAT_COMMAND_A] = BOOTLOADER_MAGIC_A;
    clear_events();
    CHECK(control_write(0x21, HID_SET_REPORT, FEATURE_VALUE, 0, report,
                        FEATURE_REPORT_SIZE) == ACK);
    CHECK(!(usb_events & USB_EVT_BOOTLOADER));
    report[FEAT_COMMAND_A] = 0;
    report[FEAT_COMMAND_B] = BOOTLOADER_MAGIC_B;
    CHECK(control_write(0x21, HID_SET_REPORT, FEATURE_VALUE, 0, report,
                        FEATURE_REPORT_SIZE) == ACK);
    CHECK(!(usb_events & USB_EVT_BOOTLOADER));

    /* the full magic: reported only once the host has its status packet,
     * so the transfer ends cleanly before the device drops off the bus */
    report[FEAT_COMMAND_A] = BOOTLOADER_MAGIC_A;
    clear_events();
    host_setup(0x21, HID_SET_REPORT, FEATURE_VALUE, 0, FEATURE_REPORT_SIZE);
    CHECK(host_out(report, FEATURE_REPORT_SIZE, 1) == ACK);
    CHECK(!(usb_events & USB_EVT_BOOTLOADER));
    CHECK(host_in(packet, &toggle) == 0);
    CHECK(usb_events & USB_EVT_BOOTLOADER);

    /* a request abandoned before its status stage does not fire later */
    clear_events();
    host_setup(0x21, HID_SET_REPORT, FEATURE_VALUE, 0, FEATURE_REPORT_SIZE);
    CHECK(host_out(report, FEATURE_REPORT_SIZE, 1) == ACK);
    CHECK(control_write(0x21, HID_SET_IDLE, 0, 0, NULL, 0) == ACK);
    CHECK(!(usb_events & USB_EVT_BOOTLOADER));

    /* a writer that sends only the first FEATURE_REPORT_MIN bytes can
     * still set things and still ask for the bootloader */
    clear_events();
    report[FEAT_LIMIT] = 99;
    host_setup(0x21, HID_SET_REPORT, FEATURE_VALUE, 0, FEATURE_REPORT_MIN);
    CHECK(host_out(report, FEATURE_REPORT_MIN, 1) == ACK);
    CHECK(host_in(packet, &toggle) == 0);
    CHECK(usb_events == (USB_EVT_CONFIG | USB_EVT_BOOTLOADER));
    CHECK(usb_rx_limit == 99);
    /* the bytes after the command are read-only: they cannot trigger it */
    memset(report, 0, sizeof(report));
    report[0] = REPORT_ID_FEATURE;
    report[FEAT_STACK_USED] = BOOTLOADER_MAGIC_A;
    report[FEAT_STACK_TOTAL] = BOOTLOADER_MAGIC_B;
    clear_events();
    CHECK(control_write(0x21, HID_SET_REPORT, FEATURE_VALUE, 0, report,
                        FEATURE_REPORT_SIZE) == ACK);
    CHECK(usb_events == USB_EVT_CONFIG);

    /* the magic in an Output report means nothing */
    clear_events();
    report[0] = REPORT_ID_RGB;
    CHECK(write_output(report, FEATURE_REPORT_SIZE) == ACK);
    CHECK(usb_events == USB_EVT_WRITE);
}

static void test_reset_and_suspend(void)
{
    usb_events = 0;
    bus_reset();
    CHECK(usb_events == USB_EVT_LINK);
    CHECK(usb_suspended == 0);

    /* the bus goes quiet */
    usb_events = 0;
    USB_MIS_ST = bUMS_SUSPEND;
    UIF_SUSPEND = 1;
    usb_isr();
    CHECK(UIF_SUSPEND == 0);
    CHECK(usb_suspended == 1);
    CHECK(usb_events == 0);

    /* and wakes up without a reset: the lamp starts over */
    USB_MIS_ST = 0;
    UIF_SUSPEND = 1;
    usb_isr();
    CHECK(usb_suspended == 0);
    CHECK(usb_events == USB_EVT_LINK);

    /* a reset while suspended wakes it too */
    USB_MIS_ST = bUMS_SUSPEND;
    UIF_SUSPEND = 1;
    usb_isr();
    CHECK(usb_suspended == 1);
    USB_MIS_ST = 0;
    bus_reset();
    CHECK(usb_suspended == 0);
}

static void test_garbage(void)
{
    uint8_t packet[EP0_SIZE];
    int toggle;

    /* a SETUP packet of the wrong size */
    memset(ep0_buf, 0, sizeof(ep0_buf));
    USB_RX_LEN = 3;
    transfer_interrupt(UIS_TOKEN_SETUP);
    CHECK(host_in(packet, &toggle) == STALL);

    /* vendor request */
    CHECK(control_write(0x40, 0x55, 0, 0, NULL, 0) == STALL);
    /* class request to something that is not the interface */
    packet[0] = REPORT_ID_ANSI;
    packet[1] = 0x02;
    clear_events();
    CHECK(control_write(0x22, HID_SET_REPORT,
                        (HID_REPORT_OUTPUT << 8) | REPORT_ID_ANSI, 0, packet,
                        ANSI_REPORT_SIZE) == STALL);
    CHECK(usb_events == 0);
    /* unexpected OUT while idle is swallowed */
    bus_reset();
    clear_events();
    CHECK(host_out(packet, 2, 0) == ACK);
    CHECK(usb_events == 0);

    /* every request type and code, with a full packet of data: nothing may
     * crash or leave the endpoint stuck */
    memset(packet, 0x5A, sizeof(packet));
    for (int type = 0; type < 256; type++) {
        for (int request = 0; request < 256; request++) {
            host_setup((uint8_t)type, (uint8_t)request, 0x0300, 0, EP0_SIZE);
            host_in(packet, &toggle);
            host_out(packet, EP0_SIZE, 1);
            host_in(packet, &toggle);
        }
    }
    bus_reset();
    clear_events();
    uint8_t buf[32];
    CHECK(GET_DESCRIPTOR(DESC_DEVICE, 0, 18, buf) == 18);
    /* and reports still get through */
    packet[0] = REPORT_ID_ANSI;
    packet[1] = 0x32;
    CHECK(write_output(packet, ANSI_REPORT_SIZE) == ACK);
    CHECK(usb_events == USB_EVT_WRITE && usb_rx_data[0] == 0x32);
}

int main(void)
{
    test_init();
    test_descriptors();
    test_zero_length_packet();
    test_enumeration();
    test_endpoint_halt();
    test_ansi_report();
    test_rgb_report();
    test_padded_reports_are_accepted();
    test_ignored_reports();
    test_repeated_data_packet_is_ignored();
    test_retransmitted_data_packet();
    test_request_validation();
    test_arrival_order();
    test_feature_report();
    test_bootloader_request();
    test_reset_and_suspend();
    test_garbage();

    printf("test_usb: %d checks, %d failed\n", checks, failures);
    return failures ? 1 : 0;
}
