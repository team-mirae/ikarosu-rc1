# Spec: Vial without a definition file (feature 2)

Status: draft, 2026-12-20. Sources: the public Vial and VIA protocols (vial.rocks / `vial-gui` behaviour, the VIA
protocol as documented by the VIA project), ikarosu's Vial work on the HHKB (its archived `spec/vial.md`, its
clean `firmware/vial/`, hardware log 2026-11-27), A0.12's flash use (emulated), and the RC1's key indices
([keys.md](keys.md)). Related: [usb.md](usb.md) (interface 4), [keys.md](keys.md), [remap-app.md](remap-app.md),
[ansi.md](ansi.md).

Implementers reuse ikarosu's clean `firmware/vial/` (command handler, gate, VIA ↔ stored keycode translation,
definition generator). This spec gives the RC1's values and every difference.

## 1. Purpose

Vial (desktop app and vial.rocks), usevia-compatible tools at protocol 9 and ikarosu.teammirae.com can read and
edit the RC1's 4-layer keymap over USB **with no definition file**: the firmware carries its own Vial definition.
Edits persist in flash, in a page A0.12 does not use, so A0.12's settings survive and going back to stock is
clean.

## 2. Transport

- Interface 4, raw HID usage page `0xFF60` / usage `0x61`, EP `0x07` OUT (64-byte endpoint, 32-byte reports), EP
  `0x86` IN, 32 bytes ([usb.md](usb.md) 4.2, 7.3).
- One request, one 32-byte reply, in order. A request shorter than 32 bytes is zero-padded. Multi-byte values are
  big-endian unless stated (VIA convention); Vial's definition size and page numbers are little-endian.
- Requests are handled in the USB task (no blocking); a flash save is scheduled, never done inside a request
  (section 7).
- Bytes a command does not set echo the request (VIA convention). Refused or unknown: byte 0 = `FF`.

## 3. Protocol versions (ikarosu's lessons)

