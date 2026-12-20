# Spec: key processing (key indices, layers, default keymaps, Fn functions, modifiers, report state)

Status: draft, 2026-12-20. Sources: A0.12's factory keymap (the ROM blocks A0.12 writes on a blank board, in the
emulator; the same values were read back read-only from our RC1 before any change), REALFORCE CONNECT's profile
key names, the manual and reviews for the Fn functions, and ikarosu's key engine. Related: [usb.md](usb.md),
[nkro.md](nkro.md), [vial.md](vial.md), [ansi.md](ansi.md); base specs `ec-scan.md` (produces key edges) and `indicators.md`.

Implementers reuse ikarosu's clean key engine (`firmware/keys/`: layers, press-time resolution, the 32-bit stored
keycode form, report state, consumer keys, ANSI hook). This spec gives the RC1's numbers and every place the RC1
differs. Where it says "as ikarosu", ikarosu's `firmware/keys/` behaviour is meant.

## 1. Purpose

Turn key edges from the scanner into keyboard and consumer state for [usb.md](usb.md), through a 4-layer keymap that
Vial can edit, starting from A0.12's own default JIS keymap and Fn layer.

## 2. Key indices

- The RC1 has **82 keys**. Each has a **key index** 0-127: Topre's own numbering, the position in A0.12's
  128-entry keymaps (ROM blocks 64-71 = base, 72-79 = Fn, 32 bytes = 16 big-endian codes per block). The scanner
  (`ec-scan.md`) reports edges as key indices.
- Indices with no key: 28, 44, 58, 61, 62, 68, 70-74, 76, 77, 79-81, 84-87, 89-108, 110, 123-127. They never produce
  edges; their keymap entries are kept (Vial can read and write them) but never used.
- **Vial position** of index i: row `i / 16`, column `i % 16` (an 8 × 16 matrix, [vial.md](vial.md) 8). Index 30 (A)
  is row 1, column 14.
- Whether Topre's numbering equals the electrical scan matrix is the scan spec's business; this spec only needs the
  index of each physical key (table, section 4).

## 3. Inputs

- Key edges `(index, pressed, time)` from the scanner, in order, at most one edge per key per scan.
- No presence chord: the RC1 has no physical second factor ([vial.md](vial.md) 6, decided 2026-12-20). Observers
  see edges before the keymap, as in ikarosu.
- ANSI mode ([ansi.md](ansi.md) 7): checked at each press after the code is resolved (entry `7E00`, exit codes,
  left-Shift translation), and at each release of a translated key.

## 4. Default keymaps

**Layer 0** is A0.12's base layer. **Layer 1** is A0.12's Fn layer, as far as v1 implements it (section 5).
**Layer 2** is all transparent (reserved: Bluetooth, item 5). **Layer 3** is the ANSI layer ([ansi.md](ansi.md)).

Table columns: A0.12's 16-bit codes as stored by Topre (`00xx` = keyboard usage, `1000` = Fn, `10xx` = Topre
function, `C0xx` = consumer usage `0xx`), and ours as 16-bit Vial/VIA keycodes (`0001` = transparent, `0000` =
no key, `5221` = MO(1), `00A8`/`00A9`/`00AA` = Mute/Volume Up/Volume Down). The Vial ↔ stored-form translation
is ikarosu's (`firmware/vial/vial_translate.c`).

