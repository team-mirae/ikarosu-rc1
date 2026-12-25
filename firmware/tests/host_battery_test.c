/*
 * Host tests for the battery check (feature 5's first slice): power.md 11's gauge vectors through core/gauge.c against
 * a model of I2C2 and the gauge, indicators.md 7's LED vectors, and the battery key in the key engine
 * (indicators.md 5.1), with ANSI mode.
 *
 * Build and run by tests/run_tests.py.
 *
 * SPDX-License-Identifier: MIT
 */
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#include "gauge.h"
#include "gauge_io.h"
#include "keymap.h"
#include "keys.h"
#include "led.h"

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

/* ---- the model: I2C2 as a master (RM0394 register behaviour) and a slave at 0x36 ------------------------------ */

enum { R_CR1 = 0x00, R_CR2 = 0x04, R_TIMINGR = 0x10, R_ISR = 0x18, R_ICR = 0x1C, R_RXDR = 0x24, R_TXDR = 0x28 };
enum { F_TXIS = 1u << 1, F_RXNE = 1u << 2, F_NACK = 1u << 4, F_STOP = 1u << 5, F_TC = 1u << 6, F_BERR = 1u << 8,
       F_ARLO = 1u << 9 };

typedef enum { OK_BUS, NACK_ADDR, NACK_REG, HELD, HELD_IN_READ, BUS_ERROR, ARB_LOST } fault_t;

static struct {
    uint16_t reg[256];
    fault_t fault;
    uint32_t cr1, isr, timingr, ticks;
    uint8_t pointer;
    unsigned rx_left;
    unsigned starts, reads, resets; /* resets: PE 1 -> 0 */
    unsigned pe_low_reads;          /* register reads while PE = 0, in the last reset */
    unsigned writes;                /* anything that would write the gauge, or a malformed transfer */
    uint8_t order[8];
    unsigned n_order;
} m;

uint32_t gauge_io_ticks(void) { return m.ticks += 50u; }

uint32_t gauge_io_rd(unsigned offset)
{
    m.ticks += 50u;
    if (!(m.cr1 & 1u)) {
        m.pe_low_reads++;
    }
    switch (offset) {
    case R_CR1:
        return m.cr1;
    case R_ISR:
        return m.isr;
    case R_RXDR: {
        if (!m.rx_left) {
            m.writes++; /* read past the end: malformed */
            return 0xFFu;
        }
        uint16_t v = m.reg[m.pointer];
        uint8_t b = m.rx_left == 2u ? (uint8_t)v : (uint8_t)(v >> 8);
        if (--m.rx_left == 0u) {
            m.isr = (m.isr & ~(uint32_t)F_RXNE) | F_STOP; /* AUTOEND */
        }
        return b;
    }
    default:
        return 0u;
    }
}

static void start_condition(uint32_t cr2)
{
    bool read = cr2 & (1u << 10);
    unsigned n = (cr2 >> 16) & 0xFFu;
    m.starts++;
    m.isr &= ~(uint32_t)F_TC;
    /* one register number out with no STOP, or two bytes in with an automatic one: nothing else is allowed */
    if ((cr2 & 0x3FFu) != 0x6Cu || !(m.cr1 & 1u) || n != (read ? 2u : 1u) || !!(cr2 & (1u << 25)) != read) {
        m.writes++;
    }
    if (m.fault == HELD || (m.fault == HELD_IN_READ && read)) {
        return;
    }
    if (m.fault == NACK_ADDR) {
        m.isr |= F_NACK | F_STOP;
    } else if (m.fault == BUS_ERROR) {
        m.isr |= F_BERR;
    } else if (m.fault == ARB_LOST) {
        m.isr |= F_ARLO;
    } else if (read) {
        m.rx_left = 2u;
        m.isr |= F_RXNE;
        m.reads++;
    } else {
        m.isr |= F_TXIS;
    }
}

void gauge_io_wr(unsigned offset, uint32_t value)
{
    m.ticks += 50u;
    switch (offset) {
    case R_CR1:
        if ((m.cr1 & 1u) && !(value & 1u)) {
            m.resets++;
            m.pe_low_reads = 0;
            m.isr = 0;
            m.rx_left = 0;
        }
        m.cr1 = value;
        break;
    case R_CR2:
        if (value & (1u << 13)) {
            start_condition(value);
        }
        break;
    case R_TIMINGR:
        if (m.cr1 & 1u) {
            m.writes++; /* only with PE = 0 */
        }
        m.timingr = value;
        break;
    case R_ICR:
        m.isr &= ~(value & (F_NACK | F_STOP | F_BERR | F_ARLO));
        break;
    case R_TXDR:
        if (!(m.isr & F_TXIS)) {
            m.writes++;
        }
        m.isr &= ~(uint32_t)F_TXIS;
        if (m.fault == NACK_REG) {
            m.isr |= F_NACK | F_STOP;
            break;
        }
        m.pointer = (uint8_t)value;
        if (m.n_order < sizeof m.order) {
            m.order[m.n_order++] = m.pointer;
        }
        m.isr |= F_TC;
        break;
    default:
        break;
    }
}

