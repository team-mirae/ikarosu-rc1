/*
 * ikarosu-rc1 0.5.0, "battery level on request" (firmware/README.md): a super-loop, no RTOS.
 *
 * On USB power (PC6 low): power-up rail sequence, 80 MHz in voltage range 1, USB with A0.12's descriptors (NKRO
 * build: interface 1 offset 31 = 02), the EC scan (one pass every 2 ms in TIM7's interrupt), calibration and edge
 * confirmation per pass, the keymap (the Vial store in page 99, else the default keymap of keys.md 4.0),
 * boot/NKRO/consumer reports, ANSI mode (core/keys.c, ansi.md), remote wakeup, Vial on interface 4 (no unlock
 * gate), the vendor channel
 * (01, 02, C1, C3 incl. live key blocks 0-127, E0; everything else refused), the LED pattern, the battery key
 * (a read-only gauge read on I2C2, then a 1 s flash; core/gauge.c), and the safety net:
 *   - USB not configured within 20 s of start  -> hand off to Topre's updater (E0 record, reset);
 *   - any fault or unexpected interrupt         -> the same (platform/startup.c);
 *   - the previous reset was the IWDG's         -> the same, at once;
 *   - USB power gone for 100 ms                 -> a pending Vial save is written, then reset (we come back in
 *                                                  battery mode).
 * On battery (PC6 high): LED off, rails in their power-down state, MSI 4 MHz, sleep (WFI) between 10 ms ticks;
 * when USB power appears, reset so we come back in USB mode.
 *
 * SPDX-License-Identifier: MIT
 */
#include <stdint.h>

#include "calib.h"
#include "cpu.h"
#include "crc16.h"
#include "gauge.h"
#include "keymap.h"
#include "keys.h"
#include "led.h"
#include "platform.h"
#include "stm32l433_regs.h"
#include "topre.h"
#include "usb_app.h"
#include "rc1_version.h"
#if defined(RC1_VIAL)
#include "vial_store.h"
#endif

#define USB_CONFIGURE_DEADLINE_MS 20000u
#define POWER_DEBOUNCE_MS         100u
#define BOOT_SAMPLE_MS            20u

/* Found in the image by a dump or a hex editor: which build this is. */
__attribute__((section(".rodata.rc1_identity"), used)) const char rc1_identity[] =
    "ikarosu-rc1|C1HJ|vial|" RC1_VERSION_STRING;

/* PC6 must read the same for BOOT_SAMPLE_MS in a row (1 ms steps) before we decide the mode. */
static bool usb_power_at_boot(void)
{
    bool v = board_usb_power();
    uint32_t t0 = millis();
    while ((uint32_t)(millis() - t0) < BOOT_SAMPLE_MS) {
        iwdg_feed();
        if (board_usb_power() != v) {
            v = !v;
            t0 = millis();
        }
    }
    return v;
}

/* A confirmed key edge from the calibration (core/calib.c) into the key engine. */
static void key_edge(uint8_t key, bool pressed)
{
    keys_edge(key, pressed);
    if (pressed) {
        usb_app_key_pressed();
    }
}

__attribute__((noreturn)) static void battery_idle(void)
{
    board_led(0, false);
    board_power_down_state();
    systick_start(clock_hclk(), 10u);
    uint32_t usb_since = 0;
    bool usb_seen = false;
    for (;;) {
        iwdg_feed();
        if (board_usb_power()) {
            if (!usb_seen) {
                usb_seen = true;
                usb_since = millis();
            } else if ((uint32_t)(millis() - usb_since) >= POWER_DEBOUNCE_MS) {
                cpu_system_reset(); /* plugged in: start again in USB mode */
            }
        } else {
            usb_seen = false;
        }
        cpu_wfi();
    }
}

