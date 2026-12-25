/*
 * The Bluetooth module. See bt_radio.h; section numbers are bluetooth.md's.
 *
 * SPDX-License-Identifier: MIT
 */
#include "bt_radio.h"

#include <string.h>

#include "bt_io.h"
#include "keymap.h"
#include "report.h"

/* 5.3 commands */
#define CMD_VERSION  0x02u
#define CMD_STATUS   0x04u
#define CMD_BONDED   0x06u /* + slot */
#define CMD_IDENTITY 0xB0u
#define CMD_PAIR     0xB1u
#define CMD_CONNECT  0xB2u
#define CMD_FORGET   0xB3u
#define CMD_IDLE     0xB4u
#define CMD_BATTERY  0xC3u
#define IS_READ(cmd) ((cmd) < 0xB0u)

#define ST_DISCONNECTED 0x02u /* 5.4 */
#define ST_CONNECTED    0x08u

#define NAME_LEN          32u
#define SETTLE_MS         350u /* 6 */
#define RESET_MS          10u
#define READY_MS          1000u /* 6 step 5, and our limit for READY before any transaction (open question 9) */
#define TRIES             3u
#define PAIRING_MODE_MS   180000u /* power.md 7.2 */
#define WAITING_MS        60000u
#define SHUTDOWN_TICKS    (20u * BT_IO_TICKS_PER_MS)
#define GAP_TICKS         (BT_IO_TICKS_PER_MS / 10u) /* 5.2: 100 us after every CS assertion */
#define MAX_FRAME         (1u + NAME_LEN + 4u)
#define QUEUE             4u

typedef enum { P_OFF, P_SETTLE1, P_RESET, P_SETTLE2, P_WAIT_READY, P_PROBE, P_UP } power_t;
typedef enum { L_USB, L_PAIRING, L_CHECK, L_WAIT_PAIR, L_CONNECTING, L_CONNECTED, L_IDLE } link_t;

static uint8_t s_name[NAME_LEN];
static power_t s_power;
static uint32_t s_power_t0;
static uint8_t s_try;
static link_t s_link;
static uint32_t s_link_t0;
static uint8_t s_target;
static uint8_t s_last;    /* the last connected output, for "cancel" (7.4) */
static uint8_t s_last_bt; /* the last connected Bluetooth slot; the main loop keeps it over a power-off */
static bool s_usb_power, s_idle_event;
static struct {
    uint8_t cmd, arg;
} s_q[QUEUE];
static uint8_t s_qn;
static bool s_identity_due;
static uint8_t s_read; /* a read whose command byte is out, 0 = none */
static bool s_gap;
static uint32_t s_gap_t0;
static bool s_waiting;
static uint32_t s_wait_t0;
static uint32_t s_status_ms, s_report_ms;
static uint8_t s_battery_due, s_battery_sent;
static uint32_t s_connections, s_failures;

void radio_init(const uint8_t *name)
{
    memset(s_name, 0, sizeof s_name);
    unsigned n = 0;
    while (name && n < NAME_LEN && name[n] >= 0x20u && name[n] < 0x7Fu) {
        n++;
    }
    if (n && (n == NAME_LEN || name[n] == 0u)) {
        memcpy(s_name, name, n);
    } else {
        memcpy(s_name, "REALFORCE", 9); /* blank or not ASCII */
    }
    s_power = P_OFF;
    s_link = L_USB;
    s_target = RADIO_SLOT_USB;
    s_last = RADIO_SLOT_USB;
    s_last_bt = RADIO_SLOT_NONE;
    s_usb_power = true;
    s_idle_event = false;
    s_qn = 0;
    s_identity_due = s_gap = s_waiting = false;
    s_read = 0;
    s_status_ms = s_report_ms = 0;
    s_battery_due = s_battery_sent = 0;
    s_connections = s_failures = 0;
}

bool radio_is_output(void) { return s_link != L_USB; }
uint32_t radio_connections(void) { return s_connections; }
uint32_t radio_failures(void) { return s_failures; }

uint8_t radio_slot(void)
{
    return s_link == L_USB ? RADIO_SLOT_USB : s_link == L_CONNECTED ? s_target : RADIO_SLOT_NONE;
}

led_state_t radio_led(void)
{
    switch (s_link) {
    case L_PAIRING:
        return LED_BT_PAIRING;
    case L_WAIT_PAIR:
        return (led_state_t)(LED_BT_WAIT_1 + s_target);
    case L_CHECK:
    case L_CONNECTING:
        return (led_state_t)(LED_BT_CONNECT_1 + s_target);
    default:
        return LED_OFF;
    }
}

void radio_battery(uint8_t level)
{
    if (s_link == L_CONNECTED && level && level != s_battery_sent) {
        s_battery_due = level;
    }
}

