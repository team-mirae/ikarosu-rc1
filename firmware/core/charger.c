/*
 * Battery charging. See charger.h; section numbers are power.md's.
 *
 * SPDX-License-Identifier: MIT
 */
#include "charger.h"

/* 9.1 */
#define START_MIN_C     10
#define START_MAX_C     35
#define STOP_ABOVE_C    39
#define STOP_AT_C       4
#define ENABLE_DELAY_MS 150u
#define HOLDOFF_MS      8000u
#define FULL_RAW        118 /* 1.6 mA: raw x 1.5625 uV / 0.115 Ohm */
#define SLOW_ABOVE      69u
#define RECHARGE_AT     97u
#define MAX_CHARGE_MS   (4u * 3600u * 1000u) /* the manual's limit */
#define MAX_BAD_READS   3u

static charger_state_t s_state;
static charger_why_t s_why;
static uint32_t s_t0;    /* STARTING or ON since */
static uint32_t s_total; /* ms charged in earlier runs */
static uint8_t s_bad;

void charger_init(void)
{
    s_state = CHARGER_OFF;
    s_why = CHARGER_WHY_NONE;
    s_total = 0;
    s_bad = 0;
    charger_io_enable(false);
}

charger_state_t charger_state(void) { return s_state; }
charger_why_t charger_why(void) { return s_why; }
uint32_t charger_minutes(void) { return s_total / 60000u; }

static void stop(charger_state_t next, charger_why_t why)
{
    charger_io_enable(false);
    if (s_state == CHARGER_ON || s_state == CHARGER_STARTING) {
        charger_io_fast(true); /* as A0.12 leaves it */
    }
    s_state = next;
    s_why = why;
}

void charger_task(bool allowed, uint32_t now)
{
    if (!allowed) {
        if (s_state != CHARGER_OFF || s_why != CHARGER_WHY_NO_USB) {
            stop(CHARGER_OFF, CHARGER_WHY_NO_USB);
        }
        s_total = 0;
        s_bad = 0;
        return;
    }
    if (s_state == CHARGER_STARTING && (uint32_t)(now - s_t0) > ENABLE_DELAY_MS) {
        charger_io_enable(true);
        s_state = CHARGER_ON;
        s_why = CHARGER_WHY_NONE;
        s_t0 = now;
    }
}

void charger_sample(const gauge_sample_t *s, uint32_t now)
{
    if (s_why == CHARGER_WHY_NO_USB) {
        s_why = CHARGER_WHY_NONE; /* only called with USB power */
    }
    if (!s->valid) {
        if (s_bad < MAX_BAD_READS) {
            s_bad++;
        }
        if (s_bad >= MAX_BAD_READS && s_state != CHARGER_HALTED) {
            stop(CHARGER_OFF, CHARGER_WHY_NO_READING);
        }
        return;
    }
    s_bad = 0;
    switch (s_state) {
    case CHARGER_FULL:
        if (s->level > RECHARGE_AT) {
            return;
        }
        s_total = 0;
        s_state = CHARGER_OFF;
        /* fall through */
    case CHARGER_OFF:
        if (s->temp < START_MIN_C || s->temp > START_MAX_C) {
            s_why = CHARGER_WHY_TEMPERATURE;
            return;
        }
        charger_io_fast(true);
        s_state = CHARGER_STARTING;
        s_t0 = now;
        return;
    case CHARGER_STARTING:
    case CHARGER_ON:
        if (s->temp > STOP_ABOVE_C || s->temp <= STOP_AT_C) {
            stop(CHARGER_OFF, CHARGER_WHY_TEMPERATURE);
            return;
        }
        if (s_state == CHARGER_STARTING) {
            return;
        }
        s_total += 1000u; /* one sample a second */
        if (s_total >= MAX_CHARGE_MS) {
            stop(CHARGER_HALTED, CHARGER_WHY_TIME);
            return;
        }
        if ((uint32_t)(now - s_t0) >= HOLDOFF_MS && s->current < FULL_RAW && charger_io_enabled()) {
            if (s->level > RECHARGE_AT) {
                stop(CHARGER_FULL, CHARGER_WHY_NONE);
            } else {
                stop(CHARGER_HALTED, CHARGER_WHY_CURRENT_ENDED);
            }
            return;
        }
        if (s->level > SLOW_ABOVE) {
            charger_io_fast(false);
        }
        return;
    default: /* CHARGER_HALTED */
        return;
    }
}
