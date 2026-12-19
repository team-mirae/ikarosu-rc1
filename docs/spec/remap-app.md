# Spec: RC1 support in ikarosu.teammirae.com (feature 3)

Status: draft, 2026-12-20. A change to the **ikarosu** repository's remap app (`remap-app/`), not to this firmware.
The app is ikarosu's own MIT code, so its implementers may read it; this spec says what the RC1 needs. Related:
[vial.md](vial.md) (the definition and protocol the app talks to), [usb.md](usb.md), [keys.md](keys.md),
[ansi.md](ansi.md).

## 1. Purpose

The remap app (static page, WebHID, VIA/Vial protocol over raw HID) shows and edits the RC1's keymap like the HHKB
Hybrid's and the HHKB Studio's: board picked by USB ID, an original drawing of the RC1 from its Vial layout, the RC1's
legends, the 4 layers, staged changes, the A S D F confirmation for critical changes.

## 2. What the app does today (relevant parts)

- `devices.js` lists boards (`hybrid`, `studio`) with VID/PID, layout file, rows, legends, colours, layer names,
  localStorage key, presets, case style, keycode equality, and whether custom keycode names come from the definition.
- `connect()` asks WebHID for every board's VID/PID with usage page `0xFF60` / usage `0x61`, then loads the board
  of the device picked.
- The keymap is read with `11` (layer count) and `12` (get buffer), and written with `05`, using
  `index = ((layer × rows + row) × COLS + col) × 2`, where **`COLS` is a constant 15** (`app.js`).
- Critical changes (layer, custom `7xxx`, power/system codes) are retried while the user holds A S D F; the app
  learns nothing about unlock keys from the keyboard.
- Custom keycode names come either from the Hybrid's built-in list or, with `customFromDefinition`, from the layout
  file's `customKeycodes` (`0x7E00 + i`); the palette heading is hard-coded "Studio controls" for the latter, and
  the mouse keycode group is shown whenever custom names come from the definition.

## 3. Changes

### 3.1 `devices.js`: an `rc1` entry

| Field | Value |
|---|---|
| `id` | `"rc1"` |
| `vendorId`, `productId` | `0x0853`, `0x031A` |
| `name` | `"REALFORCE RC1 (JIS)"` |
| `pick` | `"REALFORCE C1H"` (what the browser's device dialog shows: the USB product string) |
| `layoutFile` | `"rc1-layout.json"` (section 3.3) |
| `rows`, `cols` | `8`, `16` (new field `cols`; the existing boards get `cols: 15`) |
| `store` | `"ikarosu-remap-staged-rc1"` |
| `layerNames` | `["Base", "Fn", "Layer 2", "ANSI"]` |
| `presets` | `null` (no Layouts card in v1) |
| `caseStyle` | `"plain"` (the rounded case; no HHKB back tab) |
| `capOf` | `(rc) => RC1_CAPS[rc] \|\| rc` (section 3.4) |
| `grayOf` | `(rc) => RC1_GRAY.has(rc)` (section 3.4) |
| `same` | `(a, b) => a === b` (the RC1 stores keycodes exactly as sent, [vial.md](vial.md) 5) |
| `customFromDefinition` | `true` |
| `customTitle` (new) | `"RC1 functions"` |
| `mouse` (new) | `false` (no mouse keys in v1; the Studio sets `true`) |

### 3.2 `app.js` and `keycodes.js`

1. Replace the constant `COLS` by `board.cols` in `readKeymap()` and wherever an index is computed (two places
   today), so the RC1's 16-column buffer is addressed right: index of key index *k* on layer *l* =
   `(l × 128 + k) × 2`.
2. `loadBoard()`: `def.customKeycodes || []` (the RC1 definition has `[]` until feature 4), and pass
   `b.customTitle` instead of the literal "Studio controls" (the Studio's entry gets `customTitle: "Studio
   controls"`).
3. `setCustomNames(names, title, mouse)`: show the Mouse group only when the board says so (`withMouse = mouse`),
   not whenever names come from a definition.
4. `index.html`: a third board button, `<button id="board-rc1" title="REALFORCE RC1 (JIS), ikarosu-rc1">RC1</button>`,
   and the agent-help text: RC1 row/col ids (`#key-R-C` with R 0-7, C 0-15), its layers, its custom codes (`0x7E00`
   ANSI mode once present).
5. Nothing else in the protocol path changes: VIA protocol 9, layer count 4, `12`/`05` with 28-byte chunks, the
   critical rule (`0x4000-0x5FFF`, `0x7000-0x7FFF`, `0x0066`, `0x00A5-0x00A7`) and the A S D F retry loop match
   [vial.md](vial.md) 6 exactly.
6. Connected to an RC1 running **stock A0.12**: WebHID offers nothing (A0.12 has no `0xFF60` interface). The status
   line after an empty dialog may say "an RC1 needs ikarosu-rc1 firmware" when `navigator.hid.getDevices()` shows a
   `0853:031A` device; optional.

### 3.3 `rc1-layout.json`

A byte-for-byte copy of the firmware's Vial definition JSON ([vial.md](vial.md) 8.1, indented form; the app reads
`layouts.keymap` and `customKeycodes`). Like ikarosu's `layout.json` = `recovery/keyboard/vial.json`, the copy is
regenerated whenever the firmware's definition changes; a test in the ikarosu-rc1 repository (or a check in the app's
README) compares the two.

