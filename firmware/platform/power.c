/*
 * Off and idle sleep on battery (power.md 5.3, 6), and the RTC backup register that remembers the Bluetooth slot.
 *
 * Off is entered through a reset, so nothing of the running image is left. The battery keeps the MCU powered whatever
 * the user does, so a wake-up that failed could only be undone by opening the case: the IWDG therefore runs in STOP2
 * with its longest period and resets us every 32 s; a mark in a backup register tells that reset from a hang. Each one
 * costs some 0.2 s at 4 MHz. If the option bytes stop the IWDG in STOP2, we only sleep lightly (WFI, polling).
 *
 * Wake sources are EXTI lines 6 (PC6 falling: USB) and 8 (PA8 falling: the
 * button). Interrupts stay masked around the WFI, so the wake-up interrupt is never taken, only pending.
 *
 * SPDX-License-Identifier: MIT
 */
#include "cpu.h"
#include "platform.h"
#include "stm32l433_regs.h"

#define USB_STABLE_MS    100u
#define BUTTON_STABLE_MS 50u
#define SETTLED_MS       150u
#define NAP_MS           20u
#define WAKE_LINES       ((1u << 6) | (1u << 8))

#define SAVED_MAGIC      0x52433100u /* "RC1", then bit 4 = resume, bits 3-0 = slot (F = none) */

#define OFF_MARK         0x4F464621u /* "OFF!" in RTC_BKP1R while in power_off_wait() */

static void backup_open(void)
{
    RCC_APB1ENR1 |= RCC_APB1R1_PWR | RCC_APB1R1_RTCAPB;
    (void)RCC_APB1ENR1;
    PWR_CR1 |= PWR_CR1_DBP;
    (void)PWR_CR1;
}

void power_save_slot(uint8_t slot, bool resume)
{
    backup_open();
    RTC_BKP0R = SAVED_MAGIC | (resume ? 0x10u : 0u) | (slot < 4u ? slot : 0xFu);
}

uint8_t power_saved_slot(bool *resume)
{
    backup_open();
    uint32_t v = RTC_BKP0R;
    bool ok = (v & 0xFFFFFFE0u) == SAVED_MAGIC && (v & 0xFu) < 4u;
    *resume = ok && (v & 0x10u);
    return ok ? (uint8_t)(v & 0xFu) : 0xFFu;
}

bool power_was_off(void)
{
    backup_open();
    bool was = RTC_BKP1R == OFF_MARK;
    RTC_BKP1R = 0u;
    return was;
}

void power_nap(void)
{
    scan_pause();
    systick_start(clock_hclk(), NAP_MS);
    uint32_t t0 = millis();
    while (millis() == t0) {
        cpu_wfi();
    }
    systick_start(clock_hclk(), 1u);
    iwdg_feed();
    scan_resume();
}

/* Pins the running image drives that must not feed anything while off. board_gpio_init() has just set every output low
 * (PC9 charger, PC11 module, PC15/PA0/PC4 sensing, PC8/PB1 LED). */
static void pins_off(void)
{
    board_power_down_state();
    GPIO_PUPDR(GPIOB_BASE) &= ~((3u << 6) | (3u << 8) | (3u << 10)); /* PB4 resets to a pull-up (JTAG) */
    GPIO_MODER(GPIOB_BASE) |= (3u << 6) | (3u << 8) | (3u << 10) | (3u << 12); /* PB3-PB6 analog: the module's lines */
    GPIO_MODER(GPIOC_BASE) |= 3u << 24;                                         /* PC12 likewise */
}

static void stop2(void)
{
    cpu_irq_disable();
    SYST_CSR = 0u;
    SCB_ICSR = SCB_ICSR_PENDSTCLR;
    EXTI_PR1 = WAKE_LINES;
    NVIC_ICPR(EXTI9_5_IRQ >> 5) = 1u << (EXTI9_5_IRQ & 31u);
    EXTI_IMR1 |= WAKE_LINES;
    nvic_enable(EXTI9_5_IRQ);
    if (!board_usb_power() && !board_button()) { /* a level that is already there gives no edge */
        PWR_CR1 = (PWR_CR1 & ~PWR_CR1_LPMS_Msk) | PWR_CR1_LPMS_STOP2;
        SCB_SCR |= SCB_SCR_SLEEPDEEP;
        cpu_dsb();
        cpu_wfi();
        cpu_isb();
        SCB_SCR &= ~SCB_SCR_SLEEPDEEP;
        PWR_CR1 &= ~PWR_CR1_LPMS_Msk;
    }
    nvic_disable(EXTI9_5_IRQ);
    EXTI_IMR1 &= ~WAKE_LINES;
    EXTI_PR1 = WAKE_LINES;
    NVIC_ICPR(EXTI9_5_IRQ >> 5) = 1u << (EXTI9_5_IRQ & 31u);
    systick_start(clock_hclk(), 1u); /* MSI 4 MHz again after STOP2 */
    cpu_irq_enable();
}

void power_off_wait(void)
{
    pins_off();
    RCC_APB1ENR1 |= RCC_APB1R1_PWR;
    RCC_APB2ENR |= RCC_APB2_SYSCFG;
    (void)RCC_APB2ENR;
    SYSCFG_EXTICR2 = (SYSCFG_EXTICR2 & ~(7u << 8)) | (2u << 8); /* line 6 = port C */
    SYSCFG_EXTICR3 &= ~7u;                                      /* line 8 = port A */
    EXTI_FTSR1 |= WAKE_LINES;

    bool deep = (FLASH_OPTR & FLASH_OPTR_IWDG_STOP) != 0u;
    backup_open();
    RTC_BKP1R = OFF_MARK;
    iwdg_start_slow();

    bool armed = false; /* the button was seen released: the press that switched us off does not switch us on */
    for (;;) {
        uint32_t start = millis(), usb_t0 = start, down_t0 = start, up_t0 = start;
        for (;;) {
            iwdg_feed();
            uint32_t now = millis();
            bool usb = board_usb_power(), down = board_button();
            if (!usb) {
                usb_t0 = now;
            } else if ((uint32_t)(now - usb_t0) >= USB_STABLE_MS) {
                RTC_BKP1R = 0u;
                cpu_system_reset(); /* plugged in: a clean start in USB mode */
            }
            if (down) {
                up_t0 = now;
                if (armed && (uint32_t)(now - down_t0) >= BUTTON_STABLE_MS) {
                    RTC_BKP1R = 0u;
                    EXTI_FTSR1 &= ~WAKE_LINES;
                    board_gpio_init(); /* the pins switched to analog above */
                    return;
                }
            } else {
                down_t0 = now;
                armed |= (uint32_t)(now - up_t0) >= BUTTON_STABLE_MS;
            }
            if (deep && !usb && !down && armed && (uint32_t)(now - start) >= SETTLED_MS) {
                break;
            }
            cpu_wfi();
        }
        iwdg_feed();
        stop2();
    }
}
