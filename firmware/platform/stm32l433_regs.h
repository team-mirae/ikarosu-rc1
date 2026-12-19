/*
 * The STM32L433 registers this firmware touches, written by hand from ST's RM0394 (STM32L41xxx/42xxx/43xxx/44xxx/
 * 45xxx/46xxx reference manual) and the Arm Cortex-M4 generic user guide. Only what is used; no ST or Arm header is
 * copied. Addresses and bit positions are RM0394's.
 *
 * SPDX-License-Identifier: MIT
 */
#ifndef RC1_STM32L433_REGS_H
#define RC1_STM32L433_REGS_H

#include <stdint.h>

#define REG32(addr) (*(volatile uint32_t *)(uintptr_t)(addr))

/* ---- memory map (flash-layout.md) -------------------------------------------------------------------------- */
#define FLASH_BASE_ADDR     0x08000000u
#define FLASH_PAGE_SIZE     2048u
#define APP_BASE            0x08010000u /* our vector table; Topre's updater jumps here */
#define APP_SIZE            0x20000u    /* 128 KB, pages 32-95 */
#define SETTINGS_BASE       0x08030000u
#define IDENTITY_ADDR       0x08030000u /* page 96: read-only for us */
#define BOOT_RECORD_PAGE    0x08030800u /* page 97: the only page we ever write (E0) */
#define SMALL_JOURNAL_PAGE  0x08031000u /* page 98: read-only for us */
#define BOOT_RECORD_PAGE_NO 97u

/* ---- RCC (RM0394 6.4) ------------------------------------------------------------------------------------ */
#define RCC_BASE            0x40021000u
#define RCC_CR              REG32(RCC_BASE + 0x00u)
#define RCC_CFGR            REG32(RCC_BASE + 0x08u)
#define RCC_PLLCFGR         REG32(RCC_BASE + 0x0Cu)
#define RCC_CIER            REG32(RCC_BASE + 0x18u)
#define RCC_CICR            REG32(RCC_BASE + 0x20u)
#define RCC_AHB2RSTR        REG32(RCC_BASE + 0x2Cu)
#define RCC_APB1RSTR1       REG32(RCC_BASE + 0x38u)
#define RCC_AHB2ENR         REG32(RCC_BASE + 0x4Cu)
#define RCC_APB1ENR1        REG32(RCC_BASE + 0x58u)
#define RCC_CCIPR           REG32(RCC_BASE + 0x88u)
#define RCC_CSR             REG32(RCC_BASE + 0x94u)
#define RCC_CRRCR           REG32(RCC_BASE + 0x98u)

#define RCC_CR_MSION        (1u << 0)
#define RCC_CR_MSIRDY       (1u << 1)
#define RCC_CR_MSIPLLEN     (1u << 2)
#define RCC_CR_MSIRGSEL     (1u << 3)
#define RCC_CR_MSIRANGE_Msk (0xFu << 4)
#define RCC_CR_MSIRANGE_4M  (6u << 4)
#define RCC_CR_PLLON        (1u << 24)
#define RCC_CR_PLLRDY       (1u << 25)

#define RCC_CFGR_SW_Msk     (3u << 0)
#define RCC_CFGR_SW_MSI     (0u << 0)
#define RCC_CFGR_SW_PLL     (3u << 0)
#define RCC_CFGR_SWS_Msk    (3u << 2)
#define RCC_CFGR_SWS_MSI    (0u << 2)
#define RCC_CFGR_SWS_PLL    (3u << 2)
#define RCC_CFGR_HPRE_Msk   (0xFu << 4)
#define RCC_CFGR_PPRE1_Msk  (7u << 8)
#define RCC_CFGR_PPRE1_DIV4 (5u << 8)
#define RCC_CFGR_PPRE2_Msk  (7u << 11)
#define RCC_CFGR_PPRE2_DIV16 (7u << 11)

#define RCC_PLLCFGR_SRC_MSI (1u << 0)
#define RCC_PLLCFGR_M_Pos   4u  /* M - 1 */
#define RCC_PLLCFGR_N_Pos   8u
#define RCC_PLLCFGR_REN     (1u << 24)
#define RCC_PLLCFGR_R_Pos   25u /* 0 = /2 */

#define RCC_AHB2_GPIOA      (1u << 0)
#define RCC_AHB2_GPIOB      (1u << 1)
#define RCC_AHB2_GPIOC      (1u << 2)
#define RCC_APB1R1_CRS      (1u << 24)
#define RCC_APB1R1_USBFS    (1u << 26)
#define RCC_APB1R1_PWR      (1u << 28)
#define RCC_CCIPR_CLK48SEL_Msk (3u << 26) /* 00 = HSI48 on the L43x */

#define RCC_CSR_RMVF        (1u << 23)
#define RCC_CSR_IWDGRSTF    (1u << 29)
#define RCC_CRRCR_HSI48ON   (1u << 0)
#define RCC_CRRCR_HSI48RDY  (1u << 1)

/* ---- PWR (RM0394 5.4) ------------------------------------------------------------------------------------ */
#define PWR_BASE            0x40007000u
#define PWR_CR1             REG32(PWR_BASE + 0x00u)
#define PWR_CR2             REG32(PWR_BASE + 0x04u)
#define PWR_SR2             REG32(PWR_BASE + 0x14u)
#define PWR_CR1_VOS_Msk     (3u << 9)
#define PWR_CR1_VOS_RANGE1  (1u << 9)
#define PWR_CR2_USV         (1u << 10)
#define PWR_SR2_VOSF        (1u << 10)

