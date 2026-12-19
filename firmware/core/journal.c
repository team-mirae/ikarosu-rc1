/*
 * Journal format (flash-layout.md). See journal.h.
 *
 * SPDX-License-Identifier: MIT
 */
#include "journal.h"

uint8_t journal_checksum(const uint8_t *rec)
{
    uint8_t sum = 0;
    for (unsigned i = 0; i < 31u; i++) {
        sum = (uint8_t)(sum + rec[i]);
    }
    return (uint8_t)~sum;
}

bool journal_slot_valid(const uint8_t *slot)
{
    return slot[30] == JOURNAL_MARKER && slot[31] == journal_checksum(slot);
}

bool journal_slot_blank(const uint8_t *slot)
{
    for (unsigned i = 0; i < JOURNAL_SLOT_SIZE; i++) {
        if (slot[i] != 0xFFu) {
            return false;
        }
    }
    return true;
}

int journal_current(const uint8_t *page)
{
    for (int s = (int)JOURNAL_SLOTS - 1; s >= 0; s--) {
        if (journal_slot_valid(page + (unsigned)s * JOURNAL_SLOT_SIZE)) {
            return s;
        }
    }
    return -1;
}

void journal_read_current(const uint8_t *page, uint8_t out[JOURNAL_SLOT_SIZE])
{
    int s = journal_current(page);
    for (unsigned i = 0; i < JOURNAL_SLOT_SIZE; i++) {
        out[i] = s < 0 ? 0u : page[(unsigned)s * JOURNAL_SLOT_SIZE + i];
    }
}

void journal_seal(uint8_t rec[JOURNAL_SLOT_SIZE])
{
    rec[30] = JOURNAL_MARKER;
    rec[31] = journal_checksum(rec);
}

unsigned journal_append_target(const uint8_t *page, bool *erase_first)
{
    int cur = journal_current(page);
    if (cur >= 0 && cur < (int)JOURNAL_SLOTS - 1) {
        unsigned next = (unsigned)cur + 1u;
        if (journal_slot_blank(page + next * JOURNAL_SLOT_SIZE)) {
            *erase_first = false;
            return next;
        }
    }
    /* No current record, slot 63 was the last, or the next slot is not erased: erase and use slot 0. */
    *erase_first = true;
    return 0u;
}

void boot_record_build_handoff(const uint8_t *page, uint8_t out[JOURNAL_SLOT_SIZE])
{
    journal_read_current(page, out);
    out[BOOT_REC_FLAG] = BOOT_FLAG_UPDATE;
    journal_seal(out);
}
