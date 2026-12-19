/*
 * Key engine. See keys.h; section numbers are keys.md's.
 *
 * SPDX-License-Identifier: MIT
 */
#include "keys.h"

#include <string.h>

#include "keymap.h"
#include "matrix.h"

/* usb.md 7.2: consumer usages in bit order. */
static const uint16_t CONSUMER_USAGE[CONSUMER_BITS] = {
    0x006F, 0x0070, 0x00B5, 0x00B6, 0x00B7, 0x00B8, 0x00CD, 0x00E2, 0x00EA, 0x00E9,
    0x0223, 0x022A, 0x0183, 0x018A, 0x0192, 0x0194, 0x0224, 0x0225, 0x0221, 0x0227,
};

/* VIA 0x00A8 + i -> consumer usage (as ikarosu's vial_translate.c; 0 = none). */
static const uint16_t VIA_CONSUMER[23] = {
    0x0E2, 0x0E9, 0x0EA, 0x0B5, 0x0B6, 0x0B7, 0x0CD, 0x183, 0x0B8, 0x18A, 0x192, 0x194,
    0x221, 0x223, 0x224, 0x225, 0x226, 0x227, 0x22A, 0x0B3, 0x0B4, 0x06F, 0x070,
};
#define VIA_CONSUMER_FIRST 0x00A8u

static kb_state_t s_kb;
static uint32_t s_cons;
static uint8_t s_usage_ref[0xE8];
static uint8_t s_mod_ref[8];
static uint8_t s_cons_ref[CONSUMER_BITS];
static uint8_t s_layer_ref[KEYMAP_LAYERS];
static uint16_t s_code[KEY_COUNT]; /* resolved at press; VIA_NO when not held */

void keys_init(void)
{
    memset(&s_kb, 0, sizeof s_kb);
    s_cons = 0;
    memset(s_usage_ref, 0, sizeof s_usage_ref);
    memset(s_mod_ref, 0, sizeof s_mod_ref);
    memset(s_cons_ref, 0, sizeof s_cons_ref);
    memset(s_layer_ref, 0, sizeof s_layer_ref);
    memset(s_code, 0, sizeof s_code);
}

const kb_state_t *keys_state(void) { return &s_kb; }
uint32_t keys_consumer(void) { return s_cons; }
uint16_t keys_consumer_usage(unsigned bit) { return bit < CONSUMER_BITS ? CONSUMER_USAGE[bit] : 0u; }

int keys_consumer_bit_of_via(uint16_t via)
{
    if (via < VIA_CONSUMER_FIRST || via >= VIA_CONSUMER_FIRST + 23u) {
        return -1;
    }
    uint16_t usage = VIA_CONSUMER[via - VIA_CONSUMER_FIRST];
    for (unsigned b = 0; b < CONSUMER_BITS; b++) {
        if (CONSUMER_USAGE[b] == usage) {
            return (int)b;
        }
    }
    return -1; /* Fast Forward, Rewind, WWW Stop: not in the descriptor (7.5) */
}

/* ---- 6: layers ------------------------------------------------------------------------------------------- */

/* The stored keymap (vial.md 5: what Vial wrote, loaded from flash at start, or the defaults). */
static uint16_t layer_code(unsigned layer, unsigned key) { return keymap_code(layer, key); }

uint16_t keys_resolve(uint8_t key)
{
    if (key >= KEY_COUNT) {
        return VIA_NO;
    }
    for (int l = (int)KEYMAP_LAYERS - 1; l >= 0; l--) {
        if (l != 0 && s_layer_ref[l] == 0u) {
            continue; /* layer 0 is the default layer, always active */
        }
        uint16_t c = layer_code((unsigned)l, key);
        if (c != VIA_TRNS) {
            return c;
        }
    }
    return VIA_NO;
}

/* ---- 7: keyboard state ------------------------------------------------------------------------------------- */

static void bit_put(uint8_t usage, bool on)
{
    if (on) {
        s_kb.bits[usage >> 3] |= (uint8_t)(1u << (usage & 7u));
    } else {
        s_kb.bits[usage >> 3] &= (uint8_t)~(1u << (usage & 7u));
    }
}

static void slot_add(uint8_t usage)
{
    for (unsigned i = 0; i < KB_SLOTS; i++) {
        if (s_kb.slots[i] == 0u) {
            s_kb.slots[i] = usage;
            return;
        }
    }
    memmove(&s_kb.slots[0], &s_kb.slots[1], KB_SLOTS - 1u); /* evict the oldest; it stays in the bitmap */
    s_kb.slots[KB_SLOTS - 1u] = usage;
}

