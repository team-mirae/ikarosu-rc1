/*
 * USB device glue: TinyUSB start-up and interrupt, descriptor callbacks, the class-driver callbacks, the report
 * pipeline (core/report.c: keyboard on interface 0 or NKRO on interface 1 by interface 0's protocol, consumer on
 * interface 1), suspend/resume/remote wakeup (usb.md 10), and the vendor channel (core/vendor.c) wired to flash, the
 * live key records (core/calib.c) and the hand-off. The mouse interface never sends (usb.md 7.4).
 * Vial build (RC1_VIAL): interface 4 carries VIA/Vial requests (vial/vial.c), one reply per request in order, the
 * OUT endpoint held off until the reply has been handed to EP 0x86 (usb.md 7.3, as ikarosu's usb_task.c); the Vial
 * store's save runs here between requests (vial.md 7.4), and VIA 0B resets the MCU 10 ms later (vial.md 9).
 *
 * SPDX-License-Identifier: MIT
 */
#include "usb_app.h"

#include <string.h>

#include "tusb.h"
#include "device/dcd.h"

#include "bt_radio.h"
#include "calib.h"
#include "cpu.h"
#include "hid_class.h"
#include "platform.h"
#include "power_status.h"
#include "report.h"
#include "stm32l433_regs.h"
#include "usb_descriptors.h"
#include "vendor.h"
#if defined(RC1_VIAL)
#include "vial.h"
#include "vial_store.h"
#endif

#define IRQ_PRIO_USB 1u

/* ---- vendor replies: a small FIFO, one reply per request, in order (vendor-protocol.md "Framing") ------------ */
#define REPLY_DEPTH 4u
static uint8_t s_reply[REPLY_DEPTH][VENDOR_REPORT_LEN];
static uint8_t s_head, s_count;
static bool s_sending;
static bool s_configured_once;
static volatile bool s_host_seen;
static bool s_stopped; /* on battery: TinyUSB is not called */
static uint8_t s_host_leds; /* SET_REPORT on interface 0: stored, unused (the RC1 has no lock LEDs) */
static uint16_t s_image_crc;
static const uint8_t *s_bank;
static bool s_report_sending;   /* a keyboard/consumer IN transfer is in flight */
static bool s_wake_armed;       /* the host armed remote wakeup when it suspended us */

#if defined(RC1_VIAL)
#define VIAL_RESET_DELAY_MS 10u /* vial.md 9: after the reply would have gone, so the host's transfer completes */
static uint8_t s_vial_reply[VIAL_REPORT_LEN];
static bool s_vial_pending;    /* a Vial reply waits for EP 0x86 */
static bool s_vial_reset;      /* VIA 0B seen: reset at s_vial_reset_at + 10 ms */
static uint32_t s_vial_reset_at;

/* Hand a waiting reply to EP 0x86, then let the next request in. */
static void vial_flush(void)
{
    if (s_vial_pending && hidc_ready(ITF_VIAL) && hidc_send(ITF_VIAL, s_vial_reply, VIAL_REPORT_LEN)) {
        s_vial_pending = false;
        hidc_out_resume(ITF_VIAL);
    }
}
#endif

static void drop_replies(void)
{
    s_head = 0;
    s_count = 0;
    s_sending = false;
#if defined(RC1_VIAL)
    s_vial_pending = false; /* a new session never gets a stale reply */
#endif
}

/* ---- start-up and interrupt ---------------------------------------------------------------------------------- */

void usb_app_init(uint16_t image_crc, const uint8_t *bank, bool usb)
{
    s_bank = bank;
    s_image_crc = image_crc;
    vendor_init();
#if defined(RC1_NKRO)
    report_init(true);
#else
    report_init(false);
#endif
    s_stopped = !usb;
    if (!usb) {
        return;
    }
    clock_usb_on();
    board_usb_pins();
    nvic_set_priority(USB_FS_IRQ, IRQ_PRIO_USB);
    const tusb_rhport_init_t init = {.role = TUSB_ROLE_DEVICE, .speed = TUSB_SPEED_FULL};
    (void)tusb_init(0, &init); /* D+ pull-up on: the host sees the device attach */
}

void usb_app_stop(void)
{
    s_stopped = true;
    report_set_link(false);
    nvic_disable(USB_FS_IRQ);
    board_usb_detach();
    clock_usb_off();
    NVIC_ICPR(USB_FS_IRQ >> 5) = 1u << (USB_FS_IRQ & 31u);
}

/* TinyUSB's hook for every device event, in the interrupt or not. */
void tud_event_hook_cb(uint8_t rhport, uint32_t eventid, bool in_isr)
{
    (void)rhport;
    (void)in_isr;
    if (eventid == DCD_EVENT_SETUP_RECEIVED) {
        s_host_seen = true;
    }
}

bool usb_app_host_seen(void) { return s_host_seen; }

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
    s_report_sending = false;
    report_set_link(false);
    report_set_protocol(REPORT_PROTOCOL_REPORT); /* the default after SET_CONFIGURATION (nkro.md 5) */
    report_set_link(true);                       /* resync (usb.md 8.3) */
}

void tud_umount_cb(void)
{
    drop_replies();
    s_report_sending = false;
    report_set_link(false);
}

void tud_suspend_cb(bool remote_wakeup_en)
{
    s_wake_armed = remote_wakeup_en;
    report_set_link(false);
}

void tud_resume_cb(void)
{
    s_wake_armed = false;
    s_report_sending = false;
    report_set_link(tud_mounted()); /* resync: a key still held is reported */
}

