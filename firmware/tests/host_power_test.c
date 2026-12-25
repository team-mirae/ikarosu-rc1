/*
 * Host tests for charging (core/charger.c, power.md 9), the power button (core/button.c, power.md 5.2) and Topre's eco
 * setting (power.md 7.2).
 *
 * Build and run by tests/run_tests.py.
 *
 * SPDX-License-Identifier: MIT
 */
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#include "button.h"
#include "charger.h"
#include "topre.h"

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

static bool s_en, s_fast, s_stuck_low;
static uint32_t s_en_at, s_now;
void charger_io_enable(bool on)
{
    if (on && !s_en) {
        s_en_at = s_now;
    }
    s_en = on;
}
bool charger_io_enabled(void) { return s_en && !s_stuck_low; }
void charger_io_fast(bool on) { s_fast = on; }
bool charger_io_is_fast(void) { return s_fast; }

static gauge_sample_t s_g;
static bool s_usb;

/* The main loop: a pass per ms, a sample per second. */
static void run(uint32_t ms)
{
    while (ms--) {
        s_now++;
        charger_task(s_usb, s_now);
        if (s_usb && s_now % 1000u == 0u) {
            charger_sample(&s_g, s_now);
        }
        if (s_en && !s_usb) {
            printf("  enabled without USB\n");
            s_fail++;
        }
    }
}

static void plug(uint8_t level, int16_t current, int8_t temp)
{
    s_now = 5000;
    s_en = s_fast = s_stuck_low = false;
    s_usb = true;
    s_g = (gauge_sample_t){.valid = true, .level = level, .current = current, .temp = temp};
    charger_init();
}

static void test_charger(void)
{
    plug(50, 5000, 24);
    run(1000);
    CHECK(charger_state() == CHARGER_STARTING && !s_en && s_fast, "PC7 first, PC9 after 150 ms");
    run(200);
    CHECK(charger_state() == CHARGER_ON && s_en && s_en_at - 6000u > 150u && s_en_at - 6000u < 155u, "PC9 high");
    s_g.level = 69;
    run(2000);
    CHECK(s_fast, "69 %%: still the higher current");
    s_g.level = 70;
    run(1000);
    CHECK(!s_fast && s_en, "70 %%: the lower one");
    s_g.level = 100;
    s_g.current = 118;
    run(20000);
    CHECK(charger_state() == CHARGER_ON, "1.603 mA: not full");
    s_g.current = 117;
    run(1000);
    CHECK(charger_state() == CHARGER_FULL && !s_en && s_fast, "1.590 mA at 100 %%: full, PC9 low");
    s_g.level = 98;
    run(5000);
    CHECK(charger_state() == CHARGER_FULL, "98 %%: still full");
    s_g.level = 97;
    s_g.current = 5000;
    run(1200);
    CHECK(charger_state() == CHARGER_ON && s_en, "97 %%: charges again");
    s_usb = false;
    run(1);
    CHECK(!s_en && charger_state() == CHARGER_OFF && charger_why() == CHARGER_WHY_NO_USB, "unplugged: off at once");

    /* the 8 s holdoff */
    plug(100, 0, 24);
    run(1000 + 151 + 7000);
    CHECK(charger_state() == CHARGER_ON, "no 'full' in the first 8 s");
    run(2000);
    CHECK(charger_state() == CHARGER_FULL, "then full");

    /* the current ends early */
    plug(60, 0, 24);
    run(11000);
    CHECK(charger_state() == CHARGER_HALTED && charger_why() == CHARGER_WHY_CURRENT_ENDED && !s_en, "60 %%: halted");
    run(60000);
    CHECK(!s_en, "and not tried again");
    s_usb = false;
    run(10);
    s_usb = true;
    s_g.current = 5000;
    run(2000);
    CHECK(charger_state() == CHARGER_ON, "until USB was unplugged");
    plug(60, 0, 24);
    s_stuck_low = true;
    run(20000);
    CHECK(charger_state() == CHARGER_ON, "9.1: only while PC9 reads high");

    /* temperature */
    static const struct {
        int8_t t;
        bool start, keep;
    } T[] = {{-20, false, false}, {4, false, false}, {5, false, true},   {9, false, true},   {10, true, true},
             {35, true, true},    {36, false, true}, {39, false, true},  {40, false, false}, {90, false, false}};
    for (unsigned i = 0; i < sizeof T / sizeof T[0]; i++) {
        plug(50, 5000, T[i].t);
        run(3000);
        CHECK(s_en == T[i].start && (T[i].start || charger_why() == CHARGER_WHY_TEMPERATURE), "start at %d C", T[i].t);
        plug(50, 5000, 24);
        run(3000);
        s_g.temp = T[i].t;
        run(1000);
        CHECK(s_en == T[i].keep, "go on at %d C", T[i].t);
    }
    plug(50, 5000, 24);
    run(3000);
    s_g.temp = 40;
    run(1000);
    s_g.temp = 36;
    run(5000);
    CHECK(!s_en, "40 C, then 36: still off");
    s_g.temp = 35;
    run(1200);
    CHECK(s_en, "35: on again");
    plug(50, 5000, 24);
    run(1000);
    s_g.temp = 45;
    s_now += 0;
    charger_sample(&s_g, s_now);
    run(500);
    CHECK(!s_en, "too hot during the 150 ms: never enabled");

    /* no reading */
    plug(50, 5000, 24);
    s_g.valid = false;
    run(10000);
    CHECK(!s_en && charger_why() == CHARGER_WHY_NO_READING, "no reading: never starts");
    s_g.valid = true;
    run(2000);
    CHECK(s_en, "a reading: starts");
    s_g.valid = false;
    run(2000);
    CHECK(s_en, "two bad readings are tolerated");
    run(1000);
    CHECK(!s_en && charger_why() == CHARGER_WHY_NO_READING, "three are not");

    /* four hours, pauses not counted */
    plug(50, 5000, 24);
    run(2u * 3600u * 1000u);
    s_g.temp = 41;
    run(3600u * 1000u);
    s_g.temp = 24;
    run(3600u * 1000u);
    CHECK(s_en && charger_minutes() >= 178u && charger_minutes() <= 180u, "3 h (%u min)", (unsigned)charger_minutes());
    run(3600u * 1000u + 10000u);
    CHECK(!s_en && charger_state() == CHARGER_HALTED && charger_why() == CHARGER_WHY_TIME, "4 h: halted");
}

