/*
 * The RC1 JIS scan matrix (ec-scan.md "Matrix", matrix-map.md "Key table"): 16 sense channels (A0-A7, B0-B7) x 6
 * drive lines (D0-D5), 82 populated cells. Each cell holds one key index (Topre's key number - 1, 0-127; keys.md 2).
 * Pure data, shared by the scan sequence, the calibration and the tests.
 *
 * SPDX-License-Identifier: MIT
 */
#ifndef RC1_MATRIX_H
#define RC1_MATRIX_H

#include <stdint.h>

#define MATRIX_CHANNELS 16u  /* slot n of a pass scans channel n: A0..A7 = 0..7, B0..B7 = 8..15 */
#define MATRIX_LINES    6u   /* drive lines D0 (function row) .. D5 (bottom row) */
#define MATRIX_CELLS    82u  /* populated cells = keys */
#define KEY_COUNT       128u /* key indices 0-127 (keymaps, C3 blocks, APC bytes) */
#define KEY_NONE        0xFFu

/* One populated cell, in scan order (channel A0 first, D0 before D5 within a channel). */
typedef struct {
    uint8_t channel; /* 0-15 */
    uint8_t line;    /* 0-5 */
    uint8_t key;     /* key index 0-127 */
} matrix_cell_t;

extern const matrix_cell_t matrix_cells[MATRIX_CELLS];
/* First cell (index into matrix_cells) of each channel, and one past the last: channel c owns
 * matrix_cells[matrix_first[c] .. matrix_first[c + 1] - 1]. Empty channels (A1, A4) have none. */
extern const uint8_t matrix_first[MATRIX_CHANNELS + 1u];
/* Key index at (channel, line), or KEY_NONE. */
uint8_t matrix_key_at(unsigned channel, unsigned line);
/* Cell index (0-81) of a key index, or KEY_NONE when the key has no cell. */
uint8_t matrix_cell_of_key(unsigned key);

#endif /* RC1_MATRIX_H */
