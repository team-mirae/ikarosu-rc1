/*
 * Battery fuel gauge, read-only. See gauge.h; section numbers are power.md's. I2C register use: RM0394, I2C master
 * mode (7-bit address, one byte out, repeated START, two bytes in, automatic STOP).
 *
 * SPDX-License-Identifier: MIT
 */
#include "gauge.h"

#include "gauge_io.h"

/* I2C register offsets (RM0394) */
#define I2C_CR1     0x00u
#define I2C_CR2     0x04u
#define I2C_OAR1    0x08u
#define I2C_OAR2    0x0Cu
#define I2C_TIMINGR 0x10u
#define I2C_ISR     0x18u
#define I2C_ICR     0x1Cu
#define I2C_RXDR    0x24u
#define I2C_TXDR    0x28u

#define CR1_PE         (1u << 0)
#define CR2_RD_WRN     (1u << 10)
#define CR2_START      (1u << 13)
#define CR2_NBYTES(n)  ((uint32_t)(n) << 16)
#define CR2_AUTOEND    (1u << 25)
#define ISR_TXIS       (1u << 1)
#define ISR_RXNE       (1u << 2)
#define ISR_NACKF      (1u << 4)
#define ISR_STOPF      (1u << 5)
#define ISR_TC         (1u << 6)
#define ISR_BERR       (1u << 8)
#define ISR_ARLO       (1u << 9)
#define ICR_ALL        (ISR_NACKF | ISR_STOPF | ISR_BERR | ISR_ARLO) /* same bit positions as in ISR */

#define GAUGE_TIMING   0x00100822u  /* 4.5: about 400 kHz from PCLK1 = 20 MHz */
#define GAUGE_SADD     (0x36u << 1) /* SADD[7:1] = the 7-bit address */
#define GAUGE_STATUS   0x00u
#define GAUGE_REPSOC   0x06u
#define GAUGE_TEMP     0x08u
#define GAUGE_CURRENT  0x0Au
#define GAUGE_FSTAT    0x3Du
#define STATUS_POR     (1u << 1)
#define FSTAT_DNR      (1u << 0)

void gauge_init(void)
{
    gauge_io_wr(I2C_CR1, 0u); /* PE = 0: analog filter on, digital filter 0, no interrupts */
    gauge_io_wr(I2C_OAR1, 0u);
    gauge_io_wr(I2C_OAR2, 0u);
    gauge_io_wr(I2C_TIMINGR, GAUGE_TIMING);
    gauge_io_wr(I2C_CR1, CR1_PE);
}

/* 4.5 "Errors": PE low for at least 3 APB1 cycles (each read takes at least one), then on again. */
static void bus_reset(void)
{
    gauge_io_wr(I2C_CR1, 0u);
    for (unsigned i = 0; i < 4u; i++) {
        (void)gauge_io_rd(I2C_CR1);
    }
    gauge_io_wr(I2C_CR1, CR1_PE);
}

/* Until `flag` is set: false on any flag in `stop_on`, or 2 ms after t0. */
static bool wait_for(uint32_t flag, uint32_t stop_on, uint32_t t0)
{
    for (;;) {
        uint32_t isr = gauge_io_rd(I2C_ISR);
        if (isr & stop_on) {
            return false;
        }
        if (isr & flag) {
            return true;
        }
        if ((uint32_t)(gauge_io_ticks() - t0) >= GAUGE_IO_TIMEOUT_TICKS) {
            return false;
        }
    }
}

static bool transfer(uint8_t reg, uint16_t *value, uint32_t t0)
{
    const uint32_t errors = ISR_NACKF | ISR_BERR | ISR_ARLO;
    gauge_io_wr(I2C_ICR, ICR_ALL);
    gauge_io_wr(I2C_CR2, GAUGE_SADD | CR2_NBYTES(1) | CR2_START); /* the register number, no STOP */
    if (!wait_for(ISR_TXIS, errors, t0)) {
        return false;
    }
    gauge_io_wr(I2C_TXDR, reg);
    if (!wait_for(ISR_TC, errors, t0)) {
        return false;
    }
    gauge_io_wr(I2C_CR2, GAUGE_SADD | CR2_RD_WRN | CR2_NBYTES(2) | CR2_AUTOEND | CR2_START);
    if (!wait_for(ISR_RXNE, errors, t0)) {
        return false;
    }
    uint32_t lo = gauge_io_rd(I2C_RXDR) & 0xFFu;
    if (!wait_for(ISR_RXNE, errors, t0)) {
        return false;
    }
    uint32_t hi = gauge_io_rd(I2C_RXDR) & 0xFFu;
    if (!wait_for(ISR_STOPF, ISR_BERR | ISR_ARLO, t0)) {
        return false;
    }
    gauge_io_wr(I2C_ICR, ICR_ALL);
    *value = (uint16_t)(lo | hi << 8);
    return true;
}

/* One 16-bit register, 2 ms at most. */
static bool read16(uint8_t reg, uint16_t *value)
{
    uint32_t t0 = gauge_io_ticks();
    if (transfer(reg, value, t0)) {
        return true;
    }
    /* After a NACK the peripheral sends STOP by itself; anything else, or no STOP in time: reset it. */
    if ((gauge_io_rd(I2C_ISR) & (ISR_NACKF | ISR_BERR | ISR_ARLO)) == ISR_NACKF &&
        wait_for(ISR_STOPF, ISR_BERR | ISR_ARLO, t0)) {
        gauge_io_wr(I2C_ICR, ICR_ALL);
    } else {
        bus_reset();
    }
    return false;
}

uint8_t gauge_level(void)
{
    uint16_t v;
    if (!read16(GAUGE_STATUS, &v) || (v & STATUS_POR)) {
        return 0u;
    }
    if (!read16(GAUGE_FSTAT, &v) || (v & FSTAT_DNR)) {
        return 0u;
    }
    if (!read16(GAUGE_REPSOC, &v)) {
        return 0u;
    }
    unsigned level = (v >> 8) + 1u; /* 4.5: A0.12's formula */
    return (uint8_t)(level > 100u ? 100u : level);
}

void gauge_sample(gauge_sample_t *s)
{
    uint16_t current, temp;
    s->valid = false;
    s->current = 0;
    s->temp = 0;
    s->level = gauge_level();
    if (s->level == 0u || !read16(GAUGE_CURRENT, &current) || !read16(GAUGE_TEMP, &temp)) {
        return;
    }
    s->current = (int16_t)current;
    s->temp = (int8_t)(temp >> 8);
    s->valid = true;
}
