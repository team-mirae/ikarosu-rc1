/*
 * Host tests for Bluetooth (docs/spec/bluetooth.md, feature 5's second slice): core/bt_radio.c and the radio side of
 * core/report.c against a model of the module, with real key edges through the key engine. The model checks the
 * transaction rules (READY before CS, the gap, a read's second CS assertion) and records every frame as hex.
 *
 * Build and run by tests/run_tests.py.
 *
 * SPDX-License-Identifier: MIT
 */
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#include "bt_io.h"
#include "bt_radio.h"
#include "keymap.h"
#include "keys.h"
#include "led.h"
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

/* ---- the module ------------------------------------------------------------------------------------------------ */

static struct {
    uint64_t ticks; /* the firmware sees the low 32 bits */
    bool power, reset, started;
    uint32_t power_ms, reset_ms, reset_len, first_cmd_ms;
    unsigned power_ups, resets, probes;
    bool dead;         /* READY never rises */
    bool spi_broken;   /* transfers do not finish */
    uint8_t version;
    uint8_t bonded[4];
    uint8_t status;    /* waiting status byte; ATTENTION is low while it is not 0 */
    bool attention_stuck;
    uint8_t owes;      /* command of a read whose reply was not clocked out yet */
    uint64_t busy_until, last_end;
    bool any;
    unsigned violations;
    char log[4096];
} m;
static uint32_t s_now;

uint32_t bt_io_ticks(void) { return (uint32_t)(m.ticks += 40u); }
void bt_io_start(void) { m.started = true; }
void bt_io_power(bool on)
{
    if (on && !m.power) {
        m.power_ups++;
    }
    m.power = on;
    m.power_ms = s_now;
}
void bt_io_reset(bool high)
{
    if (high && !m.reset) {
        m.resets++;
        m.reset_ms = s_now;
    } else if (!high && m.reset) {
        m.reset_len = s_now - m.reset_ms;
        m.owes = 0;
    }
    m.reset = high;
}
bool bt_io_ready(void) { return !m.dead && m.power && m.ticks >= m.busy_until; }
bool bt_io_attention(void) { return m.power && (m.status || m.attention_stuck); }

bool bt_io_transfer(const uint8_t *tx, uint8_t *rx, unsigned n)
{
    /* 5.1, 5.2: READY high, at least 100 us (A0.12's shortest wait is 50) after the last CS */
    if (!bt_io_ready() || !m.started || !m.power || (m.any && m.ticks - m.last_end < 4000u)) {
        m.violations++;
    }
    if (m.spi_broken) {
        return false;
    }
    char *p = m.log + strlen(m.log);
    size_t left = sizeof m.log - strlen(m.log);
    if (m.owes) {
        for (unsigned i = 0; i < n; i++) {
            m.violations += tx[i] != 0xFFu;
        }
        m.violations += n != (m.owes == 0x04u ? 2u : 1u);
        memset(rx, 0, n);
        if (m.owes == 0x02u) {
            rx[0] = m.version;
        } else if (m.owes == 0x04u) {
            rx[0] = m.status;
            m.status = 0;
        } else {
            rx[0] = m.bonded[m.owes - 6u];
        }
        m.owes = 0;
    } else {
        for (unsigned i = 0; i < n && left > 4u; i++, p += 2, left -= 2) {
            snprintf(p, left, "%02x", tx[i]);
        }
        snprintf(p, left, " ");
        if (tx[0] == 0xB3u && tx[1] == 0x99u) {
            memset(m.bonded, 0, sizeof m.bonded);
        }
        if (tx[0] < 0xB0u) {
            m.violations += n != 1u;
            m.owes = tx[0];
        }
        if (tx[0] == 0x02u) {
            m.probes++;
            if (!m.first_cmd_ms) {
                m.first_cmd_ms = s_now;
            }
        }
    }
    m.ticks += 2048u * n;
    m.last_end = m.ticks;
    m.any = true;
    m.busy_until = m.ticks + 12000u; /* READY low for 150 us */
    return true;
}

/* ---- helpers ------------------------------------------------------------------------------------------------------ */

static void run(uint32_t ms) /* the main loop wakes about every 125 us */
{
    while (ms--) {
        s_now++;
        for (unsigned i = 0; i < 8u; i++) {
            m.ticks += 10000u;
            radio_task(s_now);
        }
    }
}

