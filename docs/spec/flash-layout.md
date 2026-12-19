# Flash layout

Behaviour spec for how the RC1's 256 KB of internal flash (STM32L433RC, 0x08000000-0x0803FFFF, 128 pages of 2 KB)
is divided between Topre's updater, the application and the settings area. It also gives the on-flash formats our
application must read or write. Confidence labels are as in [platform.md](platform.md) (hardware / emulated /
static / guess).

## Map

| Range | Size | Owner | Content | Our application |
|---|---|---|---|---|
| 0x08000000-0x0800FFFF | 64 KB (pages 0-31) | Topre updater | The code that runs after every reset, decides between the application and update mode, and receives E1-E3 ([updater-handoff.md](updater-handoff.md)). Not in any `.rfb`; we have never seen its code | **Never erase or program.** Reading is allowed (A0.12 reads it to compute a CRC, below) |
| 0x08010000-0x0802FFFF | 128 KB (pages 32-95) | Application | A0.12, or our image. The `.rfb` carries exactly this region (0x20000 bytes, FF-padded) | Our code and constants. Never written at run time (below) |
| 0x08030000-0x0803FFFF | 64 KB (pages 96-127) | Settings (A0.12's formats) | Identity page, boot record, a small journal, a spare page, two 28 KB settings banks | Read the identity page, the banks and both journals (for `02` and `C1`); append to the boot record for E0; may use the spare page; preserve everything else |

Confidence: the 64 KB updater / 128 KB application split is **hardware** (the `.rfb` application is 0x20000 bytes
linked at 0x08010000, and the updater survived the same-version re-flash) and **static**. The settings sub-layout is
**emulated** (A0.12 formatting a blank settings area, and saving) and **static** (the page addresses are literals in
A0.12).

## Application region

- Base 0x08010000 (the vector table, [platform.md](platform.md)). End 0x0802FFFF. **Hard size limit 0x20000 bytes
  (131,072).** A0.12 uses 0x184F0 bytes of it (static: last non-FF byte at offset 0x184EF); the rest is FF.
- The `.rfb` inner CRC covers all 0x20000 bytes, padding included ([updater-handoff.md](updater-handoff.md)). The
  updater erases and rewrites the whole region on every install (guess; it receives all 0x20000 bytes).
- **Do not store run-time data in the application region.** We do not know whether the updater re-checks the
  application CRC at every boot. If it does, a run-time write there would make it refuse to start us (and stay in
  update mode, which is recoverable only with a host tool). The `.rfb`'s FF padding must stay FF in flash.
- Linker constraints for our image: everything (vectors, code, rodata, the initial values of .data) inside
  0x08010000-0x0802FFFF; RAM 0x20000000-0x2000FFFF.

## Settings area

| Page | Address | A0.12 use | Written by A0.12 when | Must we preserve it? |
|---|---|---|---|---|
| 96 | 0x08030000 | **Identity page** (160 bytes used: model, unit number, calibration parameters; rest of page FF) | On a settings save (`C0 01`) only when its RAM copy of bytes 0-159 differs from the page (emulated): erase, then bytes 0-159 | **Yes, absolutely. Read-only for us.** It holds factory data we cannot regenerate |
| 97 | 0x08030800 | **Boot record** journal | E0; a write of ROM block 191 | Yes. We only ever append records in the same format |
| 98 | 0x08031000 | Small journal (5 data bytes; ROM block 190) | Format; about 5 s after start-up when byte 0 is above 4; settings save; E0 | Yes (do not touch) |
| 99 | 0x08031800 | **Unused**: no reference in A0.12, never read or written in emulation | never | Free for our own settings (with a caveat, below) |
| 100-113 | 0x08032000-0x08038FFF | Settings **bank A** (0x7000 bytes) | Settings save, alternating with bank B | Preserve (strongly recommended) |
| 114-127 | 0x08039000-0x0803FFFF | Settings **bank B** (0x7000 bytes) | Settings save, alternating with bank A | Preserve (strongly recommended) |

### Identity page (0x08030000)

At start-up A0.12 copies the page into RAM and from then on serves the copy; it never re-reads the page while it
runs (static, emulated). Only bytes 0-159 are used:

| Bytes | Content | Served as | Our unit (hardware) |
|---|---|---|---|
| 0-7 | **Model name** | `02` bytes 0-7; ROM block 0 bytes 0-7 | `C1HJ53`, then 0x13 0x03 |
| 8-31 | Factory data | ROM block 0 bytes 8-31 | all 0x00 |
| 32-63 | Factory data | ROM block 1 | `C1HJ53`, then 26 bytes 0x00 |
| 64-95 | Factory data | **ROM block 3** | all 0xFF |
| 96-127 | Factory data, including the **unit number** | **ROM block 2** | `C1HJ53 A ` (9 bytes), then the unit number printed on the label as ASCII digits, then 0x00 padding |
| 128 | Calibration parameters valid flag | ROM block 55 byte 0 | 0x01 |
| 129 | Unused | not served | unknown |
| 130-131 | P1, little-endian 16-bit | ROM block 55 byte 1 (**low byte only**) | 30 (block 55 shows only the low byte) |
| 132-143 | P2-P7, six little-endian 16-bit values | ROM block 55 bytes 2-13, as stored | 20, 20, 500, 1500, 1400, 1700 |
| 144-159 | Unused | not served | unknown |

Bytes 64-95 and 96-127 are **swapped** between the page and the ROM block numbers: block 2 is bytes 96-127, block 3 is
bytes 64-95 (emulated with a position-coded page, static). On our unit that puts the unit number in block 2, which is
where our CLI's `list` looks for it ([hardware log](../hardware-log.md), 2026-12-20). The P1-P7 meanings are in
[calibration.md](calibration.md).

**Model validity rule** (static, emulated): the model is valid when bytes 0-2 are `C1H` (0x43 0x31 0x48). If not,
A0.12 replaces bytes 0-7 of its RAM copy with `C1HJ0000` and keeps bytes 8-159 from the page. Bytes 3-7 are not
checked: `C1HQ1234` would be kept as is (static). Byte 3 also selects the built-in layout tables (static): `J` (0x4A)
the JIS ones, `K` (0x4B) the US ones, anything else (and the `C1HJ0000` fallback) the JIS ones.

Privacy: treat bytes 8-159 as private. Never log them, commit them or send them anywhere except as the `C1` replies
above. Write the unit number in no file, test or log; mask its digits in examples.

Byte 7 matters to REALFORCE CONNECT: if its bit 7 is set, CONNECT refuses the device as a "setting limit device"
([vendor-protocol.md](vendor-protocol.md)).

A0.12 also rewrites this page: on a settings save it compares its RAM copy of bytes 0-159 with the page, and only
if they differ erases the page and programs bytes 0-159 (bytes 160-2047 become FF). Seen in emulation: a
blank page (the first save writes `C1HJ0000` and 152 FF bytes there), and `C2` writes to blocks 0-3 or 55, which A0.12
accepts into its RAM copy (all but block 0 bytes 0-7) and so would persist over factory data. A power cut in that
window would destroy the page.

**Our application** reads bytes 0-159 (at boot or at each request: we never write the page, so both give the same
answers), applies the validity rule above, and serves `02`, blocks 0-3 and 55 from it. It never erases or programs
this page, and refuses `C2` to these blocks ([vendor-protocol.md](vendor-protocol.md)).

### Journal format (pages 97 and 98)

Both journals use the same format (static, emulated):

- The page is 64 **slots** of 32 bytes.
- A slot is **valid** when byte 30 is 0x03 **and** byte 31 equals the bitwise NOT of the 8-bit sum of bytes 0-30
  (sum modulo 256, then inverted).
- The **current record** is the valid slot with the highest address. Readers scan from slot 63 down to slot 0 and
  stop at the first valid one. If none is valid, the record is "absent": A0.12 then reads the boot record's fields
  as 0 and the small journal's bytes as 0xFF.
- A0.12's **append**: find the current record. If there is one and it is not slot 63, write the new record into the
  next slot. Otherwise (no valid slot, or slot 63 was the last) erase the page and write slot 0. The new record is
  32 bytes programmed as four double words, with byte 30 = 0x03 and byte 31 = the checksum.
- A0.12 does not check that the target slot is erased. A torn write (power lost mid-program) can leave an ECC
  double error; A0.12's NMI/HardFault handler zeros that double word and resets ([platform.md](platform.md)), which
  makes the slot invalid.

Our append must stay readable by A0.12 and the updater, and should be safer than A0.12's:

1. Read the current record (or 32 zero bytes if absent).
2. Build the new record from it, change only the fields you mean to change, set byte 30 = 0x03, compute byte 31.
3. Pick the next slot after the current one. If there is none, or the target slot is not all FF, erase the page and
   use slot 0.
4. Program the four double words in address order. Read back and compare.
5. Do this with interrupts that could touch flash masked, and keep the IWDG fed across the erase.

### Boot record (page 97, 0x08030800)

| Byte(s) | Field | Values |
|---|---|---|
| 0-1 | Application CRC, little-endian | The CRC-16/MCRF4XX of the installed application region (the `.rfb` inner CRC). Hardware: 0xE7DA on our unit with A0.12, matching `C1HJ_verA012.rfb`. A0.12 never computes this field; it copies it. **Inference: the updater writes it after an install** |
| 2 | Update flag | **0** = start the application. **1** = update requested: written by E0 ([updater-handoff.md](updater-handoff.md)). **2** = seen by A0.12 at boot, which rewrites the record with flag 0 and runs a one-time post-update routine (static). Guess: the updater writes 2 after a successful install |
| 3-29 | Unknown | 0 in every record A0.12 writes (it copies the previous record, so whatever the updater stored survives) |
| 30 | Valid marker | 0x03 |
| 31 | Checksum | NOT(sum of bytes 0-30) & 0xFF |

A0.12 reads this record from flash (not from a RAM copy) for: the boot-time flag check, ROM block 191 at each
request (flag in byte 0, CRC big-endian in bytes 2-3; zeros when absent; "ROM blocks" below), and E0. It writes it
for E0 (flag 1), the post-update flag 2 -> 0 transition, and a vendor write of ROM block 191.

The updater must read this record at every reset to choose between update mode and the application. **Inference
(hardware + static):** a record with flag 1 makes it stay in update mode; a valid installed application with flag 0
(or 2) makes it start the application. Whether it also compares bytes 0-1 against a fresh CRC of the application
region is unknown.

**Test vector (emulated):** with no boot record present, E0 on A0.12 appends this record to slot 0 (all other bytes
zero):

| Byte | 0 | 1 | 2 | 3-29 | 30 | 31 |
|---|---|---|---|---|---|---|
| Value | 0x00 | 0x00 | 0x01 | 0x00 | 0x03 | 0xFB |

With our unit's CRC in place (bytes 0-1 = DA E7) the same E0 record would be DA E7 01 00 ... 00 03 followed by
NOT((0xDA + 0xE7 + 0x01 + 0x03) & 0xFF) = NOT(0xC5) = **0x3A**.

### Small journal (page 98, 0x08031000)

Same journal format. A0.12 keeps 5 data bytes in bytes 0-4 (the rest zero) and serves them as ROM block 190 bytes
0-4, read from flash at each request (static). The content looks like a connection list, newest first, where 4 is
USB and 1-3 are Bluetooth slots (guess; our unit holds 04 00 FF 02 01).

A0.12 writes it (emulated, USB mode):

- At start-up, once the Bluetooth bring-up has given up (about 5 s after reset): if there is no valid record it
  appends 04 00 00 00 00; if byte 0 of the current record is above 4 it appends 04 followed by the old bytes 0-3.
  Otherwise (byte 0 is 0-4) it writes nothing. Seen: FF FF FF FF FF -> 04 FF FF FF FF; B2 F1 2D BB 37 ->
  04 B2 F1 2D BB; 04 00 FF 02 01, 01 04 02 03 00, 01 02 03 05 06, 03 04 04 04 04 and 00 00 00 00 00 unchanged.
- On E0 and on settings saves (static; content not studied).

Our application never writes this page. To answer block 190 as A0.12 does on the same flash, it applies the
start-up rule above **in RAM only** (see "ROM blocks", block 190). Bluetooth-mode behaviour is not studied.

### Settings banks (pages 100-127)

- Two banks of 0x7000 bytes (14 pages each): **A** at 0x08032000, **B** at 0x08039000.
- Bank byte 0x6FFD is a **sequence number**; bytes 0x6FFE-0x6FFF hold the **CRC-16/MCRF4XX of bytes
  0x0000-0x6FFD**, little-endian (emulated: a freshly formatted bank ends in seq 0, CRC 0xA26B). A bank is
  **valid** when the CRC matches. Nothing else is checked: there is no magic and no range check on the fields.
- A bank is a **raw image of A0.12's settings structure**: at start-up A0.12 copies the chosen bank (all 0x7000 bytes,
  sequence number and CRC included) into RAM, edits that copy (`C2`, Fn keys), and a save writes the copy back
  (static, and emulated: after start-up the RAM copy equals the chosen bank byte for byte). The `C1` blocks are not
  stored verbatim: each block is assembled from fields of the image, some byte-swapped or packed ("ROM blocks"
  below gives every byte).

