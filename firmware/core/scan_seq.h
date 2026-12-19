/*
 * One channel slot of the EC matrix scan (ec-scan.md "One scan pass"): the exact order of pin writes and ADC
 * conversions, written against scan_io.h so the same code runs on the RC1 (platform/scan_io.h: GPIO BSRR/BRR and
 * ADC1) and in the host tests (tests/scan_io.h: a register model that checks levels at every conversion).
 *
 * scan_io.h provides scan_io_set/clr/bsrr(port, mask), scan_io_cell_start() (pacing before each cell) and
 * scan_io_convert() (settle after the strobe, one conversion, the 12-bit count).
 *
 * A pass is 16 slots, A0..A7 then B0..B7; the caller paces the slots 125 us apart (TIM7), so a pass takes 2 ms. The
 * scan never runs faster than that (REENGINEER.md "Conservative scan rate").
 *
 * SPDX-License-Identifier: MIT
 */
#ifndef RC1_SCAN_SEQ_H
#define RC1_SCAN_SEQ_H

#include <stdint.h>

#include "matrix.h"

/* Pins (ec-scan.md "Hardware interface", indicators.md 2). Ports are 0 = A, 1 = B, 2 = C. */
/* scan_io_convert() result when the ADC did not finish (a fault guard): the sample is skipped. */
#define SCAN_RAW_INVALID 0xFFFFu

#define SCAN_PORT_A 0u
#define SCAN_PORT_B 1u
#define SCAN_PORT_C 2u

#define SCAN_PA_FE1      (1u << 0)                                 /* PA0: front-end control 1, idle high */
#define SCAN_PA_DRIVE_ALL 0x00FAu                                  /* PA1, PA3-PA7: drive lines D0-D5, idle high */
#define SCAN_PC_FE2      (1u << 4)                                 /* PC4: front-end control 2, idle high */
#define SCAN_PC_SUPPLY   (1u << 15)                                /* PC15: key-sensing supply (power.md 2) */
#define SCAN_PC_SEL_A    (1u << 2)                                 /* PC2: multiplexer A select */
#define SCAN_PC_SEL_B    (1u << 13)                                /* PC13: multiplexer B select */
#define SCAN_PC_A0       (1u << 14)                                /* PC14: address bit 0 */
#define SCAN_PC_A1       (1u << 0)                                 /* PC0: address bit 1 */
#define SCAN_PC_A2       (1u << 1)                                 /* PC1: address bit 2 */
#define SCAN_PC_ADDR_ALL (SCAN_PC_A0 | SCAN_PC_A1 | SCAN_PC_A2)
#define SCAN_PB_LED_R    (1u << 11)                                /* status LED red: blanked every slot */
#define SCAN_PB_LED_G    (1u << 10)                                /* status LED green */
#define SCAN_PB_LED_B    (1u << 2)                                 /* status LED blue: blanked every slot */

/* GPIOA pin of drive line d (D0 = PA1, D1 = PA3 ... D5 = PA7). */
uint32_t scan_drive_mask(unsigned line);
/* GPIOC set mask of the address bits for channel address 0-7. */
uint32_t scan_addr_mask(unsigned addr);

/* Idle levels between passes and slots: drive lines, PA0 and PC4 high, both selects low, address 0. */
void scan_idle_pins(void);

/* Slot `channel` (0-15) of a pass: blank the LED's red and blue channels, measure every populated cell of the
 * channel (D0 first) into raw[cell index], then light the LED as `led_rgb` (core/led.h bits) until the next slot. */
void scan_slot(unsigned channel, uint16_t raw[MATRIX_CELLS], uint8_t led_rgb);

/* GPIOB BSRR word that shows `led_rgb` on PB11/PB10/PB2. */
uint32_t scan_led_bsrr(uint8_t led_rgb);

#endif /* RC1_SCAN_SEQ_H */
