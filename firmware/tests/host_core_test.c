/*
 * Host tests for the pure core modules (core/vendor.c, core/topre.c, core/journal.c, core/crc16.c, core/led.c),
 * against the test vectors in docs/spec/vendor-protocol.md, flash-layout.md (including every "ROM block vectors"
 * row) and updater-handoff.md. Built and run by
 * tests/run_tests.py with the host compiler.
 *
 * SPDX-License-Identifier: MIT
 */
#include <stdio.h>
#include <string.h>

#include "calib.h"
#include "crc16.h"
#include "journal.h"
#include "led.h"
#include "topre.h"
#include "vendor.h"

static int s_fail, s_pass;

#define CHECK(cond, ...)                                                                                     \
    do {                                                                                                     \
        if (cond) {                                                                                          \
            s_pass++;                                                                                        \
        } else {                                                                                             \
            s_fail++;                                                                                        \
            printf("FAIL %s:%d: ", __FILE__, __LINE__);                                                      \
            printf(__VA_ARGS__);                                                                             \
            printf("\n");                                                                                    \
        }                                                                                                    \
    } while (0)

/* ---- fake hooks ------------------------------------------------------------------------------------------- */
static uint8_t g_identity[160];
static uint8_t g_bank_a[TOPRE_BANK_SIZE], g_bank_b[TOPRE_BANK_SIZE];
static const uint8_t *g_bank;
static uint8_t g_boot_page[JOURNAL_PAGE_SIZE];
static uint8_t g_small_page[JOURNAL_PAGE_SIZE];
static uint16_t g_image_crc = 0x1234;
static bool g_usb = true;
static bool g_arm_ok = true;
static int g_arm_calls;

const uint8_t *vendor_hook_identity(void) { return g_identity; }
const uint8_t *vendor_hook_settings_bank(void) { return g_bank; }
const uint8_t *vendor_hook_boot_record_page(void) { return g_boot_page; }
const uint8_t *vendor_hook_small_journal_page(void) { return g_small_page; }
uint16_t vendor_hook_image_crc(void) { return g_image_crc; }
bool vendor_hook_usb_mode(void) { return g_usb; }
static unsigned g_live_n = 999;
void vendor_hook_live_block(uint8_t n, uint8_t out[RAM_BLOCK_LIVE_LEN])
{
    g_live_n = n;
    for (unsigned i = 0; i < RAM_BLOCK_LIVE_LEN; i++) {
        out[i] = (uint8_t)(0xA0u + i);
    }
}
void vendor_hook_power(uint8_t out[RAM_BLOCK_POWER_LEN])
{
    for (unsigned i = 0; i < RAM_BLOCK_POWER_LEN; i++) {
        out[i] = (uint8_t)(i ? 0x40u + i : 1u);
    }
}
bool vendor_hook_e0_arm(void)
{
    g_arm_calls++;
    return g_arm_ok;
}

static void reset_fakes(void)
{
    memset(g_identity, 0xFF, sizeof g_identity);
    memset(g_boot_page, 0xFF, sizeof g_boot_page);
    memset(g_small_page, 0xFF, sizeof g_small_page);
    g_bank = NULL;
    g_image_crc = 0x1234;
    g_usb = true;
    g_arm_ok = true;
    g_arm_calls = 0;
    vendor_init();
}

static vendor_result_t req(const uint8_t *r, unsigned n, uint8_t reply[64])
{
    uint8_t buf[64] = {0};
    memcpy(buf, r, n);
    memset(reply, 0xEE, 64);
    return vendor_handle(buf, 64, reply);
}

static bool starts(const uint8_t *got, const uint8_t *want, unsigned n) { return memcmp(got, want, n) == 0; }

static bool zero(const uint8_t *p, unsigned from, unsigned to)
{
    for (unsigned i = from; i < to; i++) {
        if (p[i]) {
            return false;
        }
    }
    return true;
}

static void put_record(uint8_t *page, unsigned slot, const uint8_t rec5[5], uint8_t flag_at2)
{
    uint8_t *s = page + slot * JOURNAL_SLOT_SIZE;
    memset(s, 0, JOURNAL_SLOT_SIZE);
    memcpy(s, rec5, 5);
    s[2] = flag_at2;
    journal_seal(s);
}

/* ---- tests -------------------------------------------------------------------------------------------------- */

static void test_crc(void)
{
    CHECK(crc16_mcrf4xx((const uint8_t *)"123456789", 9) == 0x6F91, "CRC-16/MCRF4XX(123456789) = 0x6F91");
}

static void test_journal(void)
{
    uint8_t rec[32] = {0};
    rec[2] = 1;
    rec[30] = 3;
    CHECK(journal_checksum(rec) == 0xFB, "checksum byte 2 = 1, byte 30 = 3 -> 0xFB (got 0x%02X)", journal_checksum(rec));
    rec[31] = 0xFB;
    CHECK(journal_slot_valid(rec), "03 FB record valid");
    rec[31] = 0xFA;
    CHECK(!journal_slot_valid(rec), "byte 31 = 0xFA invalid");

    uint8_t page[JOURNAL_PAGE_SIZE];
    memset(page, 0xFF, sizeof page);
    bool erase;
    CHECK(journal_current(page) == -1, "blank page has no record");
    CHECK(journal_append_target(page, &erase) == 0 && erase, "blank page: erase, slot 0");

    uint8_t a[5] = {0xDA, 0xE7, 0, 0, 0};
    put_record(page, 0, a, 0);
    CHECK(journal_current(page) == 0, "one record in slot 0");
    CHECK(journal_append_target(page, &erase) == 1 && !erase, "append after slot 0 -> slot 1, no erase");
    put_record(page, 1, a, 2);
    page[2 * 32 + 5] = 0x00; /* slot 2 partly written (torn): not blank, not valid */
    CHECK(journal_current(page) == 1, "torn slot 2 skipped, current is slot 1");
    CHECK(journal_append_target(page, &erase) == 0 && erase, "next slot not blank -> erase, slot 0");

    memset(page, 0xFF, sizeof page);
    put_record(page, 63, a, 0);
    CHECK(journal_append_target(page, &erase) == 0 && erase, "slot 63 was last -> erase, slot 0");
}

