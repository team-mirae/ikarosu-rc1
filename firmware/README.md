# ikarosu-rc1 firmware: 0.2.0, "it types over USB"

Clean-room firmware for the REALFORCE RC1 JIS (`C1HJ`, STM32L433RC), written only from `docs/spec/` (see
[REENGINEER.md](../REENGINEER.md)). 0.2.0 builds on the bring-up image 0.1.0, which installed on our RC1 and went back
to stock (`docs/hardware-log.md`). It keeps everything 0.1.0 does (USB identity and four interfaces, vendor channel,
E0 hand-off, watchdog and the safety net to the updater) and adds the EC scan, calibration, the JIS keymap and the
keyboard reports: **it types over USB.** Bluetooth, Vial, `C2`/`C0` and every Topre function without a v1 meaning
are not in it.

Read [CAUTION.md](../CAUTION.md) before installing anything. Nothing in this directory talks to a keyboard.

## What the image does

- **Layout**: linked at `0x08010000` for the 128 KB application region. The image sets VTOR itself. It never
  writes the updater (`0x08000000-0x0800FFFF`) or Topre's settings pages; it reads the identity page, the boot
  record, the small journal and the settings banks. The only flash write is the E0 boot record, which is appended
  to page 97 (`0x08030800`) exactly as `updater-handoff.md` says. The one exception is the flash-ECC recovery: it
  zeroes the faulty double word, and only inside page 97.
- **Clocks**: MSI 4 MHz feeds the PLL, giving SYSCLK 80 MHz in **voltage range 1** with 4 wait states. A0.12
  runs 80 MHz in range 2, which is out of spec. USB runs from HSI48, trimmed by the CRS against USB SOF. ADC1
  runs from SYSCLK.
- **Power**: if PC6 reads low (USB power), the image runs the power-up rail sequence, then switches to 80 MHz
  and starts USB and the scan. If PC6 reads high (battery), the rails stay in their power-down state, the LED stays
  off, and the CPU sleeps at 4 MHz. When USB power appears, the image resets and comes back in USB mode. When USB
  power is gone for 100 ms, it resets and comes back in battery mode.
- **EC scan** (`ec-scan.md`): TIM7 at 8 kHz, one sense-channel slot per interrupt, so one pass of 16 slots every
  **2.000 ms, never faster** (REENGINEER.md "Conservative scan rate"). Each populated cell: select the channel,
  strobe its drive line, settle 1 us, one ADC1 conversion on PC3. The status LED's red and blue channels are
  blanked during every slot; the LED shows its colour between slots.
- **Calibration** (`calibration.md`): rest and span learners, P1-P7 from the identity page (bytes 128-143; stock
  values when the flag is not 0x01), the actuation point of every key from the active APC map, its points and the
  per-key point indices in Topre's settings bank (the bank A0.12 would load; stock APC3 = 2.2 mm when both banks
  are invalid), hysteresis P3. **Edge confirmation**: a press needs two consecutive passes decided pressed (A0.12:
  one), a release two (as A0.12). A one-pass dip in the middle of a press does not double the key.
- **Keys** (`keys.md`, `matrix-map.md`): the default JIS base layer and the Fn layer of keys.md 4: Fn + F6/F7/F8
  mute and volume, Fn + arrows Home/PgUp/PgDn/End, Fn + `-` `^` `¥` BS PrintScreen/ScrollLock/Pause/Insert, Fn +
  right Ctrl Application. Topre functions without a v1 meaning (pairing, APC maps, eco, save, …) do nothing.
  Codes are resolved at press, so releasing Fn first still releases the key.
