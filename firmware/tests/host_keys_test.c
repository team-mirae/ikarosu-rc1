/*
 * Host tests for the typing path of 0.2.0: the scan sequence against a register model (ec-scan.md), the calibration
 * test vectors (calibration.md), the key engine and Fn layer (keys.md 10), report bytes (nkro.md 7) and the report
 * pipeline (usb.md 8), and a replayed fast-typing sequence with a one-pass dip mid-press that must not double.
 *
 * Built and run by tests/run_tests.py with core/{scan_seq,matrix,calib,keymap,keys,report}.c and tests/scan_io.h.
 *
 * SPDX-License-Identifier: MIT
 */
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#include "calib.h"
#include "keymap.h"
#include "keys.h"
#include "led.h"
#include "matrix.h"
#include "report.h"
#include "scan_io.h"
#include "scan_seq.h"

static int s_fail, s_pass;
#define CHECK(cond, ...)                                                                                              \
    do {                                                                                                              \
        if (cond) {                                                                                                   \
            s_pass++;                                                                                                 \
        } else {                                                                                                      \
            s_fail++;                                                                                                 \
            printf("FAIL %s:%d: ", __FILE__, __LINE__);                                                               \
            printf(__VA_ARGS__);                                                                                      \
            printf("\n");                                                                                             \
        }                                                                                                             \
    } while (0)

/* ---- register model (tests/scan_io.h) ------------------------------------------------------------------------ */

static uint32_t s_odr[3];
static unsigned s_writes, s_cell_starts, s_conv, s_both_selects;
static uint32_t s_conv_odr[128][3]; /* levels at each conversion of a pass */

static void after_write(void)
{
    s_writes++;
    if ((s_odr[SCAN_PORT_C] & SCAN_PC_SEL_A) && (s_odr[SCAN_PORT_C] & SCAN_PC_SEL_B)) {
        s_both_selects++;
    }
}
void scan_io_set(unsigned port, uint32_t mask) { s_odr[port] |= mask & 0xFFFFu; after_write(); }
void scan_io_clr(unsigned port, uint32_t mask) { s_odr[port] &= ~(mask & 0xFFFFu); after_write(); }
void scan_io_bsrr(unsigned port, uint32_t word)
{
    /* RM0394: when both halves name a bit, set wins */
    s_odr[port] = (s_odr[port] & ~(word >> 16)) | (word & 0xFFFFu);
    after_write();
}
void scan_io_cell_start(void) { s_cell_starts++; }
uint16_t scan_io_convert(void)
{
    if (s_conv < 128) {
        memcpy(s_conv_odr[s_conv], s_odr, sizeof s_odr);
    }
    return (uint16_t)(700u + s_conv++);
}

static bool bit(unsigned port, uint32_t mask) { return (s_odr[port] & mask) != 0; }
static bool cbit(unsigned conv, unsigned port, uint32_t mask) { return (s_conv_odr[conv][port] & mask) != 0; }

static uint8_t key_at(unsigned channel, unsigned line) { return matrix_key_at(channel, line); }
#define CH_A(n) (n)
#define CH_B(n) (8u + (n))

