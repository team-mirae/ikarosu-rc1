/*
 * Default keymaps (keys.md 4) as 16-bit VIA keycodes, and the VIA code ranges the key engine understands.
 *
 * SPDX-License-Identifier: MIT
 */
#ifndef RC1_KEYMAP_H
#define RC1_KEYMAP_H

#include <stdint.h>

#include "matrix.h"

#define KEYMAP_LAYERS        4u /* 0 base, 1 Fn, 2 Bluetooth (later), 3 ANSI (feature 4) */
#define KEYMAP_STORED_LAYERS 2u /* layers 2 and 3 are all transparent in v1 */

#define VIA_NO        0x0000u /* no key: stops the layer lookup */
#define VIA_TRNS      0x0001u /* transparent: falls through to the next active layer down */
#define VIA_MO(n)     (0x5220u | (n)) /* momentary layer n while held */
#define VIA_MO_FIRST  0x5220u
#define VIA_MO_LAST   0x523Fu

extern const uint16_t keymap_default[KEYMAP_STORED_LAYERS][KEY_COUNT];

#endif /* RC1_KEYMAP_H */
