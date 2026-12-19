/*
 * USB device glue for the bring-up image: TinyUSB start-up and interrupt, descriptor callbacks, the class-driver
 * callbacks, and the vendor channel (core/vendor.c) wired to flash and to the hand-off. Keyboard, NKRO and mouse
 * reports are never sent in this image (usb.md 7.4; the bring-up image has no scan).
 *
 * SPDX-License-Identifier: MIT
 */
#include "usb_app.h"

#include <string.h>

#include "tusb.h"

#include "cpu.h"
#include "hid_class.h"
#include "platform.h"
#include "stm32l433_regs.h"
#include "usb_descriptors.h"
#include "vendor.h"

#define IRQ_PRIO_USB 1u

/* ---- vendor replies: a small FIFO, one reply per request, in order (vendor-protocol.md "Framing") ------------ */
#define REPLY_DEPTH 4u
static uint8_t s_reply[REPLY_DEPTH][VENDOR_REPORT_LEN];
static uint8_t s_head, s_count;
static bool s_sending;
static bool s_configured_once;
static uint8_t s_host_leds; /* SET_REPORT on interface 0: stored, unused (the RC1 has no lock LEDs) */
static uint16_t s_image_crc;

static void drop_replies(void)
{
    s_head = 0;
    s_count = 0;
    s_sending = false;
}

/* ---- start-up and interrupt ---------------------------------------------------------------------------------- */

void usb_app_init(uint16_t image_crc)
{
    s_image_crc = image_crc;
    vendor_init();
    clock_usb_on();
    board_usb_pins();
    nvic_set_priority(USB_FS_IRQ, IRQ_PRIO_USB);
    const tusb_rhport_init_t init = {.role = TUSB_ROLE_DEVICE, .speed = TUSB_SPEED_FULL};
    (void)tusb_init(0, &init); /* D+ pull-up on: the host sees the device attach */
}

void USB_IRQHandler(void);
void USB_IRQHandler(void) { tud_int_handler(0); }

uint32_t tusb_time_millis_api(void) { return millis(); }

/* ---- descriptors ---------------------------------------------------------------------------------------------- */

uint8_t const *tud_descriptor_device_cb(void) { return usb_desc_device(); }

uint8_t const *tud_descriptor_configuration_cb(uint8_t index)
{
    uint16_t len;
    (void)index;
    return usb_desc_configuration(&len);
}

uint16_t const *tud_descriptor_string_cb(uint8_t index, uint16_t langid)
{
    (void)langid; /* any language gets the same strings (usb.md 4.4) */
    return usb_desc_string(index, hidc_ctrl.h) ? hidc_ctrl.h : NULL;
}

/* ---- mount state -------------------------------------------------------------------------------------------- */

void tud_mount_cb(void)
{
    s_configured_once = true;
    drop_replies();
}

void tud_umount_cb(void) { drop_replies(); }

bool usb_app_configured_once(void) { return s_configured_once; }

usb_link_t usb_app_link(void)
{
    if (!tud_mounted()) {
        return USB_LINK_NOT_CONFIGURED;
    }
    return tud_suspended() ? USB_LINK_SUSPENDED : USB_LINK_CONFIGURED;
}

/* ---- class callbacks -------------------------------------------------------------------------------------------- */

bool usb_app_output(uint8_t itf, uint8_t report_id, uint8_t type, const uint8_t *buf, uint16_t len)
{
    (void)report_id;
    if (itf == ITF_KEYBOARD) {
        if (type == HID_RTYPE_OUTPUT && len >= 1u) {
            s_host_leds = buf[0];
        }
        return true;
    }
    if (itf != ITF_VENDOR) {
        return true;
    }
    if (s_count == REPLY_DEPTH) {
        return false; /* cannot happen while the OUT endpoint is held off and SET_REPORT is blocked */
    }
    uint8_t *slot = s_reply[(s_head + s_count) % REPLY_DEPTH];
    vendor_result_t r = vendor_handle(buf, len, slot);
    if (r == VENDOR_IGNORE) {
        return s_count == 0u;
    }
    s_count++;
    if (r == VENDOR_REPLY_THEN_HANDOFF) {
        handoff_start(millis()); /* the 5 s run from acceptance; the reply goes out well inside them */
    }
    return false; /* hold the OUT endpoint off until the replies have gone out */
}

bool usb_app_output_blocked(uint8_t itf)
{
    if (itf == ITF_NKRO || itf == ITF_MOUSE) {
        return true; /* no output report on these interfaces */
    }
    return itf == ITF_VENDOR && s_count == REPLY_DEPTH;
}

uint16_t usb_app_get_report(uint8_t itf, uint8_t report_id, uint8_t type, uint8_t *buf, uint16_t max)
{
    uint16_t n = 0;
    if (type != HID_RTYPE_INPUT) {
        return 0;
    }
    switch (itf) {
    case ITF_KEYBOARD: /* the current boot report: nothing held */
    case ITF_MOUSE:
        n = 8;
        memset(buf, 0, n);
        break;
    case ITF_NKRO:
        if (report_id == 1u) { /* ID + 1 constant byte + 232 bits */
            n = 31;
        } else if (report_id == 2u) { /* ID + 20 consumer bits + 4 padding */
            n = 4;
        } else {
            return 0;
        }
        memset(buf, 0, n);
        buf[0] = report_id;
        break;
    default:
        return 0; /* interface 2 answers by interrupt only */
    }
    return n < max ? n : max;
}

void usb_app_in_complete(uint8_t itf)
{
    if (itf != ITF_VENDOR || !s_sending) {
        return;
    }
    s_sending = false;
    s_head = (uint8_t)((s_head + 1u) % REPLY_DEPTH);
    s_count--;
    if (s_count == 0u) {
        hidc_out_resume(ITF_VENDOR);
    }
}

/* ---- main loop ---------------------------------------------------------------------------------------------- */

void usb_app_task(void)
{
    tud_task();
    if (s_count && !s_sending && hidc_ready(ITF_VENDOR)) {
        s_sending = hidc_send(ITF_VENDOR, s_reply[s_head], VENDOR_REPORT_LEN);
    }
}

/* ---- vendor hooks ------------------------------------------------------------------------------------------- */

const uint8_t *vendor_hook_identity(void) { return (const uint8_t *)(uintptr_t)IDENTITY_ADDR; }
const uint8_t *vendor_hook_boot_record_page(void) { return (const uint8_t *)(uintptr_t)BOOT_RECORD_PAGE; }
const uint8_t *vendor_hook_small_journal_page(void) { return (const uint8_t *)(uintptr_t)SMALL_JOURNAL_PAGE; }
uint16_t vendor_hook_image_crc(void) { return s_image_crc; }
bool vendor_hook_usb_mode(void) { return board_usb_power(); }
bool vendor_hook_e0_arm(void) { return flash_boot_record_handoff(); }