static void test_scan(void)
{
    uint16_t raw[MATRIX_CELLS];
    memset(s_odr, 0, sizeof s_odr);
    s_odr[SCAN_PORT_C] = SCAN_PC_SEL_A | SCAN_PC_ADDR_ALL; /* a dirty start: idle must clean it */
    scan_idle_pins();
    CHECK(bit(SCAN_PORT_A, SCAN_PA_FE1) && (s_odr[SCAN_PORT_A] & SCAN_PA_DRIVE_ALL) == SCAN_PA_DRIVE_ALL &&
              bit(SCAN_PORT_C, SCAN_PC_FE2) && !bit(SCAN_PORT_C, SCAN_PC_SEL_A | SCAN_PC_SEL_B | SCAN_PC_ADDR_ALL),
          "idle: drive lines, PA0, PC4 high; selects and address low");

    s_conv = s_cell_starts = s_both_selects = 0;
    unsigned led_ok = 0;
    for (unsigned ch = 0; ch < MATRIX_CHANNELS; ch++) {
        unsigned before = s_conv;
        uint8_t rgb = (uint8_t)(ch & 7u);
        scan_slot(ch, raw, rgb);
        CHECK(s_conv - before == (unsigned)(matrix_first[ch + 1u] - matrix_first[ch]), "slot %u: one conversion per "
              "populated cell", ch);
        bool r = bit(SCAN_PORT_B, SCAN_PB_LED_R), g = bit(SCAN_PORT_B, SCAN_PB_LED_G),
             b = bit(SCAN_PORT_B, SCAN_PB_LED_B);
        led_ok += r == !!(rgb & LED_R) && g == !!(rgb & LED_G) && b == !!(rgb & LED_B);
    }
    CHECK(s_conv == 82 && s_cell_starts == 82, "82 conversions per pass (ec-scan.md vector 4), got %u", s_conv);
    CHECK(matrix_first[CH_A(1) + 1] == matrix_first[CH_A(1)] && matrix_first[CH_A(4) + 1] == matrix_first[CH_A(4)],
          "A1 and A4 have no cells");
    CHECK(s_both_selects == 0, "never both multiplexer selects high");
    CHECK(led_ok == MATRIX_CHANNELS, "LED shows its colour between slots");
    bool raw_ok = true;
    for (unsigned i = 0; i < MATRIX_CELLS; i++) {
        raw_ok &= raw[i] == 700u + i;
    }
    CHECK(raw_ok, "raw[] in matrix_cells order");

    /* Levels at every conversion: the cell's channel and line, everything else idle, red and blue blanked. */
    unsigned bad = 0;
    for (unsigned i = 0; i < MATRIX_CELLS; i++) {
        unsigned ch = matrix_cells[i].channel, line = matrix_cells[i].line;
        uint32_t want_c = (ch >= 8 ? SCAN_PC_SEL_B : SCAN_PC_SEL_A) | scan_addr_mask(ch & 7u);
        uint32_t c = s_conv_odr[i][SCAN_PORT_C] & (SCAN_PC_SEL_A | SCAN_PC_SEL_B | SCAN_PC_ADDR_ALL | SCAN_PC_FE2);
        uint32_t a = s_conv_odr[i][SCAN_PORT_A] & (SCAN_PA_DRIVE_ALL | SCAN_PA_FE1);
        bool led = cbit(i, SCAN_PORT_B, SCAN_PB_LED_R) || cbit(i, SCAN_PORT_B, SCAN_PB_LED_B);
        if (c != want_c || a != (SCAN_PA_DRIVE_ALL & ~scan_drive_mask(line)) || led) {
            bad++;
        }
        if (i > 0 && (matrix_cells[i].channel < matrix_cells[i - 1].channel ||
                      (matrix_cells[i].channel == matrix_cells[i - 1].channel &&
                       matrix_cells[i].line <= matrix_cells[i - 1].line))) {
            bad++;
        }
    }
    CHECK(bad == 0, "pin levels at every conversion; cells by channel, D0 first (%u bad)", bad);

    /* ec-scan.md vector 1, spelled out: Esc (A5, D0) and Delete (B0, D0). */
    unsigned esc = matrix_cell_of_key(key_at(CH_A(5), 0)), del = matrix_cell_of_key(key_at(CH_B(0), 0));
    CHECK(cbit(esc, 2, 1u << 2) && !cbit(esc, 2, 1u << 13) && cbit(esc, 2, 1u << 14) && !cbit(esc, 2, 1u << 0) &&
              cbit(esc, 2, 1u << 1) && !cbit(esc, 0, 1u << 0) && !cbit(esc, 2, 1u << 4) && !cbit(esc, 0, 1u << 1) &&
              (s_conv_odr[esc][0] & 0xF8u) == 0xF8u,
          "Esc: PC2=1 PC13=0 PC14=1 PC0=0 PC1=1 PA0=0 PC4=0 PA1=0 PA3-PA7=1");
    CHECK(!cbit(del, 2, 1u << 2) && cbit(del, 2, 1u << 13) && !cbit(del, 2, (1u << 14) | 3u) &&
              !cbit(del, 0, 1u << 1),
          "Delete: PC2=0 PC13=1 PC14=PC0=PC1=0 PA1=0");

    /* ec-scan.md vector 2: first cells F5 5 T G B 無変換 (A0), last F6 6 Y H N Space (B7); checked by their usages
     * (keys.md 4.0: the 無変換 position is 英数, LANG2 0091, on our map). */
    static const uint16_t FIRST[6] = {0x3E, 0x22, 0x17, 0x0A, 0x05, 0x91}, LAST[6] = {0x3F, 0x23, 0x1C, 0x0B, 0x11, 0x2C};
    bool order = true;
    for (unsigned i = 0; i < 6; i++) {
        order &= keymap_default[0][matrix_cells[i].key] == FIRST[i];
        order &= keymap_default[0][matrix_cells[MATRIX_CELLS - 6 + i].key] == LAST[i];
    }
    CHECK(order, "pass order: F5 5 T G B 無変換 first, F6 6 Y H N Space last");

    bool map_ok = true;
    unsigned populated = 0;
    for (unsigned k = 0; k < KEY_COUNT; k++) {
        uint8_t c = matrix_cell_of_key(k);
        if (c != KEY_NONE) {
            populated++;
            map_ok &= matrix_cells[c].key == k && key_at(matrix_cells[c].channel, matrix_cells[c].line) == k;
            map_ok &= keymap_default[0][k] != VIA_NO;
        } else {
            map_ok &= keymap_default[0][k] == VIA_NO && keymap_default[1][k] == VIA_NO;
        }
    }
    CHECK(map_ok && populated == 82, "82 populated keys, each with a base code; unused keys empty in both layers");
}

