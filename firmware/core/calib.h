/*
 * Calibration and decision for every key (calibration.md): rest and span learners, the per-key actuation point from
 * the active APC map, hysteresis, and edge confirmation. Pure logic: one call per sample of a populated key, in the
 * main loop (core/main.c) on the RC1 and in the host tests.
 *
 * ikarosu-rc1 feel (calibration.md, F1-F4), kept on purpose:
 *   - F1: one sample every 2 ms (platform/scan.c), but the rest and span learners run only on learner steps, one per
 *     CALIB_LEARNER_STEP_MS of the key's own sample times ("Learner step"), so rest and span match A0.12's 4 ms pass.
 *     The samples in between go through the decision and the confirmation only.
 *   - F2/F3: a press needs CALIB_PRESS_CONFIRM consecutive samples decided pressed (A0.12: 1; ours: 2), a release
 *     CALIB_RELEASE_CONFIRM (A0.12 and ours: 2). A decision the other way in between restarts the count.
 *   - F4: the threshold comes from s_eff = max(P6, span - floor(span * B / 1000)), B = CALIB_ACTUATION_BIAS per mille,
 *     a firmware constant (not in the identity page or block 55). Learners and C3 word 3 keep the learned span.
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
#define CALIB_LEARNER_STEP_MS 4u  /* A0.12's pass: one rest/span learner step per 4 ms of sample time */
#define CALIB_ACTUATION_BIAS  42u /* B, per mille of the learned span (calibration.md F4); 0 = A0.12's thresholds */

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
    uint8_t low_run, drift_run; /* counted in learner steps */
    uint8_t decided; /* this sample's decision, with hysteresis against the previous one */
    uint8_t state;   /* confirmed key state: what the keymap sees */
    uint8_t run;     /* consecutive samples with decided != state */
    uint8_t sampled; /* 0 until the key's first sample (which is a learner step) */
    uint32_t due;    /* sample time (ms) of the next learner step */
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

/* One sample of key `key` (0-127) taken at time t_ms (any origin; wraps modulo 2^32). The key's first sample is a
 * learner step; after that a sample is one when t_ms has reached the due time, which then moves on by exactly
 * CALIB_LEARNER_STEP_MS (at most one step per sample). Returns true when the confirmed state changed; the new state
 * is calib_key(key)->state. Unpopulated keys must never be sampled (ec-scan.md "Edge cases"). */
bool calib_sample(uint8_t key, uint16_t raw, uint32_t t_ms);

/* One scan pass taken at t_ms: raw[] in matrix_cells order. Keys are processed in key-index order (as A0.12, by key
 * number); `edge` is called for every confirmed change. Values above 0x0FFF (SCAN_RAW_INVALID) are skipped. */
typedef void (*calib_edge_fn)(uint8_t key, bool pressed);
void calib_pass(const uint16_t raw[MATRIX_CELLS], uint32_t t_ms, calib_edge_fn edge);

/* No key is pressed, or decided pressed and waiting for its confirmation: the scan may pause (battery). */
bool calib_quiet(void);

const calib_key_t *calib_key(uint8_t key);
/* Threshold (raw delta) of a key with its current span, the actuation bias and the active map. */
uint16_t calib_threshold(uint8_t key);
/* F4: s_eff = max(P6, span - floor(span * bias / 1000)); the decision uses bias CALIB_ACTUATION_BIAS. */
uint16_t calib_effective_span(uint32_t span, uint32_t bias_permille);

/* calibration.md "The scale function". */
uint16_t calib_scale(uint32_t a, uint32_t b);
uint16_t calib_depth_to_delta(uint32_t depth, uint32_t span);

/* C3 live block n (0-127): 24 bytes, big-endian words (calibration.md "C3 live blocks"). */
void calib_c3_block(uint8_t n, uint8_t out[24]);

#endif /* RC1_CALIB_H */
