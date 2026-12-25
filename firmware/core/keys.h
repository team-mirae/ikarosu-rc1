/*
 * Key engine (keys.md 6-7): key edges -> layers -> keyboard and consumer state. Pure logic; every change produces
 * exactly one snapshot through the report hooks below (core/report.c on the RC1, mocks in the host tests).
 *
 * - Codes are resolved once at press, from the highest active layer down (VIA_TRNS falls through, anything else
 *   stops), and remembered per key index, so releasing Fn before A still releases A.
 * - Keyboard state: modifier bits, six boot slots in press order (a seventh key evicts the oldest), a bitmap of
 *   usages 0x00-0xE7 (modifiers included), all reference-counted.
 * - Consumer state: a 20-bit bitmap in usb.md 7.2's order, reference-counted.
 * - Modified keys (keys.md 7.2): the mask in a report of its own, a gap report when the usage is already down, and
 *   the next usage press ends them. ANSI mode (ansi.md 3-7): layer 3 while on, entry 7E00, exit codes, the
 *   left-Shift translation table with left Shift derived (hidden while a lifted key is live).
 *
 * SPDX-License-Identifier: MIT
 */
#ifndef RC1_KEYS_H
#define RC1_KEYS_H

#include <stdbool.h>
#include <stdint.h>

#define KB_SLOTS       6u
#define KB_BITMAP_LEN  29u /* usages 0x00-0xE7 */
#define CONSUMER_BITS  20u

typedef struct {
    uint8_t mods;               /* E0 = bit 0 ... E7 = bit 7 */
    uint8_t slots[KB_SLOTS];    /* press order, 0 = free; used slots first */
    uint8_t bits[KB_BITMAP_LEN]; /* usage U: bits[U / 8] bit U % 8; E0-E7 = bits[28] = mods */
} kb_state_t;

void keys_init(void);
void keys_edge(uint8_t key, bool pressed);

const kb_state_t *keys_state(void);
uint32_t keys_consumer(void);
uint16_t keys_resolve(uint8_t key); /* what a press of `key` would produce now */

/* ANSI compatibility mode (ansi.md, feature 4): on while M is set; entered by a KC_ANSI press, left by an exit code.
 * keys_ansi_entries() counts entries since start, so a leave-and-enter within one pass still restarts the LED. */
bool keys_ansi(void);
uint32_t keys_ansi_entries(void);

/* Presses of a KC_BATTERY key since start (indicators.md 5.1): the main loop reads the gauge when it changes. */
uint32_t keys_battery_presses(void);
/* The last output key pressed (7E01 USB, 7E02-7E09 Bluetooth) since the last call, or 0. */
uint16_t keys_take_output_key(void);

/* Consumer usage of a bit (usb.md 7.2), and the bit of a VIA code (0x00A8...), or -1. */
uint16_t keys_consumer_usage(unsigned bit);
int keys_consumer_bit_of_via(uint16_t via);

/* ---- hooks (core/report.c, or the tests) ------------------------------------------------------------------ */
void keys_out_keyboard(const kb_state_t *state);
void keys_out_consumer(uint32_t bits);

#endif /* RC1_KEYS_H */
