/*
 * Platform services (platform.md, ec-scan.md, flash-layout.md, updater-handoff.md, power.md,
 * indicators.md).
 *
 * SPDX-License-Identifier: MIT
 */
#ifndef RC1_PLATFORM_H
#define RC1_PLATFORM_H

#include <stdbool.h>
#include <stdint.h>

#include "matrix.h"

/* ---- clocks (clock.c, platform.md "Clocks") --------------------------------------------------------------- */
void clock_to_msi(void);    /* from any state: SYSCLK = MSI 4 MHz, PLL off. Safe at entry (no reset state assumed) */
void clock_to_80mhz(void);  /* range 1, 4 wait states, MSI 4 MHz -> PLL 80 MHz, APB1 /4, APB2 /16 */
void clock_usb_on(void);    /* HSI48 on as the 48 MHz clock, CRS trimming on USB SOF */
uint32_t clock_hclk(void);

/* ---- time base and watchdog (clock.c) -------------------------------------------------------------------- */
void systick_start(uint32_t hclk, uint32_t tick_ms);
uint32_t millis(void);
void delay_ms(uint32_t ms); /* interrupts on; feeds the IWDG */
void iwdg_start(void);      /* LSI / 64, reload 2000: about 4 s */
void iwdg_feed(void);
bool reset_was_iwdg(void);  /* RCC_CSR IWDGRSTF; clears every reset flag */

/* ---- board (board.c) ------------------------------------------------------------------------------------- */
void board_gpio_init(void);       /* A0.12's boot-time pin state: listed outputs low, PA15 high, inputs */
bool board_usb_power(void);       /* PC6 low = USB power present (power.md 2) */
void board_power_up(void);        /* PB15 high, PB0 low, 60 ms, PB12 high (platform.md power-up order) */
void board_power_down_state(void);/* PB0 high, PB12 low, PB15 low (power.md 6.4 power-down end state) */
void board_led(uint8_t rgb, bool active); /* channels (core/led.h), PC8/PB1 enable while a pattern is active */
void board_led_enable(bool active);       /* PC8/PB1 only: the scan drives the channels while it runs */
void board_gauge_bus(void);       /* I2C2 clock (PCLK1), PB13/PB14 AF4 open drain (power.md 4.5); then gauge_init() */
void board_bt_spi_pins(void);     /* PB3/PB4/PB5 AF5 (bluetooth.md 3) */
void board_usb_pins(void);        /* PA11/PA12 AF10 */
void board_usb_detach(void);      /* clear the D+ pull-up if the USB peripheral is clocked */

/* ---- EC scan (scan.c, ec-scan.md) ------------------------------------------------------------------------ */
/* Key-sensing supply, idle pins, ADC1, then TIM7 starts one channel slot every 125 us (a pass every 2 ms). False if
 * the ADC did not become ready (no scan then; USB and the vendor channel still run). */
bool scan_start(void);
/* One pass every SCAN_PASS_MS (16 slots of 125 us; ec-scan.md "Our scan rate", calibration.md F1). Pass numbers
 * count passes since scan_start(), so pass number x SCAN_PASS_MS is the pass's time in ms (calib_pass). */
#define SCAN_PASS_MS 2u
/* Copy the latest finished pass (matrix_cells order) if it is newer than *seen; *seen = its pass number. */
bool scan_take(uint16_t raw[MATRIX_CELLS], uint32_t *seen);
void scan_set_led(uint8_t rgb); /* shown between slots; red and blue are blanked during every slot */
bool scan_running(void);
uint32_t scan_passes(void);
uint32_t scan_adc_timeouts(void);

/* ---- flash (flash.c, flash-layout.md) -------------------------------------------------------------------- */
/* E0 boot record: safe append to page 97 with byte 2 = 1, read back and verify (updater-handoff.md steps 2-4).
 * Masks interrupts itself. Besides the Vial store's page 99 (vstore_hook_erase/program, vial/vial_store.h), the
 * only flash write this image makes. */
bool flash_boot_record_handoff(void);
/* NMI ECC recovery (platform.md "Faults"): program a double word in page 97 or 99 (the two pages we write) to zero,
 * which invalidates the record holding it. False elsewhere. */
bool flash_zero_dword_recover(uint32_t addr);

/* ---- hand-off to Topre's updater (handoff.c) ------------------------------------------------------------- */
#define HANDOFF_DELAY_MS 5000u
void handoff_start(uint32_t now);  /* E0 replied: count down the hand-off delay */
bool handoff_pending(void);
void handoff_poll(uint32_t now);   /* after the delay: detach, wait, reset */
__attribute__((noreturn)) void handoff_emergency(void); /* safety net: arm the updater and reset now */

#endif /* RC1_PLATFORM_H */
