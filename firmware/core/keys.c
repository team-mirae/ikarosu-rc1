/*
 * Key engine. See keys.h; section numbers are keys.md's, "ansi.md n" are ANSI mode's (feature 4).
 *
 * SPDX-License-Identifier: MIT
 */
#include "keys.h"

#include <string.h>

#include "ansi.h"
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

#define USAGE_FIRST 0x04u /* plain usages 0004-00A4 (keys.md 7.2) */
#define USAGE_LAST  0xA4u
#define LSHIFT_BIT  0x02u /* E1 */
#define SHORTCUT_MODS 0xDDu /* E0, E2, E3, E4, E6, E7: Ctrl, Alt, GUI on either hand (ansi.md 5.1 item 3) */

static kb_state_t s_kb;
static uint32_t s_cons;
static uint8_t s_usage_ref[0xE8];
static uint8_t s_mod_ref[8];  /* plain modifiers: E0-E7 codes and the mask of a modified key without a usage */
static uint8_t s_mk_ref[8];   /* the masks of live modified keys (7.2) */
static uint8_t s_lifted;      /* live lifted keys (ansi.md 5.3; at most one) */
static uint8_t s_cons_ref[CONSUMER_BITS];
static uint8_t s_layer_ref[KEYMAP_LAYERS];
static uint16_t s_code[KEY_COUNT]; /* resolved at press; VIA_NO when not held */
static uint8_t s_rec[KEY_COUNT];   /* ansi.md 3: translation record, 0 = none, else ansi_kind_t */
static uint8_t s_tusage[KEY_COUNT]; /* the usage a kept or lifted translation sent */
static bool s_live[KEY_COUNT];     /* a live modified key (7.2) or a live lifted key (ansi.md 5.3) */
static bool s_ansi;                /* ansi.md 3: M, RAM only */
static uint32_t s_ansi_entries;
static uint32_t s_battery_presses;
static uint16_t s_output_key;

void keys_init(void)
{
    memset(&s_kb, 0, sizeof s_kb);
    s_cons = 0;
    memset(s_usage_ref, 0, sizeof s_usage_ref);
    memset(s_mod_ref, 0, sizeof s_mod_ref);
    memset(s_mk_ref, 0, sizeof s_mk_ref);
    s_lifted = 0;
    memset(s_cons_ref, 0, sizeof s_cons_ref);
    memset(s_layer_ref, 0, sizeof s_layer_ref);
    memset(s_code, 0, sizeof s_code);
    memset(s_rec, 0, sizeof s_rec);
    memset(s_tusage, 0, sizeof s_tusage);
    memset(s_live, 0, sizeof s_live);
    s_ansi = false; /* off at every start (ansi.md 3) */
    s_ansi_entries = 0;
    s_battery_presses = 0;
    s_output_key = 0;
}

const kb_state_t *keys_state(void) { return &s_kb; }
uint32_t keys_consumer(void) { return s_cons; }
bool keys_ansi(void) { return s_ansi; }
uint32_t keys_ansi_entries(void) { return s_ansi_entries; }
uint32_t keys_battery_presses(void) { return s_battery_presses; }

uint16_t keys_take_output_key(void)
{
    uint16_t c = s_output_key;
    s_output_key = 0;
    return c;
}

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

static bool layer_active(unsigned layer)
{
    /* layer 0 is the default layer, always active; layer 3 also while ANSI mode is on (ansi.md 3) */
    return layer == 0u || s_layer_ref[layer] != 0u || (layer == KEYMAP_ANSI_LAYER && s_ansi);
}

uint16_t keys_resolve(uint8_t key)
{
    if (key >= KEY_COUNT) {
        return VIA_NO;
    }
    for (int l = (int)KEYMAP_LAYERS - 1; l >= 0; l--) {
        if (!layer_active((unsigned)l)) {
            continue;
        }
        uint16_t c = layer_code((unsigned)l, key);
        if (c != VIA_TRNS) {
            return c;
        }
    }
    return VIA_NO;
}

/* ---- 7: keyboard state ------------------------------------------------------------------------------------- */

