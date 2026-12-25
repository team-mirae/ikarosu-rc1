/*
 * Host tests for feature 2, Vial without a definition file (vial.md): every VIA/Vial command against vial.md 10's
 * vectors (with keys.md 4.0's keymap and the definition with customKeycodes 7E00-7E0A, see QUESTIONS.md), the
 * embedded definition (decompressed by the runner), the Vial store in a RAM model of flash page 99 (save, reload,
 * both slots, torn writes, CRC, generations), keymap reset, 200 requests in a row, and the built descriptors.
 * Built with RC1_NKRO and RC1_VIAL by tests/run_tests.py.
 *
 * SPDX-License-Identifier: MIT
 */
#include <stdarg.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#include "keymap.h"
#include "usb_descriptors.h"
#include "vial.h"
#include "vial_definition.h"
#include "vial_store.h"

static int s_pass, s_fail;

#define CHECK(cond, ...)                                                                                               \
    do {                                                                                                               \
        if (cond) {                                                                                                    \
            s_pass++;                                                                                                  \
        } else {                                                                                                       \
            s_fail++;                                                                                                  \
            printf("FAIL %s:%d: ", __FILE__, __LINE__);                                                                \
            printf(__VA_ARGS__);                                                                                       \
            printf("\n");                                                                                              \
        }                                                                                                              \
    } while (0)

/* ---- flash page 99 model: erase sets FF, program only clears bits (NOR) of erased double words --------------- */

static uint8_t s_page[VSTORE_PAGE_SIZE];
static long s_program_budget = -1; /* bytes left before a "power loss"; -1 = unlimited */
static bool s_dead;                /* power is gone: nothing more reaches the flash */
static unsigned s_erases, s_programs;
static bool s_erase_fails;

bool vstore_hook_erase(void)
{
    s_erases++;
    if (s_erase_fails || s_dead) {
        return false;
    }
    memset(s_page, 0xFF, sizeof s_page);
    return true;
}

bool vstore_hook_program(uint32_t offset, const uint8_t *src, uint32_t len)
{
    if ((offset & 7u) || (len & 7u) || offset + len > VSTORE_PAGE_SIZE) {
        return false;
    }
    for (uint32_t i = 0; i < len; i += 8u) {
        if (s_program_budget == 0 || s_dead) {
            s_dead = true;
            return false; /* power gone: the rest stays as it is */
        }
        for (unsigned b = 0; b < 8u; b++) {
            if (s_page[offset + i + b] != 0xFFu) {
                return false; /* the STM32L4 refuses to program a non-erased double word */
            }
        }
        memcpy(&s_page[offset + i], &src[i], 8u);
        s_programs++;
        if (s_program_budget > 0) {
            s_program_budget -= 8;
        }
    }
    return true;
}

/* ---- request helpers ------------------------------------------------------------------------------------------ */

static uint8_t s_resp[VIAL_REPORT_LEN];

static bool req(uint32_t now, unsigned n, ...)
{
    uint8_t r[VIAL_REPORT_LEN] = {0};
    va_list ap;
    va_start(ap, n);
    for (unsigned i = 0; i < n && i < VIAL_REPORT_LEN; i++) {
        r[i] = (uint8_t)va_arg(ap, int);
    }
    va_end(ap);
    memset(s_resp, 0xEE, sizeof s_resp);
    return vial_handle(r, s_resp, now);
}

static bool starts(const uint8_t *want, unsigned n) { return memcmp(s_resp, want, n) == 0; }

static bool all(const uint8_t *p, unsigned n, uint8_t v)
{
    while (n--) {
        if (*p++ != v) {
            return false;
        }
    }
    return true;
}

static void fresh(void)
{
    memset(s_page, 0xFF, sizeof s_page);
    s_program_budget = -1;
    s_dead = false;
    s_erase_fails = false;
    (void)vstore_load(s_page); /* blank: defaults */
}

/* ---- vial.md 10 ---------------------------------------------------------------------------------------------- */