int main(void)
{
    /* MSI 4 MHz from startup. Watchdog first: everything after this runs under it. */
    iwdg_start();
    bool iwdg_reset = reset_was_iwdg();
    board_gpio_init();
    systick_start(clock_hclk(), 1u);
    cpu_irq_enable();

    if (iwdg_reset) {
        handoff_emergency(); /* the last run hung: let the updater take over */
    }
    if (!usb_power_at_boot()) {
        battery_idle();
    }

    board_power_up();
    clock_to_80mhz();
    systick_start(clock_hclk(), 1u);
    uint16_t image_crc = crc16_mcrf4xx((const uint8_t *)(uintptr_t)APP_BASE, APP_SIZE);
    /* Topre's settings, read-only (flash-layout.md): the bank A0.12 would load, then the calibration inputs it
     * stores (parameters on the identity page, APC points and maps in the bank; stock values where absent). */
    const uint8_t *bank = topre_pick_bank((const uint8_t *)(uintptr_t)SETTINGS_BANK_A,
                                          (const uint8_t *)(uintptr_t)SETTINGS_BANK_B);
    iwdg_feed();
#if defined(RC1_VIAL)
    /* vial.md 7.3: the stored keymap over the defaults (a torn slot's ECC error is cleared by the NMI handler). */
    (void)vstore_load((const uint8_t *)(uintptr_t)VIAL_STORE_PAGE);
#else
    (void)keymap_reset_defaults();
#endif
    usb_app_init(image_crc, bank);
    topre_load_calibration((const uint8_t *)(uintptr_t)IDENTITY_ADDR, bank);
    keys_init();
    bool scanning = scan_start(); /* also starts the cycle counter the gauge's timeout uses */
    board_gauge_bus();
    gauge_init();
    uint32_t battery_seen = 0;
    uint16_t raw[MATRIX_CELLS];
    uint32_t pass_seen = 0;
    bool led_enabled = false;

    led_ctl_t led;
    led_ctl_init(&led, LED_WAIT_HOST, millis());
    uint32_t unplug_since = 0;
    bool unplugged = false;

    for (;;) {
        iwdg_feed();
        if (scanning && scan_take(raw, &pass_seen)) {
            /* every key, in key-index order, at the pass's time (learner steps every 4 ms of it); edges go to the
             * key engine and the queue */
            calib_pass(raw, pass_seen * SCAN_PASS_MS, key_edge);
        }
        usb_app_task();
        uint32_t now = millis();

        if (!usb_app_configured_once() && now >= USB_CONFIGURE_DEADLINE_MS && !handoff_pending()) {
            handoff_emergency();
        }
        if (!board_usb_power()) {
            if (!unplugged) {
                unplugged = true;
                unplug_since = now;
            } else if ((uint32_t)(now - unplug_since) >= POWER_DEBOUNCE_MS) {
                usb_app_vial_save_now(); /* on battery now: an edit from the last 500 ms is not lost */
                cpu_system_reset();
            }
        } else {
            unplugged = false;
        }
        handoff_poll(now);

        /* indicators.md 5.1: every press reads the gauge again; nothing is shown (or read) during a hand-off or
         * suspend. A read that fails leaves the LED as it is. */
        usb_link_t link = usb_app_link();
        uint32_t battery = keys_battery_presses();
        if (battery != battery_seen) {
            battery_seen = battery;
            if (!handoff_pending() && link != USB_LINK_SUSPENDED) {
                uint8_t colour = led_battery_colour(gauge_level());
                now = millis(); /* the read took up to 2 ms */
                led_ctl_flash(&led, colour, now);
            }
        }

        /* indicators.md 5: nothing shown once configured, except ANSI mode's cyan blink (ansi.md 8) and the battery
         * flash */
        led_state_t want = led_choose(handoff_pending(), link == USB_LINK_NOT_CONFIGURED,
                                      link == USB_LINK_SUSPENDED, keys_ansi());
        uint8_t rgb = led_ctl_update(&led, want, keys_ansi_entries(), now);
        bool lit = led_ctl_active(&led);
        if (scanning) {
            scan_set_led(rgb); /* shown between the scan's slots */
            if (led_enabled != lit) {
                led_enabled = lit;
                board_led_enable(led_enabled);
            }
        } else {
            board_led(rgb, lit);
        }

        cpu_wfi(); /* TIM7 (125 us), SysTick (1 ms) or USB wakes us */
    }
}
