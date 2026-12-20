/*
 * The status LED patterns of this image (indicators.md: one RGB LED, red PB11, green PB10, blue PB2, plain
 * on/off per channel). Pure logic: a state and a millisecond clock in, the lit channels out. None of these patterns
 * is one A0.12 shows (indicators.md section 5), so our image cannot be mistaken for stock:
 *
 *   LED_WAIT_HOST  magenta (red + blue) 250 ms on / 250 ms off: on USB power, the host has not configured us yet
 *   LED_HANDOFF    white (all three), solid: E0 accepted, detach and reset into Topre's updater follow
 *   LED_ANSI       cyan (green + blue) 1000 ms on / 1000 ms off: ANSI mode is on (ansi.md 8, indicators.md 5
 *                  addition); the lowest pattern, never while waiting for the host, handing off or suspended
 *   LED_OFF        off: configured and running (indicators.md 5, no running heartbeat), USB suspended, or on battery
 *
 * The scan (platform/scan.c) shows the colour between its slots and blanks red and blue during each slot.
 *
 * SPDX-License-Identifier: MIT
 */
#ifndef RC1_LED_H
#define RC1_LED_H

#include <stdbool.h>
#include <stdint.h>

#define LED_R 4u
#define LED_G 2u
#define LED_B 1u

typedef enum { LED_OFF = 0, LED_WAIT_HOST, LED_HANDOFF, LED_ANSI } led_state_t;

/* Channels lit (LED_R | LED_G | LED_B) at `ms` milliseconds since the state was entered. */
uint8_t led_pattern(led_state_t state, uint32_t ms);

/* The pattern to show, by priority: hand-off, waiting for the host, nothing while suspended, ANSI mode, off. */
led_state_t led_choose(bool handoff, bool waiting_for_host, bool suspended, bool ansi);

/* The shown pattern and when it started. A pattern restarts from its start whenever it becomes the one shown, and
 * LED_ANSI also whenever the mode is entered again (ansi_entries changed, ansi.md 6 "Re-entering"). */
typedef struct {
    led_state_t state;
    uint32_t t0;
    uint32_t ansi_entries;
} led_ctl_t;

void led_ctl_init(led_ctl_t *c, led_state_t state, uint32_t now);
/* Channels lit now. */
uint8_t led_ctl_update(led_ctl_t *c, led_state_t want, uint32_t ansi_entries, uint32_t now);

#endif /* RC1_LED_H */
