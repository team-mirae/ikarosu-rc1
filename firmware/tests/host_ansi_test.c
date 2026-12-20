/*
 * Host tests for ANSI compatibility mode (docs/spec/ansi.md, feature 4, firmware 0.4.0): every key-engine vector of
 * ansi.md 11.2 (V1-V29), the key side of 11.3 (V32, V33, V35, and M across V34's reset) and the lifecycle of 11.4
 * that lives in the key engine and the report pipeline (V41-V44). Each vector runs through the real report pipeline
 * (core/report.c) in both protocols: NKRO (report protocol, interface 1) and boot (6KRO, interface 0), and the
 * reports are compared byte for byte. The Vial side of 11.3 is in host_vial_test.c, the LED side of 11.4 in
 * host_core_test.c.
 *
 * Build and run by tests/run_tests.py.
 *
 * SPDX-License-Identifier: MIT
 */
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "ansi.h"
#include "keymap.h"
#include "keys.h"
#include "report.h"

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

/* ---- the reports the host sees -------------------------------------------------------------------------------- */

#define MAX_REPORTS 64u

static uint8_t s_got[MAX_REPORTS][REPORT_MAX_LEN];
static unsigned s_n;
static unsigned s_overflow;

/* Keyboard reports only: interface 0's 8-byte report, or interface 1's 31-byte report ID 1 (consumer is ID 2). */
static void drain(void)
{
    uint8_t itf, buf[REPORT_MAX_LEN];
    uint16_t len;
    while (report_peek(&itf, buf, &len)) {
        bool kb = (itf == REPORT_ITF_KEYBOARD && len == REPORT_BOOT_LEN) ||
                  (itf == REPORT_ITF_NKRO && len == REPORT_NKRO_LEN && buf[0] == 1u);
        if (kb) {
            if (s_n < MAX_REPORTS) {
                memset(s_got[s_n], 0, REPORT_MAX_LEN);
                memcpy(s_got[s_n], buf, len);
                s_n++;
            } else {
                s_overflow++;
            }
        }
        report_pop();
    }
}

static void forget(void)
{
    drain();
    s_n = 0;
    s_overflow = 0;
}

/* "+57 +56 -56 -57": one key edge per token, reports drained after each (the host polls faster than we type). */
static void edges(const char *e)
{
    while (*e) {
        if (*e == '+' || *e == '-') {
            bool press = *e == '+';
            char *end;
            unsigned long k = strtoul(e + 1, &end, 10);
            keys_edge((uint8_t)k, press);
            drain();
            e = end;
        } else {
            e++;
        }
    }
}

/* ---- expected reports ----------------------------------------------------------------------------------------- */

/* One state "MM: u1 u2 ..." (ansi.md 11.1) as the boot report, or the NKRO report. */
static void format_state(const char *s, const char *end, bool nkro, uint8_t out[REPORT_MAX_LEN])
{
    memset(out, 0, REPORT_MAX_LEN);
    char *p;
    unsigned long mods = strtoul(s, &p, 16);
    unsigned used = 0;
    if (nkro) {
        out[0] = 1u; /* report ID 1, then 00, then the bitmap (usage U at byte 2 + U/8) */
        out[2u + 28u] = (uint8_t)mods;
    } else {
        out[0] = (uint8_t)mods;
    }
    if (*p == ':') {
        p++;
    }
    while (p < end) {
        if (*p == ' ') {
            p++;
            continue;
        }
        char *q;
        unsigned long u = strtoul(p, &q, 16);
        if (q == p) {
            break;
        }
        p = q;
        if (nkro) {
            out[2u + u / 8u] |= (uint8_t)(1u << (u % 8u));
        } else if (used < 6u) {
            out[2u + used++] = (uint8_t)u;
        }
    }
}

static void dump(const uint8_t *r, bool nkro)
{
    unsigned n = nkro ? REPORT_NKRO_LEN : REPORT_BOOT_LEN;
    for (unsigned i = 0; i < n; i++) {
        printf("%02X", r[i]);
    }
}

