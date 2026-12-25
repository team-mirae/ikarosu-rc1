/*
 * Host-test stand-in for platform/bt_io.h: a model of the Bluetooth module, in tests/host_radio_test.c.
 *
 * SPDX-License-Identifier: MIT
 */
#ifndef RC1_BT_IO_H
#define RC1_BT_IO_H

#include <stdbool.h>
#include <stdint.h>

#define BT_IO_TICKS_PER_MS 80000u
uint32_t bt_io_ticks(void);

void bt_io_start(void);        /* SPI1 and its pins; CS high */
void bt_io_power(bool on);     /* PC11 */
void bt_io_reset(bool high);   /* PC10 */
bool bt_io_ready(void);        /* PC12 high */
bool bt_io_attention(void);    /* PB6 low */
/* One CS assertion of n bytes, both directions. False if the SPI did not finish. */
bool bt_io_transfer(const uint8_t *tx, uint8_t *rx, unsigned n);

#endif /* RC1_BT_IO_H */
