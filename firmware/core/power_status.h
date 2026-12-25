/*
 * What `C3` block 200 reports (ours, read-only, for `ikarosu-rc1 battery`), filled in by core/main.c:
 *
 *   0  format = 1
 *   1  bit 0 USB power, bit 1 gauge reading valid, bit 2 charger enable pin (PC9) high, bit 3 PC7 high
 *   2  charger_state_t      3  level, 1-100 %, 0 = unknown
 *   4  current, raw, big-endian, + = into the battery (x 0.013587 mA)
 *   6  temperature, C, signed                 7  charger_why_t
 *   8  minutes charged, big-endian           10  output: 0-3 Bluetooth slot, 4 USB, FF none
 *  11  Bluetooth module failures              12  0, 0 (0.7.0: automatic power-off, minutes)
 *  14  last Bluetooth slot, FF = none         15  1 = switched off with USB power (0.7.1)
 *
 * SPDX-License-Identifier: MIT
 */
#ifndef RC1_POWER_STATUS_H
#define RC1_POWER_STATUS_H

#include <stdint.h>

void power_status(uint8_t out[16]);

#endif /* RC1_POWER_STATUS_H */