static void press(uint16_t code)
{
    radio_function(code, s_now);
}

static bool frames(const char *want) /* since the last call */
{
    bool ok = strcmp(m.log, want) == 0;
    if (!ok) {
        printf("  got  \"%s\"\n  want \"%s\"\n", m.log, want);
    }
    m.log[0] = 0;
    return ok;
}

static void start(const uint8_t *name)
{
    memset(&m, 0, sizeof m);
    m.ticks = 0xFFF00000u; /* the counter wraps */
    m.version = 0x12;
    s_now = 1000;
    (void)keymap_reset_defaults();
    keys_init();
    report_init(true);
    report_set_link(true);
    radio_init(name);
}

static const uint8_t NAME[32] = "RC1";
static char s_id[80];
static const char *identity(const char *name)
{
    char *p = s_id;
    p += sprintf(p, "b0");
    for (unsigned i = 0; i < 32u; i++) {
        p += sprintf(p, "%02x", i < strlen(name) ? (unsigned char)name[i] : 0u);
    }
    sprintf(p, "0853031a ");
    return s_id;
}

static bool frames_up(const char *name, const char *rest) /* the frames of a bring-up, then rest */
{
    char want[256];
    snprintf(want, sizeof want, "02 %s%s", identity(name), rest);
    return frames(want);
}

/* Connected on slot n (bonded), log empty. */
static void connected(uint8_t n)
{
    start(NAME);
    m.bonded[n] = 1;
    press((uint16_t)(KC_BT_1 + n));
    run(800);
    m.status = 0x08;
    run(20);
    m.log[0] = 0;
}

static unsigned usb_drain(uint8_t last_kb[REPORT_MAX_LEN]) /* number of reports; the last NKRO keyboard report */
{
    uint8_t itf, buf[REPORT_MAX_LEN];
    uint16_t len;
    unsigned n = 0;
    while (report_peek(&itf, buf, &len)) {
        if (itf == REPORT_ITF_NKRO && len == REPORT_NKRO_LEN) {
            memcpy(last_kb, buf, len);
        }
        report_pop();
        n++;
    }
    return n;
}

/* ---- tests -------------------------------------------------------------------------------------------------------- */

static void test_bring_up(void)
{
    start(NAME);
    run(5000);
    CHECK(!m.started && !m.power && frames(""), "nothing happens before the first Bluetooth key");
    CHECK(!radio_is_output() && radio_slot() == RADIO_SLOT_USB && radio_led() == LED_OFF, "starts on USB");

    uint32_t t0 = s_now;
    press(KC_BT_1);
    CHECK(radio_is_output() && radio_led() == LED_BT_CONNECT_1 && radio_slot() == RADIO_SLOT_NONE, "Bluetooth at once");
    run(1000);
    CHECK(m.reset_ms - t0 >= 350 && m.reset_len >= 10 && m.reset_len <= 12 && m.first_cmd_ms - t0 >= 710 &&
              m.first_cmd_ms - t0 < 720,
          "6: 350 ms, reset 10 ms, 350 ms (%u %u %u)", (unsigned)(m.reset_ms - t0), (unsigned)m.reset_len,
          (unsigned)(m.first_cmd_ms - t0));
    CHECK(frames_up("RC1", "06 b100 "), "02, B0 with RC1 and 0853:031A, 06, then B1 00 (slot 1 empty)");
    CHECK(radio_led() == LED_BT_WAIT_1 && m.resets == 1 && m.violations == 0, "waiting to pair on slot 1");

    start(NULL);
    press(KC_BT_1);
    run(1000);
    CHECK(frames_up("REALFORCE", "06 b100 "), "9: no name stored: REALFORCE");
    uint8_t blank[32];
    memset(blank, 0xFF, sizeof blank);
    start(blank);
    press(KC_BT_1);
    run(1000);
    CHECK(frames_up("REALFORCE", "06 b100 "), "an unreadable name: REALFORCE");

    /* no module */
    static const uint8_t NONE[2] = {0x00, 0xFF};
    for (unsigned i = 0; i < 2; i++) {
        start(NAME);
        m.version = NONE[i];
        press(KC_BT_1);
        run(4000);
        CHECK(m.probes == 3 && m.resets == 3 && frames("02 02 02 "), "version %02X: three tries, no B0", NONE[i]);
        CHECK(!radio_is_output() && !m.power && radio_failures() == 1 && radio_led() == LED_OFF, "then back to USB");
    }
    m.version = 0x12;
    m.bonded[0] = 1;
    press(KC_BT_1);
    run(1000);
    CHECK(frames_up("RC1", "06 b200 "), "the next press tries again");

    start(NAME);
    m.dead = true;
    press(KC_BT_1);
    run(6000);
    CHECK(m.resets == 3 && !radio_is_output() && !m.power && frames(""), "READY never high: three tries, then USB");

    start(NAME);
    press(KC_BT_1);
    run(300);
    press(KC_USB);
    CHECK(!radio_is_output(), "USB during the bring-up: at once");
    run(1000);
    CHECK(frames_up("RC1", "b401 ") && !radio_is_output(), "and the module is told to idle");
}

