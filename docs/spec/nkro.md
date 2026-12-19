# Spec: NKRO (feature 1)

Status: draft, 2026-12-20. Sources: the A0.12 report descriptors (emulated and seen on our unit, 2026-12-19),
ikarosu's NKRO steps on the HHKB (hardware log 2026-11-27), the public USB HID 1.11 specification and HID Usage
Tables. Related: [usb.md](usb.md) (descriptors, pipeline), [keys.md](keys.md) (keyboard state).

## 1. Purpose

Every held key reaches the host, however many are held, on macOS, Windows and Linux, without a driver. BIOSes and
other boot-protocol hosts keep getting the standard 8-byte 6-key report.

## 2. What A0.12 has

- Interface 1 already declares an NKRO keyboard: report ID 1, one constant byte, then 232 one-bit fields for
  usages 0x00-0xE7 (A0.12 descriptor, [usb.md](usb.md) 4.3).
- But that field is declared **Input (Data, Array)** (`81 00`), not Variable. With report size 1 and logical
  range 0-1, an array field holds indices, not a bitmap: a host reads each set bit as "usage 0x01"
  (ErrorRollOver) and drops the report. ikarosu hit exactly this on the HHKB (same Topre/PFU HID stack): sending
  the bitmap through the stock descriptor typed nothing (2026-11-27), and stock A2.49 itself never sent keys on
  that report on macOS.
- Topre advertises "full NKRO over USB on Windows; limited on Mac" for the RC1. How A0.12 achieves the Windows
  part with this descriptor (or whether it only sends 6KRO on interface 0) is **not known** (section 8).
- A0.12's "simple mode" (Fn + S + M held, the one-interface configuration) is the user-facing NKRO-off switch.

## 3. Decision

- Change one byte of interface 1's report descriptor: offset 31, `81 00` → `81 02` (Input Data,Var). Everything
  else in the descriptor, the report ID and the report length stay as A0.12. This is what ikarosu's main build
  does (its "step 1: real NKRO", user-checked: types normally, NKRO works).
- In report protocol, every keyboard state goes out as this report (interface 1, report ID 1); interface 0 is
  silent. In boot protocol, the boot report on interface 0 (6 keys).
- NKRO is on in every build with `RC1_NKRO` (default). There is no runtime switch in v1 (section 8).

## 4. The report

Interface 1, EP `0x82`, 31 bytes including the report ID:

| Byte | Content |
|---|---|
| 0 | `01` (report ID) |
| 1 | `00` (constant byte of the descriptor) |
| 2-30 | bitmap of usages 0x00-0xE7: usage U is byte `2 + U / 8`, bit `U mod 8` (bit 0 = least significant) |

- Modifiers are in the bitmap: E0-E7 are byte 30, bits 0-7 (LCtrl, LShift, LAlt, LGUI, RCtrl, RShift, RAlt, RGUI).
  There is no separate modifier byte.
- Usages 0x00-0x03 (reserved, ErrorRollOver, POSTFail, ErrorUndefined) are never set.
- Usages above 0xE7 cannot be expressed. The RC1's keymaps only use usages up to 0x91 plus modifiers.
- Every usage the RC1 sends (including International1-5 `87`-`8B` and LANG1/2 `90`/`91`) fits.

### 4.1 Boot report (interface 0) from the same state

8 bytes: byte 0 modifier bits (E0 = bit 0 ... E7 = bit 7), byte 1 `00`, bytes 2-7 the six boot slots in press
order, unused slots `00`. The six slots follow [keys.md](keys.md) 7.1: on a seventh non-modifier key the oldest
slot is evicted (the evicted key stays in the bitmap, so NKRO hosts still see it). This matches ikarosu and stock
HHKB behaviour; A0.12's own boot rollover was not observed.

## 5. How the host selects boot/6KRO or NKRO

The host never asks for NKRO; it chooses the **protocol of interface 0**, the only boot-subclass keyboard:

| Interface 0 protocol | Who sets it | Keys go out as |
|---|---|---|
| report (1) | default after every bus reset and SET_CONFIGURATION (HID 1.11 7.2.6); OS drivers | NKRO report, interface 1 |
| boot (0) | BIOS/UEFI and other boot hosts (SET_PROTOCOL 0) | boot report, interface 0 |

- SET_PROTOCOL on any other interface is accepted and has no effect.
- On every change of interface 0's protocol: resync ([usb.md](usb.md) 8.3) on the newly selected interface; if the
  other interface last sent a non-zero report, it sends an all-zero one first (so no key sticks).
- Hosts that never send SET_PROTOCOL but only read interface 0 (some KVMs, some boot loaders) see no keys. A0.12's
  simple mode exists for them; ours is an open question (section 8).

## 6. Timing and state

- One report per state change, each a full snapshot ([usb.md](usb.md) 8.1); no idle repeats.
- The report is built from the key engine's state when the change happens, not when it is sent, so queued reports
  replay every intermediate state in order.

## 7. Test vectors

Report bytes are hex, byte 0 first.

| Held | NKRO report (interface 1) | Boot report (interface 0, boot protocol) |
|---|---|---|
| nothing | `01 00` + 29 × `00` | `00 00 00 00 00 00 00 00` |
| LShift, then A, then S | `01 00 10 00 40` + 25 × `00` + `02` | `02 00 04 16 00 00 00 00` |
| ろ, ¥, かな (in that order) | `01 00` + 16 × `00` + `80 03` + 11 × `00` | `00 00 87 89 88 00 00 00` |
| A S D F G H J (in that order) | `01 00 90 2E 40` + 26 × `00` | `00 00 16 07 09 0A 0B 0D` |

Last row: A = `04`, S = `16`, D = `07`, F = `09`, G = `0A`, H = `0B`, J = `0D`. The NKRO report has all seven. In the
boot report J evicts the oldest key (A) and the slots stay in press order: S D F G H J.

Host checks:

1. macOS: hold 10 letters in a text field; all 10 appear (key repeat aside), in the order pressed.
2. Windows: same, plus the On-Screen Keyboard shows all 10 held.
3. Boot protocol (a PC's BIOS setup or a Linux `usbhid` quirk forcing boot protocol): typing works; 7 keys held show
   only the last 6.
4. `ioreg` (macOS) shows `29 E7 81 02` in interface 1's descriptor.

## 8. Open questions

| Question | Confidence |
|---|---|
| How A0.12 delivers NKRO on Windows with `81 00`, and whether it sends keys on interface 0 or 1. A read-only capture of stock while typing answers it. | unknown (static analysis of descriptors only) |
| A runtime NKRO off switch (Topre's simple mode, Fn + S + M, or a Vial setting) for KVMs and boot loaders that read interface 0 without SET_PROTOCOL. | decision pending (user) |
| A0.12's boot-report rollover rule (oldest evicted, or ErrorRollOver). We use oldest-evicted, as ikarosu. | guess |
| Windows caches report descriptors per device instance; a host that saw A0.12 may need a replug to see `81 02`. ikarosu saw no issue on macOS. | guess |
