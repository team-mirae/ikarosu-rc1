# Vendor protocol

Behaviour spec for the RC1's vendor HID channel: Topre's "R3" protocol, the one REALFORCE CONNECT and
`openrealforce` talk. It lists every command A0.12 answers, with the detail our application needs to answer `02`
compatibly, serve what CONNECT reads on connect, and support `E0` ([updater-handoff.md](updater-handoff.md)).
Confidence labels are as in [platform.md](platform.md).

Sources of evidence: a read-only USB scan of our RC1 (hardware), passthrough captures of CONNECT 4.1.3 driving our
RC1 (hardware, 2026-12-19), the same-version re-flash with openrealforce (hardware, 2026-12-20), A0.12 in the
emulator with every command byte probed (emulated), and FaKeFORCE's public protocol notes for the US model
(reported, marked as such).

## Transport

| Item | Value | Confidence |
|---|---|---|
| Device | VID 0x0853 (Topre), PID 0x031A (RC1 JIS; the US model is 0x031B), full speed | hardware (JIS) |
| Interface | **Interface 2** of 4, HID class, subclass 0, protocol 0, no string | hardware |
| Report descriptor | Vendor usage page 0xFF00, usage 0x01, one application collection with one **64-byte input report** (usage 0x02) and one **64-byte output report** (usage 0x03), 8-bit fields, logical range 0-255, **no report IDs**, no feature report | hardware (descriptor read from the device; identical to the X1P's) |
| Endpoints | IN 0x83, interrupt, 64 bytes, interval 8 ms; OUT 0x04, interrupt, 64 bytes, interval 8 ms | emulated (A0.12's configuration descriptor) |
| HID country code | 15 (Japan) on every interface | hardware |
| How hosts find it | openrealforce: interface number 2 **or** usage page 0xFF00, then the PID picks the model. CONNECT: VID:PID filter, then the vendor interface | static (tool sources) |

Hosts send requests as output reports (hidapi write; on macOS this goes to the interrupt OUT endpoint). Our
application should also accept the same 64 bytes delivered as a HID SET_REPORT (Output) on EP0, since some host stacks
use it. Replies go out as input reports on IN 0x83.

Over Bluetooth (reported, FaKeFORCE): the same frames travel with report ID 0x12. Not needed for v1.

## Framing

Request (host to keyboard), 64 bytes, zero-padded:

| Byte | Field |
|---|---|
| 0-1 | 0xAA 0xAA |
| 2 | Command |
| 3 | Param (0 in every request seen; A0.12 ignores it where tested) |
| 4 | Payload length n (0-59) |
| 5..5+n-1 | Payload |

Reply (keyboard to host), 64 bytes, zero-padded:

| Byte | Field |
|---|---|
| 0-1 | 0x55 0x55 |
| 2 | The request's command |
| 3 | Status: **0 = OK**, **1 = refused / not supported** |
| 4 | Always 0x00 (A0.12; the X1P's is the same) |
| 5 | Data length m (0-58) |
| 6..6+m-1 | Data |

Rules:

- Exactly one reply per request, in request order. Hosts match a reply by bytes 0-2 and discard anything else they
  read, so stray input reports are tolerated but should not be sent.
- A report that does not start with AA AA is ignored (no reply).
- Hosts wait up to 3 s for most replies (openrealforce), 30 s for E1, 60 s for E3. Our replies should go out within a
  few milliseconds; flash work that takes longer (a page erase) must still finish well inside 3 s.
- **Refusal**: A0.12 answers any command it does not take with its own command byte, status 1, length 0:
  `55 55 cmd 01 00 00`. (The HHKB Hybrid uses a different refusal code; do not copy that.) Our application must refuse
  the same way.

## Commands A0.12 answers

Emulated probe of all 256 command bytes (E0 excluded from the sweep and tested separately): A0.12 returns status 0
for exactly **01, 02, A0, A1, A2, A4, A5, A6, A7, C0, C1, C2, C3, C4, C5, E0**, and status 1 for the other 240,
including E1, E2, E3 and A3.

| Cmd | Name | Request payload | Reply (status 0) | Confidence | v1 |
|---|---|---|---|---|---|
| `01` | Session | 1 byte: 00 = start (CONNECT's "app launched", openrealforce's session start), 01 = end | no data | hardware + emulated | **Must** |
| `02` | Device info | none | 12 bytes: model (8) + version (4), below | hardware + emulated | **Must** |
| `C0` | General request | 1 byte subcommand | no data | emulated + hardware | Refuse in v1 (status 1) |
| `C1` | ROM block read | 1 byte block number | 32 bytes | hardware + emulated | **Must** (blocks below) |
| `C2` | ROM block write | block number + up to 32 bytes | no data | emulated + hardware | Refuse in v1 |
| `C3` | RAM block read | 1 byte block number | 0-32 bytes, length depends on the block | hardware + emulated | **Must** for block 157 |
| `C4` | Unknown | - | no data | emulated (acks) | Refuse |
| `C5` | Unknown, RAM-read-like | 1 byte block | Same as `C3` for low blocks, empty for 157 and up | emulated | Refuse |
| `A0`-`A2`, `A4`-`A7` | Undocumented | - | no data | emulated (acks); `A7` replied late in the probe | Refuse |
| `A1` | Status LED (reported) | `[0, mask (bit 0 blue, bit 1 green, bit 2 red), level, 6 x 0, duration BE16]`, RAM only | no data | reported (FaKeFORCE, tested on an RC1 by that project) | Optional |
| `E0` | Enter firmware update | none | no data, then reset later (A0.12: ~0.5 s, emulated; ours: 5 s) | hardware + emulated | **Must** |
| `E1`-`E3` | Firmware start/send/end | see updater-handoff.md | - | A0.12 refuses (status 1); the updater takes them | **Refuse** |

### `02` device info

Reply data, 12 bytes:

| Bytes | Field | A0.12 |
|---|---|---|
| 0-7 | Model name: bytes 0-7 of the identity page at 0x08030000 ([flash-layout.md](flash-layout.md)); A0.12 substitutes `C1HJ0000` when bytes 0-2 are not `C1H` | Our unit (hardware): `C1HJ53` then 0x13 0x03 |
| 8-11 | Version, 4 bytes (printed `A0.12` for 0A 00 01 02) | 0A 00 01 02 |

How hosts use it:

- openrealforce reads the model as the printable-ASCII prefix of bytes 0-7 (stops at the first byte outside 0x20-0x7E,
  so our unit shows `C1HJ53`) and requires the `.rfb` model tag (`C1HJ`) to be a prefix of it.
- CONNECT reads the version from `02` and refuses the device if the version string starts with `B` ("boot version
  firmware"). It takes the model from `C1` block 0 (below), not from `02`.

Our application: bytes 0-7 from the identity page with A0.12's rule (fallback `C1HJ0000` when bytes 0-2 are not
`C1H`; bytes 3-7 are not checked; static, emulated), bytes 8-11 our version, chosen by the rules in
[updater-handoff.md](updater-handoff.md) (byte 0 = 0x0A, at most 0A 00 01 02).

### `C1` ROM block read

32 bytes per block, status 0, for every block number 0-255; 192-255 are all zeros (emulated; the older responder
model refuses them, which is wrong). A0.12 builds each reply from four sources: the identity page, the settings
image (the bank chosen at start-up), the boot record and the small journal. **The byte-exact map of every block,
with test vectors, is in [flash-layout.md](flash-layout.md), "ROM blocks".** Summary:

| Blocks | Content | Source on A0.12 | Who reads it |
|---|---|---|---|
| 0 | Model (8 bytes, after the validity rule) + factory bytes | identity page 0-31 | CONNECT step 2: keeps the first 6 bytes as the model and the low nibble of byte 6; **refuses the device if byte 7 bit 7 is set** ("setting limit device"). openrealforce: any status-0, 32-byte reply means "the application is running" |
| 1 | Factory bytes | identity page 32-63 | CONNECT |
| 2 | Factory bytes with the **unit number** | identity page **96-127** | CONNECT, `openrealforce list` |
| 3 | Factory bytes (FF on our unit) | identity page **64-95** | CONNECT |
| 4, 5, 6 | APC points: flags, depths, rapid-trigger sensitivities | bank 0x100-0x17F | CONNECT |
| 7, 48-54 | Single settings bytes (48 byte 0: active APC map) | bank 0x000-0x0E3, per-key records | CONNECT |
| 8-39 | Eight macros: name, then 48 words | bank 0x800-0x13FF | CONNECT |
| 40-44 | Five profile names | bank 0x020-0x0BF | CONNECT |
| 45 | 16 two-byte entries | bank 0x180-0x1FF | CONNECT |
| 46, 47, 136, 137 | Per-key flag bitmaps, one per APC map | per-key records | CONNECT |
| 55 | Calibration parameters | identity page 128-143 | CONNECT ([calibration.md](calibration.md)) |
| 56-63, 138-145 | Per-key APC point index, four maps | per-key records | CONNECT ([calibration.md](calibration.md)) |
| 64-95, 146-177 | Eight keymap layers: one big-endian HID usage word per key slot, 128 slots per layer (64-71, 72-79 = surface A normal and Fn; 80-95 = surface B) | per-key records | openrealforce keymap commands, CONNECT |
| 96-135, 178-189 | Nothing | 32 zero bytes | CONNECT reads some |
| 190 (0xBE) | Connection list, 5 bytes | small journal (0x08031000); 0xFF bytes when absent | CONNECT |
| 191 (0xBF) | Boot status: byte 0 = boot record flag, byte 1 = 0, **bytes 2-3 = application CRC, big-endian**, byte 4 = bank 0x000, byte 8 = bank 0x200 | boot record (0x08030800) and bank | CONNECT step 5: **drops the connection if bytes 2-3 are zero** ("The CRC for the FW is zero"). Our unit (hardware): 00 00 E7 DA, then zeros |

Blocks 0-3 and 55 are the **per-unit factory blocks**: their only source is the identity page, which nothing can
regenerate. A0.12 lets `C2` overwrite them in RAM (all but block 0 bytes 0-7) and `C0 01` then rewrites the
identity page, so a host can destroy factory data through A0.12 (emulated). Our application refuses `C2` to them in
every version.

**Our application** answers every `C1` block from Topre's pages, read-only, exactly as the map in flash-layout.md
gives, so that CONNECT and openrealforce see the same blocks on our firmware as on A0.12 with the same flash
(hardware evidence of the need: the bring-up image 0.1.0 served blocks 1-4 straight from identity bytes 32-159, which
put FF where the unit number belongs; `docs/hardware-log.md`). Our own deviations, all in flash-layout.md: zeros for
bank-derived bytes when both banks are invalid; block 190 shows A0.12's start-up rewrite in RAM from the start; and
block 191 carries our own image CRC when the boot record's is zero or absent.

### `C3` RAM block read

Variable length, up to 32 bytes; A0.12 returns live data. Blocks 0-160 are in use; 161 returns 4 bytes; 162 and up
return status 0 with length 0 (emulated).

| Block | Length | Content | v1 |
|---|---|---|---|
| 0-156 | mostly 24 | Live key/sensor data (e.g. block 0 holds 16-bit thresholds/levels). Format belongs to a matrix spec | Length 0 |
| 157 (0x9D) | 1 | **Model/feature code: 0x93 on the RC1** (X1P: 0xBA). CONNECT step 4 reads and keeps it | **0x93** |
| 158 | 1 | Active Bluetooth slot (reported) | Our value or 0 |
| 159 | 1 | Battery level, percent (reported; macOS showed 100% over Bluetooth) | Our value if known |
| 160 | 1 | Last Bluetooth slot (reported) | Our value or 0 |
| 161 (0xA1) | 4 | **CRC-16/MCRF4XX of the updater region 0x08000000-0x0800FFFF, big-endian, then of the application region 0x08010000-0x0802FFFF, big-endian**, computed by A0.12 at run time (emulated: the application half is 0xE7DA) | Optional; useful (below) |

RAM block 161 is a read-only way to fingerprint Topre's updater on a real unit without reading its code: a host can
ask the running A0.12 for it. Nobody has done so yet; doing it on hardware needs the user's OK like any traffic.

### `C0` general request (A0.12)

| Sub | Effect in A0.12 |
|---|---|
| 01 | Save: the in-RAM settings image is written to the other settings bank, the identity page is rewritten if its RAM copy differs, and the small journal may be appended ([flash-layout.md](flash-layout.md)) |
| 02 | Revert: unsaved `C2` edits are dropped (map reloaded from flash) |
| 05 / 06 | Keymap surface A (blocks 64-79) / B (80-95) back to factory defaults, in RAM only |
| 07 | Reported as heatmap reset; flash effect unknown |
| others | Acknowledged with status 0, effect unknown |

### `C2` ROM block write (A0.12)

Payload: block number, then up to 32 bytes; a short write is zero-filled. Edits the in-RAM map that `C1` reads;
`C0 01` persists it. A0.12 acknowledges block numbers 192 and above too (effect unknown). **A write to block 191 sets
the boot record's flag (from byte 0) and CRC (from bytes 2-3)** (static): a host could arm the updater this way. Our
application must refuse `C2` to block 191 in every version, even after it supports `C2` for other blocks.

### `E0`

See [updater-handoff.md](updater-handoff.md). Request `AA AA E0 00 00`, reply `55 55 E0 00 00 00`, reset later into
Topre's updater (A0.12: about 0.5 s, emulated, untimed on hardware; ours: 5 s, see updater-handoff.md).

## What v1 must implement

The minimum for `openrealforce firmware-flash` and REALFORCE CONNECT to connect and to start a flash (E0):

| Command | Behaviour |
|---|---|
| `01` | Status 0, no data, for payload 00 or 01 (any other payload: status 0 as well) |
| `02` | 12 bytes as above |
| `C1` | Status 0 and 32 bytes for **every** block 0-255, each as in flash-layout.md "ROM blocks": 0-3 and 55 from the identity page, the settings blocks from the chosen bank, 190 small journal, 191 boot status (non-zero CRC), 96-135, 178-255 zeros |
| `C3` | Block 157 = one byte 0x93; 158-160 one byte each; others status 0 with length 0 |
| `E0` | As specified in updater-handoff.md (USB mode only) |
| everything else | Refused: `55 55 cmd 01 00 00` (this includes `C0`, `C2`, `C4`, `C5`, the `A` commands and `E1`-`E3`) |

CONNECT's connect sequence (hardware, with writes blocked in the proxy it still completed): `01 00`, `C1 00`, `02`,
`C3 9D`, `C1 BF`, then about 120 `C1` reads. With the v1 table above it gets well-formed replies to all of them, with
the same content as A0.12 on the same flash; openrealforce only needs block 0 and 191 to be well formed.

## Test vectors

| Request (first bytes of the 64) | Reply (first bytes of the 64) |
|---|---|
| AA AA 01 00 01 00 | 55 55 01 00 00 00 |
| AA AA 02 00 00 | 55 55 02 00 00 0C, then the 8 model bytes, then the 4 version bytes |
| AA AA 02 00 00 on A0.12 with a blank identity page (emulated) | 55 55 02 00 00 0C 43 31 48 4A 30 30 30 30 0A 00 01 02 (`C1HJ0000`, A0.12) |
| AA AA C1 00 01 BF on our unit with A0.12 (hardware) | 55 55 C1 00 00 20 00 00 E7 DA then 28 zero bytes |
| AA AA C3 00 01 9D | 55 55 C3 00 00 01 93 |
| AA AA C1 00 01 C0 (block 192) on A0.12 | 55 55 C1 00 00 20 then 32 zero bytes |
| AA AA C1 00 01 02 on our unit with A0.12 (hardware) | 55 55 C1 00 00 20 43 31 48 4A 35 33 20 41 20 (`C1HJ53 A `), then the unit number in ASCII digits (not reproduced here), then 00 bytes |
| AA AA C1 00 01 03 on our unit with A0.12 (hardware) | 55 55 C1 00 00 20 then 32 x FF |
| AA AA C1 00 01 04 on our unit with A0.12 (hardware) | 55 55 C1 00 00 20 then (01 00) x 16 |
| AA AA C1 00 01 37 (block 55) on our unit with A0.12 (hardware) | 55 55 C1 00 00 20 01 1E 14 00 14 00 F4 01 DC 05 78 05 A4 06 then 18 zero bytes |
| AA AA C1 00 01 BE (block 190) on our unit with A0.12 (hardware) | 55 55 C1 00 00 20 04 00 FF 02 01 then 27 zero bytes |
| AA AA E1 00 08 ... to an application | 55 55 E1 01 00 00 |
| AA AA 77 00 00 (any unsupported command) | 55 55 77 01 00 00 |
| AA AA E0 00 00 | 55 55 E0 00 00 00, USB detach and reset 1-10 s later |

## Open questions

1. Does CONNECT's UI tolerate zeroed settings blocks (keymaps of usage 0, zero profiles) well enough to reach the
   Firmware Update menu? Now only relevant when both banks are invalid (we serve the banks otherwise). *unknown.*
2. What `A0`, `A2`, `A4`-`A7`, `C4` and `C5` do in A0.12. *emulated: they acknowledge; meaning unknown.* `A1` is the
   status LED per FaKeFORCE.
3. Whether A0.12 accepts requests via SET_REPORT on EP0 as well as the interrupt OUT endpoint. *unknown.*
4. ~~A0.12's rule for a valid model name.~~ Settled: bytes 0-2 must be `C1H` (static, emulated; flash-layout.md).
5. Whether a `C2` write to block 191 reaches the boot record immediately or only at the next `C0 01`. *static: the
   write path for block 191 writes the record; the trigger point is not settled.*
6. What `01` changes in A0.12, if anything (e.g. pausing key reports during a CONNECT session). *emulated: acknowledged,
   no visible effect.*
7. What the updater answers on this channel besides E1-E3 (`01`, `02`, `C1`). *unknown; never captured.*
