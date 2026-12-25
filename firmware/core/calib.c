/*
 * Calibration and decision. See calib.h; step names are calibration.md's.
 *
 * SPDX-License-Identifier: MIT
 */
#include "calib.h"

#include <string.h>

const calib_params_t CALIB_DEFAULT_PARAMS = {30u, 20u, 20u, 500u, 1500u, 1400u, 1700u};

/* Stock points (ROM block 5): depth in 0.01 mm. */
static const uint16_t STOCK_POINT_DEPTH[CALIB_POINTS] = {80, 150, 220, 300, 220, 220, 220, 220,
                                                         220, 220, 220, 220, 220, 220, 220, 220};
#define STOCK_ACTIVE_MAP 2u /* APC3, 2.2 mm (ROM block 48 byte 0) */
#define SPAN_CAP_SUM     3200u
#define DRIFT_STEPS      83u /* rest += 1 when drift-run exceeds this many learner steps */
#define SNAP_FALL_AFTER  5u  /* rest -= 1 per learner step once low-run exceeds this */
#define SPAN_DEPTH_SHRINK 380u

/* C3 words 4-11: constants of unknown meaning, returned as A0.12 does (calibration.md open question 2). */
static const uint16_t C3_CONST[8] = {280, 420, 560, 700, 840, 980, 1120, 1260};

static calib_params_t s_p;
static calib_key_t s_key[KEY_COUNT];
static uint16_t s_point_depth[CALIB_POINTS];
static uint8_t s_assign[CALIB_APC_MAPS][KEY_COUNT]; /* point per key per map (ROM blocks 56-63, 138-145) */
static uint8_t s_map;
static uint8_t s_press_confirm = CALIB_PRESS_CONFIRM, s_release_confirm = CALIB_RELEASE_CONFIRM;
static uint8_t s_cell_of_key[KEY_COUNT];

void calib_init(const calib_params_t *params)
{
    s_p = params ? *params : CALIB_DEFAULT_PARAMS;
    for (unsigned k = 0; k < KEY_COUNT; k++) {
        s_key[k] = (calib_key_t){.raw = 0u, .rest = s_p.initial_rest, .span = s_p.min_span};
        s_cell_of_key[k] = matrix_cell_of_key(k);
    }
    memcpy(s_point_depth, STOCK_POINT_DEPTH, sizeof s_point_depth);
    for (unsigned m = 0; m < CALIB_APC_MAPS; m++) {
        memset(s_assign[m], (int)m, KEY_COUNT); /* stock: map m uses point m for every key */
    }
    s_map = STOCK_ACTIVE_MAP;
    s_press_confirm = CALIB_PRESS_CONFIRM;
    s_release_confirm = CALIB_RELEASE_CONFIRM;
}

void calib_set_confirm(uint8_t press, uint8_t release)
{
    s_press_confirm = press ? press : 1u;
    s_release_confirm = release ? release : 1u;
}

void calib_set_active_map(uint8_t map)
{
    if (map < CALIB_APC_MAPS) {
        s_map = map;
    }
}

uint8_t calib_active_map(void) { return s_map; }

void calib_set_point_depth(uint8_t point, uint16_t depth)
{
    if (point < CALIB_POINTS) {
        s_point_depth[point] = depth;
    }
}

void calib_set_key_point(uint8_t map, uint8_t key, uint8_t point)
{
    if (map < CALIB_APC_MAPS && key < KEY_COUNT && point < CALIB_POINTS) {
        s_assign[map][key] = point;
    }
}

uint16_t calib_scale(uint32_t a, uint32_t b)
{
    if (b == 0u) {
        return 400u;
    }
    uint64_t q = ((uint64_t)a * 65536u) / b;
    uint64_t v = (q * 400u) >> 16;
    return (uint16_t)(v > 400u ? 400u : v);
}

uint16_t calib_depth_to_delta(uint32_t depth, uint32_t span)
{
    uint64_t q = ((uint64_t)depth * 65536u) / 400u;
    uint64_t v = (q * span) >> 16;
    return (uint16_t)(v > span ? span : v);
}

uint16_t calib_effective_span(uint32_t span, uint32_t bias_permille)
{
    uint32_t cut = bias_permille >= 1000u ? span : (span * bias_permille) / 1000u; /* floor(span * B / 1000) */
    uint32_t s = span - cut;
    return (uint16_t)(s > s_p.min_span ? s : s_p.min_span);
}

uint16_t calib_threshold(uint8_t key)
{
    uint8_t point = s_assign[s_map][key & 0x7Fu];
    uint16_t s_eff = calib_effective_span(s_key[key & 0x7Fu].span, CALIB_ACTUATION_BIAS); /* F4 */
    return calib_depth_to_delta(s_point_depth[point % CALIB_POINTS], s_eff);
}

