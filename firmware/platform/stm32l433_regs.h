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
#define BOOT_RECORD_PAGE    0x08030800u /* page 97: written only by the E0 hand-off */
#define SMALL_JOURNAL_PAGE  0x08031000u /* page 98: read-only for us */
#define VIAL_STORE_PAGE     0x08031800u /* page 99: the Vial store (vial.md 7), unused by A0.12 */
#define SETTINGS_BANK_A     0x08032000u /* pages 100-113: read-only for us */
#define SETTINGS_BANK_B     0x08039000u /* pages 114-127: read-only for us */
#define BOOT_RECORD_PAGE_NO 97u
#define VIAL_STORE_PAGE_NO  99u

/* ---- RCC (RM0394 6.4) ------------------------------------------------------------------------------------ */
#define RCC_BASE            0x40021000u
#define RCC_CR              REG32(RCC_BASE + 0x00u)
#define RCC_CFGR            REG32(RCC_BASE + 0x08u)
#define RCC_PLLCFGR         REG32(RCC_BASE + 0x0Cu)
#define RCC_CIER            REG32(RCC_BASE + 0x18u)
#define RCC_CICR            REG32(RCC_BASE + 0x20u)
#define RCC_AHB2RSTR        REG32(RCC_BASE + 0x2Cu)
#define RCC_APB1RSTR1       REG32(RCC_BASE + 0x38u)
#define RCC_APB2RSTR        REG32(RCC_BASE + 0x40u)
#define RCC_AHB2ENR         REG32(RCC_BASE + 0x4Cu)
#define RCC_APB1ENR1        REG32(RCC_BASE + 0x58u)
#define RCC_APB2ENR         REG32(RCC_BASE + 0x60u)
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
#define RCC_APB1R1_RTCAPB   (1u << 10)
#define RCC_APB1R1_I2C2     (1u << 22)
#define RCC_APB1R1_CRS      (1u << 24)
#define RCC_APB1R1_USBFS    (1u << 26)
#define RCC_APB1R1_PWR      (1u << 28)
#define RCC_APB2_SYSCFG     (1u << 0)
#define RCC_APB2_SPI1       (1u << 12)
#define RCC_CCIPR_I2C2SEL_Msk (3u << 14) /* 00 = PCLK1 */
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
#define PWR_CR1_LPMS_Msk    (7u << 0)
#define PWR_CR1_LPMS_STOP2  (2u << 0)
#define PWR_CR1_DBP         (1u << 8)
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
#define FLASH_OPTR          REG32(FLASH_R_BASE + 0x20u)
#define FLASH_OPTR_IWDG_STOP (1u << 17) /* 1 = the IWDG goes on in Stop modes (as delivered) */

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
#define GPIO_BRR(p)         REG32((p) + 0x28u)

/* ---- ADC1 (RM0394 16.6) and its common registers ------------------------------------------------------- */
#define RCC_AHB2_ADC        (1u << 13)
#define RCC_CCIPR_ADCSEL_Msk (3u << 28)
#define RCC_CCIPR_ADCSEL_SYSCLK (3u << 28)
#define ADC1_BASE           0x50040000u
#define ADC_ISR             REG32(ADC1_BASE + 0x00u)
#define ADC_IER             REG32(ADC1_BASE + 0x04u)
#define ADC_CR              REG32(ADC1_BASE + 0x08u)
#define ADC_CFGR            REG32(ADC1_BASE + 0x0Cu)
#define ADC_CFGR2           REG32(ADC1_BASE + 0x10u)
#define ADC_SMPR1           REG32(ADC1_BASE + 0x14u)
#define ADC_SMPR2           REG32(ADC1_BASE + 0x18u)
#define ADC_SQR1            REG32(ADC1_BASE + 0x30u)
#define ADC_DR              REG32(ADC1_BASE + 0x40u)
#define ADC_DIFSEL          REG32(ADC1_BASE + 0xB0u)
#define ADC_CCR             REG32(ADC1_BASE + 0x308u)
#define ADC_ISR_ADRDY       (1u << 0)
#define ADC_ISR_EOC         (1u << 2)
#define ADC_CR_ADEN         (1u << 0)
#define ADC_CR_ADDIS        (1u << 1)
#define ADC_CR_ADSTART      (1u << 2)
#define ADC_CR_ADVREGEN     (1u << 28)
#define ADC_CR_DEEPPWD      (1u << 29)
#define ADC_CFGR_AUTDLY     (1u << 14)

