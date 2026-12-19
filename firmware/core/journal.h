/*
 * The 32-byte-slot journal format of the settings pages 97 (boot record) and 98 (small journal), and the boot
 * record E0 appends (flash-layout.md, "Journal format" and "Boot record"; updater-handoff.md, "E0 in our
 * application"). Pure logic over a page image in memory: on the target the page pointer is the flash address
 * itself, in the host tests an array. Nothing here writes flash (platform/flash.c does).
 *
 * SPDX-License-Identifier: MIT
 */
#ifndef RC1_JOURNAL_H
#define RC1_JOURNAL_H

#include <stdbool.h>
#include <stdint.h>

#define JOURNAL_PAGE_SIZE 2048u
#define JOURNAL_SLOT_SIZE 32u
#define JOURNAL_SLOTS     64u
#define JOURNAL_MARKER    0x03u

/* Boot record fields (page 97). */
#define BOOT_REC_CRC_LO   0u /* application CRC, little-endian, bytes 0-1: written by the updater, never by us */
#define BOOT_REC_FLAG     2u /* 0 = start the application, 1 = update requested (E0), 2 = post-update */
#define BOOT_FLAG_UPDATE  1u

/* NOT(sum of bytes 0-30) & 0xFF. */
uint8_t journal_checksum(const uint8_t *rec);
/* Byte 30 = 0x03 and byte 31 = the checksum. */
bool journal_slot_valid(const uint8_t *slot);
/* All 32 bytes 0xFF. */
bool journal_slot_blank(const uint8_t *slot);
/* The current record: the valid slot with the highest address, or -1 when none is valid ("absent"). */
int journal_current(const uint8_t *page);
/* Copy the current record into out, or 32 zero bytes when it is absent. */
void journal_read_current(const uint8_t *page, uint8_t out[JOURNAL_SLOT_SIZE]);
/* Set byte 30 = 0x03 and byte 31 = the checksum. */
void journal_seal(uint8_t rec[JOURNAL_SLOT_SIZE]);
/* Where the safe append writes (flash-layout.md steps 3): the slot after the current one when it exists and is
 * blank; otherwise slot 0 after an erase (*erase_first = true). */
unsigned journal_append_target(const uint8_t *page, bool *erase_first);
/* The E0 record: a copy of the current boot record (or zeros) with byte 2 = 1, bytes 0-1 and 3-29 unchanged,
 * sealed. */
void boot_record_build_handoff(const uint8_t *page, uint8_t out[JOURNAL_SLOT_SIZE]);

#endif /* RC1_JOURNAL_H */