/* ---- link state (7) ---------------------------------------------------------------------------------------- */

static void set_link(link_t l, uint32_t now)
{
    s_link = l;
    s_link_t0 = now;
    s_battery_due = 0;
    report_set_output(l != L_USB);
    report_radio_link(l == L_CONNECTED ? REPORT_RADIO_UP
                      : l == L_WAIT_PAIR || l == L_CONNECTING ? REPORT_RADIO_WAITING
                                                              : REPORT_RADIO_DOWN);
}

/* A new choice replaces the frames not sent yet, but never a "delete all pairings". */
static void queue_clear(void)
{
    uint8_t keep = 0;
    for (unsigned i = 0; i < s_qn; i++) {
        if (s_q[i].cmd == CMD_FORGET) {
            s_q[keep++] = s_q[i];
        }
    }
    s_qn = keep;
}

static void queue(uint8_t cmd, uint8_t arg)
{
    if (s_qn < QUEUE) {
        s_q[s_qn].cmd = cmd;
        s_q[s_qn].arg = arg;
        s_qn++;
    }
}

/* No Bluetooth (any more): the keys go to USB, or on battery nowhere until a key or the button reconnects. */
static void leave(uint32_t now)
{
    queue_clear();
    if (s_power != P_OFF) {
        queue(CMD_IDLE, 0x01u);
    }
    if (s_usb_power) {
        s_target = s_last = RADIO_SLOT_USB;
        set_link(L_USB, now);
    } else {
        s_target = RADIO_SLOT_NONE;
        set_link(L_IDLE, now);
        s_idle_event = true;
    }
}

static void choose_slot(uint8_t cmd, uint8_t slot, link_t l, uint32_t now)
{
    queue_clear();
    queue(cmd, slot);
    s_target = slot;
    set_link(l, now);
}

static void power_step(power_t p, uint32_t now)
{
    s_power = p;
    s_power_t0 = now;
}

static void start_try(uint32_t now)
{
    s_read = 0;
    s_gap = s_waiting = false;
    bt_io_power(true);
    power_step(P_SETTLE1, now);
}

static void power_on(uint32_t now)
{
    if (s_power == P_OFF) {
        s_try = 1u;
        s_qn = 0;
        bt_io_start();
        start_try(now);
    }
}

/* No module, or it stopped answering: off, and out of Bluetooth. The next Bluetooth key tries again. */
static void give_up(uint32_t now)
{
    s_failures++;
    bt_io_reset(false);
    bt_io_power(false);
    s_power = P_OFF;
    s_qn = 0;
    s_identity_due = false;
    s_read = 0;
    leave(now);
}

static void comm_failed(uint32_t now)
{
    if (s_power != P_UP && s_try < TRIES) {
        s_try++;
        start_try(now);
    } else {
        give_up(now);
    }
}

void radio_function(uint16_t code, uint32_t now)
{
    if (code >= KC_BT_1 && code < KC_BT_1 + 4u) {
        uint8_t n = (uint8_t)(code - KC_BT_1);
        if (s_link == L_CONNECTED && s_target == n) {
            return;
        }
        power_on(now);
        if (s_link == L_PAIRING) {
            choose_slot(CMD_PAIR, n, L_WAIT_PAIR, now);
        } else {
            queue_clear();
            queue((uint8_t)(CMD_BONDED + n), 0);
            s_target = n;
            set_link(L_CHECK, now);
        }
        return;
    }
    switch (code) {
    case KC_USB:
        if (s_link != L_USB && s_usb_power) { /* power.md 8: only with USB power */
            leave(now);
        }
        break;
    case KC_BT_PAIR: /* 7.2 */
        if (s_link != L_PAIRING) {
            power_on(now);
            queue_clear();
            queue(CMD_IDLE, 0x01u);
            s_target = RADIO_SLOT_NONE;
            set_link(L_PAIRING, now);
        }
        break;
    case KC_BT_CANCEL: { /* 7.4 */
        if (s_link == L_USB || s_link == L_CONNECTED || s_link == L_IDLE) {
            break;
        }
        uint8_t back = s_usb_power ? s_last : s_last_bt;
        if (back < 4u) {
            choose_slot(CMD_CONNECT, back, L_CONNECTING, now);
        } else {
            leave(now);
        }
        break;
    }
    case KC_BT_CLEAR: /* 7.7 */
        if (s_link == L_PAIRING) {
            queue_clear();
            queue(CMD_FORGET, 0x99u);
            s_last_bt = RADIO_SLOT_NONE;
            leave(now);
        }
        break;
    default:
        break;
    }
}