/* ---- TIM7, basic timer (RM0394 30) ---------------------------------------------------------------------- */
#define RCC_APB1R1_TIM7     (1u << 5)
#define TIM7_BASE           0x40001400u
#define TIM7_CR1            REG32(TIM7_BASE + 0x00u)
#define TIM7_DIER           REG32(TIM7_BASE + 0x0Cu)
#define TIM7_SR             REG32(TIM7_BASE + 0x10u)
#define TIM7_EGR            REG32(TIM7_BASE + 0x14u)
#define TIM7_CNT            REG32(TIM7_BASE + 0x24u)
#define TIM7_PSC            REG32(TIM7_BASE + 0x28u)
#define TIM7_ARR            REG32(TIM7_BASE + 0x2Cu)
#define TIM_CR1_CEN         (1u << 0)
#define TIM_CR1_URS         (1u << 2)
#define TIM_DIER_UIE        (1u << 0)
#define TIM_SR_UIF          (1u << 0)
#define TIM_EGR_UG          (1u << 0)
#define TIM7_IRQ            55u

/* ---- I2C2 (RM0394, I2C; register offsets in core/gauge.c) ------------------------------------------------ */
#define I2C2_BASE           0x40005800u

/* ---- SPI1 (RM0394, SPI) ---------------------------------------------------------------------------------- */
#define SPI1_BASE           0x40013000u
#define SPI1_CR1            REG32(SPI1_BASE + 0x00u)
#define SPI1_CR2            REG32(SPI1_BASE + 0x04u)
#define SPI1_SR             REG32(SPI1_BASE + 0x08u)
#define SPI1_DR8            (*(volatile uint8_t *)(uintptr_t)(SPI1_BASE + 0x0Cu)) /* 8-bit access: one frame */
#define SPI_CR1_CPHA        (1u << 0)
#define SPI_CR1_CPOL        (1u << 1)
#define SPI_CR1_MSTR        (1u << 2)
#define SPI_CR1_BR_DIV16    (3u << 3)
#define SPI_CR1_SPE         (1u << 6)
#define SPI_CR1_SSI         (1u << 8)
#define SPI_CR1_SSM         (1u << 9)
#define SPI_CR2_DS_8BIT     (7u << 8)
#define SPI_CR2_FRXTH       (1u << 12)
#define SPI_SR_RXNE         (1u << 0)
#define SPI_SR_TXE          (1u << 1)
#define SPI_SR_BSY          (1u << 7)

/* ---- EXTI, SYSCFG, RTC backup register (RM0394): power off and wake --------------------------------------- */
#define SYSCFG_EXTICR2      REG32(0x40010000u + 0x0Cu)
#define SYSCFG_EXTICR3      REG32(0x40010000u + 0x10u)
#define EXTI_IMR1           REG32(0x40010400u + 0x00u)
#define EXTI_FTSR1          REG32(0x40010400u + 0x0Cu)
#define EXTI_PR1            REG32(0x40010400u + 0x14u)
#define EXTI9_5_IRQ         23u
#define RTC_BKP0R           REG32(0x40002800u + 0x50u)
#define RTC_BKP1R           REG32(0x40002800u + 0x54u)
#define SCB_SCR_SLEEPDEEP   (1u << 2)

/* ---- DWT cycle counter (Arm DDI 0403) ------------------------------------------------------------------- */
#define DEMCR               REG32(0xE000EDFCu)
#define DEMCR_TRCENA        (1u << 24)
#define DWT_CTRL            REG32(0xE0001000u)
#define DWT_CYCCNT          REG32(0xE0001004u)
#define DWT_CTRL_CYCCNTENA  (1u << 0)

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
