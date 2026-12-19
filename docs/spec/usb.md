# Spec: USB device (identity, descriptors, HID reports, report pipeline, suspend and wake)

Status: draft, 2026-12-20. Written from the A0.12 application (`C1HJ_verA012.rfb`) run in the emulator, the
read-only USB scan of our RC1 (2026-12-19), and ikarosu's HHKB work. No disassembly or vendor code is quoted here.
Board: REALFORCE RC1 JIS (`C1HJ`), STM32L433RCT6, USB 2.0 full speed through the on-chip USB FS device (no external
PHY, crystal-less with HSI48 + CRS).

Related specs: [keys.md](keys.md) (what goes into the keyboard state), [nkro.md](nkro.md) (the NKRO report),
[vial.md](vial.md) (the Vial channel), [ansi.md](ansi.md). Base specs not in this set, named here as
dependencies: the vendor channel and updater hand-off (`vendor-protocol.md`), the status LED (`indicators.md`), the scan
(`ec-scan.md`) and the platform (`platform.md`).

Implementers may reuse ikarosu's clean `firmware/usb/` (TinyUSB HID class glue, report pipeline, USB task); this
spec says where the RC1 differs.

## 1. Purpose

Present the RC1 to the host exactly as A0.12 does: same IDs, same strings, the same four HID interfaces in the same
order with the same endpoints and report descriptors. Topre's REALFORCE CONNECT, Topre's updater flow and
`openrealforce` then keep working. Add, without moving anything A0.12 has:

