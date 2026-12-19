/*
 * USB descriptors (usb.md 4). Interfaces 0-3 are A0.12's; interface 4 is Vial's (RC1_VIAL, feature 2).
 *
 * SPDX-License-Identifier: MIT
 */
#ifndef RC1_USB_DESCRIPTORS_H
#define RC1_USB_DESCRIPTORS_H

#include <stdbool.h>
#include <stdint.h>

#define ITF_KEYBOARD 0u /* boot keyboard, EP 0x81 IN 8 */
#define ITF_NKRO     1u /* NKRO keyboard + consumer, EP 0x82 IN 32 */
#define ITF_VENDOR   2u /* Topre vendor channel, EP 0x83 IN 64, EP 0x04 OUT 64 */
#define ITF_MOUSE    3u /* boot mouse, EP 0x85 IN 8 */
#define ITF_VIAL     4u /* Vial / VIA raw HID (RC1_VIAL), EP 0x86 IN 32, EP 0x07 OUT 64 */
#if defined(RC1_VIAL)
#define ITF_COUNT 5u
#else
#define ITF_COUNT 4u
#endif

const uint8_t *usb_desc_device(void);
const uint8_t *usb_desc_configuration(uint16_t *len);
const uint8_t *usb_desc_report(uint8_t itf, uint16_t *len);
/* String descriptor `index` as UTF-16LE with its 2-byte header in out[]; false = STALL. */
bool usb_desc_string(uint8_t index, uint16_t out[32]);

#endif /* RC1_USB_DESCRIPTORS_H */
