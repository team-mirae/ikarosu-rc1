/*
 * Pin and ADC access for core/scan_seq.c on the RC1 (ec-scan.md "Hardware interface"): every pin change through
 * GPIOx_BSRR (set) or GPIOx_BRR (reset), never a read-modify-write of ODR. The host tests have their own scan_io.h.
 *
 * SPDX-License-Identifier: MIT
 */
#ifndef RC1_SCAN_IO_H
#define RC1_SCAN_IO_H

#include <stdint.h>

#include "stm32l433_regs.h"

static inline uint32_t scan_io_port_base(unsigned port)
{
    return port == 0u ? GPIOA_BASE : port == 1u ? GPIOB_BASE : GPIOC_BASE;
}

static inline void scan_io_set(unsigned port, uint32_t mask) { GPIO_BSRR(scan_io_port_base(port)) = mask; }
static inline void scan_io_clr(unsigned port, uint32_t mask) { GPIO_BRR(scan_io_port_base(port)) = mask; }
static inline void scan_io_bsrr(unsigned port, uint32_t word) { GPIO_BSRR(scan_io_port_base(port)) = word; }

void scan_io_cell_start(void); /* platform/scan.c */
uint16_t scan_io_convert(void); /* platform/scan.c */

#endif /* RC1_SCAN_IO_H */
