/*
 * RC1 board pins (platform.md "Pin map", indicators.md 2, power.md 2). The bring-up image puts every pin A0.12
 * configures into the state A0.12 gives it at boot (outputs push-pull, no pull, low speed, starting low; PA15 high)
 * and then drives only the status LED, its two enables, and the power-rail sequence; board_gauge_bus() adds I2C2 for
 * the battery gauge (0.5.0), and platform/bt.c runs SPI1, PC10 and PC11 when Bluetooth is used (0.6.0).
 * PC9 and PC7 belong to core/charger.c (0.7.0) through the hooks below. PA13/PA14 (SWD) are not touched.
 *
 * SPDX-License-Identifier: MIT
 */
#include "cpu.h"
#include "platform.h"
#include "stm32l433_regs.h"
#include "led.h"
#include "charger.h"

#define MODE_INPUT  0u
#define MODE_OUTPUT 1u
#define MODE_AF     2u

static void pin_mode(uint32_t port, unsigned pin, uint32_t mode)
{
    GPIO_PUPDR(port) &= ~(3u << (2u * pin));
    GPIO_OTYPER(port) &= ~(1u << pin);
    GPIO_OSPEEDR(port) &= ~(3u << (2u * pin));
    GPIO_MODER(port) = (GPIO_MODER(port) & ~(3u << (2u * pin))) | (mode << (2u * pin));
}

static void out_low(uint32_t port, unsigned pin)
{
    GPIO_BSRR(port) = 1u << (pin + 16u); /* level first, then the mode: no glitch */
    pin_mode(port, pin, MODE_OUTPUT);
}

static void set_pin(uint32_t port, unsigned pin, bool high)
{
    GPIO_BSRR(port) = high ? (1u << pin) : (1u << (pin + 16u));
}

void board_gpio_init(void)
{
    RCC_AHB2ENR |= RCC_AHB2_GPIOA | RCC_AHB2_GPIOB | RCC_AHB2_GPIOC;
    (void)RCC_AHB2ENR;

    /* PA0 sense control, PA1/PA3-PA7 matrix drive: outputs low. PA8 power button: input. PA15 Bluetooth CS: idle
     * high. */
    static const uint8_t a_out[] = {0, 1, 3, 4, 5, 6, 7};
    for (unsigned i = 0; i < sizeof a_out; i++) {
        out_low(GPIOA_BASE, a_out[i]);
    }
    pin_mode(GPIOA_BASE, 8, MODE_INPUT);
    GPIO_BSRR(GPIOA_BASE) = 1u << 15;
    pin_mode(GPIOA_BASE, 15, MODE_OUTPUT);

    /* PB0/PB12/PB15 power rails, PB1 LED rail, PB2/PB10/PB11 LED blue/green/red: outputs low. PB6 BT ATTENTION:
     * input. */
    static const uint8_t b_out[] = {0, 1, 2, 10, 11, 12, 15};
    for (unsigned i = 0; i < sizeof b_out; i++) {
        out_low(GPIOB_BASE, b_out[i]);
    }
    pin_mode(GPIOB_BASE, 6, MODE_INPUT);

    /* PC0/PC1/PC14 mux address, PC2/PC13 mux select, PC4/PC15 sense, PC7/PC9 charging, PC8 LED enable, PC10/PC11
     * Bluetooth reset/enable: outputs low. PC6 USB power (low = present) and PC12 BT READY: inputs, no pull. */
    static const uint8_t c_out[] = {0, 1, 2, 4, 7, 8, 9, 10, 11, 13, 14, 15};
    for (unsigned i = 0; i < sizeof c_out; i++) {
        out_low(GPIOC_BASE, c_out[i]);
    }
    pin_mode(GPIOC_BASE, 6, MODE_INPUT);
    pin_mode(GPIOC_BASE, 12, MODE_INPUT);
}

bool board_usb_power(void) { return (GPIO_IDR(GPIOC_BASE) & (1u << 6)) == 0u; }

bool board_button(void) { return (GPIO_IDR(GPIOA_BASE) & (1u << 8)) == 0u; }

