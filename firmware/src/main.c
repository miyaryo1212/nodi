/*
 * usb-status-lamp firmware for the WCH CH552E
 *
 * The host writes a colour as a HID Output report, either one of 16 ANSI
 * colours or an RGB value, with a pattern and a brightness; this shows it on
 * a WS2812B. If the host stops writing, the lamp says so.
 * See docs/protocol.md.
 *
 * SPDX-License-Identifier: MIT
 */
#include <stdint.h>
#include "ch552.h"
#include "config.h"
#include "lamp.h"
#include "stack.h"
#include "usb.h"
#include "ws2812.h"

#ifndef F_CPU
#error "F_CPU is not defined"
#endif

/* Timer 0 counts Fsys / 12 and overflows every 10 ms (one lamp tick). */
#define TICK_COUNTS (F_CPU / 12 / TICK_HZ)
#define TICK_RELOAD (65536 - TICK_COUNTS)

/* Send the colour again this often even when it did not change, in case a
 * glitch upset the LED. In ticks. */
#define REFRESH_TICKS 100

static void clock_init(void)
{
    /* Internal 24 MHz oscillator -> PLL -> Fsys = 16 MHz. The register can
     * only be written within a few clocks of the two SAFE_MOD writes, so
     * the value is worked out first. */
    uint8_t value = (CLOCK_CFG & (uint8_t)~MASK_SYS_CK_SEL) | SYS_CK_SEL_16M;

    SAFE_MOD = 0x55;
    SAFE_MOD = 0xAA;
    CLOCK_CFG = value;
    SAFE_MOD = 0x00;
}

static void tick_start(void)
{
    TMOD = (TMOD & 0xF0) | 0x01; /* timer 0: 16 bit, no auto reload */
    TH0 = TICK_RELOAD >> 8;
    TL0 = TICK_RELOAD & 0xFF;
    TF0 = 0;
    TR0 = 1;
}

/* Returns 1 once per 10 ms. */
static uint8_t tick_elapsed(void)
{
    if (!TF0) {
        return 0;
    }
    TF0 = 0;
    TH0 = TICK_RELOAD >> 8;
    TL0 = TICK_RELOAD & 0xFF;
    return 1;
}

static void wait_ticks(uint8_t ticks)
{
    while (ticks != 0) {
        if (tick_elapsed()) {
            ticks--;
        }
    }
}

static void feature_update(void)
{
    __bit was_enabled = EA;

    EA = 0; /* the USB interrupt reads usb_feature */
    lamp_get_feature(usb_feature);
    usb_feature[FEAT_STACK_USED] = stack_used();
    usb_feature[FEAT_STACK_TOTAL] = stack_total();
    if (stack_low()) {
        usb_feature[FEAT_FLAGS] |= LAMP_FLAG_STACK_LOW;
    }
    EA = was_enabled;
}

/* Hand over to the factory USB bootloader, as if the boot pads had been
 * shorted. Never returns; the bootloader goes back to this firmware by
 * itself after a reset or when the flashing tool is done. */
static void enter_bootloader(void)
{
    static const uint8_t dark[3] = { 0, 0, 0 };
    uint8_t value;

    EA = 0;
    ws2812_send(dark);
    usb_detach();
    wait_ticks(30); /* let the host see the disconnect */

    TR0 = 0;
    TF0 = 0;
    value = (CLOCK_CFG & (uint8_t)~MASK_SYS_CK_SEL) | SYS_CK_SEL_6M;
    SAFE_MOD = 0x55;
    SAFE_MOD = 0xAA;
    CLOCK_CFG = value; /* back to the reset default */
    SAFE_MOD = 0x00;

    __asm
        ljmp  BOOT_LOAD_ADDR
    __endasm;
}

static void handle_usb_events(void)
{
    uint8_t events;
    uint8_t mode;
    uint8_t data[4];
    uint8_t ignored;
    uint8_t limit;
    uint16_t timeout;

    EA = 0;
    events = usb_events;
    usb_events = 0;
    mode = usb_rx_mode;
    data[0] = usb_rx_data[0];
    data[1] = usb_rx_data[1];
    data[2] = usb_rx_data[2];
    data[3] = usb_rx_data[3];
    ignored = usb_rx_ignored;
    usb_rx_ignored = 0;
    limit = usb_rx_limit;
    timeout = usb_rx_timeout;
    EA = 1;

    if (events & USB_EVT_LINK) {
        lamp_link_reset();
    }
    if (events & USB_EVT_CONFIG) {
        lamp_set_limit(limit);
        lamp_set_timeout(timeout);
    }
    /* Ignored reports first: when a good one arrived in the same batch, it
     * is the more recent word and clears the "last one was ignored" flag. */
    if (events & USB_EVT_IGNORED) {
        lamp_write_ignored(ignored);
    }
    if (events & USB_EVT_WRITE) {
        if (mode == REPORT_ID_ANSI) {
            lamp_write_ansi(data[0]);
        } else {
            lamp_write_rgb(data);
        }
    }
    if (events & USB_EVT_BOOTLOADER) {
        enter_bootloader();
    }
    feature_update();
}

void main(void)
{
    uint8_t grb[3];
    uint8_t shown[3] = { 0, 0, 0 };
    uint8_t refresh = 0;

    stack_fill(); /* first, while the stack is still empty */
    clock_init();
    ws2812_init();
    tick_start();
    lamp_init();
    feature_update();

    wait_ticks(2); /* supply settles; also the LED's reset time */
    ws2812_send(shown);

    usb_init();
    EA = 1;

    for (;;) {
        if (usb_events) {
            handle_usb_events();
        }
        if (!tick_elapsed()) {
            continue;
        }
        lamp_tick();
        stack_poll();
        feature_update();

        lamp_render(grb, usb_suspended);
        if (++refresh >= REFRESH_TICKS || grb[0] != shown[0] ||
            grb[1] != shown[1] || grb[2] != shown[2]) {
            refresh = 0;
            shown[0] = grb[0];
            shown[1] = grb[1];
            shown[2] = grb[2];
            ws2812_send(shown);
        }
    }
}
