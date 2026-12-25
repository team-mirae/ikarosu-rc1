/*
 * Vector table, reset entry and fault handlers (platform.md "Reset", "Vector table", "Faults and watchdog").
 *
 * Topre's updater jumps to our vector table at 0x08010000. We assume nothing about the state it leaves: the entry
 * sets the stack pointer and CONTROL, masks interrupts, sets VTOR, stops SysTick, disables and clears every NVIC
 * interrupt, puts SYSCLK back on MSI 4 MHz with the PLL off, and resets the peripherals we use through RCC before
 * touching them.
 *
 * Faults: every fault and every unexpected interrupt hands off to Topre's updater (handoff_emergency: the E0 boot
 * record, then a reset), so a crashing image ends in update mode, where the stock tools can reinstall A0.12. The
 * NMI first handles a flash double ECC error the way platform.md asks.
 *
 * SPDX-License-Identifier: MIT
 */
#include <stdint.h>

#include "cpu.h"
#include "platform.h"
#include "stm32l433_regs.h"

extern uint32_t _estack;
extern uint32_t _sidata, _sdata, _edata, _sbss, _ebss;

int main(void);
void Reset_Handler(void);
void NMI_Handler(void);
void HardFault_Handler(void);
void MemManage_Handler(void);
void BusFault_Handler(void);
void UsageFault_Handler(void);
void Default_Handler(void);
void SysTick_Handler(void);
void USB_IRQHandler(void);
void TIM7_IRQHandler(void);
__attribute__((noreturn, used)) void reset_c(void);
__attribute__((noreturn, used)) void fault_c(void);
__attribute__((noreturn, used)) void nmi_c(void);

typedef void (*vector_t)(void);

#pragma GCC diagnostic ignored "-Woverride-init" /* USB_FS and TIM7 override the range below */

#define IRQ_COUNT 83u /* STM32L43x: IRQ 0-82 (FPU) */

__attribute__((section(".isr_vector"), used)) const vector_t vector_table[16u + IRQ_COUNT] = {
    [0] = (vector_t)&_estack,
    [1] = Reset_Handler,
    [2] = NMI_Handler,
    [3] = HardFault_Handler,
    [4] = MemManage_Handler,
    [5] = BusFault_Handler,
    [6] = UsageFault_Handler,
    [11] = Default_Handler, /* SVCall */
    [12] = Default_Handler, /* DebugMon */
    [14] = Default_Handler, /* PendSV */
    [15] = SysTick_Handler,
    [16 ... 16u + IRQ_COUNT - 1u] = Default_Handler,
    [16u + USB_FS_IRQ] = USB_IRQHandler,
    [16u + TIM7_IRQ] = TIM7_IRQHandler,
};

/* Entry from the updater (or a debugger): our own stack and CONTROL before any C. */
__attribute__((naked)) void Reset_Handler(void)
{
    __asm volatile("ldr r0, =_estack\n"
                   "msr msp, r0\n"
                   "movs r0, #0\n"
                   "msr control, r0\n"
                   "isb\n"
                   "cpsid i\n"
                   "b reset_c\n");
}

void reset_c(void)
{
    SCB_VTOR = APP_BASE;
    cpu_dsb();
    cpu_isb();
    SYST_CSR = 0u;
    SCB_ICSR = SCB_ICSR_PENDSTCLR | SCB_ICSR_PENDSVCLR;
    for (unsigned n = 0; n < (IRQ_COUNT + 31u) / 32u; n++) {
        NVIC_ICER(n) = 0xFFFFFFFFu;
        NVIC_ICPR(n) = 0xFFFFFFFFu;
    }
    cpu_dsb();
    cpu_isb();

    clock_to_msi();

    /* Peripherals we use, back to their reset state (whatever the updater did with them). */
    RCC_AHB2RSTR |= RCC_AHB2_GPIOA | RCC_AHB2_GPIOB | RCC_AHB2_GPIOC;
    RCC_AHB2RSTR &= ~(RCC_AHB2_GPIOA | RCC_AHB2_GPIOB | RCC_AHB2_GPIOC);
    RCC_APB1RSTR1 |= RCC_APB1R1_USBFS | RCC_APB1R1_CRS | RCC_APB1R1_I2C2;
    RCC_APB1RSTR1 &= ~(RCC_APB1R1_USBFS | RCC_APB1R1_CRS | RCC_APB1R1_I2C2);

    for (uint32_t *s = &_sidata, *d = &_sdata; d < &_edata;) {
        *d++ = *s++;
    }
    for (uint32_t *d = &_sbss; d < &_ebss;) {
        *d++ = 0u;
    }
    (void)main();
    fault_c();
}

/* Faults: a fresh stack at the top of RAM (the faulting context may have overrun its own), then the hand-off. */
#define FAULT_STUB(name, target)                                                                                     \
    __attribute__((naked)) void name(void)                                                                           \
    {                                                                                                                \
        __asm volatile("cpsid i\n"                                                                                   \
                       "ldr r0, =_estack\n"                                                                          \
                       "msr msp, r0\n"                                                                               \
                       "b " #target "\n");                                                                           \
    }

FAULT_STUB(HardFault_Handler, fault_c)
FAULT_STUB(MemManage_Handler, fault_c)
FAULT_STUB(BusFault_Handler, fault_c)
FAULT_STUB(UsageFault_Handler, fault_c)
FAULT_STUB(Default_Handler, fault_c)
FAULT_STUB(NMI_Handler, nmi_c)

void fault_c(void) { handoff_emergency(); }

/* Flash double ECC error (platform.md): a torn write in one of the two pages we write (page 97, the boot record;
 * page 99, the Vial store) is zeroed, which makes that slot invalid, then reset, as A0.12 does: the next start loads
 * the other Vial slot or the default keymap, so a torn Vial save can never keep the board from starting. Anywhere
 * else nothing is written there: hand off. */
void nmi_c(void)
{
    uint32_t eccr = FLASH_ECCR;
    if (eccr & FLASH_ECCR_ECCD) {
        uint32_t addr = FLASH_BASE_ADDR + (eccr & FLASH_ECCR_ADDR_Msk & ~7u);
        FLASH_ECCR = (eccr & (1u << 24)) | FLASH_ECCR_ECCD; /* keep ECCIE, clear ECCD */
        if (flash_zero_dword_recover(addr)) {
            cpu_system_reset();
        }
    }
    handoff_emergency();
}
