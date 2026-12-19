/*
 * TinyUSB 0.21.0 configuration for ikarosu-rc1 (usb.md 11): device only, full speed, STM32L4 FSDEV driver, no RTOS
 * layer (the bring-up image is a super-loop; tud_task runs only from main). No built-in class: usb/hid_class.c is
 * the only class driver, as in ikarosu.
 *
 * SPDX-License-Identifier: MIT
 */
#ifndef TUSB_CONFIG_H
#define TUSB_CONFIG_H

#define CFG_TUSB_MCU               OPT_MCU_STM32L4
#define CFG_TUSB_OS                OPT_OS_NONE
#define CFG_TUSB_DEBUG             0
#define CFG_TUSB_RHPORT0_MODE      (OPT_MODE_DEVICE | OPT_MODE_FULL_SPEED)
#define CFG_TUD_ENABLED            1
#define CFG_TUD_MAX_SPEED          OPT_MODE_FULL_SPEED

#define CFG_TUD_ENDPOINT0_SIZE     8  /* as A0.12 (usb.md 3) */
#define CFG_TUD_ENDPPOINT_MAX      8  /* endpoint numbers 0-7: Vial IN 0x86, OUT 0x07 (usb.md 4.2) */
#define CFG_TUD_TASK_QUEUE_SZ      16
#define CFG_TUD_INTERFACE_MAX      5

#define CFG_TUD_HID                0  /* usb/hid_class.c instead */
#define CFG_TUD_CDC                0
#define CFG_TUD_MSC                0
#define CFG_TUD_MIDI               0
#define CFG_TUD_VENDOR             0

#define CFG_TUSB_MEM_SECTION
#define CFG_TUSB_MEM_ALIGN         __attribute__((aligned(4)))

#endif /* TUSB_CONFIG_H */
