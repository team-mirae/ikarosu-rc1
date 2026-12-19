/*
 * Host tests for the pure core modules (core/vendor.c, core/journal.c, core/crc16.c, core/led.c), against the test
 * vectors in docs/spec/vendor-protocol.md, flash-layout.md and updater-handoff.md. Built and run by
 * tests/run_tests.py with the host compiler.
 *
 * SPDX-License-Identifier: MIT
 */
#include <stdio.h>
#include <string.h>

#include "crc16.h"
#include "journal.h"
#include "led.h"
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
static uint8_t g_boot_page[JOURNAL_PAGE_SIZE];
static uint8_t g_small_page[JOURNAL_PAGE_SIZE];
static uint16_t g_image_crc = 0x1234;
static bool g_usb = true;
static bool g_arm_ok = true;
static int g_arm_calls;

const uint8_t *vendor_hook_identity(void) { return g_identity; }
const uint8_t *vendor_hook_boot_record_page(void) { return g_boot_page; }
const uint8_t *vendor_hook_small_journal_page(void) { return g_small_page; }
uint16_t vendor_hook_image_crc(void) { return g_image_crc; }
bool vendor_hook_usb_mode(void) { return g_usb; }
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
    /* A different model in the identity page is not reported (our rule) */
    memcpy(g_identity, "R2XX5300", 8);
    req((const uint8_t[]){0xAA, 0xAA, 0x02, 0x00, 0x00}, 5, r);
    CHECK(memcmp(&r[6], "C1HJ0000", 8) == 0, "02 identity without C1HJ -> C1HJ0000");

    /* C1 identity blocks 0-4 */
    reset_fakes();
    for (unsigned i = 0; i < 160; i++) {
        g_identity[i] = (uint8_t)i;
    }
    memcpy(g_identity, "C1HJ5313", 8);
    for (uint8_t b = 0; b < 5; b++) {
        req((const uint8_t[]){0xAA, 0xAA, 0xC1, 0x00, 0x01, b}, 6, r);
        CHECK(starts(r, (const uint8_t[]){0x55, 0x55, 0xC1, 0x00, 0x00, 0x20}, 6), "C1 %u header", b);
        CHECK(memcmp(&r[6], g_identity + b * 32, 32) == 0 && zero(r, 38, 64), "C1 %u = identity bytes", b);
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
    /* C1 192 (and 5-189, 192-255): 32 zero bytes */
    const uint8_t zero_blocks[] = {5, 6, 100, 189, 192, 200, 255};
    for (unsigned i = 0; i < sizeof zero_blocks; i++) {
        req((const uint8_t[]){0xAA, 0xAA, 0xC1, 0x00, 0x01, zero_blocks[i]}, 6, r);
        CHECK(starts(r, (const uint8_t[]){0x55, 0x55, 0xC1, 0x00, 0x00, 0x20}, 6) && zero(r, 6, 64),
              "C1 %u = 32 zero bytes", zero_blocks[i]);
    }

    /* C3 157: model code 0x93 */
    req((const uint8_t[]){0xAA, 0xAA, 0xC3, 0x00, 0x01, 0x9D}, 6, r);
    CHECK(starts(r, (const uint8_t[]){0x55, 0x55, 0xC3, 0x00, 0x00, 0x01, 0x93}, 7) && zero(r, 7, 64), "C3 157");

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
    CHECK(led_pattern(LED_RUNNING, 0) == LED_G && led_pattern(LED_RUNNING, 99) == LED_G &&
              led_pattern(LED_RUNNING, 100) == 0 && led_pattern(LED_RUNNING, 200) == LED_B &&
              led_pattern(LED_RUNNING, 300) == 0 && led_pattern(LED_RUNNING, 999) == 0 &&
              led_pattern(LED_RUNNING, 1000) == LED_G,
          "running: green 100 ms, blue 100 ms, every second");
    CHECK(led_pattern(LED_HANDOFF, 12345) == (LED_R | LED_G | LED_B), "hand-off: white");
    CHECK(led_pattern(LED_OFF, 0) == 0, "off");
}

int main(void)
{
    test_crc();
    test_journal();
    test_boot_record();
    test_vendor();
    test_led();
    printf("host core tests: %d passed, %d failed\n", s_pass, s_fail);
    return s_fail ? 1 : 0;
}
