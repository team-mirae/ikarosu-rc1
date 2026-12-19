/*
 * Hand-off to Topre's updater (updater-handoff.md "E0 in our application", steps 6-8), and the safety net that
 * uses the same path without a host asking (firmware/README.md "Safety net").
 *
 * After the boot record says "update" (byte 2 = 1), every reset lands in Topre's updater in update mode, where
 * openrealforce or REALFORCE CONNECT can install any image. So once flash_boot_record_handoff() has verified,
 * nothing that follows can strand the keyboard: a fault or a watchdog reset still ends in the updater.
 *
 * SPDX-License-Identifier: MIT
 */
#include "cpu.h"
#include "platform.h"

#define DETACH_MS 50u /* at least 10 ms of disconnect before the reset (step 7) */

static bool s_pending;
static uint32_t s_t0;

void handoff_start(uint32_t now)
{
    if (!s_pending) {
        s_pending = true;
        s_t0 = now;
    }
}

bool handoff_pending(void) { return s_pending; }

void handoff_poll(uint32_t now)
{
    if (!s_pending || (uint32_t)(now - s_t0) < HANDOFF_DELAY_MS) {
        return;
    }
    board_usb_detach();
    delay_ms(DETACH_MS);
    cpu_system_reset();
}

/* No interrupts, no SysTick: a busy loop of roughly 50 ms at 80 MHz (about 1 s at 4 MHz), feeding the IWDG. */
static void busy_wait(void)
{
    for (volatile uint32_t i = 0; i < 1000000u; i++) {
        if ((i & 0xFFFu) == 0u) {
            iwdg_feed();
        }
    }
}

void handoff_emergency(void)
{
    cpu_irq_disable();
    board_usb_detach();
    iwdg_feed();
    (void)flash_boot_record_handoff(); /* if it fails, the reset below still re-enters the updater first */
    busy_wait();
    cpu_system_reset();
}
