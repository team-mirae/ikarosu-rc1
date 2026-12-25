/*
 * The Vial store. See vial_store.h; section numbers are vial.md's.
 *
 * SPDX-License-Identifier: MIT
 */
#include "vial_store.h"

#include <string.h>

#include "keymap.h"

static const uint8_t MAGIC[4] = {'R', 'V', '0', '1'};

static int s_current = -1;
static uint32_t s_gen;
static bool s_pending;
static uint32_t s_changed_at;
static uint32_t s_failures;
static uint8_t s_buf[VSTORE_SLOT_SIZE];

_Static_assert(VSTORE_OFF_KEYMAP + KEYMAP_LAYERS * VSTORE_KEYS * 2u == VSTORE_OFF_MACROS, "7.2 keymap size");
_Static_assert(VSTORE_OFF_MACROS + KEYMAP_MACRO_BYTES == VSTORE_OFF_COMBOS, "7.2 macro size");
_Static_assert(VSTORE_OFF_COMBOS + KEYMAP_COMBOS * KEYMAP_COMBO_BYTES == VSTORE_OFF_REVISION, "7.2 combo size");
_Static_assert(VSTORE_OFF_REVISION + 1u == VSTORE_OFF_RESERVED, "7.2 revision byte");
_Static_assert(VSTORE_SLOTS * VSTORE_SLOT_SIZE == VSTORE_PAGE_SIZE, "two slots per page");

uint32_t vstore_crc32(const uint8_t *p, size_t n)
{
    uint32_t crc = 0xFFFFFFFFu;
    while (n--) {
        crc ^= *p++;
        for (unsigned b = 0; b < 8u; b++) {
            crc = (crc >> 1) ^ (0xEDB88320u & (0u - (crc & 1u)));
        }
    }
    return ~crc;
}

static uint32_t get32le(const uint8_t *p)
{
    return (uint32_t)p[0] | (uint32_t)p[1] << 8 | (uint32_t)p[2] << 16 | (uint32_t)p[3] << 24;
}

static void put32le(uint8_t *p, uint32_t v)
{
    p[0] = (uint8_t)v;
    p[1] = (uint8_t)(v >> 8);
    p[2] = (uint8_t)(v >> 16);
    p[3] = (uint8_t)(v >> 24);
}

bool vstore_slot_valid(const uint8_t *slot, uint32_t *gen)
{
    uint32_t g = get32le(&slot[VSTORE_OFF_GEN]);
    if (memcmp(&slot[VSTORE_OFF_MAGIC], MAGIC, 4) || slot[VSTORE_OFF_LAYERS] != KEYMAP_LAYERS ||
        slot[VSTORE_OFF_KEYS] != VSTORE_KEYS || g == 0xFFFFFFFFu ||
        get32le(&slot[VSTORE_OFF_CRC]) != vstore_crc32(slot, VSTORE_OFF_CRC)) {
        return false;
    }
    if (gen) {
        *gen = g;
    }
    return true;
}

void vstore_encode(uint32_t gen, uint8_t out[VSTORE_SLOT_SIZE])
{
    memset(out, 0, VSTORE_OFF_REVISION);
    memset(&out[VSTORE_OFF_REVISION], 0xFF, VSTORE_SLOT_SIZE - VSTORE_OFF_REVISION);
    out[VSTORE_OFF_REVISION] = KEYMAP_REVISION;
    memcpy(&out[VSTORE_OFF_MAGIC], MAGIC, 4);
    out[VSTORE_OFF_LAYERS] = KEYMAP_LAYERS;
    out[VSTORE_OFF_KEYS] = VSTORE_KEYS;
    put32le(&out[VSTORE_OFF_GEN], gen);
    uint8_t *p = &out[VSTORE_OFF_KEYMAP];
    for (unsigned l = 0; l < KEYMAP_LAYERS; l++) {
        for (unsigned k = 0; k < KEY_COUNT; k++) {
            if (keymap_key_present(k)) {
                uint16_t c = keymap_ram.code[l][k];
                *p++ = (uint8_t)c;
                *p++ = (uint8_t)(c >> 8);
            }
        }
    }
    memcpy(&out[VSTORE_OFF_MACROS], keymap_ram.macros, KEYMAP_MACRO_BYTES);
    memcpy(&out[VSTORE_OFF_COMBOS], keymap_ram.combos, sizeof keymap_ram.combos);
    put32le(&out[VSTORE_OFF_CRC], vstore_crc32(out, VSTORE_OFF_CRC));
}