static button_event_t hold(bool down, uint32_t ms) /* the last event in that time */
{
    button_event_t e = BUTTON_NONE;
    while (ms--) {
        button_event_t x = button_update(down, ++s_now);
        e = x != BUTTON_NONE ? x : e;
    }
    return e;
}

static void test_button(void)
{
    s_now = 0xFFFFF000u; /* wraps */
    button_init(s_now);
    CHECK(hold(true, 15000) == BUTTON_NONE && button_busy(), "down since the start: does not count");
    CHECK(hold(false, 100) == BUTTON_NONE && !button_busy(), "its release neither");
    CHECK(hold(true, 200) == BUTTON_NONE && hold(false, 100) == BUTTON_SHORT, "short press, at the release");
    CHECK(hold(true, 40) == BUTTON_NONE && hold(false, 200) == BUTTON_NONE, "40 ms: bounce");
    CHECK(hold(true, 1200) == BUTTON_NONE && hold(false, 100) == BUTTON_NONE, "1.2 s: neither short nor held");
    CHECK(hold(true, 1999) == BUTTON_NONE && hold(true, 2) == BUTTON_HELD_2S && hold(true, 7990) == BUTTON_NONE &&
              hold(true, 20) == BUTTON_HELD_10S && hold(true, 20000) == BUTTON_NONE &&
              hold(false, 100) == BUTTON_NONE,
          "held: 2 s, 10 s, each once");
    CHECK(hold(true, 100) == BUTTON_NONE && hold(false, 100) == BUTTON_SHORT, "and again");
}

static void test_eco(void)
{
    static uint8_t bank[TOPRE_BANK_SIZE];
    static const uint32_t S[6] = {900, 1800, 2700, 3600, 0, 1800};
    bank[0xE1] = 60;
    for (uint8_t l = 0; l < 6; l++) {
        bank[0xE0] = l;
        CHECK(topre_eco_seconds(bank) == S[l], "eco level %u: %u s", l, (unsigned)topre_eco_seconds(bank));
    }
    bank[0xE0] = 3;
    bank[0xE1] = 5;
    CHECK(topre_eco_seconds(bank) == 300, "Lv4, 5 minutes");
    CHECK(topre_eco_seconds(NULL) == 1800, "no bank: 30 minutes");
}

int main(void)
{
    test_charger();
    test_button();
    test_eco();
    printf("host power tests: %d passed, %d failed\n", s_pass, s_fail);
    return s_fail ? 1 : 0;
}
