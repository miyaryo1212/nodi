/*
 * usb.c - USB device for the CH552: enumeration and the HID reports
 *
 * Endpoint 0 does everything: the two Output reports (colour modes) and
 * the Feature report (status / settings) all travel as HID class requests,
 * because the device has no interrupt OUT endpoint. Endpoint 1 IN exists only because
 * HID requires an interrupt IN endpoint; it always answers NAK.
 *
 * Everything here except usb_init() and usb_detach() runs inside the USB
 * interrupt.
 *
 * SPDX-License-Identifier: MIT
 */
#include "usb.h"
#include "usb_desc.h"

/* Endpoint buffers. The controller reads and writes them directly (DMA), so
 * they sit at fixed, even addresses in xRAM. A receive buffer must be two
 * bytes longer than the largest packet (datasheet 16.3). */
#define EP0_BUF_ADDR 0x0000
#define EP1_BUF_ADDR 0x0014
static __xdata __at(EP0_BUF_ADDR) uint8_t ep0_buf[EP0_SIZE + 2];
static __xdata __at(EP1_BUF_ADDR) uint8_t ep1_buf[EP1_SIZE + 2];

volatile uint8_t  usb_events;
volatile uint8_t  usb_rx_mode;
volatile uint8_t  usb_rx_data[4];
volatile uint8_t  usb_rx_ignored;
volatile uint8_t  usb_rx_ignored_last;
volatile uint8_t  usb_rx_limit;
volatile uint16_t usb_rx_timeout;
volatile uint8_t  usb_suspended;
__idata uint8_t usb_feature[FEATURE_REPORT_SIZE];

/* USB standard requests */
#define REQ_GET_STATUS        0x00
#define REQ_CLEAR_FEATURE     0x01
#define REQ_SET_FEATURE       0x03
#define REQ_SET_ADDRESS       0x05
#define REQ_GET_DESCRIPTOR    0x06
#define REQ_GET_CONFIGURATION 0x08
#define REQ_SET_CONFIGURATION 0x09
#define REQ_GET_INTERFACE     0x0A
#define REQ_SET_INTERFACE     0x0B
/* HID class requests */
#define HID_GET_REPORT        0x01
#define HID_GET_IDLE          0x02
#define HID_GET_PROTOCOL      0x03
#define HID_SET_REPORT        0x09
#define HID_SET_IDLE          0x0A
#define HID_SET_PROTOCOL      0x0B
#define HID_REPORT_OUTPUT     2
#define HID_REPORT_FEATURE    3

#define DESC_DEVICE           0x01
#define DESC_CONFIG           0x02
#define DESC_STRING           0x03
#define DESC_HID              0x21
#define DESC_HID_REPORT       0x22

#define NO_ADDRESS            0xFF

/* Where the control transfer on endpoint 0 is. */
#define EP0_IDLE        0
#define EP0_DATA_IN     1 /* sending data, then expecting a zero-length OUT */
#define EP0_DATA_OUT    2 /* expecting the report of a SET_REPORT           */
#define EP0_STATUS_IN   3 /* sending the zero-length status packet          */
static uint8_t ep0_state;

/* The SETUP packet, saved because the buffer is reused for the data. */
static uint8_t req_type;
static uint8_t req_code;
static uint8_t req_value_l;
static uint8_t req_value_h;
static uint8_t req_index_l;
static uint8_t req_index_h;
static uint8_t req_length; /* wLength, clamped to 255 */

/* Data still to send in the data stage. */
static const uint8_t __code *tx_ptr;
static uint8_t tx_left;     /* bytes of the descriptor not yet sent        */
static uint8_t tx_zlp;      /* finish with a zero-length packet            */
static uint8_t tx_string;   /* tx_ptr is ASCII, expand to a string descr.  */
static uint8_t tx_pos;      /* position inside the string descriptor       */
static uint8_t tx_strlen;   /* its bLength                                 */

static uint8_t rx_report_type;
static uint8_t rx_report_id;
static uint8_t pending_address = NO_ADDRESS;
static uint8_t pending_bootloader;
static uint8_t configuration;

