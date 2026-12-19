/*
 * VIA protocol 9 / Vial protocol 6 commands. See vial.h; section numbers are vial.md's.
 *
 * SPDX-License-Identifier: MIT
 */
#include "vial.h"

#include <string.h>

#include "keymap.h"
#include "vial_definition.h"
#include "vial_store.h"

#define BUFFER_BYTES (KEYMAP_LAYERS * KEY_COUNT * 2u) /* 1024: 12/13 addressing, layer then row then col */
#define CHUNK_MAX    28u                              /* 32-byte report minus the 4 header bytes */

static bool s_changed;

/* 4: 04 / 12 read the stored keycode; outside 4 x 8 x 16 read 0000. */
static uint16_t code_at(unsigned layer, unsigned key)
{
    return layer < KEYMAP_LAYERS && key < KEY_COUNT ? keymap_ram.code[layer][key] : 0x0000u;
}

/* 4: 05 / 13 store the keycode as received (5); outside the matrix or layer >= 4: ignored. */
static void set_code(unsigned layer, unsigned key, uint16_t code)
{
    if (layer < KEYMAP_LAYERS && key < KEY_COUNT && keymap_ram.code[layer][key] != code) {
        keymap_ram.code[layer][key] = code;
        s_changed = true;
    }
}

static unsigned key_of(unsigned row, unsigned col)
{
    return row < VIAL_ROWS && col < VIAL_COLS ? row * VIAL_COLS + col : KEY_COUNT; /* KEY_COUNT = outside */
}

static void put32be(uint8_t *p, uint32_t v)
{
    p[0] = (uint8_t)(v >> 24);
    p[1] = (uint8_t)(v >> 16);
    p[2] = (uint8_t)(v >> 8);
    p[3] = (uint8_t)v;
}

/* Store the part of [off, off + size) that lies inside `len` bytes; the rest is ignored. */
static void store_bytes(uint8_t *dst, unsigned len, unsigned off, unsigned size, const uint8_t *src)
{
    for (unsigned i = 0; i < size && off + i < len; i++) {
        if (dst[off + i] != src[i]) {
            dst[off + i] = src[i];
            s_changed = true;
        }
    }
}

/* 6: no gate. Unlock status, start and poll all say: unlocked, nothing in progress, no unlock keys. */
static void unlocked_reply(uint8_t *resp)
{
    memset(resp, 0xFF, VIAL_REPORT_LEN);
    resp[0] = 1u;
    resp[1] = 0u;
}

/* 4.1: FE, the Vial sub-command in req[1]. */
static void vial_cmd(const uint8_t *req, uint8_t *resp)
{
    switch (req[1]) {
    case 0x00: /* keyboard ID */
        memset(resp, 0, VIAL_REPORT_LEN);
        resp[0] = 0x06; /* Vial protocol 6, 32-bit little-endian */
        memcpy(&resp[4], VIAL_KEYBOARD_ID, 8);
        break;
    case 0x01: /* definition size, little-endian */
        memset(resp, 0, VIAL_REPORT_LEN);
        resp[0] = (uint8_t)VIAL_DEFINITION_SIZE;
        resp[1] = (uint8_t)(VIAL_DEFINITION_SIZE >> 8);
        resp[2] = (uint8_t)(VIAL_DEFINITION_SIZE >> 16);
        resp[3] = (uint8_t)(VIAL_DEFINITION_SIZE >> 24);
        break;
    case 0x02: { /* definition page (little-endian page number); past the end FF */
        uint32_t page = (uint32_t)req[2] | (uint32_t)req[3] << 8;
        memset(resp, 0xFF, VIAL_REPORT_LEN);
        for (uint32_t i = 0; i < VIAL_REPORT_LEN; i++) {
            uint32_t at = page * VIAL_REPORT_LEN + i;
            if (at < VIAL_DEFINITION_SIZE) {
                resp[i] = VIAL_DEFINITION[at];
            }
        }
        break;
    }
    case 0x03: /* get encoder: none */
        memset(resp, 0, VIAL_REPORT_LEN);
        resp[1] = 0x01;
        resp[3] = 0x01;
        break;
    case 0x04: /* set encoder: ignored, echo */
        break;
    case 0x05: /* unlock status */
    case 0x06: /* unlock start */
    case 0x07: /* unlock poll */
        unlocked_reply(resp);
        break;
    case 0x08: /* lock: accepted, changes nothing (there is no lock) */
        memset(resp, 0xFF, VIAL_REPORT_LEN);
        break;
    case 0x0D: { /* dynamic entries: 8 combos, nothing else */
        uint8_t op = req[2], idx = req[3];
        if (op == 0x00) {
            memset(resp, 0, VIAL_REPORT_LEN);
            resp[1] = KEYMAP_COMBOS;
        } else if (op == 0x03) { /* get combo */
            memset(resp, 0, VIAL_REPORT_LEN);
            if (idx < KEYMAP_COMBOS) {
                memcpy(&resp[1], &keymap_ram.combos[idx * KEYMAP_COMBO_BYTES], KEYMAP_COMBO_BYTES);
            } else {
                resp[0] = 1u;
            }
        } else if (op == 0x04) { /* set combo, stored verbatim */
            if (idx < KEYMAP_COMBOS) {
                store_bytes(keymap_ram.combos, sizeof keymap_ram.combos, idx * KEYMAP_COMBO_BYTES,
                            KEYMAP_COMBO_BYTES, &req[4]);
            }
            memset(resp, 0, VIAL_REPORT_LEN);
            resp[0] = idx < KEYMAP_COMBOS ? 0u : 1u;
        } else {
            memset(resp, 0xFF, VIAL_REPORT_LEN);
        }
        break;
    }
    default: /* 09-0C QMK settings (none), anything else */
        memset(resp, 0xFF, VIAL_REPORT_LEN);
        break;
    }
}