/* ---- calibration (calibration.md "Test vectors") ------------------------------------------------------------- */

static uint8_t KEY_A, KEY_S, KEY_D, KEY_F, KEY_G, KEY_ESC;

static void settle(uint8_t key, uint16_t rest)
{
    for (unsigned i = 0; i < 31; i++) {
        calib_sample(key, rest);
    }
}

static void be16(const uint8_t *p, uint16_t *w, unsigned n)
{
    for (unsigned i = 0; i < n; i++) {
        w[i] = (uint16_t)((p[2 * i] << 8) | p[2 * i + 1]);
    }
}

static void test_calib(void)
{
    uint8_t k = KEY_A;
    calib_init(&CALIB_DEFAULT_PARAMS);
    CHECK(calib_key(k)->rest == 1500 && calib_key(k)->span == 1400 && calib_active_map() == 2, "start-up values");

    /* 1. start-up */
    bool ok = true;
    for (unsigned n = 1; n <= 31; n++) {
        calib_sample(k, 850);
        uint16_t r = calib_key(k)->rest;
        if (n <= 5) {
            ok &= r == 1500;
        }
        if (n == 6) {
            ok &= r == 1499;
        }
        if (n == 30) {
            ok &= r == 1475;
        }
        if (n == 31) {
            ok &= r == 850;
        }
    }
    CHECK(ok, "vector 1: rest 1500 x5, 1499 @6, 1475 @30, 850 @31");

    /* 2. slow upward drift */
    calib_init(&CALIB_DEFAULT_PARAMS);
    settle(k, 850);
    ok = true;
    for (unsigned n = 1; n <= 84; n++) {
        calib_sample(k, 880);
        ok &= calib_key(k)->rest == (n < 84 ? 850 : 851);
    }
    CHECK(ok, "vector 2: raw 880 moves rest to 851 on the 84th sample");
    calib_init(&CALIB_DEFAULT_PARAMS);
    settle(k, 850);
    for (unsigned n = 0; n < 1000; n++) {
        calib_sample(k, 860);
    }
    CHECK(calib_key(k)->rest == 850, "vector 2: raw 860 never moves rest");
    calib_init(&CALIB_DEFAULT_PARAMS);
    settle(k, 850);
    for (unsigned n = 0; n < 1000; n++) {
        calib_sample(k, 1400);
    }
    CHECK(calib_key(k)->rest == 850, "vector 2: raw 1400 never moves rest");

    /* scale function */
    CHECK(calib_depth_to_delta(220, 1400) == 769 && calib_depth_to_delta(80, 1400) == 279 &&
              calib_depth_to_delta(150, 1400) == 525 && calib_depth_to_delta(300, 1400) == 1050,
          "depth-to-delta for span 1400: 769, 279, 525, 1050");

    /* 3. threshold, with A0.12's confirmation (press 1, release 2) */
    calib_init(&CALIB_DEFAULT_PARAMS);
    calib_set_confirm(1, 2);
    settle(k, 850);
    CHECK(calib_threshold(k) == 769, "stock APC3 threshold 769");
    calib_sample(k, 1639);
    CHECK(calib_key(k)->state == 0, "vector 3: 1639 released");
    CHECK(calib_sample(k, 1640) && calib_key(k)->state == 1, "vector 3: 1640 pressed (A0.12: first sample)");
    CHECK(!calib_sample(k, 1600) && calib_key(k)->state == 1, "vector 3: 1600 still pressed");
    CHECK(!calib_sample(k, 1598) && calib_key(k)->state == 1, "vector 3: 1598 once: still pressed");
    CHECK(calib_sample(k, 1598) && calib_key(k)->state == 0, "vector 3: 1598 twice: released");
    /* release confirmation: a pressed decision in between cancels the pending release */
    calib_sample(k, 1700);
    calib_sample(k, 1500);
    calib_sample(k, 1700);
    calib_sample(k, 1500);
    CHECK(calib_key(k)->state == 1, "a pressed sample between two released ones cancels the release");

    /* ours: press confirmation 2 */
    calib_init(&CALIB_DEFAULT_PARAMS);
    settle(k, 850);
    CHECK(!calib_sample(k, 1640) && calib_key(k)->state == 0, "ours: 1640 once: not yet pressed");
    CHECK(calib_sample(k, 1640) && calib_key(k)->state == 1, "ours: 1640 twice: pressed");
    calib_sample(k, 850);
    calib_sample(k, 1640); /* pressed, then a released sample: the pending release count restarts */
    CHECK(calib_key(k)->state == 1, "ours: one released sample does not release");
    calib_sample(k, 850);
    calib_sample(k, 1640); /* one pressed sample while released: nothing */
    calib_sample(k, 850);
    calib_sample(k, 850);
    CHECK(calib_key(k)->state == 0, "ours: released after two, a one-sample spike does not press");

    /* 4. APC switch */
    calib_init(&CALIB_DEFAULT_PARAMS);
    calib_set_confirm(1, 2);
    settle(k, 850);
    calib_set_active_map(1);
    calib_sample(k, 1395);
    CHECK(calib_key(k)->state == 0, "vector 4: APC2 1395 released");
    calib_sample(k, 1396);
    CHECK(calib_key(k)->state == 1, "vector 4: APC2 1396 pressed");
    calib_set_active_map(7);
    CHECK(calib_active_map() == 1, "an active map above 3 is ignored");

    /* 5. span growth */
    calib_init(&CALIB_DEFAULT_PARAMS);
    settle(k, 850);
    calib_sample(k, 2400);
    uint16_t s1 = calib_key(k)->span;
    calib_sample(k, 2400);
    uint16_t s2 = calib_key(k)->span;
    calib_sample(k, 2400);
    uint16_t s3 = calib_key(k)->span;
    CHECK(s1 == 1475 && s2 == 1512 && s3 == 1531, "vector 5: span 1475, 1512, 1531 (got %u %u %u)", s1, s2, s3);

    /* 6. span cap */
    calib_init(&CALIB_DEFAULT_PARAMS);
    settle(k, 850);
    calib_sample(k, 4095);
    s1 = calib_key(k)->span;
    calib_sample(k, 4095);
    s2 = calib_key(k)->span;
    CHECK(s1 == 2322 && s2 == 2350, "vector 6: span 2322, then capped 2350 (got %u %u)", s1, s2);

    /* 7. C3 shape */
    calib_init(&CALIB_DEFAULT_PARAMS);
    settle(KEY_ESC, 900);
    calib_sample(KEY_ESC, 905);
    uint8_t blk[24];
    uint16_t w[12];
    calib_c3_block(KEY_ESC, blk);
    be16(blk, w, 12);
    ok = w[0] == 0 && w[1] == 905 && w[2] == 900 && w[3] == 1400;
    for (unsigned i = 0; i < 8; i++) {
        ok &= w[4 + i] == 280u + 140u * i;
    }
    CHECK(ok, "vector 7: populated idle key: 0, raw, rest, 1400, 280..1260");
    unsigned unused = 0;
    while (matrix_cell_of_key(unused) != KEY_NONE) {
        unused++;
    }
    calib_c3_block((uint8_t)unused, blk);
    be16(blk, w, 12);
    ok = w[0] == 0 && w[1] == 0 && w[2] == 1500 && w[3] == 1400 && w[4] == 280 && w[11] == 1260;
    CHECK(ok, "vector 7: unpopulated key %u: 0, 0, 1500, 1400, 280..1260", unused);
    calib_sample(KEY_ESC, 1800);
    calib_sample(KEY_ESC, 1800);
    calib_c3_block(KEY_ESC, blk);
    CHECK(blk[0] == 1 && blk[1] == 0, "C3 word 0: pressed = 0x0100 (rapid trigger off)");
}