static void ep0_load_packet(void)
{
    uint8_t n = (tx_left > EP0_SIZE) ? EP0_SIZE : tx_left;
    uint8_t i;
    uint8_t b;

    for (i = 0; i < n; i++) {
        if (!tx_string) {
            b = *tx_ptr++;
        } else if (tx_pos == 0) {
            b = tx_strlen;
        } else if (tx_pos == 1) {
            b = DESC_STRING;
        } else if (tx_pos & 1) {
            b = 0; /* high byte of a UTF-16LE code unit */
        } else {
            b = *tx_ptr++;
        }
        tx_pos++;
        ep0_buf[i] = b;
    }
    tx_left -= n;
    UEP0_T_LEN = n;
}

/* Fit a reply of `size` bytes to what the host asked for, and note whether
 * it has to end with a zero-length packet: when it is shorter than asked
 * and ends on a full packet, that is the only way the host can tell that
 * it is over. */
static uint8_t ep0_fit(uint8_t size)
{
    tx_zlp = 0;
    if (size > req_length) {
        return req_length;
    }
    if (size < req_length && (size % EP0_SIZE) == 0) {
        tx_zlp = 1;
    }
    return size;
}

/* Start the data stage of an IN request with `size` bytes from tx_ptr. */
static void ep0_start_in(uint8_t size)
{
    tx_left = ep0_fit(size);
    tx_pos = 0;
    ep0_load_packet();
    ep0_state = EP0_DATA_IN;
}

/* Reply with `size` bytes (one packet at most) already in ep0_buf. */
static void ep0_reply(uint8_t size)
{
    tx_left = 0;
    UEP0_T_LEN = ep0_fit(size);
    ep0_state = EP0_DATA_IN;
}

static void ep0_send_string(const char __code *text, uint8_t chars)
{
    tx_ptr = (const uint8_t __code *)text;
    tx_string = 1;
    tx_strlen = 2 + 2 * chars;
    ep0_start_in(tx_strlen);
}

/* Each handler returns 0 for a request it does not support (-> STALL). When
 * it returns 1 with ep0_state still EP0_IDLE the request has no data stage. */
static uint8_t handle_get_descriptor(void)
{
    tx_string = 0;
    switch (req_value_h) {
    case DESC_DEVICE:
        tx_ptr = device_desc;
        ep0_start_in(sizeof(device_desc));
        return 1;
    case DESC_CONFIG:
        tx_ptr = config_desc;
        ep0_start_in(sizeof(config_desc));
        return 1;
    case DESC_HID:
        tx_ptr = config_desc + HID_DESC_OFFSET;
        ep0_start_in(HID_DESC_SIZE);
        return 1;
    case DESC_HID_REPORT:
        tx_ptr = hid_report_desc;
        ep0_start_in(sizeof(hid_report_desc));
        return 1;
    case DESC_STRING:
        switch (req_value_l) {
        case 0:
            tx_ptr = lang_desc;
            ep0_start_in(sizeof(lang_desc));
            return 1;
        case 1:
            ep0_send_string(str_manufacturer, sizeof(str_manufacturer) - 1);
            return 1;
        case 2:
            ep0_send_string(str_product, sizeof(str_product) - 1);
            return 1;
        default:
            return 0;
        }
    default:
        return 0;
    }
}

static uint8_t handle_standard(void)
{
    switch (req_code) {
    case REQ_GET_DESCRIPTOR:
        return handle_get_descriptor();
    case REQ_SET_ADDRESS:
        /* takes effect after the status stage */
        pending_address = req_value_l & MASK_USB_ADDR;
        return 1;
    case REQ_GET_CONFIGURATION:
        ep0_buf[0] = configuration;
        ep0_reply(1);
        return 1;
    case REQ_SET_CONFIGURATION:
        if (req_value_l > 1) {
            return 0;
        }
        configuration = req_value_l;
        return 1;
    case REQ_GET_STATUS:
        ep0_buf[0] = 0;
        ep0_buf[1] = 0;
        if ((req_type & 0x1F) == 0x02 && req_index_l == 0x81 &&
            (UEP1_CTRL & MASK_UEP_T_RES) == UEP_T_RES_STALL) {
            ep0_buf[0] = 1; /* endpoint halted */
        }
        ep0_reply(2);
        return 1;
    case REQ_GET_INTERFACE:
        ep0_buf[0] = 0;
        ep0_reply(1);
        return 1;
    case REQ_SET_INTERFACE:
        return req_value_l == 0;
    case REQ_CLEAR_FEATURE:
    case REQ_SET_FEATURE:
        /* only ENDPOINT_HALT on endpoint 1 IN */
        if ((req_type & 0x1F) != 0x02 || req_index_l != 0x81 ||
            req_value_l != 0) {
            return 0;
        }
        UEP1_CTRL = bUEP_AUTO_TOG | ((req_code == REQ_SET_FEATURE)
                                         ? UEP_T_RES_STALL
                                         : UEP_T_RES_NAK);
        return 1;
    default:
        return 0;
    }
}

