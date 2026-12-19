/*
 * Stand-in for ST's device header, which TinyUSB's FSDEV driver includes for CFG_TUSB_MCU = OPT_MCU_STM32L4
 * (portable/st/stm32_fsdev/fsdev_stm32.h). Written by hand from platform/stm32l433_regs.h and cpu.h; it provides
 * only the names the driver uses. Not derived from ST's or Arm's CMSIS headers (as ikarosu's usb/stm32l0xx.h).
 *
 * SPDX-License-Identifier: MIT
 */
#ifndef RC1_STM32L4XX_STANDIN_H
#define RC1_STM32L4XX_STANDIN_H

#include <stdint.h>

#include "cpu.h"
#include "stm32l433_regs.h"

#define USB_BASE      USB_REG_BASE
#define USB_PMAADDR   USB_PMA_ADDR
#define USB_BCDR_DPPU USB_BCDR_DPPU_BIT /* the driver's connect/disconnect use the D+ pull-up in USB_BCDR */

typedef int IRQn_Type;
#define USB_IRQn ((IRQn_Type)USB_FS_IRQ)

static inline void NVIC_EnableIRQ(IRQn_Type irq) { nvic_enable((unsigned)irq); }
static inline void NVIC_DisableIRQ(IRQn_Type irq) { nvic_disable((unsigned)irq); }

#define __DSB() cpu_dsb()
#define __ISB() cpu_isb()

#endif /* RC1_STM32L4XX_STANDIN_H */