void charger_io_enable(bool on) { set_pin(GPIOC_BASE, 9, on); }
bool charger_io_enabled(void) { return (GPIO_IDR(GPIOC_BASE) & (1u << 9)) != 0u; }
void charger_io_fast(bool on) { set_pin(GPIOC_BASE, 7, on); }
bool charger_io_is_fast(void) { return (GPIO_IDR(GPIOC_BASE) & (1u << 7)) != 0u; }

void board_power_up(void)
{
    set_pin(GPIOB_BASE, 15, true);
    set_pin(GPIOB_BASE, 0, false);
    delay_ms(60);
    set_pin(GPIOB_BASE, 12, true);
}

void board_power_down_state(void)
{
    set_pin(GPIOB_BASE, 0, true);
    set_pin(GPIOB_BASE, 12, false);
    set_pin(GPIOB_BASE, 15, false);
}

void board_led(uint8_t rgb, bool active)
{
    set_pin(GPIOC_BASE, 8, active); /* LED enable while a pattern runs (indicators.md 2, PC8) */
    set_pin(GPIOB_BASE, 1, active); /* LED rail (indicators.md 2, PB1) */
    set_pin(GPIOB_BASE, 11, (rgb & LED_R) != 0u);
    set_pin(GPIOB_BASE, 10, (rgb & LED_G) != 0u);
    set_pin(GPIOB_BASE, 2, (rgb & LED_B) != 0u);
}

void board_led_enable(bool active)
{
    set_pin(GPIOC_BASE, 8, active);
    set_pin(GPIOB_BASE, 1, active);
}

void board_gauge_bus(void)
{
    RCC_CCIPR &= ~RCC_CCIPR_I2C2SEL_Msk; /* kernel clock = PCLK1 */
    RCC_APB1ENR1 |= RCC_APB1R1_I2C2;
    (void)RCC_APB1ENR1;
    for (unsigned pin = 13; pin <= 14; pin++) { /* PB13 SCL, PB14 SDA: AF4, open drain, no pull, very high speed */
        GPIO_PUPDR(GPIOB_BASE) &= ~(3u << (2u * pin));
        GPIO_OTYPER(GPIOB_BASE) |= 1u << pin;
        GPIO_OSPEEDR(GPIOB_BASE) |= 3u << (2u * pin);
        GPIO_AFRH(GPIOB_BASE) = (GPIO_AFRH(GPIOB_BASE) & ~(0xFu << (4u * (pin - 8u)))) | (4u << (4u * (pin - 8u)));
        GPIO_MODER(GPIOB_BASE) = (GPIO_MODER(GPIOB_BASE) & ~(3u << (2u * pin))) | (MODE_AF << (2u * pin));
    }
}

void board_bt_spi_pins(void)
{
    for (unsigned pin = 3; pin <= 5; pin++) { /* PB3 SCK, PB4 MISO, PB5 MOSI: AF5, push-pull, no pull, very high speed */
        GPIO_AFRL(GPIOB_BASE) = (GPIO_AFRL(GPIOB_BASE) & ~(0xFu << (4u * pin))) | (5u << (4u * pin));
        pin_mode(GPIOB_BASE, pin, MODE_AF);
        GPIO_OSPEEDR(GPIOB_BASE) |= 3u << (2u * pin);
    }
}

void board_usb_pins(void)
{
    for (unsigned pin = 11; pin <= 12; pin++) {
        GPIO_AFRH(GPIOA_BASE) = (GPIO_AFRH(GPIOA_BASE) & ~(0xFu << (4u * (pin - 8u)))) | (10u << (4u * (pin - 8u)));
        pin_mode(GPIOA_BASE, pin, MODE_AF);
        GPIO_OSPEEDR(GPIOA_BASE) |= 3u << (2u * pin);
    }
}

void board_usb_detach(void)
{
    if (RCC_APB1ENR1 & RCC_APB1R1_USBFS) {
        USB_BCDR &= ~USB_BCDR_DPPU_BIT;
    }
}