/* `want`: "02: | 02: 23 | 02: | 00:", or "" for no report. */
static void expect(const char *what, const char *want, bool nkro)
{
    uint8_t w[MAX_REPORTS][REPORT_MAX_LEN];
    unsigned n = 0;
    const char *s = want;
    while (*s) {
        while (*s == ' ' || *s == '|') {
            s++;
        }
        if (!*s) {
            break;
        }
        const char *end = strchr(s, '|');
        if (!end) {
            end = s + strlen(s);
        }
        format_state(s, end, nkro, w[n++]);
        s = end;
    }
    bool same = s_n == n && s_overflow == 0;
    unsigned len = nkro ? REPORT_NKRO_LEN : REPORT_BOOT_LEN;
    for (unsigned i = 0; same && i < n; i++) {
        same = memcmp(s_got[i], w[i], len) == 0;
    }
    CHECK(same, "%s (%s): %u reports, want %u", what, nkro ? "NKRO" : "boot", s_n, n);
    if (!same) {
        for (unsigned i = 0; i < s_n || i < n; i++) {
            printf("    got  ");
            if (i < s_n) {
                dump(s_got[i], nkro);
            }
            printf("\n    want ");
            if (i < n) {
                dump(w[i], nkro);
            }
            printf("\n");
        }
    }
}

/* ---- a vector ------------------------------------------------------------------------------------------------- */

typedef enum { OFF, ON, ON_FN_HELD } start_t;

/* Fresh start (default keymap, mode off), the host in `protocol`, then the start state of the vector. */
static void start(start_t st, bool boot)
{
    keys_init();
    (void)keymap_reset_defaults();
    report_init(true);
    report_set_protocol(boot ? REPORT_PROTOCOL_BOOT : REPORT_PROTOCOL_REPORT);
    report_set_link(true);
    if (st == ON) {
        edges("+57 +56 -56 -57");
    } else if (st == ON_FN_HELD) {
        edges("+57 +56 -56");
    }
    forget();
}

typedef void (*setup_fn)(void);

static void vector(const char *name, start_t st, setup_fn setup, const char *e, const char *want_boot,
                   const char *want_nkro, bool on_after)
{
    for (int boot = 0; boot < 2; boot++) {
        start(st, boot);
        if (setup) {
            setup();
        }
        bool was = keys_ansi();
        CHECK(was == (st != OFF), "%s: start state", name);
        edges(e);
        expect(name, boot ? want_boot : want_nkro, !boot);
        CHECK(keys_ansi() == on_after, "%s (%s): mode %s after, want %s", name, boot ? "boot" : "NKRO",
              keys_ansi() ? "on" : "off", on_after ? "on" : "off");
    }
}

#define V(name, st, e, want, on) vector(name, st, NULL, e, want, want, on)

/* ---- 11.2 ----------------------------------------------------------------------------------------------------- */

static void test_entry_and_layers(void)
{
    /* V1, V2: entry through either Fn, no report; the mode counts its entries (the LED restarts on each) */
    start(OFF, false);
    uint32_t e0 = keys_ansi_entries();
    edges("+57 +56");
    CHECK(keys_ansi() && keys_ansi_entries() == e0 + 1, "V1: on at +56");
    edges("-56 -57");
    CHECK(s_n == 0 && keys_ansi(), "V1: no report, still on");
    V("V1", OFF, "+57 +56 -56 -57", "", true);
    V("V2", OFF, "+63 +56 -56 -63", "", true);

    V("V3", ON, "+12 -12", "02: | 02: 23 | 02: | 00:", true);
    V("V4", ON, "+13 -13 +55 -55 +27 -27 +41 -41",
      "00: 31 | 00: | 00: 31 | 00: | 00: 2F | 00: | 00: 30 | 00:", true);
}

static void test_translation(void)
{
    V("V5", ON, "+43 +7 -7 -43", "02: | 00: | 00: 34 | 00: | 02: | 00:", true);
    V("V6", ON, "+43 +2 -2 -43", "02: | 02: 34 | 02: | 00:", true);
    V("V7", ON, "+43 +10 -10 -43", "02: | 00:", true);

    /* V8: every table key in turn under one left Shift */
    static const struct {
        uint8_t key;
        uint8_t usage;
        bool lifted;
    } T[] = {{2, 0x34, false},  {6, 0x24, false},  {7, 0x34, true},   {8, 0x26, false},  {9, 0x27, false},
             {11, 0x2E, true},  {12, 0x35, false}, {13, 0x31, false}, {26, 0x35, true},  {27, 0x2F, false},
             {39, 0x2E, false}, {40, 0x25, false}, {41, 0x30, false}, {55, 0x2D, false}};
    char e[512] = "+43", w[1024] = "02:";
    for (unsigned i = 0; i < sizeof T / sizeof T[0]; i++) {
        size_t el = strlen(e), wl = strlen(w);
        snprintf(e + el, sizeof e - el, " +%u -%u", T[i].key, T[i].key);
        if (T[i].lifted) {
            snprintf(w + wl, sizeof w - wl, " | 00: | 00: %02X | 00: | 02:", T[i].usage);
        } else {
            snprintf(w + wl, sizeof w - wl, " | 02: %02X | 02:", T[i].usage);
        }
    }
    strcat(e, " -43");
    strcat(w, " | 00:");
    V("V8", ON, e, w, true);
    CHECK(sizeof T / sizeof T[0] == 14u, "V8: 14 characters");
    for (unsigned i = 0; i < sizeof T / sizeof T[0]; i++) {
        const ansi_entry_t *a = ansi_lookup(T[i].key);
        CHECK(a && a->usage == T[i].usage && (a->kind == ANSI_LIFTED) == T[i].lifted, "5.2 table: key %u", T[i].key);
    }
    const ansi_entry_t *z = ansi_lookup(10);
    CHECK(z && z->kind == ANSI_EMPTY, "5.2 table: 0 is empty");
    CHECK(!ansi_lookup(1) && !ansi_lookup(43) && !ansi_lookup(56) && !ansi_lookup(30), "5.2: only the 15 keys");
}

