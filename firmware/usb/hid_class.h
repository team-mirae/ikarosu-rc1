/*
 * HID class driver for TinyUSB (usb.md 6), after ikarosu's firmware/usb/hid_class.c: one instance per interface
 * (0-3, and 4 = Vial in the Vial build; the interface number is the instance), GET_REPORT with real contents, and
 * the vendor and Vial OUT endpoints held off (NAK) while a reply waits, so every request gets exactly one reply in
 * order (vendor-protocol.md "Framing", usb.md 7.3).
 * Runs entirely in tud_task (main loop), so no locking.
 *
 * SPDX-License-Identifier: MIT
 */
#ifndef RC1_HID_CLASS_H
#define RC1_HID_CLASS_H

#include <stdbool.h>
#include <stdint.h>

#define HID_RTYPE_INPUT  1u
#define HID_RTYPE_OUTPUT 2u

bool hidc_ready(uint8_t itf);                               /* configured and the IN endpoint is free */
bool hidc_send(uint8_t itf, const void *buf, uint16_t len); /* start an IN transfer from `buf` (copied at once) */
void hidc_out_resume(uint8_t itf);                          /* re-arm a held-off OUT endpoint */

/* The control-transfer buffer: GET_REPORT / SET_REPORT data and the string descriptors. */
typedef union {
    uint8_t b[64];
    uint16_t h[32];
} hidc_ctrl_t;
extern hidc_ctrl_t hidc_ctrl;

/* ---- callbacks into the application (usb_app.c) ----------------------------------------------------------- */
/* Output data (interrupt OUT, or SET_REPORT). Return true to re-arm the OUT endpoint now, false to hold it off. */
bool usb_app_output(uint8_t itf, uint8_t report_id, uint8_t type, const uint8_t *buf, uint16_t len);
/* SET_REPORT must be STALLed now (no output report on this interface, or a vendor reply is waiting). */
bool usb_app_output_blocked(uint8_t itf);
/* GET_REPORT contents (report ID byte first where the interface uses IDs); 0 = STALL. */
uint16_t usb_app_get_report(uint8_t itf, uint8_t report_id, uint8_t type, uint8_t *buf, uint16_t max);
/* SET_PROTOCOL was accepted on `itf` (0 boot, 1 report). */
void usb_app_protocol(uint8_t itf, uint8_t protocol);
/* An IN transfer finished. */
void usb_app_in_complete(uint8_t itf);

#endif /* RC1_HID_CLASS_H */