static void test_boot_record(void)
{
    uint8_t page[JOURNAL_PAGE_SIZE], out[32];
    /* updater-handoff.md: E0 record when no record exists: 00 00 01 00 ... 00 03 FB */
    memset(page, 0xFF, sizeof page);
    boot_record_build_handoff(page, out);
    uint8_t want[32] = {0};
    want[2] = 1;
    want[30] = 0x03;
    want[31] = 0xFB;
    CHECK(memcmp(out, want, 32) == 0, "E0 record on a blank page = 00 00 01 00 .. 00 03 FB");

    /* Our unit's record (CRC 0xE7DA little-endian, flag 0): copy, set byte 2 = 1, keep the rest, re-seal. */
    uint8_t cur[5] = {0xDA, 0xE7, 0, 0, 0};
    put_record(page, 4, cur, 0);
    page[4 * 32 + 10] = 0x5A; /* an unknown byte the updater stored survives */
    journal_seal(page + 4 * 32);
    boot_record_build_handoff(page, out);
    CHECK(out[0] == 0xDA && out[1] == 0xE7, "bytes 0-1 (CRC) copied, never changed");
    CHECK(out[2] == 1, "flag byte 2 = 1");
    CHECK(out[10] == 0x5A && out[3] == 0 && out[4] == 0, "bytes 3-29 copied");
    CHECK(out[30] == 3 && out[31] == journal_checksum(out) && journal_slot_valid(out), "sealed 03 + checksum");
    bool erase;
    CHECK(journal_append_target(page, &erase) == 5 && !erase, "appended after the current record (slot 5)");
}