void vstore_decode(const uint8_t *slot)
{
    const uint8_t *p = &slot[VSTORE_OFF_KEYMAP];
    for (unsigned l = 0; l < KEYMAP_LAYERS; l++) {
        for (unsigned k = 0; k < KEY_COUNT; k++) {
            if (keymap_key_present(k)) {
                keymap_ram.code[l][k] = (uint16_t)(p[0] | p[1] << 8);
                p += 2;
            } else {
                keymap_ram.code[l][k] = 0x0000u; /* 7.2: not stored */
            }
        }
    }
    memcpy(keymap_ram.macros, &slot[VSTORE_OFF_MACROS], KEYMAP_MACRO_BYTES);
    memcpy(keymap_ram.combos, &slot[VSTORE_OFF_COMBOS], sizeof keymap_ram.combos);
}

int vstore_load(const uint8_t *page)
{
    uint32_t ga = 0, gb = 0;
    bool va = vstore_slot_valid(page, &ga);
    bool vb = vstore_slot_valid(page + VSTORE_SLOT_SIZE, &gb);
    s_pending = false;
    if (!va && !vb) {
        (void)keymap_reset_defaults();
        s_current = -1;
        s_gen = 0;
        return -1;
    }
    s_current = (vb && (!va || gb > ga)) ? 1 : 0;
    s_gen = s_current ? gb : ga;
    const uint8_t *slot = page + (unsigned)s_current * VSTORE_SLOT_SIZE;
    vstore_decode(slot);
    uint8_t revision = slot[VSTORE_OFF_REVISION]; /* upgrades in RAM only: nothing is written at load */
    if (revision == 0xFFu) {
        keymap_upgrade_from_0_3();
        revision = 0x01u;
    }
    if (revision == 0x01u) {
        keymap_upgrade_from_0_4();
        revision = 0x02u;
    }
    if (revision == 0x02u) {
        keymap_upgrade_from_0_5();
    }
    return s_current;
}

void vstore_changed(uint32_t now)
{
    s_pending = true;
    s_changed_at = now;
}

bool vstore_pending(void) { return s_pending; }
bool vstore_due(uint32_t now) { return s_pending && (uint32_t)(now - s_changed_at) >= VSTORE_SAVE_DELAY_MS; }
int vstore_current(void) { return s_current; }
uint32_t vstore_generation(void) { return s_gen; }
uint32_t vstore_failures(void) { return s_failures; }

static bool erased(const uint8_t *p, unsigned n)
{
    while (n--) {
        if (*p++ != 0xFFu) {
            return false;
        }
    }
    return true;
}

/* Write s_buf to `slot`, the last double word last; verify. */
static bool write_slot(const uint8_t *page, unsigned slot)
{
    uint32_t off = slot * VSTORE_SLOT_SIZE;
    bool ok = vstore_hook_program(off, s_buf, VSTORE_SLOT_SIZE - 8u) &&
              vstore_hook_program(off + VSTORE_SLOT_SIZE - 8u, &s_buf[VSTORE_SLOT_SIZE - 8u], 8u);
    return ok && memcmp(page + off, s_buf, VSTORE_SLOT_SIZE) == 0;
}

bool vstore_save(const uint8_t *page)
{
    s_pending = false;
    uint32_t gen = s_gen + 1u;
    bool wrapped = gen == 0xFFFFFFFFu; /* never valid: start again at 1 on a fresh page */
    if (wrapped) {
        gen = 1u;
    }
    vstore_encode(gen, s_buf);

    unsigned target = s_current == 0 ? 1u : 0u; /* the other slot; A when nothing is loaded */
    bool ok = false;
    if (!wrapped && erased(page + target * VSTORE_SLOT_SIZE, VSTORE_SLOT_SIZE)) {
        ok = write_slot(page, target);
    }
    if (!ok) {
        /* The old record now lives only in RAM until slot A is written (7.4). */
        target = 0u;
        ok = vstore_hook_erase() && erased(page, VSTORE_PAGE_SIZE) && write_slot(page, target);
    }
    if (!ok) {
        s_failures++;
        s_current = -1; /* nothing on flash is known to match; the next save starts from an erase */
        return false;
    }
    s_current = (int)target;
    s_gen = gen;
    return true;
}