static void test_vectors(void)
{
    fresh();
    CHECK(req(0, 1, 0x01) && starts((const uint8_t[]){0x01, 0x00, 0x09}, 3), "01: protocol 9");
    CHECK(req(0, 1, 0x11) && starts((const uint8_t[]){0x11, 0x04}, 2), "11: 4 layers");
    CHECK(req(0, 4, 0x04, 0x00, 0x01, 0x0E) && starts((const uint8_t[]){0x04, 0x00, 0x01, 0x0E, 0x00, 0x04}, 6),
          "04 layer 0 index 30 (A) = KC_A");
    /* keys.md 4.0: index 69 is Caps Lock on our map, Fn moved to 57 (R3.9 = row 3, col 9) and 63 (row 3, col 15). */
    CHECK(req(0, 4, 0x04, 0x00, 0x04, 0x05) && starts((const uint8_t[]){0x04, 0x00, 0x04, 0x05, 0x00, 0x39}, 6),
          "04 index 69 = Caps Lock (keys.md 4.0)");
    CHECK(req(0, 4, 0x04, 0x00, 0x03, 0x09) && starts((const uint8_t[]){0x04, 0x00, 0x03, 0x09, 0x52, 0x21}, 6),
          "04 index 57 (Fn) = MO(1)");
    CHECK(req(0, 4, 0x04, 0x00, 0x03, 0x0F) && starts((const uint8_t[]){0x04, 0x00, 0x03, 0x0F, 0x52, 0x21}, 6),
          "04 index 63 (right Ctrl) = MO(1)");
    CHECK(req(0, 4, 0x04, 0x00, 0x01, 0x0D) && starts((const uint8_t[]){0x04, 0x00, 0x01, 0x0D, 0x00, 0xE0}, 6),
          "04 index 29 (left of A) = Left Ctrl");
    CHECK(req(0, 4, 0x04, 0x00, 0x06, 0x0D) && starts((const uint8_t[]){0x04, 0x00, 0x06, 0x0D, 0x00, 0x29}, 6),
          "04 index 109 (Esc)");
    CHECK(req(0, 4, 0x04, 0x01, 0x07, 0x04) && starts((const uint8_t[]){0x04, 0x01, 0x07, 0x04, 0x00, 0xA8}, 6),
          "04 layer 1 index 116 (F6) = Mute");
    CHECK(req(0, 4, 0x04, 0x01, 0x00, 0x01) && starts((const uint8_t[]){0x04, 0x01, 0x00, 0x01, 0x7E, 0x02}, 6),
          "04 layer 1 index 1 (Fn + 1) = 7E02 BT 1");
    CHECK(req(0, 4, 0x04, 0x01, 0x00, 0x05) && starts((const uint8_t[]){0x04, 0x01, 0x00, 0x05, 0x7E, 0x01}, 6),
          "04 layer 1 index 5 (Fn + 5) = 7E01 USB");
    CHECK(req(0, 4, 0x04, 0x01, 0x00, 0x0A) && starts((const uint8_t[]){0x04, 0x01, 0x00, 0x0A, 0x7E, 0x01}, 6),
          "04 layer 1 index 10 (Fn + 0) = 7E01 USB");
    CHECK(req(0, 4, 0x04, 0x01, 0x00, 0x0D) && starts((const uint8_t[]){0x04, 0x01, 0x00, 0x0D, 0x00, 0xAE}, 6),
          "04 layer 1 index 13 (Fn + ¥) = Play/Pause");
    CHECK(req(0, 4, 0x04, 0x00, 0x01, 0x0C) && starts((const uint8_t[]){0x04, 0x00, 0x01, 0x0C, 0x00, 0x00}, 6),
          "04 index 28: no key there");
    CHECK(req(0, 4, 0x04, 0x04, 0x00, 0x00) && s_resp[4] == 0 && s_resp[5] == 0, "04 layer 4: 0000");
    CHECK(req(0, 4, 0x04, 0x00, 0x08, 0x00) && s_resp[4] == 0 && s_resp[5] == 0, "04 row 8: 0000");

    static const uint8_t BUF0[32] = {0x12, 0x00, 0x00, 0x1C, 0x00, 0x35, 0x00, 0x1E, 0x00, 0x1F, 0x00,
                                     0x20, 0x00, 0x21, 0x00, 0x22, 0x00, 0x23, 0x00, 0x24, 0x00, 0x25,
                                     0x00, 0x26, 0x00, 0x27, 0x00, 0x2D, 0x00, 0x2E, 0x00, 0x89};
    CHECK(req(0, 4, 0x12, 0x00, 0x00, 0x1C) && starts(BUF0, 32), "12: layer 0, indices 0-13");
    CHECK(req(0, 4, 0x12, 0x04, 0x00, 0x1C) && all(&s_resp[4], 28, 0x00), "12 past 1024: zeros");

    uint8_t id[12] = {0x06, 0, 0, 0};
    memcpy(&id[4], VIAL_KEYBOARD_ID, 8);
    CHECK(req(0, 2, 0xFE, 0x00) && starts(id, 12), "FE 00: Vial protocol 6, keyboard ID");
    CHECK(req(0, 2, 0xFE, 0x01) && s_resp[0] == (uint8_t)VIAL_DEFINITION_SIZE &&
              s_resp[1] == (uint8_t)(VIAL_DEFINITION_SIZE >> 8) && s_resp[2] == 0 && s_resp[3] == 0,
          "FE 01: definition size %u", (unsigned)VIAL_DEFINITION_SIZE);
    CHECK(req(0, 4, 0xFE, 0x02, 0x00, 0x00) && memcmp(s_resp, VIAL_DEFINITION, 32) == 0, "FE 02 page 0");
    unsigned last = (VIAL_DEFINITION_SIZE - 1u) / 32u, tail = VIAL_DEFINITION_SIZE - last * 32u;
    CHECK(req(0, 4, 0xFE, 0x02, last & 0xFF, last >> 8) && memcmp(s_resp, &VIAL_DEFINITION[last * 32u], tail) == 0 &&
              all(&s_resp[tail], 32u - tail, 0xFF),
          "FE 02 last page, FF after the end");
    CHECK(req(0, 4, 0xFE, 0x02, 0x00, 0x01) && all(s_resp, 32, 0xFF), "FE 02 page 256: all FF");

    /* vial.md 6: no gate */
    for (uint8_t sub = 0x05; sub <= 0x07; sub++) {
        CHECK(req(0, 2, 0xFE, sub) && s_resp[0] == 0x01 && s_resp[1] == 0x00 && all(&s_resp[2], 30, 0xFF),
              "FE %02X: unlocked, no request, no unlock keys", sub);
    }
    CHECK(req(0, 2, 0xFE, 0x08) && all(s_resp, 32, 0xFF), "FE 08 lock: accepted, nothing changes");
    CHECK(req(0, 2, 0xFE, 0x05) && s_resp[0] == 0x01, "still unlocked after FE 08");
    CHECK(req(0, 2, 0xFE, 0x09) && all(s_resp, 32, 0xFF), "FE 09 QMK settings: none");
    CHECK(req(0, 3, 0xFE, 0x0D, 0x00) && s_resp[0] == 0 && s_resp[1] == KEYMAP_COMBOS, "FE 0D 00: 8 combos");

    CHECK(req(0, 6, 0x05, 0x00, 0x01, 0x0E, 0x00, 0x05) &&
              starts((const uint8_t[]){0x05, 0x00, 0x01, 0x0E, 0x00, 0x05}, 6) && keymap_code(0, 30) == 0x0005,
          "05: accepted with no chord, A -> B");
    CHECK(req(0, 6, 0x05, 0x00, 0x03, 0x09, 0x00, 0x04) && keymap_code(0, 57) == 0x0004,
          "05 on Fn (MO(1)) accepted with no chord");
    CHECK(req(0, 2, 0x02, 0x03) && s_resp[0] == 0xFF && all(&s_resp[1], 31, 0x00), "02 03: matrix state refused");
    CHECK(req(1234, 2, 0x02, 0x01) && s_resp[2] == 0 && s_resp[3] == 0 && s_resp[4] == 0x04 && s_resp[5] == 0xD2,
          "02 01: uptime 1234 ms big-endian");
    CHECK(req(0, 1, 0x0C) && s_resp[1] == KEYMAP_MACROS, "0C: macro count");
    CHECK(req(0, 1, 0x0D) && s_resp[1] == 0 && s_resp[2] == KEYMAP_MACRO_BYTES, "0D: macro buffer 64");
    CHECK(req(0, 6, 0x0F, 0x00, 0x3E, 0x02, 0xAB, 0xCD) && keymap_ram.macros[62] == 0xAB &&
              keymap_ram.macros[63] == 0xCD,
          "0F: macro bytes stored");
    CHECK(req(0, 4, 0x0E, 0x00, 0x3E, 0x04) && s_resp[4] == 0xAB && s_resp[5] == 0xCD && s_resp[6] == 0 &&
              s_resp[7] == 0,
          "0E: macro bytes read, past the end echoed");
    CHECK(req(0, 1, 0x10) && all(keymap_ram.macros, KEYMAP_MACRO_BYTES, 0), "10: macro reset");
    CHECK(req(0, 1, 0x07) && s_resp[0] == 0xFF, "07 (lighting): unhandled");
    CHECK(!req(0, 1, 0x0B), "0B: no reply (the caller resets)");

    /* 13: set buffer, odd sizes clamped to even, past 1024 ignored */
    CHECK(req(0, 8, 0x13, 0x00, 0x3C, 0x04, 0x00, 0x1A, 0x00, 0x1B) && keymap_code(0, 30) == 0x001A &&
              keymap_code(0, 31) == 0x001B,
          "13: set buffer at index 30");
    CHECK(req(0, 6, 0x13, 0x04, 0x00, 0x02, 0x12, 0x34), "13 past 1024: accepted, ignored");

    CHECK(req(0, 1, 0x0A) && keymap_code(0, 30) == 0x0004 && keymap_code(0, 57) == VIA_MO(1),
          "0A: keymap reset to keys.md 4.0's defaults");
}

