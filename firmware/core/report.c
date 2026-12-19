/*
 * Report pipeline. See report.h; section numbers are usb.md's.
 *
 * Deviation from usb.md 8.1 (firmware/QUESTIONS.md): this image is a super-loop, so the producer cannot wait 1 ms
 * for a free slot; a full queue drops the entry and marks a resync at once (the same outcome as 8 failed tries).
 *
 * SPDX-License-Identifier: MIT
 */
#include "report.h"

#include <string.h>

enum { E_KB, E_CONS, E_ZERO_BOOT, E_ZERO_NKRO };

typedef struct {
    uint8_t type;
    uint32_t cons;
    kb_state_t kb;
} entry_t;

static entry_t s_q[REPORT_DEPTH];
static uint8_t s_head, s_count;
static bool s_nkro, s_link, s_resync_pending;
static uint8_t s_protocol = REPORT_PROTOCOL_REPORT;
static kb_state_t s_latest_kb;
static uint32_t s_latest_cons;
static bool s_nonzero[2]; /* the last keyboard report sent on interface 0 / interface 1 was not all-zero */
static unsigned s_dropped;

static uint8_t kb_itf(void)
{
    return (s_nkro && s_protocol == REPORT_PROTOCOL_REPORT) ? REPORT_ITF_NKRO : REPORT_ITF_KEYBOARD;
}

void report_init(bool nkro)
{
    s_nkro = nkro;
    s_head = s_count = 0;
    s_link = s_resync_pending = false;
    s_protocol = REPORT_PROTOCOL_REPORT;
    memset(&s_latest_kb, 0, sizeof s_latest_kb);
    s_latest_cons = 0;
    s_nonzero[0] = s_nonzero[1] = false;
    s_dropped = 0;
}

static bool push(const entry_t *e)
{
    if (s_count == REPORT_DEPTH) {
        s_dropped++;
        s_resync_pending = true;
        return false;
    }
    s_q[(s_head + s_count) % REPORT_DEPTH] = *e;
    s_count++;
    return true;
}

/* ---- producer: the key engine's hooks ------------------------------------------------------------------- */

void keys_out_keyboard(const kb_state_t *state)
{
    s_latest_kb = *state;
    if (s_link) {
        entry_t e = {.type = E_KB, .kb = *state};
        (void)push(&e);
    }
}

void keys_out_consumer(uint32_t bits)
{
    s_latest_cons = bits;
    if (s_link) {
        entry_t e = {.type = E_CONS, .cons = bits};
        (void)push(&e);
    }
}

/* ---- 8.3 resync, link, protocol ------------------------------------------------------------------------- */

void report_resync(void)
{
    s_head = s_count = 0;
    s_resync_pending = false;
    entry_t e = {0};
    /* nkro.md 5: the interface that no longer carries keys sends an all-zero report first if it last sent keys. */
    if (kb_itf() == REPORT_ITF_NKRO && s_nonzero[REPORT_ITF_KEYBOARD]) {
        e.type = E_ZERO_BOOT;
        (void)push(&e);
    } else if (kb_itf() == REPORT_ITF_KEYBOARD && s_nonzero[REPORT_ITF_NKRO]) {
        e.type = E_ZERO_NKRO;
        (void)push(&e);
    }
    e.type = E_KB;
    e.kb = s_latest_kb;
    (void)push(&e);
    e.type = E_CONS;
    e.cons = s_latest_cons;
    (void)push(&e);
}

void report_set_link(bool up)
{
    bool was = s_link;
    s_link = up;
    if (up && !was) {
        report_resync();
    } else if (!up) {
        s_head = s_count = 0;
    }
}

void report_set_protocol(uint8_t protocol)
{
    protocol = protocol ? REPORT_PROTOCOL_REPORT : REPORT_PROTOCOL_BOOT;
    if (protocol == s_protocol) {
        return;
    }
    s_protocol = protocol;
    if (s_link) {
        report_resync();
    }
}

uint8_t report_protocol(void) { return s_protocol; }

/* ---- formats -------------------------------------------------------------------------------------------- */

void report_format_boot(const kb_state_t *s, uint8_t out[REPORT_BOOT_LEN])
{
    out[0] = s->mods;
    out[1] = 0u;
    memcpy(&out[2], s->slots, KB_SLOTS);
}