/* ---- FLASH (RM0394 3.7) ---------------------------------------------------------------------------------- */
#define FLASH_R_BASE        0x40022000u
#define FLASH_ACR           REG32(FLASH_R_BASE + 0x00u)
#define FLASH_KEYR          REG32(FLASH_R_BASE + 0x08u)
#define FLASH_SR            REG32(FLASH_R_BASE + 0x10u)
#define FLASH_CR            REG32(FLASH_R_BASE + 0x14u)
#define FLASH_ECCR          REG32(FLASH_R_BASE + 0x18u)

#define FLASH_ACR_LATENCY_Msk (7u << 0)
#define FLASH_ACR_PRFTEN    (1u << 8)
#define FLASH_ACR_ICEN      (1u << 9)
#define FLASH_ACR_DCEN      (1u << 10)
#define FLASH_ACR_ICRST     (1u << 11)
#define FLASH_ACR_DCRST     (1u << 12)
#define FLASH_KEY1          0x45670123u
#define FLASH_KEY2          0xCDEF89ABu
#define FLASH_SR_EOP        (1u << 0)
#define FLASH_SR_ERRORS     0x0000C3FAu /* OPERR, PROGERR, WRPERR, PGAERR, SIZERR, PGSERR, MISERR, FASTERR, RDERR, OPTVERR */
#define FLASH_SR_BSY        (1u << 16)
#define FLASH_CR_PG         (1u << 0)
#define FLASH_CR_PER        (1u << 1)
#define FLASH_CR_PNB_Pos    3u
#define FLASH_CR_PNB_Msk    (0xFFu << 3)
#define FLASH_CR_STRT       (1u << 16)
#define FLASH_CR_LOCK       (1u << 31)
#define FLASH_ECCR_ADDR_Msk 0x0007FFFFu
#define FLASH_ECCR_ECCC     (1u << 30)
#define FLASH_ECCR_ECCD     (1u << 31)

/* ---- GPIO (RM0394 8.5) ----------------------------------------------------------------------------------- */
#define GPIOA_BASE          0x48000000u
#define GPIOB_BASE          0x48000400u
#define GPIOC_BASE          0x48000800u
#define GPIO_MODER(p)       REG32((p) + 0x00u)
#define GPIO_OTYPER(p)      REG32((p) + 0x04u)
#define GPIO_OSPEEDR(p)     REG32((p) + 0x08u)
#define GPIO_PUPDR(p)       REG32((p) + 0x0Cu)
#define GPIO_IDR(p)         REG32((p) + 0x10u)
#define GPIO_ODR(p)         REG32((p) + 0x14u)
#define GPIO_BSRR(p)        REG32((p) + 0x18u)
#define GPIO_AFRL(p)        REG32((p) + 0x20u)
#define GPIO_AFRH(p)        REG32((p) + 0x24u)

/* ---- USB FS device, CRS, IWDG ---------------------------------------------------------------------------- */
#define USB_REG_BASE        0x40006800u
#define USB_PMA_ADDR        0x40006C00u
#define USB_BCDR            REG32(USB_REG_BASE + 0x58u)
#define USB_BCDR_DPPU_BIT   (1u << 15)
#define USB_FS_IRQ          67u

#define CRS_BASE            0x40006000u
#define CRS_CR              REG32(CRS_BASE + 0x00u)
#define CRS_CR_CEN          (1u << 5)
#define CRS_CR_AUTOTRIMEN   (1u << 6)

#define IWDG_BASE           0x40003000u
#define IWDG_KR             REG32(IWDG_BASE + 0x00u)
#define IWDG_PR             REG32(IWDG_BASE + 0x04u)
#define IWDG_RLR            REG32(IWDG_BASE + 0x08u)
#define IWDG_SR             REG32(IWDG_BASE + 0x0Cu)

/* ---- Cortex-M4 system control (Arm DUI 0553) ------------------------------------------------------------- */
#define SCB_ICSR            REG32(0xE000ED04u)
#define SCB_VTOR            REG32(0xE000ED08u)
#define SCB_AIRCR           REG32(0xE000ED0Cu)
#define SCB_SCR             REG32(0xE000ED10u)
#define SCB_SHCSR           REG32(0xE000ED24u)
#define SCB_ICSR_PENDSVCLR  (1u << 27)
#define SCB_ICSR_PENDSTCLR  (1u << 25)
#define SCB_AIRCR_RESET     ((0x5FAu << 16) | (1u << 2)) /* VECTKEY | SYSRESETREQ */
#define SYST_CSR            REG32(0xE000E010u)
#define SYST_RVR            REG32(0xE000E014u)
#define SYST_CVR            REG32(0xE000E018u)
#define SYST_CSR_ENABLE     (1u << 0)
#define SYST_CSR_TICKINT    (1u << 1)
#define SYST_CSR_CLKSOURCE  (1u << 2)
#define NVIC_ISER(n)        REG32(0xE000E100u + 4u * (n))
#define NVIC_ICER(n)        REG32(0xE000E180u + 4u * (n))
#define NVIC_ICPR(n)        REG32(0xE000E280u + 4u * (n))
#define NVIC_IPR8(irq)      (*(volatile uint8_t *)(uintptr_t)(0xE000E400u + (irq)))
#define SHPR3               REG32(0xE000ED20u) /* PendSV [23:16], SysTick [31:24] */

#endif /* RC1_STM32L433_REGS_H */
