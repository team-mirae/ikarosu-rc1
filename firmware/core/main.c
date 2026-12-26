/*
 * ikarosu-rc1 0.7.3, "power button" (firmware/README.md): a super-loop, no RTOS.
 *
 * Start: on battery (PC6 high) the keyboard is off (platform/power.c, STOP2) until the power button is pressed; with
 * USB power, or after the button, the power-up rail sequence and 80 MHz in voltage range 1. Then the EC scan (one pass
 * every 2 ms in TIM7's interrupt), calibration and edge confirmation per pass, the keymap (the Vial store in page 99,
 * else the defaults), ANSI mode, the battery key, and Bluetooth (core/bt_radio.c). With USB power also USB with A0.12's
 * descriptors, Vial, the vendor channel, remote wakeup, and charging (core/charger.c).
 *
 * USB unplugged for 100 ms: with Bluetooth as the output USB is switched off and typing goes on; with USB as the
 * output the keyboard powers off. USB plugged in: a reset into USB mode, which reconnects Bluetooth if it was in use.
 * Every power-off on battery is a reset too (it starts "off" as above). With USB power the button switches off softly:
 * no keys, no Bluetooth, no LED, but USB, charging and the way into the updater go on. Nothing switches off by itself
 * for being idle.
 *
 * Safety net (all of it ends in Topre's updater, where stock can be put back):
 *   - a USB host talks to us but does not configure us within 20 s (a charger never talks, so it does not count);
 *   - any fault or unexpected interrupt (platform/startup.c);
 *   - the previous reset was the IWDG's (except its regular one while off, platform/power.c);
 *   - the power button held for 10 s with USB power.
 *
 * SPDX-License-Identifier: MIT
 */
#include <stdint.h>

#include "bt_radio.h"
#include "button.h"
#include "calib.h"
#include "charger.h"
#include "cpu.h"
#include "crc16.h"
#include "gauge.h"
#include "keymap.h"
#include "keys.h"
#include "led.h"
#include "platform.h"
#include "power_status.h"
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
#define GAUGE_USB_MS              1000u  /* the charger needs a reading a second */
#define GAUGE_BATTERY_MS          60000u
#define NAP_AFTER_MS              3000u  /* no key for this long: naps between scans (battery only) */

static bool s_battery;          /* running without USB power */
static uint32_t s_activity;     /* the last key, button or new link */
static bool s_key_pressed;
static gauge_sample_t s_gauge;
static bool s_off; /* switched off with USB power */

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
    if (s_off) {
        return;
    }
    keys_edge(key, pressed);
    s_activity = millis();
    if (pressed) {
        s_key_pressed = true;
        if (!radio_is_output()) {
            usb_app_key_pressed(); /* typing over Bluetooth does not wake the USB host */
        }
    }
}

void power_status(uint8_t out[16])
{
    uint32_t min = charger_minutes();
    out[0] = 1u;
    out[1] = (uint8_t)((s_battery ? 0u : 1u) | (s_gauge.valid ? 2u : 0u) | (charger_io_enabled() ? 4u : 0u) |
                       (charger_io_is_fast() ? 8u : 0u));
    out[2] = (uint8_t)charger_state();
    out[3] = s_gauge.level;
    out[4] = (uint8_t)((uint16_t)s_gauge.current >> 8);
    out[5] = (uint8_t)s_gauge.current;
    out[6] = (uint8_t)s_gauge.temp;
    out[7] = (uint8_t)charger_why();
    out[8] = (uint8_t)(min >> 8);
    out[9] = (uint8_t)min;
    out[10] = radio_slot();
    out[11] = (uint8_t)radio_failures();
    out[12] = 0u;
    out[13] = 0u;
    out[14] = radio_last_slot();
    out[15] = s_off ? 1u : 0u;
}

/* Through a reset: we come back in power_off_wait(), or in USB mode if the cable is there by then. */
__attribute__((noreturn)) static void power_off(void)
{
    radio_shutdown(); /* the battery would go on feeding a connected module */
    usb_app_vial_save_now();
    power_save_slot(radio_last_slot(), false);
    cpu_system_reset();
}

/* Off with USB power: every key released, Bluetooth idle; ANSI mode ends as at any start. */
static void switch_off(uint32_t now)
{
    for (unsigned k = 0; k < KEY_COUNT; k++) {
        keys_edge((uint8_t)k, false);
    }
    keys_init();
    radio_function(KC_USB, now);
    s_off = true;
}