static void bit_put(kb_state_t *s, uint8_t usage, bool on)
{
    if (on) {
        s->bits[usage >> 3] |= (uint8_t)(1u << (usage & 7u));
    } else {
        s->bits[usage >> 3] &= (uint8_t)~(1u << (usage & 7u));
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

static void slot_remove(kb_state_t *s, uint8_t usage)
{
    for (unsigned i = 0; i < KB_SLOTS; i++) {
        if (s->slots[i] == usage) {
            memmove(&s->slots[i], &s->slots[i + 1u], KB_SLOTS - 1u - i);
            s->slots[KB_SLOTS - 1u] = 0u;
            return;
        }
    }
}

/* The visible modifier byte from the references. Left Shift is derived (ansi.md 5.3): visible when a plain left
 * Shift is held and no lifted key is live, or when a live modified key's mask holds it. */
static void mods_report(void)
{
    uint8_t m = 0;
    for (unsigned i = 0; i < 8u; i++) {
        if (s_mod_ref[i] || s_mk_ref[i]) {
            m |= (uint8_t)(1u << i);
        }
    }
    if (s_lifted && !s_mk_ref[1]) {
        m &= (uint8_t)~LSHIFT_BIT;
    }
    if (m != s_kb.mods) {
        s_kb.mods = m;
        s_kb.bits[KB_BITMAP_LEN - 1u] = m; /* E0-E7 */
        keys_out_keyboard(&s_kb);
    }
}

static void ref_mask(uint8_t ref[8], uint8_t mask, bool add)
{
    for (unsigned i = 0; i < 8u; i++) {
        if (!(mask & (1u << i))) {
            continue;
        }
        if (add) {
            if (ref[i] < 0xFFu) {
                ref[i]++;
            }
        } else if (ref[i]) {
            ref[i]--;
        }
    }
}

/* A usage goes down: one report. If another key already holds it and `gap` is set, first one gap report (the
 * state without that usage, 7.2), so the host sees a new press; the usage keeps its slot. */
static void usage_press(uint8_t usage, bool gap)
{
    if (s_usage_ref[usage]) {
        if (s_usage_ref[usage] < 0xFFu) {
            s_usage_ref[usage]++;
        }
        if (gap) {
            kb_state_t g = s_kb;
            bit_put(&g, usage, false);
            slot_remove(&g, usage);
            keys_out_keyboard(&g);
            keys_out_keyboard(&s_kb);
        }
        return;
    }
    s_usage_ref[usage] = 1u;
    bit_put(&s_kb, usage, true);
    slot_add(usage);
    keys_out_keyboard(&s_kb);
}

/* A usage reference dropped: a report if it was the last. */
static void usage_release(uint8_t usage)
{
    if (s_usage_ref[usage] && --s_usage_ref[usage] == 0u) {
        bit_put(&s_kb, usage, false);
        slot_remove(&s_kb, usage);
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

/* 7.2: the modifier mask of LSFT(kc) and friends (5-bit field, bit 4 = right hand). */
static uint8_t mod_mask(uint16_t code)
{
    unsigned m = (code >> 8) & 0x1Fu;
    return (uint8_t)((m & 0x10u) ? (m & 0x0Fu) << 4 : (m & 0x0Fu));
}

static bool is_usage(uint16_t kc) { return kc >= USAGE_FIRST && kc <= USAGE_LAST; }

/* 7.2: a modified key with a usage (0004-00A4); it is live from its press until its release or until it is ended. */
static bool is_modified_key(uint16_t code) { return code >= 0x0100u && code <= 0x1FFFu && is_usage(code & 0xFFu); }

/* A live modified key or live lifted key released now (7.2 "Release", ansi.md 5.3). */
static void end_one(uint8_t key)
{
    s_live[key] = false;
    if (s_rec[key] == ANSI_LIFTED) {
        usage_release(s_tusage[key]);
        if (s_lifted) {
            s_lifted--;
        }
        mods_report();
    } else {
        usage_release((uint8_t)(s_code[key] & 0xFFu));
        ref_mask(s_mk_ref, mod_mask(s_code[key]), false);
        mods_report();
    }
}

/* 7.2 / ansi.md 5.3 "Ending": the press of a key that sends a usage first ends every live modified key and every
 * live lifted key (at most one of them is live); their real releases later do nothing. */
static void end_live(void)
{
    for (unsigned k = 0; k < KEY_COUNT; k++) {
        if (s_live[k]) {
            end_one((uint8_t)k);
        }
    }
}

/* One basic code (0x0000-0x00FF). */
static void basic(uint16_t code, bool press)
{
    if (is_usage(code)) {
        if (press) {
            end_live();
            usage_press((uint8_t)code, false);
        } else {
            usage_release((uint8_t)code);
        }
    } else if (code >= 0xE0u && code <= 0xE7u) {
        ref_mask(s_mod_ref, (uint8_t)(1u << (code - 0xE0u)), press);
        mods_report();
    } else {
        consumer_change(keys_consumer_bit_of_via(code), press); /* 0xA5-0xA7 (system) and others: nothing */
    }
}

static void apply(uint8_t key, uint16_t code, bool press)
{
    if (code <= 0x00FFu) {
        basic(code, press);
    } else if (is_modified_key(code)) { /* 7.2 */
        uint8_t usage = (uint8_t)(code & 0xFFu);
        if (press) {
            end_live();
            ref_mask(s_mk_ref, mod_mask(code), true);
            mods_report();
            usage_press(usage, true);
            s_live[key] = true;
        } else if (s_live[key]) {
            end_one(key);
        } /* ended earlier: nothing */
    } else if (code <= 0x1FFFu) { /* a modifier-only entry (or a modifier on a non-usage): a plain modifier */
        uint8_t mask = mod_mask(code);
        if (press) {
            ref_mask(s_mod_ref, mask, true);
            mods_report();
            basic(code & 0xFFu, true);
        } else {
            basic(code & 0xFFu, false);
            ref_mask(s_mod_ref, mask, false);
            mods_report();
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
    } else if (code == KC_BATTERY && press) {
        s_battery_presses++; /* no report; the release does nothing */
    } else if (code >= KC_USB && code <= KC_BT_SLOT && press) {
        s_output_key = code; /* the main loop acts on it (core/bt_radio.c); likewise no report */
    }
    /* Anything else (Topre functions without a v1 meaning, QMK features we do not have):
     * nothing (7.6). KC_ANSI never gets here. */
}

/* ---- ansi.md 5: the left-Shift translation --------------------------------------------------------------- */

/* ansi.md 3: some held key's press-resolved code is exactly Left Shift. */
static bool left_shift_held(void)
{
    for (unsigned k = 0; k < KEY_COUNT; k++) {
        if (s_code[k] == 0x00E1u) {
            return true;
        }
    }
    return false;
}

/* ansi.md 5.1: the table entry if this press is translated, else NULL. */
static const ansi_entry_t *translation(uint8_t key, uint16_t code)
{
    if (!s_ansi || !left_shift_held() || (s_kb.mods & SHORTCUT_MODS)) {
        return NULL;
    }
    const ansi_entry_t *e = ansi_lookup(key);
    return (e && e->code == code) ? e : NULL;
}

/* ansi.md 5.3: a translated press. */
static void translate_press(uint8_t key, const ansi_entry_t *e)
{
    s_rec[key] = e->kind;
    s_tusage[key] = e->usage;
    if (e->kind == ANSI_EMPTY) {
        return; /* nothing at all, nothing ended */
    }
    end_live();
    if (e->kind == ANSI_LIFTED) {
        s_lifted++;
        s_live[key] = true;
        mods_report(); /* left Shift cleared */
    }
    usage_press(e->usage, true);
}

/* ansi.md 5.3 "Release": undo what the press recorded. */
static void translate_release(uint8_t key)
{
    uint8_t kind = s_rec[key];
    if (kind == ANSI_KEPT) {
        usage_release(s_tusage[key]);
    } else if (kind == ANSI_LIFTED && s_live[key]) {
        end_one(key);
    } /* lifted and already ended, or empty: nothing */
    s_rec[key] = 0;
}

/* ---- edges (ansi.md 7) ------------------------------------------------------------------------------------- */

void keys_edge(uint8_t key, bool pressed)
{
    if (key >= KEY_COUNT) {
        return;
    }
    if (pressed) {
        if (s_code[key] != VIA_NO) {
            return; /* already held */
        }
        uint16_t c = keys_resolve(key); /* 1: layer 3 active while the mode is on */
        s_code[key] = c;
        if (c == VIA_NO) {
            return;
        }
        if (c == KC_ANSI) { /* 2: enter; nothing else, no report */
            if (!s_ansi) {
                s_ansi = true;
                s_ansi_entries++;
            }
            return;
        }
        if (s_ansi && ansi_is_exit(c)) {
            s_ansi = false; /* 3: leave, then the key acts as usual */
        } else {
            const ansi_entry_t *e = translation(key, c);
            if (e) {
                translate_press(key, e); /* 4 */
                return;
            }
        }
        apply(key, c, true); /* 5 */
    } else {
        uint16_t c = s_code[key];
        if (c == VIA_NO) {
            return;
        }
        if (s_rec[key]) {
            translate_release(key);
        } else if (c != KC_ANSI) { /* a KC_ANSI release does nothing */
            apply(key, c, false);
        }
        s_live[key] = false;
        s_code[key] = VIA_NO;
    }
}