/* ---- keys and reports ----------------------------------------------------------------------------------------- */

static uint8_t K(unsigned channel, unsigned line) { return key_at(channel, line); }

static bool held(uint8_t usage)
{
    return (keys_state()->bits[usage >> 3] >> (usage & 7u)) & 1u;
}

static unsigned held_count(void)
{
    unsigned n = 0;
    for (unsigned u = 0; u < 0xE8; u++) {
        n += held((uint8_t)u);
    }
    return n;
}

static bool consumer_is(uint16_t usage)
{
    uint32_t c = keys_consumer();
    for (unsigned b = 0; b < CONSUMER_BITS; b++) {
        if (c == (1u << b)) {
            return keys_consumer_usage(b) == usage;
        }
    }
    return false;
}

/* keys.md 4.0: Fn is bottom left (key 57, A5 D5); right Ctrl (key 63, B4 D5) is a second Fn. */
#define FN_KEY    K(CH_A(5), 5)
#define RCTRL_KEY K(CH_B(4), 5)

static void tap_with_fn(uint8_t key, const char *what, uint16_t usage, bool consumer)
{
    uint8_t fn = FN_KEY;
    keys_init();
    keys_edge(fn, true);
    keys_edge(key, true);
    bool ok = consumer ? consumer_is(usage) && held_count() == 0 : held(usage) && held_count() == 1;
    keys_edge(key, false);
    keys_edge(fn, false);
    ok &= held_count() == 0 && keys_consumer() == 0;
    CHECK(ok, "Fn + %s -> %04X", what, usage);
}

