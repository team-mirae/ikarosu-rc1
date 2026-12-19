/*
 * VIA protocol 9 / Vial protocol 6 commands (docs/spec/vial.md 2-6, 8), after ikarosu's firmware/vial/vial.c, with
 * the RC1's differences: no unlock gate at all (vial.md 6, decided 2026-12-20), keycodes stored exactly as Vial sends
 * them (vial.md 5), an 8 x 16 matrix addressed by key index (row * 16 + col), and the switch matrix state (02 03)
 * always refused.
 *
 * Pure logic, host-tested. Changes to the RAM keymap schedule a save (vial/vial_store.h); nothing here writes flash.
 *
 * SPDX-License-Identifier: MIT
 */
#ifndef VIAL_VIAL_H
#define VIAL_VIAL_H

#include <stdbool.h>
#include <stdint.h>

#define VIAL_REPORT_LEN 32u
#define VIAL_ROWS       8u
#define VIAL_COLS       16u

/* One 32-byte request (zero-padded by the caller when shorter). Fills `resp` and returns true when there is a
 * reply; false only for VIA 0B (bootloader jump), which the caller answers with a plain MCU reset (vial.md 4).
 * `now` = ms since start (uptime, and the save timer). Runs in the USB task. */
bool vial_handle(const uint8_t req[VIAL_REPORT_LEN], uint8_t resp[VIAL_REPORT_LEN], uint32_t now);

#endif /* VIAL_VIAL_H */
