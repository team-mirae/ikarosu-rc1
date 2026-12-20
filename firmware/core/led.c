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
        return LED_OFF; /* ansi.md 8: nothing while the bus is suspended */
    }
    return ansi ? LED_ANSI : LED_OFF;
}

void led_ctl_init(led_ctl_t *c, led_state_t state, uint32_t now)
{
    c->state = state;
    c->t0 = now;
    c->ansi_entries = 0;
}

uint8_t led_ctl_update(led_ctl_t *c, led_state_t want, uint32_t ansi_entries, uint32_t now)
{
    if (want != c->state || (want == LED_ANSI && ansi_entries != c->ansi_entries)) {
        c->state = want;
        c->t0 = now;
    }
    c->ansi_entries = ansi_entries;
    return led_pattern(c->state, now - c->t0);
}