/* An Output report that cannot be used. It is acknowledged all the same
 * (the host did nothing the bus forbids) and only counted, for the Feature
 * report. */
static void count_ignored(void)
{
    if (usb_rx_ignored != 0xFF) {
        usb_rx_ignored++;
    }
    usb_rx_ignored_last = 1; /* the newest Output report was a bad one */
    usb_events |= USB_EVT_IGNORED;
}

static uint8_t handle_hid(void)
{
    uint8_t i;

    /* There is one interface, number 0. */
    if (req_index_l != 0 || req_index_h != 0) {
        return 0;
    }
    /* Requests that read must be device-to-host, requests that write
     * host-to-device: bit 7 of bmRequestType. */
    switch (req_code) {
    case HID_GET_REPORT:
    case HID_GET_IDLE:
    case HID_GET_PROTOCOL:
        if (!(req_type & 0x80)) {
            return 0;
        }
        break;
    default:
        if (req_type & 0x80) {
            return 0;
        }
        break;
    }

    switch (req_code) {
    case HID_GET_REPORT:
        /* wValue: report type in the high byte, Report ID in the low byte */
        if (req_value_h == HID_REPORT_FEATURE &&
            req_value_l == REPORT_ID_FEATURE) {
            for (i = 0; i < FEATURE_REPORT_SIZE; i++) {
                ep0_buf[i] = usb_feature[i];
            }
            ep0_reply(FEATURE_REPORT_SIZE);
            return 1;
        }
        return 0;
    case HID_SET_REPORT:
        if (req_value_h != HID_REPORT_OUTPUT &&
            req_value_h != HID_REPORT_FEATURE) {
            return 0;
        }
        if (req_length > EP0_SIZE) {
            /* longer than any report of ours, and than one packet */
            if (req_value_h == HID_REPORT_OUTPUT) {
                count_ignored();
            }
            return 0;
        }
        if (req_length != 0) {
            rx_report_type = req_value_h;
            rx_report_id = req_value_l;
            ep0_state = EP0_DATA_OUT;
        } else if (req_value_h == HID_REPORT_OUTPUT) {
            count_ignored(); /* an Output report with nothing in it */
        }
        return 1;
    case HID_SET_IDLE:
    case HID_SET_PROTOCOL:
        return 1;
    case HID_GET_IDLE:
        ep0_buf[0] = 0;
        ep0_reply(1);
        return 1;
    case HID_GET_PROTOCOL:
        ep0_buf[0] = 1; /* report protocol */
        ep0_reply(1);
        return 1;
    default:
        return 0;
    }
}

/* The data stage of a SET_REPORT: `n` bytes in ep0_buf, Report ID first.
 * A report may be longer than it needs to be (some hosts pad every Output
 * report to the length of the longest one); the extra bytes are ignored.
 * One that is too short, or has an ID we do not know, is ignored whole. */
static void on_report(uint8_t n)
{
    uint8_t id = ep0_buf[0];

    if (rx_report_type == HID_REPORT_OUTPUT) {
        if (n == 0 || id != rx_report_id) {
            count_ignored();
        } else if (id == REPORT_ID_ANSI && n >= ANSI_REPORT_SIZE) {
            usb_rx_mode = REPORT_ID_ANSI;
            usb_rx_data[0] = ep0_buf[1];
            usb_rx_ignored_last = 0;
            usb_events |= USB_EVT_WRITE;
        } else if (id == REPORT_ID_RGB && n >= RGB_REPORT_SIZE) {
            usb_rx_mode = REPORT_ID_RGB;
            usb_rx_data[0] = ep0_buf[1];
            usb_rx_data[1] = ep0_buf[2];
            usb_rx_data[2] = ep0_buf[3];
            usb_rx_data[3] = ep0_buf[4];
            usb_rx_ignored_last = 0;
            usb_events |= USB_EVT_WRITE;
        } else {
            count_ignored();
        }
        return;
    }

    /* Feature */
    if (n == 0 || id != REPORT_ID_FEATURE || rx_report_id != REPORT_ID_FEATURE) {
        return;
    }
    if (n > FEAT_TIMEOUT_H) {
        usb_rx_limit = ep0_buf[FEAT_LIMIT];
        usb_rx_timeout = ((uint16_t)ep0_buf[FEAT_TIMEOUT_H] << 8) |
                         ep0_buf[FEAT_TIMEOUT_L];
        usb_events |= USB_EVT_CONFIG;
    }
    if (n > FEAT_COMMAND_B && ep0_buf[FEAT_COMMAND_A] == BOOTLOADER_MAGIC_A &&
        ep0_buf[FEAT_COMMAND_B] == BOOTLOADER_MAGIC_B) {
        pending_bootloader = 1; /* after the status stage */
    }
}

