/*
 * The Bluetooth module's pins and SPI1 (bluetooth.md 3, 4): PB3/PB4/PB5 AF5, PA15 chip select by hand, PC12 READY,
 * PB6 ATTENTION, PC10 reset, PC11 enable. SPI1 master, mode 3, 8 bit, MSB first, PCLK2 (5 MHz) / 16 = 312.5 kHz,
 * polled: 25.6 us a byte. board_gpio_init() has already set PA15 high, PC10/PC11 low and the inputs.
 *
 * SPDX-License-Identifier: MIT
 */
#include "bt_io.h"
#include "cpu.h"
#include "platform.h"
#include "stm32l433_regs.h"

#define TICKS_US       (BT_IO_TICKS_PER_MS / 1000u)
#define CS_SETUP_TICKS (10u * TICKS_US) /* the nRF52832's SPI slave needs up to 7.1 us from CS to the first clock */
#define CS_HOLD_TICKS  (5u * TICKS_US)
#define BYTE_TICKS     BT_IO_TICKS_PER_MS /* 1 ms: a fault guard, a byte takes 25.6 us */

static void wait_ticks(uint32_t n)
{
    uint32_t t0 = bt_io_ticks();
    while ((uint32_t)(bt_io_ticks() - t0) < n) {
    }
}

static void spi_setup(void)
{
    SPI1_CR1 = 0u;
    SPI1_CR2 = SPI_CR2_DS_8BIT | SPI_CR2_FRXTH;
    SPI1_CR1 = SPI_CR1_CPHA | SPI_CR1_CPOL | SPI_CR1_MSTR | SPI_CR1_BR_DIV16 | SPI_CR1_SSI | SPI_CR1_SSM;
    SPI1_CR1 |= SPI_CR1_SPE; /* the clock idles high from here on, before any CS */
}

void bt_io_start(void)
{
    RCC_APB2ENR |= RCC_APB2_SPI1;
    (void)RCC_APB2ENR;
    RCC_APB2RSTR |= RCC_APB2_SPI1;
    RCC_APB2RSTR &= ~RCC_APB2_SPI1;
    GPIO_BSRR(GPIOA_BASE) = 1u << 15;
    spi_setup();
    board_bt_spi_pins();
}

void bt_io_power(bool on) { GPIO_BSRR(GPIOC_BASE) = on ? 1u << 11 : 1u << (11 + 16); }
void bt_io_reset(bool high) { GPIO_BSRR(GPIOC_BASE) = high ? 1u << 10 : 1u << (10 + 16); }
bool bt_io_ready(void) { return (GPIO_IDR(GPIOC_BASE) & (1u << 12)) != 0u; }
bool bt_io_attention(void) { return (GPIO_IDR(GPIOB_BASE) & (1u << 6)) == 0u; }

static bool wait_flag(uint32_t flag, uint32_t value)
{
    uint32_t t0 = bt_io_ticks();
    while ((SPI1_SR & flag) != value) {
        if ((uint32_t)(bt_io_ticks() - t0) >= BYTE_TICKS) {
            return false;
        }
    }
    return true;
}

bool bt_io_transfer(const uint8_t *tx, uint8_t *rx, unsigned n)
{
    bool ok = true;
    GPIO_BSRR(GPIOA_BASE) = 1u << (15 + 16);
    wait_ticks(CS_SETUP_TICKS);
    for (unsigned i = 0; i < n && ok; i++) {
        ok = wait_flag(SPI_SR_TXE, SPI_SR_TXE);
        if (ok) {
            SPI1_DR8 = tx[i];
            ok = wait_flag(SPI_SR_RXNE, SPI_SR_RXNE);
        }
        if (ok) {
            rx[i] = SPI1_DR8;
        }
    }
    ok = ok && wait_flag(SPI_SR_BSY, 0u);
    wait_ticks(CS_HOLD_TICKS);
    GPIO_BSRR(GPIOA_BASE) = 1u << 15;
    if (!ok) {
        spi_setup();
    }
    return ok;
}