**Which bank A0.12 loads** (static, emulated in every case below):

| Bank A | Bank B | A0.12 loads | A0.12 also writes |
|---|---|---|---|
| valid, seq a | valid, seq b | **B if b = a + 1**, computed without wrap (a = 255 never selects B); **otherwise A** | nothing |
| valid | invalid | A | copies A over B (erase 14 pages, program) |
| invalid | valid | B's content | copies B over A |
| invalid | invalid | its factory defaults | formats both banks with them |

Note the rule favours A: with a = 5, b = 9 A0.12 loads A; with a = 255, b = 0 it loads A. Saves alternate banks
and normally keep b = a + 1 or a = b + 1, so the rule picks the newer bank in practice, except right after a save
that wrapped B's number from 255 to 0 while A held 255 (A0.12 then loads the older A). We copy the rule exactly,
quirk included, so that both firmwares show the same settings.

- A save (`C0 01`) increments the sequence number of the RAM copy (8-bit, presumably wrapping 255 to 0), recomputes the CRC and writes it to the **other**
  bank (erase 14 pages, program). Emulated: the first save after a format went to bank B with seq 1.
- Losing both banks costs the user their Topre settings but does not brick A0.12.

**Our application** never writes the banks. At start-up it picks the bank with the table above, but performs none of
the writes: in the "one valid" rows it uses the valid bank, which is what A0.12 would load after its repair. With
both banks invalid it has no settings image; the `C1` blocks that come from the bank then read as zeros (our rule;
A0.12 would show its factory defaults, which we do not reproduce). Our application preserves both banks so that a
later re-install of A0.12 finds the user's settings (the same-version re-flash showed the updater does not touch
them: all 192 ROM blocks were identical afterwards).