/* calibration.md "Learner step": the first sample, then the first sample at or after each due time. */
static bool learner_step(calib_key_t *k, uint32_t t_ms)
{
    if (!k->sampled) {
        k->sampled = 1u;
        k->due = t_ms + CALIB_LEARNER_STEP_MS;
        return true;
    }
    if ((int32_t)(t_ms - k->due) < 0) {
        return false;
    }
    k->due += CALIB_LEARNER_STEP_MS;
    return true;
}

/* Steps 2 and 3 (calibration.md "Rest learner", "Span learner"), once per learner step, with step 1's d. */
static void learn(calib_key_t *k, uint16_t raw, int32_t d)
{
    /* 2. Rest learner. */
    if (d >= 0) {
        k->low_run = 0;
        if (d > (int32_t)s_p.drift_floor && d < (int32_t)s_p.drift_ceiling) {
            if (++k->drift_run > DRIFT_STEPS) {
                k->drift_run = 0;
                k->rest++;
            }
        } else {
            k->drift_run = 0;
        }
    } else {
        k->drift_run = 0;
        if (k->low_run < 0xFFu) {
            k->low_run++;
        }
        if (k->low_run > s_p.low_run_limit) {
            k->rest = raw;
            k->low_run = 0;
        } else if (k->low_run > SNAP_FALL_AFTER && k->rest > 0u) {
            k->rest--;
        }
    }

    /* 3. Span learner, class 0 (every key in A0.12's defaults), with step 1's d. */
    int32_t span = k->span, p3 = s_p.hysteresis;
    if (d > span + p3) {
        span += (d - span) / 2;
        if ((uint32_t)k->rest + (uint32_t)span > SPAN_CAP_SUM) {
            span = k->rest < SPAN_CAP_SUM ? (int32_t)(SPAN_CAP_SUM - k->rest) : 1; /* guard: rest >= 3200 */
        }
        k->span = (uint16_t)span;
    } else if (d <= span - p3 && d > 0) {
        if (calib_scale((uint32_t)d, (uint32_t)span) > SPAN_DEPTH_SHRINK) {
            k->span = (uint16_t)(span - 1 > (int32_t)s_p.min_span ? span - 1 : (int32_t)s_p.min_span);
        }
    }
}

bool calib_sample(uint8_t key, uint16_t raw, uint32_t t_ms)
{
    calib_key_t *k = &s_key[key & 0x7Fu];

    /* 1. Store the raw value; d before any rest change. */
    k->raw = raw;
    int32_t d = (int32_t)raw - (int32_t)k->rest;
    int32_t p3 = s_p.hysteresis;

    /* 2 and 3 only on a learner step: the samples in between never train rest or span. */
    if (learner_step(k, t_ms)) {
        learn(k, raw, d);
    }

    /* 4. Decision, with d recomputed after the rest learner. Hysteresis is against the previous decision. */
    d = (int32_t)raw - (int32_t)k->rest;
    int32_t thr = calib_threshold(key);
    if (!k->decided) {
        if (d > thr + p3) {
            k->decided = 1;
        }
    } else if (d < thr - p3) {
        k->decided = 0;
    }

    /* 5. Edge confirmation into the key state. */
    if (k->decided == k->state) {
        k->run = 0;
        return false;
    }
    k->run++;
    if (k->run < (k->decided ? s_press_confirm : s_release_confirm)) {
        return false;
    }
    k->run = 0;
    k->state = k->decided;
    return true;
}

void calib_pass(const uint16_t raw[MATRIX_CELLS], uint32_t t_ms, calib_edge_fn edge)
{
    for (unsigned key = 0; key < KEY_COUNT; key++) {
        uint8_t cell = s_cell_of_key[key];
        if (cell == KEY_NONE || raw[cell] > 0x0FFFu) {
            continue; /* no cell, or the ADC did not finish (SCAN_RAW_INVALID): skip the sample */
        }
        if (calib_sample((uint8_t)key, raw[cell], t_ms) && edge) {
            edge((uint8_t)key, s_key[key].state != 0u);
        }
    }
}

const calib_key_t *calib_key(uint8_t key) { return &s_key[key & 0x7Fu]; }

static void put_be16(uint8_t *p, uint16_t v)
{
    p[0] = (uint8_t)(v >> 8);
    p[1] = (uint8_t)v;
}

void calib_c3_block(uint8_t n, uint8_t out[24])
{
    const calib_key_t *k = &s_key[n & 0x7Fu];
    put_be16(&out[0], (uint16_t)((k->state ? 1u : 0u) << 8)); /* low byte: rapid trigger state, always 0 */
    put_be16(&out[2], k->raw);
    put_be16(&out[4], k->rest);
    put_be16(&out[6], k->span);
    for (unsigned i = 0; i < 8u; i++) {
        put_be16(&out[8u + 2u * i], C3_CONST[i]);
    }
}

bool calib_quiet(void)
{
    for (unsigned key = 0; key < KEY_COUNT; key++) {
        if (s_key[key].state || s_key[key].decided || s_key[key].run) {
            return false;
        }
    }
    return true;
}
