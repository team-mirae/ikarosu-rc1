/*
 * ANSI mode's tables. See ansi.h; section numbers are ansi.md's.
 *
 * SPDX-License-Identifier: MIT
 */
#include "ansi.h"

#include <stddef.h>

/* 5.2, in key-index order. */
static const ansi_entry_t TABLE[] = {
    {2, 0x001F, 0x34, ANSI_KEPT},    /* 2 (")  -> ' with Shift */
    {6, 0x0023, 0x24, ANSI_KEPT},    /* 6 (&)  -> 7 with Shift */
    {7, 0x0024, 0x34, ANSI_LIFTED},  /* 7 (')  -> ' */
    {8, 0x0025, 0x26, ANSI_KEPT},    /* 8 (()  -> 9 with Shift */
    {9, 0x0026, 0x27, ANSI_KEPT},    /* 9 ())  -> 0 with Shift */
    {10, 0x0027, 0x00, ANSI_EMPTY},  /* 0 (no shifted label) */
    {11, 0x002D, 0x2E, ANSI_LIFTED}, /* - (=)  -> = */
    {12, 0x0223, 0x35, ANSI_KEPT},   /* ^ (~)  -> grave with Shift (layer 3 LSFT(6)) */
    {13, 0x0031, 0x31, ANSI_KEPT},   /* ¥ (|)  -> backslash with Shift (layer 3) */
    {26, 0x021F, 0x35, ANSI_LIFTED}, /* @ (`)  -> grave (layer 3 LSFT(2)) */
    {27, 0x002F, 0x2F, ANSI_KEPT},   /* [ ({)  -> [ with Shift (layer 3) */
    {39, 0x0033, 0x2E, ANSI_KEPT},   /* ; (+)  -> = with Shift */
    {40, 0x0233, 0x25, ANSI_KEPT},   /* : (*)  -> 8 with Shift (layer 3 LSFT(;)) */
    {41, 0x0030, 0x30, ANSI_KEPT},   /* ] (})  -> ] with Shift (layer 3) */
    {55, 0x0031, 0x2D, ANSI_KEPT},   /* ろ (_) -> - with Shift (layer 3) */
};

/* 6: Esc, grave (半角/全角), LANG2 (英数), LANG1 (かな), International2 (PC かな), International4 (変換),
 * International5 (無変換), right Shift, MO(1). */
static const uint16_t EXIT[] = {0x0029, 0x0035, 0x0091, 0x0090, 0x0088, 0x008A, 0x008B, 0x00E5, 0x5221};

const ansi_entry_t *ansi_lookup(uint8_t key)
{
    for (size_t i = 0; i < sizeof TABLE / sizeof TABLE[0]; i++) {
        if (TABLE[i].key == key) {
            return &TABLE[i];
        }
    }
    return NULL;
}

bool ansi_is_exit(uint16_t code)
{
    for (size_t i = 0; i < sizeof EXIT / sizeof EXIT[0]; i++) {
        if (EXIT[i] == code) {
            return true;
        }
    }
    return false;
}
