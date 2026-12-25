/*
 * Host-test stand-in for platform/gauge_io.h: a model of I2C2 with the fuel gauge behind it, in
 * tests/host_battery_test.c.
 *
 * SPDX-License-Identifier: MIT
 */
#ifndef RC1_GAUGE_IO_H
#define RC1_GAUGE_IO_H

#include <stdint.h>

#define GAUGE_IO_TIMEOUT_TICKS 160000u /* 2 ms at 80 MHz, as platform/gauge_io.h */

uint32_t gauge_io_rd(unsigned offset);
void gauge_io_wr(unsigned offset, uint32_t value);
uint32_t gauge_io_ticks(void);

#endif /* RC1_GAUGE_IO_H */