static void test_links(void)
{
    connected(0);
    CHECK(radio_slot() == 0 && radio_led() == LED_OFF && radio_connections() == 1, "connected on slot 1, LED off");
    press(KC_BT_1);
    run(10);
    CHECK(frames("") && radio_slot() == 0, "its own key again: nothing");

    /* 9: status 02 -> B2 00 */
    run(100000);
    m.status = 0x02;
    run(5);
    CHECK(frames("04 b200 ") && radio_slot() == RADIO_SLOT_NONE && radio_led() == LED_BT_CONNECT_1, "lost: reconnect");
    run(59000);
    CHECK(radio_is_output() && frames(""), "60 s from the loss, not from the first connection");
    m.status = 0x08;
    run(5);
    CHECK(radio_slot() == 0 && radio_connections() == 2, "back");
    m.log[0] = 0;
    m.status = 0x0A;
    run(5);
    CHECK(radio_slot() == 0 && radio_connections() == 3, "lost and back in one status");
    m.log[0] = 0;
    m.status = 0xF5;
    run(5);
    CHECK(frames("04 ") && radio_slot() == 0, "5.4: other bits are ignored");

    /* to a bonded slot 3; the old link's events do not count before B2 02 is out */
    m.bonded[2] = 1;
    press((uint16_t)(KC_BT_1 + 2));
    m.status = 0x08;
    run(1);
    CHECK(radio_slot() == RADIO_SLOT_NONE, "a stale 'connected' is ignored");
    run(10);
    CHECK(frames("04 08 b202 ") && radio_led() == LED_BT_CONNECT_1 + 2, "slot 3: 08, B2 02");
    m.status = 0x02;
    run(3);
    CHECK(frames("04 ") && radio_led() == LED_BT_CONNECT_1 + 2, "the old link's end is not ours");
    m.status = 0x08;
    run(5);
    CHECK(radio_slot() == 2, "connected on slot 3");
    m.log[0] = 0;

    /* the bonded reply decides: only 0 pairs */
    m.bonded[1] = 0xFF;
    press((uint16_t)(KC_BT_1 + 1));
    run(10);
    CHECK(frames("07 b201 "), "an unclear reply never overwrites a bond");
    run(60000);
    CHECK(!radio_is_output() && frames("b401 "), "60 s without a host: B4 01, back to USB");

    /* pairing mode */
    press(KC_BT_PAIR);
    CHECK(radio_led() == LED_BT_PAIRING, "pairing mode");
    run(5);
    press((uint16_t)(KC_BT_1 + 3));
    run(5);
    CHECK(frames("b401 b103 ") && radio_led() == LED_BT_WAIT_1 + 3, "Fn + P, Fn + 4: B4 01, B1 03");
    m.status = 0x08;
    run(5);
    CHECK(radio_slot() == 3 && frames("04 c00000000000000000 c10000000000 "), "paired; the state goes out first");
    press(KC_BT_PAIR);
    run(5);
    press(KC_BT_CANCEL);
    run(5);
    CHECK(frames("b401 b203 ") && radio_led() == LED_BT_CONNECT_1 + 3, "cancel: back to the last slot");
    m.status = 0x08;
    run(5);
    m.log[0] = 0;
    press(KC_BT_CANCEL);
    press(KC_BT_CLEAR);
    run(5);
    CHECK(frames("") && radio_slot() == 3, "cancel and clear do nothing while connected");
    press(KC_USB);
    run(5);
    CHECK(frames("b401 ") && radio_slot() == RADIO_SLOT_USB, "USB");
    press(KC_BT_CLEAR);
    press(KC_BT_CANCEL);
    press(KC_USB);
    run(5);
    CHECK(frames(""), "clear, cancel and USB do nothing on USB");
    press(KC_BT_PAIR);
    run(179990);
    CHECK(radio_is_output(), "pairing mode lasts 180 s");
    run(20);
    CHECK(!radio_is_output() && frames("b401 b401 "), "then USB");

    /* delete all pairings, even with another key right after it */
    press(KC_BT_PAIR);
    run(5);
    press(KC_BT_CLEAR);
    press(KC_BT_1);
    run(10);
    CHECK(frames("b401 b399 06 b100 "), "clear: B3 99 is never dropped");
    CHECK(m.violations == 0, "transaction rules (%u)", m.violations);
}