- **VIA protocol 9** (`01` → `01 00 09`). Vial only accepts protocol 9 (vial-gui's supported list is "-1 and 9");
  ikarosu's first build answered 12 and vial.rocks failed right after downloading the definition (2026-11-27).
- **Vial protocol 6** (`FE 00` → byte 0 = `06`), keyboard ID in bytes 4-11 (section 8.4).
- The 64-byte OUT endpoint lesson is in [usb.md](usb.md) 4.2.

## 4. Commands

`req[n]` is request byte n, `resp[n]` reply byte n. "W" = a write (gated, section 6), "C" = can be critical.

| `req[0]` | Name | Reply / effect | Gate |
|---|---|---|---|
| `01` | get protocol version | `resp[1..2]` = `00 09` | |
| `02` | get keyboard value | sub `01` uptime: `resp[2..5]` ms since start; sub `02` layout options: `00 00 00 00`; sub `03` switch matrix state: **refused** (`FF`, rest zero); sub `04`: `00 00 00 04` (as ikarosu); other: `FF` | |
| `03` | set keyboard value | sub `02` (layout options): accepted, nothing stored; other: `FF` | W |
| `04` | get keycode | `req[1]` layer, `req[2]` row, `req[3]` col → `resp[4..5]` the stored 16-bit Vial keycode (section 5); outside 4 × 8 × 16: `00 00` | |
| `05` | set keycode | `req[1..3]` layer/row/col, `req[4..5]` keycode. Outside the matrix or layer ≥ 4: ignored, echo | W, C |
| `06`, `07`, `08`, `09` | lighting / custom values | `FF` (no lighting, no custom menus) | |
| `0A` | dynamic keymap reset ("EEPROM reset") | layers back to the defaults ([keys.md](keys.md) 4), combos and macros zeroed; a save is scheduled if anything changed | W, C |
| `0B` | bootloader jump | **plain MCU reset** (NVIC system reset), no reply. Not the Topre updater hand-off: that would leave the board in update mode until reflashed. | W, C |
| `0C` | macro count | `resp[1]` = 16 | |
| `0D` | macro buffer size | `resp[1..2]` = `00 40` (64 bytes) | |
| `0E` | macro get buffer | `req[1..2]` offset, `req[3]` size (clamped to 28) → `resp[4..]`; past the end: echo | |
| `0F` | macro set buffer | same addressing; stored verbatim. Macros are stored only, never played (keys.md 7.6) | W |
| `10` | macro reset | buffer zeroed | W |
| `11` | layer count | `resp[1]` = 4 | |
| `12` | dynamic keymap get buffer | `req[1..2]` byte offset, `req[3]` size (clamped to 28, even) → `resp[4..]` keycodes big-endian, in order layer, row, col (8 × 16 per layer, 256 bytes per layer, 1024 total). Past 1024: `00 00` | |
| `13` | dynamic keymap set buffer | same addressing; `req[4..]` keycodes | W, C |
| `14` | get encoder | `resp[4..5]` = `00 01` (no encoders) | |
| `15` | set encoder | ignored, echo | W |
| `FE` | Vial | section 4.1 | |
| other | | `FF` | |

### 4.1 Vial commands (`FE`, sub-command in `req[1]`)

| `req[1]` | Name | Reply |
|---|---|---|
| `00` | get keyboard ID | `resp[0]` = `06` (Vial protocol), `resp[1..3]` = 0, `resp[4..11]` keyboard ID |
| `01` | get definition size | `resp[0..3]` = size of the LZMA blob, little-endian |
| `02` | get definition page | `req[2..3]` page (little-endian) → 32 bytes of the blob at `page × 32`; past the end `FF` |
| `03` | get encoder | `resp[0..3]` = `00 01 00 01` (none, as ikarosu) |
| `04` | set encoder | ignored, echo (W) |
| `05` | get unlock status | `resp[0]` 1 = unlocked, `resp[1]` 1 = unlock in progress, `resp[2..9]` the unlock keys as (row, col): A `01 0E`, S `01 0F`, D `02 00`, F `02 01`; `resp[10..27]` `FF`; `resp[28..31]` = `FF hi FF lo`, the seconds of unlock left (Vial skips pairs starting `FF`) |
| `06` | unlock start | as `05` (bytes 0-1); starts a presence request (section 6) |
| `07` | unlock poll | `resp[0..1]` as `05`; `resp[2]` = counter 50 → 0 while A S D F are held (Vial draws its progress bar from it) |
| `08` | lock | locked; reply `FF`s |
| `09`-`0C` | QMK settings | `FF` × 32 (none) |
| `0D` | dynamic entries | op `00` (`req[2]`): `resp[1]` = 8 combos, every other count 0 (no tap dance, key override, alt repeat). Op `03` get combo `req[3]`: `resp[0]` = 0, `resp[1..10]` the entry (4 input keycodes, 1 output, 16-bit little-endian as Vial sends them); index ≥ 8: `resp[0]` = 1. Op `04` set combo: stored verbatim (W); index ≥ 8: `resp[0]` = 1. Other ops: `FF` |
| other | | `FF` × 32 |

Combos are stored only (never acted on in v1), as ikarosu.

## 5. Keycodes

- Vial keycodes are the 16-bit "v6" keycodes (Vial protocol 6 / VIA protocol 9 numbering): `0000` KC_NO, `0001`
  KC_TRNS, `0004`-`00E7` HID usages, `00A8`-`00BE` consumer/system, `5220`+n MO(n), `7E00`+ custom, and so on.
- **Stored as received.** Flash and RAM keep each entry as the 16-bit Vial keycode Vial wrote; `04`/`12` return it
  unchanged, so Vial always reads back exactly what it wrote. **Difference from ikarosu**, which keeps the 32-bit
  engine form and translates back for reads. The engine form (ikarosu's 32-bit stored keycodes, [keys.md](keys.md)
  6) is derived from it with ikarosu's `via_to_stored()` at load and at every write.
- Codes the engine cannot act on are stored and shown normally; they do nothing when pressed ([keys.md](keys.md)
  7.6).
- Positions with no key (index list in [keys.md](keys.md) 2) can be read and written like any other; they never fire.

## 6. Unlock gate

Same rules as ikarosu's gate (`firmware/vial/vial_gate.c`, built on ikarosu's `presence` chord), with RC1 keys:

- **Every write** (W in section 4) needs Vial to be unlocked. A write while locked is refused (`FF`, rest echo) and
  starts a presence request.
- **Unlock** = the presence chord: **A S D F** (indices 30-33) held together for **2 s** while a request is pending
  (Vial's unlock dialog sends `FE 06`, then polls `FE 07`). The status LED shows the pending request (`indicators.md`:
  proposed white, fast blink).
- Locks again after **10 minutes** without a write, on Vial's lock (`FE 08`) and at every reset.
- **Critical writes** (C): a change whose old or new keycode is in `4000`-`5FFF` (layer keys, layer-taps, old
  QK_BOOT), `7000`-`7FFF` (custom, macros, RGB, MIDI, reset), `0066` (Power) or `00A5`-`00A7` (system
  power/sleep/wake); and `0A`, `0B`. They need a fresh chord every time, even when unlocked; after one, critical
  writes are accepted for 10 s.