static void test_rolls(void)
{
    V("V9", ON, "+43 +7 +2 -7 -2 -43", "02: | 00: | 00: 34 | 00: | 02: | 02: 34 | 02: | 00:", true);
    V("V10", ON, "+43 +7 +30 -7 -30 -43", "02: | 00: | 00: 34 | 00: | 02: | 02: 04 | 02: | 00:", true);
    V("V11", ON, "+26 +30 -26 -30", "02: | 02: 1F | 02: | 00: | 00: 04 | 00:", true);
    V("V12", ON, "+2 +26 -26 -2", "00: 1F | 02: 1F | 02: | 02: 1F | 00: 1F | 00:", true);
    V("V13", ON, "+43 +2 +7 -7 -2 -43", "02: | 02: 34 | 00: 34 | 00: | 00: 34 | 02: 34 | 02: | 00:", true);
    V("V14", ON, "+43 +7 -43 +43 -7 -43", "02: | 00: | 00: 34 | 00: | 02: | 00:", true);
    /* V14: nothing at -43 and the second +43 while 7 is live */
    start(ON, false);
    edges("+43 +7");
    unsigned n = s_n;
    edges("-43 +43");
    CHECK(s_n == n, "V14: -43 and +43 send nothing while 7 is live");
    edges("-7 -43");
    CHECK(keys_state()->mods == 0 && keys_state()->slots[0] == 0, "V14: ends empty, nothing stuck");
}

static void test_modifiers(void)
{
    V("V15", ON, "+29 +43 +10 -10 -43 -29", "01: | 03: | 03: 27 | 03: | 01: | 00:", true);
    V("V16", ON, "+29 +47 -47 -29", "01: | 01: 06 | 01: | 00:", true);
    V("V17", OFF, "+43 +57 +56 -56 -57 +2 -2 -43", "02: | 02: 34 | 02: | 00:", true);
}