- a working NKRO report (one byte of interface 1's report descriptor changes, [nkro.md](nkro.md));
- a fifth HID interface for Vial/VIA raw HID, with the Vial serial-number tag ([vial.md](vial.md)).

## 2. Identity: keep `0853:031A`

**Decision: the device keeps Topre's VID/PID `0853:031A`, bcdDevice `0x0001`, manufacturer `Topre`, product
`REALFORCE C1H`, country code 15 on every A0.12 interface.**

Why:

- **The way back to stock goes through Topre's tools.** `openrealforce firmware-flash` and REALFORCE CONNECT find the
  keyboard by `0853:031A` and talk to it on interface 2. Our application must answer them (at least `02` and the
  `E0` hand-off, `vendor-protocol.md`) so that A0.12 can always be put back. A new PID would hide the keyboard from them.
- **Topre's updater keeps `0853:031A`** in update mode (seen on our RC1 during a same-version reflash, 2026-12-20).
  A different PID in the application would make the keyboard change identity across an update, which tools and
  host drivers handle worse than a stable one.
- **ikarosu did the same** with PFU's `04FE:0022` and it worked on macOS, Windows, vial.rocks and Vial.
- **Vial does not need its own VID/PID.** It finds the keyboard by the raw HID usage page `0xFF60` / usage `0x61`
  and the serial-number tag (section 4.4), and reads the definition from the firmware. ikarosu.teammirae.com
  matches `0853:031A` plus the `0xFF60` usage ([remap-app.md](remap-app.md)).

Costs, accepted: hosts that cached anything about `0853:031A` see a fifth interface and a serial string appear
(no problem was seen with the same change on the HHKB); a US RC1 (`031B`) is a different product and not covered.

Not kept: A0.12's "simple mode" one-interface configuration (section 4.5) is not offered in v1.

## 3. Device-level behaviour

- Full speed, bus powered as far as the host is told (`bmAttributes 0xA0`, `bMaxPower 0xFA` = 500 mA), remote
  wakeup supported. bcdUSB `0x0200`, no BOS descriptor, no LPM.
- EP0 max packet **8** bytes, as A0.12 and as seen on our unit. (TinyUSB's `CFG_TUD_ENDPOINT0_SIZE` = 8.)
- One configuration (value 1). No alternate settings.
- Clock: the USB peripheral runs from HSI48 trimmed by CRS on USB SOF (RM0394 CRS chapter). Wired detail is the
  platform spec's.
- USB interrupt: USB FS global interrupt (IRQ 67 on the STM32L4). The interrupt only records events and wakes the
  USB task; class handling runs in the task (as ikarosu).

## 4. Descriptors (byte-exact)

Values are hex. "Stock" = what A0.12 sends (emulated and seen on our unit); "ours" = what this firmware sends.

### 4.1 Device descriptor

```
stock: 12 01 00 02 00 00 00 08 53 08 1A 03 01 00 01 02 00 01
ours:  12 01 00 02 00 00 00 08 53 08 1A 03 01 00 01 02 03 01
```

The only difference is byte 16, `iSerialNumber`: `00` → `03` (section 4.4). Build option
`RC1_STOCK_DESCRIPTORS` (section 5) restores the stock byte.

### 4.2 Configuration descriptor

Stock (116 bytes, 4 interfaces), as A0.12 sends it:

```
09 02 74 00 04 01 00 A0 FA
  interface 0: keyboard, boot subclass, boot protocol keyboard, iInterface 5
  09 04 00 00 01 03 01 01 05
  09 21 11 01 0F 01 22 41 00          HID 1.11, country 15, report descriptor 65 bytes
  07 05 81 03 08 00 01                EP 0x81 IN, interrupt, 8 bytes, 1 ms
  interface 1: NKRO keyboard + consumer, no subclass
  09 04 01 00 01 03 00 00 00
  09 21 11 01 0F 01 22 6A 00          report descriptor 106 bytes
  07 05 82 03 20 00 01                EP 0x82 IN, interrupt, 32 bytes, 1 ms
  interface 2: Topre vendor channel
  09 04 02 00 02 03 00 00 00
  09 21 11 01 0F 01 22 22 00          report descriptor 34 bytes
  07 05 83 03 40 00 08                EP 0x83 IN, interrupt, 64 bytes, 8 ms
  07 05 04 03 40 00 08                EP 0x04 OUT, interrupt, 64 bytes, 8 ms
  interface 3: mouse, boot subclass, boot protocol mouse
  09 04 03 00 01 03 01 02 00
  09 21 11 01 0F 01 22 57 00          report descriptor 87 bytes
  07 05 85 03 08 00 01                EP 0x85 IN, interrupt, 8 bytes, 1 ms
```

Ours: the same bytes with `wTotalLength` = `0x0094` (148), `bNumInterfaces` = 5, and interface 4 appended:

```
09 02 94 00 05 01 00 A0 FA
  (interfaces 0-3 exactly as above)
  interface 4: Vial / VIA raw HID
  09 04 04 00 02 03 00 00 00
  09 21 11 01 00 01 22 22 00          HID 1.11, country 0, report descriptor 34 bytes
  07 05 86 03 20 00 01                EP 0x86 IN, interrupt, 32 bytes, 1 ms
  07 05 07 03 40 00 01                EP 0x07 OUT, interrupt, 64 bytes, 1 ms
```

Endpoint choices for interface 4, and why:

- **IN `0x86`, 32 bytes**: endpoint numbers 1, 2, 3 and 5 IN and 4 OUT are A0.12's and stay where they are. 6 is
  the first number A0.12 never uses.
- **OUT `0x07`, 64 bytes, on its own endpoint number**: ikarosu's hardware lesson (2026-11-27). With a 32-byte OUT
  endpoint every 32-byte Vial request was a full packet, so the device stack's 64-byte transfer only completed
  every second request and exactly half the requests were answered. With `wMaxPacketSize` 64 a 32-byte request is
  a short packet and ends the transfer at once. ikarosu also put OUT on a number of its own (IN `0x85`, OUT `0x06`)
  when it fixed this; we keep both properties. Reports stay 32 bytes each way (the report descriptor says so).
- **Budget**: this uses all eight STM32 USB FS endpoint registers (EP0, `0x81`, `0x82`, `0x83`, `0x04`, `0x85`,
  `0x86`, `0x07`). A later interface would have to share a register (IN and OUT of one number). Packet memory: 64
  (BTABLE) + 8 + 8 + 8 + 32 + 64 + 64 + 8 + 32 + 64 = 352 of 1024 bytes, single-buffered.
- Country 0 on interface 4, as ikarosu: it is not a keyboard.

### 4.3 HID report descriptors

Interfaces 0, 2 and 3 are byte-identical to A0.12 (and to the REALFORCE X1P's). Interface 1 differs in one byte
(offset 31) once NKRO is enabled ([nkro.md](nkro.md)). Interface 4 is new.

**Interface 0, keyboard (65 bytes), stock and ours:**

```
05 01 09 06 A1 01 05 07 19 E0 29 E7 15 00 25 01 75 01 95 08 81 02 95 01 75 08 81 01
95 05 75 01 05 08 19 01 29 05 91 02 95 01 75 03 91 03 95 06 75 08 15 00 26 FF 00 05
07 19 00 2A FF 00 81 00 C0
```

Input: 8 modifier bits (E0-E7), 1 reserved byte, 6 key slots (usages 0x00-0xFF, array). Output: 5 LED bits (Num,
Caps, Scroll, Compose, Kana) + 3 padding. No report ID. 8 bytes in, 1 byte out.

**Interface 1, NKRO keyboard + consumer (106 bytes):**

```
05 01 09 06 A1 01 85 01 05 07 15 00 25 01 95 01 75 08 81 03 95 E8 75 01 05 07 19 00
29 E7 81 xx C0 05 0C 09 01 A1 01 85 02 15 00 25 01 75 01 95 14 09 6F 09 70 09 B5 09
B6 09 B7 09 B8 09 CD 09 E2 09 EA 09 E9 0A 23 02 0A 2A 02 0A 83 01 0A 8A 01 0A 92 01
0A 94 01 0A 24 02 0A 25 02 0A 21 02 0A 27 02 81 02 95 04 81 01 C0
```

`xx` (offset 31) is `00` in A0.12 (Input Data,Array) and `02` in ours with NKRO (Input Data,Var). Report 1 is the
NKRO keyboard ([nkro.md](nkro.md)); report 2 is the consumer bitmap (section 7.2). No output or feature items.

**Interface 2, Topre vendor channel (34 bytes), stock and ours:**

```
06 00 FF 09 01 A1 01 09 02 15 00 26 FF 00 75 08 95 40 81 02 09 03 15 00 26 FF 00 75
08 95 40 91 02 C0
```

64 bytes each way, no report ID. Protocol: `vendor-protocol.md` (base).

**Interface 3, mouse (87 bytes), stock and ours:**

```
05 01 09 02 A1 01 09 01 A1 00 05 09 19 01 29 08 15 00 25 01 75 01 95 08 81 02 05 01
09 30 09 31 15 81 25 7F 75 08 95 02 81 06 09 38 15 81 25 7F 75 08 95 01 81 06 05 0C
0A 38 02 15 81 25 7F 95 01 75 08 81 06 06 C1 FF 09 F0 15 00 26 FF 00 75 08 95 03 81
02 C0 C0
```

8 buttons, X, Y, wheel, AC Pan (all relative −127..127), then 3 vendor bytes (page `0xFFC1`, usage `0xF0`). 8 bytes,
no report ID. Kept for identity only: v1 never sends on it (section 7.4).

**Interface 4, Vial raw HID (34 bytes), ours only:**

```
06 60 FF 09 61 A1 01 09 62 15 00 26 FF 00 75 08 95 20 81 02 09 63 15 00 26 FF 00 75
08 95 20 91 02 C0
```

Usage page `0xFF60`, usage `0x61` (the public VIA/Vial raw HID usage), 32 bytes each way, no report ID.

### 4.4 String descriptors

| Index | Stock | Ours |
|---|---|---|
| 0 | language `0x0409` | same |
| 1 | `Topre` | same |
| 2 | `REALFORCE C1H` | same |
| 3 | (STALL) | **`vial:f64c2b3c`** (serial number) |
| 5 | `Keyboard` (interface 0's `iInterface`) | same |
| any other | STALL | STALL |

- `vial:f64c2b3c` is the public Vial tag: Vial (desktop and vial.rocks) only treats a VIA-protocol device as a Vial
  keyboard when its serial-number string contains it. It is the same string for every Vial keyboard; it is not a
  per-unit serial.
- **Never put the keyboard's real serial number** (it lives in Topre's settings, ROM block 0) in a descriptor, a
  log or a commit (repository rule).
- The language ID in string requests is ignored (any language gets the same strings), as ikarosu.

### 4.5 Configurations A0.12 has that v1 does not offer

A0.12 also carries a 34-byte one-interface configuration (boot keyboard only, `bMaxPower` 200 mA), most likely the
manual's "simple mode" (Fn + S + M held: no app support, no NKRO, no media keys), and a one-interface mouse
configuration of unknown purpose. v1 always enumerates the five-interface configuration above. Whether to offer a
simple mode later (useful for KVMs and BIOSes that ignore boot protocol rules) is an open question (section 14).

## 5. Build options

| Option | Default | Effect |
|---|---|---|
| `RC1_STOCK_DESCRIPTORS` | off | Device, configuration and string descriptors byte-identical to A0.12: 4 interfaces, `iSerialNumber` 0, interface 1 offset 31 = `00`. Vial and NKRO are compiled out; keys go out as boot-format reports on interface 0 in both protocols. This is the **base** image of the rollout. |
| `RC1_NKRO` | on | Interface 1 offset 31 = `02` and NKRO reports in report protocol ([nkro.md](nkro.md)). Feature 1. |
| `RC1_VIAL` | on | Interface 4, string 3, Vial channel ([vial.md](vial.md)). Feature 2. |

Rollout order (REENGINEER.md): base (`RC1_STOCK_DESCRIPTORS`), then `RC1_NKRO`, then `RC1_VIAL`. Each is one install.

## 6. Class requests

As ikarosu (`firmware/usb/hid_class.c`), with the RC1's interface numbers:

- **GET_DESCRIPTOR (HID 0x21, report 0x22)** per interface: section 4.3. Interface numbers ≥ 5: STALL.
- **SET_PROTOCOL / GET_PROTOCOL**: accepted on every HID interface. Only interface 0's value matters (section 7.1).
  After every bus reset and SET_CONFIGURATION the protocol is **report** (1), as HID 1.11 requires.
- **SET_IDLE / GET_IDLE**: accepted and remembered per interface; reports are only sent on change (no idle
  repeats), as stock behaves on the X1P stack and ikarosu.
- **GET_REPORT (input)**: interface 0 returns the current 8-byte boot report; interface 1 report ID 1 returns the
  current NKRO report, report ID 2 the current consumer report; interface 2 and 4: STALL (they answer by
  interrupt only); interface 3: 8 zero bytes.
- **SET_REPORT (output)** on interface 0, 1 byte: the host LED state (bit 0 Num, 1 Caps, 2 Scroll, 3 Compose,
  4 Kana). Stored; the RC1 has no lock LEDs, so v1 does nothing with it (`indicators.md` may use it later). Output reports
  on interface 2 and 4 that arrive over EP0 instead of the OUT endpoint are handled as if they came on the OUT
  endpoint (Windows uses the OUT endpoint; some stacks use SET_REPORT).
- Standard requests (SET_ADDRESS, SET_CONFIGURATION, GET_STATUS, SET/CLEAR_FEATURE DEVICE_REMOTE_WAKEUP, ...): the
  device stack's standard handling. Whether the host armed remote wakeup is tracked for section 10.

## 7. Reports and channels

### 7.1 Keyboard state

The key engine ([keys.md](keys.md) section 7) owns one keyboard state: the 8 modifier bits, six boot slots in
press order and a bitmap of every held usage 0x00-0xE7. Where it goes:

| Interface 0 protocol | Keyboard reports go to | Format |
|---|---|---|
| boot (0), set by a BIOS | interface 0 | 8 bytes: modifiers, `00`, six slots |
| report (1), the default | interface 1, report ID 1 (with `RC1_NKRO`) | 31 bytes, [nkro.md](nkro.md) |
| report (1) with `RC1_STOCK_DESCRIPTORS` or without `RC1_NKRO` | interface 0 | 8 bytes, as in boot protocol |

In NKRO operation interface 0 sends nothing after the protocol settles (its last report stays all-zero), so the
host never sees a key twice. The switch happens at SET_PROTOCOL: a resync (8.4) sends the current state on the
newly selected interface and an all-zero report on the other one, if it had ever sent a non-zero report.

### 7.2 Consumer keys (interface 1, report ID 2)

4 bytes: `02` then a 20-bit bitmap (bit 0 of byte 1 first) and 4 padding bits. One bit per usage, in descriptor
order:

| Bit | Usage | Name | Bit | Usage | Name |
|---|---|---|---|---|---|
| 0 | `006F` | Brightness Up | 10 | `0223` | AC Home |
| 1 | `0070` | Brightness Down | 11 | `022A` | AC Bookmarks |
| 2 | `00B5` | Scan Next Track | 12 | `0183` | AL Consumer Control Config |
| 3 | `00B6` | Scan Previous Track | 13 | `018A` | AL Email Reader |
| 4 | `00B7` | Stop | 14 | `0192` | AL Calculator |
| 5 | `00B8` | Eject | 15 | `0194` | AL Local Machine Browser |
| 6 | `00CD` | Play/Pause | 16 | `0224` | AC Back |
| 7 | `00E2` | Mute | 17 | `0225` | AC Forward |
| 8 | `00EA` | Volume Decrement | 18 | `0221` | AC Search |
| 9 | `00E9` | Volume Increment | 19 | `0227` | AC Refresh |

- Unlike ikarosu's HHKB (one usage at a time), this is a bitmap: several consumer keys may be held at once, and
  each press or release sends the whole bitmap.
- A consumer usage that is not in the table (for example Vial's Fast Forward `00B3`, Rewind `00B4`, AC Stop `0226`)
  cannot be expressed: pressing it does nothing ([keys.md](keys.md) 7.5).
- Consumer reports are sent in both protocols (a BIOS ignores them).

### 7.3 Vial channel (interface 4)

32-byte requests on EP `0x07`, 32-byte replies on EP `0x86`, one reply per request, in order. Handling is
[vial.md](vial.md). The OUT endpoint is re-armed only after the reply has been queued (so a request is never
overwritten while the previous one is being handled). A reply waits for the IN endpoint; requests that arrive
meanwhile wait in the endpoint (NAK) and are not lost.

### 7.4 Interfaces 2 and 3

- Interface 2 carries Topre's vendor protocol (`vendor-protocol.md`, base): at least `02` (model and version) and `E0`
  (hand-off to the updater) must work in every build so A0.12 can be put back.
- Interface 3 (mouse) is enumerated and never sends in v1. (Vial's mouse keycodes could later be sent here; not in
  v1, [keys.md](keys.md) 7.6.)

## 8. Report pipeline

As ikarosu's `firmware/usb/report_pipeline.c` (one FIFO for keyboard and consumer entries, latest-state copies for
resync), with these RC1 values:

### 8.1 Queue

- Depth 16 entries. An entry is a full keyboard state snapshot (modifiers, six slots, 29-byte bitmap) or a full
  consumer bitmap (20 bits). Every key edge that changes the state queues its own snapshot, so fast taps are not
  merged (ikarosu lesson 2026-11-27).
- Producer side (key task): if not mounted or suspended, do not queue (the latest-state copy is enough; see 10).
  Otherwise try up to 8 times with a 1 ms wait for a free slot; if all fail, drop the entry and mark "resync
  pending".

### 8.2 Sending (USB task)

Each pass: if "resync pending" and the queue is empty, resync. Then, if mounted and not suspended and the head
entry's IN endpoint is free, format the head (7.1, 7.2 and the current interface 0 protocol) and send it; remove it
only when the send was accepted. One entry per pass; the transfer-complete event wakes the task for the next. At
1 ms polling this gives one report per frame per interface.

### 8.3 Resync

Empty the queue and queue the latest keyboard state and the latest consumer bitmap. Triggered by mount
(SET_CONFIGURATION), bus resume, SET_PROTOCOL on interface 0, and a pending drop.

## 9. USB task

As ikarosu: one task owns the device stack; priority equal to the key task; it wakes on every USB event and on
every queued report, and otherwise at most every 2 ms while mounted (1 ms while enumerating). Each pass: device
stack events, keyboard/consumer send (8.2), vendor channel replies and the updater hand-off (`vendor-protocol.md`), Vial
reply and the Vial save service ([vial.md](vial.md) 7).

## 10. Suspend, resume, remote wakeup

- **Suspend** (bus idle > 3 ms): remember whether the host armed remote wakeup; tell `indicators.md` (the status LED goes
  dark or dim per that spec).
- **Keep scanning while suspended** on USB power (ikarosu's lesson: dmk stopped scanning in suspend and a sleeping
  Mac could not be woken from the keyboard; 2026-11-27, fixed 2026-11-28).
- **Wake**: any key press while suspended and armed requests remote wakeup: RESUME signalling on the bus (USB_CNTR
  RESUME set, cleared after 1-15 ms; 3 ms as ikarosu, about three ESOF periods). Not armed: nothing is signalled.
  The press itself is not queued.
- **Resume** (host or our resume): clear the armed flag, resync (8.3). A key still held at resume is therefore
  reported; a key pressed and released entirely during suspend is lost (as ikarosu and as most keyboards).
- **Bus reset / unmount**: mark not mounted; the queue is emptied at the next mount.
- Suspend current: the USB 2.0 2.5 mA suspend limit is not met while scanning (the sensing ICs and the MCU draw
  more). Hosts do not enforce it; ikarosu shipped the same way. Bluetooth/battery behaviour is out of scope (item 5).

## 11. Device stack configuration that matters

- TinyUSB (MIT) with the STM32 FS device driver (`stm32_fsdev`), as in ikarosu.
- `CFG_TUD_HID` = 5 (or 4 with `RC1_STOCK_DESCRIPTORS`), endpoint buffer sizes: 8 (If0), 32 (If1), 64 (If2),
  8 (If3), 32 IN / 64 OUT (If4). The HID class must accept an OUT transfer shorter than the buffer as complete.
- Remote wakeup supported (`tud_remote_wakeup()` path) and the suspend callback reports whether it is armed.

## 12. Timing (summary)

| Item | Value |
|---|---|
| Keyboard/consumer interval | 1 ms (interfaces 0, 1); mouse 1 ms (unused) |
| Vendor channel interval | 8 ms, 64 B |
| Vial channel interval | 1 ms, 32 B in, 64 B OUT endpoint carrying 32-byte reports |
| Producer worst-case block | about 8 ms (8 × 1 ms waits) |
| Remote wakeup RESUME | 3 ms (USB 2.0 allows 1-15 ms) |

## 13. Test vectors (host-checkable)

1. `ioreg` / `lsusb -v` on the base image: device descriptor and the 116-byte configuration exactly as section
   4.1/4.2 stock; the four report descriptors `cmp`-identical to `report-descriptors/input0..3.bin` of the
   2026-12-19 scan.
2. With `RC1_NKRO`: interface 1's report descriptor differs from `input1.bin` at offset 31 only (`00` → `02`).
3. With `RC1_VIAL`: `bNumInterfaces` 5, `wTotalLength` 148, interface 4 with EP `0x86` IN 32 / `0x07` OUT 64; serial
   string `vial:f64c2b3c`; vial.rocks lists the keyboard.
4. `openrealforce` (read-only commands) still finds `0853:031A` and gets `02` answered on interface 2 in every
   build.
5. 200 back-to-back Vial requests (`0x01`, get protocol version) are all answered (the 50 % failure mode of ikarosu's
   32-byte OUT endpoint must not appear).
6. Consumer: Mute press → `02 80 00 00`; release → `02 00 00 00`. Volume Up → `02 00 02 00`; Volume Down →
   `02 00 01 00`; Mute and Volume Up together → `02 80 02 00`.
7. Sleep the Mac (Apple menu → Sleep), press a letter: the Mac wakes; typing works after wake.

## 14. Open questions

| Question | Confidence in current answer |
|---|---|
| Does A0.12 really send keyboard reports on interface 0 or interface 1 on macOS and Windows (6KRO or NKRO)? Answered by a read-only input capture while the user types, on stock. | unknown (static analysis of descriptors only) |
| Does REALFORCE CONNECT or Topre's updater object to a fifth interface or a serial string? ikarosu's experience with PFU's tools says no. | guess |
| Does the updater (`0x08000000`) re-enumerate as `0853:031A` with the same interface layout? Seen as `031A` on our unit; layout not recorded. | confirmed on hardware (IDs only) |
| A simple-mode (one boot interface) option for KVMs, Topre's Fn + S + M behaviour: offer it later? | decision pending (user) |
| iInterface 5 `Keyboard`: emulated A0.12's string table only showed 1 and 2; the scan showed `Keyboard` at 5 on our unit. | confirmed on hardware |
| A0.12's idle handling (SET_IDLE): we assume no repeats, as the X1P/HHKB stack. | guess |
