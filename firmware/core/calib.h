/*
 * Calibration and decision for every key (calibration.md): rest and span learners, the per-key actuation point from
 * the active APC map, hysteresis, and edge confirmation. Pure logic: one call per sample of a populated key, in the
 * main loop (core/main.c) on the RC1 and in the host tests.
 *
 * Edge confirmation (REENGINEER.md "Conservative scan rate", firmware/QUESTIONS.md): a press needs CALIB_PRESS_CONFIRM
 * consecutive samples decided pressed (A0.12: 1; ours: 2), a release CALIB_RELEASE_CONFIRM (A0.12 and ours: 2). A
 * decision the other way in between restarts the count.
 *
 * SPDX-License-Identifier: MIT
 */
#ifndef RC1_CALIB_H
#define RC1_CALIB_H

#include <stdbool.h>
#include <stdint.h>

#include "matrix.h"

#define CALIB_PRESS_CONFIRM   2u
#define CALIB_RELEASE_CONFIRM 2u

/* The seven parameters (calibration.md "Parameters"); built-in defaults = what block 55 holds on our unit. */
typedef struct {
    uint16_t low_run_limit; /* P1 */
    uint16_t drift_floor;   /* P2 */
    uint16_t hysteresis;    /* P3 */
    uint16_t drift_ceiling; /* P4 */
    uint16_t initial_rest;  /* P5 */
    uint16_t min_span;      /* P6 */
    uint16_t abs_threshold; /* P7: absolute mode only; not implemented (calibration.md "Absolute mode") */
} calib_params_t;

extern const calib_params_t CALIB_DEFAULT_PARAMS;

#define CALIB_POINTS   16u
#define CALIB_APC_MAPS 4u

/* Per-key record (calibration.md "Per-key state"). */
typedef struct {
    uint16_t raw, rest, span;
    uint8_t low_run, drift_run;
    uint8_t decided; /* this sample's decision, with hysteresis against the previous one */
    uint8_t state;   /* confirmed key state: what the keymap sees */
    uint8_t run;     /* consecutive samples with decided != state */
} calib_key_t;

/* Everything at start-up values: rest P5, span P6, released; stock points and maps, active map 2 (APC3, 2.2 mm). */
void calib_init(const calib_params_t *params);
/* Confirmation counts (tests use 1/2 to check A0.12's own debounce). */
void calib_set_confirm(uint8_t press, uint8_t release);
void calib_set_active_map(uint8_t map); /* 0-3; others ignored */
uint8_t calib_active_map(void);
/* Topre's stored APC points and per-key point indices (core/topre.c reads them from the settings bank). */
void calib_set_point_depth(uint8_t point, uint16_t depth); /* 0.01 mm; point 0-15 */
void calib_set_key_point(uint8_t map, uint8_t key, uint8_t point); /* map 0-3, key 0-127, point 0-15 */

/* One sample of key `key` (0-127). Returns true when the confirmed state changed; the new state is
 * calib_key(key)->state. Unpopulated keys must never be sampled (ec-scan.md "Edge cases"). */
bool calib_sample(uint8_t key, uint16_t raw);

/* One scan pass: raw[] in matrix_cells order. Keys are processed in key-index order (as A0.12, by key number);
 * `edge` is called for every confirmed change. Values above 0x0FFF (SCAN_RAW_INVALID) are skipped. */
typedef void (*calib_edge_fn)(uint8_t key, bool pressed);
void calib_pass(const uint16_t raw[MATRIX_CELLS], calib_edge_fn edge);

const calib_key_t *calib_key(uint8_t key);
/* Threshold (raw delta) of a key with the current span and active map. */
uint16_t calib_threshold(uint8_t key);

/* calibration.md "The scale function". */
uint16_t calib_scale(uint32_t a, uint32_t b);
uint16_t calib_depth_to_delta(uint32_t depth, uint32_t span);

/* C3 live block n (0-127): 24 bytes, big-endian words (calibration.md "C3 live blocks"). */
void calib_c3_block(uint8_t n, uint8_t out[24]);

#endif /* RC1_CALIB_H */
