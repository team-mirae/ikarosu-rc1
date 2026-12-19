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
| `E0` | Enter firmware update | none | no data, then reset ~5 s later | hardware + emulated | **Must** |
| `E1`-`E3` | Firmware start/send/end | see updater-handoff.md | - | A0.12 refuses (status 1); the updater takes them | **Refuse** |

### `02` device info

Reply data, 12 bytes:

| Bytes | Field | A0.12 |
|---|---|---|
| 0-7 | Model name: the first 8 bytes of the identity block at 0x08030000 ([flash-layout.md](flash-layout.md)); A0.12 substitutes `C1HJ0000` when they are not valid | Our unit (hardware): `C1HJ53` then 0x13 0x03 |
| 8-11 | Version, 4 bytes (printed `A0.12` for 0A 00 01 02) | 0A 00 01 02 |

How hosts use it:

- openrealforce reads the model as the printable-ASCII prefix of bytes 0-7 (stops at the first byte outside 0x20-0x7E,
  so our unit shows `C1HJ53`) and requires the `.rfb` model tag (`C1HJ`) to be a prefix of it.
- CONNECT reads the version from `02` and refuses the device if the version string starts with `B` ("boot version
  firmware"). It takes the model from `C1` block 0 (below), not from `02`.

Our application: bytes 0-7 copied from the identity block (fallback `C1HJ0000` if bytes 0-3 are not `C1HJ`, which
is our own rule; A0.12's exact rule is unknown), bytes 8-11 our version, chosen by the rules in
[updater-handoff.md](updater-handoff.md) (byte 0 = 0x0A, at most 0A 00 01 02).

### `C1` ROM block read

32 bytes per block. A0.12 serves 192 blocks (0-191) from its in-RAM settings map; block numbers 192-255 return
status 0 with 32 zero bytes (emulated; the older responder model refuses them, which is wrong).

The blocks that matter for v1:

| Block | Content | Who reads it | Our v1 answer |
|---|---|---|---|
| 0 | Identity block bytes 0-31: model name (8 bytes) + factory bytes | CONNECT step 2: keeps the first 6 bytes as the model and the low nibble of byte 6; **refuses the device if byte 7 bit 7 is set** ("setting limit device"). openrealforce: any status-0, 32-byte reply means "the application is running" | Identity page bytes 0-31 verbatim (bytes 0-7 as for `02`) |
| 1-4 | Identity block bytes 32-159 (factory data, private) | CONNECT reads them | Identity page verbatim. Never log |
| 190 (0xBE) | The 5-byte small journal (0x08031000) in bytes 0-4, rest zero | CONNECT | Current record bytes 0-4, rest zero |
| 191 (0xBF) | Boot status: byte 0 = boot record flag, byte 1 = 0, **bytes 2-3 = application CRC, big-endian**, bytes 4-31 = 0 | CONNECT step 5: **drops the connection if bytes 2-3 are zero** ("The CRC for the FW is zero"). Our unit (hardware): 00 00 E7 DA | Flag and CRC from the current boot record (CRC stored LE there, sent BE here). If the record's CRC is zero, send our own image's inner CRC instead |
| 64-71, 72-79 | Keymap surface A, normal and Fn layer: one big-endian HID usage word per key slot, 128 slots per layer | openrealforce keymap commands, CONNECT | Our keymap in that form if a keymap spec defines it; otherwise zeros |
| 80-95 | Keymap surface B | CONNECT | As above |
| others | Settings (profiles, actuation, macros, lighting...) | CONNECT reads about 120 blocks on connect (31, 0x40-0x5F, 0x8A-0xB1 and others) | 32 zero bytes, status 0 |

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
| 01 | Save: the in-RAM settings map is written to flash (the other settings bank, plus a rewrite of the identity page and a small-journal append, [flash-layout.md](flash-layout.md)) |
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

See [updater-handoff.md](updater-handoff.md). Request `AA AA E0 00 00`, reply `55 55 E0 00 00 00`, reset about 5 s
later into Topre's updater.

## What v1 must implement

The minimum for `openrealforce firmware-flash` and REALFORCE CONNECT to connect and to start a flash (E0):

| Command | Behaviour |
|---|---|
| `01` | Status 0, no data, for payload 00 or 01 (any other payload: status 0 as well) |
| `02` | 12 bytes as above |
| `C1` | Status 0 and 32 bytes for **every** block 0-255: 0-4 identity page, 190 small journal, 191 boot status (non-zero CRC), everything else zeros unless another spec defines it |
| `C3` | Block 157 = one byte 0x93; 158-160 one byte each; others status 0 with length 0 |
| `E0` | As specified in updater-handoff.md (USB mode only) |
| everything else | Refused: `55 55 cmd 01 00 00` (this includes `C0`, `C2`, `C4`, `C5`, the `A` commands and `E1`-`E3`) |

CONNECT's connect sequence (hardware, with writes blocked in the proxy it still completed): `01 00`, `C1 00`, `02`,
`C3 9D`, `C1 BF`, then about 120 `C1` reads. With the v1 table above it gets well-formed replies to all of them. Whether
CONNECT's UI accepts a map of zeros well enough to reach its Firmware Update menu is open (below); openrealforce does
not care.

## Test vectors

| Request (first bytes of the 64) | Reply (first bytes of the 64) |
|---|---|
| AA AA 01 00 01 00 | 55 55 01 00 00 00 |
| AA AA 02 00 00 | 55 55 02 00 00 0C, then the 8 model bytes, then the 4 version bytes |
| AA AA 02 00 00 on A0.12 with a blank identity page (emulated) | 55 55 02 00 00 0C 43 31 48 4A 30 30 30 30 0A 00 01 02 (`C1HJ0000`, A0.12) |
| AA AA C1 00 01 BF on our unit with A0.12 (hardware) | 55 55 C1 00 00 20 00 00 E7 DA then 28 zero bytes |
| AA AA C3 00 01 9D | 55 55 C3 00 00 01 93 |
| AA AA C1 00 01 C0 (block 192) on A0.12 | 55 55 C1 00 00 20 then 32 zero bytes |
| AA AA E1 00 08 ... to an application | 55 55 E1 01 00 00 |
| AA AA 77 00 00 (any unsupported command) | 55 55 77 01 00 00 |
| AA AA E0 00 00 | 55 55 E0 00 00 00, USB detach and reset 1-10 s later |

## Open questions

1. Does CONNECT's UI tolerate zeroed settings blocks (keymaps of usage 0, zero profiles) well enough to reach the
   Firmware Update menu? *unknown; test with `tools/connect-online` against our firmware in the emulator before any
   hardware use.*
2. What `A0`, `A2`, `A4`-`A7`, `C4` and `C5` do in A0.12. *emulated: they acknowledge; meaning unknown.* `A1` is the
   status LED per FaKeFORCE.
3. Whether A0.12 accepts requests via SET_REPORT on EP0 as well as the interrupt OUT endpoint. *unknown.*
4. A0.12's rule for a valid model name in the identity block. *emulated: arbitrary bytes fall back to `C1HJ0000`,
   `C1HJ53` + 13 03 is accepted.*
5. Whether a `C2` write to block 191 reaches the boot record immediately or only at the next `C0 01`. *static: the
   write path for block 191 writes the record; the trigger point is not settled.*
6. What `01` changes in A0.12, if anything (e.g. pausing key reports during a CONNECT session). *emulated: acknowledged,
   no visible effect.*
7. What the updater answers on this channel besides E1-E3 (`01`, `02`, `C1`). *unknown; never captured.*