- **USB**: `0853:031A`, "Topre" / "REALFORCE C1H", no serial string. The four interfaces match A0.12 except one
  byte: with NKRO (feature 1, the default build) interface 1's report descriptor offset 31 is `02` (`usb.md` 5;
  `RC1_NKRO=0` builds the stock descriptors):
  - 0: boot keyboard, 8 bytes; boot or report protocol as the host selects (`SET_PROTOCOL`)
  - 1: NKRO keyboard (report ID 1, 31 bytes) + consumer (report ID 2, 4 bytes)
  - 2: Topre vendor channel
  - 3: mouse (never sends)

  In report protocol keys go to interface 1 as a bitmap (every held key reaches the host); in boot protocol they
  go to interface 0 (six slots, the oldest evicted). A protocol switch resyncs both interfaces. GET_REPORT returns
  the current state. Suspend: no reports; a key press while suspended with remote wakeup armed signals RESUME.
- **Vendor channel** (interface 2, `vendor-protocol.md` v1 set):
  - `01` session.
  - `02`: model plus the Topre version A0.02 (`0A 00 00 02`). The model is identity bytes 0-7 when bytes 0-2 are
    `C1H`, else `C1HJ0000` (A0.12's rule).
  - `C1` ROM blocks 0-255: every block from Topre's pages exactly as `flash-layout.md` "ROM blocks" maps them
    (identity page for blocks 0-3 and 55, the settings bank for the settings blocks, the small journal's start-up
    view for 190, the boot record for 191), with the spec's deviations: zeros for bank bytes when both banks are
    invalid, and our image CRC in block 191 when the boot record's CRC is zero or absent (`core/topre.c`).
  - `C3` 0-127: our own live key record (raw, rest, span, …, `calibration.md` "C3 live blocks"), so a host can
    compare us with A0.12; 157: model code `0x93`.
  - `E0`: the hand-off to the updater.
  - Everything else (`C0`, `C2`, `C4`, `C5`, `A*`, `E1-E3`, …) gets refused with `55 55 cmd 01 00 00`.
  - Each request gets exactly one reply, in order. The OUT endpoint is held off while replies are queued.
- **E0** (`updater-handoff.md`): on USB power only. The image appends the boot record (copy of the current one,
  byte 2 = 1, re-sealed), reads it back, and replies `55 55 E0 00 00 00`. After 5 s it detaches from USB (50 ms)
  and resets, and Topre's updater starts. If the record does not verify, E0 is refused and the image carries on.
- **Safety net**: each of the following hands off to the updater (the same E0 path, without a host asking) so
  the stock firmware can be put back:
  - The host has not configured the device within 20 s of start.
  - A fault or unexpected interrupt happens.
  - The previous reset was the watchdog's (IWDG, 4 s, fed from the main loop).

  Side effect: plugged into a charger with no host, the keyboard lands in updater mode after 20 s. That is
  intended, and REALFORCE CONNECT or `openrealforce` puts stock back.
- **Structure**: a bare super-loop with no RTOS. The scan runs in TIM7's interrupt; the main loop takes each
  finished pass, runs the calibration, the key engine and the report queue, and TinyUSB (`tud_task`); the CPU
  sleeps (WFI) between interrupts. FreeRTOS-Kernel is a submodule, kept for parity with ikarosu, but this image
  does not build it.

## LED pattern (status LED, PB11 red / PB10 green / PB2 blue)

| State | Pattern |
|---|---|
| USB power, waiting for the host to configure us | magenta (red + blue), 250 ms on / 250 ms off |
| Configured, running 0.2.0 | green 100 ms, then blue 100 ms twice (100 ms gaps), every 2 s |
| E0 accepted, hand-off pending (and during the emergency hand-off) | solid white |
| USB suspended, or on battery | off |

The blink patterns cannot be mistaken for stock A0.12, which never blinks magenta at 2 Hz or green-blue-blue every
2 s (0.1.0 blinked green-blue once a second, so the two images are told apart too).

## Build

```sh
firmware/build.sh            # Docker image ikarosu-toolchain:latest (arm-none-eabi-gcc, CMake, Ninja), -Os
python3 firmware/tests/run_tests.py
```

Output in `firmware/build/`:

- `ikarosu-rc1.elf`, `.bin` and `.map`.
- `ikarosu-rc1-0.2.0-c1hj.rfb`: the container Topre's updater installs. `tools/pack_rfb.py` packs it with model
  tag `C1HJ####` and version `0A 00 00 02` (A0.02). It also prints the E1 payload.

The build prints the flash and RAM it uses. 0.2.0: **flash 20,136 of 131,072 bytes (15.4 %), RAM 4,900 of 65,536
bytes static** (.data 36, .bss 4,864), main stack 60,636 bytes. The version string inside the image is
`ikarosu-rc1|C1HJ|typing|<VERSION>-<commit>`. Override the Topre version with `RC1_TOPRE_VERSION=0x0A0000xx`;
it can be at most A0.12, so that CONNECT can always reinstall stock.

`tools/pack_rfb.py --check FILE.rfb` checks a container's CRCs and footer.

Submodules (same commits as ikarosu): `third_party/tinyusb` at `dae3f9a366bfcddbf9dcf1b48d7500286a849539`
(0.21.0), `third_party/FreeRTOS-Kernel` at `89592801dd8b73329a7583719b7e3567b50910e5`.

## Tests

`tests/run_tests.py` runs four groups of checks (0.2.0: 159 + 96 C checks, all passing):

1. **Host core tests** (`tests/host_core_test.c`): the vendor replies (01, 02 with A0.12's `C1H` model rule, C3,
   refusals including `C2 191`, E0 on battery / failed write / accepted / repeated); **every row of flash-layout.md's
   "ROM block vectors"** (blocks 0-9, 40, 45-56, 64, 80, 100, 138, 177, 180, 190, 191, `02`) and its variants (bad
   or blank identity page, bank choice by sequence number and CRC, small-journal views, absent boot record), all
   256 blocks answering 32 bytes; the calibration inputs read from the identity page and the bank, with their
   guards; the journal and boot-record format (E0 record `00 00 01 00 … 00 03 FB`, checksum `0xFB`, torn slots,
   wrap), CRC-16/MCRF4XX and the LED patterns.
2. **Host keys tests** (`tests/host_keys_test.c`, with `tests/scan_io.h` as a register model of GPIOA/B/C and ADC1):
   the scan sequence (pin levels at every conversion, LED blanking, 82 conversions per pass, ec-scan.md vector 1),
   calibration.md's test vectors (start-up, drift, thresholds, hysteresis, release confirmation, APC switch, span
   growth and cap, C3 shape), the JIS base and Fn layers (keys.md 10), boot / NKRO / consumer report bytes
   (nkro.md 7), the report pipeline (protocol switch, GET_REPORT, overflow resync), and a replayed fast-typing
   sequence with a one-pass dip mid-press that must not double.
3. **Packer**: the all-FF test vector (inner `0xF0B8`, outer `0xDDEC`, 131,104 bytes), the footer, the E1 payload,
   and refusals for bad versions and vectors.
4. **Built image**, when `build/` exists: the vector table (including USB and TIM7), the identity string, the
   sections inside the application region, and that the `.rfb` holds the `.bin`.

## Layout

```
platform/  startup, vector table, faults, clocks, GPIO/rails/LED, the EC scan (TIM7 + ADC1), flash (E0 record
           only), hand-off, time/IWDG, hand-written STM32L433 register header, linker script
core/      matrix and keymap tables, scan sequence, calibration, key engine, report pipeline, Topre's settings
           area read-only (ROM blocks, bank choice), vendor channel, journal/boot-record format, CRC-16/MCRF4XX,
           LED patterns, main loop (all but main.c pure and host-tested)
usb/       descriptors, HID class driver for TinyUSB, USB glue, TinyUSB config and device-header stand-in
tools/     pack_rfb.py, fw_size.py, elf32.py
tests/     run_tests.py, host_core_test.c, host_keys_test.c, scan_io.h (register model)
```
