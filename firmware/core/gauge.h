/*
 * The battery level on request (power.md 4.5, feature 5's first slice): the fuel gauge at 7-bit address 0x36 on I2C2,
 * read only when the battery key is pressed. Polled register sequences through gauge_io.h, so the host tests run them
 * against a model of the peripheral. The gauge is never written: the only byte sent after the address is a register
 * number.
 *
 * SPDX-License-Identifier: MIT
 */
#ifndef RC1_GAUGE_H
#define RC1_GAUGE_H

#include <stdint.h>

/* I2C2's own registers, once the clock and the pins are set up (platform/board.c board_gauge_bus). */
void gauge_init(void);
/* 1-100 %, or 0 = no level: gauge reset (POR), data not ready (DNR), NACK, bus error or a 2 ms timeout. Stops at the
 * first failure, no retry. Main loop only. */
uint8_t gauge_level(void);

#endif /* RC1_GAUGE_H */
