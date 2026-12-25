/*
 * Topre's settings area, read-only. See topre.h; block numbers and offsets are flash-layout.md's.
 *
 * SPDX-License-Identifier: MIT
 */
#include "topre.h"

#include <string.h>

#include "calib.h"
#include "crc16.h"
#include "journal.h"

/* Identity page bytes (flash-layout.md "Identity page"). */
#define ID_CALIB_FLAG 128u
#define ID_P1         130u /* P1-P7: seven LE16 at 130, 132, ..., 142 */

/* Bank offsets (flash-layout.md "Bank layout"). */
#define S_ACTIVE_MAP 0x0001u
#define S_POINTS     0x0100u /* + 8p: +0 depth LE16, +2/+3 rapid-trigger sensitivities, +4 flag */
#define S_MACROS     0x0800u /* + 0xC0 n: +0x00 name (16 bytes), +0x20 48 LE16 words */
#define S_KEY_BASE   0x2800u /* R(k) = S_KEY_BASE + 0x80 (k - 1), key number k = 1-128 */

static uint32_t rec(unsigned key_number) { return S_KEY_BASE + 0x80u * (key_number - 1u); }

uint32_t topre_eco_seconds(const uint8_t *bank)
{
    switch (bank ? bank[0x00E0] : 1u) {
    case 0u:
        return 900u;
    case 2u:
        return 2700u;
    case 3u:
        return bank[0x00E1] ? bank[0x00E1] * 60u : 3600u;
    case 4u:
        return 0u;
    default: /* Lv2, or a value A0.12 never writes */
        return 1800u;
    }
}

bool topre_bank_valid(const uint8_t *bank)
{
    uint16_t stored = (uint16_t)(bank[TOPRE_BANK_CRC] | (bank[TOPRE_BANK_CRC + 1u] << 8));
    return crc16_mcrf4xx(bank, TOPRE_BANK_CRC) == stored;
}

const uint8_t *topre_pick_bank(const uint8_t *bank_a, const uint8_t *bank_b)
{
    bool a = topre_bank_valid(bank_a), b = topre_bank_valid(bank_b);
    if (a && b) {
        /* computed without wrap: A = 255 never selects B */
        return ((unsigned)bank_b[TOPRE_BANK_SEQ] == (unsigned)bank_a[TOPRE_BANK_SEQ] + 1u) ? bank_b : bank_a;
    }
    return a ? bank_a : (b ? bank_b : NULL);
}

void topre_model(const uint8_t *identity, uint8_t out[8])
{
    if (identity[0] == 'C' && identity[1] == '1' && identity[2] == 'H') {
        memcpy(out, identity, 8); /* bytes 3-7 are not checked */
    } else {
        memcpy(out, "C1HJ0000", 8);
    }
}

/* Bank byte x, or 0 when there is no valid bank (our rule). */
static uint8_t sb(const uint8_t *bank, uint32_t x) { return bank ? bank[x] : 0u; }

/* "BE16 of x": S[x+1], then S[x]. */
static void be16(uint8_t *out, const uint8_t *bank, uint32_t x)
{
    out[0] = sb(bank, x + 1u);
    out[1] = sb(bank, x);
}

/* Block 190: the start-up view A0.12 leaves in flash, computed without writing. */
static void small_journal_view(const uint8_t *page, uint8_t out[5])
{
    if (journal_current(page) < 0) {
        static const uint8_t none[5] = {4, 0, 0, 0, 0};
        memcpy(out, none, 5);
        return;
    }
    uint8_t r[JOURNAL_SLOT_SIZE];
    journal_read_current(page, r);
    if (r[0] > 4u) {
        out[0] = 4u;
        memcpy(&out[1], r, 4);
    } else {
        memcpy(out, r, 5);
    }
}

