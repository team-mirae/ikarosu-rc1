/*
 * Flash writes (flash-layout.md, updater-handoff.md). This image writes exactly one thing: the E0 boot record in
 * page 97 (0x08030800), by the safe append of flash-layout.md, from the E0 command or the safety net. Every erase
 * and program below refuses any address outside page 97, so a bug cannot reach the updater (pages 0-31), our own
 * image, the identity page or Topre's settings. Option bytes are never touched.
 *
 * Polled, with interrupts masked for the whole append (a page erase stalls the bus about 22 ms); the IWDG is fed
 * while the flash is busy.
 *
 * SPDX-License-Identifier: MIT
 */
#include <string.h>

#include "cpu.h"
#include "journal.h"
#include "platform.h"
#include "stm32l433_regs.h"

#define PAGE_LO BOOT_RECORD_PAGE
#define PAGE_HI (BOOT_RECORD_PAGE + FLASH_PAGE_SIZE)

static bool in_boot_page(uint32_t addr, uint32_t len) { return addr >= PAGE_LO && addr + len <= PAGE_HI; }

static bool flash_wait(void)
{
    while (FLASH_SR & FLASH_SR_BSY) {
        iwdg_feed();
    }
    uint32_t sr = FLASH_SR;
    FLASH_SR = sr & (FLASH_SR_ERRORS | FLASH_SR_EOP); /* write 1 to clear */
    return (sr & FLASH_SR_ERRORS) == 0u;
}

static void flash_unlock(void)
{
    if (FLASH_CR & FLASH_CR_LOCK) {
        FLASH_KEYR = FLASH_KEY1;
        FLASH_KEYR = FLASH_KEY2;
    }
}

static void flash_lock(void) { FLASH_CR |= FLASH_CR_LOCK; }

/* The data cache may hold the old contents of a page just erased or programmed (RM0394 3.3.5). */
static void dcache_reset(void)
{
    uint32_t acr = FLASH_ACR;
    FLASH_ACR = acr & ~FLASH_ACR_DCEN;
    FLASH_ACR = (acr & ~FLASH_ACR_DCEN) | FLASH_ACR_DCRST;
    FLASH_ACR = acr & ~(FLASH_ACR_DCEN | FLASH_ACR_DCRST);
    FLASH_ACR = acr & ~FLASH_ACR_DCRST;
}

static bool erase_boot_page(void)
{
    (void)flash_wait(); /* clears stale error flags (OPTVERR can be set after reset) */
    FLASH_CR = (FLASH_CR & ~(FLASH_CR_PNB_Msk | FLASH_CR_PG)) | FLASH_CR_PER |
               (BOOT_RECORD_PAGE_NO << FLASH_CR_PNB_Pos);
    FLASH_CR |= FLASH_CR_STRT;
    bool ok = flash_wait();
    FLASH_CR &= ~(FLASH_CR_PER | FLASH_CR_PNB_Msk);
    return ok;
}

static bool program_dword(uint32_t addr, uint32_t lo, uint32_t hi)
{
    if (!in_boot_page(addr, 8u) || (addr & 7u)) {
        return false;
    }
    (void)flash_wait();
    FLASH_CR |= FLASH_CR_PG;
    REG32(addr) = lo;
    REG32(addr + 4u) = hi;
    bool ok = flash_wait();
    FLASH_CR &= ~FLASH_CR_PG;
    return ok;
}

bool flash_boot_record_handoff(void)
{
    const uint8_t *page = (const uint8_t *)(uintptr_t)BOOT_RECORD_PAGE;
    uint32_t primask = cpu_irq_save();
    bool ok = true;

    /* 1-2: the current record (or zeros) with byte 2 = 1, sealed. */
    uint8_t rec[JOURNAL_SLOT_SIZE];
    boot_record_build_handoff(page, rec);
    /* 3: the next slot when it is blank, else erase and use slot 0. */
    bool erase;
    unsigned slot = journal_append_target(page, &erase);
    uint32_t addr = BOOT_RECORD_PAGE + slot * JOURNAL_SLOT_SIZE;

    flash_unlock();
    if (erase) {
        ok = erase_boot_page();
        dcache_reset();
    }
    /* 4: four double words in address order. */
    for (unsigned i = 0; ok && i < JOURNAL_SLOT_SIZE; i += 8u) {
        uint32_t lo, hi;
        memcpy(&lo, &rec[i], 4);
        memcpy(&hi, &rec[i + 4u], 4);
        ok = program_dword(addr + i, lo, hi);
    }
    flash_lock();
    dcache_reset();

    /* Read back: the slot holds our bytes, and it is now the current record with the update flag. */
    if (ok) {
        ok = memcmp((const void *)(uintptr_t)addr, rec, JOURNAL_SLOT_SIZE) == 0 &&
             journal_current(page) == (int)slot && page[slot * JOURNAL_SLOT_SIZE + BOOT_REC_FLAG] == BOOT_FLAG_UPDATE;
    }
    cpu_irq_restore(primask);
    return ok;
}

bool flash_zero_dword_in_boot_page(uint32_t addr)
{
    addr &= ~7u;
    if (!in_boot_page(addr, 8u)) {
        return false;
    }
    uint32_t primask = cpu_irq_save();
    flash_unlock();
    bool ok = program_dword(addr, 0u, 0u); /* all-zero over a non-erased double word is allowed (RM0394) */
    flash_lock();
    dcache_reset();
    cpu_irq_restore(primask);
    return ok;
}