#### Bank layout

Offsets are within the bank (add 0x08032000 or 0x08039000). Only the fields `C1` serves are listed; every other byte
is unknown to us and must be preserved. "Key k" is the key number 1-128 of [matrix-map.md](matrix-map.md); its record
starts at **R(k) = 0x2800 + 0x80 x (k - 1)**.

| Offset | Size | Field (meaning where another spec gives it) | ROM block |
|---|---|---|---|
| 0x0000 | 1 | unknown | 191 byte 4 |
| 0x0001 | 1 | active APC map 0-3 ([calibration.md](calibration.md)) | 48 byte 0 |
| 0x0002 | 1 | unknown | 49 byte 0 |
| 0x0003 | 1 | unknown | 7 byte 0 |
| 0x0005 | 1 | unknown | 53 byte 0 |
| 0x0020-0x00BF | 5 x 32 | five profile names, ASCII, 0-padded (factory `REALFORCE`) | 40-44 |
| 0x00C0, 0x00C1 | 1 each | unknown | 50 byte 0, 51 byte 0 |
| 0x00E0 | 1 | unknown | 52 byte 0 |
| 0x00E1-0x00E3 | 3 | unknown | 54 bytes 0-2 |
| 0x0100 + 8p, p = 0-15 | 8 | APC point p: +0 depth (LE16), +2 and +3 the two rapid-trigger sensitivities, +4 flag | 5, 6, 4 |
| 0x0180 + 8i, i = 0-15 | 2 | unknown | 45 bytes 2i, 2i+1 |
| 0x0200 | 1 | unknown | 191 byte 8 |
| 0x0800 + 0xC0 x n, n = 0-7 | 0xC0 | macro n: +0x00 name (16 bytes), +0x20 48 LE16 words | 8 + 4n to 11 + 4n |
| R(k) + 8e, e = 0-3 | 4 | APC map e+1 entry of key k: +0 point index, +1 and +2 flags, +3 unknown (50 in stock) | 56-63, 138-145, 46, 47, 136, 137, 48 |
| R(k) + 0x20, 0x22, 0x28, 0x2A, 0x30, 0x32, 0x38, 0x3A | 2 each | eight keymap words of key k (LE16), one per keymap layer | 64-95, 146-177 |
| 0x6FFD | 1 | sequence number | - |
| 0x6FFE-0x6FFF | 2 | CRC-16/MCRF4XX of 0x0000-0x6FFD, LE | - |