int main(void)
{
    /* MSI 4 MHz from startup. */
    bool iwdg_reset = reset_was_iwdg();
    if (power_was_off()) {
        iwdg_reset = false; /* the 32 s wake-up from "off", not a hang */
    }
    board_gpio_init();
    systick_start(clock_hclk(), 1u);
    cpu_irq_enable();
    if (iwdg_reset) {
        iwdg_start();
        handoff_emergency(); /* the last run hung: let the updater take over */
    }
    s_battery = !usb_power_at_boot();
    if (s_battery) {
        power_off_wait(); /* returns when the power button is pressed */
    }
    iwdg_start(); /* everything after this runs under it */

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
    usb_app_init(image_crc, bank, !s_battery);
    topre_load_calibration((const uint8_t *)(uintptr_t)IDENTITY_ADDR, bank);
    keys_init();
    charger_init();
    bool scanning = scan_start(); /* also starts the cycle counter the gauge and the radio use */
    board_gauge_bus();
    gauge_init();
    radio_init(bank ? &bank[TOPRE_BANK_NAME] : NULL);
    radio_set_usb_power(!s_battery);
    bool resume;
    uint8_t saved_slot = power_saved_slot(&resume);
    radio_set_last_slot(saved_slot);
    power_save_slot(saved_slot, false); /* "resume" counts once */
    if (s_battery || resume) {
        radio_reconnect(millis());
    }
    button_init(millis());

    uint16_t raw[MATRIX_CELLS];
    uint32_t pass_seen = 0;
    bool fresh_pass = false, led_enabled = false;
    uint32_t battery_seen = 0, links_seen = 0;
    uint32_t usb_since = 0;  /* a host has been waiting for us on USB since */
    uint32_t power_t0 = 0;   /* PC6 has disagreed with s_battery since */
    bool power_change = false;
    uint32_t gauge_t0 = millis() - GAUGE_BATTERY_MS; /* read at once */
    bool off_pending = false; /* the yellow light before a power-off */
    uint32_t off_t0 = 0;
    bool off_radio = false;   /* Bluetooth was in use when we were switched off with USB power */
    bool on_press = false;    /* this press switched us on: holding it on does not switch off again */
    bool was_radio = false;         /* Bluetooth was the output a pass ago */
    bool quiet_connect = s_battery; /* reconnecting because we were switched on: no blue blinks */
    led_ctl_t led;
    led_ctl_init(&led, LED_OFF, millis());
    if (s_battery) {
        led_ctl_power_on(&led, millis()); /* the button switched us on */
    }
    s_activity = millis();

    for (;;) {
        iwdg_feed();
        s_key_pressed = false;
        if (scanning && scan_take(raw, &pass_seen)) {
            /* every key, in key-index order, at the pass's time (learner steps every 4 ms of it); edges go to the
             * key engine and the queue */
            calib_pass(raw, pass_seen * SCAN_PASS_MS, key_edge);
            fresh_pass = true;
        }
        usb_app_task();
        uint32_t now = millis();
        bool usb_power = board_usb_power();

        /* ---- output (USB or Bluetooth) ---- */
        uint16_t out_key = keys_take_output_key(); /* none while off: no key gets that far */
        if (s_key_pressed && radio_is_idle() && !off_pending) {
            radio_reconnect(now); /* power.md 7.3: any key reconnects */
        }
        if (out_key && !handoff_pending()) {
            radio_function(out_key, now); /* KC_BT_SLOT is the LED's, below */
        }
        if (handoff_pending() && radio_is_output()) {
            radio_function(KC_USB, now); /* the updater does not know the module: leave it idle */
        }
        radio_task(now);
        if (radio_last_slot() != saved_slot) {
            saved_slot = radio_last_slot();
            power_save_slot(saved_slot, false);
        }

        /* ---- safety net ---- */
        if (radio_is_output() || s_battery || !usb_app_host_seen()) {
            usb_since = now;
        }
        if (!usb_app_configured_once() && (uint32_t)(now - usb_since) >= USB_CONFIGURE_DEADLINE_MS &&
            !handoff_pending()) {
            handoff_emergency();
        }
        handoff_poll(now);

        /* ---- USB power comes and goes ---- */
        if (usb_power != s_battery) {
            power_change = false;
        } else if (!power_change) {
            power_change = true;
            power_t0 = now;
        } else if ((uint32_t)(now - power_t0) >= POWER_DEBOUNCE_MS && !handoff_pending()) {
            power_change = false;
            if (s_battery) { /* plugged in */
                bool again = !radio_is_idle();
                radio_shutdown();
                power_save_slot(radio_last_slot(), again);
                cpu_system_reset();
            }
            usb_app_vial_save_now(); /* an edit from the last 500 ms is not lost */
            if (!radio_is_output()) {
                power_off(); /* it was typing over USB (power.md 5.4) */
            }
            usb_app_stop();
            s_battery = true;
            radio_set_usb_power(false);
            s_activity = now;
        }

        /* ---- gauge and charging ---- */
        charger_task(usb_power && !s_battery && !handoff_pending(), now);
        if ((uint32_t)(now - gauge_t0) >= (s_battery ? GAUGE_BATTERY_MS : GAUGE_USB_MS)) {
            gauge_t0 = now;
            gauge_sample(&s_gauge);
            now = millis();
            if (usb_power && !s_battery && !handoff_pending()) {
                charger_sample(&s_gauge, now);
            }
            if (s_gauge.valid) { /* bluetooth.md 5.6 */
                radio_battery(charger_state() == CHARGER_FULL ? 100u : s_gauge.level);
            }
        }

        /* ---- power button ---- */
        switch (button_update(board_button(), now)) {
        case BUTTON_PRESSED:
            /* it switches on and off, nothing else: a short press while on does nothing */
            on_press = s_off;
            if (s_off) {
                s_off = false;
                s_activity = now;
                led_ctl_power_on(&led, now);
                if (off_radio) {
                    radio_reconnect(now);
                    quiet_connect = true;
                }
            }
            break;
        case BUTTON_HELD_2S:
            if (!on_press && !handoff_pending()) {
                led_ctl_power_off(&led, now);
                off_pending = true;
                off_t0 = now;
            }
            break;
        case BUTTON_HELD_10S:
            if (!s_battery) {
                handoff_emergency(); /* the way back to stock that needs no USB host */
            }
            break;
        default:
            break;
        }
        if (off_pending && (uint32_t)(now - off_t0) >= LED_POWER_OFF_MS) {
            off_pending = false;
            if (s_battery) {
                power_off();
            }
            off_radio = radio_is_output();
            switch_off(now);
            battery_seen = keys_battery_presses();
        }

        /* ---- LED ---- */
        /* indicators.md 5.1: every press reads the gauge again; nothing is shown (or read) during a hand-off or
         * suspend. A read that fails leaves the LED as it is. */
        usb_link_t link = usb_app_link();
        uint32_t battery = keys_battery_presses();
        if (battery != battery_seen) {
            battery_seen = battery;
            if (!handoff_pending() && (radio_is_output() || link != USB_LINK_SUSPENDED)) {
                uint8_t level = gauge_level();
                now = millis(); /* the read took up to 2 ms */
                led_ctl_flash(&led, led_battery_colour(level), now);
                radio_battery(level);
            }
        }
        if (radio_connections() != links_seen) { /* bluetooth.md 5.6 (a): the level at every new link */
            links_seen = radio_connections();
            radio_battery(gauge_level());
            now = millis();
            s_activity = now;
        }
        if (out_key == KC_BT_SLOT) {
            led_ctl_slot(&led, radio_slot(), now);
        }
        /* Switched to USB, by Fn + 5 / Fn + 0 (also when it was USB already) or because Bluetooth gave up. */
        if (!radio_is_output() && !s_off && !s_battery && (was_radio || out_key == KC_USB)) {
            led_ctl_usb(&led, now);
        }
        was_radio = radio_is_output();

        /* indicators.md 5: nothing shown once configured, except ANSI mode's cyan blink (ansi.md 8) and the flashes.
         * Magenta only when a host is there: on a charger nothing is waiting for us. */
        led_state_t blue = radio_led();
        if (out_key || blue < LED_BT_CONNECT_1 || blue > LED_BT_CONNECT_4) {
            quiet_connect = false; /* connected, idle, waiting to pair, or the user chose something */
        } else if (quiet_connect) {
            blue = LED_OFF;
        }
        led_state_t want = s_off && !handoff_pending() ? LED_OFF
                           : radio_is_output()
                               ? led_choose_radio(handoff_pending(), blue, keys_ansi())
                               : led_choose(handoff_pending(), link == USB_LINK_NOT_CONFIGURED && usb_app_host_seen(),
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

        /* power.md 6.2: on battery with nothing to do, 20 ms of sleep, then one look at every key. */
        if (s_battery && scanning && fresh_pass && !off_pending && !lit && !power_change &&
            (uint32_t)(now - s_activity) >= NAP_AFTER_MS && calib_quiet() && radio_quiet() && !button_busy()) {
            fresh_pass = false;
            power_nap();
        } else {
            cpu_wfi(); /* TIM7 (125 us), SysTick (1 ms) or USB wakes us */
        }
    }
}
