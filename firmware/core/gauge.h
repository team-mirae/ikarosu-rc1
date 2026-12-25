/*
 * The battery level on request (power.md 4.5, feature 5's first slice): the fuel gauge at 7-bit address 0x36 on I2C2,
 * read when the battery key is pressed, once a second on USB power (charging needs it) and once a minute on battery.
 * Polled register sequences through gauge_io.h, so the host tests run them
 * against a model of the peripheral. The gauge is never written: the only byte sent after the address is a register
 * number.
 *
 * SPDX-License-Identifier: MIT
 */
#ifndef RC1_GAUGE_H
#define RC1_GAUGE_H

#include <stdbool.h>
#include <stdint.h>

/* I2C2's own registers, once the clock and the pins are set up (platform/board.c board_gauge_bus). */
void gauge_init(void);
/* 1-100 %, or 0 = no level: gauge reset (POR), data not ready (DNR), NACK, bus error or a 2 ms timeout. Stops at the
 * first failure, no retry. Main loop only. */
uint8_t gauge_level(void);

typedef struct {
    bool valid;      /* everything below was read, and the gauge is neither reset nor starting */
    uint8_t level;   /* 1-100 % */
    int16_t current; /* raw, + = into the battery; x 1.5625 uV / 0.115 Ohm = x 0.013587 mA */
    int8_t temp;     /* whole degrees C */
} gauge_sample_t;
/* Status, FStat, RepSOC, Current, Temp; valid = false at the first failure. */
void gauge_sample(gauge_sample_t *s);

#endif /* RC1_GAUGE_H */
