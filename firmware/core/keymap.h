/*
 * The keymap in RAM (keys.md 4, vial.md 5, 7): 4 layers x 128 key indices of 16-bit Vial keycodes, stored exactly
 * as Vial sent them, plus Vial's macro buffer and combos (stored only). The key engine types from this image; Vial
 * reads and writes it; vial/vial_store.c keeps it in flash. Also the default keymaps and the VIA code ranges the key
 * engine understands.
 *
 * SPDX-License-Identifier: MIT
 */
#ifndef RC1_KEYMAP_H
#define RC1_KEYMAP_H

#include <stdbool.h>
#include <stdint.h>

#include "matrix.h"

#define KEYMAP_LAYERS        4u /* 0 base, 1 Fn, 2 Bluetooth (later), 3 ANSI (feature 4) */
#define KEYMAP_DEFAULT_TABLES 2u /* defaults of layers 0 and 1; layer 2 all transparent, layer 3 see below */
#define KEYMAP_MACRO_BYTES    64u /* vial.md 4: 0D = 00 40 */
#define KEYMAP_MACROS         16u /* vial.md 4: 0C */
#define KEYMAP_COMBOS         8u  /* vial.md 4.1: 0D op 00 */
#define KEYMAP_COMBO_BYTES    10u /* 4 input keycodes and 1 output, 16-bit little-endian as Vial sends them */

#define VIA_NO        0x0000u /* no key: stops the layer lookup */
#define VIA_TRNS      0x0001u /* transparent: falls through to the next active layer down */
#define VIA_MO(n)     (0x5220u | (n)) /* momentary layer n while held */
#define VIA_MO_FIRST  0x5220u
#define VIA_MO_LAST   0x523Fu
#define KC_ANSI       0x7E00u /* vial.md 8.3: ANSI mode (feature 4, ansi.md) */
#define KC_USB        0x7E01u /* vial.md 8.3: output to USB */
#define KC_BT_1       0x7E02u /* 7E02-7E05: connect to or pair Bluetooth slot 1-4 */
#define KC_BT_PAIR    0x7E06u /* pairing mode */
#define KC_BT_CANCEL  0x7E07u /* leave pairing or connecting */
#define KC_BT_CLEAR   0x7E08u /* in pairing mode: delete all pairings */
#define KC_BT_SLOT    0x7E09u /* show the output on the LED */
#define KC_BATTERY    0x7E0Au /* vial.md 8.3: show the battery level (indicators.md 5.1) */

#define KEYMAP_ANSI_LAYER     3u  /* ansi.md 4: active while ANSI mode is on */
#define KEYMAP_ANSI_ENTRY_KEY 56u /* ansi.md 9: layer 1, right Shift = KC_ANSI by default */
#define KEYMAP_BATTERY_KEY    120u /* indicators.md 5.1: layer 1, F10 = KC_BATTERY by default */
#define KEYMAP_REVISION       0x03u /* vial.md 7.2: slot byte 0x330; FF = before 0.4.0, 01 = 0.4.0, 02 = 0.5.0 */

extern const uint16_t keymap_default[KEYMAP_DEFAULT_TABLES][KEY_COUNT];

typedef struct {
    uint16_t code[KEYMAP_LAYERS][KEY_COUNT]; /* by layer and key index; Vial's (row, col) = (index / 16, index % 16) */
    uint8_t macros[KEYMAP_MACRO_BYTES];
    uint8_t combos[KEYMAP_COMBOS * KEYMAP_COMBO_BYTES];
} keymap_ram_t;

extern keymap_ram_t keymap_ram;

/* A physical key sits at this index (keys.md 2: 82 of the 128). */
bool keymap_key_present(unsigned key);
/* Default of (layer, key): keys.md 4 for layers 0 and 1, transparent for layer 2, ansi.md 4's ANSI layer for layer 3
 * (transparent but for seven keys); 0000 where no key is. */
uint16_t keymap_default_code(unsigned layer, unsigned key);
/* vial.md 7.3 / ansi.md 9: a keymap loaded from a slot with revision FF (saved by 0.3.x), upgraded in RAM: layer 3
 * all 0001 -> the default ANSI layer; layer 1 index 56 = 0001 and no 7E00 anywhere -> 7E00 there. */
void keymap_upgrade_from_0_3(void);
/* vial.md 7.3: then, or from a slot with revision 01 (0.4.0), in RAM: layer 1 index 120 = 0000 and no 7E0A anywhere
 * -> 7E0A there. */
void keymap_upgrade_from_0_4(void);
/* The same rule for 0.6.0's Bluetooth keys 7E02-7E09 (keys.md 5's positions), from revision 02, each on its own. */
void keymap_upgrade_from_0_5(void);
/* vial.md 7.5 (VIA 0A): every layer back to the defaults, macros and combos zeroed. True if anything changed. */
bool keymap_reset_defaults(void);
/* What the key engine types: the RAM image (0000 outside the 4 x 128). */
uint16_t keymap_code(unsigned layer, unsigned key);

#endif /* RC1_KEYMAP_H */