/* ---- the Vial store (vial.md 7) ----------------------------------------------------------------------------- */

/* ---- ansi.md 11.3 (V30-V38) and vial.md 7.2/7.3 (revision byte, upgrade of 0.3.x slots) ------------------------- */

static bool read_is(unsigned layer, unsigned row, unsigned col, uint16_t code)
{
    return req(0, 4, 0x04, layer, row, col) && s_resp[0] == 0x04 && s_resp[1] == layer && s_resp[2] == row &&
           s_resp[3] == col && s_resp[4] == (uint8_t)(code >> 8) && s_resp[5] == (uint8_t)code;
}

static bool ansi_defaults(void) /* V30 and V31 */
{
    return read_is(1, 3, 8, 0x7E00) && read_is(3, 0, 0x0C, 0x0223) && read_is(3, 0, 0x0D, 0x0031) &&
           read_is(3, 1, 0x0A, 0x021F) && read_is(3, 3, 0x07, 0x0031) && read_is(3, 0, 0x01, 0x0001);
}

/* A slot as 0.3.x saved it: the RAM keymap encoded, then revision byte FF and the CRC redone, in slot A. */
static void put_slot_a(uint8_t revision)
{
    memset(s_page, 0xFF, sizeof s_page);
    vstore_encode(5, s_page);
    s_page[VSTORE_OFF_REVISION] = revision;
    uint32_t c = vstore_crc32(s_page, VSTORE_OFF_CRC);
    for (unsigned i = 0; i < 4; i++) {
        s_page[VSTORE_OFF_CRC + i] = (uint8_t)(c >> (8u * i));
    }
}

