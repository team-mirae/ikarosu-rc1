/*
 * The status LED patterns of this image (indicators.md: one RGB LED, red PB11, green PB10, blue PB2, plain
 * on/off per channel). Pure logic: a state and a millisecond clock in, the lit channels out. None of these patterns
 * is one A0.12 shows (indicators.md section 5), so our image cannot be mistaken for stock:
 *
 *   LED_WAIT_HOST  magenta (red + blue) 250 ms on / 250 ms off: on USB power, the host has not configured us yet
 *   LED_HANDOFF    white (all three), solid: E0 accepted, detach and reset into Topre's updater follow
 *   LED_ANSI       cyan (green + blue) 1000 ms on / 1000 ms off: ANSI mode is on (ansi.md 8, indicators.md 5
 *                  addition); the lowest pattern, never while waiting for the host, handing off or suspended
 *   LED_SUSPENDED  off: USB suspended (a battery flash ends at once and none starts)
 *   LED_OFF        off: configured and running (indicators.md 5, no running heartbeat), or on battery
 *
 * Over these, the battery check (indicators.md 5.1): a solid flash of 1000 ms, green, yellow or red, covering
 * everything but the hand-off and suspend.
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

#define LED_FLASH_MS 1000u /* indicators.md 5.1 */

typedef enum { LED_OFF = 0, LED_WAIT_HOST, LED_HANDOFF, LED_ANSI, LED_SUSPENDED } led_state_t;

/* Channels lit (LED_R | LED_G | LED_B) at `ms` milliseconds since the state was entered. */
uint8_t led_pattern(led_state_t state, uint32_t ms);

/* The pattern to show, by priority: hand-off, waiting for the host, nothing while suspended, ANSI mode, off. */
led_state_t led_choose(bool handoff, bool waiting_for_host, bool suspended, bool ansi);

/* The battery check's colour (indicators.md 5.1): green from 70 %, yellow from 30 %, else red; 0 = no level. */
uint8_t led_battery_colour(uint8_t level);

/* The pattern layer's state and when it started, and the flash over it. A pattern restarts from its start whenever it
 * becomes the state, and LED_ANSI also whenever the mode is entered again (ansi_entries changed, ansi.md 6
 * "Re-entering") and when a flash over it ends; LED_WAIT_HOST keeps its own clock under a flash. */
typedef struct {
    led_state_t state;
    uint32_t t0;
    uint32_t ansi_entries;
    uint8_t flash; /* channels, 0 = no flash */
    uint32_t flash_t0;
} led_ctl_t;

void led_ctl_init(led_ctl_t *c, led_state_t state, uint32_t now);
/* Start (or restart) a flash of LED_FLASH_MS at `now`; rgb 0 changes nothing. The next update drops it if a hand-off is
 * pending or USB is suspended. */
void led_ctl_flash(led_ctl_t *c, uint8_t rgb, uint32_t now);
/* Channels lit now. `now` must not be earlier than the last led_ctl_flash(). */
uint8_t led_ctl_update(led_ctl_t *c, led_state_t want, uint32_t ansi_entries, uint32_t now);
/* A pattern or flash is running (dark phases included): the LED supply must be on. */
bool led_ctl_active(const led_ctl_t *c);

#endif /* RC1_LED_H */
