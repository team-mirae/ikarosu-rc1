/*
 * Topre vendor channel, v1 set (vendor-protocol.md). See vendor.h.
 *
 * Framing: request `AA AA cmd param n payload`, reply `55 55 cmd status 00 m data`, 64 bytes, zero-padded.
 *
 * SPDX-License-Identifier: MIT
 */
#include "vendor.h"

#include <string.h>

#include "topre.h"

#define STATUS_OK      0u
#define STATUS_REFUSED 1u
#define BLOCK_LEN      32u

static bool s_armed;

void vendor_init(void) { s_armed = false; }

bool vendor_handoff_armed(void) { return s_armed; }

static void reply_head(uint8_t *r, uint8_t cmd, uint8_t status, uint8_t m)
{
    memset(r, 0, VENDOR_REPORT_LEN);
    r[0] = 0x55u;
    r[1] = 0x55u;
    r[2] = cmd;
    r[3] = status;
    r[4] = 0x00u;
    r[5] = m;
}

/* C1 n: every block from Topre's pages, exactly as flash-layout.md "ROM blocks" maps them (core/topre.c). */
static void rom_block(uint8_t block, uint8_t out[BLOCK_LEN])
{
    const topre_sources_t src = {
        .identity = vendor_hook_identity(),
        .bank = vendor_hook_settings_bank(),
        .boot_page = vendor_hook_boot_record_page(),
        .small_journal = vendor_hook_small_journal_page(),
        .image_crc = vendor_hook_image_crc(),
    };
    topre_rom_block(block, &src, out);
}

vendor_result_t vendor_handle(const uint8_t *req_in, uint16_t len, uint8_t reply[VENDOR_REPORT_LEN])
{
    uint8_t req[VENDOR_REPORT_LEN];
    memset(req, 0, sizeof req);
    memcpy(req, req_in, len < VENDOR_REPORT_LEN ? len : VENDOR_REPORT_LEN);
    if (req[0] != 0xAAu || req[1] != 0xAAu) {
        return VENDOR_IGNORE;
    }
    uint8_t cmd = req[2];
    uint8_t arg = req[5]; /* first payload byte; zero when the payload is empty */

    switch (cmd) {
    case VCMD_SESSION:
        reply_head(reply, cmd, STATUS_OK, 0);
        return VENDOR_REPLY;

    case VCMD_INFO:
        reply_head(reply, cmd, STATUS_OK, 12);
        topre_model(vendor_hook_identity(), &reply[6]); /* C1HJ0000 unless bytes 0-2 are "C1H" */
        reply[14] = (uint8_t)(RC1_TOPRE_VERSION >> 24);
        reply[15] = (uint8_t)(RC1_TOPRE_VERSION >> 16);
        reply[16] = (uint8_t)(RC1_TOPRE_VERSION >> 8);
        reply[17] = (uint8_t)RC1_TOPRE_VERSION;
        return VENDOR_REPLY;

    case VCMD_ROM_READ:
        reply_head(reply, cmd, STATUS_OK, BLOCK_LEN);
        rom_block(arg, &reply[6]);
        return VENDOR_REPLY;

    case VCMD_RAM_READ:
        if (arg < RAM_BLOCK_LIVE_KEYS) {
            reply_head(reply, cmd, STATUS_OK, RAM_BLOCK_LIVE_LEN);
            vendor_hook_live_block(arg, &reply[6]);
        } else if (arg == RAM_BLOCK_MODEL_CODE) {
            reply_head(reply, cmd, STATUS_OK, 1);
            reply[6] = RC1_MODEL_CODE;
        } else if (arg == RAM_BLOCK_POWER) {
            reply_head(reply, cmd, STATUS_OK, RAM_BLOCK_POWER_LEN);
            vendor_hook_power(&reply[6]);
        } else if (arg == RAM_BLOCK_BATTERY) {
            uint8_t p[RAM_BLOCK_POWER_LEN];
            vendor_hook_power(p);
            reply_head(reply, cmd, STATUS_OK, 1);
            reply[6] = p[3];
        } else if (arg == 158u || arg == 160u) { /* BT slot, last slot: their encoding is not known */
            reply_head(reply, cmd, STATUS_OK, 1);
            reply[6] = 0u;
        } else {
            reply_head(reply, cmd, STATUS_OK, 0);
        }
        return VENDOR_REPLY;

    case VCMD_E0:
        if (!vendor_hook_usb_mode()) {
            reply_head(reply, cmd, STATUS_REFUSED, 0); /* the updater path needs the cable */
            return VENDOR_REPLY;
        }
        if (s_armed) { /* already armed and counting down: answer again, write nothing */
            reply_head(reply, cmd, STATUS_OK, 0);
            return VENDOR_REPLY;
        }
        if (!vendor_hook_e0_arm()) {
            reply_head(reply, cmd, STATUS_REFUSED, 0); /* record did not verify: no reset, carry on */
            return VENDOR_REPLY;
        }
        s_armed = true;
        reply_head(reply, cmd, STATUS_OK, 0);
        return VENDOR_REPLY_THEN_HANDOFF;

    default:
        /* C0, C2 (block 191 above all), C4, C5, the A commands, E1-E3 and every other byte. */
        reply_head(reply, cmd, STATUS_REFUSED, 0);
        return VENDOR_REPLY;
    }
}