static void slot_remove(uint8_t usage)
{
    for (unsigned i = 0; i < KB_SLOTS; i++) {
        if (s_kb.slots[i] == usage) {
            memmove(&s_kb.slots[i], &s_kb.slots[i + 1u], KB_SLOTS - 1u - i);
            s_kb.slots[KB_SLOTS - 1u] = 0u;
            return;
        }
    }
}

/* Add or drop one reference to each modifier in `mask`; true if the visible state changed. */
static bool mods_change(uint8_t mask, bool add)
{
    uint8_t before = s_kb.mods;
    for (unsigned i = 0; i < 8u; i++) {
        if (!(mask & (1u << i))) {
            continue;
        }
        if (add) {
            if (s_mod_ref[i] < 0xFFu) {
                s_mod_ref[i]++;
            }
        } else if (s_mod_ref[i]) {
            s_mod_ref[i]--;
        }
        if (s_mod_ref[i]) {
            s_kb.mods |= (uint8_t)(1u << i);
        } else {
            s_kb.mods &= (uint8_t)~(1u << i);
        }
    }
    s_kb.bits[KB_BITMAP_LEN - 1u] = s_kb.mods; /* E0-E7 */
    return s_kb.mods != before;
}

static void usage_change(uint8_t usage, bool add)
{
    if (add) {
        if (s_usage_ref[usage]++ == 0u) {
            bit_put(usage, true);
            slot_add(usage);
            keys_out_keyboard(&s_kb);
        }
    } else if (s_usage_ref[usage] && --s_usage_ref[usage] == 0u) {
        bit_put(usage, false);
        slot_remove(usage);
        keys_out_keyboard(&s_kb);
    }
}

static void consumer_change(int bit, bool add)
{
    if (bit < 0) {
        return;
    }
    if (add) {
        if (s_cons_ref[bit]++ == 0u) {
            s_cons |= 1u << bit;
            keys_out_consumer(s_cons);
        }
    } else if (s_cons_ref[bit] && --s_cons_ref[bit] == 0u) {
        s_cons &= ~(1u << bit);
        keys_out_consumer(s_cons);
    }
}

/* One basic code (0x0000-0x00FF). */
static void basic(uint16_t code, bool press)
{
    if (code >= 0x04u && code <= 0xA4u) {
        usage_change((uint8_t)code, press);
    } else if (code >= 0xE0u && code <= 0xE7u) {
        if (mods_change((uint8_t)(1u << (code - 0xE0u)), press)) {
            keys_out_keyboard(&s_kb);
        }
    } else {
        consumer_change(keys_consumer_bit_of_via(code), press); /* 0xA5-0xA7 (system) and others: nothing */
    }
}

static void apply(uint16_t code, bool press)
{
    if (code <= 0x00FFu) {
        basic(code, press);
    } else if (code <= 0x1FFFu) { /* 7.2: LSFT(kc) and friends: 5-bit modifier field, bit 4 = right-hand */
        unsigned m = (code >> 8) & 0x1Fu;
        uint8_t mask = (uint8_t)((m & 0x10u) ? (m & 0x0Fu) << 4 : (m & 0x0Fu));
        if (press) {
            if (mods_change(mask, true)) {
                keys_out_keyboard(&s_kb);
            }
            basic(code & 0xFFu, true);
        } else {
            basic(code & 0xFFu, false);
            if (mods_change(mask, false)) {
                keys_out_keyboard(&s_kb);
            }
        }
    } else if (code >= VIA_MO_FIRST && code <= VIA_MO_LAST) {
        unsigned layer = code & 0x1Fu;
        if (layer < KEYMAP_LAYERS) {
            if (press) {
                s_layer_ref[layer]++;
            } else if (s_layer_ref[layer]) {
                s_layer_ref[layer]--;
            }
        }
    }
    /* Anything else (Topre functions without a v1 meaning, QMK features we do not have): nothing (7.6). */
}

void keys_edge(uint8_t key, bool pressed)
{
    if (key >= KEY_COUNT) {
        return;
    }
    if (pressed) {
        if (s_code[key] != VIA_NO) {
            return; /* already held */
        }
        uint16_t c = keys_resolve(key);
        s_code[key] = c;
        if (c != VIA_NO) {
            apply(c, true);
        }
    } else {
        uint16_t c = s_code[key];
        s_code[key] = VIA_NO;
        if (c != VIA_NO) {
            apply(c, false);
        }
    }
}