bool vial_handle(const uint8_t req[VIAL_REPORT_LEN], uint8_t resp[VIAL_REPORT_LEN], uint32_t now)
{
    memcpy(resp, req, VIAL_REPORT_LEN); /* 2: bytes a command does not set echo the request */
    s_changed = false;
    switch (req[0]) {
    case 0x01: /* protocol version 9 */
        resp[1] = 0x00;
        resp[2] = 0x09;
        break;
    case 0x02: /* get keyboard value */
        switch (req[1]) {
        case 0x01: /* uptime */
            put32be(&resp[2], now);
            break;
        case 0x02: /* layout options: none (JIS only) */
            put32be(&resp[2], 0u);
            break;
        case 0x03: /* switch matrix state: always refused (6) */
            memset(resp, 0, VIAL_REPORT_LEN);
            resp[0] = 0xFF;
            break;
        case 0x04:
            put32be(&resp[2], 4u);
            break;
        default:
            resp[0] = 0xFF;
            break;
        }
        break;
    case 0x03: /* set keyboard value: layout options accepted, nothing stored */
        if (req[1] != 0x02) {
            resp[0] = 0xFF;
        }
        break;
    case 0x04: { /* get keycode */
        uint16_t c = code_at(req[1], key_of(req[2], req[3]));
        resp[4] = (uint8_t)(c >> 8);
        resp[5] = (uint8_t)c;
        break;
    }
    case 0x05: /* set keycode: accepted with no chord (6) */
        set_code(req[1], key_of(req[2], req[3]), (uint16_t)(req[4] << 8 | req[5]));
        break;
    case 0x0A: /* dynamic keymap reset (7.5) */
        s_changed = keymap_reset_defaults();
        break;
    case 0x0B: /* bootloader jump: a plain MCU reset by the caller, no reply */
        return false;
    case 0x0C: /* macro count */
        resp[1] = KEYMAP_MACROS;
        break;
    case 0x0D: /* macro buffer size */
        resp[1] = 0x00;
        resp[2] = KEYMAP_MACRO_BYTES;
        break;
    case 0x0E: { /* macro get buffer; past the end: echo */
        unsigned off = (unsigned)(req[1] << 8 | req[2]), size = req[3] > CHUNK_MAX ? CHUNK_MAX : req[3];
        for (unsigned i = 0; i < size && off + i < KEYMAP_MACRO_BYTES; i++) {
            resp[4 + i] = keymap_ram.macros[off + i];
        }
        break;
    }
    case 0x0F: { /* macro set buffer, stored verbatim (never played) */
        unsigned off = (unsigned)(req[1] << 8 | req[2]), size = req[3] > CHUNK_MAX ? CHUNK_MAX : req[3];
        store_bytes(keymap_ram.macros, KEYMAP_MACRO_BYTES, off, size, &req[4]);
        break;
    }
    case 0x10: { /* macro reset */
        static const uint8_t ZERO[KEYMAP_MACRO_BYTES];
        store_bytes(keymap_ram.macros, KEYMAP_MACRO_BYTES, 0, KEYMAP_MACRO_BYTES, ZERO);
        break;
    }
    case 0x11: /* layer count */
        resp[1] = KEYMAP_LAYERS;
        break;
    case 0x12:   /* dynamic keymap get buffer */
    case 0x13: { /* dynamic keymap set buffer */
        unsigned off = (unsigned)(req[1] << 8 | req[2]);
        unsigned size = (req[3] > CHUNK_MAX ? CHUNK_MAX : req[3]) & ~1u;
        for (unsigned i = 0; i < size; i += 2u) {
            unsigned at = off + i, n = at / 2u;
            unsigned layer = at < BUFFER_BYTES && !(at & 1u) ? n / KEY_COUNT : KEYMAP_LAYERS; /* past 1024: 0000 */
            unsigned key = n % KEY_COUNT;
            if (req[0] == 0x12) {
                uint16_t c = code_at(layer, key);
                resp[4 + i] = (uint8_t)(c >> 8);
                resp[5 + i] = (uint8_t)c;
            } else {
                set_code(layer, key, (uint16_t)(req[4 + i] << 8 | req[5 + i]));
            }
        }
        break;
    }
    case 0x14: /* get encoder: none */
        resp[4] = 0x00;
        resp[5] = 0x01;
        break;
    case 0x15: /* set encoder: ignored, echo */
        break;
    case 0xFE:
        vial_cmd(req, resp);
        break;
    default: /* 06-09 lighting and custom values, anything unknown */
        resp[0] = 0xFF;
        break;
    }
    if (s_changed) {
        vstore_changed(now); /* 7.4: a save 500 ms after the last change */
    }
    return true;
}
