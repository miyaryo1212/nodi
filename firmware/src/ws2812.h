/*
 * ws2812.h - one WS2812-type LED on a GPIO pin
 *
 * SPDX-License-Identifier: MIT
 */
#ifndef WS2812_H
#define WS2812_H

#include <stdint.h>

/* Make the pin a push-pull output, low. */
void ws2812_init(void);

/* Send one pixel, 3 bytes in wire order (G, R, B). Interrupts are off for
 * 33 microseconds. Leave at least 80 microseconds between calls (the LED
 * latches after that much low time). */
void ws2812_send(const uint8_t *grb);

#endif /* WS2812_H */