static void layer3_all_trns(void)
{
    for (unsigned k = 0; k < KEY_COUNT; k++) {
        if (keymap_key_present(k)) {
            keymap_ram.code[KEYMAP_ANSI_LAYER][k] = VIA_TRNS;
        }
    }
}

static void test_ansi(void)
{
    fresh();
    CHECK(read_is(1, 3, 8, 0x7E00), "V30: layer 1 index 56 = 7E00 on defaults");
    CHECK(read_is(3, 0, 0x0C, 0x0223) && read_is(3, 0, 0x0D, 0x0031) && read_is(3, 1, 0x0A, 0x021F) &&
              read_is(3, 3, 0x07, 0x0031) && read_is(3, 0, 0x01, 0x0001),
          "V31: layer 3 = the ANSI layer (^ LSFT(6), ¥ \\, @ LSFT(2), ろ \\, 1 transparent)");
    CHECK(read_is(3, 1, 0x0B, 0x002F) && read_is(3, 2, 0x08, 0x0233) && read_is(3, 2, 0x09, 0x0030),
          "ansi.md 4: [ = [, : = LSFT(;), ] = ]");
    unsigned non_trns = 0;
    for (unsigned k = 0; k < KEY_COUNT; k++) {
        non_trns += keymap_key_present(k) && keymap_code(3, k) != VIA_TRNS;
    }
    CHECK(non_trns == 7, "ansi.md 4: seven keys on layer 3, every other key transparent (%u)", non_trns);

    /* V32: layer 3 ¥ -> ¥ (the key side is in host_ansi_test.c) */
    CHECK(req(0, 6, 0x05, 0x03, 0x00, 0x0D, 0x00, 0x89) && keymap_code(3, 13) == 0x0089, "V32: 05 writes layer 3");
    /* V33: remove the entry key */
    CHECK(req(0, 6, 0x05, 0x01, 0x03, 0x08, 0x00, 0x01) && keymap_code(1, 56) == VIA_TRNS, "V33: entry key removed");
    /* V35: Alt (67) -> MO(3) */
    CHECK(req(0, 6, 0x05, 0x00, 0x04, 0x03, 0x52, 0x23) && keymap_code(0, 67) == 0x5223, "V35: Alt = MO(3)");
    CHECK(vstore_save(s_page) && !vstore_pending(), "V32-V35 edits saved");
    /* V34: 0A restores every layer, including layer 3 and layer 1 index 56, and schedules a save */
    CHECK(req(1000, 1, 0x0A) && ansi_defaults() && keymap_code(0, 67) == keymap_default_code(0, 67),
          "V34: 0A restores the ANSI layer and 7E00");
    CHECK(vstore_pending() && vstore_due(1500), "V34: 0A schedules a save");
    CHECK(vstore_save(s_page) && s_page[(unsigned)vstore_current() * VSTORE_SLOT_SIZE + VSTORE_OFF_REVISION] == 0x03,
          "every save writes revision 03 at 0x330");
    CHECK(all(&s_page[(unsigned)vstore_current() * VSTORE_SLOT_SIZE + VSTORE_OFF_RESERVED],
              VSTORE_OFF_CRC - VSTORE_OFF_RESERVED, 0xFF),
          "and FF in the rest of the reserved area");

    /* V36: a 0.3.x save (revision FF, layer 3 all 0001, layer 1 index 56 0001), with a user edit elsewhere */
    fresh();
    layer3_all_trns();
    keymap_ram.code[1][56] = VIA_TRNS;
    keymap_ram.code[0][13] = 0x001A;
    put_slot_a(0xFF);
    uint8_t before[VSTORE_PAGE_SIZE];
    memcpy(before, s_page, sizeof before);
    unsigned e = s_erases, pr = s_programs;
    (void)keymap_reset_defaults();
    CHECK(vstore_load(s_page) == 0, "V36: the 0.3.x slot is valid and loaded");
    CHECK(ansi_defaults() && keymap_code(0, 13) == 0x001A, "V36: upgraded in RAM: ANSI layer, 7E00, edits kept");
    CHECK(memcmp(before, s_page, sizeof before) == 0 && s_erases == e && s_programs == pr && !vstore_pending(),
          "V36: flash unchanged at load, nothing pending");
    req(2000, 6, 0x05, 0x00, 0x00, 0x0D, 0x00, 0x1B);
    CHECK(vstore_save(s_page) && vstore_current() == 1 &&
              s_page[VSTORE_SLOT_SIZE + VSTORE_OFF_REVISION] == 0x03,
          "V36: after the next edit the saved slot has 03 at 0x330 (01 in 0.4.0)");
    (void)keymap_reset_defaults();
    layer3_all_trns();
    CHECK(vstore_load(s_page) == 1 && ansi_defaults() && keymap_code(0, 13) == 0x001B,
          "V36: the new slot reloads with the ANSI layer");

    /* V37: revision FF, layer 3 index 20 = 0005: layer 3 left as stored, 7E00 added */
    fresh();
    layer3_all_trns();
    keymap_ram.code[3][20] = 0x0005;
    keymap_ram.code[1][56] = VIA_TRNS;
    put_slot_a(0xFF);
    CHECK(vstore_load(s_page) == 0 && keymap_code(3, 20) == 0x0005 && keymap_code(3, 12) == VIA_TRNS &&
              keymap_code(1, 56) == 0x7E00,
          "V37: layer 3 left as stored, layer 1 index 56 = 7E00");

    /* revision FF with 7E00 already elsewhere: no second entry key */
    fresh();
    layer3_all_trns();
    keymap_ram.code[1][56] = VIA_TRNS;
    keymap_ram.code[2][30] = 0x7E00;
    put_slot_a(0xFF);
    CHECK(vstore_load(s_page) == 0 && keymap_code(1, 56) == VIA_TRNS && keymap_code(2, 30) == 0x7E00 &&
              keymap_code(3, 12) == 0x0223,
          "vial.md 7.3: 7E00 elsewhere: index 56 left, layer 3 upgraded");

    /* revision FF with index 56 rebound: left alone */
    fresh();
    layer3_all_trns();
    keymap_ram.code[1][56] = 0x00E5;
    put_slot_a(0xFF);
    CHECK(vstore_load(s_page) == 0 && keymap_code(1, 56) == 0x00E5, "vial.md 7.3: index 56 not 0001: left");

    /* V38: revision 01, layer 1 index 56 0001: used as stored */
    fresh();
    layer3_all_trns();
    keymap_ram.code[1][56] = VIA_TRNS;
    put_slot_a(0x01);
    CHECK(vstore_load(s_page) == 0 && keymap_code(1, 56) == VIA_TRNS && keymap_code(3, 12) == VIA_TRNS,
          "V38: revision 01 left as stored (no entry key, layer 3 clear)");

    /* vial.md 7.3, the battery slice: 7E0A at layer 1 index 120 */
    fresh();
    CHECK(read_is(1, 7, 8, 0x7E0A), "Fn + F10 = 7E0A on defaults");
    keymap_ram.code[1][120] = VIA_NO;
    keymap_ram.code[0][13] = 0x001A;
    put_slot_a(0x01);
    memcpy(before, s_page, sizeof before);
    CHECK(vstore_load(s_page) == 0 && keymap_code(1, 120) == 0x7E0A && keymap_code(0, 13) == 0x001A,
          "revision 01, index 120 0000: 7E0A, edits kept");
    CHECK(memcmp(before, s_page, sizeof before) == 0 && !vstore_pending(), "flash unchanged at load");
    keymap_ram.code[1][120] = 0x0045;
    put_slot_a(0x01);
    CHECK(vstore_load(s_page) == 0 && keymap_code(1, 120) == 0x0045, "revision 01, index 120 rebound: left");
    keymap_ram.code[1][120] = VIA_NO;
    keymap_ram.code[2][30] = 0x7E0A;
    put_slot_a(0x01);
    CHECK(vstore_load(s_page) == 0 && keymap_code(1, 120) == VIA_NO, "revision 01, 7E0A elsewhere: left");
    fresh();
    keymap_ram.code[1][120] = VIA_NO;
    put_slot_a(0x02);
    CHECK(vstore_load(s_page) == 0 && keymap_code(1, 120) == VIA_NO, "revision 02: used as stored");

    /* the Bluetooth slice (0.6.0): 7E02-7E09 by the same rule, from revision 02, each key on its own */
    static const uint8_t BT_KEYS[8] = {1, 2, 3, 4, 25, 109, 75, 119};
    fresh();
    for (unsigned i = 0; i < 8; i++) {
        CHECK(keymap_code(1, BT_KEYS[i]) == 0x7E02 + i, "default: Fn + key %u = %04X", BT_KEYS[i], 0x7E02 + i);
        keymap_ram.code[1][BT_KEYS[i]] = VIA_NO;
    }
    keymap_ram.code[1][2] = 0x003B;  /* rebound */
    keymap_ram.code[2][30] = 0x7E04; /* BT 3 elsewhere */
    put_slot_a(0x02);
    CHECK(vstore_load(s_page) == 0 && keymap_code(1, 1) == 0x7E02 && keymap_code(1, 2) == 0x003B &&
              keymap_code(1, 3) == VIA_NO && keymap_code(1, 4) == 0x7E05 && keymap_code(1, 119) == 0x7E09,
          "revision 02: the empty keys get their codes, the user's stay");
    fresh();
    keymap_ram.code[1][1] = VIA_NO;
    put_slot_a(0x03);
    CHECK(vstore_load(s_page) == 0 && keymap_code(1, 1) == VIA_NO, "revision 03: used as stored");
    fresh();
    layer3_all_trns();
    keymap_ram.code[1][1] = VIA_NO;
    keymap_ram.code[1][56] = VIA_TRNS;
    keymap_ram.code[1][120] = VIA_NO;
    put_slot_a(0xFF);
    CHECK(vstore_load(s_page) == 0 && ansi_defaults() && keymap_code(1, 120) == 0x7E0A &&
              keymap_code(1, 1) == 0x7E02,
          "revision FF: every upgrade");

    /* the definition of 0.5.0 (vial.md 8.3-8.5) */
    CHECK(VIAL_DEFINITION_SIZE == 588u, "definition 588 bytes (%u)", (unsigned)VIAL_DEFINITION_SIZE);
    static const uint8_t ID[8] = {0x07, 0xC0, 0xB9, 0x9D, 0x0F, 0xDE, 0x61, 0xAC};
    CHECK(memcmp(VIAL_KEYBOARD_ID, ID, 8) == 0, "keyboard ID 07 C0 B9 9D 0F DE 61 AC");
    fresh();
}

