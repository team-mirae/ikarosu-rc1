/*
 * Cortex-M4 instructions the platform needs (Arm DUI 0553), as inline assembly. No CMSIS.
 *
 * SPDX-License-Identifier: MIT
 */
#ifndef RC1_CPU_H
#define RC1_CPU_H

#include <stdint.h>

#include "stm32l433_regs.h"

static inline void cpu_irq_disable(void) { __asm volatile("cpsid i" ::: "memory"); }
static inline void cpu_irq_enable(void) { __asm volatile("cpsie i" ::: "memory"); }
static inline void cpu_dsb(void) { __asm volatile("dsb 0xF" ::: "memory"); }
static inline void cpu_isb(void) { __asm volatile("isb 0xF" ::: "memory"); }
static inline void cpu_wfi(void) { __asm volatile("wfi"); }

static inline uint32_t cpu_irq_save(void)
{
    uint32_t primask;
    __asm volatile("mrs %0, primask\n cpsid i" : "=r"(primask)::"memory");
    return primask;
}

static inline void cpu_irq_restore(uint32_t primask) { __asm volatile("msr primask, %0" ::"r"(primask) : "memory"); }

__attribute__((noreturn)) static inline void cpu_system_reset(void)
{
    cpu_irq_disable();
    cpu_dsb();
    SCB_AIRCR = SCB_AIRCR_RESET;
    cpu_dsb();
    for (;;) {
    }
}

static inline void nvic_enable(unsigned irq) { NVIC_ISER(irq >> 5) = 1u << (irq & 31u); }
static inline void nvic_disable(unsigned irq)
{
    NVIC_ICER(irq >> 5) = 1u << (irq & 31u);
    cpu_dsb();
    cpu_isb();
}
static inline void nvic_set_priority(unsigned irq, unsigned prio) { NVIC_IPR8(irq) = (uint8_t)(prio << 4); }

#endif /* RC1_CPU_H */
