# Updater hand-off and the `.rfb` container

Behaviour spec for how an application on the RC1 hands control to Topre's updater, what the updater then expects
over USB, and the `.rfb` file it installs. The goal is that **`openrealforce firmware-flash` and REALFORCE CONNECT
can always install Topre's A0.12 (or any later Topre release) over our firmware**, exactly as they do over A0.12,
and that we can pack our own image so the same tools install it.

Confidence labels are as in [platform.md](platform.md). The updater's code is not available (it is not in any
`.rfb`), so everything about the updater's side is **hardware** (what a real RC1 did) or inference.

## The chain

1. A host sends `E0` to the running application on the vendor channel ([vendor-protocol.md](vendor-protocol.md)).
2. The application acknowledges, appends a boot record with the update flag set, waits a few seconds, and resets.
3. After the reset, Topre's updater (0x08000000) finds the flag and stays in **update mode**. It enumerates on USB
   with the **same VID:PID, 0853:031A** (hardware, 2026-12-20; CONNECT's filter after E0 also expects this).
4. The host sends `E1` (size and CRC), `E2` blocks (the file), `E3` (finish) on the same vendor channel framing.
5. The updater checks the data, writes the application region, updates the boot record (inferred), and resets into
   the new application.

Hardware: on 2026-12-20, `openrealforce firmware-flash` ran exactly this against our RC1 running A0.12 with the
genuine `C1HJ_verA012.rfb`. E0 was accepted, the device dropped off the bus, the updater enumerated as `0853:031a`,
accepted E1, all E2 blocks and E3, and the keyboard came back as `C1HJ53` A0.12 with all 192 ROM blocks unchanged.

## E0 in A0.12 (emulated, static)

| Step | What A0.12 does |
|---|---|
| Request | `AA AA E0 00 00` (param 0, no payload). A0.12 does not appear to check param or payload |
| Reply | `55 55 E0 00 00 00` (status 0, no data), padded to 64 bytes |
| Flash | Appends a record to the small journal at 0x08031000 (its own bookkeeping), then appends a boot record at 0x08030800 that copies the current record and sets **byte 2 = 1** ([flash-layout.md](flash-layout.md)) |
| Delay | Arms a 500-count software countdown with a tick of about 1 ms, i.e. **about 0.5 s**, and keeps running normally (still typing, still answering) meanwhile. Emulated (2026-12-20, with the fuel gauge and Bluetooth module modelled): 0.5 s from E0 to reset. The 4.85 s and 5.6 s measured earlier came from a main loop slowed by HAL timeouts on peripherals the emulator lacked. Hardware: not timed; openrealforce allows 15 s |
| Reset | `NVIC_SystemReset`. Edits made with `C2` but not saved with `C0 01` are lost |

A0.12 does not detach from USB before resetting; the host sees the device vanish at the reset.

## E0 in our application (v1 requirement)

Our application must implement `E0` so the stock tools keep working:

1. Accept `E0` on the vendor interface (interface 2) **only in USB mode**. In Bluetooth mode reply with status 1
   (refused); the updater path needs the USB cable. (A0.12's behaviour over Bluetooth is unknown.)
2. Read the current boot record (or 32 zero bytes if none is valid).
3. Build the new record: copy it, set byte 2 = 0x01, leave bytes 0-1 (the application CRC written by the updater)
   and bytes 3-29 exactly as they were, set byte 30 = 0x03 and byte 31 = NOT(sum of bytes 0-30) & 0xFF.
4. Append it with the safe append in [flash-layout.md](flash-layout.md), then read it back as the current record and
   check byte 2 = 1.
5. Reply `55 55 E0 00 00 00` if the record verified. If it did not, reply `55 55 E0 01 00 00`, do not reset, and
   carry on as before.
6. Keep running for a hand-off delay of **5 s** (acceptable range 1-10 s): long enough for the host to read the
   reply and close its handle, short enough for openrealforce's 15 s "wait for it to disappear" window. Keep the IWDG
   fed, stop all other flash writes, and stop sending key reports if convenient. Our 5 s is longer than A0.12's emulated 0.5 s on
   purpose: it has worked on hardware for every install (open question 9).
7. Detach from USB (clear the DP pull-up) and wait at least 10 ms so the host sees a clean disconnect.
8. Disable interrupts and call `NVIC_SystemReset`.

Rules:

- Do **not** write the small journal at 0x08031000; it is A0.12's and the updater does not need it (guess, but
  A0.12 writing it is the only reason we know of).
- Never set byte 2 to 1 anywhere except in this E0 path. Refuse a vendor write of ROM block 191 (A0.12 accepts one
  and it would arm the updater; see [vendor-protocol.md](vendor-protocol.md)).
- Never write bytes 0-1 of the boot record with anything but their current value.
- Nothing between step 4 and step 8 may fault. If anything does go wrong after the record is written, the next reset
  still lands in update mode, which is safe: the host just installs an image.

## After the reset: what the hosts do

### openrealforce `firmware-flash`

1. `01` with payload `00` (session start). Must succeed (status 0).
2. `02` (device info). The model must start with the `.rfb`'s model tag (`C1HJ`).
3. Validates the `.rfb` (below). Without `--confirm` it stops here and sends `01` payload `01`.
4. `C1` block 0: if the device answers with status 0 and 32 bytes, it is "the application" and gets `E0` (3 s reply
   timeout), then the tool waits up to **15 s** for the device to leave the bus. If `C1` 0 fails, the tool assumes
   the device is already the updater and skips E0.
5. Waits up to **30 s** for a device with the same VID:PID (or an unclaimed Topre PID) to appear, opens interface 2.
6. `E1` (30 s timeout), `E2` x 2301 (5 s each), `E3` (60 s timeout).
7. Waits up to 15 s for the updater to leave, then up to **60 s** for the application to come back: same VID:PID,
   `C1` 0 answering, `02` answering.

So our application must answer `01`, `02` and `C1` block 0 (status 0, 32 bytes) for openrealforce to reach E0, and
must come back answering the same three after an install of our own image.

### REALFORCE CONNECT (4.1.3 observed)

On connect it sends `01` (payload `00`), reads `C1 00`, `02`, `C3 9D`, `C1 BF`, then about 120 more `C1` blocks for
its UI ([vendor-protocol.md](vendor-protocol.md) lists its checks). For an update:

1. It fetches `firmware/config.json` from its own site (RC1: `C1HJ`, version `012`, file
   `firmware/C1H/C1HJ####_verA012.rfb`). The automatic **Firmware Update** is offered only when the keyboard reports
   an older version, and is disabled when it already runs that version. **Manual Firmware Update** (hold Shift while
   the menu is open) takes a local file and checks only the outer CRC, the model tag against the `02` model, and that
   the file's version is **not older** than the installed one.
2. Sends `E0`, then asks the user to press "Connect to Device" again, filtering on the same VID:PID.
3. Sends `E1`, `E2` x 2301, `E3` exactly as below.

Consequence for the version our application reports in `02` (and puts in its `.rfb` footer): it must be **no newer
than A0.12**, or CONNECT will refuse to install A0.12 over it. See the version rules below.

## E1, E2, E3 (sent to the updater)

Framing as in [vendor-protocol.md](vendor-protocol.md): request `AA AA cmd param len payload`, reply
`55 55 cmd status 00 len payload`, 64-byte reports on interface 2.

| Cmd | Request payload | Reply | Notes |
|---|---|---|---|
| `E1` | 8 bytes: stream size as LE32, then the stream CRC as LE32 (the CRC-16 zero-extended) | status 0 = accepted, no data | The stream is the `.rfb` minus its first two bytes: 0x2001E = 131,102 bytes. Its CRC-16/MCRF4XX equals the `.rfb`'s stored outer CRC (A0.12: 0x0429). The updater presumably erases the application region here (about 1.4 s of page erases), hence the long host timeout |
| `E2` | LE16 block number (from 0, consecutive) + up to 57 stream bytes. Param 0 | status 0 and a 2-byte payload **echoing the block number** (LE16). CONNECT and openrealforce reject a reply that does not echo it | 2301 blocks for an RC1 file: blocks 0-2299 carry 57 bytes (len 0x3B), block 2300 carries the last 2 bytes (len 4) |
| `E3` | none | status 0 | The updater checks the received image and restarts into the application |

What the updater checks is unknown beyond "a genuine image passes". A model consistent with all observations checks:
size = 0x2001E, CRC-16 of the stream = E1's CRC, CRC-16 of the 0x20000 application bytes = the inner CRC at stream
offset 0, `FMT2` at stream offset 0x20002, and model tag `C1HJ` at stream offset 0x2000E. **Our `.rfb` must satisfy
all of these.** While in update mode the application commands (`C1` etc.) are not expected to work; A0.12 itself
refuses E1-E3 (status 1).

## The `.rfb` container (RC1)

Both CRCs are **CRC-16/MCRF4XX**: reflected polynomial 0x8408 (0x1021 normal), initial value 0xFFFF, no final XOR,
input and output reflected. Check value: CRC of ASCII `123456789` = **0x6F91**. Stored little-endian.

| Offset | Size | Field | A0.12 (JIS) value |
|---|---|---|---|
| 0x00000 | 2 | **Outer CRC**, LE, over bytes 0x00002-0x2001F (everything after it) | 0x0429 |
| 0x00002 | 2 | **Inner CRC** (application CRC), LE, over bytes 0x00004-0x20003 | 0xE7DA |
| 0x00004 | 0x20000 | **Application image**, byte-for-byte what goes to 0x08010000-0x0802FFFF, FF-padded to the full 128 KB | - |
| 0x20004 | 4 | Format tag `FMT2` (46 4D 54 32) | `FMT2` |
| 0x20008 | 8 | 0xFF x 8 | FF... |
| 0x20010 | 8 | **Model tag**, ASCII, padded with `#` | `C1HJ####` (US model: `C1HK####`) |
| 0x20018 | 4 | **Version** | 0A 00 01 02 (A0.12) |
| 0x2001C | 4 | 0xFF x 4 | FF FF FF FF |

Total size **0x20020 = 131,104 bytes**. The 28-byte footer begins at 0x20004. The inner CRC is the value the
updater is believed to store in the boot record (bytes 0-1), which A0.12 reports in ROM block 191 and CONNECT
requires to be non-zero.

Hardware/static: the official JIS and US files differ only in the two CRCs and the model tag letter; the application
images are identical (the layout is detected at run time). Our image should likewise be one binary for both
layouts if the run-time detection is specified elsewhere; it is packed once per tag.

### Version bytes

Topre prints a version as: byte 0 as one upper-case hex digit, byte 1 as one hex digit, a dot, byte 2 and byte 3 as
one hex digit each. 0A 00 01 02 prints as `A0.12`. CONNECT treats a version whose first character is `B` as "boot
version firmware" and refuses the device (most likely how the updater identifies itself, inferred), so **byte 0 must
not be 0x0B**.

Rules for our images (decision to be confirmed by the user; recommended values given):

- Byte 0 = 0x0A, byte 1 = 0x00, so the version prints `A0.xy` and CONNECT treats it as an ordinary application.
- Keep the version **at or below A0.12** (0A 00 01 02) so CONNECT's manual update accepts A0.12 over it.
  **Decided (2026-12-20): 0A 00 00 0n** (`A0.0n`) for our releases. Trade-off: CONNECT will then offer A0.12 as an automatic
  update when it connects, which is also the user's way back.
- The same 4 bytes go in the `.rfb` footer and in our `02` reply.

### Packing our image (procedure)

1. Link for 0x08010000 with a hard limit of 0x20000 bytes. Produce a raw binary of the region.
2. Pad it with 0xFF to exactly 0x20000 bytes.
3. Build the 28-byte footer: `FMT2`, 8 x 0xFF, the model tag (`C1HJ####` for JIS), the 4 version bytes, 4 x 0xFF.
4. inner = CRC-16/MCRF4XX(padded image). Outer buffer = inner (LE, 2 bytes) + image + footer.
5. outer = CRC-16/MCRF4XX(outer buffer). File = outer (LE, 2 bytes) + outer buffer.
6. Check: size 131,104; `openrealforce` dry run (`firmware-flash` without `--confirm`) validates it against a
   connected keyboard without sending anything.

## Test vectors

| Input | Expected |
|---|---|
| CRC-16/MCRF4XX(`123456789`) | 0x6F91 |
| `C1HJ_verA012.rfb` size | 131,104 bytes |
| Its stored outer CRC / CRC of bytes 2.. | 0x0429 / 0x0429 |
| Its stored inner CRC / CRC of bytes 4..0x20003 | 0xE7DA / 0xE7DA |
| Its footer | `FMT2`, 8 x FF, `C1HJ####`, 0A 00 01 02, 4 x FF |
| E1 payload for it | 1E 00 02 00 29 04 00 00 |
| Number of E2 blocks | 2301 (last block: 2 data bytes, payload length 4) |
| E2 block 5 request header | AA AA E2 00 3B 05 00 + 57 bytes |
| E2 block 5 reply | 55 55 E2 00 00 02 05 00 |
| Packing an all-FF application (0x20000 x FF), tag `C1HJ####`, version 0A 00 00 01 | inner CRC 0xF0B8, outer CRC 0xDDEC, 131,104 bytes |
| E0 record when no record exists | 00 00 01 00 ... 00 03 FB (32 bytes) |

## Open questions

1. How the updater decides to stay in update mode: flag 1 only, or also a bad application CRC, a blank vector table,
   a key held at power-up? *unknown.* If it checks the application CRC at boot, a corrupt install is
   self-recovering; if not, a bad image that faults early would boot-loop (each reset re-enters our code), and only
   a working E0 path or SWD could recover. **Our image's E0 path and USB stack must be proven in the emulator before
   the first install.**
2. Whether the updater writes the boot record's CRC (bytes 0-1) and flag 2 after E3. *inferred yes.*
3. What the updater answers to `01`, `02` and `C1` (CONNECT's "boot version" check suggests a version starting with
   `B`). *unknown; never captured.*
4. Which of the checks listed under E1-E3 the updater really makes, and what it does on a failure (status, stays in
   update mode). *unknown.* Never test this on hardware with a deliberately bad image.
5. Whether E1's CRC field is checked as 32 bits or only its low 16. *unknown; always send the CRC zero-extended.*
6. The real A0.12 E0-to-reset delay on hardware. *emulated 0.5 s (corrected 2026-12-20; earlier ~5 s was an
   emulator artefact), hardware untimed.* It does not affect our own delay (step 6 above).
9. Should our hand-off delay move closer to A0.12's 0.5 s? Ours (5 s) has worked on every install, and 5 s sits well
   inside openrealforce's 15 s window, so nothing requires a change. A shorter delay would make an update start
   sooner, with the risk that a slow host has not finished reading the reply. *Not decided; keep 5 s.*
7. Whether an update can run over Bluetooth. *guess: no.*
8. Whether the updater's USB descriptors (product string, interfaces) match the application's beyond VID:PID.
   *unknown; openrealforce found it on interface 2 / usage page 0xFF00, so at least that matches.*