### Spare page (page 99, 0x08031800)

Neither referenced nor touched by A0.12 (static, emulated). It is the only page of the settings area that our
application may use for its own data without disturbing A0.12. Caveat: we have not seen the updater's code, so we
cannot rule out that it uses this page (guess: it does not; the updater has its own 64 KB). Recommended use: one
journal in the same 32-byte-slot format (marker 0x03 + checksum) so a reader can tell our records from blank or torn
slots, with our own magic and version in the data bytes.

If our settings outgrow 2 KB, the only other space is the two A0.12 banks, which means giving up preservation of
Topre's settings. That is a product decision, not something to do silently.

## ROM blocks (`C1`): where A0.12 gets each one

A0.12 answers `C1` block n (32 bytes) by **zeroing a 32-byte buffer** and then filling the bytes listed below; every
byte not listed is 0x00. Sources: **ID** = the identity page bytes 0-159 after the model validity rule (RAM copy taken
at start-up), **S** = the settings image (the bank chosen at start-up, as edited in RAM by `C2` and Fn keys; with no
edits, equal to the bank in flash), **BR** = the boot record's current slot in flash, **SJ** = the small journal's
current slot in flash, read at each request. Block numbers above 191 return 32 zero bytes. (Static: one routine per
block; emulated: every mapping below was checked byte by byte with position-coded and random contents, and a model
of this table matched A0.12 on all 192 blocks for every bank-selection case of "Settings banks".)