static void test_trouble(void)
{
    connected(0);
    m.dead = true;
    keys_edge(30, true);
    run(1100);
    CHECK(!radio_is_output() && !m.power && radio_failures() == 1, "READY stuck low for 1 s: USB");

    connected(0);
    m.spi_broken = true;
    keys_edge(30, true);
    run(5);
    CHECK(!radio_is_output() && radio_failures() == 1, "SPI does not finish: USB");

    connected(0);
    m.attention_stuck = true;
    run(3);
    m.log[0] = 0;
    keys_edge(30, true);
    run(3);
    CHECK(strstr(m.log, "c00000040000000000 ") && radio_slot() == 0, "ATTENTION stuck: reports still go out");

    connected(0);
    run(1);
    radio_shutdown();
    CHECK(frames("b401 "), "shutdown: B4 01");
    connected(0);
    m.status = 0x08;
    for (unsigned i = 0; i < 20 && !m.owes; i++) {
        s_now++;
        m.ticks += 20000u;
        radio_task(s_now);
    }
    CHECK(m.owes == 0x04, "a status read is half done");
    radio_shutdown();
    CHECK(frames("04 b401 ") && m.violations == 0, "shutdown finishes it first");
    connected(0);
    m.dead = true;
    uint64_t t = m.ticks;
    radio_shutdown();
    CHECK(frames("") && m.ticks - t < 21u * BT_IO_TICKS_PER_MS, "shutdown waits 20 ms at most");
    start(NAME);
    radio_shutdown();
    CHECK(frames("") && !m.started, "shutdown with the module off: nothing");
}