void report_format_nkro(const kb_state_t *s, uint8_t out[REPORT_NKRO_LEN])
{
    out[0] = 1u; /* report ID */
    out[1] = 0u; /* constant byte */
    memcpy(&out[2], s->bits, KB_BITMAP_LEN);
    out[2] &= 0xF0u; /* usages 0x00-0x03 are never set */
    out[2u + KB_BITMAP_LEN - 1u] = s->mods;
}

void report_format_consumer(uint32_t bits, uint8_t out[REPORT_CONS_LEN])
{
    out[0] = 2u; /* report ID */
    out[1] = (uint8_t)bits;
    out[2] = (uint8_t)(bits >> 8);
    out[3] = (uint8_t)((bits >> 16) & 0x0Fu);
}

static bool all_zero(const uint8_t *p, unsigned n)
{
    for (unsigned i = 0; i < n; i++) {
        if (p[i]) {
            return false;
        }
    }
    return true;
}

/* ---- consumer side (usb/usb_app.c) ---------------------------------------------------------------------- */

bool report_peek(uint8_t *itf, uint8_t buf[REPORT_MAX_LEN], uint16_t *len)
{
    if (!s_link) {
        return false;
    }
    if (s_resync_pending && s_count == 0u) {
        report_resync();
    }
    if (s_count == 0u) {
        return false;
    }
    const entry_t *e = &s_q[s_head];
    static const kb_state_t ZERO;
    switch (e->type) {
    case E_CONS:
        *itf = REPORT_ITF_NKRO;
        report_format_consumer(e->cons, buf);
        *len = REPORT_CONS_LEN;
        return true;
    case E_ZERO_BOOT:
        *itf = REPORT_ITF_KEYBOARD;
        report_format_boot(&ZERO, buf);
        *len = REPORT_BOOT_LEN;
        return true;
    case E_ZERO_NKRO:
        *itf = REPORT_ITF_NKRO;
        report_format_nkro(&ZERO, buf);
        *len = REPORT_NKRO_LEN;
        return true;
    default:
        *itf = kb_itf();
        if (*itf == REPORT_ITF_NKRO) {
            report_format_nkro(&e->kb, buf);
            *len = REPORT_NKRO_LEN;
        } else {
            report_format_boot(&e->kb, buf);
            *len = REPORT_BOOT_LEN;
        }
        return true;
    }
}

void report_pop(void)
{
    if (s_count == 0u) {
        return;
    }
    uint8_t itf, buf[REPORT_MAX_LEN];
    uint16_t len;
    const entry_t *e = &s_q[s_head];
    if (e->type != E_CONS && report_peek(&itf, buf, &len)) {
        s_nonzero[itf] = itf == REPORT_ITF_NKRO ? !all_zero(&buf[2], len - 2u) : !all_zero(buf, len);
    }
    s_head = (uint8_t)((s_head + 1u) % REPORT_DEPTH);
    s_count--;
}

unsigned report_queued(void) { return s_count; }
unsigned report_dropped(void) { return s_dropped; }

uint16_t report_get(uint8_t itf, uint8_t report_id, uint8_t *buf, uint16_t max)
{
    static const kb_state_t ZERO;
    uint8_t tmp[REPORT_MAX_LEN];
    uint16_t n;
    /* The interface that does not carry keys in the current protocol reads all-zero, as it last sent. */
    if (itf == REPORT_ITF_KEYBOARD) {
        report_format_boot(kb_itf() == REPORT_ITF_KEYBOARD ? &s_latest_kb : &ZERO, tmp);
        n = REPORT_BOOT_LEN;
    } else if (itf == REPORT_ITF_NKRO && report_id == 1u) {
        report_format_nkro(kb_itf() == REPORT_ITF_NKRO ? &s_latest_kb : &ZERO, tmp);
        n = REPORT_NKRO_LEN;
    } else if (itf == REPORT_ITF_NKRO && report_id == 2u) {
        report_format_consumer(s_latest_cons, tmp);
        n = REPORT_CONS_LEN;
    } else {
        return 0;
    }
    if (n > max) {
        n = max;
    }
    memcpy(buf, tmp, n);
    return n;
}