static void test_vendor(void)
{
    uint8_t r[64];

    reset_fakes();
    CHECK(req((const uint8_t[]){0x12, 0x34, 0x01}, 3, r) == VENDOR_IGNORE, "no AA AA -> no reply");

    /* 01 session */
    CHECK(req((const uint8_t[]){0xAA, 0xAA, 0x01, 0x00, 0x01, 0x00}, 6, r) == VENDOR_REPLY, "01 replies");
    CHECK(starts(r, (const uint8_t[]){0x55, 0x55, 0x01, 0x00, 0x00, 0x00}, 6) && zero(r, 6, 64), "01 reply");

    /* 02 with a blank identity page: C1HJ0000, then our version (A0.01 by default) */
    req((const uint8_t[]){0xAA, 0xAA, 0x02, 0x00, 0x00}, 5, r);
    const uint8_t want02[] = {0x55, 0x55, 0x02, 0x00, 0x00, 0x0C, 'C', '1', 'H', 'J', '0', '0', '0', '0',
                              (uint8_t)(RC1_TOPRE_VERSION >> 24), (uint8_t)(RC1_TOPRE_VERSION >> 16),
                              (uint8_t)(RC1_TOPRE_VERSION >> 8), (uint8_t)RC1_TOPRE_VERSION};
    CHECK(starts(r, want02, sizeof want02) && zero(r, 18, 64), "02 blank identity -> C1HJ0000 + version");
    CHECK(r[14] == 0x0A && r[15] == 0x00, "02 version prints A0.xy (byte 0 = 0x0A, not 0x0B)");

    /* 02 with an identity page holding a C1HJ model: its first 8 bytes */
    memcpy(g_identity, "C1HJ53\x13\x03", 8);
    req((const uint8_t[]){0xAA, 0xAA, 0x02, 0x00, 0x00}, 5, r);
    CHECK(memcmp(&r[6], "C1HJ53\x13\x03", 8) == 0, "02 model = identity bytes 0-7");
    /* A0.12's rule: only bytes 0-2 are checked ("C1H"); anything else reads C1HJ0000 */
    memcpy(g_identity, "R2XX5300", 8);
    req((const uint8_t[]){0xAA, 0xAA, 0x02, 0x00, 0x00}, 5, r);
    CHECK(memcmp(&r[6], "C1HJ0000", 8) == 0, "02 identity without C1H -> C1HJ0000");
    memcpy(g_identity, "C1HQ1234", 8);
    req((const uint8_t[]){0xAA, 0xAA, 0x02, 0x00, 0x00}, 5, r);
    CHECK(memcmp(&r[6], "C1HQ1234", 8) == 0, "02 C1HQ1234 kept as is (bytes 3-7 not checked)");
    memcpy(g_identity, "C1XJ0000", 8);
    req((const uint8_t[]){0xAA, 0xAA, 0x02, 0x00, 0x00}, 5, r);
    CHECK(memcmp(&r[6], "C1HJ0000", 8) == 0, "02 C1X... -> C1HJ0000");

    /* C1 identity blocks 0-3 (2 and 3 swapped against the page); the full map is in test_rom_vectors */
    reset_fakes();
    for (unsigned i = 0; i < 160; i++) {
        g_identity[i] = (uint8_t)i;
    }
    memcpy(g_identity, "C1HJ5313", 8);
    static const unsigned from[4] = {0, 32, 96, 64};
    for (uint8_t b = 0; b < 4; b++) {
        req((const uint8_t[]){0xAA, 0xAA, 0xC1, 0x00, 0x01, b}, 6, r);
        CHECK(starts(r, (const uint8_t[]){0x55, 0x55, 0xC1, 0x00, 0x00, 0x20}, 6), "C1 %u header", b);
        CHECK(memcmp(&r[6], g_identity + from[b], 32) == 0 && zero(r, 38, 64), "C1 %u = identity bytes", b);
    }
    /* C1 block 191: flag, 0, CRC big-endian: our unit's 55 55 C1 00 00 20 00 00 E7 DA then 28 zero bytes */
    put_record(g_boot_page, 0, (const uint8_t[]){0xDA, 0xE7, 0, 0, 0}, 0);
    req((const uint8_t[]){0xAA, 0xAA, 0xC1, 0x00, 0x01, 0xBF}, 6, r);
    CHECK(starts(r, (const uint8_t[]){0x55, 0x55, 0xC1, 0x00, 0x00, 0x20, 0x00, 0x00, 0xE7, 0xDA}, 10) &&
              zero(r, 10, 64),
          "C1 191 = 00 00 E7 DA + 28 zero");
    /* C1 191 with a zero CRC field: our image's CRC instead (CONNECT drops a device reading zero) */
    memset(g_boot_page, 0xFF, sizeof g_boot_page);
    req((const uint8_t[]){0xAA, 0xAA, 0xC1, 0x00, 0x01, 0xBF}, 6, r);
    CHECK(r[8] == 0x12 && r[9] == 0x34, "C1 191 blank record -> image CRC big-endian");
    /* C1 190: small journal bytes 0-4 */
    put_record(g_small_page, 3, (const uint8_t[]){1, 2, 3, 4, 5}, 3);
    req((const uint8_t[]){0xAA, 0xAA, 0xC1, 0x00, 0x01, 0xBE}, 6, r);
    CHECK(starts(&r[6], (const uint8_t[]){1, 2, 3, 4, 5}, 5) && zero(r, 11, 64), "C1 190 = small journal 0-4");
    /* With no valid settings bank the bank-derived blocks are zeros (our rule); 96-135, 178-189 and 192-255 always */
    const uint8_t zero_blocks[] = {4, 5, 6, 7, 46, 48, 64, 100, 135, 137, 178, 189, 192, 200, 255};
    for (unsigned i = 0; i < sizeof zero_blocks; i++) {
        req((const uint8_t[]){0xAA, 0xAA, 0xC1, 0x00, 0x01, zero_blocks[i]}, 6, r);
        CHECK(starts(r, (const uint8_t[]){0x55, 0x55, 0xC1, 0x00, 0x00, 0x20}, 6) && zero(r, 6, 64),
              "C1 %u = 32 zero bytes", zero_blocks[i]);
    }

    /* C3 157: model code 0x93 */
    req((const uint8_t[]){0xAA, 0xAA, 0xC3, 0x00, 0x01, 0x9D}, 6, r);
    CHECK(starts(r, (const uint8_t[]){0x55, 0x55, 0xC3, 0x00, 0x00, 0x01, 0x93}, 7) && zero(r, 7, 64), "C3 157");

    /* C3 0-127: the live key record from the calibration, 24 bytes (calibration.md "C3 live blocks") */
    const uint8_t live[] = {0, 5, 127};
    for (unsigned i = 0; i < sizeof live; i++) {
        req((const uint8_t[]){0xAA, 0xAA, 0xC3, 0x00, 0x01, live[i]}, 6, r);
        CHECK(starts(r, (const uint8_t[]){0x55, 0x55, 0xC3, 0x00, 0x00, 0x18}, 6) && g_live_n == live[i] &&
                  r[6] == 0xA0 && r[29] == 0xB7 && zero(r, 30, 64),
              "C3 %u = 24-byte live block", live[i]);
    }
    g_live_n = 999;
    req((const uint8_t[]){0xAA, 0xAA, 0xC3, 0x00, 0x01, 128}, 6, r);
    CHECK(g_live_n == 999, "C3 128 is not a key block");
    req((const uint8_t[]){0xAA, 0xAA, 0xC3, 0x00, 0x01, 200}, 6, r);
    CHECK(starts(r, (const uint8_t[]){0x55, 0x55, 0xC3, 0x00, 0x00, 0x10, 0x01, 0x41}, 8) && r[21] == 0x4F &&
              zero(r, 22, 64),
          "C3 200: power status, 16 bytes");
    req((const uint8_t[]){0xAA, 0xAA, 0xC3, 0x00, 0x01, 159}, 6, r);
    CHECK(starts(r, (const uint8_t[]){0x55, 0x55, 0xC3, 0x00, 0x00, 0x01, 0x43}, 7) && zero(r, 7, 64),
          "C3 159: battery level");

    /* Refusals: C2 (block 191 above all), C0, C4, C5, A commands, E1-E3, 77 */
    const uint8_t refused[] = {0xC0, 0xC2, 0xC4, 0xC5, 0xA0, 0xA1, 0xA7, 0xE1, 0xE2, 0xE3, 0x77, 0x00, 0xFF};
    for (unsigned i = 0; i < sizeof refused; i++) {
        uint8_t q[64] = {0xAA, 0xAA, refused[i], 0x00, 0x08, 0xBF, 1, 2, 3, 4, 5, 6, 7};
        CHECK(req(q, 64, r) == VENDOR_REPLY, "%02X replies", refused[i]);
        CHECK(starts(r, (const uint8_t[]){0x55, 0x55, refused[i], 0x01, 0x00, 0x00}, 6) && zero(r, 6, 64),
              "%02X refused: 55 55 %02X 01 00 00", refused[i], refused[i]);
    }
    CHECK(g_arm_calls == 0, "no refused command touched flash");

    /* E0: on battery refused, nothing written */
    reset_fakes();
    g_usb = false;
    CHECK(req((const uint8_t[]){0xAA, 0xAA, 0xE0, 0x00, 0x00}, 5, r) == VENDOR_REPLY && r[3] == 1 &&
              g_arm_calls == 0 && !vendor_handoff_armed(),
          "E0 on battery refused");
    /* E0: record did not verify -> refused, no hand-off */
    g_usb = true;
    g_arm_ok = false;
    CHECK(req((const uint8_t[]){0xAA, 0xAA, 0xE0, 0x00, 0x00}, 5, r) == VENDOR_REPLY && r[3] == 1 &&
              !vendor_handoff_armed(),
          "E0 failed write refused");
    /* E0 accepted: 55 55 E0 00 00 00, then hand-off */
    g_arm_ok = true;
    g_arm_calls = 0;
    CHECK(req((const uint8_t[]){0xAA, 0xAA, 0xE0, 0x00, 0x00}, 5, r) == VENDOR_REPLY_THEN_HANDOFF, "E0 -> hand-off");
    CHECK(starts(r, (const uint8_t[]){0x55, 0x55, 0xE0, 0x00, 0x00, 0x00}, 6) && zero(r, 6, 64), "E0 reply");
    CHECK(g_arm_calls == 1 && vendor_handoff_armed(), "E0 wrote once");
    /* A second E0 while counting down: answered, nothing written again */
    CHECK(req((const uint8_t[]){0xAA, 0xAA, 0xE0, 0x00, 0x00}, 5, r) == VENDOR_REPLY && r[3] == 0 &&
              g_arm_calls == 1,
          "second E0 writes nothing");

    /* Short request (fewer than 64 bytes) is zero-padded */
    reset_fakes();
    uint8_t shortq[3] = {0xAA, 0xAA, 0x01};
    memset(r, 0xEE, 64);
    CHECK(vendor_handle(shortq, 3, r) == VENDOR_REPLY && r[2] == 0x01 && r[3] == 0, "short 01 request");
}