static void test_store(void)
{
    fresh();
    CHECK(vstore_current() == -1 && !vstore_pending(), "blank page: defaults, nothing pending");

    req(100, 6, 0x05, 0x00, 0x00, 0x0D, 0x00, 0x1A); /* ¥ -> W (index 13: row 0 col 13) */
    CHECK(vstore_pending() && !vstore_due(599) && vstore_due(600), "a save is due 500 ms after the change");
    req(400, 6, 0x05, 0x00, 0x00, 0x0D, 0x00, 0x1A); /* same value: no new change */
    CHECK(vstore_due(600), "an unchanged write does not move the timer");
    req(400, 6, 0x05, 0x00, 0x01, 0x0D, 0x00, 0xE4); /* index 29 (left of A) -> Right Ctrl */
    CHECK(!vstore_due(899) && vstore_due(900), "a later change restarts the 500 ms");

    CHECK(vstore_save(s_page) && vstore_current() == 0 && vstore_generation() == 1, "first save: slot A gen 1");
    uint32_t g;
    CHECK(vstore_slot_valid(s_page, &g) && g == 1 && all(&s_page[VSTORE_SLOT_SIZE], VSTORE_SLOT_SIZE, 0xFF),
          "slot A valid, B erased");
    CHECK(memcmp(&s_page[0], "RV01", 4) == 0 && s_page[4] == 4 && s_page[5] == 82, "magic RV01, 4 layers, 82 keys");

    /* reload */
    (void)keymap_reset_defaults();
    CHECK(vstore_load(s_page) == 0 && keymap_code(0, 13) == 0x001A, "reload: ¥ = W from slot A");

    /* second save goes to B without an erase */
    unsigned e = s_erases;
    req(1000, 6, 0x05, 0x01, 0x00, 0x01, 0x00, 0x1E); /* layer 1, index 1 -> 1 */
    CHECK(vstore_save(s_page) && vstore_current() == 1 && vstore_generation() == 2 && s_erases == e,
          "second save: slot B gen 2, no erase");
    CHECK(vstore_load(s_page) == 1 && keymap_code(1, 1) == 0x001E && keymap_code(0, 13) == 0x001A,
          "reload: the higher generation (B)");

    /* third: B is current, A is not erased -> erase the page, write A gen 3 */
    req(2000, 6, 0x05, 0x00, 0x00, 0x00, 0x00, 0x29);
    CHECK(vstore_save(s_page) && vstore_current() == 0 && vstore_generation() == 3 && s_erases == e + 1 &&
              all(&s_page[VSTORE_SLOT_SIZE], VSTORE_SLOT_SIZE, 0xFF),
          "third save: page erased, slot A gen 3, B erased");
    CHECK(vstore_load(s_page) == 0 && vstore_generation() == 3, "reload gen 3");

    /* CRC: one flipped bit in A's keymap makes A invalid, and a lone invalid slot means defaults */
    uint8_t keep = s_page[VSTORE_OFF_KEYMAP + 3];
    s_page[VSTORE_OFF_KEYMAP + 3] ^= 0x01;
    CHECK(!vstore_slot_valid(s_page, &g), "one bit flipped: CRC refuses the slot");
    CHECK(vstore_load(s_page) == -1 && keymap_code(0, 13) == keymap_default_code(0, 13), "no valid slot: defaults");
    s_page[VSTORE_OFF_KEYMAP + 3] = keep;
    CHECK(vstore_slot_valid(s_page, &g) && g == 3, "restored: valid again");
    uint8_t bad[VSTORE_SLOT_SIZE];
    memcpy(bad, s_page, sizeof bad);
    bad[0] = 'X';
    CHECK(!vstore_slot_valid(bad, &g), "wrong magic refused");
    vstore_encode(0xFFFFFFFFu, bad);
    CHECK(!vstore_slot_valid(bad, &g), "generation FFFFFFFF never valid");
    CHECK(vstore_crc32((const uint8_t *)"123456789", 9) == 0xCBF43926u, "CRC-32 check value");

    /* torn write into B (power lost after 512 bytes): A still loads, then the next save recovers */
    (void)vstore_load(s_page);
    req(3000, 6, 0x05, 0x00, 0x01, 0x0E, 0x00, 0x05);
    s_program_budget = 512;
    CHECK(!vstore_save(s_page), "torn save: not reported as saved");
    s_program_budget = -1;
    s_dead = false; /* power back: a restart */
    CHECK(vstore_load(s_page) == 0 && vstore_generation() == 3 && keymap_code(0, 30) == 0x0004,
          "after a torn write into B: A (gen 3) loads, the unsaved edit is gone, nothing worse");

    /* torn on the very last double word (the CRC): B invalid */
    req(3000, 6, 0x05, 0x00, 0x01, 0x0E, 0x00, 0x05);
    memset(&s_page[VSTORE_SLOT_SIZE], 0xFF, VSTORE_SLOT_SIZE); /* as if B were erased: write goes to B directly */
    s_program_budget = VSTORE_SLOT_SIZE - 8;
    (void)vstore_save(s_page);
    s_program_budget = -1;
    s_dead = false;
    CHECK(!vstore_slot_valid(&s_page[VSTORE_SLOT_SIZE], &g) && vstore_load(s_page) == 0,
          "torn before the last double word: B invalid, A loads");

    /* a save over a half-written B: B is not erased, so the page is erased and A rewritten */
    req(4000, 6, 0x05, 0x00, 0x01, 0x0E, 0x00, 0x05);
    CHECK(vstore_save(s_page) && vstore_current() == 0 && vstore_generation() == 4, "next save recovers: A gen 4");
    CHECK(vstore_load(s_page) == 0 && keymap_code(0, 30) == 0x0005, "reload: the edit is there");

    /* erase fails: the save fails, is counted, RAM keeps the keymap */
    uint32_t f = vstore_failures();
    req(5000, 6, 0x05, 0x00, 0x01, 0x0E, 0x00, 0x06);
    (void)vstore_save(s_page); /* B */
    req(5100, 6, 0x05, 0x00, 0x01, 0x0E, 0x00, 0x07);
    s_erase_fails = true;
    CHECK(!vstore_save(s_page) && vstore_failures() == f + 1 && keymap_code(0, 30) == 0x0007 &&
              vstore_current() == -1,
          "erase fails: counted, RAM keeps C, nothing claimed on flash");
    s_erase_fails = false;
    CHECK(vstore_save(s_page) && vstore_load(s_page) == 0 && keymap_code(0, 30) == 0x0007,
          "next save after a failure: erase then A");

    /* both slots valid with equal-looking contents: the higher generation wins either way round */
    uint8_t a[VSTORE_SLOT_SIZE], b[VSTORE_SLOT_SIZE];
    keymap_ram.code[0][30] = 0x0011;
    vstore_encode(7, a);
    keymap_ram.code[0][30] = 0x0012;
    vstore_encode(9, b);
    memcpy(s_page, b, sizeof b);
    memcpy(&s_page[VSTORE_SLOT_SIZE], a, sizeof a);
    CHECK(vstore_load(s_page) == 0 && vstore_generation() == 9 && keymap_code(0, 30) == 0x0012, "A gen 9 > B gen 7");
    memcpy(s_page, a, sizeof a);
    memcpy(&s_page[VSTORE_SLOT_SIZE], b, sizeof b);
    CHECK(vstore_load(s_page) == 1 && vstore_generation() == 9 && keymap_code(0, 30) == 0x0012, "B gen 9 > A gen 7");

    /* everything round-trips: macros and combos too */
    fresh();
    for (unsigned i = 0; i < KEYMAP_MACRO_BYTES; i++) {
        keymap_ram.macros[i] = (uint8_t)(i * 7u + 1u);
    }
    for (unsigned i = 0; i < sizeof keymap_ram.combos; i++) {
        keymap_ram.combos[i] = (uint8_t)(i * 3u + 2u);
    }
    keymap_ram.code[3][28] = 0x1234; /* index 28 has no key: not stored */
    keymap_ram.code[2][109] = 0x4321;
    keymap_ram_t before = keymap_ram;
    CHECK(vstore_save(s_page), "save macros and combos");
    memset(&keymap_ram, 0, sizeof keymap_ram);
    (void)vstore_load(s_page);
    bool same = memcmp(keymap_ram.macros, before.macros, sizeof before.macros) == 0 &&
                memcmp(keymap_ram.combos, before.combos, sizeof before.combos) == 0 &&
                keymap_code(2, 109) == 0x4321;
    CHECK(same, "macros, combos and layer 2 round-trip");
    CHECK(!keymap_key_present(28) && keymap_ram.code[3][28] != 0x1234, "a key index with no key is not stored");

    /* 0A: defaults, schedules a save; after it the store holds the defaults */
    req(9000, 1, 0x0A);
    CHECK(vstore_pending() && keymap_code(2, 109) == VIA_TRNS && all(keymap_ram.macros, KEYMAP_MACRO_BYTES, 0) &&
              all(keymap_ram.combos, sizeof keymap_ram.combos, 0),
          "0A: defaults, macros and combos zeroed, a save scheduled");
    CHECK(vstore_save(s_page) && vstore_load(s_page) >= 0 && keymap_code(0, 13) == keymap_default_code(0, 13) &&
              keymap_code(1, 13) == 0x00AE,
          "after 0A and a save: the defaults reload");
    req(9500, 1, 0x0A);
    CHECK(!vstore_pending(), "0A on the defaults: nothing changed, no save");
}