Notation: `S[x]` is bank byte x; "BE16 of x" means the two bytes `S[x+1], S[x]` (a little-endian field sent
big-endian); R(k) = 0x2800 + 0x80 x (k - 1) for key number k.

| Block | Bytes | Source | Kind |
|---|---|---|---|
| 0 | 0-31 | ID 0-31 (bytes 0-7: the model, or `C1HJ0000`) | factory, per unit |
| 1 | 0-31 | ID 32-63 | factory, per unit |
| 2 | 0-31 | **ID 96-127** (unit number) | factory, per unit |
| 3 | 0-31 | **ID 64-95** | factory, per unit |
| 4 | 2p, p = 0-15 | `S[0x104 + 8p]` (APC point flag); bytes 2p+1 are 0 | settings |
| 5 | 2p, 2p+1 | BE16 of 0x100 + 8p (APC point depth) | settings |
| 6 | 2p, 2p+1 | BE16 of 0x102 + 8p (`S[0x103 + 8p]`, then `S[0x102 + 8p]`) | settings |
| 7 | 0 | `S[0x003]` | settings |
| 8 + 4n, n = 0-7 | 0-15 | `S[0x800 + 0xC0n + i]`, i = 0-15 (macro name); bytes 16-31 are 0 | settings |
| 9 + 4n, 10 + 4n, 11 + 4n | 2j, 2j+1 | BE16 of 0x820 + 0xC0n + 2w, w = 16m + j for the m-th of the three blocks (m = 0, 1, 2), j = 0-15 | settings |
| 40 + i, i = 0-4 | 0-31 | `S[0x020 + 32i ...]` verbatim (profile name i) | settings |
| 45 | 2i, 2i+1 | `S[0x180 + 8i]`, `S[0x181 + 8i]`, i = 0-15 (not swapped) | settings |
| 46, 47, 136, 137 | 0-15 | APC map e = 0, 1, 2, 3 respectively. Byte i = the low 8 bits of the OR, over b = 0-7, of `S[R(8i+b+1) + 8e + 1]` shifted left by b (the whole byte is shifted, not only bit 0) | settings |
| 46, 47, 136, 137 | 16-31 | Byte 16+i, bit b = bit 0 of `S[R(8i+b+1) + 8e + 2]` | settings |
| 48 | 0 | `S[0x001]` (active APC map) | settings |
| 48 | 16-19 | `S[R(1) + 8e + 3]` for e = 0, 1, 2, 3 (key 1 only) | settings |
| 49 | 0 | `S[0x002]` | settings |
| 50, 51 | 0 | `S[0x0C0]`, `S[0x0C1]` | settings |
| 52 | 0 | `S[0x0E0]` | settings |
| 53 | 0 | `S[0x005]` | settings |
| 54 | 0-2 | `S[0x0E1]`, `S[0x0E2]`, `S[0x0E3]` | settings |
| 55 | 0 | ID 128 (calibration valid flag) | factory, per unit |
| 55 | 1 | ID 130 (low byte of P1) | factory, per unit |
| 55 | 2-13 | ID 132-143 verbatim (P2-P7, LE16) | factory, per unit |
| 56 + q, 60 + q, 138 + q, 142 + q, q = 0-3 | j = 0-31 | `S[R(32q+j+1) + 8e]` with e = 0, 1, 2, 3 respectively (point index of key 32q+j+1 in APC map e+1) | settings |
| 64 + q, 72 + q, 80 + q, 88 + q, 146 + q, 154 + q, 162 + q, 170 + q, q = 0-7 | 2j, 2j+1 | BE16 of R(16q+j+1) + f, j = 0-15, with f = 0x20, 0x22, 0x28, 0x2A, 0x30, 0x32, 0x38, 0x3A respectively | settings |
| 96-135, 178-189 | - | nothing: 32 zero bytes | - |
| 190 | 0-4 | SJ bytes 0-4; **0xFF each when there is no valid record** (A0.12 itself rewrites the record about 5 s after start-up, see "Small journal") | journal |
| 191 | 0 | BR byte 2 (update flag); 0 when absent | boot record |
| 191 | 2, 3 | BR byte 1, then BR byte 0 (the application CRC, big-endian); 0 when absent | boot record |
| 191 | 4 | `S[0x000]` | settings |
| 191 | 8 | `S[0x200]` | settings |