static void test_led(void)
{
    CHECK(led_pattern(LED_WAIT_HOST, 0) == (LED_R | LED_B) && led_pattern(LED_WAIT_HOST, 250) == 0 &&
              led_pattern(LED_WAIT_HOST, 499) == 0 && led_pattern(LED_WAIT_HOST, 500) == (LED_R | LED_B),
          "waiting for host: magenta 250 ms on / 250 ms off");
    CHECK(led_pattern(LED_HANDOFF, 12345) == (LED_R | LED_G | LED_B), "hand-off: white");
    CHECK(led_pattern(LED_OFF, 0) == 0 && led_pattern(LED_OFF, 100) == 0 && led_pattern(LED_OFF, 2000) == 0 &&
              led_pattern(LED_OFF, 12345) == 0,
          "off (also configured and running: no heartbeat)");

    /* ansi.md 11.4 V39: cyan (0,255,255) groups N = 1, P = 2000, G = 0 from entry at t = 0 */
    const uint8_t CYAN = LED_G | LED_B;
    bool v39 = led_pattern(LED_ANSI, 0) == 0;
    for (uint32_t t = 1; t <= 6000u && v39; t++) {
        uint32_t ph = t % 2000u;
        v39 = led_pattern(LED_ANSI, t) == ((ph >= 1u && ph <= 999u) ? CYAN : 0u);
    }
    CHECK(v39 && led_pattern(LED_ANSI, 1) == CYAN && led_pattern(LED_ANSI, 999) == CYAN &&
              led_pattern(LED_ANSI, 1000) == 0 && led_pattern(LED_ANSI, 2000) == 0 && led_pattern(LED_ANSI, 2001) == CYAN,
          "V39: cyan t = 1-999, off t = 1000-2000, on from t = 2001");

    /* priority (indicators.md 5, ansi.md 8): hand-off > waiting for the host > nothing while suspended > ANSI > off */
    CHECK(led_choose(true, true, false, true) == LED_HANDOFF && led_choose(false, true, false, true) == LED_WAIT_HOST &&
              led_choose(false, false, true, true) == LED_SUSPENDED &&
              led_pattern(LED_SUSPENDED, 1) == 0 && led_choose(false, false, false, true) == LED_ANSI &&
              led_choose(false, false, false, false) == LED_OFF,
          "ANSI is the lowest pattern and not shown while suspended");

    led_ctl_t c;
    led_ctl_init(&c, LED_WAIT_HOST, 0);
    (void)led_ctl_update(&c, LED_OFF, 0, 100);
    CHECK(led_ctl_update(&c, LED_ANSI, 1, 5000) == 0 && led_ctl_update(&c, LED_ANSI, 1, 5001) == CYAN &&
              led_ctl_update(&c, LED_ANSI, 1, 6000) == 0 && led_ctl_update(&c, LED_ANSI, 1, 7001) == CYAN,
          "V39: the blink starts at entry");
    CHECK(led_ctl_update(&c, LED_OFF, 1, 7002) == 0 && c.state == LED_OFF, "V40: leave: fully off at once");
    (void)led_ctl_update(&c, LED_ANSI, 2, 8000);
    CHECK(led_ctl_update(&c, LED_ANSI, 2, 8500) == CYAN, "re-entered: on");
    CHECK(led_ctl_update(&c, LED_ANSI, 3, 8600) == 0 && led_ctl_update(&c, LED_ANSI, 3, 8601) == CYAN,
          "V23: a new entry within one pass restarts the blink");
    CHECK(led_ctl_update(&c, LED_OFF, 3, 9000) == 0 && c.state == LED_OFF, "V42: dark while suspended");
    CHECK(led_ctl_update(&c, LED_ANSI, 3, 20000) == 0 && led_ctl_update(&c, LED_ANSI, 3, 20001) == CYAN &&
              led_ctl_update(&c, LED_ANSI, 3, 21000) == 0,
          "V42: after resume the blink restarts from its start");
    CHECK(led_ctl_update(&c, LED_HANDOFF, 3, 21100) == (LED_R | LED_G | LED_B), "an event pattern replaces it");
    CHECK(led_ctl_update(&c, LED_ANSI, 3, 21200) == 0 && led_ctl_update(&c, LED_ANSI, 3, 21201) == CYAN,
          "and it is set again when that pattern ends");
}

