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
    case LED_RUNNING: {
        uint32_t t = ms % 2000u;
        if (t < 100u) {
            return LED_G;
        }
        if ((t >= 200u && t < 300u) || (t >= 400u && t < 500u)) {
            return LED_B;
        }
        return 0u;
    }
    case LED_HANDOFF:
        return (uint8_t)(LED_R | LED_G | LED_B);
    case LED_OFF:
    default:
        return 0u;
    }
}