static void test_exit(void)
{
    V("V18", ON, "+43 +109 -109 +2 -2 -43", "02: | 02: 29 | 02: | 02: 1F | 02: | 00:", false);
    start(ON, false);
    edges("+43");
    CHECK(keys_ansi(), "V18: on before +109");
    edges("+109");
    CHECK(!keys_ansi(), "V18: off at +109");

    V("V19", ON, "+56 +2 -2 -56", "20: | 20: 1F | 20: | 00:", false);
    V("V20", ON, "+43 +56 +7 -7 -56 -43", "02: | 22: | 22: 24 | 22: | 02: | 00:", false);

    V("V21 Esc", ON, "+109 -109", "00: 29 | 00:", false);
    V("V21 hankaku", ON, "+0 -0", "00: 35 | 00:", false);
    V("V21 eisu", ON, "+64 -64", "00: 91 | 00:", false);
    V("V21 kana", ON, "+65 -65", "00: 90 | 00:", false);
    V("V21 PC kana", ON, "+66 -66", "00: 88 | 00:", false);
    /* V21 in one run, re-entering between them */
    start(ON, false);
    edges("+109 -109 +57 +56 -56 -57 +0 -0 +57 +56 -56 -57 +64 -64 +57 +56 -56 -57 +65 -65 +57 +56 -56 -57 +66 -66");
    expect("V21 in one run", "00: 29 | 00: | 00: 35 | 00: | 00: 91 | 00: | 00: 90 | 00: | 00: 88 | 00:", true);
    CHECK(!keys_ansi(), "V21: off after the last");

    V("V22", ON, "+57 +78 -78 -57", "00: 4A | 00:", false);
    start(ON, false);
    edges("+57");
    CHECK(!keys_ansi() && s_n == 0, "V22: off at +57, no report");

    /* V23: Fn + right Shift again: off at +57, on at +56 with a new entry (the blink restarts) */
    V("V23", ON, "+57 +56 -56 -57", "", true);
    start(ON, false);
    uint32_t e = keys_ansi_entries();
    edges("+57");
    CHECK(!keys_ansi(), "V23: off at +57");
    edges("+56");
    CHECK(keys_ansi() && keys_ansi_entries() == e + 1, "V23: on at +56, a new entry");
    edges("-56 -57");

    V("V24", ON_FN_HELD, "+13 -13 +78 -78 -57", "00: 31 | 00: | 00: 4A | 00:", true);

    /* exit codes are exact (6): Ctrl, Alt, GUI, left Shift, LSFT(kc) and plain keys stay in the mode */
    static const char *const STAY[] = {"+29 -29", "+67 -67", "+59 -59", "+43 -43", "+12 -12", "+30 -30"};
    for (unsigned i = 0; i < sizeof STAY / sizeof STAY[0]; i++) {
        start(ON, false);
        edges(STAY[i]);
        CHECK(keys_ansi(), "6: '%s' does not leave the mode", STAY[i]);
    }
    CHECK(ansi_is_exit(0x0029) && ansi_is_exit(0x0035) && ansi_is_exit(0x0091) && ansi_is_exit(0x0090) &&
              ansi_is_exit(0x0088) && ansi_is_exit(0x008A) && ansi_is_exit(0x008B) && ansi_is_exit(0x00E5) &&
              ansi_is_exit(0x5221),
          "6: the nine exit codes");
    CHECK(!ansi_is_exit(0x00E0) && !ansi_is_exit(0x00E1) && !ansi_is_exit(0x00E2) && !ansi_is_exit(0x00E3) &&
              !ansi_is_exit(0x00E4) && !ansi_is_exit(0x00E6) && !ansi_is_exit(0x00E7) && !ansi_is_exit(0x5222) &&
              !ansi_is_exit(0x5223) && !ansi_is_exit(0x0235) && !ansi_is_exit(0x7E00),
          "6: modifiers, MO(2), MO(3), LSFT(kc), 7E00 are not exit codes");
}

static void test_held_across(void)
{
    V("V25", OFF, "+12 +57 +56 -12 -56 -57", "00: 2E | 00:", true);
    V("V26", ON, "+26 +57 -26 -57", "02: | 02: 1F | 02: | 00:", false);
    V("V27", ON, "+43 +7 +109 -109 -7 -43", "02: | 00: | 00: 34 | 00: | 02: | 02: 29 | 02: | 00:", false);
    start(ON, false);
    edges("+43 +7");
    unsigned n = s_n;
    edges("+109");
    CHECK(s_n == n + 3 && !keys_ansi(), "V27: +109 ends 7 first (2 reports), then Esc");
    n = s_n;
    edges("-109 -7");
    CHECK(s_n == n + 1, "V27: one report at -109, nothing at -7");
    edges("-43");
}

static void test_boot_eviction(void)
{
    /* V28 is every vector above in boot protocol too. V29: A S D F G H, then 2, then @ */
    vector("V29", ON, NULL, "+30 +31 +32 +33 +34 +35 +2 +26",
           "00: 04 | 00: 04 16 | 00: 04 16 07 | 00: 04 16 07 09 | 00: 04 16 07 09 0A | 00: 04 16 07 09 0A 0B |"
           "00: 16 07 09 0A 0B 1F | 02: 16 07 09 0A 0B 1F | 02: 16 07 09 0A 0B | 02: 16 07 09 0A 0B 1F",
           "00: 04 | 00: 04 16 | 00: 04 16 07 | 00: 04 16 07 09 | 00: 04 16 07 09 0A | 00: 04 16 07 09 0A 0B |"
           "00: 04 16 07 09 0A 0B 1F | 02: 04 16 07 09 0A 0B 1F | 02: 04 16 07 09 0A 0B | 02: 04 16 07 09 0A 0B 1F",
           true);
}

/* ---- 11.3, key side (the Vial requests themselves are checked in host_vial_test.c) ------------------------------- */

