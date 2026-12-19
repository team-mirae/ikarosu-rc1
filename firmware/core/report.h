/*
 * Report pipeline (usb.md 7-8, nkro.md 4-5): a FIFO of keyboard and consumer snapshots from the key engine, the
 * report formats, interface 0's protocol and the resync. Pure logic: usb/usb_app.c sends what report_peek()
 * gives and calls report_pop() when the send was accepted.
 *
 * Keyboard reports go to (usb.md 7.1):
 *   - interface 0, 8 bytes, when interface 0 is in boot protocol, or always without NKRO (REPORT_NKRO 0);
 *   - interface 1, report ID 1, 31 bytes, when interface 0 is in report protocol and NKRO is on.
 * Consumer reports: interface 1, report ID 2, 4 bytes, in both protocols.
 *
 * SPDX-License-Identifier: MIT
 */
#ifndef RC1_REPORT_H
#define RC1_REPORT_H

#include <stdbool.h>
#include <stdint.h>

#include "keys.h"

#define REPORT_ITF_KEYBOARD 0u
#define REPORT_ITF_NKRO     1u

#define REPORT_DEPTH      16u
#define REPORT_MAX_LEN    31u
#define REPORT_BOOT_LEN   8u
#define REPORT_NKRO_LEN   31u
#define REPORT_CONS_LEN   4u
#define REPORT_PROTOCOL_BOOT   0u
#define REPORT_PROTOCOL_REPORT 1u

void report_init(bool nkro);
/* Link up = configured and not suspended. Going up (mount, resume) resyncs; while down nothing is queued. */
void report_set_link(bool up);
/* SET_PROTOCOL on interface 0 (other interfaces: no effect). A change resyncs. Mount resets it to report. */
void report_set_protocol(uint8_t protocol);
uint8_t report_protocol(void);
void report_resync(void);

/* Next report to send: interface, bytes, length. False when there is nothing. */
bool report_peek(uint8_t *itf, uint8_t buf[REPORT_MAX_LEN], uint16_t *len);
void report_pop(void); /* the head was sent */
unsigned report_queued(void);
unsigned report_dropped(void); /* entries dropped because the queue was full (each forces a resync) */

/* Formats, from a snapshot. */
void report_format_boot(const kb_state_t *s, uint8_t out[REPORT_BOOT_LEN]);
void report_format_nkro(const kb_state_t *s, uint8_t out[REPORT_NKRO_LEN]);
void report_format_consumer(uint32_t bits, uint8_t out[REPORT_CONS_LEN]);

/* GET_REPORT: the current state on an interface (report ID first on interface 1); 0 = STALL. */
uint16_t report_get(uint8_t itf, uint8_t report_id, uint8_t *buf, uint16_t max);

#endif /* RC1_REPORT_H */