static void test_reports(void)
{
    uint8_t kb[REPORT_MAX_LEN];
    start(NAME);
    m.bonded[0] = 1;
    (void)usb_drain(kb);
    keys_edge(30, true); /* A held on USB */
    (void)usb_drain(kb);
    CHECK(kb[2] == 0x10, "A on USB");
    press(KC_BT_1);
    unsigned n = usb_drain(kb);
    CHECK(n && kb[2] == 0, "to Bluetooth: A released on USB");
    keys_edge(31, true);
    keys_edge(31, false);
    CHECK(usb_drain(kb) == 0, "while connecting, USB gets nothing");
    uint8_t get[REPORT_MAX_LEN];
    CHECK(report_get(REPORT_ITF_NKRO, 1, get, sizeof get) == 31 && get[2] == 0, "GET_REPORT: nothing held");
    report_set_link(false);
    report_set_link(true);
    (void)usb_drain(kb);
    CHECK(kb[2] == 0, "a USB resync shows nothing held");
    run(800);
    m.log[0] = 0;
    m.status = 0x08;
    run(10);
    CHECK(frames("04 c00000040000000000 c10000000000 "), "connected: the held A first");
    keys_edge(30, false);
    run(3);
    CHECK(frames("c00000000000000000 "), "9: all keys up");
    keys_edge(43, true);
    keys_edge(30, true);
    run(5);
    CHECK(frames("c00200000000000000 c00200040000000000 "), "9: Left Shift + A");
    keys_edge(30, false);
    keys_edge(43, false);
    run(5);
    m.log[0] = 0;
    keys_edge(57, true);
    keys_edge(118, true);
    keys_edge(118, false);
    keys_edge(116, true);
    keys_edge(116, false);
    keys_edge(57, false);
    run(8);
    CHECK(frames("c10002000000 c10000000000 c18000000000 c10000000000 "), "9: Volume Up, Mute");

    /* seven keys: 6KRO, oldest evicted (keys.md 7) */
    for (uint8_t k = 30; k < 37; k++) {
        keys_edge(k, true);
    }
    run(10);
    CHECK(strstr(m.log, "c000001607090a0b0d ") != NULL, "6KRO");
    for (uint8_t k = 30; k < 37; k++) {
        keys_edge(k, false);
    }
    run(10);
    m.log[0] = 0;

    /* one frame per ms, in order, and a burst longer than the queue still ends in the right state */
    keys_edge(30, true);
    keys_edge(31, true);
    keys_edge(32, true);
    run(1);
    CHECK(strlen(m.log) == 19, "one frame per ms");
    run(5);
    m.log[0] = 0;
    for (unsigned i = 0; i < 40; i++) {
        keys_edge(33, true);
        keys_edge(33, false);
    }
    keys_edge(30, false);
    keys_edge(31, false);
    run(40);
    size_t l = strlen(m.log);
    CHECK(l > 19 && strstr(m.log + l - 60, "c00000070000000000 ") != NULL, "overflow: D still held at the end");
    keys_edge(32, false);
    run(20);
    m.log[0] = 0;
    CHECK(usb_drain(kb) == 0, "nothing of this reached USB");

    /* battery (5.6) */
    radio_battery(57);
    run(3);
    radio_battery(57);
    radio_battery(0);
    run(3);
    CHECK(frames("c339 "), "57 %%: C3 39, once");
    m.status = 0x02;
    run(5);
    m.status = 0x08;
    run(5);
    m.log[0] = 0;
    radio_battery(57);
    run(3);
    CHECK(frames("c339 "), "again after a new link");

    keys_edge(30, true);
    press(KC_USB);
    (void)usb_drain(kb);
    CHECK(kb[2] == 0x10, "back to USB: what is held now");
    radio_battery(50);
    run(5);
    CHECK(strstr(m.log, "c3") == NULL, "no battery level without a link");
    CHECK(m.violations == 0, "transaction rules (%u)", m.violations);
}

/* The host shows a code to type on the keyboard: C0 frames while waiting, after B1, with no state sent first. */
static void test_pairing_code(void)
{
    uint8_t kb[REPORT_MAX_LEN];
    start(NAME);
    (void)usb_drain(kb);
    press(KC_BT_1);
    run(800);
    CHECK(frames_up("RC1", "06 b100 "), "waiting to pair: no C0 or C1 by itself");
    run(50000);
    keys_edge(1, true);
    keys_edge(1, false);
    keys_edge(10, true);
    keys_edge(10, false);
    keys_edge(42, true);
    keys_edge(42, false);
    run(10);
    CHECK(frames("c000001e0000000000 c00000000000000000 c00000270000000000 c00000000000000000 "
                 "c00000280000000000 c00000000000000000 "),
          "1, 0, Enter reach the module");
    run(59000);
    CHECK(radio_led() == LED_BT_WAIT_1, "typing restarts the 60 s");
    m.status = 0x08;
    run(5);
    CHECK(radio_slot() == 0 && frames("04 c00000000000000000 c10000000000 "), "connected: the state goes out");
    m.status = 0x02;
    run(5);
    m.log[0] = 0;
    keys_edge(30, true);
    keys_edge(30, false);
    run(5);
    CHECK(frames("c00000040000000000 c00000000000000000 "), "reconnecting: likewise (a host that forgot us asks too)");
    run(60000);
    CHECK(!radio_is_output(), "but typing does not extend a reconnect");
    m.log[0] = 0;

    /* never while the slot's state is still being asked for, nor in pairing mode */
    press(KC_BT_PAIR);
    keys_edge(30, true);
    keys_edge(30, false);
    run(5);
    CHECK(frames("b401 "), "pairing mode, no slot yet: no keys");
    CHECK(usb_drain(kb) == 0 || kb[2] == 0, "nothing of this reached USB");
    CHECK(m.violations == 0, "transaction rules (%u)", m.violations);
}

