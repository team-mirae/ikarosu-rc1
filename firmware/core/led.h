/*
 * The status LED patterns of this image (indicators.md: one RGB LED, red PB11, green PB10, blue PB2, plain
 * on/off per channel). Pure logic: a state and a millisecond clock in, the lit channels out. None of these patterns
 * is one A0.12 shows (indicators.md section 5), so our image cannot be mistaken for stock:
 *
 *   LED_WAIT_HOST  magenta (red + blue) 250 ms on / 250 ms off: on USB power, the host has not configured us yet
 *   LED_RUNNING    green 100 ms, then blue 100 ms twice (100 ms gaps), every 2 s: "ikarosu-rc1 0.2.0 running"
 *                  (0.1.0 showed green then one blue, every second)
 *   LED_HANDOFF    white (all three), solid: E0 accepted, detach and reset into Topre's updater follow
 *   LED_OFF        off: USB suspended, or on battery
 *
 * The scan (platform/scan.c) shows the colour between its slots and blanks red and blue during each slot.
 *
 * SPDX-License-Identifier: MIT
 */
#ifndef RC1_LED_H
#define RC1_LED_H

#include <stdint.h>

#define LED_R 4u
#define LED_G 2u
#define LED_B 1u

typedef enum { LED_OFF = 0, LED_WAIT_HOST, LED_RUNNING, LED_HANDOFF } led_state_t;

/* Channels lit (LED_R | LED_G | LED_B) at `ms` milliseconds since the state was entered. */
uint8_t led_pattern(led_state_t state, uint32_t ms);

#endif /* RC1_LED_H */
