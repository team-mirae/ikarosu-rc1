/*
 * The Bluetooth module (bluetooth.md, feature 5's second slice, firmware 0.6.0): bring-up, the SPI command protocol,
 * slots, pairing and reports, while the keyboard runs on USB power. Pure logic over bt_io.h (pins, SPI, a cycle
 * counter), stepped from the main loop; it never waits, except in radio_shutdown().
 *
 * The module stays off until the first Bluetooth key, every start is on USB, and nothing is written to flash. Every
 * state that is not Connected ends on USB by itself (180 s in pairing mode, 60 s otherwise), and so does a module
 * that stops answering.
 *
 * SPDX-License-Identifier: MIT
 */
#ifndef RC1_BT_RADIO_H
#define RC1_BT_RADIO_H

#include <stdbool.h>
#include <stdint.h>

#include "led.h"

#define RADIO_SLOT_USB  4u
#define RADIO_SLOT_NONE 0xFFu

/* name: 32 bytes, ASCII, NUL-padded (Topre's stored device name), or NULL: "REALFORCE" (bluetooth.md 6.1). */
void radio_init(const uint8_t *name);
/* A press of 7E01-7E08 (vial.md 8.3); anything else is ignored. */
void radio_function(uint16_t code, uint32_t now);
void radio_task(uint32_t now);

bool radio_is_output(void);        /* keys belong to Bluetooth (pairing and connecting included), not to USB */
uint8_t radio_slot(void);          /* 0-3 connected slot, RADIO_SLOT_USB, or RADIO_SLOT_NONE while not connected */
led_state_t radio_led(void);       /* indicators.md 5 rows 1-3, or LED_OFF */
uint32_t radio_connections(void);  /* counts links that came up: the main loop then reads the battery level */
void radio_battery(uint8_t level); /* 1-100: sent (C3) while connected, if it differs from the last one sent */
uint32_t radio_failures(void);     /* times the module was given up on */
/* Radio idle (B4 01) now, waiting 20 ms at most: before a reset. */
void radio_shutdown(void);

#endif /* RC1_BT_RADIO_H */
