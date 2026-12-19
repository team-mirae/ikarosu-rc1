/*
 * USB for the bring-up image: start-up, the main-loop task and the link state the LED and the safety net use.
 *
 * SPDX-License-Identifier: MIT
 */
#ifndef RC1_USB_APP_H
#define RC1_USB_APP_H

#include <stdbool.h>
#include <stdint.h>

typedef enum { USB_LINK_NOT_CONFIGURED = 0, USB_LINK_CONFIGURED, USB_LINK_SUSPENDED } usb_link_t;

void usb_app_init(uint16_t image_crc); /* HSI48 + CRS, pins, TinyUSB; image_crc for ROM block 191 */
void usb_app_task(void);               /* main loop: device stack, then vendor replies */
bool usb_app_configured_once(void);    /* SET_CONFIGURATION seen since start */
usb_link_t usb_app_link(void);

#endif /* RC1_USB_APP_H */