static void model(uint16_t status, uint16_t fstat, uint16_t repsoc, fault_t fault)
{
    memset(&m, 0, sizeof m);
    m.ticks = 0xFFFFFF00u; /* the time base wraps during the tests */
    m.reg[0x00] = status;
    m.reg[0x3D] = fstat;
    m.reg[0x06] = repsoc;
    gauge_init();
    m.fault = fault;
}

static void test_gauge(void)
{
    static const struct {
        uint16_t repsoc;
        uint8_t level, colour;
    } V[] = {
        {0x0000, 1, LED_R},           {0x09FF, 10, LED_R},   {0x1CFF, 29, LED_R},  {0x1D00, 30, LED_R | LED_G},
        {0x44FF, 69, LED_R | LED_G},  {0x4500, 70, LED_G},   {0x6300, 100, LED_G}, {0x6400, 100, LED_G},
        {0x64AF, 100, LED_G},         {0xFFFF, 100, LED_G},
    };
    for (unsigned i = 0; i < sizeof V / sizeof V[0]; i++) {
        model(0, 0, V[i].repsoc, OK_BUS);
        uint8_t l = gauge_level();
        CHECK(l == V[i].level && led_battery_colour(l) == V[i].colour, "RepSOC %04X: %u %%", V[i].repsoc, l);
        CHECK(m.writes == 0 && m.reads == 3 && m.starts == 6 && m.resets == 0, "RepSOC %04X: 3 reads", V[i].repsoc);
        CHECK(m.n_order == 3 && m.order[0] == 0x00 && m.order[1] == 0x3D && m.order[2] == 0x06,
              "order Status, FStat, RepSOC");
    }
    CHECK(m.timingr == 0x00100822u && (m.cr1 & 1u), "TIMINGR for 400 kHz, PE on");

    model(0x0002, 0, 0x6300, OK_BUS);
    CHECK(gauge_level() == 0 && m.reads == 1, "POR: no level, stops there");
    CHECK(m.writes == 0, "POR is not cleared");
    model(0xFFFD, 0xFFFE, 0x6300, OK_BUS);
    CHECK(gauge_level() == 100, "other Status and FStat bits are ignored");
    model(0, 0x0001, 0x6300, OK_BUS);
    CHECK(gauge_level() == 0 && m.reads == 2, "DNR: no level");

    static const struct {
        fault_t fault;
        unsigned resets;
        bool timeout;
        const char *what;
    } E[] = {
        {NACK_ADDR, 0, false, "address NACK"}, {NACK_REG, 0, false, "register NACK"},
        {HELD, 1, true, "bus held"},           {HELD_IN_READ, 1, true, "held in the read"},
        {BUS_ERROR, 1, false, "bus error"},    {ARB_LOST, 1, false, "arbitration lost"},
    };
    for (unsigned i = 0; i < sizeof E / sizeof E[0]; i++) {
        model(0, 0, 0x6300, E[i].fault);
        uint32_t t0 = m.ticks;
        uint8_t l = gauge_level();
        uint32_t took = m.ticks - t0;
        CHECK(l == 0 && m.reads == 0 && m.starts <= 2, "%s: no level, no retry", E[i].what);
        CHECK(m.resets == E[i].resets && (m.cr1 & 1u) && (!m.resets || m.pe_low_reads >= 3), "%s: I2C2 reset %u",
              E[i].what, m.resets);
        CHECK(E[i].timeout ? took >= GAUGE_IO_TIMEOUT_TICKS && took < GAUGE_IO_TIMEOUT_TICKS + 2000u : took < 2000u,
              "%s: %u ticks", E[i].what, (unsigned)took);
        CHECK(m.writes == 0, "%s: nothing written", E[i].what);
        m.fault = OK_BUS;
        CHECK(gauge_level() == 100, "%s: the next press works", E[i].what);
    }
    CHECK(led_battery_colour(0) == 0, "no level: no colour");

    /* charging's sample: Current and Temp too */
    gauge_sample_t s;
    model(0, 0, 0x3280, OK_BUS);
    m.reg[0x0A] = 0xFFF0;
    m.reg[0x08] = 0x1821;
    gauge_sample(&s);
    CHECK(s.valid && s.level == 51 && s.current == -16 && s.temp == 24, "level, -16, 24 C");
    CHECK(m.writes == 0 && m.n_order == 5 && m.order[3] == 0x0A && m.order[4] == 0x08, "read only, in order");
    m.reg[0x08] = 0xFB80;
    m.reg[0x0A] = 0x0400;
    gauge_sample(&s);
    CHECK(s.valid && s.temp == -5 && s.current == 1024, "below zero");
    model(0x0002, 0, 0x3280, OK_BUS);
    gauge_sample(&s);
    CHECK(!s.valid, "a reset gauge gives no sample");
    model(0, 0, 0x3280, HELD);
    gauge_sample(&s);
    CHECK(!s.valid && s.level == 0, "nor does a dead bus");
}

