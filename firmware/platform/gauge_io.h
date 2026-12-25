/*
 * I2C2 register access and the time base for core/gauge.c on the RC1. The host tests have their own gauge_io.h.
 *
 * SPDX-License-Identifier: MIT
 */
#ifndef RC1_GAUGE_IO_H
#define RC1_GAUGE_IO_H

#include <stdint.h>

#include "stm32l433_regs.h"

#define GAUGE_IO_TIMEOUT_TICKS 160000u /* 2 ms at 80 MHz */

static inline uint32_t gauge_io_rd(unsigned offset) { return REG32(I2C2_BASE + offset); }
static inline void gauge_io_wr(unsigned offset, uint32_t value) { REG32(I2C2_BASE + offset) = value; }
static inline uint32_t gauge_io_ticks(void) { return DWT_CYCCNT; } /* started by scan_start() */

#endif /* RC1_GAUGE_IO_H */