**What our application serves** (to answer as A0.12 does on the same flash):

- Blocks 0-3 and 55 from the identity page, read-only, exactly as above. These are the **per-unit factory blocks**;
  the identity page is their only source and nothing can regenerate them.
- Every "settings" byte from the bank chosen by the rule in "Settings banks", read from flash (we never edit it in
  RAM in v1), with the transforms above. If both banks are invalid, those bytes are 0 (our rule).
- Block 190 bytes 0-4: the start-up view A0.12 leaves in flash, computed in RAM without writing: no valid record ->
  04 00 00 00 00; byte 0 above 4 -> 04 followed by the stored bytes 0-3; otherwise the stored bytes 0-4. (A0.12
  shows the stored bytes for the first ~5 s after a reset; we show the view from the start. Hosts read this block
  later than that.)
- Block 191 bytes 0-3 from the boot record at each request, so that after `E0` byte 0 reads 1 as on A0.12. If its
  CRC field is zero or absent, bytes 2-3 carry our own image's inner CRC instead (our rule, kept from
  [vendor-protocol.md](vendor-protocol.md): CONNECT drops a device whose CRC reads zero). Bytes 4 and 8 from the bank.
- Blocks 96-135, 178-189 and 192-255: 32 zero bytes.

## Things our application must never do

- Erase or program anything in 0x08000000-0x0800FFFF (the updater).
- Erase or program page 96 (identity page).
- Change the option bytes (RDP, WRP, BOR level, nBOOT/nSWBOOT0, BFB2...). An RDP regression mass-erases the chip,
  updater included. There is no known recovery route for this board.
