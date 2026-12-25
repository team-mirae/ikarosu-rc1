/*
 * The power button (power.md 5.2): 50 ms debounce, the press itself, a short press (released within 1 s), a hold of 2 s, and one of
 * 10 s.
 * A button already down at the start counts only after it was released once. Pure logic.
 *
 * SPDX-License-Identifier: MIT
 */
#ifndef RC1_BUTTON_H
#define RC1_BUTTON_H

#include <stdbool.h>
#include <stdint.h>

typedef enum { BUTTON_NONE = 0, BUTTON_PRESSED, BUTTON_SHORT, BUTTON_HELD_2S, BUTTON_HELD_10S } button_event_t;

void button_init(uint32_t now);
button_event_t button_update(bool down, uint32_t now);
bool button_busy(void); /* down, or bouncing */

#endif /* RC1_BUTTON_H */