static void test_keys(void)
{
    report_init(true);
    keys_init();
    keys_edge(K(CH_B(0), 1), true); /* ¥ */
    keys_edge(K(CH_B(3), 4), true); /* ろ */
    CHECK(held(0x89) && held(0x87), "base: ¥ = 89, ろ = 87");
    keys_init();
    keys_edge(K(CH_A(5), 1), true);
    CHECK(held(0x35), "base: 半角/全角 = 35");

    tap_with_fn(K(CH_B(7), 0), "F6", 0xE2, true);
    tap_with_fn(K(CH_B(5), 0), "F7", 0xEA, true);
    tap_with_fn(K(CH_B(6), 0), "F8", 0xE9, true);
    tap_with_fn(K(CH_B(2), 5), "←", 0x4A, false);
    tap_with_fn(K(CH_B(1), 4), "↑", 0x4B, false);
    tap_with_fn(K(CH_B(3), 5), "↓", 0x4E, false);
    tap_with_fn(K(CH_B(1), 5), "→", 0x4D, false);
    tap_with_fn(K(CH_B(3), 1), "-", 0x46, false);
    tap_with_fn(K(CH_B(1), 1), "^", 0x47, false);
    tap_with_fn(K(CH_B(0), 2), "BS", 0x49, false);
    /* keys.md 4.0, layer 1 */
    tap_with_fn(K(CH_B(0), 1), "¥", 0xCD, true);      /* 00AE Play/Pause */
    tap_with_fn(KEY_A, "A", 0xEA, true);              /* 00AA Volume Down */
    tap_with_fn(KEY_S, "S", 0xE9, true);              /* 00A9 Volume Up */
    tap_with_fn(KEY_D, "D", 0xE2, true);              /* 00A8 Mute */
    tap_with_fn(KEY_F, "F", 0xB8, true);              /* 00B0 Eject */
    tap_with_fn(K(CH_A(5), 2), "Tab", 0x39, false);   /* Caps Lock */
    tap_with_fn(KEY_G, "G (transparent)", 0x0A, false);

    uint8_t fn = FN_KEY, one = K(CH_A(7), 1);
    keys_init();
    keys_edge(fn, true);
    keys_edge(one, true);
    CHECK(held_count() == 0 && keys_consumer() == 0 && keys_resolve(one) == VIA_NO, "Fn + 1: nothing");
    keys_edge(one, false);
    keys_edge(fn, false);

    /* keys.md 4.0: Fn+5 and Fn+0 are 7E01 USB, which sends nothing until Bluetooth exists. */
    uint8_t five = K(CH_A(0), 1), zero = K(CH_B(2), 1);
    keys_init();
    keys_edge(fn, true);
    keys_edge(five, true);
    keys_edge(zero, true);
    CHECK(keys_resolve(five) == 0x7E01 && keys_resolve(zero) == 0x7E01 && held_count() == 0 && keys_consumer() == 0,
          "Fn + 5, Fn + 0: 7E01 USB, nothing sent");
    keys_edge(zero, false);
    keys_edge(five, false);
    keys_edge(fn, false);

    /* Right Ctrl is a second Fn, both held at once count once. */
    keys_init();
    keys_edge(RCTRL_KEY, true);
    keys_edge(K(CH_B(2), 5), true);
    CHECK(held(0x4A) && held_count() == 1, "RCtrl + ←: Home (right Ctrl is Fn)");
    keys_edge(K(CH_B(2), 5), false);
    keys_edge(fn, true);
    keys_edge(RCTRL_KEY, false);
    keys_edge(KEY_A, true);
    CHECK(consumer_is(0xEA) && held_count() == 0, "RCtrl, Fn, release RCtrl, A: still layer 1 (Volume Down)");
    keys_edge(KEY_A, false);
    keys_edge(fn, false);
    keys_edge(KEY_A, true);
    CHECK(held(0x04) && held_count() == 1, "both Fn released: A");
    keys_edge(KEY_A, false);

    /* keys.md 4.0, layer 0, bottom row and left of A. */
    static const struct {
        uint8_t channel, line;
        uint8_t usage;
        const char *what;
    } BASE[] = {
        {CH_A(5), 3, 0xE0, "left of A: Left Ctrl"},
        {CH_A(7), 5, 0x39, "R5.2: Caps Lock"},
        {CH_A(6), 5, 0xE2, "R5.3: Left Alt"},
        {CH_A(2), 5, 0xE3, "R5.4: Left GUI"},
        {CH_A(0), 5, 0x91, "left of Space: LANG2 (Mac 英数)"},
        {CH_B(5), 5, 0x90, "right of Space: LANG1 (Mac かな)"},
        {CH_B(6), 5, 0x88, "R5.8: International2 (PC かな)"},
    };
    for (unsigned i = 0; i < sizeof BASE / sizeof BASE[0]; i++) {
        uint8_t k = K(BASE[i].channel, BASE[i].line);
        keys_init();
        keys_edge(k, true);
        CHECK(held(BASE[i].usage) && held_count() == 1, "base: %s", BASE[i].what);
        keys_edge(k, false);
    }
    keys_init();
    keys_edge(FN_KEY, true);
    CHECK(held_count() == 0, "Fn alone sends nothing");
    keys_edge(FN_KEY, false);

    keys_init();
    keys_edge(KEY_A, true);
    keys_edge(fn, true);
    keys_edge(KEY_A, false);
    CHECK(held_count() == 0, "A, Fn, release A: A released (press-time resolution)");
    keys_edge(fn, false);

    uint8_t lshift = K(CH_A(5), 4), left = K(CH_B(2), 5);
    keys_init();
    keys_edge(lshift, true);
    keys_edge(fn, true);
    keys_edge(left, true);
    CHECK(held(0xE1) && held(0x4A) && keys_state()->mods == 0x02 && held_count() == 2, "LShift + Fn + ←: Shift+Home");
    keys_edge(left, false);
    keys_edge(fn, false);
    keys_edge(lshift, false);
    CHECK(held_count() == 0 && keys_state()->mods == 0, "then all released");
}

