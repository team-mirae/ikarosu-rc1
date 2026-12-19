# Spec: ANSI compatibility mode on the JIS RC1 (feature 4)

Status: draft, 2026-12-20. Ported from ikarosu's ANSI mode (its `docs/ansi-mode.md`, archived `spec/keys.md` 9 and
clean `firmware/keys/ansi.c`, user-tested on the HHKB 2026-11-28) to the RC1's key indices. A0.12 has nothing like
it. Related: [keys.md](keys.md) (layers, modified keys, custom keycodes), [vial.md](vial.md) 8.3 (`0x7E00`),
`indicators.md` (indicator).

## 1. Purpose

For a host set to the **US (ANSI) layout** (a borrowed PC, a game, a remote desktop, a KVM'd machine): every key
types what its **JIS keycap** says. Not needed on a JIS host or on macOS with the keyboard type set to JIS.

## 2. Behaviour

- **Enter**: Fn + Shift (right). The key on layer 1 at index 56 is custom keycode `0x7E00` ANSI mode. Pressing it
  while the mode is on does nothing (ikarosu's deliberate difference from its reference).
- **On** = layer 3 held (one held reference, [keys.md](keys.md) 6). Layer 3 gives the unshifted JIS labels as US
  keycodes; with **left** Shift held, the keys whose shifted JIS label differs from the US one are translated by
  physical position (section 4).
- **Leave**: pressing any key whose layer-0 code is an exit key: Esc (`29`), 半角/全角 (`35`), かな (`88`), 変換 (`8A`),
  無変換 (`8B`), LANG1 (`90`), LANG2 (`91`), Shift right (`E5`), or Fn (MO(1)). The key then acts as usual (so
  Fn + Shift right re-enters at once: Fn leaves the mode, then Shift right on layer 1 enters it). The decision uses
  the code the keymap resolves at press, as ikarosu.
- **Not persisted**: off at every start.
- **Indicator**: the status LED blinks while the mode is on (ikarosu: 1 s on, 1 s off on its orange LED). Colour per
  `indicators.md`; proposed green. Entering while the LED shows something more important (a Vial unlock request) defers to
  that.
- Ctrl, Alt, GUI + letter: unchanged (layer 3 is transparent for them), so shortcuts keep working.

## 3. Layer 3 (unshifted labels)

Default layer 3, as 16-bit Vial keycodes; every other position transparent (`0001`):

| Key index | Key (JIS cap) | Layer 0 sends | US host types | Layer 3 | US host then types |
|---|---|---|---|---|---|
| 12 | ^ | `2E` (=) | = | `0223` LSFT(6) | ^ |
| 13 | ¥ | `89` (Int3) | nothing | `0031` (\) | \ |
| 26 | @ | `2F` ([) | [ | `021F` LSFT(2) | @ |
| 27 | [ | `30` (]) | ] | `002F` ([) | [ |
| 40 | : | `34` (') | ' | `0233` LSFT(;) | : |
| 41 | ] | `32` (Non-US #) | \ (most hosts) | `0030` (]) | ] |
| 55 | ろ | `87` (Int1) | nothing | `0031` (\) | \ |

Unchanged keys (same label on both layouts, unshifted): letters, digits, `-` (11), `;` (39), `,` `.` `/` (52-54),
Space, Enter, Tab, BS, Esc, F-keys, arrows, Del. 半角/全角 (0) is an exit key (it leaves the mode and sends `35`,
which a US host types as `` ` ``). Same values as ikarosu's layer 3, at the RC1's indices (ikarosu's ろ is index 53;
the RC1's is 55).

## 4. Left Shift translations

While ANSI mode is on and **left Shift (index 43)** is physically held, these keys are translated instead of looked
up. "Lift" = Shift is released for the key (the US key for that symbol is unshifted) and pressed again after it if
left Shift is still held.

| Key index | JIS shifted label | Sends | Shift |
|---|---|---|---|
| 2 | " | `34` (') | kept → " |
| 6 | & | `24` (7) | kept → & |
| 7 | ' | `34` (') | **lifted** → ' |
| 8 | ( | `26` (9) | kept → ( |
| 9 | ) | `27` (0) | kept → ) |
| 10 | (none) | nothing | — |
| 11 | = | `2E` (=) | **lifted** → = |
| 12 | ~ | `35` (grave) | kept → ~ |
| 13 | \| | `31` (\) | kept → \| |
| 26 | `` ` `` | `35` (grave) | **lifted** → `` ` `` |
| 27 | { | `2F` ([) | kept → { |
| 39 | + | `2E` (=) | kept → + |
| 40 | * | `25` (8) | kept → * |
| 41 | } | `30` (]) | kept → } |
| 55 | _ | `2D` (-) | kept → _ |

Rules (as ikarosu `ansi.c`):

- The translation is decided at press; the release undoes exactly what the press did, even if left Shift was
  released in between.
- A key pressed outside the translation (mode off, or left Shift not held at press) is released normally.
- A key pressed when left Shift is down but the mode is off is not translated.
- Shifted keys sent through translation use the real modifier state: "kept" means the host still sees left Shift;
  "lifted" sends a report with Shift cleared, the key, and on release the key up and Shift down again (if still
  held).
- **Right Shift** is an exit key, so it never translates: Shift + symbol must use left Shift.
- Every key edge re-evaluates whether layer 3 is still on (it may have been changed by a TG/MO key set in Vial).

## 5. Limits (known, as ikarosu)

- Rolling from a "lifted" key to a "kept" one (for example ' then " quickly) may send the second one unshifted if
  the first is still held: one Shift for two keys.
- Keys set in Vial to `LSFT(kc)` on layer 3 behave as modified keys ([keys.md](keys.md) 7.2); the translation table
  is fixed in firmware and keyed by position, not editable in Vial.
- The mode is meaningful only with a US-layout host; on a JIS host it produces wrong symbols (by design).

## 6. Test vectors (host set to US layout)

1. Fn + Shift right: LED starts blinking.
2. Type `^ ¥ @ [ : ] ろ` unshifted: `^ \ @ [ : ] \`.
3. With left Shift held, the keys 2 6 7 8 9 - ^ ¥ @ [ ; : ] ろ type (one per key, in order):

   ```
   " & ' ( ) = ~ | ` { + * } _
   ```

   and Shift + 0 types nothing.
4. Shift right + 2: Shift right leaves the mode (the LED stops blinking), then the host gets Shift + 2, which a US
   host types as `@`.
5. Esc leaves the mode (and sends Esc). 半角/全角 leaves it (and sends `` ` ``).
6. Ctrl + C, Cmd + V (on a Mac with US layout) work unchanged in the mode.
7. Replug: mode off.

## 7. Open questions

| Question | Confidence |
|---|---|
| LED colour/pattern for the mode on a single multi-colour LED (`indicators.md`). | decision pending |
| Fn + Shift right as the entry key: A0.12 has plain Shift there; no conflict known. | decision carried over from ikarosu |
| Whether the mode should be remembered across replug (a setting in the reserved part of the Vial slot, [vial.md](vial.md) 7.2). ikarosu does not. | decision pending (user) |
