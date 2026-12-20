# Spec: ANSI compatibility mode on the JIS RC1 (feature 4, firmware 0.4.0)

Status: complete for 0.4.0, 2026-12-20. Ported from ikarosu's ANSI mode (its `docs/ansi-mode.md` and clean
`firmware/keys/ansi.c`, user-tested on the HHKB 2026-11-28) to the RC1's key indices and to the user's keymap
([keys.md](keys.md) 4.0). A0.12 has nothing like it. Where this spec differs from ikarosu on purpose, it says
**Deliberate difference** and why.

Related: [keys.md](keys.md) (layers, press-time resolution, modified keys 7.2, report state), [vial.md](vial.md)
(7.2 the stored keymap and its revision byte, 8.3 custom keycode `0x7E00`), [indicators.md](indicators.md) (the
LED), [nkro.md](nkro.md) and [usb.md](usb.md) (report formats).

Confidence marks: **[I]** as ikarosu (behaviour the user has typed on), **[D]** decided here by the spec writer
(reasoning given; the user may overrule it, section 10), **[G]** a guess.

## 1. Purpose

For a host set to the **US (ANSI) layout**, such as a borrowed PC, a BIOS, a game, a remote desktop or a KVM'd
machine: every key types what its **JIS keycap** says. It is not needed, and types wrong symbols, on a JIS host or
on macOS when the RC1's keyboard type is JIS (macOS keeps a keyboard type per keyboard and treats a JIS board's
codes as JIS under every input source). [I]

## 2. Summary

| Item | Behaviour |
|---|---|
| Enter | Any key whose code is `0x7E00` (Vial "ANSI"). Default: **Fn + right Shift**, i.e. layer 1, key index 56. With right Ctrl as a second Fn, right Ctrl + right Shift also enters. Pressing it while the mode is on does nothing. |
| While on | Layer 3 is active (the stored, Vial-editable layer 3 gives the unshifted labels, section 4). With left Shift held and no Ctrl/Alt/GUI, 15 keys are translated by a fixed table (section 5). |
| Leave | Pressing a key whose press-resolved code is an exit code (section 6): Esc, 半角/全角, 英数, かな, PC かな, 変換, 無変換, right Shift, Fn (either Fn key). The key then acts as usual. |
| Not persisted | Off at every MCU start (power-on, replug, any reset). Survives USB suspend/resume and bus resets. |
| LED | Cyan, 1 s on / 1 s off, for as long as the mode is on (section 8). |

## 3. State

- **M**, the mode flag: RAM only, `false` at every start (power-on, replug, Vial `0B`, the updater hand-off, any
  MCU reset). Not cleared by USB suspend, resume, bus reset, SET_CONFIGURATION or SET_PROTOCOL: those do not
  change the host's layout setting, and the key engine's state survives them too. [I]
- **Layer 3 is active while M is set**, in addition to whatever layers the keymap's own layer keys hold or latch.
  Lookup is from the highest active layer down ([keys.md](keys.md) 6), so layer 3 wins over layers 0-2.
- **Deliberate difference [D]:** in ikarosu the mode *is* "layer 3 active", so an `MO(3)`/`TG(3)` key set in Vial
  also switched on the translation and the LED, and an exit key then dropped a hold that `MO(3)` owned. Here M is
  its own flag. A layer key the user sets to layer 3 gives layer 3's mapping only: no translation (section 5), no
  exit keys, no LED, and exit keys never touch the layer key's own hold. The default keymap has no such key, so
  default behaviour is the same as ikarosu's.
- Per held key, the engine already remembers its press-resolved code ([keys.md](keys.md) 6). ANSI mode adds, per
  held key, a **translation record**: none, *kept*, *lifted* or *empty* (section 5).
- **Left Shift held** means: at least one held key's press-resolved code is exactly `00E1` (Left Shift). On the
  default keymap that is key index 43. **Deliberate difference [D]:** ikarosu tests physical key index 42 (its
  HHKB's left Shift) instead. Following the resolved code keeps the stored keymap authoritative (a user who moves
  Left Shift in Vial moves the translating Shift with it) and guarantees that a "lifted" Shift is always a Shift the
  host can actually see.

## 4. Layer 3: unshifted labels (stored, Vial-editable)

