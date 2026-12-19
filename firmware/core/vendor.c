/*
 * Topre vendor channel, v1 set (vendor-protocol.md). See vendor.h.
 *
 * Framing: request `AA AA cmd param n payload`, reply `55 55 cmd status 00 m data`, 64 bytes, zero-padded.
 *
 * SPDX-License-Identifier: MIT
 */
#include "vendor.h"

#include <string.h>

#include "journal.h"

#define STATUS_OK      0u
#define STATUS_REFUSED 1u
#define IDENTITY_LEN   160u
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

/* Model bytes 0-7 for 02 and ROM block 0: the identity block's, or C1HJ0000 when bytes 0-3 are not "C1HJ"
 * (vendor-protocol.md, "02 device info": our own rule). */
static void model_bytes(uint8_t out[8])
{
    const uint8_t *id = vendor_hook_identity();
    if (memcmp(id, "C1HJ", 4) == 0) {
        memcpy(out, id, 8);
    } else {
        memcpy(out, "C1HJ0000", 8);
    }
}

static void rom_block(uint8_t block, uint8_t out[BLOCK_LEN])
{
    memset(out, 0, BLOCK_LEN);
    if (block < IDENTITY_LEN / BLOCK_LEN) { /* 0-4: the identity page verbatim */
        memcpy(out, vendor_hook_identity() + (unsigned)block * BLOCK_LEN, BLOCK_LEN);
        if (block == 0u) {
            model_bytes(out);
        }
    } else if (block == ROM_BLOCK_SMALL_JOURNAL) { /* current small-journal record, bytes 0-4 */
        uint8_t rec[JOURNAL_SLOT_SIZE];
        journal_read_current(vendor_hook_small_journal_page(), rec);
        memcpy(out, rec, 5);
    } else if (block == ROM_BLOCK_BOOT_STATUS) { /* flag, 0, application CRC big-endian */
        uint8_t rec[JOURNAL_SLOT_SIZE];
        journal_read_current(vendor_hook_boot_record_page(), rec);
        uint16_t crc = (uint16_t)(rec[BOOT_REC_CRC_LO] | (rec[BOOT_REC_CRC_LO + 1u] << 8));
        if (crc == 0u) {
            crc = vendor_hook_image_crc(); /* CONNECT drops a device whose CRC reads zero */
        }
        out[0] = rec[BOOT_REC_FLAG];
        out[1] = 0u;
        out[2] = (uint8_t)(crc >> 8);
        out[3] = (uint8_t)crc;
    }
    /* every other block, 5-189 and 192-255: 32 zero bytes */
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
        model_bytes(&reply[6]);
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
        if (arg == RAM_BLOCK_MODEL_CODE) {
            reply_head(reply, cmd, STATUS_OK, 1);
            reply[6] = RC1_MODEL_CODE;
        } else if (arg >= 158u && arg <= 160u) { /* BT slot, battery, last slot: not known in this image */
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