/* ---- flash-layout.md "ROM block vectors" (emulated A0.12, all 192 blocks) ------------------------------------- */

static void seal_bank(uint8_t *bank, uint8_t seq)
{
    bank[TOPRE_BANK_SEQ] = seq;
    uint16_t crc = crc16_mcrf4xx(bank, TOPRE_BANK_CRC);
    bank[TOPRE_BANK_CRC] = (uint8_t)crc;
    bank[TOPRE_BANK_CRC + 1u] = (uint8_t)(crc >> 8);
}

/* The vector image: identity byte i = i with C1HJ53 13 03 over bytes 0-7; bank A byte x = (x & 0xFF) ^ (x >> 8),
 * seq 7; bank B a stand-in fresh bank with seq 3 (3 is not 7 + 1: A is loaded); small journal 01 02 03 05 06 in slot
 * 0; boot record DA E7 00 in slot 0. */
static void vector_image(void)
{
    reset_fakes();
    for (unsigned i = 0; i < 160; i++) {
        g_identity[i] = (uint8_t)i;
    }
    memcpy(g_identity, "C1HJ53\x13\x03", 8);
    for (unsigned x = 0; x < TOPRE_BANK_SEQ; x++) {
        g_bank_a[x] = (uint8_t)((x & 0xFFu) ^ (x >> 8));
    }
    seal_bank(g_bank_a, 7);
    memset(g_bank_b, 0, sizeof g_bank_b);
    seal_bank(g_bank_b, 3);
    g_bank = topre_pick_bank(g_bank_a, g_bank_b);
    put_record(g_small_page, 0, (const uint8_t[]){1, 2, 3, 5, 6}, 3);
    put_record(g_boot_page, 0, (const uint8_t[]){0xDA, 0xE7, 0, 0, 0}, 0);
}

/* C1 `block` through the vendor channel: the first n bytes are want[], the rest of the 32 zero. */
static bool c1_is(uint8_t block, const uint8_t *want, unsigned n)
{
    uint8_t r[64];
    req((const uint8_t[]){0xAA, 0xAA, 0xC1, 0x00, 0x01, block}, 6, r);
    if (!starts(r, (const uint8_t[]){0x55, 0x55, 0xC1, 0x00, 0x00, 0x20}, 6) || !zero(r, 38, 64)) {
        return false;
    }
    for (unsigned i = 0; i < 32; i++) {
        if (r[6 + i] != (i < n ? want[i] : 0u)) {
            printf("  C1 %u byte %u: got %02X want %02X\n", block, i, r[6 + i], i < n ? want[i] : 0u);
            return false;
        }
    }
    return true;
}