void radio_set_usb_power(bool usb) { s_usb_power = usb; }
void radio_set_last_slot(uint8_t slot) { s_last_bt = slot < 4u ? slot : RADIO_SLOT_NONE; }
uint8_t radio_last_slot(void) { return s_last_bt; }
bool radio_is_idle(void) { return s_link == L_IDLE; }

bool radio_take_idle_event(void)
{
    bool e = s_idle_event;
    s_idle_event = false;
    return e;
}

void radio_reconnect(uint32_t now)
{
    if (s_link != L_USB && s_link != L_IDLE) {
        return;
    }
    s_idle_event = false;
    power_on(now);
    if (s_last_bt < 4u) {
        choose_slot(CMD_CONNECT, s_last_bt, L_CONNECTING, now);
    } else {
        choose_slot(CMD_BONDED, 0u, L_CHECK, now);
    }
}

bool radio_quiet(void)
{
    uint8_t buf[REPORT_RADIO_MAX];
    return s_power == P_OFF || (s_power == P_UP && !s_read && !s_qn && !s_identity_due && !s_battery_due &&
                                !bt_io_attention() && report_radio_peek(buf) == 0u);
}

/* ---- replies (5.3, 5.4) -------------------------------------------------------------------------------------- */

static void status(uint8_t b, uint32_t now)
{
    bool lost = false;
    if ((b & ST_DISCONNECTED) && s_link == L_CONNECTED) {
        choose_slot(CMD_CONNECT, s_target, L_CONNECTING, now); /* 7.6: reconnect to the same slot */
        lost = true;
    }
    /* Only once our own B1/B2 is out: an earlier "connected" belongs to the slot we just left. */
    if ((b & ST_CONNECTED) && (s_link == L_CONNECTING || s_link == L_WAIT_PAIR) && (s_qn == 0u || lost)) {
        set_link(L_CONNECTED, now);
        s_last = s_last_bt = s_target;
        s_battery_sent = 0;
        s_connections++;
    }
}

static void reply(uint8_t cmd, const uint8_t *rx, uint32_t now)
{
    if (cmd == CMD_VERSION) {
        if (rx[0] == 0x00u || rx[0] == 0xFFu) {
            comm_failed(now);
        } else {
            s_identity_due = true;
            power_step(P_UP, now);
        }
    } else if (cmd == CMD_STATUS) {
        status(rx[0], now);
    } else if (s_link == L_CHECK && cmd == CMD_BONDED + s_target) {
        /* 7.3: 1 = bonded. Only a clear "not bonded" starts pairing, which replaces whatever the slot holds. */
        if (rx[0] == 0u) {
            choose_slot(CMD_PAIR, s_target, L_WAIT_PAIR, now);
        } else {
            choose_slot(CMD_CONNECT, s_target, L_CONNECTING, now);
        }
    }
}

/* ---- transactions (5.1, 5.2) ----------------------------------------------------------------------------------- */

/* The gap has passed and READY is high. READY low for READY_MS gives the module up. */
static bool gate(uint32_t now)
{
    if (s_gap && (uint32_t)(bt_io_ticks() - s_gap_t0) < GAP_TICKS) {
        return false;
    }
    s_gap = false;
    if (bt_io_ready()) {
        s_waiting = false;
        return true;
    }
    if (!s_waiting) {
        s_waiting = true;
        s_wait_t0 = now;
    } else if ((uint32_t)(now - s_wait_t0) > READY_MS) {
        s_waiting = false;
        comm_failed(now);
    }
    return false;
}

static bool transfer(const uint8_t *tx, uint8_t *rx, unsigned n, uint32_t now)
{
    bool ok = bt_io_transfer(tx, rx, n);
    s_gap = true;
    s_gap_t0 = bt_io_ticks();
    if (!ok) {
        comm_failed(now); /* the SPI itself did not finish: not something a retry of the frame helps */
    }
    return ok;
}

static void start_read(uint8_t cmd, uint32_t now)
{
    uint8_t rx;
    if (transfer(&cmd, &rx, 1u, now)) {
        s_read = cmd;
    }
}

static void finish_read(uint32_t now)
{
    static const uint8_t ones[2] = {0xFFu, 0xFFu};
    uint8_t rx[2] = {0, 0}, cmd = s_read;
    s_read = 0;
    if (transfer(ones, rx, cmd == CMD_STATUS ? 2u : 1u, now)) {
        reply(cmd, rx, now);
    }
}

static void send_identity(uint32_t now)
{
    uint8_t tx[MAX_FRAME], rx[MAX_FRAME];
    tx[0] = CMD_IDENTITY;
    memcpy(&tx[1], s_name, NAME_LEN);
    tx[1u + NAME_LEN] = 0x08u; /* 0853:031A, big-endian */
    tx[2u + NAME_LEN] = 0x53u;
    tx[3u + NAME_LEN] = 0x03u;
    tx[4u + NAME_LEN] = 0x1Au;
    s_identity_due = false;
    (void)transfer(tx, rx, sizeof tx, now);
}