**Decision [D]: the stored layer 3 drives the unshifted half.** Layer 3 is an ordinary Vial layer (layer index 3,
"ANSI" in the remap app). Its default content is below; the user may change any entry in Vial, and the mode uses
whatever is stored. `0A` (Vial "Reset keymap") restores this default. Reasons: the unshifted half is exactly what a
keymap expresses (one code per key, `LSFT(kc)` where US needs Shift), it was editable in ikarosu [I], and Vial must
show what the keyboard does.

Default layer 3, 16-bit Vial keycodes: `0001` (transparent) for every key except these seven:

| Key index | Vial row,col | Keycap | Layer 0 sends | US host types without the mode | Layer 3 default | US host types in the mode |
|---|---|---|---|---|---|---|
| 12 | 0,12 | ^ | `002E` (=) | = | `0223` LSFT(6) | ^ |
| 13 | 0,13 | ¥ | `0089` (International3) | nothing | `0031` (\\) | \\ |
| 26 | 1,10 | @ | `002F` ([) | [ | `021F` LSFT(2) | @ |
| 27 | 1,11 | [ | `0030` (]) | ] | `002F` ([) | [ |
| 40 | 2,8 | : | `0034` (') | ' | `0233` LSFT(;) | : |
| 41 | 2,9 | ] | `0032` (Non-US #) | \\ on most hosts | `0030` (]) | ] |
| 55 | 3,7 | ろ | `0087` (International1) | nothing | `0031` (\\) | \\ |

The other 75 keys, all `0001` on layer 3, so they fall through to layer 0 (keys.md 4.0):

| Keys (index) | Alone in the mode, sends | US host types |
|---|---|---|
| digits 1-0 (1-10) | `001E`-`0027` | 1 … 0 |
| - ; , . / (11, 39, 52, 53, 54) | `002D` `0033` `0036` `0037` `0038` | - ; , . / |
| letters (16-25, 30-38, 45-51) | `0004`-`001D` | letters |
| BS 14, Tab 15, Enter 42, Space 60, Del 75, ← 78, ↑ 82, ↓ 83, → 88, F1-F12 111-122, Caps Lock 69 | as layer 0 | the same keys |
| Ctrl 29, left Shift 43, Windows 59, Alt 67 | `00E0` `00E1` `00E3` `00E2` | modifiers (left Shift is the translating Shift, section 5) |
| 半角/全角 0, Esc 109, 英数 64, かな 65, PC かな 66, right Shift 56, Fn 57, right Ctrl 63 | exit keys (section 6): `0035` `0029` `0091` `0090` `0088` `00E5` MO(1) MO(1) | the mode ends, then `` ` ``, Esc, 英数, かな, PC かな, Shift, Fn layer |

¥ and ろ both send a backslash: US has no ¥. Positions with no key (keys.md 2) are `0000` in every layer and are not
stored ([vial.md](vial.md) 7.2).

`LSFT(kc)` entries are modified keys and follow [keys.md](keys.md) 7.2 in full: Shift in a report of its own
before the key, the key released before the Shift, the next key's press ending them, and a gap report when their
usage is already down. Those rules matter here (an `@` then `a` roll must type `@a`, a `2` then `@` roll must type
`2@`); they apply to every `LSFT(kc)` in any layer, with or without the mode.

## 5. Left Shift: the translation table (fixed, by physical position)

**Decision [D]: the shifted half is a fixed table in firmware**, keyed by physical key index, as ikarosu [I]. A
JIS keycap's shifted label is a property of the keycap, not of a keymap, and a Vial layer cannot say "while left
Shift is held, send this with Shift removed". A fifth Vial layer for it would change Vial's layer count (`11` →
5), the store's format and the remap app's layers for 15 entries (section 10, question 3).

To keep the stored keymap authoritative anyway, a key is translated only while it still sends its default code:
**Deliberate difference [D]** from ikarosu, which translated by position whatever the keymap said. If the user
remaps one of these keys (on layer 0, 2 or 3), its translation stops and it acts as its new code with Shift.

### 5.1 When a press is translated

A key press is translated when **all** of these hold at the press:

1. M is set;
2. left Shift is held (section 3);
3. no Ctrl, Alt or GUI is in the keyboard state (modifier bits for `E0`, `E2`, `E3`, `E4`, `E6`, `E7`, from real
   keys or modified keys); **deliberate difference [D]**: ikarosu translated under Ctrl too, so Ctrl+Shift+0 sent
   nothing and Ctrl+Shift+- sent Ctrl+=. With a shortcut modifier the key now goes out as its own code with Shift,
   which is what a US keyboard's key in that position would send;
4. the key index is in the table below and its press-resolved code equals the table's "Resolves to" code.

Otherwise the press is not translated, and the key acts on its resolved code as usual, with the real Shift.

### 5.2 The table

"Kept": the key is sent with left Shift still visible. "Lifted": left Shift is removed from the host's view for as
long as the key is down (the US key for that symbol is unshifted). "Empty": the JIS key has no shifted label; the
press and release do nothing at all.

| Key index | Keycap (JIS shifted) | Resolves to (default) | Sends | Shift | US host types |
|---|---|---|---|---|---|
| 2 | 2 (") | `001F` | `34` (') | kept | " |
| 6 | 6 (&) | `0023` | `24` (7) | kept | & |
| 7 | 7 (') | `0024` | `34` (') | **lifted** | ' |
| 8 | 8 (() | `0025` | `26` (9) | kept | ( |
| 9 | 9 ()) | `0026` | `27` (0) | kept | ) |
| 10 | 0 (none) | `0027` | nothing | empty | nothing |
| 11 | - (=) | `002D` | `2E` (=) | **lifted** | = |
| 12 | ^ (~) | `0223` (layer 3) | `35` (grave) | kept | ~ |
| 13 | ¥ (\|) | `0031` (layer 3) | `31` (\\) | kept | \| |
| 26 | @ (`` ` ``) | `021F` (layer 3) | `35` (grave) | **lifted** | `` ` `` |
| 27 | [ ({) | `002F` (layer 3) | `2F` ([) | kept | { |
| 39 | ; (+) | `0033` | `2E` (=) | kept | + |
| 40 | : (*) | `0233` (layer 3) | `25` (8) | kept | * |
| 41 | ] (}) | `0030` (layer 3) | `30` (]) | kept | } |
| 55 | ろ (_) | `0031` (layer 3) | `2D` (-) | kept | _ |

Every other key needs no translation with left Shift on a US host, or is a modifier or exit key:

| Keys (index) | With left Shift in the mode | US host types |
|---|---|---|
| 1 3 4 5 (1, 3-5) | their digit with Shift | ! # $ % |
| , . / (52-54) | `36` `37` `38` with Shift | < > ? |
| letters (16-25, 30-38, 45-51) | letter with Shift | capitals |
| BS, Tab, Enter, Space, Del, arrows, F1-F12, Caps Lock (14, 15, 42, 60, 75, 78, 82, 83, 88, 111-122, 69) | the key with Shift | as on any keyboard |
| Left Shift (43) | the translating Shift itself | — |
| Ctrl (29), Alt (67), Windows (59) | the modifier (and they stop translation while held, 5.1) | — |
| 半角/全角 0, Esc 109, 英数 64, かな 65, PC かな 66, right Shift 56, Fn 57, right Ctrl 63 | exit keys (section 6): the mode ends, then the key acts with Shift | e.g. 半角/全角 → Shift+grave → ~ |

### 5.3 What a translated key does

The visible left-Shift bit is derived, not counted [D]:

> left Shift is visible = (left Shift is held **and** no *lifted* key is live) **or** a live modified key's mask
> contains Left Shift.

A *lifted* key is live from its press until its release or until it is ended (below).

- **Press, kept**: (1) end live modified keys and live lifted keys (below); (2) if the usage is already down (held
  by another key), one gap report: the current state without that usage; (3) the usage down, one report. Record
  *kept*.
- **Press, lifted**: (1) end live modified keys and live lifted keys; (2) the key becomes a live lifted key: one
  report with left Shift cleared (it was visible, since left Shift is held and step 1 ended any other lifted
  key); (3) the gap report if the usage is already down; (4) the usage down, one report. Record *lifted*.
- **Press, empty**: nothing: no report, nothing ended. Record *empty*.
- **Release** undoes exactly what the press recorded, whatever happened since (the mode left, Shift released,
  Ctrl pressed): *kept* → the usage reference dropped (a report if it was the last); *lifted* and still live → the
  usage reference dropped (a report if it was the last), then the key stops being live, and if left Shift becomes
  visible, one more report; *lifted* but already ended → nothing; *empty* → nothing.
- **Ending** a live lifted key does what its release would, at that moment; its real release later does nothing.
  The press of any key that sends a usage (a plain usage `0004`-`00A4`, a modified key, a kept or lifted
  translation) ends every live lifted key and every live modified key first. A modifier key (`E0`-`E7`), a layer
  key, `0x7E00`, a consumer key or an empty translation ends nothing.

**Deliberate difference [D]: ending lifted keys.** ikarosu lifts by decrementing the Shift reference count and
re-adding it on release. Reading `ansi.c` shows two faults that this spec removes: rolling from a lifted key to any
other key typed the second key unshifted ("one Shift for two keys", its documented limit), and the sequence "left
Shift down, 7 down, left Shift up, left Shift down, 7 up, left Shift up" left Shift stuck on at the host. The
derived bit cannot stick, and ending a lifted key on the next press is the rule ikarosu 1.1.2 already applies to
modified keys (an `@` then `a` roll typed `@A` and failed a password).

Consequences: at most one lifted key and at most one modified key are live at a time. Auto-repeat of a lifted or
modified key stops when another key is pressed, as with any keyboard.

## 6. Leaving: exit codes

Exit is decided at a key's press, on its **press-resolved code** (resolved with layer 3 active, so a user's
layer-3 or layer-0 remap is followed) [I]. If M is set and the code is one of these, M is cleared, then the key acts
as usual on the same resolved code:

| Code | Name | Key on the default keymap (keys.md 4.0) |
|---|---|---|
| `0029` | Escape | Esc (109) |
| `0035` | Grave (JIS 半角/全角) | 半角/全角 (0) |
| `0091` | LANG2 (Mac 英数) | 英数, left of Space (64) |
| `0090` | LANG1 (Mac かな) | かな, right of Space (65) |
| `0088` | International2 (PC かな / カタカナひらがな) | Kana (66) |
| `008A` | International4 (変換) | none by default (the user can map it) |
| `008B` | International5 (無変換) | none by default |
| `00E5` | Right Shift | right Shift (56) on layer 0 |
| `5221` | MO(1) | Fn (57) and right Ctrl (63), both MO(1) |

- Only these exact codes. Not exit keys: Ctrl, Alt, GUI and left Shift (Ctrl+key is daily use on Windows and Linux)
  [I]; other layer keys (`MO(2)`, `MO(3)`, `TG(n)` ...); `LSFT(kc)` and other modified keys; consumer keys.
- The exit key is not itself translated (exit is checked before 5.1).
- Keys already held when the mode ends keep their press-time codes and translation records; their releases
  undo what their presses did (section 5.3, [keys.md](keys.md) 6).
- **Right Shift** therefore never translates: Shift + symbol in the mode uses left Shift. **Both Shifts**: with
  left Shift held, pressing right Shift leaves the mode; from then on both Shifts are ordinary Shifts on the JIS
  codes (Shift + 7 then types & on a US host).
- **Fn while in the mode**: pressing either Fn key leaves the mode, then layer 1 works as usual (Fn + ← = Home).
  The Fn layer is therefore never used together with an active mode, with one exception: the Fn key that was used
  to enter is still held right after entry. Until it is released, layers 1 and 3 are both active and layer 3 wins
  where it is not transparent (Fn + ¥ then types \\, not Play/Pause; Fn + ← is still Home).
- **Re-entering**: with the default chord, pressing Fn while the mode is on leaves it, and right Shift on layer 1
  enters it again, so Fn + right Shift in the mode ends with the mode on (the LED's blink restarts). [I]

## 7. Processing order

For every key edge, in the key engine ([keys.md](keys.md)), after the scanner and before reports:

**Press** of key index k:

1. Resolve k's code from the active layers (layer 3 is active while M is set) and remember it (keys.md 6).
2. If the code is `7E00`: if M is clear, set M (LED, section 8). Nothing else, no report. Stop.
3. If M is set and the code is an exit code (section 6): clear M (LED off). Go to step 5.
4. If the press is translated (5.1): act as 5.3, record it. Stop.
5. Act on the code as usual (keys.md 7, with 7.2 for modified keys and the ending rule of 5.3 for usages).

**Release** of key index k: if k has a translation record, undo it (5.3) and clear the record; otherwise act on
its remembered code's release (`7E00` releases do nothing).

### 7.1 Reports

- Every state change is one queued report snapshot ([usb.md](usb.md) 8.1), in the order given in 5.3 and
  [keys.md](keys.md) 7.2. Entering and leaving the mode produce no report of their own.
- **NKRO (report protocol)** and **boot (6KRO)** carry the same state: the NKRO bitmap ([nkro.md](nkro.md) 4), or
  modifier byte + six slots in press order with oldest-evicted ([nkro.md](nkro.md) 4.1). A gap report removes the
  usage from the slots (later slots move up); the following report puts it back in its original slot, because the
  usage never left the key state. The mode works the same in both protocols, and a protocol change does not touch
  M.
- Consumer keys (Play/Pause, volume) are not affected by the mode.

## 8. Indicator

**Decision [D]: cyan (0,255,255), 1 s on / 1 s off, the whole time M is set.**

- Pattern: the pattern layer of [indicators.md](indicators.md) 4, *groups* N = 1, P = 2000 ms, G = 0 (on 1000 ms,
  off 1000 ms, period 2000 ms), starting "on" when M is set. ikarosu's timing [I].
- Why a blink at all, given the 0.3.1 decision "no running heartbeat": that rule forbids blinking while the
  keyboard *simply runs*. ANSI mode is a non-default state that changes what keys type (on a JIS host it types the
  wrong symbols), so it is reported like other states (waiting for the host), and the LED goes dark again the moment
  the mode ends.
- Why cyan: every other colour already means something the user will see on this board. Green is USB (waiting for
  the host, connected, slot check), so a green blink would read as a USB state. Orange is charging, a solid base
  under the pattern once Bluetooth/battery exist; ikarosu's orange blink would merge with it. Blue is Bluetooth; red
  and yellow are battery and power-off warnings; white is "saved"; purple is APC; magenta is an unidentified Topre
  vendor command. A0.12 uses cyan only for its keymap number (Fn + F1-F4, MAP1-4), which ikarosu-rc1 never
  implements because Vial's layers replace Topre's maps ([keys.md](keys.md) 5). So cyan is free for good, and ANSI
  mode is itself a keymap state.
- Priority: the ANSI blink is the lowest pattern. Any event pattern (waiting for USB, the updater hand-off, later
  Bluetooth pairing/connecting) replaces it; when that pattern ends and M is still set, the ANSI blink is set again
  from its start. Flash-layer events (later: slot check, battery check) show over it and the engine restarts the
  pattern after them (indicators.md 4).
- M cleared: the ANSI pattern is cleared; with no other layer active the LED is fully off (PC8 low).
- USB suspend: the LED shows nothing while the bus is suspended; on resume the blink restarts from its start if M
  is still set.

## 9. Storage, Vial and the keymap reset

- Entry key: the default keymap puts `0x7E00` at **layer 1, key index 56** (Vial row 3, column 8), in place of
  0.3.x's `0001`. The user may move it, remove it or add more in Vial; the mode can only be entered through a key
  that resolves to `0x7E00` (no fixed chord). If it is removed everywhere, the mode cannot be entered; nothing else
  breaks (nothing fails closed).
- Vial shows `0x7E00` as "ANSI" from the definition's `customKeycodes[0]` ([vial.md](vial.md) 8.1, 8.3).
- **Vial edits** to layer 3 or to any key take effect from the next press of that key (press-time resolution);
  keys already held are unaffected. A Vial write never changes M.
- **`0A` (Reset keymap)** restores every layer to the defaults, including layer 3 (section 4) and layer 1 index 56
  (`7E00`), and schedules a save as any change ([vial.md](vial.md) 7.5). M is unchanged; held keys keep their
  press-time codes.
- **Keymaps saved by 0.3.x** have layer 3 all `0001` and layer 1 index 56 `0001` (the user saved a rebind with
  0.3.0, [hardware log](../hardware-log.md) 2026-12-20). Without help, 0.4.0 would load that slot and have no ANSI
  layer and no entry key. 0.4.0 therefore upgrades such a slot in RAM at load, using the slot's revision byte
  ([vial.md](vial.md) 7.2, 7.3): a slot with revision `FF` gets the default layer 3 if its layer 3 is entirely
  `0001`, and `7E00` at layer 1 index 56 if that entry is `0001` and no entry of any layer is `7E00`. Nothing is
  written to flash at load; the next save stores revision `01`. [D]
- The mode is not stored (off at every start). The reserved area of the slot stays free for it if the user wants it
  remembered later (section 10, question 1).

## 10. Open questions

| # | Question | Confidence |
|---|---|---|
| 1 | Remember the mode across replug (a byte in the slot's reserved area, [vial.md](vial.md) 7.2)? ikarosu does not. **Not remembered** (user, 2026-12-20): off at every start. | decided |
| 2 | Cyan as the mode's colour (section 8) instead of ikarosu's orange. | [D]; user to confirm on the real LED |
| 3 | A fifth Vial layer (layer 4, "ANSI Shift") to make the shifted half editable: plain kc = lifted, `LSFT(kc)` = kept, transparent = no translation. Needs Vial layer count 5, store format `RV02` (164 more bytes fit in the reserved 204) and the remap app. Not for 0.4.0. | idea, not decided |
| 4 | No translation while Ctrl/Alt/GUI is held (5.1 item 3): not user-tested on any board. If a symbol-defined shortcut (e.g. Ctrl + Shift + " in some app) is missed, revert to ikarosu's "translate under any modifier". | [D] |
| 5 | Ending lifted keys on the next press (5.3): not user-tested; the same rule for modified keys is (ikarosu 1.1.2). | [D], low risk |
| 6 | 半角/全角 as an exit key on a US host means `` ` `` is only typed by leaving the mode (or by left Shift + @). Kept from ikarosu; the user confirmed 半角/全角 stays an exit key (2026-12-20). | decided |
| 7 | bada-tide (feature 6): ikarosu refuses and ends leases while the mode is on. Decide in that feature's spec. | later |
| 8 | Right Shift held when the mode is entered (possible only if the user moves `7E00` off index 56): a lifted key then clears only left Shift and the host still sees right Shift. Accepted. | [D] |

## 11. Test vectors

### 11.1 Notation

- Edges: `+k` press of key index k, `-k` release. Indices: 43 left Shift, 56 right Shift, 57 Fn, 63 right Ctrl
  (Fn), 29 Ctrl (left of A), 109 Esc, 0 半角/全角, 64 英数, 65 かな, 66 PC かな, 30 A, 47 C, 78 ←; symbol keys as
  in sections 4 and 5. Default keymap (keys.md 4.0, plus section 9) unless a vector says otherwise.
- Reports, in order, as `[MM: u1 u2 …]` = the boot report `MM 00 u1 u2 … 00` (8 bytes, unused slots `00`).
  The NKRO report for the same state is `01 00` + the 29-byte bitmap of [nkro.md](nkro.md) 4 (usage U at byte
  2 + U/8, bit U mod 8; modifiers in byte 30). `[00:]` is the empty state. "—" = no report.
- "Mode on/off" is M. A host set to US layout types the characters given; the reports are host-independent.
- Full bytes for one vector (11.2 V5), both formats:
  - `[02:]` = boot `02 00 00 00 00 00 00 00`; NKRO `01 00` + 28 × `00` + `02`
  - `[00:]` = boot `00 00 00 00 00 00 00 00`; NKRO `01 00` + 29 × `00`
  - `[00: 34]` = boot `00 00 34 00 00 00 00 00`; NKRO `01 00` + 6 × `00` + `10` + 22 × `00`

### 11.2 Key engine (host-checkable with the host key-engine tests, and on a US host)

| # | Start | Edges | Reports, in order | Then |
|---|---|---|---|---|
| V1 | off | `+57 +56 -56 -57` | — | on, LED blinking cyan |
| V2 | off | `+63 +56 -56 -63` (right Ctrl as Fn) | — | on |
| V3 | on | `+12 -12` (^) | `[02:]` `[02: 23]` `[02:]` `[00:]` | on; types ^ |
| V4 | on | `+13 -13` `+55 -55` `+27 -27` `+41 -41` (¥ ろ [ ]) | `[00: 31]` `[00:]` `[00: 31]` `[00:]` `[00: 2F]` `[00:]` `[00: 30]` `[00:]` | types \ \ [ ] |
| V5 | on | `+43 +7 -7 -43` (left Shift + 7, lifted) | `[02:]` `[00:]` `[00: 34]` `[00:]` `[02:]` `[00:]` | types ' |
| V6 | on | `+43 +2 -2 -43` (kept) | `[02:]` `[02: 34]` `[02:]` `[00:]` | types " |
| V7 | on | `+43 +10 -10 -43` (Shift + 0, empty) | `[02:]` `[00:]` | types nothing |
| V8 | on | `+43`, then each of 2 6 7 8 9 - ^ ¥ @ [ ; : ] ろ pressed and released in turn, `-43` | per key: kept → `[02: u]` `[02:]`; lifted → `[00:]` `[00: u]` `[00:]` `[02:]`; u from the table in 5.2 | types the 14 characters `" & ' ( ) = ~`, `\|`, `` ` ``, `{ + * } _` |
| V9 | on | `+43 +7 +2 -7 -2 -43` (roll lifted → kept) | `[02:]` `[00:]` `[00: 34]` `[00:]` `[02:]` `[02: 34]` `[02:]` `[00:]` | types '" (ikarosu typed '' here) |
| V10 | on | `+43 +7 +30 -7 -30 -43` (roll lifted → A) | `[02:]` `[00:]` `[00: 34]` `[00:]` `[02:]` `[02: 04]` `[02:]` `[00:]` | types 'A |
| V11 | on | `+26 +30 -26 -30` (roll @ → a) | `[02:]` `[02: 1F]` `[02:]` `[00:]` `[00: 04]` `[00:]` | types @a |
| V12 | on | `+2 +26 -26 -2` (roll 2 → @, gap) | `[00: 1F]` `[02: 1F]` `[02:]` `[02: 1F]` `[00: 1F]` `[00:]` | types 2@ |
| V13 | on | `+43 +2 +7 -7 -2 -43` (kept 2 held, then lifted 7: same usage) | `[02:]` `[02: 34]` `[00: 34]` `[00:]` `[00: 34]` `[02: 34]` `[02:]` `[00:]` | types "' |
| V14 | on | `+43 +7 -43 +43 -7 -43` (the sequence that left Shift stuck in ikarosu) | `[02:]` `[00:]` `[00: 34]` (`-43` and the second `+43`: no report, Shift stays hidden while 7 is live) `[00:]` `[02:]` `[00:]` | ends `[00:]`, nothing stuck |
| V15 | on | `+29 +43 +10 -10 -43 -29` (Ctrl + Shift + 0) | `[01:]` `[03:]` `[03: 27]` `[03:]` `[01:]` `[00:]` | not translated (5.1 item 3) |
| V16 | on | `+29 +47 -47 -29` (Ctrl + C) | `[01:]` `[01: 06]` `[01:]` `[00:]` | on; copy works |
| V17 | off | `+43 +57 +56 -56 -57 +2 -2 -43` (left Shift held across entry) | `[02:]` — — — — `[02: 34]` `[02:]` `[00:]` | on; types " |
| V18 | on | `+43 +109 -109 +2 -2 -43` (left Shift held across exit) | `[02:]` `[02: 29]` `[02:]` `[02: 1F]` `[02:]` `[00:]` | off at `+109`; US host: Shift+Esc, then @ |
| V19 | on | `+56 +2 -2 -56` (right Shift) | `[20:]` `[20: 1F]` `[20:]` `[00:]` | off at `+56`; types @ |
| V20 | on | `+43 +56 +7 -7 -56 -43` (both Shifts) | `[02:]` `[22:]` `[22: 24]` `[22:]` `[02:]` `[00:]` | off at `+56`; types & |
| V21 | on | `+109 -109` / `+0 -0` / `+64 -64` / `+65 -65` / `+66 -66` | `[00: 29]` `[00:]` / `[00: 35]` `[00:]` / `[00: 91]` `[00:]` / `[00: 90]` `[00:]` / `[00: 88]` `[00:]` | each leaves the mode (re-enter between them) |
| V22 | on | `+57 +78 -78 -57` (Fn + ←) | — `[00: 4A]` `[00:]` — | off at `+57`; Home |
| V23 | on | `+57 +56 -56 -57` (Fn + right Shift again) | — | off at `+57`, on at `+56`; LED blink restarts |
| V24 | on (Fn 57 still held from entry) | `+13 -13 +78 -78 -57` | `[00: 31]` `[00:]` `[00: 4A]` `[00:]` | on; layer 3 wins over layer 1 at ¥, layer 1 gives Home at ← |
| V25 | off | `+12 +57 +56 -12 -56 -57` (^ held while the mode turns on) | `[00: 2E]` `[00:]` | on; ^ released as pressed (`2E`) |
| V26 | on | `+26 +57 -26 -57` (@ held while the mode turns off; Fn ends nothing) | `[02:]` `[02: 1F]` `[02:]` `[00:]` | off at `+57` |
| V27 | on | `+43 +7 +109 -109 -7 -43` (lifted key held when Esc leaves the mode) | `[02:]` `[00:]` `[00: 34]`, then at `+109`: `[00:]` `[02:]` `[02: 29]`; `[02:]` at `-109`; nothing at `-7`; `[00:]` at `-43` | off at `+109`; Esc's press ends 7 first (5.3) |
| V28 | on, boot protocol | V12's edges | boot reports exactly as V12 | same in 6KRO |
| V29 | on | `+30 +31 +32 +33 +34 +35 +2 +26` (A S D F G H held, then 2, then @) | at `+2`: `[00: 16 07 09 0A 0B 1F]` (A evicted from the boot slots); at `+26`: `[02: 16 07 09 0A 0B 1F]` `[02: 16 07 09 0A 0B]` `[02: 16 07 09 0A 0B 1F]` | the NKRO reports keep `04` (A) throughout |

### 11.3 Vial and storage (requests as in [vial.md](vial.md) 10)

| # | Request / situation | Expected |
|---|---|---|
| V30 | `04 01 03 08` (layer 1, index 56) on defaults | `04 01 03 08 7E 00` |
| V31 | `04 03 00 0C` / `04 03 00 0D` / `04 03 01 0A` / `04 03 03 07` / `04 03 00 01` | `… 02 23` / `… 00 31` / `… 02 1F` / `… 00 31` / `… 00 01` |
| V32 | `05 03 00 0D 00 89` (layer 3 ¥ → ¥), then in the mode `+13 -13` and `+43 +13 -13 -43` | `[00: 89]` `[00:]`; then `[02:]` `[02: 89]` `[02:]` `[00:]` (no translation: resolves to `0089`, not `0031`) |
| V33 | `05 01 03 08 00 01` (remove the entry key), then `+57 +56 -56 -57` | the mode stays off; 56 falls through to layer 0 Right Shift: `[20:]` `[00:]` |
| V34 | `0A` while the mode is on | mode still on; V30 and V31 read the defaults again |
| V35 | `05 00 04 03 52 23` (Alt key 67 → MO(3)), hold 67, `+12 -12`, `+43 +7 -7 -43` | `^` via LSFT(6) as V3; left Shift + 7 not translated (`[02: 24]`): MO(3) is layer 3 without the mode; LED stays dark |
| V36 | Load a slot with revision byte `FF`, layer 3 all `0001`, layer 1 index 56 `0001` (a 0.3.x save) | V30 and V31 read the defaults; flash unchanged; after the next edit the saved slot has `01` at offset `0x330` |
| V37 | Load a slot with revision `FF` and layer 3 index 20 = `0005` | layer 3 left as stored (not all transparent); layer 1 index 56 becomes `7E00` |
| V38 | Load a slot with revision `01` and layer 1 index 56 `0001` | left as stored: no entry key (the user removed it on purpose) |

### 11.4 Lifecycle and LED

| # | Situation | Expected |
|---|---|---|
| V39 | Enter at t = 0 (1 ms LED tick) | cyan (0,255,255) t = 1-999, off t = 1000-2000, on from t = 2001 (indicators.md 7, groups) |
| V40 | Leave | LED fully off at once |
| V41 | Replug or Vial `0B` | mode off |
| V42 | Host suspends with the mode on, then resumes | LED dark while suspended; after resume the blink restarts and V3 still types ^ |
| V43 | Bus reset (host reboot without power loss) with the mode on | mode still on |
| V44 | Mode on, interface 0 switched to boot protocol and back | mode still on; V5 gives the same reports on each interface |
