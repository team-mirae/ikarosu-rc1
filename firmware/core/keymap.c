/*
 * Default keymaps (keys.md 4), as 16-bit VIA keycodes by key index (0-127): keys.md 4's table ("Our layer 0",
 * "Our layer 1") with keys.md 4.0's changes on top (the user's keymap, decided 2026-12-20, which wins over A0.12's
 * factory map):
 *   layer 0: 29 (left of A) Left Ctrl; 57 (bottom left) and 63 (right Ctrl) MO(1); 69 Caps Lock; 67 Left Alt;
 *            59 Left GUI; 64 LANG2 (Mac eisuu); 65 LANG1 (Mac kana); 66 International2 (PC kana);
 *   layer 1: 5 and 0 custom 7E01 USB; yen Play/Pause (00AE); Tab Caps Lock;
 *            A/S/D/F Volume Down/Volume Up/Mute/Eject (00AA/00A9/00A8/00B0, HHKB); 57, 63, 69, 67, 59 transparent;
 *            56 (right Shift) custom 7E00 ANSI mode (0.4.0, ansi.md 9);
 *            120 (F10) custom 7E0A Battery (0.5.0, indicators.md 5.1);
 *            1-4 custom 7E02-7E05 BT 1-4, P 7E06 BT Pair, Esc 7E07 BT Pair cancel, Delete 7E08 BT Clear, F9 7E09
 *            BT Slot (0.6.0, keys.md 5).
 * Key indices with no key are 0x0000. Layer 2 (Bluetooth, later) defaults to all transparent; layer 3 is the ANSI
 * layer of ansi.md 4 (all transparent but seven keys). And the RAM keymap built from them (keymap.h).
 *
 * SPDX-License-Identifier: MIT
 */
#include "keymap.h"

#include <string.h>

const uint16_t keymap_default[KEYMAP_DEFAULT_TABLES][KEY_COUNT] = {
    {
        0x0035, 0x001E, 0x001F, 0x0020, 0x0021, 0x0022, 0x0023, 0x0024, /* 0-7 */
        0x0025, 0x0026, 0x0027, 0x002D, 0x002E, 0x0089, 0x002A, 0x002B, /* 8-15 */
        0x0014, 0x001A, 0x0008, 0x0015, 0x0017, 0x001C, 0x0018, 0x000C, /* 16-23 */
        0x0012, 0x0013, 0x002F, 0x0030, 0x0000, 0x00E0, 0x0004, 0x0016, /* 24-31 */
        0x0007, 0x0009, 0x000A, 0x000B, 0x000D, 0x000E, 0x000F, 0x0033, /* 32-39 */
        0x0034, 0x0032, 0x0028, 0x00E1, 0x0000, 0x001D, 0x001B, 0x0006, /* 40-47 */
        0x0019, 0x0005, 0x0011, 0x0010, 0x0036, 0x0037, 0x0038, 0x0087, /* 48-55 */
        0x00E5, 0x5221, 0x0000, 0x00E3, 0x002C, 0x0000, 0x0000, 0x5221, /* 56-63 */
        0x0091, 0x0090, 0x0088, 0x00E2, 0x0000, 0x0039, 0x0000, 0x0000, /* 64-71 */
        0x0000, 0x0000, 0x0000, 0x004C, 0x0000, 0x0000, 0x0050, 0x0000, /* 72-79 */
        0x0000, 0x0000, 0x0052, 0x0051, 0x0000, 0x0000, 0x0000, 0x0000, /* 80-87 */
        0x004F, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000, /* 88-95 */
        0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000, /* 96-103 */
        0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x0029, 0x0000, 0x003A, /* 104-111 */
        0x003B, 0x003C, 0x003D, 0x003E, 0x003F, 0x0040, 0x0041, 0x0042, /* 112-119 */
        0x0043, 0x0044, 0x0045, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000, /* 120-127 */
    },
    {
        0x0001, 0x7E02, 0x7E03, 0x7E04, 0x7E05, 0x7E01, 0x0001, 0x0001, /* 0-7 */
        0x0001, 0x0001, 0x7E01, 0x0046, 0x0047, 0x00AE, 0x0049, 0x0039, /* 8-15 */
        0x0000, 0x0000, 0x0000, 0x0000, 0x0001, 0x0001, 0x0001, 0x0001, /* 16-23 */
        0x0001, 0x7E06, 0x0001, 0x0001, 0x0000, 0x0001, 0x00AA, 0x00A9, /* 24-31 */
        0x00A8, 0x00B0, 0x0001, 0x0001, 0x0001, 0x0001, 0x0001, 0x0001, /* 32-39 */
        0x0001, 0x0001, 0x0001, 0x0001, 0x0000, 0x0001, 0x0001, 0x0001, /* 40-47 */
        0x0001, 0x0001, 0x0001, 0x0001, 0x0001, 0x0001, 0x0001, 0x0001, /* 48-55 */
        0x7E00, 0x0001, 0x0000, 0x0001, 0x0001, 0x0000, 0x0000, 0x0001, /* 56-63 */
        0x0001, 0x0001, 0x0001, 0x0001, 0x0000, 0x0001, 0x0000, 0x0000, /* 64-71 */
        0x0000, 0x0000, 0x0000, 0x7E08, 0x0000, 0x0000, 0x004A, 0x0000, /* 72-79 */
        0x0000, 0x0000, 0x004B, 0x004E, 0x0000, 0x0000, 0x0000, 0x0000, /* 80-87 */
        0x004D, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000, /* 88-95 */
        0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000, /* 96-103 */
        0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x7E07, 0x0000, 0x0000, /* 104-111 */
        0x0000, 0x0000, 0x0000, 0x0001, 0x00A8, 0x00AA, 0x00A9, 0x7E09, /* 112-119 */
        0x7E0A, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000, /* 120-127 */
    },
};