- Mass erase.
- Write run-time data into the application region.

## Flash timing (ST datasheet, for scheduling)

Page erase about 22 ms typical (25 ms max) per 2 KB page; double-word program about 82 us. A save of one A0.12 bank
is about 0.3 s of erase. The CPU stalls on flash reads while an erase or program runs if code executes from the same
bank (the L433 has a single bank), so USB and the scan pause during it. Plan writes for idle moments, and keep the
IWDG timeout above the longest erase sequence.

## Test vectors

| Check | Expected |
|---|---|
| CRC-16/MCRF4XX of ASCII `123456789` | 0x6F91 |
| CRC-16/MCRF4XX of A0.12's application region (0x20000 bytes from the `.rfb`) | 0xE7DA |
| Journal checksum for a record with byte 2 = 1, byte 30 = 3, all else 0 | byte 31 = 0xFB |
| Journal record with bytes 30/31 = 03 FB after the above | valid |
| Same record with byte 31 = 0xFA | invalid (reader skips it) |
| Freshly formatted A0.12 bank (emulated) | byte 0x6FFD = 0, bytes 0x6FFE-0x6FFF = 6B A2 |


### ROM block vectors (emulated: A0.12 in `openhhkb/tools/rc1-emu`, all 192 blocks equal to the table above)

Flash contents, all other settings-area bytes as after a fresh A0.12 format:

- Identity page: byte i = i for i = 0-159, then bytes 0-7 overwritten with `C1HJ53` 13 03; bytes 160-2047 FF.
- Bank A: byte x = (x & 0xFF) XOR (x >> 8) for x = 0x0000-0x6FFC, then seq 7 and its CRC. Bank B: the fresh bank
  with seq 3 and its CRC. Rule: 3 is not 7 + 1, so A is loaded.
- Small journal: one record in slot 0 with bytes 0-4 = 01 02 03 05 06. Boot record: one record in slot 0 with bytes
  0-2 = DA E7 00 (placed after start-up, see open question 7).

| Block | Reply bytes (hex; trailing bytes 00 unless shown) |
|---|---|
| 0 | 43 31 48 4A 35 33 13 03 08 09 0A ... 1F |
| 1 | 20 21 22 ... 3F |
| 2 | 60 61 62 ... 7F |
| 3 | 40 41 42 ... 5F |
| 4 | 05 00 0D 00 15 00 1D 00 ... 75 00 7D 00 |
| 5 | 00 01 08 09 10 11 18 19 ... 78 79 |
| 6 | 02 03 0A 0B 12 13 ... 7A 7B |
| 7 | 03 |
| 8 | 08 09 0A 0B 0C 0D 0E 0F 00 01 02 03 04 05 06 07, then 16 x 00 |
| 9 | 29 28 2B 2A 2D 2C 2F 2E 21 20 23 22 25 24 27 26 39 38 3B 3A 3D 3C 3F 3E 31 30 33 32 35 34 37 36 |
| 40 | 20 21 22 ... 3F |
| 45 | 81 80 89 88 91 90 99 98 A1 A0 A9 A8 B1 B0 B9 B8 C1 C0 C9 C8 D1 D0 D9 D8 E1 E0 E9 E8 F1 F0 F9 F8 |
| 46 | (FB FF F3 FF) x 4, then 16 x CC |
| 47 | (F3 FF FB FF) x 4, then 16 x CC |
| 48 | 01, 15 x 00, 2B 23 3B 33 |
| 49, 50, 51, 52, 53 | 02 / C0 / C1 / E0 / 05 |
| 54 | E1 E2 E3 |
| 55 | 80 82 84 85 86 87 88 89 8A 8B 8C 8D 8E 8F, then 18 x 00 |
| 56 | 28 A8 29 A9 2A AA 2B AB 2C AC 2D AD 2E AE 2F AF 30 B0 31 B1 32 B2 33 B3 34 B4 35 B5 36 B6 37 B7 |
| 64 | 09 08 89 88 08 09 88 89 0B 0A 8B 8A 0A 0B 8A 8B 0D 0C 8D 8C 0C 0D 8C 8D 0F 0E 8F 8E 0E 0F 8E 8F |
| 80 | 01 00 81 80 00 01 80 81 03 02 83 82 02 03 82 83 05 04 85 84 04 05 84 85 07 06 87 86 06 07 86 87 |
| 100, 180 | 32 x 00 |
| 138 | 38 B8 39 B9 3A BA 3B BB 3C BC 3D BD 3E BE 3F BF 20 A0 21 A1 22 A2 23 A3 24 A4 25 A5 26 A6 27 A7 |
| 177 | 5B 5A DB DA 5A 5B DA DB 59 58 D9 D8 58 59 D8 D9 5F 5E DF DE 5E 5F DE DF 5D 5C DD DC 5C 5D DC DD |
| 190 | 01 02 03 05 06 (byte 0 is not above 4: no 04 prepended) |
| 191 | 00 00 E7 DA 00 00 00 00 02 |
| `02` | model 43 31 48 4A 35 33 13 03 |