static bool bytes_are(const uint8_t *got, const uint8_t *want, unsigned n) { return memcmp(got, want, n) == 0; }

static void report_vector(const char *what, const uint8_t *keys, unsigned n, const uint8_t nkro_head[5],
                          unsigned head_len, uint8_t last, const uint8_t boot[8])
{
    keys_init();
    for (unsigned i = 0; i < n; i++) {
        keys_edge(keys[i], true);
    }
    uint8_t nk[REPORT_NKRO_LEN], bt[REPORT_BOOT_LEN], want[REPORT_NKRO_LEN] = {0};
    memcpy(want, nkro_head, head_len);
    want[30] = last;
    report_format_nkro(keys_state(), nk);
    report_format_boot(keys_state(), bt);
    CHECK(bytes_are(nk, want, REPORT_NKRO_LEN), "nkro.md 7 NKRO: %s", what);
    CHECK(bytes_are(bt, boot, 8), "nkro.md 7 boot: %s", what);
}

static void test_reports(void)
{
    report_init(true);
    static const uint8_t z5[5] = {1, 0};
    report_vector("nothing", NULL, 0, z5, 2, 0, (const uint8_t[8]){0});

    uint8_t lsas[3] = {K(CH_A(5), 4), KEY_A, KEY_S};
    report_vector("LShift A S", lsas, 3, (const uint8_t[5]){1, 0, 0x10, 0, 0x40}, 5, 0x02,
                  (const uint8_t[8]){0x02, 0, 0x04, 0x16, 0, 0, 0, 0});

    uint8_t ro[3] = {K(CH_B(3), 4), K(CH_B(0), 1), K(CH_B(6), 5)};
    uint8_t ro_head[20] = {1, 0};
    ro_head[18] = 0x80;
    ro_head[19] = 0x03;
    keys_init();
    for (unsigned i = 0; i < 3; i++) {
        keys_edge(ro[i], true);
    }
    uint8_t nk[REPORT_NKRO_LEN], bt[REPORT_BOOT_LEN], want[REPORT_NKRO_LEN] = {0};
    memcpy(want, ro_head, sizeof ro_head);
    report_format_nkro(keys_state(), nk);
    report_format_boot(keys_state(), bt);
    CHECK(bytes_are(nk, want, REPORT_NKRO_LEN), "nkro.md 7 NKRO: ろ ¥ かな");
    CHECK(bytes_are(bt, (const uint8_t[8]){0, 0, 0x87, 0x89, 0x88, 0, 0, 0}, 8), "nkro.md 7 boot: ろ ¥ かな");

    uint8_t asdfghj[7] = {KEY_A, KEY_S, KEY_D, KEY_F, KEY_G, K(CH_B(7), 3), K(CH_B(5), 3)};
    report_vector("A S D F G H J", asdfghj, 7, (const uint8_t[5]){1, 0, 0x90, 0x2E, 0x40}, 5, 0,
                  (const uint8_t[8]){0, 0, 0x16, 0x07, 0x09, 0x0A, 0x0B, 0x0D});

    uint8_t cons[4];
    report_format_consumer(1u << 0, cons);
    CHECK(cons[0] == 2 && (cons[1] | cons[2] | cons[3]) != 0, "consumer report: ID 2, 3 bytes of bits");

    /* Pipeline: NKRO in report protocol, boot reports in boot protocol, consumer on interface 1 in both. */
    uint8_t itf, buf[REPORT_MAX_LEN];
    uint16_t len;
    report_init(true);
    keys_init();
    report_set_link(true);
    while (report_peek(&itf, buf, &len)) {
        report_pop();
    }
    keys_edge(KEY_A, true);
    CHECK(report_peek(&itf, buf, &len) && itf == REPORT_ITF_NKRO && len == 31 && buf[0] == 1 && buf[2] == 0x10,
          "report protocol: A -> NKRO report on interface 1");
    report_pop();
    report_set_protocol(REPORT_PROTOCOL_BOOT);
    bool saw_boot = false;
    while (report_peek(&itf, buf, &len)) {
        saw_boot |= itf == REPORT_ITF_KEYBOARD && len == 8 && buf[2] == 0x04;
        report_pop();
    }
    CHECK(saw_boot, "SET_PROTOCOL boot: resync sends A on interface 0, 8 bytes");
    keys_edge(KEY_A, false);
    CHECK(report_peek(&itf, buf, &len) && itf == REPORT_ITF_KEYBOARD && len == 8 && buf[2] == 0,
          "boot protocol: release on interface 0");
    report_pop();
    keys_edge(FN_KEY, true);
    keys_edge(K(CH_B(7), 0), true); /* Fn + F6: Mute */
    CHECK(report_peek(&itf, buf, &len) && itf == REPORT_ITF_NKRO && len == 4 && buf[0] == 2,
          "consumer report on interface 1 in boot protocol");
    while (report_peek(&itf, buf, &len)) {
        report_pop();
    }
    CHECK(report_get(REPORT_ITF_NKRO, 2, buf, sizeof buf) == 4 && buf[0] == 2 && (buf[1] | buf[2] | buf[3]),
          "GET_REPORT consumer: Mute held");
    CHECK(report_get(REPORT_ITF_NKRO, 3, buf, sizeof buf) == 0, "GET_REPORT unknown ID: STALL");

    /* Link down: nothing queued; up: resync. Overflow: dropped, then a resync with the latest state. */
    report_set_link(false);
    keys_edge(K(CH_B(7), 0), false);
    CHECK(report_queued() == 0, "link down: nothing queued");
    report_set_link(true);
    CHECK(report_queued() > 0, "link up: resync");
    while (report_peek(&itf, buf, &len)) {
        report_pop();
    }
    for (unsigned i = 0; i < 40; i++) {
        keys_edge(KEY_D, (i & 1u) == 0);
    }
    CHECK(report_dropped() > 0, "a full queue drops and counts");
    unsigned n = 0;
    int last_kb = -1;
    while (report_peek(&itf, buf, &len) && n < 100) {
        if (itf == REPORT_ITF_KEYBOARD) {
            last_kb = buf[2];
        }
        report_pop();
        n++;
    }
    CHECK(n > 0 && n <= REPORT_DEPTH + 2 && last_kb == 0,
          "after overflow the last keyboard report is the current state (D released)");
    report_set_protocol(REPORT_PROTOCOL_REPORT);
}

