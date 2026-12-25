/*
 * Clock tree (platform.md "Clocks"): MSI range 6 (4 MHz) -> PLL M 1, N 40, R 2 -> SYSCLK 80 MHz, AHB /1, APB1 /4,
 * APB2 /16, 4 flash wait states, prefetch on, and HSI48 for USB. Unlike A0.12 the core stays in voltage range 1
 * whenever SYSCLK is above 26 MHz (A0.12's range 2 at 80 MHz is out of spec; platform.md finding), and CRS trims
 * HSI48 on USB SOF. Nothing assumes the state Topre's updater leaves (platform.md "Reset and what the application
 * can expect on entry").
 *
 * SPDX-License-Identifier: MIT
 */
#include "cpu.h"
#include "platform.h"
#include "stm32l433_regs.h"

static uint32_t s_hclk = 4000000u;

uint32_t clock_hclk(void) { return s_hclk; }

void clock_to_msi(void)
{
    RCC_CIER = 0u; /* no RCC interrupts */
    RCC_CR |= RCC_CR_MSION;
    while (!(RCC_CR & RCC_CR_MSIRDY)) {
    }
    RCC_CFGR = (RCC_CFGR & ~RCC_CFGR_SW_Msk) | RCC_CFGR_SW_MSI;
    while ((RCC_CFGR & RCC_CFGR_SWS_Msk) != RCC_CFGR_SWS_MSI) {
    }
    RCC_CFGR &= ~(RCC_CFGR_HPRE_Msk | RCC_CFGR_PPRE1_Msk | RCC_CFGR_PPRE2_Msk);
    RCC_CR &= ~RCC_CR_PLLON;
    while (RCC_CR & RCC_CR_PLLRDY) {
    }
    /* MSI range 6 = 4 MHz, selected by MSIRANGE (MSIRGSEL); allowed while MSI is ready. MSI PLL mode off. The
     * flash latency is left as found: lowering the clock never needs fewer wait states. */
    RCC_CR &= ~RCC_CR_MSIPLLEN;
    RCC_CR = (RCC_CR & ~RCC_CR_MSIRANGE_Msk) | RCC_CR_MSIRANGE_4M | RCC_CR_MSIRGSEL;
    while (!(RCC_CR & RCC_CR_MSIRDY)) {
    }
    s_hclk = 4000000u;
}

void clock_to_80mhz(void)
{
    RCC_APB1ENR1 |= RCC_APB1R1_PWR;
    (void)RCC_APB1ENR1;
    PWR_CR1 = (PWR_CR1 & ~PWR_CR1_VOS_Msk) | PWR_CR1_VOS_RANGE1;
    while (PWR_SR2 & PWR_SR2_VOSF) {
    }
    FLASH_ACR = (FLASH_ACR & ~FLASH_ACR_LATENCY_Msk) | 4u | FLASH_ACR_PRFTEN | FLASH_ACR_ICEN | FLASH_ACR_DCEN;
    while ((FLASH_ACR & FLASH_ACR_LATENCY_Msk) != 4u) {
    }
    RCC_PLLCFGR = RCC_PLLCFGR_SRC_MSI | (0u << RCC_PLLCFGR_M_Pos) | (40u << RCC_PLLCFGR_N_Pos) | RCC_PLLCFGR_REN |
                  (0u << RCC_PLLCFGR_R_Pos);
    RCC_CR |= RCC_CR_PLLON;
    while (!(RCC_CR & RCC_CR_PLLRDY)) {
    }
    RCC_CFGR = (RCC_CFGR & ~(RCC_CFGR_HPRE_Msk | RCC_CFGR_PPRE1_Msk | RCC_CFGR_PPRE2_Msk)) | RCC_CFGR_PPRE1_DIV4 |
               RCC_CFGR_PPRE2_DIV16;
    RCC_CFGR = (RCC_CFGR & ~RCC_CFGR_SW_Msk) | RCC_CFGR_SW_PLL;
    while ((RCC_CFGR & RCC_CFGR_SWS_Msk) != RCC_CFGR_SWS_PLL) {
    }
    s_hclk = 80000000u;
}

void clock_usb_on(void)
{
    RCC_CRRCR |= RCC_CRRCR_HSI48ON;
    while (!(RCC_CRRCR & RCC_CRRCR_HSI48RDY)) {
    }
    RCC_CCIPR &= ~RCC_CCIPR_CLK48SEL_Msk; /* 48 MHz clock = HSI48 */
    RCC_APB1ENR1 |= RCC_APB1R1_CRS | RCC_APB1R1_PWR;
    (void)RCC_APB1ENR1;
    /* CRS_CFGR keeps its reset value: SYNCSRC = USB SOF, RELOAD 47999, FELIM 34. AUTOTRIMEN before CEN. */
    CRS_CR |= CRS_CR_AUTOTRIMEN;
    CRS_CR |= CRS_CR_CEN;
    PWR_CR2 |= PWR_CR2_USV; /* VDDUSB valid: USB mode only */
    RCC_APB1ENR1 |= RCC_APB1R1_USBFS;
    (void)RCC_APB1ENR1;
}

void clock_usb_off(void)
{
    RCC_APB1RSTR1 |= RCC_APB1R1_USBFS | RCC_APB1R1_CRS;
    RCC_APB1RSTR1 &= ~(RCC_APB1R1_USBFS | RCC_APB1R1_CRS);
    RCC_APB1ENR1 &= ~(RCC_APB1R1_USBFS | RCC_APB1R1_CRS);
    PWR_CR2 &= ~PWR_CR2_USV;
    RCC_CRRCR &= ~RCC_CRRCR_HSI48ON;
}