Variants (same image unless stated):

| Change | Expected |
|---|---|
| Identity bytes 0-7 = `XYZ12345` | `02` and block 0 bytes 0-7 = `C1HJ0000`; block 0 bytes 8-31, blocks 1-3 and 55 unchanged |
| Identity page blank (all FF) | block 0 = `C1HJ0000` + 24 x FF; blocks 1-3 all FF; block 55 = 14 x FF + 18 x 00 |
| Bank A seq 5, bank B seq 6 (both valid) | B loaded |
| A seq 6, B seq 5 / A 5, B 9 / A 255, B 0 | A loaded |
| A's CRC broken, B valid | B's content loaded |
| No valid small-journal record | block 190 = 04 00 00 00 00 |
| Small-journal record FF FF FF FF FF | block 190 = 04 FF FF FF FF |
| Small-journal record 04 00 FF 02 01 (our unit, hardware) | block 190 = 04 00 FF 02 01 |
| No valid boot record | block 191 bytes 0-3 = 00 00 00 00 (A0.12; our application then puts its own CRC in bytes 2-3) |

## Open questions

1. Does the updater write boot record bytes 0-1 (application CRC) and flag 2 after an install? *static + hardware
   inference: yes (A0.12 never computes the CRC field, yet our unit has 0xE7DA there).*
2. Does the updater verify the application CRC on every boot, and against what (record bytes 0-1, or the CRC it
   received in the stream)? *unknown.* This decides whether a bad application can lock the board into update mode
   (good) or whether the updater would start a corrupted application (bad).
3. What makes the updater choose update mode besides flag 1: a blank application, a bad CRC, a key held at power-on?
   *unknown.*
4. Does the updater use page 99 (0x08031800) or any other settings page? *guess: no.*
5. The meaning of identity bytes 8-127 (all but the unit number) and of bytes 129 and 144-159. *unknown.* The
   validity rule and the block mapping are settled (static, emulated: "Identity page").
6. The meaning of boot record bytes 3-29 on a real unit (all our evidence has them zero). *unknown.*
7. The emulator stalls A0.12 (a TIM7 interrupt storm; the vendor channel never answers) whenever a valid boot record
   is present at power-on, flag 0 or 1. On hardware a valid record is present (ROM block 191 shows its CRC) and A0.12
   runs, so this is an emulator artefact, not yet explained. Until it is, boot-record behaviour of A0.12 after a reset
   cannot be tested in the emulator.
8. Option bytes on the real unit (RDP level, write protection on the updater pages). *never read; reading them needs
   SWD.*
9. What A0.12 shows in the bank-derived blocks when both banks are invalid (its factory defaults) is not reproduced:
   we answer zeros. *decision needed only if a unit is ever found in that state.*
10. Bank fields we serve but cannot name (bank 0x0000, 0x0002, 0x0003, 0x0005, 0x00C0-0x00E3, 0x0180 table, 0x0200,
   APC entry bytes +1/+2/+3). *static, emulated: mapping exact, meaning unknown.*
11. The small journal's rules in Bluetooth mode, and what E0 and saves append. *not studied.*
