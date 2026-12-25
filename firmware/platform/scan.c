/*
 * The EC scan on the RC1 (ec-scan.md "Peripheral set-up for the scan", "Scan rate and latency"): ADC1 on PC3
 * (channel 4), TIM7 at 8 kHz, one channel slot per update interrupt (core/scan_seq.c), so one pass of 16 slots every
 * 2.000 ms, never faster (REENGINEER.md "Conservative scan rate"). Each finished pass goes into one of two buffers;
 * the main loop takes the latest one with scan_take() and runs the calibration on it.
 *
 * Timing choices where the spec leaves an open question (firmware/QUESTIONS.md):
 *   - strobe edge to ADSTART: SCAN_SETTLE_CYCLES (1.0 us at 80 MHz; A0.12 runs about 50 instructions there, the
 *     real delay is ec-scan.md open question 1, likely 0.5-1.5 us);
 *   - cells of one channel start SCAN_CELL_CYCLES apart (10 us), about A0.12's pace (850 instructions a cell), so
 *     the front end idles between measurements as long as it does on stock.
 *
 * SPDX-License-Identifier: MIT
 */
#include <string.h>

#include "cpu.h"
#include "platform.h"
#include "scan_io.h"
#include "scan_seq.h"
#include "stm32l433_regs.h"

#define SCAN_SETTLE_CYCLES 80u   /* 1.0 us at 80 MHz */
#define SCAN_CELL_CYCLES   800u  /* 10 us at 80 MHz */
#define SCAN_EOC_TRIES     2000u /* a conversion takes about 15 ADC clocks; this is a fault guard only */
#define IRQ_PRIO_SCAN      0u    /* above USB (1): nothing interrupts a measurement */

static uint16_t s_raw[2][MATRIX_CELLS];
static volatile uint8_t s_write, s_ready;
static volatile uint32_t s_passes;
static volatile uint8_t s_led;
static volatile uint32_t s_timeouts;
static uint8_t s_slot;
static uint32_t s_cell_t0;
static bool s_running;
static volatile uint8_t s_skip; /* passes to throw away after a pause */

/* ---- scan_io.h on the RC1 -------------------------------------------------------------------------------- */

void scan_io_cell_start(void)
{
    while ((uint32_t)(DWT_CYCCNT - s_cell_t0) < SCAN_CELL_CYCLES) {
    }
    s_cell_t0 = DWT_CYCCNT;
}

uint16_t scan_io_convert(void)
{
    uint32_t t0 = DWT_CYCCNT;
    while ((uint32_t)(DWT_CYCCNT - t0) < SCAN_SETTLE_CYCLES) {
    }
    ADC_CR = ADC_CR_ADVREGEN | ADC_CR_ADSTART; /* ADEN and ADSTART are set-only: writing 0 there does nothing */
    for (uint32_t n = 0; (ADC_ISR & ADC_ISR_EOC) == 0u; n++) {
        if (n >= SCAN_EOC_TRIES) {
            s_timeouts++;
            return SCAN_RAW_INVALID;
        }
    }
    return (uint16_t)(ADC_DR & 0x0FFFu); /* reading DR clears EOC */
}

/* ---- set-up ----------------------------------------------------------------------------------------------- */

static bool adc_start(void)
{
    RCC_CCIPR = (RCC_CCIPR & ~RCC_CCIPR_ADCSEL_Msk) | RCC_CCIPR_ADCSEL_SYSCLK; /* ADC clock = SYSCLK */
    RCC_AHB2ENR |= RCC_AHB2_ADC;
    (void)RCC_AHB2ENR;
    ADC_CCR = 0u;                /* CKMODE 00 (the RCC clock), no prescaler */
    ADC_CR = 0u;                 /* out of deep power-down */
    ADC_CR = ADC_CR_ADVREGEN;    /* regulator on; needs 20 us */
    delay_ms(1u);
    ADC_CFGR = ADC_CFGR_AUTDLY;  /* 12-bit, right-aligned, single, software trigger */
    ADC_SMPR1 = 0u;              /* 2.5 cycles */
    ADC_SQR1 = 4u << 6;          /* one conversion, channel 4 (PC3) */
    ADC_DIFSEL = 0u;
    ADC_IER = 0u;
    ADC_ISR = ADC_ISR_ADRDY;     /* write 1 to clear */
    ADC_CR = ADC_CR_ADVREGEN | ADC_CR_ADEN;
    uint32_t t0 = millis();
    while ((ADC_ISR & ADC_ISR_ADRDY) == 0u) {
        if ((uint32_t)(millis() - t0) > 10u) {
            return false;
        }
    }
    return true;
}