/* At most one CS assertion per call. */
static void transact(uint32_t now)
{
    uint8_t tx[REPORT_RADIO_MAX], rx[REPORT_RADIO_MAX];
    unsigned n = 0;
    if (s_read) {
        if (gate(now)) {
            finish_read(now);
        }
        return;
    }
    if (s_power == P_PROBE) {
        if (gate(now)) {
            start_read(CMD_VERSION, now);
        }
        return;
    }
    bool attention = bt_io_attention() && now != s_status_ms;             /* 7.6: once per ms while low */
    /* 5.5: we send one frame per ms. Keys also go out while waiting: the host may ask for a pairing code, which the
     * module can only get from C0 (it has no other command for it). B1/B2 is ahead of them in the queue. */
    bool may_report = now != s_report_ms;
    if (!attention && !s_identity_due && !s_qn && !(may_report && s_battery_due)) {
        n = may_report ? report_radio_peek(tx) : 0u;
        if (n == 0u) {
            s_waiting = false;
            return;
        }
    }
    if (!gate(now)) {
        return;
    }
    if (attention) {
        s_status_ms = now;
        start_read(CMD_STATUS, now);
    } else if (s_identity_due) {
        send_identity(now);
    } else if (s_qn) {
        uint8_t cmd = s_q[0].cmd, arg = s_q[0].arg;
        s_qn--;
        memmove(&s_q[0], &s_q[1], s_qn * sizeof s_q[0]);
        if (IS_READ(cmd)) {
            start_read(cmd, now);
        } else {
            tx[0] = cmd;
            tx[1] = arg;
            (void)transfer(tx, rx, 2u, now);
        }
    } else if (n == 0u) {
        tx[0] = CMD_BATTERY;
        tx[1] = s_battery_sent = s_battery_due;
        s_battery_due = 0;
        s_report_ms = now;
        (void)transfer(tx, rx, 2u, now);
    } else {
        s_report_ms = now;
        if (transfer(tx, rx, n, now)) {
            report_radio_pop();
            if (s_link == L_WAIT_PAIR) {
                s_link_t0 = now; /* power.md 7.2: key activity restarts the 60 s; time to type the code */
            }
        }
    }
}

/* ---- main loop ------------------------------------------------------------------------------------------------- */

void radio_task(uint32_t now)
{
    uint32_t t = now - s_power_t0; /* ">": the first millisecond may be a short one */
    switch (s_power) {
    case P_OFF:
        return;
    case P_SETTLE1:
        if (t > SETTLE_MS) {
            bt_io_reset(true);
            power_step(P_RESET, now);
        }
        break;
    case P_RESET:
        if (t > RESET_MS) {
            bt_io_reset(false);
            power_step(P_SETTLE2, now);
        }
        break;
    case P_SETTLE2:
        if (t > SETTLE_MS) {
            power_step(P_WAIT_READY, now);
        }
        break;
    case P_WAIT_READY:
        if (bt_io_ready()) {
            power_step(P_PROBE, now);
        } else if (t > READY_MS) {
            comm_failed(now);
        }
        break;
    case P_PROBE:
    case P_UP:
        transact(now);
        break;
    }
    if ((s_link == L_PAIRING && (uint32_t)(now - s_link_t0) >= PAIRING_MODE_MS) ||
        ((s_link == L_CHECK || s_link == L_WAIT_PAIR || s_link == L_CONNECTING) &&
         (uint32_t)(now - s_link_t0) >= WAITING_MS)) {
        leave(now); /* power.md 7.3 */
    }
}

void radio_shutdown(void)
{
    if (s_power != P_UP) {
        return;
    }
    static const uint8_t idle[2] = {CMD_IDLE, 0x01u}, ones[2] = {0xFFu, 0xFFu};
    uint8_t rx[2];
    uint32_t t0 = bt_io_ticks(), gap = s_gap ? s_gap_t0 : t0 - GAP_TICKS;
    while ((uint32_t)(bt_io_ticks() - t0) < SHUTDOWN_TICKS) {
        if ((uint32_t)(bt_io_ticks() - gap) < GAP_TICKS || !bt_io_ready()) {
            continue;
        }
        if (s_read) { /* the module still owes a reply: clock it out first */
            (void)bt_io_transfer(ones, rx, s_read == CMD_STATUS ? 2u : 1u);
            s_read = 0;
            gap = bt_io_ticks();
            continue;
        }
        (void)bt_io_transfer(idle, rx, 2u);
        break;
    }
    s_power = P_OFF;
}
