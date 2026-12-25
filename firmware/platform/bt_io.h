/*
 * Pins, SPI1 and the time base for core/bt_radio.c on the RC1 (bluetooth.md 3, 4; platform/bt.c). The host tests have
 * their own bt_io.h.
 *
 * SPDX-License-Identifier: MIT
 */
#ifndef RC1_BT_IO_H
#define RC1_BT_IO_H

#include <stdbool.h>
#include <stdint.h>

#include "stm32l433_regs.h"

#define BT_IO_TICKS_PER_MS 80000u /* DWT cycle counter at 80 MHz, started by scan_start() */
static inline uint32_t bt_io_ticks(void) { return DWT_CYCCNT; }

void bt_io_start(void);        /* SPI1 and its pins; CS high */
void bt_io_power(bool on);     /* PC11 */
void bt_io_reset(bool high);   /* PC10 */
bool bt_io_ready(void);        /* PC12 high */
bool bt_io_attention(void);    /* PB6 low */
/* One CS assertion of n bytes, both directions. False if the SPI did not finish. */
bool bt_io_transfer(const uint8_t *tx, uint8_t *rx, unsigned n);

#endif /* RC1_BT_IO_H */
