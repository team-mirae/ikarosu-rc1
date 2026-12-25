/*
 * Topre's vendor channel on interface 2 (vendor-protocol.md): the v1 set ("What v1 must implement"): 01, 02, C1 for
 * every block (byte-exact sources in core/topre.c), C3, E0; everything else refused with `55 55 cmd 01 00 00`. Pure logic: flash, the image CRC and the
 * E0 flash write are reached through the hooks below (usb/usb_app.c on the target, the host tests' mocks).
 *
 * SPDX-License-Identifier: MIT
 */
#ifndef RC1_VENDOR_H
#define RC1_VENDOR_H

#include <stdbool.h>
#include <stdint.h>

#define VENDOR_REPORT_LEN 64u

/* Version reported in 02 and in the .rfb footer (REENGINEER.md "Version A0.0n"): 0A 00 00 01 = A0.01. The build
 * passes it; it must never be newer than A0.12 (0A 00 01 02) and byte 0 must be 0x0A. */
#ifndef RC1_TOPRE_VERSION
#define RC1_TOPRE_VERSION 0x0A000001u
#endif
_Static_assert((RC1_TOPRE_VERSION >> 24) == 0x0Au, "version byte 0 must be 0x0A (never 0x0B: boot version)");
_Static_assert(RC1_TOPRE_VERSION <= 0x0A000102u, "version must not be newer than A0.12");

#define VCMD_SESSION   0x01u
#define VCMD_INFO      0x02u
#define VCMD_ROM_READ  0xC1u
#define VCMD_ROM_WRITE 0xC2u
#define VCMD_RAM_READ  0xC3u
#define VCMD_E0        0xE0u

#define ROM_BLOCK_SMALL_JOURNAL 190u
#define ROM_BLOCK_BOOT_STATUS   191u
#define RAM_BLOCK_LIVE_KEYS     128u /* C3 0-127: per-key live record, 24 bytes (calibration.md) */
#define RAM_BLOCK_LIVE_LEN      24u
#define RAM_BLOCK_MODEL_CODE    157u
#define RAM_BLOCK_BATTERY       159u /* battery level, percent */
#define RAM_BLOCK_POWER         200u /* ours (0.7.0): power status, 16 bytes (core/power_status.h) */
#define RAM_BLOCK_POWER_LEN     16u
#define RC1_MODEL_CODE          0x93u

typedef enum {
    VENDOR_IGNORE = 0,        /* not a request (no AA AA): no reply */
    VENDOR_REPLY,             /* send `reply` */
    VENDOR_REPLY_THEN_HANDOFF /* send `reply`, then the E0 hand-off delay, detach and reset */
} vendor_result_t;

void vendor_init(void);
/* One request (an output report, up to 64 bytes; shorter ones are zero-padded) -> one reply in reply[64]. */
vendor_result_t vendor_handle(const uint8_t *req, uint16_t len, uint8_t reply[VENDOR_REPORT_LEN]);
/* E0 was accepted (the boot record is armed); later E0s are answered without writing again. */
bool vendor_handoff_armed(void);

/* ---- hooks (provided by the application or the tests) -------------------------------------------------------- */
const uint8_t *vendor_hook_identity(void);           /* 160 bytes: the identity page (0x08030000) */
const uint8_t *vendor_hook_settings_bank(void);      /* the settings bank chosen at start-up, or NULL (both invalid) */
const uint8_t *vendor_hook_boot_record_page(void);   /* page 97, 2048 bytes */
const uint8_t *vendor_hook_small_journal_page(void); /* page 98, 2048 bytes */
uint16_t vendor_hook_image_crc(void);                /* CRC-16/MCRF4XX of our 128 KB application region */
bool vendor_hook_usb_mode(void);                     /* true on USB (PC6 low) */
/* C3 n, n < 128: the key record of key index n, 24 bytes (calibration.md "C3 live blocks"). */
void vendor_hook_live_block(uint8_t n, uint8_t out[RAM_BLOCK_LIVE_LEN]);
void vendor_hook_power(uint8_t out[RAM_BLOCK_POWER_LEN]); /* byte 3 = battery level, 0 = unknown */
bool vendor_hook_e0_arm(void);                       /* append the E0 boot record, read back, true if verified */

#endif /* RC1_VENDOR_H */