/* 0.7.0: no USB to go back to */
static void test_on_battery(void)
{
    /* a start with a remembered slot */
    start(NAME);
    m.bonded[2] = 1;
    radio_set_usb_power(false);
    radio_set_last_slot(2);
    radio_reconnect(s_now);
    run(800);
    CHECK(frames_up("RC1", "b202 ") && radio_led() == LED_BT_CONNECT_1 + 2, "B2 02 at once");
    m.status = 0x08;
    run(5);
    CHECK(radio_slot() == 2 && radio_last_slot() == 2 && !radio_is_idle(), "connected");
    CHECK(radio_quiet(), "nothing to do: may sleep");
    m.log[0] = 0;
    keys_edge(30, true);
    CHECK(!radio_quiet(), "a report waits: not quiet");
    run(3);
    keys_edge(30, false);
    run(3);
    m.status = 0x01;
    CHECK(!radio_quiet(), "ATTENTION: not quiet");
    run(3);
    CHECK(radio_quiet(), "quiet again");
    m.log[0] = 0;
    press(KC_USB);
    run(5);
    CHECK(frames("") && radio_slot() == 2, "Fn + 5 does nothing without USB power");

    /* the host is gone for 60 s */
    m.status = 0x02;
    run(5);
    CHECK(!radio_is_idle(), "reconnecting");
    run(60000);
    CHECK(radio_is_idle() && radio_is_output(), "then idle");
    CHECK(frames("04 b202 b401 ") && radio_led() == LED_OFF && radio_slot() == RADIO_SLOT_NONE && radio_quiet(),
          "B4 01, LED off");
    radio_reconnect(s_now);
    run(5);
    CHECK(frames("b202 "), "a key: slot 3 again");
    press(KC_BT_CANCEL);
    run(5);
    CHECK(radio_led() == LED_BT_CONNECT_1 + 2, "cancel: the last slot");
    m.log[0] = 0;
    m.dead = true;
    keys_edge(30, true);
    keys_edge(30, false);
    run(1100);
    CHECK(radio_is_idle() && !m.power, "a dead module: idle, off");
    m.dead = false;
    radio_reconnect(s_now);
    run(800);
    CHECK(frames_up("RC1", "b202 "), "a key starts it again");

    /* delete all pairings */
    press(KC_BT_PAIR);
    run(5);
    press(KC_BT_CLEAR);
    run(5);
    CHECK(frames("b401 b399 b401 ") && radio_is_idle() && radio_last_slot() == RADIO_SLOT_NONE,
          "B3 99, no slot known any more");

    /* no slot known: slot 1 is asked first, so a pairing we forgot about is not replaced */
    for (unsigned bonded = 0; bonded < 2; bonded++) {
        start(NAME);
        m.bonded[0] = (uint8_t)bonded;
        radio_set_usb_power(false);
        radio_set_last_slot(0xFF);
        radio_reconnect(s_now);
        run(800);
        CHECK(frames_up("RC1", bonded ? "06 b200 " : "06 b100 "), "nothing remembered, slot 1 %s",
              bonded ? "bonded" : "empty");
    }

    /* unplugged and plugged in while connected */
    connected(1);
    radio_set_usb_power(false);
    run(1000);
    CHECK(radio_slot() == 1 && frames(""), "unplugged: the link does not notice");
    start(NAME);
    radio_set_last_slot(1);
    radio_reconnect(s_now);
    CHECK(radio_is_output(), "plugged in, resumed on USB power");
    run(60000);
    CHECK(!radio_is_output(), "no host: USB, as always with USB power");
    CHECK(m.violations == 0, "transaction rules (%u)", m.violations);
}

static void test_keys(void)
{
    static const struct {
        uint8_t key;
        uint16_t code;
    } K[] = {{1, 0x7E02}, {2, 0x7E03}, {3, 0x7E04}, {4, 0x7E05}, {5, 0x7E01},  {10, 0x7E01},
             {25, 0x7E06}, {109, 0x7E07}, {75, 0x7E08}, {119, 0x7E09}};
    start(NAME);
    uint8_t kb[REPORT_MAX_LEN];
    (void)usb_drain(kb);
    for (unsigned i = 0; i < sizeof K / sizeof K[0]; i++) {
        keys_edge(57, true);
        keys_edge(K[i].key, true);
        CHECK(keys_take_output_key() == K[i].code && keys_take_output_key() == 0, "Fn + key %u = %04X", K[i].key,
              K[i].code);
        keys_edge(K[i].key, false);
        keys_edge(57, false);
        CHECK(keys_take_output_key() == 0, "nothing on release");
    }
    CHECK(usb_drain(kb) == 0, "no report from any of them");
}