static void test_rom_vectors(void)
{
    uint8_t w[32];
    vector_image();
    CHECK(g_bank == g_bank_a, "vector image: A (seq 7) loaded over B (seq 3)");

    memcpy(w, "C1HJ53\x13\x03", 8);
    for (unsigned i = 8; i < 32; i++) {
        w[i] = (uint8_t)i;
    }
    CHECK(c1_is(0, w, 32), "vector block 0");
    static const uint8_t base123[4] = {0, 0x20, 0x60, 0x40};
    for (uint8_t b = 1; b <= 3; b++) {
        for (unsigned i = 0; i < 32; i++) {
            w[i] = (uint8_t)(base123[b] + i);
        }
        CHECK(c1_is(b, w, 32), "vector block %u", b);
    }
    for (unsigned p = 0; p < 16; p++) {
        w[2 * p] = (uint8_t)(0x05 + 8 * p);
        w[2 * p + 1] = 0;
    }
    CHECK(c1_is(4, w, 32), "vector block 4");
    for (unsigned p = 0; p < 16; p++) {
        w[2 * p] = (uint8_t)(8 * p);
        w[2 * p + 1] = (uint8_t)(8 * p + 1);
    }
    CHECK(c1_is(5, w, 32), "vector block 5");
    for (unsigned p = 0; p < 16; p++) {
        w[2 * p] = (uint8_t)(8 * p + 2);
        w[2 * p + 1] = (uint8_t)(8 * p + 3);
    }
    CHECK(c1_is(6, w, 32), "vector block 6");
    CHECK(c1_is(7, (const uint8_t[]){0x03}, 1), "vector block 7");
    CHECK(c1_is(8, (const uint8_t[]){0x08, 0x09, 0x0A, 0x0B, 0x0C, 0x0D, 0x0E, 0x0F, 0, 1, 2, 3, 4, 5, 6, 7}, 16),
          "vector block 8");
    CHECK(c1_is(9,
                (const uint8_t[]){0x29, 0x28, 0x2B, 0x2A, 0x2D, 0x2C, 0x2F, 0x2E, 0x21, 0x20, 0x23, 0x22, 0x25, 0x24, 0x27,
                                  0x26, 0x39, 0x38, 0x3B, 0x3A, 0x3D, 0x3C, 0x3F, 0x3E, 0x31, 0x30, 0x33, 0x32, 0x35, 0x34,
                                  0x37, 0x36},
                32),
          "vector block 9");
    for (unsigned i = 0; i < 32; i++) {
        w[i] = (uint8_t)(0x20 + i);
    }
    CHECK(c1_is(40, w, 32), "vector block 40");
    CHECK(c1_is(45,
                (const uint8_t[]){0x81, 0x80, 0x89, 0x88, 0x91, 0x90, 0x99, 0x98, 0xA1, 0xA0, 0xA9, 0xA8, 0xB1, 0xB0, 0xB9,
                                  0xB8, 0xC1, 0xC0, 0xC9, 0xC8, 0xD1, 0xD0, 0xD9, 0xD8, 0xE1, 0xE0, 0xE9, 0xE8, 0xF1, 0xF0,
                                  0xF9, 0xF8},
                32),
          "vector block 45");
    for (unsigned i = 0; i < 16; i += 4) {
        memcpy(&w[i], (const uint8_t[]){0xFB, 0xFF, 0xF3, 0xFF}, 4);
    }
    memset(&w[16], 0xCC, 16);
    CHECK(c1_is(46, w, 32), "vector block 46");
    for (unsigned i = 0; i < 16; i += 4) {
        memcpy(&w[i], (const uint8_t[]){0xF3, 0xFF, 0xFB, 0xFF}, 4);
    }
    CHECK(c1_is(47, w, 32), "vector block 47");
    memset(w, 0, sizeof w);
    w[0] = 0x01;
    memcpy(&w[16], (const uint8_t[]){0x2B, 0x23, 0x3B, 0x33}, 4);
    CHECK(c1_is(48, w, 20), "vector block 48");
    static const uint8_t single[5] = {0x02, 0xC0, 0xC1, 0xE0, 0x05};
    for (uint8_t b = 49; b <= 53; b++) {
        CHECK(c1_is(b, &single[b - 49], 1), "vector block %u", b);
    }
    CHECK(c1_is(54, (const uint8_t[]){0xE1, 0xE2, 0xE3}, 3), "vector block 54");
    CHECK(c1_is(55,
                (const uint8_t[]){0x80, 0x82, 0x84, 0x85, 0x86, 0x87, 0x88, 0x89, 0x8A, 0x8B, 0x8C, 0x8D, 0x8E, 0x8F},
                14),
          "vector block 55");
    for (unsigned j = 0; j < 16; j++) {
        w[2 * j] = (uint8_t)(0x28 + j);
        w[2 * j + 1] = (uint8_t)(0xA8 + j);
    }
    CHECK(c1_is(56, w, 32), "vector block 56");
    static const uint8_t v64[32] = {0x09, 0x08, 0x89, 0x88, 0x08, 0x09, 0x88, 0x89, 0x0B, 0x0A, 0x8B,
                                    0x8A, 0x0A, 0x0B, 0x8A, 0x8B, 0x0D, 0x0C, 0x8D, 0x8C, 0x0C, 0x0D,
                                    0x8C, 0x8D, 0x0F, 0x0E, 0x8F, 0x8E, 0x0E, 0x0F, 0x8E, 0x8F};
    CHECK(c1_is(64, v64, 32), "vector block 64");
    static const uint8_t v80[32] = {0x01, 0x00, 0x81, 0x80, 0x00, 0x01, 0x80, 0x81, 0x03, 0x02, 0x83,
                                    0x82, 0x02, 0x03, 0x82, 0x83, 0x05, 0x04, 0x85, 0x84, 0x04, 0x05,
                                    0x84, 0x85, 0x07, 0x06, 0x87, 0x86, 0x06, 0x07, 0x86, 0x87};
    CHECK(c1_is(80, v80, 32), "vector block 80");
    CHECK(c1_is(100, w, 0) && c1_is(180, w, 0), "vector blocks 100, 180: zeros");
    for (unsigned j = 0; j < 16; j++) {
        w[2 * j] = (uint8_t)((j < 8 ? 0x38 : 0x18) + j);
        w[2 * j + 1] = (uint8_t)((j < 8 ? 0xB8 : 0x98) + j);
    }
    CHECK(c1_is(138, w, 32), "vector block 138");
    static const uint8_t v177[32] = {0x5B, 0x5A, 0xDB, 0xDA, 0x5A, 0x5B, 0xDA, 0xDB, 0x59, 0x58, 0xD9,
                                     0xD8, 0x58, 0x59, 0xD8, 0xD9, 0x5F, 0x5E, 0xDF, 0xDE, 0x5E, 0x5F,
                                     0xDE, 0xDF, 0x5D, 0x5C, 0xDD, 0xDC, 0x5C, 0x5D, 0xDC, 0xDD};
    CHECK(c1_is(177, v177, 32), "vector block 177");
    CHECK(c1_is(190, (const uint8_t[]){1, 2, 3, 5, 6}, 5), "vector block 190 (byte 0 not above 4)");
    CHECK(c1_is(191, (const uint8_t[]){0x00, 0x00, 0xE7, 0xDA, 0x00, 0x00, 0x00, 0x00, 0x02}, 9), "vector block 191");
    uint8_t r[64];
    req((const uint8_t[]){0xAA, 0xAA, 0x02, 0x00, 0x00}, 5, r);
    CHECK(starts(&r[6], (const uint8_t[]){0x43, 0x31, 0x48, 0x4A, 0x35, 0x33, 0x13, 0x03}, 8), "vector 02 model");

    /* Every block 0-255 replies 32 bytes, status 0 */
    unsigned ok = 0;
    for (unsigned b = 0; b < 256; b++) {
        req((const uint8_t[]){0xAA, 0xAA, 0xC1, 0x00, 0x01, (uint8_t)b}, 6, r);
        ok += starts(r, (const uint8_t[]){0x55, 0x55, 0xC1, 0x00, 0x00, 0x20}, 6) && zero(r, 38, 64);
    }
    CHECK(ok == 256, "C1 0-255 all status 0, 32 bytes (%u)", ok);
    static const uint8_t zero_ranges[][2] = {{96, 135}, {178, 189}, {192, 255}};
    ok = 1;
    for (unsigned z = 0; z < 3; z++) {
        for (unsigned b = zero_ranges[z][0]; b <= zero_ranges[z][1]; b++) {
            ok &= c1_is((uint8_t)b, w, 0);
        }
    }
    CHECK(ok, "C1 96-135, 178-189, 192-255 zero with a full bank");

    /* Variants */
    vector_image();
    memcpy(g_identity, "XYZ12345", 8);
    memcpy(w, "C1HJ0000", 8);
    for (unsigned i = 8; i < 32; i++) {
        w[i] = (uint8_t)i;
    }
    CHECK(c1_is(0, w, 32), "variant XYZ12345: block 0 = C1HJ0000 + bytes 8-31 unchanged");
    req((const uint8_t[]){0xAA, 0xAA, 0x02, 0x00, 0x00}, 5, r);
    CHECK(memcmp(&r[6], "C1HJ0000", 8) == 0, "variant XYZ12345: 02 = C1HJ0000");
    for (unsigned i = 0; i < 32; i++) {
        w[i] = (uint8_t)(0x60 + i);
    }
    CHECK(c1_is(2, w, 32), "variant XYZ12345: block 2 unchanged");

    memset(g_identity, 0xFF, sizeof g_identity);
    memcpy(w, "C1HJ0000", 8);
    memset(&w[8], 0xFF, 24);
    CHECK(c1_is(0, w, 32), "variant blank identity: block 0 = C1HJ0000 + 24 x FF");
    memset(w, 0xFF, 32);
    CHECK(c1_is(1, w, 32) && c1_is(2, w, 32) && c1_is(3, w, 32), "variant blank identity: blocks 1-3 all FF");
    CHECK(c1_is(55, w, 14), "variant blank identity: block 55 = 14 x FF + 18 x 00");

    static const struct {
        uint8_t a, b;
        bool b_loaded;
    } seqs[] = {{5, 6, true}, {6, 5, false}, {5, 9, false}, {255, 0, false}, {7, 8, true}, {7, 3, false}};
    for (unsigned i = 0; i < sizeof seqs / sizeof seqs[0]; i++) {
        seal_bank(g_bank_a, seqs[i].a);
        seal_bank(g_bank_b, seqs[i].b);
        const uint8_t *got = topre_pick_bank(g_bank_a, g_bank_b);
        CHECK(got == (seqs[i].b_loaded ? g_bank_b : g_bank_a), "banks A seq %u, B seq %u -> %s", seqs[i].a, seqs[i].b,
              seqs[i].b_loaded ? "B" : "A");
    }
    seal_bank(g_bank_a, 9);
    seal_bank(g_bank_b, 1);
    g_bank_a[0x10] ^= 1u;
    CHECK(topre_pick_bank(g_bank_a, g_bank_b) == g_bank_b, "A's CRC broken, B valid -> B");
    g_bank_b[0x10] ^= 1u;
    CHECK(topre_pick_bank(g_bank_a, g_bank_b) == NULL, "both invalid -> no bank");
    g_bank_a[0x10] ^= 1u;
    CHECK(topre_pick_bank(g_bank_a, g_bank_b) == g_bank_a, "A valid, B invalid -> A");
    memset(g_bank_b, 0, sizeof g_bank_b);
    seal_bank(g_bank_b, 0);
    CHECK(topre_bank_valid(g_bank_b), "a zero bank with its CRC is valid (no magic, no range check)");

    vector_image();
    memset(g_small_page, 0xFF, sizeof g_small_page);
    CHECK(c1_is(190, (const uint8_t[]){4, 0, 0, 0, 0}, 5), "variant no small-journal record -> 04 00 00 00 00");
    put_record(g_small_page, 0, (const uint8_t[]){0xFF, 0xFF, 0xFF, 0xFF, 0xFF}, 0xFF);
    CHECK(c1_is(190, (const uint8_t[]){4, 0xFF, 0xFF, 0xFF, 0xFF}, 5), "variant record FF.. -> 04 FF FF FF FF");
    put_record(g_small_page, 1, (const uint8_t[]){0x04, 0x00, 0xFF, 0x02, 0x01}, 0xFF);
    CHECK(c1_is(190, (const uint8_t[]){4, 0, 0xFF, 2, 1}, 5), "variant record 04 00 FF 02 01 (our unit) as stored");
    memset(g_boot_page, 0xFF, sizeof g_boot_page);
    CHECK(c1_is(191, (const uint8_t[]){0x00, 0x00, 0x12, 0x34, 0x00, 0x00, 0x00, 0x00, 0x02}, 9),
          "variant no boot record -> our image CRC in bytes 2-3");
    put_record(g_boot_page, 0, (const uint8_t[]){0xDA, 0xE7, 0, 0, 0}, 1);
    CHECK(c1_is(191, (const uint8_t[]){0x01, 0x00, 0xE7, 0xDA, 0x00, 0x00, 0x00, 0x00, 0x02}, 9),
          "after E0 the update flag reads 1");
}

