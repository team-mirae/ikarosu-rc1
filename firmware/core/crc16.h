/*
 * CRC-16/MCRF4XX (updater-handoff.md, "The .rfb container"): reflected polynomial 0x8408, initial value 0xFFFF,
 * no final XOR. Check value: CRC of ASCII "123456789" = 0x6F91.
 *
 * SPDX-License-Identifier: MIT
 */
#ifndef RC1_CRC16_H
#define RC1_CRC16_H

#include <stddef.h>
#include <stdint.h>

#define CRC16_MCRF4XX_INIT 0xFFFFu

uint16_t crc16_mcrf4xx_update(uint16_t crc, const uint8_t *data, size_t len);
static inline uint16_t crc16_mcrf4xx(const uint8_t *data, size_t len)
{
    return crc16_mcrf4xx_update(CRC16_MCRF4XX_INIT, data, len);
}

#endif /* RC1_CRC16_H */