- `02 03` (switch matrix state, a keylogger primitive) is always refused.
- RC1 difference: no DIP switches, so ikarosu's "SW1 confirms" path does not exist.

Rationale (ikarosu's): any program on the host can open a raw HID device without permission; without a physical
gate, it could remap keys silently.

## 7. Storage in flash

### 7.1 Where

The STM32L433RC has 256 KB of flash in 2 KB pages, single bank (an erase or program stalls code fetch).

| Range | Owner | Our rule |
|---|---|---|
| `0x08000000`-`0x0800FFFF` | Topre's updater | never written |
| `0x08010000`-`0x0802FFFF` | application slot (A0.12's, then ours), covered by the `.rfb` inner CRC and rewritten whole by every update | **no data**: a byte written here changes the slot's CRC, and every update erases it |
| `0x08030000`-`0x080307FF` | Topre identity page: model, unit number, calibration parameters (ROM blocks 0-3 and 55, [flash-layout.md](flash-layout.md); A0.12 rewrites it on a save only if its RAM copy differs) | read only (`ec-scan.md`/base may read calibration from it); never erased |
| `0x08030800`-`0x08030FFF` | Topre's boot record (the `E0` update flag the updater reads) | written only by the updater hand-off (`vendor-protocol.md`) |
| `0x08031000`-`0x080317FF` | Topre small journal (ROM block 190), written at first start and by A0.12 later | never written |
| **`0x08031800`-`0x08031FFF`** | **unused by A0.12** (section 7.6) | **ours: the Vial store** |
| `0x08032000`-`0x08038FFF`, `0x08039000`-`0x0803FFFF` | Topre profile/keymap/macro storage, two copies (each 14 pages, CRC at the end) | never written |

### 7.2 Format

The page holds two 1024-byte slots: slot A at `0x08031800`, slot B at `0x08031C00`. A slot:

| Offset | Size | Content |
|---|---|---|
| `000` | 4 | magic `"RV01"` (`52 56 30 31`) |
| `004` | 1 | layers = 4 |
| `005` | 1 | keys per layer = 82 |
| `006` | 2 | `00 00` |
| `008` | 4 | generation, little-endian, 1 upwards (`FFFFFFFF` = never valid) |
| `00C` | 4 | `00 00 00 00` |
| `010` | 656 | keymap: 4 layers × 82 keys × 16-bit Vial keycode, little-endian. Keys in ascending key index order (the 82 indices of [keys.md](keys.md) 4) |
| `2A0` | 64 | macro buffer, verbatim |
| `2E0` | 80 | 8 combos × 10 bytes, verbatim |
| `330` | 204 | reserved, `FF` (future settings: ANSI default, NKRO switch) |
| `3FC` | 4 | CRC-32 (IEEE 802.3: reflected polynomial `0xEDB88320`, init `FFFFFFFF`, final xor `FFFFFFFF`) over bytes `000`-`3FB`, little-endian |

- Positions without a key are not stored; they read as `0000` after a load (and a write to them is kept in RAM only).
- Programming is in 64-bit double words (the flash has ECC): write `000`-`3F7` first, then the last double word
  (which holds the CRC), so a torn write never has a valid CRC.

### 7.3 Load (at start)

A slot is valid if its magic, layers, key count and CRC are right and its generation is not `FFFFFFFF`. Load the
valid slot with the higher generation. None valid: the defaults ([keys.md](keys.md) 4), nothing written until the
first change.

### 7.4 Save

- Any write that changes the RAM image schedules a save **500 ms** after the last change (each change restarts the
  timer), as ikarosu.
- Save: if the slot other than the current one is fully erased (`FF`), write the new record there with
  generation + 1. Otherwise erase the page and write slot A with generation + 1. (The old record only exists in RAM
  during that erase: a power loss in those ~25 ms gives the defaults at the next start, never a corrupt keymap.)
- During an erase (about 22 ms) and programming (128 double words), code fetch from flash stalls: scanning and USB
  pause. Run the flash routine from RAM or accept the pause; host USB polls are NAKed by hardware meanwhile, nothing
  is lost.
- A save never runs while a Vial request is being handled; the USB task runs it between requests.

### 7.5 Reset

`0A` restores defaults and schedules a save like any change. Nothing ever erases the page on its own.

### 7.6 Why `0x08031800` is safe (evidence)

- A0.12's code references `0x08030000`, `0x08030800`, `0x08031000`, `0x08032000` and `0x08039000` as flash
  addresses, not `0x08031800` (static analysis of literals).
- In the emulator, A0.12 on a blank board erases and writes `0x08031000` (one 32-byte record) and
  `0x08032000`-`0x0803FFFF`; it does not touch `0x08031800`.
- With `0x08031800` filled with a test pattern, A0.12 restarted three times, saved keymap edits (`C2` + `C0 01`)
  each time, and left the pattern intact; it booted normally.

Not proven: Bluetooth, eco mode and battery paths of A0.12 never ran in the emulator; Topre's updater may erase the
settings area during an update (section 11).

## 8. The Vial definition

### 8.1 Contents

```json
{
 "name": "REALFORCE RC1 (JIS)",
 "vendorId": "0x0853",
 "productId": "0x031A",
 "matrix": {"rows": 8, "cols": 16},
 "customKeycodes": [],
 "layouts": {"keymap": [
  ["6,13", {"x": 0.5}, "6,15", "7,0", "7,1", "7,2", "7,3", "7,4", "7,5", "7,6", "7,7", "7,8", "7,9", "7,10", {"x": 0.5}, "4,11"],
  ["0,0", "0,1", "0,2", "0,3", "0,4", "0,5", "0,6", "0,7", "0,8", "0,9", "0,10", "0,11", "0,12", "0,13", "0,14"],
  [{"w": 1.5}, "0,15", "1,0", "1,1", "1,2", "1,3", "1,4", "1,5", "1,6", "1,7", "1,8", "1,9", "1,10", "1,11", {"x": 0.25, "w": 1.25, "h": 2, "w2": 1.5, "h2": 1, "x2": -0.25}, "2,10"],
  [{"w": 1.75}, "1,13", "1,14", "1,15", "2,0", "2,1", "2,2", "2,3", "2,4", "2,5", "2,6", "2,7", "2,8", "2,9"],
  [{"w": 2}, "2,11", "2,13", "2,14", "2,15", "3,0", "3,1", "3,2", "3,3", "3,4", "3,5", "3,6", "3,8", "5,2", "3,7"],
  [{"w": 1.25}, "3,9", "4,5", "4,3", "3,11", "4,0", {"w": 3.25}, "3,12", "4,1", {"w": 1.25}, "4,2", {"w": 1.25}, "3,15", "4,14", "5,3", "5,8"]
 ]}
}
```

- Labels are `"row,col"` = key index `row × 16 + col` ([keys.md](keys.md) 2). 82 keys, each once.
- Rows, top to bottom: Esc, F1-F12, Del (a half-unit gap after Esc, and before Del where the status LED sits);
  半角/全角 … BS; Tab … [ and the JIS Enter (two rectangles, as ikarosu's HHKB definition); Caps … ]; Shift (2u),
  Z … /, Shift right (1u), ↑, ろ; Ctrl, Fn, Win, Alt, 無変換, Space, 変換, かな, Ctrl right, ← ↓ →.
- Every row is 15 units wide. Widths of the bottom row and the order Ctrl, Fn, Win, Alt are approximate
  ([keys.md](keys.md) 11); they only change the drawing, never the keymap.
- `vendorId`/`productId` are informational (Vial matches by the serial tag and usage page).
- No `lighting`, no `layoutOptions` (JIS only).

### 8.2 Packing

As ikarosu's generator (`firmware/vial/gen_vial_definition.py`): the JSON re-serialised compact (`","` and `":"`
separators, keys in the order above, UTF-8), compressed with LZMA "alone" format, preset 9 extreme, dictionary 4 KiB,
lc 0, lp 0, pb 0. The blob is what `FE 01`/`FE 02` serve. With the JSON above: 818 bytes compact, 348 bytes LZMA
(11 pages of 32 bytes). The generator must be re-run (and these numbers and section 8.4 updated) whenever the JSON
changes. Vial checks it by decompressing and parsing; nothing else.

### 8.3 Custom keycodes (fixed numbering)

`customKeycodes[i]` is keycode `0x7E00 + i`. Entries are appended when their feature lands; numbers never change.

| Code | Name / shortName | Title | Lands with |
|---|---|---|---|
| `7E00` | `ANSI mode` / `ANSI` | Enter ANSI compatibility mode (US-layout host); see ansi.md | feature 4 |
| `7E01` | `USB` | Output to USB | item 5 (Bluetooth) |
| `7E02`-`7E05` | `BT 1` … `BT 4` | Select or pair Bluetooth slot 1-4 | item 5 |
| `7E06` | `BT Pair` | Start pairing | item 5 |
| `7E07` | `BT Pair cancel` | Cancel pairing | item 5 |
| `7E08` | `BT Clear` | Delete all pairings | item 5 |
| `7E09` | `BT Slot` | Show the current slot on the LED | item 5 |
| `7E0A` | `Battery` | Show the battery level on the LED | item 5 |
| `7E0B` | `Eco` | Cycle eco mode | item 5 |
| `7E0C`-`7E0F` | `APC 1` … `APC 4` | Switch actuation map | calibration/APC |

Rows after `7E00` are provisional until their spec is written; the rule "append only" is not. With feature 2 alone,
`customKeycodes` is `[]`.

### 8.4 Keyboard ID

8 bytes: the first 8 bytes of the MD5 of the compact JSON (as ikarosu's generator). It changes whenever the
definition changes, so Vial re-downloads and does not mix up saved layouts. For the JSON above: `F6 84 01 31 F1 9F
83 B9`.

### 8.5 The serial-number tag

String descriptor 3, `vial:f64c2b3c`, referenced by `iSerialNumber` ([usb.md](usb.md) 4.4). Without it Vial treats
the keyboard as a plain VIA device and asks for a definition file.

## 9. Timing and priorities

- Every request is answered within one USB task pass (no blocking), except `0B` (no answer, reset after the reply
  would have been sent: at most 10 ms later, so the host's transfer completes) and requests arriving during a flash
  save (delayed by up to ~30 ms).
- Unlock chord: 2 s hold; unlock idle timeout 10 min; critical window 10 s; save delay 500 ms.

## 10. Test vectors

Requests and replies in hex, 32 bytes, trailing bytes omitted (echoed or zero as stated).

| Request | Reply (first bytes) | Note |
|---|---|---|
| `01` | `01 00 09` | protocol 9 |
| `11` | `11 04` | 4 layers |
| `04 00 01 0E` | `04 00 01 0E 00 04` | layer 0, index 30 (A) = KC_A |
| `04 00 04 05` | `04 00 04 05 52 21` | index 69 (Fn) = MO(1) |
| `04 00 06 0D` | `04 00 06 0D 00 29` | index 109 (Esc) |
| `04 01 07 04` | `04 01 07 04 00 A8` | layer 1, index 116 (F6) = Mute |
| `04 01 00 01` | `04 01 00 01 00 00` | layer 1, index 1 (Fn + 1) = no key |
| `04 00 01 0C` | `04 00 01 0C 00 00` | index 28: no key there |
| `12 00 00 1C` | `12 00 00 1C 00 35 00 1E 00 1F 00 20 00 21 00 22 00 23 00 24 00 25 00 26 00 27 00 2D 00 2E 00 89` | layer 0, indices 0-13 |
| `FE 00` | `06 00 00 00 F6 84 01 31 F1 9F 83 B9` | Vial protocol 6, keyboard ID |
| `FE 01` | `5C 01 00 00` | definition size 348 |
| `FE 05` (locked) | `00 00 01 0E 01 0F 02 00 02 01 FF …` | unlock keys A S D F |
| `05 00 01 0E 00 05` (locked) | `FF 00 01 0E 00 05` | refused; presence request starts |
| `02 03` | `FF` + 31 × `00` | matrix state refused |

Host checks:

1. vial.rocks and Vial desktop open the RC1 with no file and show the layout of 8.1 with the keymap of keys.md 4.
2. Unlock with A S D F (2 s); change ¥ → W, it types W at once; unplug and replug: still W; `0A` (Reset keymap):
   ¥ again after replug.
3. Changing Fn (MO(1)) asks for a fresh A S D F hold even while unlocked.
4. 200 requests in a row: 200 replies.
5. After a Vial save, put A0.12 back with `openrealforce firmware-flash`: it boots, its CONNECT settings are as
   before; put ours back: the Vial keymap is still there (unless the updater erased the settings area, section 11).

## 11. Open questions

| Question | Confidence |
|---|---|
| Does Topre's updater erase `0x08030000`-`0x0803FFFF` (or `0x08031800`) during an update? If it does, our keymap resets to default after every install, and so would Topre's own settings (unlikely). | unknown (updater not available; model) |
| Does any A0.12 path (Bluetooth pairing, eco, battery, CONNECT macro or heatmap save) use `0x08031800`? Emulated boots and keymap saves do not. | emulated (partial) |
| What the `0x08031000` record holds (32 bytes, first byte `04`, ends `03 F8`). Not needed for Vial. | unknown |
| ~~A0.12's `0x08032000`/`0x08039000` copies: which is primary.~~ Settled in [flash-layout.md](flash-layout.md) ("Settings banks": A unless B's sequence number is A's + 1; saves alternate). | static, emulated |
| Bottom-row order and widths in the drawing. | guess |
| Is the 10-minute unlock and the critical-write rule what the user wants on the RC1 (same as the HHKB)? | decision carried over from ikarosu |