void usb_app_key_pressed(void)
{
    if (!s_stopped && tud_suspended() && s_wake_armed) {
        (void)tud_remote_wakeup(); /* RESUME on the bus; the press itself is not queued */
    }
}

bool usb_app_configured_once(void) { return s_configured_once; }

usb_link_t usb_app_link(void)
{
    if (s_stopped || !tud_mounted()) {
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
#if defined(RC1_VIAL)
    if (itf == ITF_VIAL) {
        if (s_vial_pending || s_vial_reset) {
            return false; /* cannot happen while the OUT endpoint is held off and SET_REPORT is blocked */
        }
        if (type != HID_RTYPE_OUTPUT || len == 0u) {
            return true;
        }
        uint8_t req[VIAL_REPORT_LEN] = {0}; /* vial.md 2: a shorter request is zero-padded */
        memcpy(req, buf, len < VIAL_REPORT_LEN ? len : VIAL_REPORT_LEN);
        if (vial_handle(req, s_vial_reply, millis())) {
            s_vial_pending = true;
            vial_flush();
        } else {
            s_vial_reset = true; /* 0B: no reply; the OUT endpoint stays held off until the reset */
            s_vial_reset_at = millis();
        }
        return !s_vial_pending && !s_vial_reset;
    }
#endif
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
#if defined(RC1_VIAL)
    if (itf == ITF_VIAL) {
        return s_vial_pending || s_vial_reset;
    }
#endif
    return itf == ITF_VENDOR && s_count == REPLY_DEPTH;
}

uint16_t usb_app_get_report(uint8_t itf, uint8_t report_id, uint8_t type, uint8_t *buf, uint16_t max)
{
    uint16_t n = 0;
    if (type != HID_RTYPE_INPUT) {
        return 0;
    }
    switch (itf) {
    case ITF_KEYBOARD:
        return report_get(REPORT_ITF_KEYBOARD, 0u, buf, max);
    case ITF_NKRO:
        return report_get(REPORT_ITF_NKRO, report_id, buf, max);
    case ITF_MOUSE:
        n = 8;
        memset(buf, 0, n);
        break;
    default:
        return 0; /* interface 2 answers by interrupt only */
    }
    return n < max ? n : max;
}

void usb_app_protocol(uint8_t itf, uint8_t protocol)
{
    if (itf == ITF_KEYBOARD) {
        report_set_protocol(protocol); /* a change resyncs (nkro.md 5) */
        s_report_sending = false;
    }
}

void usb_app_in_complete(uint8_t itf)
{
    if (itf == ITF_KEYBOARD || itf == ITF_NKRO) {
        s_report_sending = false;
        return;
    }
#if defined(RC1_VIAL)
    if (itf == ITF_VIAL) {
        vial_flush();
        return;
    }
#endif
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
    if (s_stopped) {
        return;
    }
    tud_task();

    /* usb.md 8.2: one report per pass, removed from the queue only when the send was accepted. */
    uint8_t itf, buf[REPORT_MAX_LEN];
    uint16_t len;
    if (!s_report_sending && tud_mounted() && !tud_suspended() && report_peek(&itf, buf, &len)) {
        uint8_t usb_itf = itf == REPORT_ITF_NKRO ? ITF_NKRO : ITF_KEYBOARD;
        if (hidc_ready(usb_itf) && hidc_send(usb_itf, buf, len)) {
            s_report_sending = true;
            report_pop();
        }
    }

    if (s_count && !s_sending && hidc_ready(ITF_VENDOR)) {
        s_sending = hidc_send(ITF_VENDOR, s_reply[s_head], VENDOR_REPORT_LEN);
    }

#if defined(RC1_VIAL)
    vial_flush();
    uint32_t now = millis();
    /* vial.md 7.4: never inside a request; here, between requests, once no reply is waiting. */
    if (!s_vial_pending && vstore_due(now)) {
        (void)vstore_save((const uint8_t *)(uintptr_t)VIAL_STORE_PAGE);
    }
    if (s_vial_reset && (uint32_t)(now - s_vial_reset_at) >= VIAL_RESET_DELAY_MS) {
        radio_shutdown();        /* do not leave the Bluetooth module connected to a host */
        usb_app_vial_save_now(); /* an edit made just before 0B is kept */
        cpu_system_reset();      /* vial.md 4: a plain MCU reset, not the updater hand-off */
    }
#endif
}

void usb_app_vial_save_now(void)
{
#if defined(RC1_VIAL)
    if (vstore_pending()) {
        (void)vstore_save((const uint8_t *)(uintptr_t)VIAL_STORE_PAGE);
    }
#endif
}

/* ---- vendor hooks ------------------------------------------------------------------------------------------- */

const uint8_t *vendor_hook_identity(void) { return (const uint8_t *)(uintptr_t)IDENTITY_ADDR; }
const uint8_t *vendor_hook_boot_record_page(void) { return (const uint8_t *)(uintptr_t)BOOT_RECORD_PAGE; }
const uint8_t *vendor_hook_small_journal_page(void) { return (const uint8_t *)(uintptr_t)SMALL_JOURNAL_PAGE; }
uint16_t vendor_hook_image_crc(void) { return s_image_crc; }
const uint8_t *vendor_hook_settings_bank(void) { return s_bank; }
bool vendor_hook_usb_mode(void) { return board_usb_power(); }
void vendor_hook_live_block(uint8_t n, uint8_t out[RAM_BLOCK_LIVE_LEN]) { calib_c3_block(n, out); }
void vendor_hook_power(uint8_t out[RAM_BLOCK_POWER_LEN]) { power_status(out); }
bool vendor_hook_e0_arm(void) { return flash_boot_record_handoff(); }
