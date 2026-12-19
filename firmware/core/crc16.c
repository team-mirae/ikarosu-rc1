/*
 * CRC-16/MCRF4XX, bitwise (no table: the only large input is the 128 KB application region, once at boot).
 *
 * SPDX-License-Identifier: MIT
 */
#include "crc16.h"

uint16_t crc16_mcrf4xx_update(uint16_t crc, const uint8_t *data, size_t len)
{
    while (len--) {
        crc ^= *data++;
        for (unsigned i = 0; i < 8u; i++) {
            crc = (crc & 1u) ? (uint16_t)((crc >> 1) ^ 0x8408u) : (uint16_t)(crc >> 1);
        }
    }
    return crc;
}
