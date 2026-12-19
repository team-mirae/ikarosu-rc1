/*
 * EC matrix scan, one channel slot. See scan_seq.h. Step numbers are ec-scan.md's ("Per channel slot", "Per
 * populated cell").
 *
 * SPDX-License-Identifier: MIT
 */
#include "scan_seq.h"

#include <stdbool.h>

#include "led.h"
#include "scan_io.h"

uint32_t scan_drive_mask(unsigned line)
{
    static const uint8_t PIN[MATRIX_LINES] = {1, 3, 4, 5, 6, 7};
    return 1u << PIN[line];
}

uint32_t scan_addr_mask(unsigned addr)
{
    uint32_t m = 0;
    if (addr & 1u) {
        m |= SCAN_PC_A0;
    }
    if (addr & 2u) {
        m |= SCAN_PC_A1;
    }
    if (addr & 4u) {
        m |= SCAN_PC_A2;
    }
    return m;
}

uint32_t scan_led_bsrr(uint8_t led_rgb)
{
    uint32_t set = 0, all = SCAN_PB_LED_R | SCAN_PB_LED_G | SCAN_PB_LED_B;
    if (led_rgb & LED_R) {
        set |= SCAN_PB_LED_R;
    }
    if (led_rgb & LED_G) {
        set |= SCAN_PB_LED_G;
    }
    if (led_rgb & LED_B) {
        set |= SCAN_PB_LED_B;
    }
    return set | ((all & ~set) << 16);
}

void scan_idle_pins(void)
{
    scan_io_bsrr(SCAN_PORT_C, (SCAN_PC_SEL_A | SCAN_PC_SEL_B | SCAN_PC_ADDR_ALL) << 16); /* selects low first */
    scan_io_bsrr(SCAN_PORT_A, SCAN_PA_DRIVE_ALL | SCAN_PA_FE1);
    scan_io_bsrr(SCAN_PORT_C, SCAN_PC_FE2);
}

void scan_slot(unsigned channel, uint16_t raw[MATRIX_CELLS], uint8_t led_rgb)
{
    /* Slot step 1: blank the LED's blue and red channels (A0.12 does this every slot; green is left alone). */
    scan_io_clr(SCAN_PORT_B, SCAN_PB_LED_R | SCAN_PB_LED_B);

    bool b = channel >= 8u;
    uint32_t sel = b ? (SCAN_PC_SEL_B | (SCAN_PC_SEL_A << 16)) : (SCAN_PC_SEL_A | (SCAN_PC_SEL_B << 16));
    uint32_t one = scan_addr_mask(channel & 7u), zero = SCAN_PC_ADDR_ALL & ~one;

    /* Slot steps 2-3: every populated cell, D0 first; empty channels (A1, A4) measure nothing. */
    for (unsigned i = matrix_first[channel]; i < matrix_first[channel + 1u]; i++) {
        scan_io_cell_start();                                          /* pacing: cells about 10 us apart */
        scan_io_bsrr(SCAN_PORT_C, sel);                                /* 1: select (one write: never both high) */
        scan_io_clr(SCAN_PORT_C, zero);                                /*    address bits that must be 0 */
        scan_io_set(SCAN_PORT_C, one);                                 /*    then those that must be 1 */
        scan_io_clr(SCAN_PORT_A, SCAN_PA_FE1);                         /* 2: PA0 low */
        scan_io_clr(SCAN_PORT_C, SCAN_PC_FE2);                         /* 3: PC4 low */
        scan_io_clr(SCAN_PORT_A, scan_drive_mask(matrix_cells[i].line)); /* 4: strobe */
        raw[i] = scan_io_convert();                                    /* 5: settle, ADSTART, EOC, DR */
        scan_io_set(SCAN_PORT_A, SCAN_PA_DRIVE_ALL);                   /* 6: all drive lines high, one write */
        scan_io_set(SCAN_PORT_C, SCAN_PC_FE2);                         /* 7: PC4 high */
        scan_io_set(SCAN_PORT_A, SCAN_PA_FE1);                         /* 8: PA0 high */
    }

    /* Between measurements the LED shows its colour (indicators.md 2.1: lit between slots). */
    scan_io_bsrr(SCAN_PORT_B, scan_led_bsrr(led_rgb));
}