static void on_setup(void)
{
    uint8_t ok = 0;

    ep0_state = EP0_IDLE;
    pending_address = NO_ADDRESS;
    pending_bootloader = 0;

    if (USB_RX_LEN == 8) {
        req_type = ep0_buf[0];
        req_code = ep0_buf[1];
        req_value_l = ep0_buf[2];
        req_value_h = ep0_buf[3];
        req_index_l = ep0_buf[4];
        req_index_h = ep0_buf[5];
        req_length = ep0_buf[7] ? 0xFF : ep0_buf[6];

        if ((req_type & 0x60) == 0x00) {
            ok = handle_standard();
        } else if ((req_type & 0x7F) == 0x21) { /* class, to interface */
            ok = handle_hid();
        }
    }

    if (!ok) {
        ep0_state = EP0_IDLE;
        UEP0_CTRL = bUEP_R_TOG | bUEP_T_TOG | UEP_R_RES_STALL | UEP_T_RES_STALL;
        return;
    }

    /* The stage after SETUP always uses DATA1, in both directions. */
    switch (ep0_state) {
    case EP0_DATA_IN:
        UEP0_CTRL = bUEP_R_TOG | bUEP_T_TOG | UEP_R_RES_ACK | UEP_T_RES_ACK;
        break;
    case EP0_DATA_OUT:
        UEP0_T_LEN = 0;
        UEP0_CTRL = bUEP_R_TOG | bUEP_T_TOG | UEP_R_RES_ACK | UEP_T_RES_NAK;
        break;
    default: /* no data stage: straight to the status packet */
        ep0_state = EP0_STATUS_IN;
        UEP0_T_LEN = 0;
        UEP0_CTRL = bUEP_R_TOG | bUEP_T_TOG | UEP_R_RES_ACK | UEP_T_RES_ACK;
        break;
    }
}

static void on_ep0_in(void)
{
    switch (ep0_state) {
    case EP0_DATA_IN:
        if (tx_left != 0 || tx_zlp) {
            if (tx_left == 0) {
                tx_zlp = 0;
            }
            ep0_load_packet();
            UEP0_CTRL ^= bUEP_T_TOG;
        } else {
            /* all sent; the host finishes with a zero-length OUT */
            UEP0_T_LEN = 0;
            UEP0_CTRL = (UEP0_CTRL & ~MASK_UEP_T_RES) | UEP_T_RES_NAK;
        }
        break;
    case EP0_STATUS_IN:
        if (pending_address != NO_ADDRESS) {
            USB_DEV_AD = (USB_DEV_AD & ~MASK_USB_ADDR) | pending_address;
            pending_address = NO_ADDRESS;
        }
        if (pending_bootloader) {
            pending_bootloader = 0;
            usb_events |= USB_EVT_BOOTLOADER;
        }
        /* fall through */
    default:
        ep0_state = EP0_IDLE;
        UEP0_T_LEN = 0;
        UEP0_CTRL = UEP_R_RES_ACK | UEP_T_RES_NAK;
        break;
    }
}