/* calibration.md "Stored parameters" and "Actuation point": the inputs A0.12 takes from flash */
static void test_topre_calibration(void)
{
    vector_image();
    /* identity byte 128 = 0x80: not 0x01, so the built-in defaults; the vector bank's active map 0x01 */
    topre_load_calibration(g_identity, g_bank);
    CHECK(calib_active_map() == 1u, "active map from bank byte 0x001 (got %u)", calib_active_map());

    /* Our unit's values: flag 1, P1-P7 = 30, 20, 20, 500, 1500, 1400, 1700; a bank with APC map 2 (APC3) whose
     * key-1 entry points at point 2 = 2.2 mm (as stock) and key 2 at point 0 = 0.8 mm */
    memset(g_identity, 0, sizeof g_identity);
    memcpy(&g_identity[128], (const uint8_t[]){0x01, 0x00, 30, 0, 20, 0, 20, 0, 0xF4, 0x01, 0xDC, 0x05, 0x78, 0x05,
                                                0xA4, 0x06},
           16);
    memset(g_bank_a, 0, sizeof g_bank_a);
    static const uint16_t depth[16] = {80, 150, 220, 300, 220, 220, 220, 220, 220, 220, 220, 220, 220, 220, 220, 220};
    for (unsigned p = 0; p < 16; p++) {
        g_bank_a[0x100 + 8 * p] = (uint8_t)depth[p];
        g_bank_a[0x101 + 8 * p] = (uint8_t)(depth[p] >> 8);
    }
    for (unsigned k = 0; k < 128; k++) {
        for (unsigned e = 0; e < 4; e++) {
            g_bank_a[0x2800 + 0x80 * k + 8 * e] = (uint8_t)e;
        }
    }
    g_bank_a[0x2800 + 0x80 * 1 + 8 * 2] = 0; /* key index 1, map 2 -> point 0 */
    g_bank_a[0x001] = 2;
    seal_bank(g_bank_a, 1);
    topre_load_calibration(g_identity, g_bank_a);
    CHECK(calib_active_map() == 2u, "active map 2");
    CHECK(calib_key(0)->rest == 1500u && calib_key(0)->span == 1400u, "P5/P6 from the identity page");
    CHECK(calib_threshold(0) == calib_depth_to_delta(220, 1400), "key 0: point 2 = 2.2 mm (%u)", calib_threshold(0));
    CHECK(calib_threshold(1) == calib_depth_to_delta(80, 1400), "key 1: point 0 = 0.8 mm (%u)", calib_threshold(1));

    /* Guards: point depth 0 and an out-of-range point index keep stock values; map byte 9 keeps map 2 */
    g_bank_a[0x100 + 8 * 2] = 0;
    g_bank_a[0x101 + 8 * 2] = 0;
    g_bank_a[0x2800 + 0x80 * 1 + 8 * 2] = 0x28;
    g_bank_a[0x001] = 9;
    seal_bank(g_bank_a, 1);
    topre_load_calibration(g_identity, g_bank_a);
    CHECK(calib_active_map() == 2u, "active map byte 9 -> map 2 kept");
    CHECK(calib_threshold(0) == calib_depth_to_delta(220, 1400), "depth 0 -> stock 2.2 mm");
    CHECK(calib_threshold(1) == calib_depth_to_delta(220, 1400), "point index 0x28 -> stock assignment");

    /* No bank: stock everything */
    topre_load_calibration(g_identity, NULL);
    CHECK(calib_active_map() == 2u && calib_threshold(5) == calib_depth_to_delta(220, 1400), "no bank -> stock");
    calib_init(&CALIB_DEFAULT_PARAMS);
}

int main(void)
{
    test_crc();
    test_journal();
    test_boot_record();
    test_vendor();
    test_rom_vectors();
    test_topre_calibration();
    test_led();
    printf("host core tests: %d passed, %d failed\n", s_pass, s_fail);
    return s_fail ? 1 : 0;
}