/* ansi.md 4: layer 3's non-transparent defaults (the unshifted half of ANSI mode). */
static const struct {
    uint8_t key;
    uint16_t code;
} ANSI_LAYER_DEFAULT[] = {
    {12, 0x0223}, /* ^  -> LSFT(6) */
    {13, 0x0031}, /* ¥  -> \ */
    {26, 0x021F}, /* @  -> LSFT(2) */
    {27, 0x002F}, /* [  -> [ */
    {40, 0x0233}, /* :  -> LSFT(;) */
    {41, 0x0030}, /* ]  -> ] */
    {55, 0x0031}, /* ろ -> \ */
};

keymap_ram_t keymap_ram;

bool keymap_key_present(unsigned key) { return key < KEY_COUNT && matrix_cell_of_key(key) != KEY_NONE; }

uint16_t keymap_default_code(unsigned layer, unsigned key)
{
    if (layer >= KEYMAP_LAYERS || !keymap_key_present(key)) {
        return VIA_NO;
    }
    if (layer < KEYMAP_DEFAULT_TABLES) {
        return keymap_default[layer][key];
    }
    if (layer == KEYMAP_ANSI_LAYER) {
        for (unsigned i = 0; i < sizeof ANSI_LAYER_DEFAULT / sizeof ANSI_LAYER_DEFAULT[0]; i++) {
            if (ANSI_LAYER_DEFAULT[i].key == key) {
                return ANSI_LAYER_DEFAULT[i].code;
            }
        }
    }
    return VIA_TRNS;
}

static bool keymap_has(uint16_t code)
{
    for (unsigned l = 0; l < KEYMAP_LAYERS; l++) {
        for (unsigned k = 0; k < KEY_COUNT; k++) {
            if (keymap_ram.code[l][k] == code) {
                return true;
            }
        }
    }
    return false;
}

void keymap_upgrade_from_0_3(void)
{
    bool layer3_clear = true;
    for (unsigned k = 0; k < KEY_COUNT; k++) {
        if (keymap_key_present(k) && keymap_ram.code[KEYMAP_ANSI_LAYER][k] != VIA_TRNS) {
            layer3_clear = false;
        }
    }
    if (layer3_clear) {
        for (unsigned k = 0; k < KEY_COUNT; k++) {
            keymap_ram.code[KEYMAP_ANSI_LAYER][k] = keymap_default_code(KEYMAP_ANSI_LAYER, k);
        }
    }
    if (!keymap_has(KC_ANSI) && keymap_ram.code[1][KEYMAP_ANSI_ENTRY_KEY] == VIA_TRNS) {
        keymap_ram.code[1][KEYMAP_ANSI_ENTRY_KEY] = KC_ANSI;
    }
}

/* A function key added to a stored keymap: only where nothing is, and only if the user has not put it elsewhere. */
static void add_fn_key(unsigned key, uint16_t code)
{
    if (!keymap_has(code) && keymap_ram.code[1][key] == VIA_NO) {
        keymap_ram.code[1][key] = code;
    }
}

void keymap_upgrade_from_0_4(void) { add_fn_key(KEYMAP_BATTERY_KEY, KC_BATTERY); }

void keymap_upgrade_from_0_5(void)
{
    static const uint8_t KEYS[8] = {1, 2, 3, 4, 25, 109, 75, 119}; /* 7E02-7E09 in order */
    for (unsigned i = 0; i < sizeof KEYS; i++) {
        add_fn_key(KEYS[i], (uint16_t)(KC_BT_1 + i));
    }
}

bool keymap_reset_defaults(void)
{
    bool changed = false;
    for (unsigned l = 0; l < KEYMAP_LAYERS; l++) {
        for (unsigned k = 0; k < KEY_COUNT; k++) {
            uint16_t d = keymap_default_code(l, k);
            changed |= keymap_ram.code[l][k] != d;
            keymap_ram.code[l][k] = d;
        }
    }
    for (unsigned i = 0; i < sizeof keymap_ram.macros; i++) {
        changed |= keymap_ram.macros[i] != 0u;
    }
    for (unsigned i = 0; i < sizeof keymap_ram.combos; i++) {
        changed |= keymap_ram.combos[i] != 0u;
    }
    memset(keymap_ram.macros, 0, sizeof keymap_ram.macros);
    memset(keymap_ram.combos, 0, sizeof keymap_ram.combos);
    return changed;
}

uint16_t keymap_code(unsigned layer, unsigned key)
{
    return layer < KEYMAP_LAYERS && key < KEY_COUNT ? keymap_ram.code[layer][key] : VIA_NO;
}
