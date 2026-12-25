/*
 * Topre's settings area, read-only (flash-layout.md): the identity page's model rule, the choice between the two
 * settings banks, the exact source of every `C1` ROM block ("ROM blocks (C1): where A0.12 gets each one"), and the
 * calibration inputs A0.12 takes from these pages (calibration.md "Stored parameters", "Actuation point (APC)").
 * Pure logic over page images: on the target the pointers are flash addresses, in the host tests arrays. Nothing
 * here writes flash.
 *
 * SPDX-License-Identifier: MIT
 */
#ifndef RC1_TOPRE_H
#define RC1_TOPRE_H

#include <stdbool.h>
#include <stdint.h>

#define TOPRE_IDENTITY_LEN 160u    /* bytes 0-159 of page 96 are used */
#define TOPRE_BANK_SIZE    0x7000u /* each settings bank (14 pages) */
#define TOPRE_BANK_SEQ     0x6FFDu /* sequence number */
#define TOPRE_BANK_CRC     0x6FFEu /* CRC-16/MCRF4XX of 0x0000-0x6FFD, little-endian */
#define TOPRE_BANK_NAME    0x0020u /* the first of five 32-byte names, ASCII, 0-padded: the device name */
#define TOPRE_BLOCK_LEN    32u

/* Topre's eco setting (power.md 7.1, 7.2; bank 0x00E0 level, 0x00E1 Lv4 minutes): seconds without a key before a
 * connected keyboard on battery powers off; 0 = eco off, never. Lv2's 30 minutes without a valid bank. */
uint32_t topre_eco_seconds(const uint8_t *bank);

/* Valid when the CRC matches; nothing else is checked. */
bool topre_bank_valid(const uint8_t *bank);
/* A0.12's choice (flash-layout.md "Which bank A0.12 loads"), without its repair writes: both valid -> B if
 * seq(B) == seq(A) + 1 computed without wrap, else A; one valid -> that one; none -> NULL. */
const uint8_t *topre_pick_bank(const uint8_t *bank_a, const uint8_t *bank_b);

/* Bytes 0-7 of the identity page after the model validity rule: as stored when bytes 0-2 are "C1H", else
 * "C1HJ0000". */
void topre_model(const uint8_t *identity, uint8_t out[8]);

typedef struct {
    const uint8_t *identity;      /* page 96, at least 160 bytes */
    const uint8_t *bank;          /* the chosen settings bank, or NULL when both are invalid */
    const uint8_t *boot_page;     /* page 97 */
    const uint8_t *small_journal; /* page 98 */
    uint16_t image_crc;           /* our image's inner CRC: block 191 bytes 2-3 when the boot record's is zero */
} topre_sources_t;

/* `C1` block n, 32 bytes, as our application serves it (flash-layout.md "What our application serves"). */
void topre_rom_block(uint8_t block, const topre_sources_t *src, uint8_t out[TOPRE_BLOCK_LEN]);

/* Calibration inputs: parameters from identity bytes 128-143 (flag 0x01, else the defaults; P1 16-bit), active
 * APC map, point depths and per-key point indices from the bank (stock values when bank is NULL). Values outside
 * what the scale function can use are replaced by stock ones (QUESTIONS.md). Calls calib_init and the setters. */
void topre_load_calibration(const uint8_t *identity, const uint8_t *bank);

#endif /* RC1_TOPRE_H */