The app's KLE reader already handles everything the RC1 layout uses: `x` gaps, `w`, the JIS Enter's `h`/`x2`/`w2`/`h2`.
Extent: 15 × 6 units.

### 3.4 Legends and colours

`RC1_CAPS` (by `"row,col"`, printed legends):

| rc | cap | rc | cap | rc | cap | rc | cap |
|---|---|---|---|---|---|---|---|
| 6,13 | Esc | 6,15 | F1 | 7,0 | F2 | 7,1 | F3 |
| 7,2 | F4 | 7,3 | F5 | 7,4 | F6 | 7,5 | F7 |
| 7,6 | F8 | 7,7 | F9 | 7,8 | F10 | 7,9 | F11 |
| 7,10 | F12 | 4,11 | Del | 0,0 | 半角/全角 | 0,1-0,10 | 1 … 0 |
| 0,11 | - | 0,12 | ^ | 0,13 | ¥ | 0,14 | BS |
| 0,15 | Tab | 1,0-1,9 | Q … P | 1,10 | @ | 1,11 | [ |
| 2,10 | Enter | 1,13 | Caps | 1,14-2,6 | A … L | 2,7 | ; |
| 2,8 | : | 2,9 | ] | 2,11 | Shift (left) | 2,13-3,6 | Z … / |
| 3,7 | ろ | 3,8 | Shift (right) | 5,2 | ↑ | 3,9 | Ctrl (left) |
| 4,5 | Fn | 4,3 | Win | 3,11 | Alt | 4,0 | 無変換 |
| 3,12 | Space | 4,1 | 変換 | 4,2 | かな | 3,15 | Ctrl (right) |
| 4,14 | ← | 5,3 | ↓ | 5,8 | → | | |

(The ranges run through consecutive key indices: `row × 16 + col`, so 1,14-2,6 is A S D F G H J K L at key
indices 30-38, and 2,13-3,6 is Z X C V B N M , . / at 45-54.)

`RC1_GRAY` (darker caps in the drawing): Esc, Del, BS, Tab, Caps, Enter, both Shifts, both Ctrls, Fn, Win, Alt,
無変換, 変換, かな, the arrows, and 半角/全角. The real RC1 colours vary by model (black, Super White, ivory; F5-F8
differ on some) and are cosmetic; this choice follows the app's HHKB convention (modifiers gray).

### 3.5 Layer names and what they mean on the RC1

- 0 Base: A0.12's base keymap.
- 1 Fn: A0.12's Fn functions that v1 keeps ([keys.md](keys.md) 5); the rest transparent or "None".
- 2 Layer 2: empty (transparent); reserved for Bluetooth later.
- 3 ANSI: the ANSI compatibility layer ([ansi.md](ansi.md)).

## 4. Detection

- By VID/PID `0853:031A` together with the `0xFF60`/`0x61` collection (WebHID filter). The PID alone is not enough:
  a stock RC1 has the same IDs and no Vial interface, which the usage filter excludes.
- A US RC1 (`0853:031B`) is not supported (no firmware for it).

## 5. Test vectors

1. With no keyboard: the RC1 button draws the RC1 (82 keys, 15 × 6 units, JIS Enter) from `rc1-layout.json`.
2. Connect an RC1 running feature 2: status "Connected: REALFORCE C1H, 4 layers."; layer 0 shows 半角/全角 at the
   top-left of the number row, ¥ and ろ as JIS keys; layer 1 shows Mute/Vol− /Vol+ on F6-F8, Home/PgUp/PgDn/End on the
   arrows.
3. Stage ¥ → W, send: written without A S D F if Vial is unlocked; read back as W.
4. Stage Fn → A: the app asks for A S D F; holding it on the RC1 completes the write.
5. Hybrid and Studio behave exactly as before (their `cols` 15).

## 6. Open questions

| Question | Confidence |
|---|---|
| Bottom-row order and widths (Ctrl, Fn, Win, Alt) in the drawing. | guess (reviews) |
| Whether to add a "Stock (Topre)" preset (A0.12's Fn layer including the Bluetooth positions) once Bluetooth exists. | decision pending |
| Whether `ikarosu remap` (the CLI) should learn the RC1 as well. | decision pending |
| Implemented in ikarosu `5175e2f` (2026-12-20) with these deviations, where the firmware wins over this draft: (1) no A S D F anywhere for the RC1 (sections 1, 3.2 item 5, test vector 4 assume the gate): Vial is always unlocked ([vial.md](vial.md) 6), so the app's RC1 entry has `gate: false` (no `FE 05/06/07` unlock flow, no critical-change dialog, a "No unlock gate" lease line); (2) a "Reset keymap to defaults" button (RC1 only, new field `resetCommand: 0x0A`) sends the firmware's dynamic keymap reset `0A` ([vial.md](vial.md) 4, not VIA's `06`) and reads the keymap back; (3) custom keycodes show the definition's `name` ("ANSI mode", "USB", new field `customLongNames`), not `shortName`; (4) the optional stock-firmware hint (3.2 item 6) is not implemented. Update this spec to match, or change the app. | decision pending |
