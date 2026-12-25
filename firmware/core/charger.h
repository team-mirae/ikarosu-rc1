/*
 * Battery charging (power.md 9, firmware 0.7.0): A0.12's state machine and limits, driven once a second by the fuel
 * gauge. Pure logic; the two pins are behind the hooks (platform/board.c).
 *
 * Stricter than A0.12: it starts only with a valid gauge reading at 10-35 C, stops when the gauge cannot be read, stops
 * for good (until USB is unplugged) after 4 hours or when the current ends before the battery is full, and never runs
 * without USB power.
 *
 * SPDX-License-Identifier: MIT
 */
#ifndef RC1_CHARGER_H
#define RC1_CHARGER_H

#include <stdbool.h>
#include <stdint.h>

#include "gauge.h"

typedef enum {
    CHARGER_OFF = 0,  /* no USB power, no valid reading, or too cold or too hot */
    CHARGER_STARTING, /* the 150 ms before the enable pin */
    CHARGER_ON,
    CHARGER_FULL,
    CHARGER_HALTED    /* 4 hours, or the current ended early: until USB is unplugged */
} charger_state_t;

typedef enum {
    CHARGER_WHY_NONE = 0,
    CHARGER_WHY_NO_USB,
    CHARGER_WHY_NO_READING,
    CHARGER_WHY_TEMPERATURE,
    CHARGER_WHY_TIME,
    CHARGER_WHY_CURRENT_ENDED
} charger_why_t;

void charger_init(void);
/* Every main-loop pass. allowed = USB power is there and no hand-off is pending; false stops at once. */
void charger_task(bool allowed, uint32_t now);
/* Once a second. */
void charger_sample(const gauge_sample_t *s, uint32_t now);
charger_state_t charger_state(void);
charger_why_t charger_why(void);     /* why it last stopped or did not start */
uint32_t charger_minutes(void);      /* charging time since USB came or the battery was last full */

/* ---- hooks ---------------------------------------------------------------------------------------------------- */
void charger_io_enable(bool on); /* PC9 */
bool charger_io_enabled(void);   /* PC9 read back */
void charger_io_fast(bool on);   /* PC7: the higher current */
bool charger_io_is_fast(void);   /* PC7 read back */

#endif /* RC1_CHARGER_H */
