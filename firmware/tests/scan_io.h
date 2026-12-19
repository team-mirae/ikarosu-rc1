/*
 * Host-test stand-in for platform/scan_io.h: a register model of GPIOA/B/C output levels and ADC1. The model lives
 * in tests/host_keys_test.c; it checks the pin levels at every conversion (ec-scan.md "Test vectors" 1).
 *
 * SPDX-License-Identifier: MIT
 */
#ifndef RC1_SCAN_IO_H
#define RC1_SCAN_IO_H

#include <stdint.h>

void scan_io_set(unsigned port, uint32_t mask);   /* BSRR, set half */
void scan_io_clr(unsigned port, uint32_t mask);   /* BRR */
void scan_io_bsrr(unsigned port, uint32_t word);  /* BSRR, both halves */
void scan_io_cell_start(void);
uint16_t scan_io_convert(void);

#endif /* RC1_SCAN_IO_H */
