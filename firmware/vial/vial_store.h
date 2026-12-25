/*
 * The Vial store (vial.md 7): the RAM keymap (core/keymap.h) kept in flash page 99 (0x08031800-0x08031FFF), the one
 * page A0.12 does not use. Two 1024-byte slots (A at +0, B at +0x400), each a whole record with a generation and a
 * CRC-32; the valid slot with the higher generation is loaded at start. A save is scheduled 500 ms after the last
 * change and run between Vial requests by the USB task.
 *
 * Pure logic, host-tested: the page is read through a pointer (flash on the RC1, an array in the tests) and written
 * only through the two hooks below. On the RC1 they are platform/flash.c's, which refuse any address outside page 99.
 *
 * SPDX-License-Identifier: MIT
 */
#ifndef VIAL_STORE_H
#define VIAL_STORE_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define VSTORE_PAGE_SIZE     2048u
#define VSTORE_SLOT_SIZE     1024u
#define VSTORE_SLOTS         2u
#define VSTORE_KEYS          82u  /* keys per layer in a slot: the populated key indices, ascending */
#define VSTORE_SAVE_DELAY_MS 500u /* vial.md 7.4 */

/* Slot layout (vial.md 7.2). */
#define VSTORE_OFF_MAGIC    0x000u /* "RV01" */
#define VSTORE_OFF_LAYERS   0x004u
#define VSTORE_OFF_KEYS     0x005u
#define VSTORE_OFF_GEN      0x008u /* little-endian, 1 upwards; FFFFFFFF never valid */
#define VSTORE_OFF_KEYMAP   0x010u /* 4 x 82 x 16-bit little-endian */
#define VSTORE_OFF_MACROS   0x2A0u
#define VSTORE_OFF_COMBOS   0x2E0u
#define VSTORE_OFF_REVISION 0x330u /* keymap revision: FF = 0.3.x, 01 = 0.4.0 (both upgraded in RAM at load), 02 = 0.5.0 */
#define VSTORE_OFF_RESERVED 0x331u /* FF */
#define VSTORE_OFF_CRC      0x3FCu /* CRC-32 (IEEE) of 000-3FB, little-endian */

/* CRC-32/ISO-HDLC: reflected polynomial 0xEDB88320, init and final xor FFFFFFFF. */
uint32_t vstore_crc32(const uint8_t *p, size_t n);

/* A slot is valid when magic, layer count, key count and CRC are right and the generation is not FFFFFFFF. */
bool vstore_slot_valid(const uint8_t *slot, uint32_t *gen);
/* The RAM keymap as a slot record with generation `gen`. */
void vstore_encode(uint32_t gen, uint8_t out[VSTORE_SLOT_SIZE]);
/* A valid slot into the RAM keymap; positions without a key read 0000. */
void vstore_decode(const uint8_t *slot);

/* At start (vial.md 7.3): the valid slot with the higher generation, else the defaults (nothing written). A slot
 * with revision FF is upgraded in RAM only (keymap_upgrade_from_0_3); the next save writes revision 01.
 * Returns the slot loaded (0 = A, 1 = B) or -1. */
int vstore_load(const uint8_t *page);

/* The RAM image changed: (re)start the 500 ms save timer. */
void vstore_changed(uint32_t now);
bool vstore_pending(void);
bool vstore_due(uint32_t now);

/* Save now (vial.md 7.4): the new record goes to the slot other than the current one when that slot is fully
 * erased, else the page is erased and the record goes to slot A. Bytes 000-3F7 are programmed first, then the last
 * double word (which holds the CRC), so a torn write never has a valid CRC. Read back afterwards; on a mismatch one
 * retry with an erase and slot A. Either way the pending save is cleared (the next change schedules another).
 * True when the record verified. */
bool vstore_save(const uint8_t *page);

int vstore_current(void);       /* the slot holding the RAM image, or -1 */
uint32_t vstore_generation(void); /* its generation, 0 when none */
uint32_t vstore_failures(void);   /* saves that did not verify, since start */

/* ---- hooks (platform/flash.c on the RC1, a page model in the tests) ----------------------------------------- */
/* Erase the whole page (every byte FF). */
bool vstore_hook_erase(void);
/* Program `len` bytes (a multiple of 8) at `offset` in the page (8-aligned), one double word at a time. */
bool vstore_hook_program(uint32_t offset, const uint8_t *src, uint32_t len);

#endif /* VIAL_STORE_H */
