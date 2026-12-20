/*
 * ANSI compatibility mode's fixed tables (docs/spec/ansi.md, feature 4, firmware 0.4.0): the left-Shift translation
 * table (5.2) and the exit codes (6). The mode flag, layer 3 and the reports live in the key engine (core/keys.c,
 * ansi.md 7); the unshifted half is the stored Vial layer 3 (core/keymap.c, ansi.md 4).
 *
 * SPDX-License-Identifier: MIT
 */
#ifndef RC1_ANSI_H
#define RC1_ANSI_H

#include <stdbool.h>
#include <stdint.h>

typedef enum { ANSI_KEPT = 1, ANSI_LIFTED, ANSI_EMPTY } ansi_kind_t;

typedef struct {
    uint8_t key;     /* key index (keys.md 2) */
    uint16_t code;   /* the press-resolved code it must still have ("Resolves to (default)") */
    uint8_t usage;   /* what it sends instead (0 for ANSI_EMPTY) */
    uint8_t kind;    /* ansi_kind_t: left Shift kept, lifted while the key is live, or nothing at all */
} ansi_entry_t;

/* 5.2: the entry of key index `key`, or NULL when the key is not in the table. */
const ansi_entry_t *ansi_lookup(uint8_t key);
/* 6: a press-resolved code that leaves the mode. */
bool ansi_is_exit(uint16_t code);

#endif /* RC1_ANSI_H */