/* ---- indicators.md 7, "ikarosu-rc1 battery check" ---------------------------------------------------------------- */

#define CYAN (LED_G | LED_B)
#define YELLOW (LED_R | LED_G)

/* Every update from..to-1 (1 ms steps) shows rgb. */
static bool shows(led_ctl_t *c, led_state_t want, uint32_t from, uint32_t to, uint8_t rgb)
{
    for (uint32_t t = from; t < to; t++) {
        if (led_ctl_update(c, want, 1, t) != rgb) {
            printf("  t = %u\n", (unsigned)t);
            return false;
        }
    }
    return true;
}

static void test_led(void)
{
    static const struct {
        uint8_t level, rgb;
    } V[] = {{100, LED_G}, {70, LED_G}, {69, YELLOW}, {30, YELLOW}, {29, LED_R}, {1, LED_R}};
    led_ctl_t c;
    for (unsigned i = 0; i < sizeof V / sizeof V[0]; i++) {
        led_ctl_init(&c, LED_OFF, 0);
        led_ctl_flash(&c, led_battery_colour(V[i].level), 0);
        CHECK(shows(&c, LED_OFF, 0, 1000, V[i].rgb) && led_ctl_active(&c), "%u %%: 1000 ms", V[i].level);
        CHECK(shows(&c, LED_OFF, 1000, 3000, 0) && !led_ctl_active(&c), "%u %%: then off", V[i].level);
    }

    led_ctl_init(&c, LED_OFF, 0);
    led_ctl_flash(&c, led_battery_colour(0), 0);
    CHECK(shows(&c, LED_OFF, 0, 100, 0) && !led_ctl_active(&c), "no level: off stays off");
    led_ctl_flash(&c, LED_R, 100);
    CHECK(shows(&c, LED_OFF, 100, 500, LED_R), "red");
    led_ctl_flash(&c, led_battery_colour(0), 500);
    CHECK(shows(&c, LED_OFF, 500, 1100, LED_R) && shows(&c, LED_OFF, 1100, 1200, 0), "no level: a flash goes on");

    led_ctl_init(&c, LED_OFF, 0);
    led_ctl_flash(&c, led_battery_colour(50), 0);
    CHECK(shows(&c, LED_OFF, 0, 600, YELLOW), "50 %%: yellow until 600");
    led_ctl_flash(&c, led_battery_colour(80), 600);
    CHECK(shows(&c, LED_OFF, 600, 1600, LED_G) && shows(&c, LED_OFF, 1600, 2000, 0), "80 %%: green 600-1599");

    /* over the cyan blink: restarts from "on" */
    led_ctl_init(&c, LED_OFF, 0);
    CHECK(led_ctl_update(&c, LED_ANSI, 1, 0) == 0 && shows(&c, LED_ANSI, 1, 700, CYAN), "ANSI: cyan");
    led_ctl_flash(&c, led_battery_colour(20), 700);
    CHECK(shows(&c, LED_ANSI, 700, 1700, LED_R), "ANSI: red for 1000 ms");
    CHECK(led_ctl_update(&c, LED_ANSI, 1, 1700) == 0 && shows(&c, LED_ANSI, 1701, 2700, CYAN) &&
              shows(&c, LED_ANSI, 2700, 3701, 0) && shows(&c, LED_ANSI, 3701, 3800, CYAN) && led_ctl_active(&c),
          "ANSI: cyan again from its on phase");
    /* Fn left the mode, then F10 */
    CHECK(led_ctl_update(&c, LED_OFF, 1, 3800) == 0, "ANSI left: cyan off at once");
    led_ctl_flash(&c, LED_R, 3850);
    CHECK(shows(&c, LED_OFF, 3850, 4850, LED_R) && shows(&c, LED_OFF, 4850, 6000, 0), "then red, then off");

    /* over the magenta blink: its phase is kept */
    led_ctl_init(&c, LED_WAIT_HOST, 0);
    CHECK(shows(&c, LED_WAIT_HOST, 0, 100, LED_R | LED_B), "waiting: magenta");
    led_ctl_flash(&c, led_battery_colour(80), 100);
    CHECK(shows(&c, LED_WAIT_HOST, 100, 1100, LED_G) && shows(&c, LED_WAIT_HOST, 1100, 1250, LED_R | LED_B) &&
              shows(&c, LED_WAIT_HOST, 1250, 1500, 0) && shows(&c, LED_WAIT_HOST, 1500, 1750, LED_R | LED_B),
          "green, then magenta on its own clock");

    /* hand-off and suspend drop it for good */
    led_ctl_init(&c, LED_HANDOFF, 0);
    led_ctl_flash(&c, LED_G, 10);
    CHECK(shows(&c, LED_HANDOFF, 10, 100, LED_R | LED_G | LED_B), "hand-off: white");
    led_ctl_init(&c, LED_OFF, 0);
    led_ctl_flash(&c, LED_G, 0);
    CHECK(shows(&c, LED_OFF, 0, 100, LED_G) && shows(&c, LED_HANDOFF, 100, 200, LED_R | LED_G | LED_B),
          "a running flash ends at the hand-off");
    led_ctl_init(&c, LED_OFF, 0);
    led_ctl_flash(&c, LED_G, 0);
    CHECK(shows(&c, LED_OFF, 0, 100, LED_G) && shows(&c, LED_SUSPENDED, 100, 200, 0) && !led_ctl_active(&c) &&
              shows(&c, LED_OFF, 200, 900, 0),
          "a running flash ends at suspend and does not come back at resume");
}

