/*
 * USB: start-up, the main-loop task (device stack, keyboard/consumer reports, vendor replies), and the link state
 * the LED and the safety net use.
 *
 * SPDX-License-Identifier: MIT
 */
#ifndef RC1_USB_APP_H
#define RC1_USB_APP_H

#include <stdbool.h>
#include <stdint.h>

typedef enum { USB_LINK_NOT_CONFIGURED = 0, USB_LINK_CONFIGURED, USB_LINK_SUSPENDED } usb_link_t;

/* HSI48 + CRS, pins, TinyUSB; image_crc for ROM block 191, bank = Topre's settings bank chosen at start-up (or NULL)
 * for the C1 blocks. */
void usb_app_init(uint16_t image_crc, const uint8_t *bank, bool usb); /* usb = false: on battery, no USB at all */
void usb_app_stop(void);               /* USB power is gone: off until the next reset */
bool usb_app_host_seen(void);          /* a host has sent a request since start (a charger never does) */
void usb_app_task(void);               /* main loop: device stack, one keyboard/consumer report, vendor replies */
/* A key was pressed: while suspended with remote wakeup armed, signal RESUME (usb.md 10). */
void usb_app_key_pressed(void);
bool usb_app_configured_once(void);    /* SET_CONFIGURATION seen since start */
usb_link_t usb_app_link(void);
/* Run a scheduled Vial save at once (before a reset that would lose it). Nothing without RC1_VIAL. */
void usb_app_vial_save_now(void);

#endif /* RC1_USB_APP_H */