static void test_led(void)
{
    bool ok = true;
    for (uint32_t t = 0; t < 6000; t++) { /* indicators.md 7 */
        uint32_t a = t % 2500u, b = t % 1100u;
        ok &= led_pattern(LED_BT_WAIT_1, t) == (a >= 1 && a < 500 ? LED_B : 0);
        ok &= led_pattern(LED_BT_CONNECT_4, t) == (b >= 1 && b < 800 && b % 200 < 100 ? LED_B : 0);
        ok &= led_pattern(LED_BT_PAIRING, t) == (t % 3000 < 1500 ? LED_B : 0);
    }
    CHECK(ok, "waiting on slot 1, connecting to slot 4, pairing mode");
    CHECK(led_choose_radio(true, LED_BT_PAIRING, true) == LED_HANDOFF &&
              led_choose_radio(false, LED_BT_PAIRING, true) == LED_BT_PAIRING &&
              led_choose_radio(false, LED_OFF, true) == LED_ANSI && led_choose_radio(false, LED_OFF, false) == LED_OFF,
          "priority");
    led_ctl_t c;
    led_ctl_init(&c, LED_OFF, 0);
    led_ctl_slot(&c, 1, 0);
    ok = true;
    for (uint32_t t = 0; t < 1500; t++) {
        ok &= led_ctl_update(&c, LED_OFF, 0, t) == (t < 1000 && t % 500 < 250 ? LED_B : 0);
        ok &= led_ctl_active(&c) == (t < 1000);
    }
    CHECK(ok, "slot check, slot 2: two blue blinks of 250/250");
    led_ctl_slot(&c, 4, 2000);
    CHECK(led_ctl_update(&c, LED_OFF, 0, 4199) == LED_G && led_ctl_update(&c, LED_OFF, 0, 4200) == 0, "USB: 2200 ms");
    led_ctl_usb(&c, 2300);
    ok = true;
    for (uint32_t t = 2300; t < 4400; t++) {
        ok &= led_ctl_update(&c, LED_OFF, 0, t) == (t < 3300 && (t - 2300) % 500 < 250 ? LED_G : 0);
    }
    CHECK(ok, "switched to USB: two green blinks of 250/250");
    led_ctl_usb(&c, 4400);
    CHECK(led_ctl_update(&c, LED_HANDOFF, 0, 4401) == (LED_R | LED_G | LED_B) && led_ctl_update(&c, LED_OFF, 0, 4402) == 0,
          "not over a hand-off");
    led_ctl_power_on(&c, 4500);
    CHECK(led_ctl_update(&c, LED_OFF, 0, 4999) == LED_G && led_ctl_update(&c, LED_OFF, 0, 5000) == 0, "power on: 500 ms");
    led_ctl_slot(&c, 0xFF, 5000);
    CHECK(led_ctl_update(&c, LED_OFF, 0, 5001) == 0 && !led_ctl_active(&c), "not connected: nothing");
    led_ctl_flash(&c, LED_G, 6000);
    (void)led_ctl_update(&c, LED_BT_WAIT_1, 0, 6000);
    CHECK(led_ctl_update(&c, LED_BT_WAIT_1, 0, 6999) == LED_G && led_ctl_update(&c, LED_BT_WAIT_1, 0, 7000) == 0 &&
              led_ctl_update(&c, LED_BT_WAIT_1, 0, 7001) == LED_B,
          "after a flash the pattern starts again");
}

int main(void)
{
    test_bring_up();
    test_links();
    test_trouble();
    test_reports();
    test_pairing_code();
    test_on_battery();
    test_keys();
    test_led();
    printf("host radio tests: %d passed, %d failed\n", s_pass, s_fail);
    return s_fail ? 1 : 0;
}