/* ---- replayed fast typing through calib_pass -> keys -> reports ---------------------------------------------- */

static uint16_t s_raw[MATRIX_CELLS];
static void edge_to_keys(uint8_t key, bool pressed) { keys_edge(key, pressed); }

static void set_raw(uint8_t key, uint16_t v) { s_raw[matrix_cell_of_key(key)] = v; }

/* Press counts per usage, from the NKRO reports a host would see. */
static unsigned s_presses[256];
static uint8_t s_prev[REPORT_NKRO_LEN];

static void host_drain(void)
{
    uint8_t itf, buf[REPORT_MAX_LEN];
    uint16_t len;
    while (report_peek(&itf, buf, &len)) {
        report_pop();
        if (itf != REPORT_ITF_NKRO || buf[0] != 1) {
            continue;
        }
        for (unsigned u = 0; u < 0xE8; u++) {
            bool now = (buf[2 + u / 8] >> (u % 8)) & 1u, was = (s_prev[2 + u / 8] >> (u % 8)) & 1u;
            s_presses[u] += now && !was;
        }
        memcpy(s_prev, buf, REPORT_NKRO_LEN);
    }
}

static void pass(void)
{
    calib_pass(s_raw, edge_to_keys);
    host_drain();
}

static void test_fast_typing(void)
{
    calib_init(&CALIB_DEFAULT_PARAMS);
    keys_init();
    report_init(true);
    report_set_link(true);
    for (unsigned i = 0; i < MATRIX_CELLS; i++) {
        s_raw[i] = 850;
    }
    for (unsigned p = 0; p < 40; p++) {
        pass();
    }
    memset(s_presses, 0, sizeof s_presses);
    memset(s_prev, 0, sizeof s_prev);
    s_prev[0] = 1;

    /* "asdf" rolled fast: each key down 6 passes (12 ms), next key down 3 passes later (6 ms), so they overlap.
     * S dips below its release line for exactly one pass in mid-press; G spikes over the press line for one pass
     * (noise) and must not type. A raw value marked SCAN_RAW_INVALID is skipped. */
    static const uint8_t *keys[4] = {&KEY_A, &KEY_S, &KEY_D, &KEY_F};
    for (unsigned t = 0; t < 30; t++) {
        for (unsigned i = 0; i < 4; i++) {
            unsigned start = 3 * i;
            bool down = t >= start && t < start + 6;
            uint16_t v = down ? 1700 : 850;
            if (i == 1 && t == start + 3) {
                v = 1500; /* the one-pass dip (d = 650 < 769 - 20) */
            }
            set_raw(*keys[i], v);
        }
        set_raw(KEY_G, t == 10 ? 1900 : 850);
        set_raw(KEY_ESC, t == 5 ? SCAN_RAW_INVALID : 850);
        pass();
    }
    CHECK(s_presses[0x04] == 1 && s_presses[0x16] == 1 && s_presses[0x07] == 1 && s_presses[0x09] == 1,
          "fast typing: a s d f once each (got %u %u %u %u)", s_presses[0x04], s_presses[0x16], s_presses[0x07],
          s_presses[0x09]);
    CHECK(s_presses[0x0A] == 0, "a one-pass spike on G does not type");
    unsigned others = 0;
    for (unsigned u = 0; u < 0xE8; u++) {
        others += s_presses[u];
    }
    CHECK(others == 4, "nothing else typed (%u presses)", others);
    bool empty = true;
    for (unsigned i = 2; i < REPORT_NKRO_LEN; i++) {
        empty &= s_prev[i] == 0;
    }
    CHECK(empty && held_count() == 0, "all released at the end");

    /* The same dip with a two-pass dip would be a real release: S types twice. */
    memset(s_presses, 0, sizeof s_presses);
    for (unsigned t = 0; t < 12; t++) {
        set_raw(KEY_S, (t >= 1 && t < 10 && t != 4 && t != 5) ? 1700 : 850);
        pass();
    }
    CHECK(s_presses[0x16] == 2, "a two-pass dip is a release: S twice (got %u)", s_presses[0x16]);
}

int main(void)
{
    KEY_A = K(CH_A(7), 3);
    KEY_S = K(CH_A(6), 3);
    KEY_D = K(CH_A(2), 3);
    KEY_F = K(CH_A(3), 3);
    KEY_G = K(CH_A(0), 3);
    KEY_ESC = K(CH_A(5), 0);
    (void)keymap_reset_defaults(); /* the RAM keymap the engine types from (no Vial store here) */
    CHECK(keymap_default[0][KEY_A] == 0x04 && keymap_default[0][KEY_S] == 0x16 && keymap_default[0][KEY_D] == 0x07 &&
              keymap_default[0][KEY_F] == 0x09 && keymap_default[0][KEY_G] == 0x0A &&
              keymap_default[0][KEY_ESC] == 0x29,
          "matrix x keymap: A S D F G Esc");

    test_scan();
    test_calib();
    test_keys();
    test_reports();
    test_fast_typing();
    printf("host keys tests: %d passed, %d failed\n", s_pass, s_fail);
    return s_fail ? 1 : 0;
}
