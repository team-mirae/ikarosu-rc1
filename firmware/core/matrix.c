/*
 * RC1 JIS cell table. See matrix.h. Rows below are sense channels, columns drive lines D0-D5; each entry is the
 * key index (key # - 1) from matrix-map.md's key table, N = no key. ec-scan.md test vector 2 lists the same cells
 * by legend.
 *
 * SPDX-License-Identifier: MIT
 */
#include "matrix.h"

#define N KEY_NONE

static const uint8_t KEY_AT[MATRIX_CHANNELS][MATRIX_LINES] = {
    /*        D0   D1   D2   D3   D4   D5 */
    /* A0 */ {115, 5, 20, 34, 49, 64},   /* F5 5 T G B 無変換 */
    /* A1 */ {N, N, N, N, N, N},
    /* A2 */ {113, 3, 18, 32, 47, 59},   /* F3 3 E D C Alt */
    /* A3 */ {114, 4, 19, 33, 48, N},    /* F4 4 R F V */
    /* A4 */ {N, N, N, N, N, N},
    /* A5 */ {109, 0, 15, 29, 43, 57},   /* Esc 半角/全角 Tab Caps LShift LCtrl */
    /* A6 */ {112, 2, 17, 31, 46, 67},   /* F2 2 W S X Win */
    /* A7 */ {111, 1, 16, 30, 45, 69},   /* F1 1 Q A Z Fn */
    /* B0 */ {75, 13, 14, 42, N, 56},    /* Delete ¥ Backspace Enter - RShift */
    /* B1 */ {122, 12, 27, 41, 82, 88},  /* F12 ^ [ ] ↑ → */
    /* B2 */ {120, 10, 25, 39, 54, 78},  /* F10 0 P ; / ← */
    /* B3 */ {121, 11, 26, 40, 55, 83},  /* F11 - @ : ろ ↓ */
    /* B4 */ {119, 9, 24, 38, 53, 63},   /* F9 9 O L . RCtrl */
    /* B5 */ {117, 7, 22, 36, 51, 65},   /* F7 7 U J M 変換 */
    /* B6 */ {118, 8, 23, 37, 52, 66},   /* F8 8 I K , かな */
    /* B7 */ {116, 6, 21, 35, 50, 60},   /* F6 6 Y H N Space */
};

/* KEY_AT in scan order (channel ascending, D0 first); the host tests check the two tables agree. */
const matrix_cell_t matrix_cells[MATRIX_CELLS] = {
    {0, 0, 115}, {0, 1, 5}, {0, 2, 20}, {0, 3, 34}, {0, 4, 49}, {0, 5, 64},
    {2, 0, 113}, {2, 1, 3}, {2, 2, 18}, {2, 3, 32}, {2, 4, 47}, {2, 5, 59},
    {3, 0, 114}, {3, 1, 4}, {3, 2, 19}, {3, 3, 33}, {3, 4, 48},
    {5, 0, 109}, {5, 1, 0}, {5, 2, 15}, {5, 3, 29}, {5, 4, 43}, {5, 5, 57},
    {6, 0, 112}, {6, 1, 2}, {6, 2, 17}, {6, 3, 31}, {6, 4, 46}, {6, 5, 67},
    {7, 0, 111}, {7, 1, 1}, {7, 2, 16}, {7, 3, 30}, {7, 4, 45}, {7, 5, 69},
    {8, 0, 75}, {8, 1, 13}, {8, 2, 14}, {8, 3, 42}, {8, 5, 56},
    {9, 0, 122}, {9, 1, 12}, {9, 2, 27}, {9, 3, 41}, {9, 4, 82}, {9, 5, 88},
    {10, 0, 120}, {10, 1, 10}, {10, 2, 25}, {10, 3, 39}, {10, 4, 54}, {10, 5, 78},
    {11, 0, 121}, {11, 1, 11}, {11, 2, 26}, {11, 3, 40}, {11, 4, 55}, {11, 5, 83},
    {12, 0, 119}, {12, 1, 9}, {12, 2, 24}, {12, 3, 38}, {12, 4, 53}, {12, 5, 63},
    {13, 0, 117}, {13, 1, 7}, {13, 2, 22}, {13, 3, 36}, {13, 4, 51}, {13, 5, 65},
    {14, 0, 118}, {14, 1, 8}, {14, 2, 23}, {14, 3, 37}, {14, 4, 52}, {14, 5, 66},
    {15, 0, 116}, {15, 1, 6}, {15, 2, 21}, {15, 3, 35}, {15, 4, 50}, {15, 5, 60},
};

const uint8_t matrix_first[MATRIX_CHANNELS + 1u] = {0, 6, 6, 12, 17, 17, 23, 29, 35, 40, 46, 52, 58, 64, 70, 76, 82};

uint8_t matrix_key_at(unsigned channel, unsigned line)
{
    if (channel >= MATRIX_CHANNELS || line >= MATRIX_LINES) {
        return KEY_NONE;
    }
    return KEY_AT[channel][line];
}

uint8_t matrix_cell_of_key(unsigned key)
{
    for (unsigned i = 0; i < MATRIX_CELLS; i++) {
        if (matrix_cells[i].key == key) {
            return (uint8_t)i;
        }
    }
    return KEY_NONE;
}
