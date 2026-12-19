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
| 0x08030000-0x0803FFFF | 64 KB (pages 96-127) | Settings (A0.12's formats) | Identity page, boot record, a small journal, a spare page, two 28 KB settings banks | Read the identity page; append to the boot record for E0; may use the spare page; preserve everything else |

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
| 96 | 0x08030000 | **Identity block** (160 bytes, rest of page FF) | Every settings save (`C0 01`): erased and rewritten from A0.12's RAM copy | **Yes, absolutely. Read-only for us.** It holds factory data we cannot regenerate |
| 97 | 0x08030800 | **Boot record** journal | E0; a write of ROM block 191 | Yes. We only ever append records in the same format |
| 98 | 0x08031000 | Small journal (5 data bytes; ROM block 190) | E0; settings save; other events | Yes (do not touch) |
| 99 | 0x08031800 | **Unused**: no reference in A0.12, never read or written in emulation | never | Free for our own settings (with a caveat, below) |
| 100-113 | 0x08032000-0x08038FFF | Settings **bank A** (0x7000 bytes) | Settings save, alternating with bank B | Preserve (strongly recommended) |
| 114-127 | 0x08039000-0x0803FFFF | Settings **bank B** (0x7000 bytes) | Settings save, alternating with bank A | Preserve (strongly recommended) |

### Identity block (0x08030000)

- 160 bytes, served by A0.12 as ROM blocks 0-4 (32 bytes each, in order) over the vendor channel
  ([vendor-protocol.md](vendor-protocol.md)). Emulated: a known pattern written there came back byte for byte in
  `C1` 0-4.
- Bytes 0-7: the **model name**, 8 ASCII-ish bytes. A0.12 returns these as the model in the `02` reply and as the
  first 8 bytes of ROM block 0. Hardware: our unit's are `C1HJ53` followed by bytes 0x13 0x03, so `02` returns
  `C1HJ53` + 13 03 + the version. Emulated: when bytes 0-7 are not a valid name (blank flash, or arbitrary bytes),
  A0.12 substitutes the constant `C1HJ0000`. The exact validity rule is not known.
- Bytes 8-159: factory data. On our unit (hardware, ROM blocks 1-4): block 1 has 6 non-zero bytes, block 2 has 18,
  block 3 is all FF, block 4 holds 16-bit values. **Treat the whole block as private**: it may contain the unit's
  serial number or Bluetooth address. Never log it, commit it or send it anywhere except over the vendor channel
  exactly as A0.12 does.
- Byte 7 matters to REALFORCE CONNECT: if its bit 7 is set, CONNECT refuses the device as a "setting limit device"
  ([vendor-protocol.md](vendor-protocol.md)).

Our application reads bytes 0-7 at boot for its `02` reply and ROM block 0. It never erases or programs this page.
(A0.12 rewrites it on every save; a power cut during that window would destroy it. We avoid the risk by not
writing it at all.)

### Journal format (pages 97 and 98)

Both journals use the same format (static, emulated):

- The page is 64 **slots** of 32 bytes.
- A slot is **valid** when byte 30 is 0x03 **and** byte 31 equals the bitwise NOT of the 8-bit sum of bytes 0-30
  (sum modulo 256, then inverted).
- The **current record** is the valid slot with the highest address. Readers scan from slot 63 down to slot 0 and
  stop at the first valid one. If none is valid, the record is "absent" and every field reads as 0.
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

A0.12 reads this record for: the boot-time flag check, ROM block 191 (flag in byte 0, CRC big-endian in bytes 2-3),
and E0. It writes it for E0 (flag 1), the post-update flag 2 -> 0 transition, and a vendor write of ROM block 191.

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
0-4. A fresh format writes 04 00 00 00 00; our unit holds a different value. The content looks like a Bluetooth
slot order or last-connection list (guess). A0.12 appends to it on E0 and on settings saves. Our application leaves
this page alone.

### Settings banks (pages 100-127)

- Two banks of 0x7000 bytes (14 pages each): **A** at 0x08032000, **B** at 0x08039000.
- Bank byte 0x6FFD is a **sequence number**; bytes 0x6FFE-0x6FFF hold the **CRC-16/MCRF4XX of bytes
  0x0000-0x6FFD**, little-endian (emulated: a freshly formatted bank ends in seq 0, CRC 0xA26B).
- A save (`C0 01`) builds the image in RAM, increments the sequence number, and writes it to the **other** bank
  (erase 14 pages, program). Emulated: the first save after a format went to bank B with seq 1.
- On a blank or invalid settings area A0.12 formats both banks with its factory defaults (emulated), so losing the
  banks costs the user their Topre settings but does not brick A0.12.
- The content is A0.12's internal form of the ROM map (keymaps, profiles, macro names, etc.). It is **not** a raw
  copy of the `C1` blocks (emulated: a pattern written with `C2` and saved did not appear verbatim). Its layout is
  not specified here.
- Which bank A0.12 loads at boot: guess, the one with a valid CRC and the newer sequence number (wrap rule unknown).

Our application preserves both banks so that a later re-install of A0.12 finds the user's settings (the
same-version re-flash showed the updater does not touch them: all 192 ROM blocks were identical afterwards).

### Spare page (page 99, 0x08031800)

Neither referenced nor touched by A0.12 (static, emulated). It is the only page of the settings area that our
application may use for its own data without disturbing A0.12. Caveat: we have not seen the updater's code, so we
cannot rule out that it uses this page (guess: it does not; the updater has its own 64 KB). Recommended use: one
journal in the same 32-byte-slot format (marker 0x03 + checksum) so a reader can tell our records from blank or torn
slots, with our own magic and version in the data bytes.

If our settings outgrow 2 KB, the only other space is the two A0.12 banks, which means giving up preservation of
Topre's settings. That is a product decision, not something to do silently.

## Things our application must never do

- Erase or program anything in 0x08000000-0x0800FFFF (the updater).
- Erase or program page 96 (identity block).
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

## Open questions

1. Does the updater write boot record bytes 0-1 (application CRC) and flag 2 after an install? *static + hardware
   inference: yes (A0.12 never computes the CRC field, yet our unit has 0xE7DA there).*
2. Does the updater verify the application CRC on every boot, and against what (record bytes 0-1, or the CRC it
   received in the stream)? *unknown.* This decides whether a bad application can lock the board into update mode
   (good) or whether the updater would start a corrupted application (bad).
3. What makes the updater choose update mode besides flag 1: a blank application, a bad CRC, a key held at power-on?
   *unknown.*
4. Does the updater use page 99 (0x08031800) or any other settings page? *guess: no.*
5. The identity block's validity rule (what makes A0.12 fall back to `C1HJ0000`) and the meaning of bytes 8-159.
   *emulated (fallback seen), meaning unknown.*
6. The meaning of boot record bytes 3-29 on a real unit (all our evidence has them zero). *unknown.*
7. The emulator stalls A0.12 (a TIM7 interrupt storm; the vendor channel never answers) whenever a valid boot record
   is present at power-on, flag 0 or 1. On hardware a valid record is present (ROM block 191 shows its CRC) and A0.12
   runs, so this is an emulator artefact, not yet explained. Until it is, boot-record behaviour of A0.12 after a reset
   cannot be tested in the emulator.
8. Option bytes on the real unit (RDP level, write protection on the updater pages). *never read; reading them needs
   SWD.*