void topre_rom_block(uint8_t block, const topre_sources_t *src, uint8_t out[TOPRE_BLOCK_LEN])
{
    const uint8_t *id = src->identity;
    const uint8_t *s = src->bank;
    memset(out, 0, TOPRE_BLOCK_LEN);

    if (block <= 3u) { /* identity page; 2 and 3 are swapped against the page order */
        static const uint8_t from[4] = {0, 32, 96, 64};
        memcpy(out, id + from[block], TOPRE_BLOCK_LEN);
        if (block == 0u) {
            topre_model(id, out);
        }
    } else if (block == 4u) { /* APC point flags */
        for (unsigned p = 0; p < 16u; p++) {
            out[2u * p] = sb(s, S_POINTS + 8u * p + 4u);
        }
    } else if (block == 5u || block == 6u) { /* APC point depths / +2 */
        for (unsigned p = 0; p < 16u; p++) {
            be16(&out[2u * p], s, S_POINTS + 8u * p + (block == 5u ? 0u : 2u));
        }
    } else if (block == 7u) {
        out[0] = sb(s, 0x003u);
    } else if (block >= 8u && block <= 39u) { /* macros: 8 + 4n name, 9-11 + 4n words */
        unsigned n = (block - 8u) / 4u, m = (block - 8u) % 4u;
        uint32_t base = S_MACROS + 0xC0u * n;
        if (m == 0u) {
            for (unsigned i = 0; i < 16u; i++) {
                out[i] = sb(s, base + i);
            }
        } else {
            for (unsigned j = 0; j < 16u; j++) {
                be16(&out[2u * j], s, base + 0x20u + 2u * (16u * (m - 1u) + j));
            }
        }
    } else if (block >= 40u && block <= 44u) { /* profile names */
        for (unsigned i = 0; i < 32u; i++) {
            out[i] = sb(s, 0x020u + 32u * (block - 40u) + i);
        }
    } else if (block == 45u) { /* not swapped */
        for (unsigned i = 0; i < 16u; i++) {
            out[2u * i] = sb(s, 0x180u + 8u * i);
            out[2u * i + 1u] = sb(s, 0x181u + 8u * i);
        }
    } else if (block == 46u || block == 47u || block == 136u || block == 137u) { /* per-key flag bitmaps */
        unsigned e = (block == 46u) ? 0u : (block == 47u) ? 1u : (block == 136u) ? 2u : 3u;
        for (unsigned i = 0; i < 16u; i++) {
            unsigned acc = 0u, bits = 0u;
            for (unsigned b = 0; b < 8u; b++) {
                uint32_t r = rec(8u * i + b + 1u) + 8u * e;
                acc |= (unsigned)sb(s, r + 1u) << b; /* the whole byte is shifted */
                bits |= (sb(s, r + 2u) & 1u) << b;
            }
            out[i] = (uint8_t)acc;
            out[16u + i] = (uint8_t)bits;
        }
    } else if (block == 48u) {
        out[0] = sb(s, S_ACTIVE_MAP);
        for (unsigned e = 0; e < 4u; e++) {
            out[16u + e] = sb(s, rec(1u) + 8u * e + 3u);
        }
    } else if (block == 49u) {
        out[0] = sb(s, 0x002u);
    } else if (block == 50u || block == 51u) {
        out[0] = sb(s, 0x0C0u + (block - 50u));
    } else if (block == 52u) {
        out[0] = sb(s, 0x0E0u);
    } else if (block == 53u) {
        out[0] = sb(s, 0x005u);
    } else if (block == 54u) {
        for (unsigned i = 0; i < 3u; i++) {
            out[i] = sb(s, 0x0E1u + i);
        }
    } else if (block == 55u) { /* calibration parameters: flag, P1 low byte, P2-P7 as stored */
        out[0] = id[ID_CALIB_FLAG];
        out[1] = id[ID_P1];
        memcpy(&out[2], id + ID_P1 + 2u, 12);
    } else if ((block >= 56u && block <= 63u) || (block >= 138u && block <= 145u)) { /* APC point index per key */
        unsigned e = (block >= 138u) ? 2u + (block - 138u) / 4u : (block - 56u) / 4u;
        unsigned q = (block >= 138u) ? (block - 138u) % 4u : (block - 56u) % 4u;
        for (unsigned j = 0; j < 32u; j++) {
            out[j] = sb(s, rec(32u * q + j + 1u) + 8u * e);
        }
    } else if ((block >= 64u && block <= 95u) || (block >= 146u && block <= 177u)) { /* keymap layers */
        static const uint8_t field[8] = {0x20, 0x22, 0x28, 0x2A, 0x30, 0x32, 0x38, 0x3A};
        unsigned g = (block >= 146u) ? 4u + (block - 146u) / 8u : (block - 64u) / 8u;
        unsigned q = (block >= 146u) ? (block - 146u) % 8u : (block - 64u) % 8u;
        for (unsigned j = 0; j < 16u; j++) {
            be16(&out[2u * j], s, rec(16u * q + j + 1u) + field[g]);
        }
    } else if (block == 190u) {
        small_journal_view(src->small_journal, out);
    } else if (block == 191u) {
        uint8_t r[JOURNAL_SLOT_SIZE];
        journal_read_current(src->boot_page, r); /* zeros when absent */
        uint16_t crc = (uint16_t)(r[BOOT_REC_CRC_LO] | (r[BOOT_REC_CRC_LO + 1u] << 8));
        if (crc == 0u) {
            crc = src->image_crc; /* our rule: CONNECT drops a device whose CRC reads zero */
        }
        out[0] = r[BOOT_REC_FLAG];
        out[2] = (uint8_t)(crc >> 8);
        out[3] = (uint8_t)crc;
        out[4] = sb(s, 0x000u);
        out[8] = sb(s, 0x200u);
    }
    /* 96-135, 178-189 and 192-255: 32 zero bytes */
}

