# Matrix map (C1HJ, JIS)

Every key of the REALFORCE RC1 JIS (`C1HJ`): A0.12's key number, its cell in the scan matrix, its physical
position, and what it sends on the base layer and the Fn layer with A0.12's default keymap. Confidence labels are
as defined in [ec-scan.md](ec-scan.md).

Sources: the cell table and the four default keymaps of A0.12 (**emulated**: read from the running image and from
its ROM blocks 64–79), the key legends and the official Fn table (`openhhkb/analysis/realforce-rc1-jis/specs-and-reviews-notes.md`),
reviews for the physical order, and the three read-only dumps of our unit (**hardware**).

## Conventions

- **Key #**: A0.12's key number, 1–128. Everything else in the vendor protocol is indexed by **slot** = key # − 1:
  keymap entries, per-key APC bytes (calibration.md), and the C3 live block number.
- **Sense channel**: multiplexer A or B and its address 0–7 (ec-scan.md). **Drive line**: D0–D5 and its GPIOA pin.
- **Physical**: row R0 (function row) to R5 (bottom row), position counted from the left starting at 1. Enter
  spans R2 and R3 and is listed once, in R2.
- **Base layer / Fn layer**: the 16-bit code stored in the keymap. Codes below 0x0100 are HID Keyboard/Keypad page
  usages; 0xC0xx is a Consumer page usage xx; 0x10xx is a Topre function (table below); 0x0000 means no action.
  In the Fn layer, keys that should keep working while Fn is held (the modifiers) carry their own usage; every other
  key that has no Fn function is 0x0000.
- The legend column uses the JIS keycap legends. A HID usage is what a JIS-configured host turns into that legend.

## Physical layout (82 keys)

```
R0  Esc  F1  F2  F3  F4  F5  F6  F7  F8  F9  F10 F11 F12 [LED] Del
R1  半全  1   2   3   4   5   6   7   8   9   0   -   ^   ¥   BS
R2  Tab   Q   W   E   R   T   Y   U   I   O   P   @   [   Enter
R3  Caps   A   S   D   F   G   H   J   K   L   ;   :   ]  (Enter)
R4  LShift  Z   X   C   V   B   N   M   ,   .   /   ろ  ↑  RShift
R5  LCtrl Fn Win Alt 無変換  Space  変換 かな RCtrl  ←  ↓  →
```

Row lengths 14, 15, 14, 13, 14, 12 = 82. The order within each row is the order of the sense channels' physical
columns (ec-scan.md) and agrees with the reviews: Fn at the bottom left where the Windows key usually is (yoripo, PC
Watch), no right Alt and no Application key (PC Watch, Mynavi), and the key left of Right Shift is ↑ (analog-san:
"右Shiftの左隣にあるキーは上矢印"). Note: `specs-and-reviews-notes.md` says the key *right* of ↑ is ろ; the review it
cites says ↑ is left of Right Shift, which with the matrix puts ろ left of ↑. Treat that note as a misreading.

Physical sizes (1u, 1.25u, …) are not in the image and are not needed by the firmware.

## Key table