static void set_yen_layer3(void) { keymap_ram.code[KEYMAP_ANSI_LAYER][13] = 0x0089; }
static void remove_entry(void) { keymap_ram.code[1][KEYMAP_ANSI_ENTRY_KEY] = VIA_TRNS; }
static void alt_mo3(void) { keymap_ram.code[0][67] = 0x5223; }

static void test_vial_keys(void)
{
    vector("V32", ON, set_yen_layer3, "+13 -13 +43 +13 -13 -43", "00: 89 | 00: | 02: | 02: 89 | 02: | 00:",
           "00: 89 | 00: | 02: | 02: 89 | 02: | 00:", true);
    vector("V33", OFF, remove_entry, "+57 +56 -56 -57", "20: | 00:", "20: | 00:", false);
    vector("V35", OFF, alt_mo3, "+67 +12 -12 +43 +7 -7 -43 -67",
           "02: | 02: 23 | 02: | 00: | 02: | 02: 24 | 02: | 00:", "02: | 02: 23 | 02: | 00: | 02: | 02: 24 | 02: | 00:",
           false);
    CHECK(keys_ansi_entries() == 0, "V35: MO(3) is not the mode (LED stays dark)");

    /* Vial edits take effect from the next press (9): a key held across the edit keeps its press-time code */
    start(ON, false);
    edges("+13");
    keymap_ram.code[KEYMAP_ANSI_LAYER][13] = 0x001A;
    edges("-13 +13 -13");
    expect("9: edit while held", "00: 31 | 00: | 00: 1A | 00:", true);

    /* V34: 0A while the mode is on: M unchanged, held keys keep their press-time codes */
    start(ON, false);
    keymap_ram.code[KEYMAP_ANSI_LAYER][13] = 0x0089;
    edges("+13");
    (void)keymap_reset_defaults();
    CHECK(keys_ansi(), "V34: 0A leaves the mode on");
    edges("-13 +13 -13");
    expect("V34: held key released as pressed, then the default", "00: 89 | 00: | 00: 31 | 00:", true);
}

/* ---- 11.4, key-engine side -------------------------------------------------------------------------------------- */

static void test_lifecycle(void)
{
    /* V41: replug or Vial 0B is a fresh start: keys_init() */
    start(ON, false);
    keys_init();
    CHECK(!keys_ansi(), "V41: off after a restart");

    /* V42: suspend and resume with the mode on; V3 still types ^ */
    start(ON, false);
    report_set_link(false);
    CHECK(keys_ansi(), "V42: on while suspended");
    report_set_link(true);
    forget();
    edges("+12 -12");
    expect("V42: V3 after resume", "02: | 02: 23 | 02: | 00:", true);
    CHECK(keys_ansi(), "V42: still on");

    /* V43: bus reset (the link goes down and the host configures again, usb/usb_app.c) */
    start(ON, false);
    report_set_link(false);
    report_set_protocol(REPORT_PROTOCOL_REPORT);
    report_set_link(true);
    CHECK(keys_ansi(), "V43: mode still on after a bus reset");

    /* V44: boot protocol and back, V5 the same on each interface */
    start(ON, false);
    report_set_protocol(REPORT_PROTOCOL_BOOT);
    forget();
    CHECK(keys_ansi(), "V44: on in boot protocol");
    edges("+43 +7 -7 -43");
    expect("V44 V5 in boot", "02: | 00: | 00: 34 | 00: | 02: | 00:", false);
    report_set_protocol(REPORT_PROTOCOL_REPORT);
    forget();
    CHECK(keys_ansi(), "V44: on back in report protocol");
    edges("+43 +7 -7 -43");
    expect("V44 V5 in NKRO", "02: | 00: | 00: 34 | 00: | 02: | 00:", true);

    /* outside the mode plain keys roll as in 0.3.x (only modified and lifted keys are ended by a press) */
    V("plain roll, mode off", OFF, "+26 +30 -26 -30", "00: 2F | 00: 2F 04 | 00: 04 | 00:", false);
    V("plain roll, mode on", ON, "+30 +31 -30 -31", "00: 04 | 00: 04 16 | 00: 16 | 00:", true);
}

int main(void)
{
    test_entry_and_layers();
    test_translation();
    test_rolls();
    test_modifiers();
    test_exit();
    test_held_across();
    test_boot_eviction();
    test_vial_keys();
    test_lifecycle();
    printf("host ANSI tests: %d passed, %d failed\n", s_pass, s_fail);
    return s_fail ? 1 : 0;
}
