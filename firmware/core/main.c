/*
 * ikarosu-rc1 bring-up image (firmware/README.md): a super-loop, no RTOS.
 *
 * On USB power (PC6 low): power-up rail sequence, 80 MHz in voltage range 1, USB with A0.12's descriptors, the
 * vendor channel (01, 02, C1, C3, E0; everything else refused), the bring-up LED pattern, and the safety net:
 *   - USB not configured within 20 s of start  -> hand off to Topre's updater (E0 record, reset);
 *   - any fault or unexpected interrupt         -> the same (platform/startup.c);
 *   - the previous reset was the IWDG's         -> the same, at once;
 *   - USB power gone for 100 ms                 -> reset (we come back in battery mode).
 * On battery (PC6 high): LED off, rails in their power-down state, MSI 4 MHz, sleep (WFI) between 10 ms ticks;
 * when USB power appears, reset so we come back in USB mode.
 *
 * SPDX-License-Identifier: MIT
 */
#include <stdint.h>

#include "cpu.h"
#include "crc16.h"
#include "led.h"
#include "platform.h"
#include "stm32l433_regs.h"
#include "usb_app.h"
#include "rc1_version.h"

#define USB_CONFIGURE_DEADLINE_MS 20000u
#define POWER_DEBOUNCE_MS         100u
#define BOOT_SAMPLE_MS            20u

/* Found in the image by a dump or a hex editor: which build this is. */
__attribute__((section(".rodata.rc1_identity"), used)) const char rc1_identity[] =
    "ikarosu-rc1|C1HJ|bring-up|" RC1_VERSION_STRING;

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
    usb_app_init(image_crc);

    led_state_t led = LED_WAIT_HOST;
    uint32_t led_t0 = millis();
    uint32_t unplug_since = 0;
    bool unplugged = false;

    for (;;) {
        iwdg_feed();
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
                cpu_system_reset();
            }
        } else {
            unplugged = false;
        }
        handoff_poll(now);

        led_state_t want;
        if (handoff_pending()) {
            want = LED_HANDOFF;
        } else {
            switch (usb_app_link()) {
            case USB_LINK_CONFIGURED:
                want = LED_RUNNING;
                break;
            case USB_LINK_SUSPENDED:
                want = LED_OFF;
                break;
            default:
                want = LED_WAIT_HOST;
                break;
            }
        }
        if (want != led) {
            led = want;
            led_t0 = now;
        }
        board_led(led_pattern(led, now - led_t0), led != LED_OFF);

        cpu_wfi(); /* SysTick (1 ms) or USB wakes us */
    }
}