void topre_load_calibration(const uint8_t *identity, const uint8_t *bank)
{
    calib_params_t p = CALIB_DEFAULT_PARAMS;
    if (identity[ID_CALIB_FLAG] == 0x01u) {
        uint16_t v[7];
        for (unsigned i = 0; i < 7u; i++) {
            v[i] = (uint16_t)(identity[ID_P1 + 2u * i] | (identity[ID_P1 + 2u * i + 1u] << 8));
        }
        p = (calib_params_t){v[0], v[1], v[2], v[3], v[4], v[5], v[6]};
        /* Guard (QUESTIONS.md): a span floor of 0 or above the ADC range cannot drive the scale function. */
        if (p.min_span == 0u || p.min_span > 4095u || p.initial_rest > 4095u) {
            p = CALIB_DEFAULT_PARAMS;
        }
    }
    calib_init(&p);
    if (bank == NULL) {
        return; /* both banks invalid: stock points, maps and active map (our rule) */
    }
    for (unsigned pt = 0; pt < CALIB_POINTS; pt++) {
        uint16_t depth = (uint16_t)(bank[S_POINTS + 8u * pt] | (bank[S_POINTS + 8u * pt + 1u] << 8));
        if (depth >= 1u && depth <= 400u) { /* 0.01-4.00 mm; anything else keeps the stock point */
            calib_set_point_depth((uint8_t)pt, depth);
        }
    }
    for (unsigned e = 0; e < CALIB_APC_MAPS; e++) {
        for (unsigned k = 0; k < 128u; k++) {
            uint8_t point = bank[rec(k + 1u) + 8u * e];
            if (point < CALIB_POINTS) { /* out of range keeps the stock assignment */
                calib_set_key_point((uint8_t)e, (uint8_t)k, point);
            }
        }
    }
    calib_set_active_map(bank[S_ACTIVE_MAP]); /* 0-3; anything else keeps map 2 (APC3) */
}
