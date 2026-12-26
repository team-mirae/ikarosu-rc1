/*
 * Status LED patterns. See led.h.
 *
 * SPDX-License-Identifier: MIT
 */
#include "led.h"

/* indicators.md 4 "groups": n blinks of `period`, then `gap` more off, repeated; on from t = 1 as A0.12. */
static uint8_t groups(uint8_t rgb, unsigned n, uint32_t period, uint32_t gap, uint32_t ms)
{
    uint32_t t = ms % (n * period + gap);
    return t >= 1u && t < n * period && t % period < period / 2u ? rgb : 0u;
}

uint8_t led_pattern(led_state_t state, uint32_t ms)
{
    if (state >= LED_BT_WAIT_1 && state <= LED_BT_WAIT_4) {
        return groups(LED_B, state - LED_BT_WAIT_1 + 1u, 1000u, 1500u, ms);
    }
    if (state >= LED_BT_CONNECT_1 && state <= LED_BT_CONNECT_4) {
        return groups(LED_B, state - LED_BT_CONNECT_1 + 1u, 200u, 300u, ms);
    }
    switch (state) {
    case LED_WAIT_HOST:
        return (ms % 500u) < 250u ? (uint8_t)(LED_R | LED_B) : 0u;
    case LED_HANDOFF:
        return (uint8_t)(LED_R | LED_G | LED_B);
    case LED_ANSI: { /* indicators.md 4 groups N = 1, P = 2000, G = 0, set at 0: on 1-999, off 1000-2000, ... */
        uint32_t phase = ms % 2000u;
        return (phase >= 1u && phase < 1000u) ? (uint8_t)(LED_G | LED_B) : 0u;
    }
    case LED_BT_PAIRING:
        return ms % 3000u < 1500u ? LED_B : 0u;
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

led_state_t led_choose_radio(bool handoff, led_state_t radio, bool ansi)
{
    return handoff ? LED_HANDOFF : radio != LED_OFF ? radio : ansi ? LED_ANSI : LED_OFF;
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
    c->flash_ms = 0;
    c->flash_blinks = false;
}

static void flash(led_ctl_t *c, uint8_t rgb, uint32_t ms, bool blinks, uint32_t now)
{
    c->flash = rgb;
    c->flash_t0 = now;
    c->flash_ms = ms;
    c->flash_blinks = blinks;
}

void led_ctl_flash(led_ctl_t *c, uint8_t rgb, uint32_t now)
{
    if (rgb) {
        flash(c, rgb, LED_FLASH_MS, false, now);
    }
}

void led_ctl_usb(led_ctl_t *c, uint32_t now) { flash(c, LED_G, 1000u, true, now); }

void led_ctl_power_on(led_ctl_t *c, uint32_t now) { flash(c, LED_G, LED_POWER_ON_MS, false, now); }

void led_ctl_power_off(led_ctl_t *c, uint32_t now)
{
    flash(c, (uint8_t)(LED_R | LED_G), LED_POWER_OFF_MS, false, now);
}

void led_ctl_slot(led_ctl_t *c, uint8_t slot, uint32_t now)
{
    if (slot < 4u) {
        flash(c, LED_B, 500u * (slot + 1u), true, now);
    } else if (slot == 4u) {
        flash(c, LED_G, 2200u, false, now);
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
        uint32_t t = now - c->flash_t0;
        if (t < c->flash_ms) {
            return c->flash_blinks && t % 500u >= 250u ? 0u : c->flash;
        }
        c->flash = 0;
        if (c->state != LED_WAIT_HOST) {
            c->t0 = now; /* the pattern is set again, from its start */
        }
    }
    return led_pattern(c->state, now - c->t0);
}
