/*
 * usb.h - USB device: enumeration and the HID reports
 *
 * The interrupt handler does not touch the lamp. It leaves what the host
 * sent in the variables below and sets a bit in usb_events; the main loop
 * picks them up with interrupts off.
 *
 * SPDX-License-Identifier: MIT
 */
#ifndef USB_H
#define USB_H

#include <stdint.h>
#include "ch552.h"
#include "protocol.h"

#define USB_EVT_STATE      0x01 /* Output report: usb_rx_state             */
#define USB_EVT_CONFIG     0x02 /* Feature report: brightness and timeout  */
#define USB_EVT_LINK       0x04 /* bus reset, or resume from suspend       */
#define USB_EVT_BOOTLOADER 0x08 /* host asked for the USB bootloader       */

extern volatile uint8_t  usb_events;
extern volatile uint8_t  usb_rx_state;
extern volatile uint8_t  usb_rx_brightness;
extern volatile uint16_t usb_rx_timeout;
extern volatile uint8_t  usb_suspended; /* bus idle: host asleep or off     */

/* What GET_REPORT(Feature) returns. The main loop keeps it up to date and
 * must write it with interrupts off. */
extern uint8_t usb_feature[FEATURE_REPORT_SIZE];

void usb_init(void);
void usb_detach(void);

/* SDCC needs the prototype visible in the file that defines main(). */
void usb_isr(void) __interrupt(INT_NO_USB);

#endif /* USB_H */