/* ---- 200 in a row --------------------------------------------------------------------------------------------- */

static void test_many(void)
{
    fresh();
    unsigned replies = 0;
    for (unsigned i = 0; i < 200; i++) {
        uint8_t r[VIAL_REPORT_LEN] = {0}, out[VIAL_REPORT_LEN];
        switch (i % 5u) {
        case 0: r[0] = 0x01; break;
        case 1: r[0] = 0x12; r[1] = (uint8_t)((i * 28u) >> 8 & 3u); r[2] = (uint8_t)(i * 28u); r[3] = 0x1C; break;
        case 2: r[0] = 0xFE; r[1] = 0x02; r[2] = (uint8_t)(i % 14u); break;
        case 3: r[0] = 0x05; r[2] = (uint8_t)(i % 8u); r[3] = (uint8_t)(i % 16u); r[5] = 0x04; break;
        default: r[0] = 0xFE; r[1] = 0x05; break;
        }
        replies += vial_handle(r, out, i);
    }
    CHECK(replies == 200, "200 requests in a row: %u replies", replies);
}

/* ---- descriptors (usb.md 4) --------------------------------------------------------------------------------- */

static void test_descriptors(void)
{
    const uint8_t *d = usb_desc_device();
    CHECK(d[8] == 0x53 && d[9] == 0x08 && d[10] == 0x1A && d[11] == 0x03 && d[16] == 0x03, "device: 0853:031A, iSerial 3");
    uint16_t len = 0;
    const uint8_t *c = usb_desc_configuration(&len);
    CHECK(len == 148 && c[2] == 148 && c[3] == 0 && c[4] == 5, "configuration: 148 bytes, 5 interfaces");
    unsigned itfs = 0, eps = 0, seen_ep[16] = {0};
    bool ep_ok = true, vial_itf = false, vial_in = false, vial_out = false;
    for (unsigned i = 0; i + 1 < len; i += c[i]) {
        if (!c[i]) {
            break;
        }
        if (c[i + 1] == 0x04) {
            CHECK(c[i + 2] == itfs, "interface %u in order", itfs);
            if (c[i + 2] == 4) {
                vial_itf = c[i + 4] == 2 && c[i + 5] == 0x03 && c[i + 6] == 0 && c[i + 7] == 0;
            }
            itfs++;
        } else if (c[i + 1] == 0x05) {
            uint8_t a = c[i + 2];
            ep_ok &= (a & 0x0Fu) >= 1u && (a & 0x0Fu) <= 7u && !(seen_ep[a & 0x0Fu] & (a & 0x80u ? 2u : 1u));
            seen_ep[a & 0x0Fu] |= a & 0x80u ? 2u : 1u;
            vial_in |= a == 0x86 && c[i + 3] == 0x03 && c[i + 4] == 0x20 && c[i + 6] == 1;
            vial_out |= a == 0x07 && c[i + 3] == 0x03 && c[i + 4] == 0x40 && c[i + 6] == 1;
            eps++;
        }
    }
    CHECK(itfs == 5 && eps == 7 && ep_ok, "5 interfaces, 7 endpoints, numbers 1-7, no duplicates");
    CHECK(vial_itf && vial_in && vial_out, "interface 4: HID, 2 endpoints, EP 0x86 IN 32, EP 0x07 OUT 64");
    const uint8_t *r = usb_desc_report(4, &len);
    CHECK(r && len == 34 && r[0] == 0x06 && r[1] == 0x60 && r[2] == 0xFF && r[3] == 0x09 && r[4] == 0x61,
          "interface 4 report: usage page FF60, usage 61, 34 bytes");
    r = usb_desc_report(1, &len);
    CHECK(r && r[31] == 0x02, "interface 1 report offset 31 = 02 (NKRO)");
    uint16_t s[32];
    static const char TAG[] = "vial:f64c2b3c";
    bool tag = usb_desc_string(3, s) && (s[0] & 0xFF) == 2u + 2u * 13u;
    for (unsigned i = 0; tag && i < 13; i++) {
        tag = s[1 + i] == (uint16_t)TAG[i];
    }
    CHECK(tag, "string 3 = vial:f64c2b3c");
    CHECK(!usb_desc_string(4, s), "string 4 STALLs");
}

int main(void)
{
    test_vectors();
    test_ansi();
    test_store();
    test_many();
    test_descriptors();
    printf("host vial tests: %d passed, %d failed\n", s_pass, s_fail);
    return s_fail ? 1 : 0;
}