"Legend" is what is printed on the keycap (checked against a photo of the user's RC1, 2026-12-20). On the left
of A and along the bottom-left it differs from the key's A0.12 code: 29 is printed Ctrl but A0.12 sends Caps Lock,
57 is printed Fn but sends Ctrl, 69 Caps Lock / Fn, 67 Alt / Win, 59 Win / Alt.

| Key index | Vial row,col | Legend | A0.12 base | A0.12 Fn | Our layer 0 (VIA) | Our layer 1 (VIA) |
|---|---|---|---|---|---|---|
| 0 | 0,0 | E/J (半角/全角) | `0035` Grave (JIS 半角/全角) | `0000` (none) | `0035` | `0001` |
| 1 | 0,1 | 1 | `001E` 1 | `1080` Topre: PAIR SL1 | `001E` | `0000` |
| 2 | 0,2 | 2 | `001F` 2 | `1081` Topre: PAIR SL2 | `001F` | `0000` |
| 3 | 0,3 | 3 | `0020` 3 | `1082` Topre: PAIR SL3 | `0020` | `0000` |
| 4 | 0,4 | 4 | `0021` 4 | `1083` Topre: PAIR SL4 | `0021` | `0000` |
| 5 | 0,5 | 5 | `0022` 5 | `1084` Topre: USB | `0022` | `0000` |
| 6 | 0,6 | 6 | `0023` 6 | `0000` (none) | `0023` | `0001` |
| 7 | 0,7 | 7 | `0024` 7 | `0000` (none) | `0024` | `0001` |
| 8 | 0,8 | 8 | `0025` 8 | `0000` (none) | `0025` | `0001` |
| 9 | 0,9 | 9 | `0026` 9 | `0000` (none) | `0026` | `0001` |
| 10 | 0,10 | 0 | `0027` 0 | `0000` (none) | `0027` | `0001` |
| 11 | 0,11 | - | `002D` - (Minus) | `0046` Print Screen | `002D` | `0046` |
| 12 | 0,12 | ^ | `002E` = (Equal; JIS ^) | `0047` Scroll Lock | `002E` | `0047` |
| 13 | 0,13 | ¥ | `0089` International3 (¥) | `0048` Pause | `0089` | `0048` |
| 14 | 0,14 | BS | `002A` Backspace | `0049` Insert | `002A` | `0049` |
| 15 | 0,15 | Tab | `002B` Tab | `0000` (none) | `002B` | `0001` |
| 16 | 1,0 | Q | `0014` Q | `1023` Topre: APC1 | `0014` | `0000` |
| 17 | 1,1 | W | `001A` W | `1024` Topre: APC2 | `001A` | `0000` |
| 18 | 1,2 | E | `0008` E | `1025` Topre: APC3 | `0008` | `0000` |
| 19 | 1,3 | R | `0015` R | `1026` Topre: APC4 | `0015` | `0000` |
| 20 | 1,4 | T | `0017` T | `0000` (none) | `0017` | `0001` |
| 21 | 1,5 | Y | `001C` Y | `0000` (none) | `001C` | `0001` |
| 22 | 1,6 | U | `0018` U | `0000` (none) | `0018` | `0001` |
| 23 | 1,7 | I | `000C` I | `0000` (none) | `000C` | `0001` |
| 24 | 1,8 | O | `0012` O | `0000` (none) | `0012` | `0001` |
| 25 | 1,9 | P | `0013` P | `10A0` Topre: PAIR RUN | `0013` | `0000` |
| 26 | 1,10 | @ | `002F` [ (JIS @) | `0000` (none) | `002F` | `0001` |
| 27 | 1,11 | [ | `0030` ] (JIS [) | `0000` (none) | `0030` | `0001` |
| 29 | 1,13 | Ctrl | `0039` Caps Lock | `0000` (none) | `0039` | `0001` |
| 30 | 1,14 | A | `0004` A | `0000` (none) | `0004` | `0001` |
| 31 | 1,15 | S | `0016` S | `0000` (none) | `0016` | `0001` |
| 32 | 2,0 | D | `0007` D | `0000` (none) | `0007` | `0001` |
| 33 | 2,1 | F | `0009` F | `0000` (none) | `0009` | `0001` |
| 34 | 2,2 | G | `000A` G | `0000` (none) | `000A` | `0001` |
| 35 | 2,3 | H | `000B` H | `0000` (none) | `000B` | `0001` |
| 36 | 2,4 | J | `000D` J | `0000` (none) | `000D` | `0001` |
| 37 | 2,5 | K | `000E` K | `0000` (none) | `000E` | `0001` |
| 38 | 2,6 | L | `000F` L | `0000` (none) | `000F` | `0001` |
| 39 | 2,7 | ; | `0033` ; | `0000` (none) | `0033` | `0001` |
| 40 | 2,8 | : | `0034` ' (JIS :) | `0000` (none) | `0034` | `0001` |
| 41 | 2,9 | ] | `0032` Non-US # (JIS ]) | `0000` (none) | `0032` | `0001` |
| 42 | 2,10 | Enter | `0028` Enter | `0000` (none) | `0028` | `0001` |
| 43 | 2,11 | Shift (left) | `00E1` LShift | `00E1` LShift | `00E1` | `0001` |
| 45 | 2,13 | Z | `001D` Z | `0000` (none) | `001D` | `0001` |
| 46 | 2,14 | X | `001B` X | `0000` (none) | `001B` | `0001` |
| 47 | 2,15 | C | `0006` C | `0000` (none) | `0006` | `0001` |
| 48 | 3,0 | V | `0019` V | `0000` (none) | `0019` | `0001` |
| 49 | 3,1 | B | `0005` B | `0000` (none) | `0005` | `0001` |
| 50 | 3,2 | N | `0011` N | `0000` (none) | `0011` | `0001` |
| 51 | 3,3 | M | `0010` M | `0000` (none) | `0010` | `0001` |
| 52 | 3,4 | , | `0036` , | `0000` (none) | `0036` | `0001` |
| 53 | 3,5 | . | `0037` . | `0000` (none) | `0037` | `0001` |
| 54 | 3,6 | / | `0038` / | `0000` (none) | `0038` | `0001` |
| 55 | 3,7 | ろ | `0087` International1 (ろ) | `0000` (none) | `0087` | `0001` |
| 56 | 3,8 | Shift (right) | `00E5` RShift | `00E5` RShift | `00E5` | `0001` |
| 57 | 3,9 | Fn | `00E0` LCtrl | `00E0` LCtrl | `00E0` | `0001` |
| 59 | 3,11 | Win | `00E2` LAlt | `00E2` LAlt | `00E2` | `0001` |
| 60 | 3,12 | Space | `002C` Space | `0000` (none) | `002C` | `0001` |
| 63 | 3,15 | Ctrl (right) | `00E4` RCtrl | `0065` Application | `00E4` | `0065` |
| 64 | 4,0 | 無変換 | `008B` International5 (無変換) | `0000` (none) | `008B` | `0001` |
| 65 | 4,1 | 変換 | `008A` International4 (変換) | `0000` (none) | `008A` | `0001` |
| 66 | 4,2 | Kana (かな) | `0088` International2 (かな) | `0000` (none) | `0088` | `0001` |
| 67 | 4,3 | Alt | `00E3` LGUI | `00E3` LGUI | `00E3` | `0001` |
| 69 | 4,5 | Caps Lock | `1000` Fn (momentary) | `0000` (none) | `5221` | `0001` |
| 75 | 4,11 | Del | `004C` Delete | `1099` Topre: PAIR DEL | `004C` | `0000` |
| 78 | 4,14 | ← | `0050` ← | `004A` Home | `0050` | `004A` |
| 82 | 5,2 | ↑ | `0052` ↑ | `004B` Page Up | `0052` | `004B` |
| 83 | 5,3 | ↓ | `0051` ↓ | `004E` Page Down | `0051` | `004E` |
| 88 | 5,8 | → | `004F` → | `004D` End | `004F` | `004D` |
| 109 | 6,13 | Esc | `0029` Esc | `10A1` Topre: PAIR ESC | `0029` | `0000` |
| 111 | 6,15 | F1 | `003A` F1 | `1014` Topre: MAP1 | `003A` | `0000` |
| 112 | 7,0 | F2 | `003B` F2 | `1015` Topre: MAP2 | `003B` | `0000` |
| 113 | 7,1 | F3 | `003C` F3 | `1016` Topre: MAP3 | `003C` | `0000` |
| 114 | 7,2 | F4 | `003D` F4 | `1017` Topre: MAP4 | `003D` | `0000` |
| 115 | 7,3 | F5 | `003E` F5 | `0000` (none) | `003E` | `0001` |
| 116 | 7,4 | F6 | `003F` F6 | `C0E2` Consumer Mute | `003F` | `00A8` |
| 117 | 7,5 | F7 | `0040` F7 | `C0EA` Consumer Volume Down | `0040` | `00AA` |
| 118 | 7,6 | F8 | `0041` F8 | `C0E9` Consumer Volume Up | `0041` | `00A9` |
| 119 | 7,7 | F9 | `0042` F9 | `10A2` Topre: PAIR CHK | `0042` | `0000` |
| 120 | 7,8 | F10 | `0043` F10 | `10B3` Topre: BATT CHK | `0043` | `0000` |
| 121 | 7,9 | F11 | `0044` F11 | `10B0` Topre: ECO | `0044` | `0000` |
| 122 | 7,10 | F12 | `0045` F12 | `1001` Topre: SAVE | `0045` | `0000` |

Legends are the printed JIS legends. The order of the bottom-left keys (Ctrl, Fn, Win, Alt) is not confirmed
(section 11); it does not change any index.

### 4.0 Our default keymap (decided 2026-12-20) — overrides the table above

The user's keymap is the default, **not** A0.12's factory keymap. It is the user's REALFORCE CONNECT layout (read
from our unit's dump, surface A) plus the user's own requests; it matches the keycaps on our RC1. The table above
stays as the record of A0.12's factory map; where they differ, **this section wins**. Layer 2 is unchanged; layer 3
is the ANSI layer of [ansi.md](ansi.md) 4 (from 0.4.0; all transparent before).

Layer 0 (base), changes from the table above, by physical position:

| Key index | Position (matrix-map.md) | Legend on our keycaps | Layer 0 (VIA) |
|---|---|---|---|
| 29 | R3.1, left of A | Ctrl | `00E0` Left Ctrl |
| 57 | R5.1, bottom left | Fn | `5221` MO(1) |
| 69 | R5.2 | Caps Lock | `0039` Caps Lock |
| 67 | R5.3 | Alt | `00E2` Left Alt (Mac Option) |
| 59 | R5.4 | Windows | `00E3` Left GUI (Mac Command) |
| 64 | R5.5, left of Space | 英数 | `0091` LANG2 (Mac 英数) |
| 60 | R5.6 | Space | `002C` Space (unchanged) |
| 65 | R5.7, right of Space | かな | `0090` LANG1 (Mac かな) |
| 66 | R5.8 | Kana | `0088` International2 (PC かな) |
| 63 | R5.9 | Ctrl (right) | `5221` MO(1): right Ctrl is a second Fn |

Every other layer-0 key is as the table above.

Layer 1 (Fn), changes from the table above:

| Key index | Key | Layer 1 (VIA) |
|---|---|---|
| 5 | 5 | `7E01` USB (custom keycode, vial.md 8.3; does nothing until Bluetooth exists) |
| 10 | 0 | `7E01` USB, in addition to Fn+5 |
| 13 | ¥ | `00AE` Media Play/Pause (not Pause) |
| 15 | Tab | `0039` Caps Lock |
| 30 | A | `00AA` Volume Down (HHKB) |
| 31 | S | `00A9` Volume Up (HHKB) |
| 32 | D | `00A8` Mute (HHKB) |
| 33 | F | `00B0` Eject (HHKB) |
| 56 | Shift (right) | `7E00` ANSI mode, from 0.4.0 (feature 4, [ansi.md](ansi.md)); `0001` before |
| 120 | F10 | `7E0A` Battery, with feature 5's first slice ([indicators.md](indicators.md) 5.1); `0000` (no key) before |
| 57, 63, 69, 67, 59 | the keys moved above | `0001` transparent (each Fn key's own layer-1 entry is never used) |

Every other layer-1 key is as the table above (F6/F7/F8 mute and volume, arrows Home/PgUp/PgDn/End, - Print
Screen, ^ Scroll Lock, BS Insert; Topre functions without a v1 meaning do nothing).

### 4.1 Topre's code classes, mapped

| A0.12 code | Meaning | Ours |
|---|---|---|
| `0000` | nothing (base); on the Fn side, see 5.2 | `0000` in layer 0 never occurs on a real key; `0001` (transparent) in layer 1 |
| `0001`-`00E7` | keyboard usage | same usage |
| `1000` | Fn: Fn side while held | MO(1), VIA `5221` |
| `1001`-`10FF` | Topre function (section 5) | v1: `0000` (no key) unless section 5 says otherwise |
| `C0xx` | consumer usage `0xx` (Mute `E2`, Volume Down `EA`, Volume Up `E9` used by default) | the VIA consumer keycode: `00A8` Mute, `00A9` Volume Up, `00AA` Volume Down |

## 5. Topre's Fn functions in v1

A0.12's Fn layer and the manual's function list, joined by key index (A0.12 codes from the factory keymap;
functions from the manual's table and reviews; the pairing of code to function is from position, not from code).

| Fn + key (index) | A0.12 code | Function (manual) | v1 |
|---|---|---|---|
| 1-4 (1-4) | `1080`-`1083` | PAIR SL1-SL4: select / pair Bluetooth slot | no key; later item 5 (Bluetooth) |
| 5 (5) | `1084` | USB: switch to USB | no key; item 5 |
| P (25) | `10A0` | PAIR RUN: start pairing | no key; item 5 |
| Esc (109) | `10A1` | PAIR ESC: cancel pairing (by position) | no key; item 5 |
| Del (75) | `1099` | PAIR DEL: delete pairings | no key; item 5 |
| F9 (119) | `10A2` | PAIR CHK: show slot on LED (by position) | no key; item 5 |
| F10 (120) | `10B3` | BATT CHK: battery level on LED | no key; then **Battery** `7E0A` with feature 5's first slice ([indicators.md](indicators.md) 5.1) |
| F11 (121) | `10B0` | ECO: cycle eco mode | no key; item 5 |
| F12 (122) | `1001` | SAVE: save settings (by position) | no key (Vial saves by itself) |
| F1-F4 (111-114) | `1014`-`1017` | MAP1-MAP4: switch Topre keymap | no key (Vial's layers replace Topre's four maps) |
| Q W E R (16-19) | `1023`-`1026` | APC1-APC4: switch actuation map | no key; with calibration/APC (later) |
| F6 F7 F8 (116-118) | `C0E2` `C0EA` `C0E9` | Mute, Volume Down, Volume Up | **kept** (consumer) |
| - ^ ¥ BS (11-14) | `0046`-`0049` | Print Screen, Scroll Lock, Pause, Insert | **kept** |
| ← ↑ ↓ → (78, 82, 83, 88) | `004A` `004B` `004E` `004D` | Home, Page Up, Page Down, End | **kept** |
| Ctrl right (63) | `0065` | Application | **kept** |
| Shift left, Ctrl left, Alt, Win (43, 57, 59, 67) | the same modifier | modifiers still work with Fn held | kept (transparent) |
| Shift right (56) | `00E5` | RShift | until feature 4 transparent (RShift); then **ANSI mode** ([ansi.md](ansi.md)) |
| S + M held (chord) | — | simple mode toggle | not in v1 ([usb.md](usb.md) 4.5) |

"No key" positions stay `0000` so that Fn + 1 never types a 1 by surprise; when Bluetooth arrives they get its custom
keycodes ([vial.md](vial.md) 8.3). They are ordinary keymap entries: the user can put anything there with Vial.

### 5.1 Fn side, unlisted keys

A0.12's Fn layer lists every modifier explicitly and is `0000` elsewhere, which most likely means "no key" (Fn + A
types nothing on stock). **Deliberate difference:** our layer 1 is transparent except for the entries above, so Fn
+ A types A, as ikarosu and Vial users expect. The "Shift+Fn+← vs Fn+Shift+←" order quirk reported on stock does
not exist here: with transparent modifiers and press-time resolution both orders give Shift + Home.

## 6. Layers

As ikarosu (`firmware/keys`, its archived keys.md 5): 4 layers with keymaps (0-3), state for 16; held layers with
reference counts, latched set, default layer; lookup from the highest active layer down, `0` (transparent)
falls through, `40000000` (Vial's KC_NO, stored form) stops. Codes are resolved once at press and remembered per
key index (so releasing Fn before A still releases A). Layer state is RAM only, reset at every start. The RC1
changes only the sizes: 128 key indices per layer.

## 7. Keyboard state and reports

As ikarosu's state (modifier bits, six boot slots in press order with oldest-evicted on a seventh key, and a bitmap
of usages 0x00-0xE7), with the RC1's report formats ([usb.md](usb.md) 7.1, [nkro.md](nkro.md)).

### 7.1 Press and release

- Usage 0x04-0xA4 (other than E0-E7): set its bit; put it in the first free boot slot, or evict the oldest slot if
  all six are full; produce a report. A usage already held by another key adds a reference (no new report).
- Release: drop the reference; when none is left, clear the bit and its slot (slots after it move up); produce a
  report.
- Modifier E0-E7: set/clear the modifier bit (reference-counted: two Shifts held, one released, Shift stays).
- Every change produces exactly one queued report snapshot ([usb.md](usb.md) 8.1).

### 7.2 Modified keys (`LSFT(kc)` and friends)

As ikarosu's main build (1.1.2 on), in every mode, for every modified key with a usage (`0004`-`00A4`):

- **Press**: first end every modified key still live (below); then the modifier mask goes on, in a report of its own
  if it changes the visible state; then, if the usage is already down (held by another key), one **gap** report:
  the current state without that usage (so the host sees a new press); then the usage, one report.
- **Release**: the usage reference dropped (a report if it was the last), then the mask (a report if the visible
  state changes). If the key was ended earlier, its release does nothing.
- **Ending**: the press of any other key that sends a usage (a plain usage, another modified key, an ANSI
  translation) first ends every live modified key exactly as its release would. Without it the next key of a roll
  went out under the first key's modifier (`@` then `a` typed `@A` in ANSI mode and failed a password on the HHKB).
  Modifier keys, layer keys, custom keycodes and consumer keys end nothing. A modifier-only entry (`LSFT(kc)` with
  no usage) is never live: it is a plain modifier.

Used by the ANSI layer ([ansi.md](ansi.md) 4, 5.3) and by anything the user sets in Vial. Test vectors: ansi.md
11.2 V11, V12.

### 7.3 Rollover

- **NKRO** in report protocol: every held key and modifier is in the bitmap ([nkro.md](nkro.md)).
- **6KRO** in boot protocol: the six most recent non-modifier keys; modifiers always.
- Topre capacitive switches do not ghost; no anti-ghosting logic.

### 7.4 Host LED state

Stored from SET_REPORT ([usb.md](usb.md) 6). The RC1 has no Caps Lock LED; v1 shows nothing (A0.12 doesn't either).

### 7.5 Consumer keys

A consumer press sets its bit in the 20-bit consumer bitmap ([usb.md](usb.md) 7.2) and produces a consumer report;
release clears it. Reference-counted like keys. Usages outside the 20 (or the VIA codes Fast Forward, Rewind, WWW
Stop) do nothing.

### 7.6 Codes that do nothing in v1

As ikarosu's "stored codes with no handler": system control (power/sleep/wake: the RC1 has no System Control
collection), mouse keys (interface 3 is not driven in v1), macros, hold-taps, one-shots, RGB/backlight, MIDI, any
custom keycode without a handler yet. Press and release are consumed with no report.

## 8. Custom keycodes

Vial custom keycodes start at `0x7E00` (stored as the same number, as ikarosu). The RC1's numbering is fixed in
[vial.md](vial.md) 8.3; from 0.4.0 `0x7E00` ANSI mode has a handler (feature 4, [ansi.md](ansi.md)); `0x7E01` does nothing until Bluetooth.

## 9. Timing

- Every edge is processed in the key task in arrival order; at most one report per state change; no hold-tap
  timers (none are in the default keymap and hold-taps do nothing in v1).
- Latency added by the key engine: well under 1 ms per edge; the report leaves at the next 1 ms poll.

## 10. Test vectors

1. Base: every key of the table types its usage on a JIS host (macOS "Japanese" input, Windows JIS layout):
   半角/全角 toggles IME on Windows, ¥ types ¥ (`89`), ろ types \ / _ (`87`).
2. Fn + F6 / F7 / F8: Mute, Volume Down, Volume Up (consumer reports, [usb.md](usb.md) 13).
3. Fn + ← ↑ ↓ →: Home, Page Up, Page Down, End. Fn + - ^ ¥ BS: Print Screen, Scroll Lock, Pause, Insert.
   Fn + Ctrl (right): Application (menu key on Windows).
4. Fn + A: A (transparent). Fn + 1: nothing.
5. Press A, press Fn, release A, release Fn: A is released (press-time resolution).
6. Hold LShift, press Fn, press ←, release all: Shift + Home, then all released.
7. Hold 10 letters: all reach the host (NKRO, [nkro.md](nkro.md) 7).

## 11. Open questions

| Question | Confidence |
|---|---|
| ~~Physical order of the bottom-left keys and the exact widths.~~ Answered 2026-12-20 from a photo of the user's RC1: Fn, Caps Lock, Alt, Win, 無変換 (1u each), Space, 変換 (1u), Kana, Ctrl (1.25u each), ← ↓ → ; ろ sits between / and ↑, right Shift at the far right ([vial.md](vial.md) 8.1). | [U] |
| Topre's Fn-side `0000` means "no key" (vs "same as base"). | static analysis (pattern of explicit modifiers) |
| The pairing of `10A1` → PAIR ESC, `10A2` → PAIR CHK, `1001` → SAVE is by position and printed front legends; not checked. Irrelevant to v1 (all "no key"). | guess |
| Whether to import a user's REALFORCE CONNECT keymap (Topre's flash) on first start instead of the factory default. | decision pending (user) |
| A0.12's boot-slot rollover (oldest-evicted vs ErrorRollOver). | guess |