| Key # | Slot / C3 block | Physical (row.pos) | Legend | Sense channel | Drive line | Base layer | Fn layer |
|---:|---:|---|---|---|---|---|---|
| 110 | 109 | R0.1 | Esc | A5 | D0 (PA1) | `0029` Escape | `10A1` Topre: PAIR ESC |
| 112 | 111 | R0.2 | F1 | A7 | D0 (PA1) | `003A` F1 | `1014` Topre: MAP1 |
| 113 | 112 | R0.3 | F2 | A6 | D0 (PA1) | `003B` F2 | `1015` Topre: MAP2 |
| 114 | 113 | R0.4 | F3 | A2 | D0 (PA1) | `003C` F3 | `1016` Topre: MAP3 |
| 115 | 114 | R0.5 | F4 | A3 | D0 (PA1) | `003D` F4 | `1017` Topre: MAP4 |
| 116 | 115 | R0.6 | F5 | A0 | D0 (PA1) | `003E` F5 | — |
| 117 | 116 | R0.7 | F6 | B7 | D0 (PA1) | `003F` F6 | `C0E2` Consumer Mute |
| 118 | 117 | R0.8 | F7 | B5 | D0 (PA1) | `0040` F7 | `C0EA` Consumer Volume Down |
| 119 | 118 | R0.9 | F8 | B6 | D0 (PA1) | `0041` F8 | `C0E9` Consumer Volume Up |
| 120 | 119 | R0.10 | F9 | B4 | D0 (PA1) | `0042` F9 | `10A2` Topre: PAIR CHK (?) |
| 121 | 120 | R0.11 | F10 | B2 | D0 (PA1) | `0043` F10 | `10B3` Topre: BATT CHK |
| 122 | 121 | R0.12 | F11 | B3 | D0 (PA1) | `0044` F11 | `10B0` Topre: ECO |
| 123 | 122 | R0.13 | F12 | B1 | D0 (PA1) | `0045` F12 | `1001` Topre: SAVE (?) |
| 76 | 75 | R0.14 | Delete | B0 | D0 (PA1) | `004C` Delete | `1099` Topre: PAIR DEL |
| 1 | 0 | R1.1 | 半角/全角 | A5 | D1 (PA3) | `0035` Grave (半角/全角) | — |
| 2 | 1 | R1.2 | 1 | A7 | D1 (PA3) | `001E` 1 | `1080` Topre: Bluetooth slot 1 (SL1) |
| 3 | 2 | R1.3 | 2 | A6 | D1 (PA3) | `001F` 2 | `1081` Topre: Bluetooth slot 2 (SL2) |
| 4 | 3 | R1.4 | 3 | A2 | D1 (PA3) | `0020` 3 | `1082` Topre: Bluetooth slot 3 (SL3) |
| 5 | 4 | R1.5 | 4 | A3 | D1 (PA3) | `0021` 4 | `1083` Topre: Bluetooth slot 4 (SL4) |
| 6 | 5 | R1.6 | 5 | A0 | D1 (PA3) | `0022` 5 | `1084` Topre: switch to USB |
| 7 | 6 | R1.7 | 6 | B7 | D1 (PA3) | `0023` 6 | — |
| 8 | 7 | R1.8 | 7 | B5 | D1 (PA3) | `0024` 7 | — |
| 9 | 8 | R1.9 | 8 | B6 | D1 (PA3) | `0025` 8 | — |
| 10 | 9 | R1.10 | 9 | B4 | D1 (PA3) | `0026` 9 | — |
| 11 | 10 | R1.11 | 0 | B2 | D1 (PA3) | `0027` 0 | — |
| 12 | 11 | R1.12 | - | B3 | D1 (PA3) | `002D` Minus (-) | `0046` PrintScreen |
| 13 | 12 | R1.13 | ^ | B1 | D1 (PA3) | `002E` Equal (^) | `0047` ScrollLock |
| 14 | 13 | R1.14 | ¥ | B0 | D1 (PA3) | `0089` International3 (¥) | `0048` Pause |
| 15 | 14 | R1.15 | Backspace | B0 | D2 (PA4) | `002A` Backspace | `0049` Insert |
| 16 | 15 | R2.1 | Tab | A5 | D2 (PA4) | `002B` Tab | — |
| 17 | 16 | R2.2 | Q | A7 | D2 (PA4) | `0014` Q | `1023` Topre: APC1 |
| 18 | 17 | R2.3 | W | A6 | D2 (PA4) | `001A` W | `1024` Topre: APC2 |
| 19 | 18 | R2.4 | E | A2 | D2 (PA4) | `0008` E | `1025` Topre: APC3 |
| 20 | 19 | R2.5 | R | A3 | D2 (PA4) | `0015` R | `1026` Topre: APC4 |
| 21 | 20 | R2.6 | T | A0 | D2 (PA4) | `0017` T | — |
| 22 | 21 | R2.7 | Y | B7 | D2 (PA4) | `001C` Y | — |
| 23 | 22 | R2.8 | U | B5 | D2 (PA4) | `0018` U | — |
| 24 | 23 | R2.9 | I | B6 | D2 (PA4) | `000C` I | — |
| 25 | 24 | R2.10 | O | B4 | D2 (PA4) | `0012` O | — |
| 26 | 25 | R2.11 | P | B2 | D2 (PA4) | `0013` P | `10A0` Topre: PAIR RUN |
| 27 | 26 | R2.12 | @ | B3 | D2 (PA4) | `002F` [ (@) | — |
| 28 | 27 | R2.13 | [ | B1 | D2 (PA4) | `0030` ] ([) | — |
| 43 | 42 | R2.14 | Enter | B0 | D3 (PA5) | `0028` Enter | — |
| 30 | 29 | R3.1 | Caps Lock (英数) | A5 | D3 (PA5) | `0039` Caps Lock | — |
| 31 | 30 | R3.2 | A | A7 | D3 (PA5) | `0004` A | — |
| 32 | 31 | R3.3 | S | A6 | D3 (PA5) | `0016` S | — |
| 33 | 32 | R3.4 | D | A2 | D3 (PA5) | `0007` D | — |
| 34 | 33 | R3.5 | F | A3 | D3 (PA5) | `0009` F | — |
| 35 | 34 | R3.6 | G | A0 | D3 (PA5) | `000A` G | — |
| 36 | 35 | R3.7 | H | B7 | D3 (PA5) | `000B` H | — |
| 37 | 36 | R3.8 | J | B5 | D3 (PA5) | `000D` J | — |
| 38 | 37 | R3.9 | K | B6 | D3 (PA5) | `000E` K | — |
| 39 | 38 | R3.10 | L | B4 | D3 (PA5) | `000F` L | — |
| 40 | 39 | R3.11 | ; | B2 | D3 (PA5) | `0033` ; (;) | — |
| 41 | 40 | R3.12 | : | B3 | D3 (PA5) | `0034` ' (:) | — |
| 42 | 41 | R3.13 | ] | B1 | D3 (PA5) | `0032` Non-US # (]) | — |
| 44 | 43 | R4.1 | Left Shift | A5 | D4 (PA6) | `00E1` LeftShift | `00E1` LeftShift |
| 46 | 45 | R4.2 | Z | A7 | D4 (PA6) | `001D` Z | — |
| 47 | 46 | R4.3 | X | A6 | D4 (PA6) | `001B` X | — |
| 48 | 47 | R4.4 | C | A2 | D4 (PA6) | `0006` C | — |
| 49 | 48 | R4.5 | V | A3 | D4 (PA6) | `0019` V | — |
| 50 | 49 | R4.6 | B | A0 | D4 (PA6) | `0005` B | — |
| 51 | 50 | R4.7 | N | B7 | D4 (PA6) | `0011` N | — |
| 52 | 51 | R4.8 | M | B5 | D4 (PA6) | `0010` M | — |
| 53 | 52 | R4.9 | , | B6 | D4 (PA6) | `0036` Comma (,) | — |
| 54 | 53 | R4.10 | . | B4 | D4 (PA6) | `0037` Period (.) | — |
| 55 | 54 | R4.11 | / | B2 | D4 (PA6) | `0038` Slash (/) | — |
| 56 | 55 | R4.12 | ろ (\) | B3 | D4 (PA6) | `0087` International1 (ろ) | — |
| 83 | 82 | R4.13 | ↑ | B1 | D4 (PA6) | `0052` UpArrow | `004B` PageUp |
| 57 | 56 | R4.14 | Right Shift | B0 | D5 (PA7) | `00E5` RightShift | `00E5` RightShift |
| 58 | 57 | R5.1 | Left Ctrl | A5 | D5 (PA7) | `00E0` LeftCtrl | `00E0` LeftCtrl |
| 70 | 69 | R5.2 | Fn | A7 | D5 (PA7) | `1000` Fn | — |
| 68 | 67 | R5.3 | Windows | A6 | D5 (PA7) | `00E3` LeftGUI | `00E3` LeftGUI |
| 60 | 59 | R5.4 | Alt | A2 | D5 (PA7) | `00E2` LeftAlt | `00E2` LeftAlt |
| 65 | 64 | R5.5 | 無変換 | A0 | D5 (PA7) | `008B` International5 (無変換) | — |
| 61 | 60 | R5.6 | Space | B7 | D5 (PA7) | `002C` Space | — |
| 66 | 65 | R5.7 | 変換 | B5 | D5 (PA7) | `008A` International4 (変換) | — |
| 67 | 66 | R5.8 | かな | B6 | D5 (PA7) | `0088` International2 (かな) | — |
| 64 | 63 | R5.9 | Right Ctrl | B4 | D5 (PA7) | `00E4` RightCtrl | `0065` Application |
| 79 | 78 | R5.10 | ← | B2 | D5 (PA7) | `0050` LeftArrow | `004A` Home |
| 84 | 83 | R5.11 | ↓ | B3 | D5 (PA7) | `0051` DownArrow | `004E` PageDown |
| 89 | 88 | R5.12 | → | B1 | D5 (PA7) | `004F` RightArrow | `004D` End |

## Unused key numbers

These 46 key numbers have no cell on the C1HJ and are 0x0000 in both default layers:
29, 45, 59, 62, 63, 69, 71–75, 77, 78, 80–82, 85–88, 90–109, 111, 124–128 (slots 28, 44, 58, 61, 62, 68, 70–74,
76, 77, 79–81, 84–87, 89–108, 110, 123–127). The numbering is shared with other REALFORCE models; the gaps are
keys the RC1 does not have (for example Right Alt, Application, the navigation cluster and the keypad).

## Topre function codes in the default Fn layer

| Code | Key | Function (official Fn table) | Confidence |
|---|---|---|---|
| 0x1000 | Fn (base layer) | Fn: selects the Fn layer while held | emulated |
| 0x1001 | Fn+F12 | SAVE (store settings so they survive power-off) | guess: the only manual function left for F12 |
| 0x1014–0x1017 | Fn+F1…F4 | MAP1–MAP4: switch active keymap | emulated + manual/reviews |
| 0x1023–0x1026 | Fn+Q, W, E, R | APC1–APC4: switch active APC map (calibration.md) | emulated (pressing them changes the active APC map) |
| 0x1080–0x1083 | Fn+1…4 | PAIR SL1–SL4: connect to (or, in pairing mode, pair) Bluetooth slot 1–4 | manual/reviews |
| 0x1084 | Fn+5 | USB: switch to the USB connection | manual/reviews |
| 0x1099 | Fn+Delete | PAIR DEL: in pairing mode, delete all pairings | manual/reviews |
| 0x10A0 | Fn+P | PAIR RUN: start pairing mode | manual/reviews |
| 0x10A1 | Fn+Esc | PAIR ESC: cancel pairing mode | manual/reviews |
| 0x10A2 | Fn+F9 | PAIR CHK: show the current slot on the LED | guess: the only pairing function left |
| 0x10B0 | Fn+F11 | ECO: cycle eco mode Lv1…Lv4, off | reviews (analog-san only) |
| 0x10B3 | Fn+F10 | BATT CHK: show battery level on the LED | reviews (analog-san only) |
| 0xC0E2, 0xC0EA, 0xC0E9 | Fn+F6, F7, F8 | Consumer Mute, Volume Decrement, Volume Increment | emulated + manual |

Other default Fn-layer entries are plain HID usages: Fn+- PrintScreen, Fn+^ ScrollLock, Fn+¥ Pause,
Fn+Backspace Insert, Fn+← Home, Fn+→ End, Fn+↑ PageUp, Fn+↓ PageDown, Fn+Right Ctrl Application. Fn+F5 is
0x0000. The simple-mode toggle (Fn+S+M held) is not in the keymap; it is handled outside it (another spec).

## Keymaps and cross-checks

- A0.12 ships four keymaps (MAP1–MAP4: ROM blocks 64–79, 80–95, 146–161, 162–177; each is 8 blocks of base layer
  then 8 blocks of Fn layer, 16 big-endian codes per block in slot order). All four are identical by default
  (**emulated**).
- Our unit (all three dumps, **hardware**) matches these defaults in every slot of MAP1 except the user's own
  remaps, which are the same in all three dumps:
  base layer: Caps → LeftCtrl, Left Ctrl → Fn, Alt → LeftGUI, Right Ctrl → Fn, 無変換 → LANG2 (0x91, 英数),
  変換 → LANG1 (0x90, かな), Windows → LeftAlt, Fn → Caps Lock;
  Fn layer: Fn+0 → 0x1084 (USB), Fn+¥ → Consumer Play/Pause (0xC0CD), Fn+Tab → Caps Lock, Fn+A/S/D/F → Volume
  Decrement, Volume Increment, Mute, Consumer 0xC0B8, Fn+Alt and Fn+Windows swapped like the base layer,
  Fn+Fn → Caps Lock.
  None of these is a default; our firmware must ship the defaults in the table above.
- The official Fn table (`specs-and-reviews-notes.md`) agrees with every Fn-layer function it names: PAIR RUN = P,
  SL1–4 = 1–4, USB = 5, PAIR DEL = Delete, MAP1–4 = F1–F4, APC1–4 = Q/W/E/R, BATT CHK = F10, ECO = F11, Mute and
  volume on F6–F8.
- 82 populated cells (cell table) = 82 keys with live readings in each dump (C3) = 82 non-zero base-layer codes.

## Open questions

1. Fn+F12 = SAVE (0x1001) and Fn+F9 = PAIR CHK (0x10A2) are assigned by elimination. *guess* Pressing them on the
   real keyboard with the LED in view would settle it.
2. Whether 0x0000 in the Fn layer means "nothing" or "fall through to the base layer". The defaults copy the
   modifiers into the Fn layer, which suggests "nothing", but this was not exercised. *static*
3. Exact positions inside R4/R5 are inferred from the matrix order plus one review sentence; a top-down photo of
   a JIS RC1 would confirm them. *emulated + reviews*
