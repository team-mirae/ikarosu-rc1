# ikarosu-rc1 firmware: bring-up image v0.1.0

Clean-room firmware for the REALFORCE RC1 JIS (`C1HJ`, STM32L433RC), written only from `docs/spec/` (see
[REENGINEER.md](../REENGINEER.md)). This first image is a bring-up image. It is there to prove four things on the
real keyboard: Topre's updater installs it, it runs, it shows up over USB, and it can always be put back to stock
through the vendor channel. **It does not scan keys or type.**

Read [CAUTION.md](../CAUTION.md) before installing anything. Nothing in this directory talks to a keyboard.

## What the image does

- **Layout**: linked at `0x08010000` for the 128 KB application region. The image sets VTOR itself. It never
  writes the updater (`0x08000000-0x0800FFFF`) or Topre's settings pages. The only flash write is the E0 boot
  record, which is appended to page 97 (`0x08030800`) exactly as `updater-handoff.md` says. The one exception is
  the flash-ECC recovery: it zeroes the faulty double word, and only inside page 97.
- **Clocks**: MSI 4 MHz feeds the PLL, giving SYSCLK 80 MHz in **voltage range 1** with 4 wait states. A0.12
  runs 80 MHz in range 2, which is out of spec. USB runs from HSI48, trimmed by the CRS against USB SOF.
- **Power**: if PC6 reads low (USB power), the image runs the power-up rail sequence, then switches to 80 MHz
  and starts USB. If PC6 reads high (battery), the rails stay in their power-down state, the LED stays off, and
  the CPU sleeps at 4 MHz. When USB power appears, the image resets and comes back in USB mode. When USB power is
  gone for 100 ms, it resets and comes back in battery mode.
- **USB**: `0853:031A`, "Topre" / "REALFORCE C1H", no serial string. The four interfaces match A0.12 byte for byte
  (build option `RC1_STOCK_DESCRIPTORS`):
  - 0: boot keyboard
  - 1: NKRO + consumer
  - 2: Topre vendor channel
  - 3: mouse

  The image never sends keyboard or mouse reports. GET_REPORT returns all-zero reports. SET_IDLE and SET_PROTOCOL
  are stored.
- **Vendor channel** (interface 2, `vendor-protocol.md` v1 set):
  - `01` session.
  - `02`: model plus the Topre version A0.01 (`0A 00 00 01`).
  - `C1` ROM blocks: 0-4 are the identity page, 190 is the small journal, 191 is the boot status, and everything
    else is 32 zero bytes.
  - `C3` 157: model code `0x93`.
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
- **Structure**: a bare super-loop with no RTOS. TinyUSB (`tud_task`) runs from the main loop, and the CPU sleeps
  (WFI) between 1 ms SysTick ticks. FreeRTOS-Kernel is a submodule, kept for parity with ikarosu, but this image
  does not build it.

## LED pattern (status LED, PB11 red / PB10 green / PB2 blue)

| State | Pattern |
|---|---|
| USB power, waiting for the host to configure us | magenta (red + blue), 250 ms on / 250 ms off |
| Configured, running | green 100 ms, off 100 ms, blue 100 ms, off 700 ms, every second |
| E0 accepted, hand-off pending (and during the emergency hand-off) | solid white |
| USB suspended, or on battery | off |

The blink patterns cannot be mistaken for stock A0.12, which never blinks magenta at 2 Hz or green-blue once a
second.

## Build

```sh
firmware/build.sh            # Docker image ikarosu-toolchain:latest (arm-none-eabi-gcc, CMake, Ninja), -Os
python3 firmware/tests/run_tests.py
```

Output in `firmware/build/`:

- `ikarosu-rc1.elf`, `.bin` and `.map`.
- `ikarosu-rc1-0.1.0-c1hj.rfb`: the container Topre's updater installs. `tools/pack_rfb.py` packs it with model
  tag `C1HJ####` and version `0A 00 00 01`. It also prints the E1 payload.

The build prints the flash and RAM it uses. The version string inside the image is
`ikarosu-rc1|C1HJ|bring-up|<VERSION>-<commit>`. Override the Topre version with `RC1_TOPRE_VERSION=0x0A0000xx`;
it can be at most A0.12, so that CONNECT can always reinstall stock.

`tools/pack_rfb.py --check FILE.rfb` checks a container's CRCs and footer.

Submodules (same commits as ikarosu): `third_party/tinyusb` at `dae3f9a366bfcddbf9dcf1b48d7500286a849539`
(0.21.0), `third_party/FreeRTOS-Kernel` at `89592801dd8b73329a7583719b7e3567b50910e5`.

## Tests

`tests/run_tests.py` runs three groups of checks:

1. **Host C tests** (`tests/host_core_test.c`): the vendor replies (01, 02, C1 blocks 0-4/190/191/zero blocks, C3,
   refusals including `C2 191`, E0 on battery / failed write / accepted / repeated), the journal and boot-record
   format (E0 record `00 00 01 00 … 00 03 FB`, checksum `0xFB`, torn slots, wrap), CRC-16/MCRF4XX and the LED
   patterns.
2. **Packer**: the all-FF test vector (inner `0xF0B8`, outer `0xDDEC`, 131,104 bytes), the footer, the E1 payload,
   and refusals for bad versions and vectors.
3. **Built image**, when `build/` exists: the vector table, the identity string, the sections inside the
   application region, and that the `.rfb` holds the `.bin`.

## Layout

```
platform/  startup, vector table, faults, clocks, GPIO/rails/LED, flash (E0 record only), hand-off, time/IWDG,
           hand-written STM32L433 register header, linker script
core/      vendor channel, journal/boot-record format, CRC-16/MCRF4XX, LED patterns (pure; host-tested)
usb/       descriptors, HID class driver for TinyUSB, USB glue, TinyUSB config and device-header stand-in
tools/     pack_rfb.py, fw_size.py, elf32.py
tests/     run_tests.py, host_core_test.c
```
