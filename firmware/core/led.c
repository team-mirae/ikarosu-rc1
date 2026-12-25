/*
 * Status LED patterns. See led.h.
 *
 * SPDX-License-Identifier: MIT
 */
#include "led.h"

uint8_t led_pattern(led_state_t state, uint32_t ms)
{
    switch (state) {
    case LED_WAIT_HOST:
        return (ms % 500u) < 250u ? (uint8_t)(LED_R | LED_B) : 0u;
    case LED_HANDOFF:
        return (uint8_t)(LED_R | LED_G | LED_B);
    case LED_ANSI: { /* indicators.md 4 groups N = 1, P = 2000, G = 0, set at 0: on 1-999, off 1000-2000, ... */
        uint32_t phase = ms % 2000u;
        return (phase >= 1u && phase < 1000u) ? (uint8_t)(LED_G | LED_B) : 0u;
    }
    case LED_SUSPENDED:
    case LED_OFF:
    default:
        return 0u;
    }
}

led_state_t led_choose(bool handoff, bool waiting_for_host, bool suspended, bool ansi)
{
    if (handoff) {
        return LED_HANDOFF;
    }
    if (waiting_for_host) {
        return LED_WAIT_HOST;
    }
    if (suspended) {
        return LED_SUSPENDED; /* ansi.md 8, indicators.md 5.1: nothing while the bus is suspended */
    }
    return ansi ? LED_ANSI : LED_OFF;
}

uint8_t led_battery_colour(uint8_t level)
{
    if (level == 0u) {
        return 0u;
    }
    return level >= 70u ? LED_G : level >= 30u ? (uint8_t)(LED_R | LED_G) : LED_R;
}

void led_ctl_init(led_ctl_t *c, led_state_t state, uint32_t now)
{
    c->state = state;
    c->t0 = now;
    c->ansi_entries = 0;
    c->flash = 0;
    c->flash_t0 = now;
}

void led_ctl_flash(led_ctl_t *c, uint8_t rgb, uint32_t now)
{
    if (rgb) {
        c->flash = rgb;
        c->flash_t0 = now;
    }
}

bool led_ctl_active(const led_ctl_t *c) { return c->flash || (c->state != LED_OFF && c->state != LED_SUSPENDED); }

uint8_t led_ctl_update(led_ctl_t *c, led_state_t want, uint32_t ansi_entries, uint32_t now)
{
    if (want != c->state || (want == LED_ANSI && ansi_entries != c->ansi_entries)) {
        c->state = want;
        c->t0 = now;
    }
    c->ansi_entries = ansi_entries;
    if (want == LED_HANDOFF || want == LED_SUSPENDED) {
        c->flash = 0;
    }
    if (c->flash) {
        if ((uint32_t)(now - c->flash_t0) < LED_FLASH_MS) {
            return c->flash;
        }
        c->flash = 0;
        if (c->state == LED_ANSI) {
            c->t0 = now; /* the cyan blink is set again, from "on" */
        }
    }
    return led_pattern(c->state, now - c->t0);
}