/* ---- the key ------------------------------------------------------------------------------------------------------ */

static unsigned s_kb_reports, s_cons_reports;
void keys_out_keyboard(const kb_state_t *state)
{
    (void)state;
    s_kb_reports++;
}
void keys_out_consumer(uint32_t bits)
{
    (void)bits;
    s_cons_reports++;
}

#define KEY_FN     57u
#define KEY_RSHIFT 56u
#define KEY_F10    120u

static void test_key(void)
{
    (void)keymap_reset_defaults();
    keys_init();
    CHECK(keymap_code(1, KEY_F10) == 0x7E0A && keymap_code(0, KEY_F10) == 0x0043, "defaults: F10, Fn + F10 = 7E0A");
    keys_edge(KEY_F10, true);
    keys_edge(KEY_F10, false);
    CHECK(keys_battery_presses() == 0 && s_kb_reports == 2, "F10 alone types F10");
    s_kb_reports = 0;
    keys_edge(KEY_FN, true);
    keys_edge(KEY_F10, true);
    CHECK(keys_battery_presses() == 1, "Fn + F10: one request at the press");
    keys_edge(KEY_F10, false);
    CHECK(keys_battery_presses() == 1, "the release does nothing");
    keys_edge(KEY_F10, true);
    keys_edge(KEY_FN, false);
    keys_edge(KEY_F10, false);
    CHECK(keys_battery_presses() == 2, "every press asks again");
    CHECK(s_kb_reports == 0 && s_cons_reports == 0, "no report at all");

    /* 7E0A on a base-layer key */
    keymap_ram.code[0][30] = 0x7E0A;
    keys_edge(30, true);
    keys_edge(30, false);
    CHECK(keys_battery_presses() == 3 && s_kb_reports == 0, "any key mapped to 7E0A");
    keymap_ram.code[1][5] = 0x7E09;
    keys_edge(KEY_FN, true);
    keys_edge(5, true);
    keys_edge(5, false);
    keys_edge(KEY_FN, false);
    CHECK(keys_battery_presses() == 3 && s_kb_reports == 0, "7E09 (Bluetooth, later) does nothing");

    /* ANSI mode: the entry Fn still held keeps the mode; a new Fn press leaves it first */
    keys_edge(KEY_FN, true);
    keys_edge(KEY_RSHIFT, true);
    keys_edge(KEY_RSHIFT, false);
    CHECK(keys_ansi(), "ANSI mode on");
    keys_edge(KEY_F10, true);
    keys_edge(KEY_F10, false);
    CHECK(keys_ansi() && keys_battery_presses() == 4, "entry Fn held + F10: battery, mode still on");
    keys_edge(KEY_FN, false);
    keys_edge(KEY_FN, true);
    keys_edge(KEY_F10, true);
    CHECK(!keys_ansi() && keys_battery_presses() == 5, "Fn, then F10: mode left, battery");
    keys_edge(KEY_F10, false);
    keys_edge(KEY_FN, false);
}

int main(void)
{
    test_gauge();
    test_led();
    test_key();
    printf("host battery tests: %d passed, %d failed\n", s_pass, s_fail);
    return s_fail ? 1 : 0;
}