static void on_ep0_out(void)
{
    /* A packet whose DATA0/DATA1 toggle is not the expected one is a repeat
     * of one we already have: the host did not see our ACK and sent it
     * again. The controller acknowledges it once more; nothing here may
     * change, whatever stage the transfer is in. In particular the status
     * packet armed after the first copy must stay armed. */
    if (!U_TOG_OK) {
        return;
    }
    if (ep0_state != EP0_DATA_OUT) {
        /* the status stage of an IN request (or something unexpected) */
        ep0_state = EP0_IDLE;
        UEP0_T_LEN = 0;
        UEP0_CTRL = UEP_R_RES_ACK | UEP_T_RES_NAK;
        return;
    }

    if (USB_RX_LEN != req_length) {
        /* Not the amount of data the request announced: a broken transfer.
         * Refuse it at the status stage, and count it if it was meant to
         * be an Output report. */
        if (rx_report_type == HID_REPORT_OUTPUT) {
            count_ignored();
        }
        ep0_state = EP0_IDLE;
        UEP0_T_LEN = 0;
        UEP0_CTRL = bUEP_T_TOG | UEP_R_RES_ACK | UEP_T_RES_STALL;
        return;
    }

    on_report(USB_RX_LEN);

    ep0_state = EP0_STATUS_IN;
    UEP0_T_LEN = 0;
    UEP0_CTRL = bUEP_T_TOG | UEP_R_RES_ACK | UEP_T_RES_ACK;
}

static void endpoints_reset(void)
{
    ep0_state = EP0_IDLE;
    pending_address = NO_ADDRESS;
    pending_bootloader = 0;
    configuration = 0;
    UEP0_T_LEN = 0;
    UEP0_CTRL = UEP_R_RES_ACK | UEP_T_RES_NAK;
    UEP1_T_LEN = 0;
    UEP1_CTRL = bUEP_AUTO_TOG | UEP_T_RES_NAK;
    USB_DEV_AD = 0x00;
}

void usb_isr(void) __interrupt(INT_NO_USB)
{
    if (UIF_TRANSFER) {
        switch (USB_INT_ST & (MASK_UIS_TOKEN | MASK_UIS_ENDP)) {
        case UIS_TOKEN_SETUP | 0:
            on_setup();
            break;
        case UIS_TOKEN_IN | 0:
            on_ep0_in();
            break;
        case UIS_TOKEN_OUT | 0:
            on_ep0_out();
            break;
        case UIS_TOKEN_IN | 1:
            /* never armed, so this should not happen; stay at NAK */
            UEP1_T_LEN = 0;
            UEP1_CTRL = (UEP1_CTRL & ~MASK_UEP_T_RES) | UEP_T_RES_NAK;
            break;
        default:
            break;
        }
        UIF_TRANSFER = 0;
    }

    if (UIF_BUS_RST) {
        endpoints_reset();
        usb_suspended = 0;
        usb_events |= USB_EVT_LINK;
        UIF_TRANSFER = 0;
        UIF_SUSPEND = 0;
        UIF_BUS_RST = 0;
    }

    if (UIF_SUSPEND) {
        UIF_SUSPEND = 0;
        if (USB_MIS_ST & bUMS_SUSPEND) {
            usb_suspended = 1; /* no traffic: host asleep, off, or absent */
        } else if (usb_suspended) {
            usb_suspended = 0;
            usb_events |= USB_EVT_LINK;
        }
    }
}

void usb_init(void)
{
    usb_events = 0;
    usb_rx_ignored = 0;
    usb_rx_ignored_last = 0;
    usb_suspended = 0;

    USB_CTRL = bUC_RESET_SIE | bUC_CLR_ALL; /* hold the controller in reset */
    USB_CTRL = 0x00;

    UEP0_DMA_H = EP0_BUF_ADDR >> 8;
    UEP0_DMA_L = EP0_BUF_ADDR & 0xFF;
    UEP1_DMA_H = EP1_BUF_ADDR >> 8;
    UEP1_DMA_L = EP1_BUF_ADDR & 0xFF;
    UEP4_1_MOD = bUEP1_TX_EN; /* endpoint 1: IN only; endpoint 4: unused */
    UEP2_3_MOD = 0x00;
    endpoints_reset();

    USB_INT_FG = 0xFF; /* writing 1 clears a flag */
    USB_INT_EN = bUIE_SUSPEND | bUIE_TRANSFER | bUIE_BUS_RST;
    /* full speed, internal D+ pull-up, NAK while an interrupt is pending */
    USB_CTRL = bUC_DEV_PU_EN | bUC_INT_BUSY | bUC_DMA_EN;
    UDEV_CTRL = bUD_PD_DIS | bUD_PORT_EN;
    IE_USB = 1;
}

/* Drop off the bus (pull-up off) and silence the controller. */
void usb_detach(void)
{
    IE_USB = 0;
    USB_INT_EN = 0x00;
    USB_CTRL = bUC_RESET_SIE | bUC_CLR_ALL; /* the reset value */
    UDEV_CTRL = bUD_PD_DIS;
    USB_INT_FG = 0xFF;
}
