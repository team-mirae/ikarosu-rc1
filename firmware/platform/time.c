/*
 * SysTick time base, the independent watchdog and the reset flags (platform.md "Faults and watchdog").
 *
 * SPDX-License-Identifier: MIT
 */
#include "cpu.h"
#include "platform.h"
#include "stm32l433_regs.h"

static volatile uint32_t s_ms;
static uint32_t s_tick_ms = 1u;

void SysTick_Handler(void);
void SysTick_Handler(void) { s_ms += s_tick_ms; }

uint32_t millis(void) { return s_ms; }

void systick_start(uint32_t hclk, uint32_t tick_ms)
{
    SYST_CSR = 0u;
    s_tick_ms = tick_ms;
    SYST_RVR = hclk / 1000u * tick_ms - 1u; /* 79999 at 80 MHz, 1 ms */
    SYST_CVR = 0u;
    SHPR3 = (SHPR3 & 0x00FFFFFFu) | (0xF0u << 24); /* lowest priority */
    SYST_CSR = SYST_CSR_CLKSOURCE | SYST_CSR_TICKINT | SYST_CSR_ENABLE;
}

void delay_ms(uint32_t ms)
{
    uint32_t t0 = millis();
    while ((uint32_t)(millis() - t0) < ms) {
        iwdg_feed();
        cpu_wfi();
    }
}

static void iwdg_set(uint32_t prescaler, uint32_t reload)
{
    IWDG_KR = 0xCCCCu; /* start (turns LSI on), or no effect when it runs */
    IWDG_KR = 0x5555u; /* unlock PR/RLR */
    IWDG_PR = prescaler;
    IWDG_RLR = reload;
    for (uint32_t n = 0; IWDG_SR != 0u && n < 1000000u; n++) {
    }
    IWDG_KR = 0xAAAAu;
}

void iwdg_start(void) { iwdg_set(4u, 2000u); }     /* LSI / 64 = 500 Hz: 4 s */
void iwdg_start_slow(void) { iwdg_set(6u, 4095u); } /* LSI / 256 = 125 Hz: about 32 s */

void iwdg_feed(void) { IWDG_KR = 0xAAAAu; }

bool reset_was_iwdg(void)
{
    bool iwdg = (RCC_CSR & RCC_CSR_IWDGRSTF) != 0u;
    RCC_CSR |= RCC_CSR_RMVF;
    return iwdg;
}