bool scan_start(void)
{
    /* DWT cycle counter for the settle and pacing delays. */
    DEMCR |= DEMCR_TRCENA;
    DWT_CYCCNT = 0u;
    DWT_CTRL |= DWT_CTRL_CYCCNTENA;

    /* Key-sensing supply on (platform.md: PC15 high from the end of the power-up sequence), idle levels. */
    scan_io_set(SCAN_PORT_C, SCAN_PC_SUPPLY);
    scan_idle_pins();

    if (!adc_start()) {
        return false;
    }

    s_write = 0u;
    s_ready = 0u;
    s_passes = 0u;
    s_slot = 0u;
    s_cell_t0 = DWT_CYCCNT - SCAN_CELL_CYCLES;

    /* TIM7: 40 MHz timer clock (APB1 /4 doubled), PSC 39, ARR 124: one update every 125 us. */
    RCC_APB1ENR1 |= RCC_APB1R1_TIM7;
    (void)RCC_APB1ENR1;
    TIM7_CR1 = TIM_CR1_URS;
    TIM7_PSC = 39u;
    TIM7_ARR = 124u;
    TIM7_EGR = TIM_EGR_UG; /* load PSC; URS keeps UG from raising UIF */
    TIM7_SR = 0u;
    TIM7_DIER = TIM_DIER_UIE;
    nvic_set_priority(TIM7_IRQ, IRQ_PRIO_SCAN);
    nvic_enable(TIM7_IRQ);
    TIM7_CR1 = TIM_CR1_URS | TIM_CR1_CEN;
    s_running = true;
    return true;
}

void TIM7_IRQHandler(void);
void TIM7_IRQHandler(void)
{
    TIM7_SR = 0u;
    scan_slot(s_slot, s_raw[s_write], s_led);
    if (++s_slot == MATRIX_CHANNELS) {
        s_slot = 0u;
        if (s_skip) {
            s_skip--;
            return;
        }
        s_ready = s_write;
        s_write ^= 1u;
        s_passes++;
    }
}

bool scan_take(uint16_t raw[MATRIX_CELLS], uint32_t *seen)
{
    if (!s_running || s_passes == *seen) {
        return false;
    }
    uint32_t primask = cpu_irq_save();
    memcpy(raw, s_raw[s_ready], sizeof s_raw[0]);
    *seen = s_passes;
    cpu_irq_restore(primask);
    return true;
}

/* power.md 6.2: the sensing supply off (PC15, PA0, PC4 low) and no slots until scan_resume(). */
void scan_pause(void)
{
    if (!s_running) {
        return;
    }
    TIM7_CR1 = TIM_CR1_URS;
    TIM7_SR = 0u;
    cpu_dsb();
    NVIC_ICPR(TIM7_IRQ >> 5) = 1u << (TIM7_IRQ & 31u);
    scan_io_clr(SCAN_PORT_A, SCAN_PA_FE1);
    scan_io_clr(SCAN_PORT_C, SCAN_PC_FE2 | SCAN_PC_SUPPLY);
}

/* The first pass (2 ms) after the supply is back is not used. */
void scan_resume(void)
{
    if (!s_running) {
        return;
    }
    scan_io_set(SCAN_PORT_C, SCAN_PC_SUPPLY);
    scan_idle_pins();
    s_slot = 0u;
    s_skip = 1u;
    s_cell_t0 = DWT_CYCCNT - SCAN_CELL_CYCLES;
    TIM7_CNT = 0u;
    TIM7_CR1 = TIM_CR1_URS | TIM_CR1_CEN;
}

void scan_set_led(uint8_t rgb) { s_led = rgb; }
bool scan_running(void) { return s_running; }
uint32_t scan_passes(void) { return s_passes; }
uint32_t scan_adc_timeouts(void) { return s_timeouts; }
