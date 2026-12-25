/*
 * The power button. See button.h.
 *
 * SPDX-License-Identifier: MIT
 */
#include "button.h"

#define DEBOUNCE_MS 50u
#define SHORT_MS    1000u
#define HOLD_MS     2000u
#define LONG_MS     10000u

static bool s_down, s_raw, s_armed;
static uint32_t s_raw_t0, s_down_t0;
static uint8_t s_reported;

void button_init(uint32_t now)
{
    s_down = s_raw = true; /* until seen released */
    s_armed = false;
    s_raw_t0 = s_down_t0 = now;
    s_reported = 0;
}

bool button_busy(void) { return s_raw || s_down; }

button_event_t button_update(bool down, uint32_t now)
{
    if (down != s_raw) {
        s_raw = down;
        s_raw_t0 = now;
    }
    if (s_raw != s_down && (uint32_t)(now - s_raw_t0) >= DEBOUNCE_MS) {
        s_down = s_raw;
        if (s_down) {
            s_down_t0 = s_raw_t0;
            s_reported = 0;
            if (s_armed) {
                return BUTTON_PRESSED;
            }
        } else {
            bool was_armed = s_armed;
            s_armed = true;
            if (was_armed && (uint32_t)(s_raw_t0 - s_down_t0) < SHORT_MS) {
                return BUTTON_SHORT;
            }
        }
    }
    if (s_down && s_armed) {
        uint32_t t = now - s_down_t0;
        if (s_reported == 0u && t >= HOLD_MS) {
            s_reported = 1u;
            return BUTTON_HELD_2S;
        }
        if (s_reported == 1u && t >= LONG_MS) {
            s_reported = 2u;
            return BUTTON_HELD_10S;
        }
    }
    return BUTTON_NONE;
}
