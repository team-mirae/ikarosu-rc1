# ikarosu-rc1 firmware: 0.7.3, charging, battery operation and the power button

Clean-room firmware for the REALFORCE RC1 JIS (`C1HJ`, STM32L433RC), written only from `docs/spec/` (see
[REENGINEER.md](../REENGINEER.md)). 0.3.0 builds on 0.2.0, which types on our RC1 (`docs/hardware-log.md`). It keeps
everything 0.2.0 does (USB identity, Topre's four interfaces, vendor channel and C1 map, E0 hand-off, watchdog and
safety net, scan and calibration, NKRO) and adds **Vial** (feature 2): a fifth interface, the embedded definition,
no unlock gate, and the keymap stored in flash and used for typing. 0.4.0 adds **ANSI compatibility mode**
(feature 4, `ansi.md`): Fn + right Shift makes a US-layout host type the JIS keycaps' symbols. 0.5.0 adds the
**battery check** (feature 5, first slice): Fn + F10 shows the level on the LED for 1 s. 0.6.0 adds
**Bluetooth** (second slice): four slots, pairing, keyboard and media keys. 0.7.0 adds **charging** and **running on battery**
(third slice): power button and idle sleep. 0.3.3 keeps 0.3.2's feel on purpose (calibration.md "ikarosu-rc1 feel"): the rest and span learners now run once per
4 ms learner step, as A0.12's, instead of on every 2 ms sample (0.3.2's bug), and the earlier actuation that bug gave
is back as a named actuation bias (B = 42 per mille of the span).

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
- **Power**: with USB power (PC6 low), or after a press of the power button, the image runs the power-up rail sequence,
  switches to 80 MHz and starts the scan, plus USB when USB power is there. On battery it starts "off": rails in their
  power-down state, STOP2. Powering off and plugging in are both a reset.
- **EC scan** (`ec-scan.md`): TIM7 at 8 kHz, one sense-channel slot per interrupt, so one pass of 16 slots every
  **2.000 ms, never faster** (calibration.md F1; A0.12 takes 4 ms). Each populated cell: select the channel,
  strobe its drive line, settle 1 us, one ADC1 conversion on PC3. The status LED's red and blue channels are
  blanked during every slot; the LED shows its colour between slots.
- **Calibration** (`calibration.md`): rest and span learners, P1-P7 from the identity page (bytes 128-143; stock
  values when the flag is not 0x01), the actuation point of every key from the active APC map, its points and the
  per-key point indices in Topre's settings bank (the bank A0.12 would load; stock APC3 = 2.2 mm when both banks
  are invalid), hysteresis P3 = 20. The learners run only on **learner steps**, every second pass (one per 4 ms
  of pass time, per key), so rest snaps 120 ms after start-up, drifts 1 count per 336 ms, and spans match A0.12's.
  **Actuation bias** (F4): the threshold uses s_eff = max(P6, span - floor(span x 42 / 1000)); the learners and C3
  word 3 keep the learned span, and a cold key (span 1400) actuates exactly as on stock. **Edge confirmation**
  (F2, F3): a press needs two consecutive passes decided pressed (A0.12: one), a release two (as A0.12). A one-pass
  dip in the middle of a press does not double the key.
- **Keys** (`keys.md`, `matrix-map.md`): the keymap in RAM, loaded from the Vial store, else the defaults: keys.md 4
  with 4.0's changes (the user's layout, which wins over A0.12's factory map): left of A Ctrl, Caps Lock where
  keys.md 4.0 puts it, right Ctrl and the bottom-left Fn both Fn, the language keys Mac eisuu / Space / Mac kana /
  PC kana; Fn + F6/F7/F8 mute and volume, Fn + arrows Home/PgUp/PgDn/End, Fn + 5 and Fn + 0 USB, Fn + ¥ play/pause,
  Fn + A/S/D/F the HHKB media keys (volume down, volume up, mute, eject). Topre functions without a v1 meaning do
  nothing. Codes are resolved at press, so releasing Fn first still releases the key. Modified keys (`LSFT(kc)`,
  keys.md 7.2): the Shift state is derived from what is held, a modified key ends on the next usage press, and a
  gap report goes out when its usage is already down.
- **ANSI mode** (`ansi.md`, `core/ansi.c`, `core/keys.c`): `0x7E00` (Vial "ANSI"; default layer 1 index 56, so
  Fn + right Shift) turns it on; Esc, 半角/全角, 英数, かな, PC かな, 変換, 無変換, right Shift and MO(1) turn it
  off at their press. While on, layer 3 (the stored ANSI layer, ansi.md 4: ^ ¥ @ [ : ] ろ) is active and left
  Shift + a symbol key is translated by ansi.md 5.2's fixed table (kept, lifted or empty), with left Shift derived
  (hidden while a lifted key is live) and the lifted key ended by the next press. Not translated under Ctrl, Alt
  or GUI. Off at every start; survives suspend, bus reset and protocol changes. Same reports in NKRO and boot.
- **Charging** (`power.md` 9, `core/charger.c`): A0.12's state machine on PC9 (enable) and PC7 (current), from one gauge
  reading a second. Starts only at 10-35 °C, stops above 39 °C, at 4 °C and below, and when full (below 1.6 mA);
  charges again at 97 %. Stricter than A0.12: no charging without a valid gauge reading (three misses stop it), and it
  stops until USB is unplugged after 4 hours or when the current ends before the battery is full. Measured on our RC1
  (2026-12-26): +119 mA with PC9 high and PC7 low; the higher current (PC7 high, below 70 %) has not been seen yet.
  `ikarosu-rc1 battery` shows current and temperature over USB (`C3` block 200, `core/power_status.h`).
- **On battery** (`power.md` 5-8, `platform/power.c`, `core/button.c`):
  - **Unplug** while typing over Bluetooth: it goes on, USB is switched off. Unplug while typing over USB: it powers off.
  - **Plug in**: a reset into USB mode; Bluetooth, if it was in use, reconnects by itself after a few seconds.
  - **Power button**: off, a press turns it on and connects to the last Bluetooth slot (none known: slot 1, asked first
    whether it is bonded), with green for 0.5 s and no blue blinks while it reconnects. Held for 2 s it shows yellow for
    1.5 s and switches off. It does nothing else: a short press while on is ignored (0.7.2).
  - **With USB power the button works too** (0.7.1): off means no keys, Bluetooth idle and the LED off, while USB stays
    connected and charging goes on. A press switches it on again with the output it had. Plugging in always starts on.
  - **It never switches itself off for being idle** (REENGINEER.md, no eco mode). Without a link for 60 s the module goes
    idle, and any key reconnects.
  - **Idle**: after 3 s without a key it sleeps in 20 ms steps with the sensing supply off and looks at every key in
    between, so the first key after a pause may take about 25 ms longer.
  - **Off** is STOP2 with the rails down; the watchdog still resets it every 32 s, so plugging in always wakes it. The last slot is kept in an RTC backup register, not in flash.
- **Battery check** (`power.md` 4.5, `indicators.md` 5.1, `core/gauge.c`): `0x7E0A` (Vial "Battery"; default layer 1
  index 120, so Fn + F10) reads the fuel gauge (I2C2, PB13/PB14, address 0x36) at each press and flashes one solid
  colour for 1000 ms: green from 70 %, yellow from 30 %, red below. The gauge is only read, never written, and only
  on a press. Gauge reset, not ready or not answering (2 ms limit): nothing is shown. Works on USB power
  and on battery.
- **Bluetooth** (`bluetooth.md`, `core/bt_radio.c`, `platform/bt.c`): the module on SPI1 (312.5 kHz, mode 3) stays off
  until the first Bluetooth key on USB power. Nothing about Bluetooth is written to flash (the module keeps its own
  pairings).
  - **Fn + 1-4** (`7E02`-`7E05`): connect to that slot if the module says it is bonded, else pair on it. **Fn + P**
    (`7E06`) then Fn + 1-4: pair on that slot, replacing what it holds. **Fn + Esc** (`7E07`): cancel, back to the last
    output. **Fn + Delete** (`7E08`), only in pairing mode: delete **all** pairings. **Fn + F9** (`7E09`): show the
    output on the LED. **Fn + 5 / Fn + 0** (`7E01`): USB.
  - From the moment a slot is chosen USB sees every key released, and keys go to the module only. While it waits
    for a host they serve to type a pairing code (0.6.1; 0.6.0 dropped them). Once connected the 8-byte boot report (six keys) and the media keys go out, one frame per ms. Typing over Bluetooth does not wake a
    sleeping USB host.
  - **With USB power it always falls back to USB**: 180 s in pairing mode, 60 s of waiting (from the last key typed) or connecting (a lost link reconnects by
    itself for 60 s), a module that does not start (three tries) or keeps READY low for 1 s. On battery the same cases
    end as under "On battery".
  - The battery level goes to the host at every new link and when it changes (read once a second on USB power, once a
    minute on battery); 100 when charging has finished.
- **USB**: `0853:031A`, "Topre" / "REALFORCE C1H". Interfaces 0-3 match A0.12 except one byte: with NKRO
  (feature 1, the default build) interface 1's report descriptor offset 31 is `02` (`usb.md` 5). Vial (feature 2,
  the default build) appends interface 4 and the serial-number string `vial:f64c2b3c`:
  - 0: boot keyboard, 8 bytes; boot or report protocol as the host selects (`SET_PROTOCOL`)
  - 1: NKRO keyboard (report ID 1, 31 bytes) + consumer (report ID 2, 4 bytes)
  - 2: Topre vendor channel
  - 3: mouse (never sends)
  - 4: Vial raw HID (usage page FF60, usage 61), 32-byte reports, IN `0x86`, OUT `0x07` with a 64-byte buffer

  In report protocol keys go to interface 1 as a bitmap (every held key reaches the host); in boot protocol they
  go to interface 0 (six slots, the oldest evicted). A protocol switch resyncs both interfaces. GET_REPORT returns
  the current state. Suspend: no reports; a key press while suspended with remote wakeup armed signals RESUME.
- **Vial** (interface 4, `vial.md`): VIA protocol 9, Vial protocol 6, the embedded LZMA definition (`vial/vial.json`,
  generated into the build at build time). **No unlock gate** (vial.md 6): unlock status reports unlocked with no
  keys, every write is accepted; the matrix-state request (`02 03`) is refused. 4 layers of 16-bit keycodes,
  stored as Vial sends them; 8 combos and 64 bytes of macros stored but never played. Every request gets one reply.
- **Vial store** (vial.md 7): flash page 99 (`0x08031800`), two 1 KiB slots with magic, generation and CRC-32. A
  save runs 500 ms after the last change, into the slot that is not current (erasing the page first when needed),
  CRC last, read back and verified. At boot the valid slot with the higher generation is loaded over the
  defaults; with none, the defaults. Every save writes keymap revision `03` at slot offset `0x330`; a slot with
  revision `FF` (saved by 0.3.x) gets the default ANSI layer if its layer 3 is all transparent, and `7E00` at layer
  1 index 56 if that is transparent and no key has `7E00`, in RAM only (vial.md 7.3); a slot with `FF` or `01` (0.4.0) then gets `7E0A` at layer 1 index 120
  if that is `0000` and no key has `7E0A`, also in RAM only; a slot older than `03` gets
  the Bluetooth keys `7E02`-`7E09` the same way, each on its own. `0A` (reset keymap) restores
  the defaults, ANSI layer and entry key included, and schedules a save. Page 99 and
  the E0 record in page 97 are the only flash the image writes; a double ECC error in either zeroes the bad double
  word and resets. **The keymap the keys use is the stored one.**
- **Vendor channel** (interface 2, `vendor-protocol.md` v1 set):
  - `01` session.
  - `02`: model plus the Topre version A0.0E (`0A 00 00 0E`). The model is identity bytes 0-7 when bytes 0-2 are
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
  - A USB host talks to the keyboard but does not configure it within 20 s, with USB as the output. A charger never
    talks, so plugging into one no longer ends in the updater (it did up to 0.6.1).
  - **The power button held for 10 s with USB power** (0.7.0): the way back that does not depend on USB working.
  - A fault or unexpected interrupt happens, also on battery: the keyboard then looks dead until it is plugged into a
    computer and `ikarosu-rc1 flash` is run.
  - The previous reset was the watchdog's (IWDG, 4 s, fed from the main loop).
- **Structure**: a bare super-loop with no RTOS. The scan runs in TIM7's interrupt; the main loop takes each
  finished pass, runs the calibration, the key engine and the report queue, and TinyUSB (`tud_task`); the CPU
  sleeps (WFI) between interrupts. FreeRTOS-Kernel is a submodule, kept for parity with ikarosu, but this image
  does not build it.

## LED pattern (status LED, PB11 red / PB10 green / PB2 blue)

| State | Pattern |
|---|---|
| USB power, waiting for the host to configure us (0.7.0: only once a host has talked to us, not on a charger) | magenta (red + blue), 250 ms on / 250 ms off |
| Configured by the host (0.3.1 and later) | off: no running heartbeat (indicators.md 5; 0.2.0 and 0.3.0 blinked green-blue-blue every 2 s) |
| E0 accepted, hand-off pending (and during the emergency hand-off) | solid white |
| Switched to USB (0.7.3): Fn + 5, Fn + 0, or Bluetooth gave up | two green blinks, 250/250 ms |
| Switched on with the button (0.7.2) | solid green for 0.5 s; the reconnect that follows shows nothing |
| Switching off with the button (0.7.0; 0.7.1 also with USB power) | solid yellow for 1.5 s |
| Battery check (0.5.0; covers everything but the hand-off) | solid green (≥ 70 %), yellow (30-69 %) or red (< 30 %) for 1 s |
| Slot check, Fn + F9 (0.6.0) | Bluetooth slot n: n blue blinks, 250/250 ms; USB: green for 2.2 s |
| Pairing mode (0.6.0) | blue, 1.5 s on / 1.5 s off |
| Waiting for a new host on slot n (0.6.0) | n blue blinks of 500/500 ms, then 1.5 s off, repeated |
| Connecting to slot n (0.6.0) | n fast blue blinks of 100/100 ms, then 0.3 s off, repeated; off once connected |
| ANSI mode on (0.4.0, lowest priority; any pattern above replaces it) | cyan (green + blue), 1 s on / 1 s off, restarting at each entry and after resume |
| USB suspended with USB as the output, or powered off | off |

Waiting for the host (magenta 2 Hz) cannot be mistaken for stock A0.12, which never blinks magenta. Once configured
the LED is fully off, as in stock use, unless ANSI mode is on: a mode that changes what the keys type shows cyan.

## Build

```sh
firmware/build.sh            # Docker image ikarosu-toolchain:latest (arm-none-eabi-gcc, CMake, Ninja), -Os
python3 firmware/tests/run_tests.py
```

Output in `firmware/build/`:

- `ikarosu-rc1.elf`, `.bin` and `.map`.
- `ikarosu-rc1-0.7.3-c1hj.rfb`: the container Topre's updater installs. `tools/pack_rfb.py` packs it with model
  tag `C1HJ####` and version `0A 00 00 0E` (A0.0E). It also prints the E1 payload.

The build prints the flash and RAM it uses. 0.7.3 (Vial and NKRO, the default): **flash 32,856 of 131,072 bytes
(25.1 %), RAM 9,260 of 65,536 bytes static** (.data 40, .bss 9,220), main stack 56,276 bytes with a 4,096 reserve.
`RC1_VIAL=0`: flash 20,364 (0.3.0 figure), RAM 6,332. The embedded definition is 588 bytes of LZMA (1,678 bytes of JSON), keyboard
ID `07c0b99d0fde61ac`. The version string inside the image is
`ikarosu-rc1|C1HJ|vial|<VERSION>-<commit>` (`typing` when `RC1_VIAL=0`). Override the Topre version with
`RC1_TOPRE_VERSION=0x0A0000xx`; it can be at most A0.12, so that CONNECT can always reinstall stock.
Build switches: `RC1_VIAL=0` leaves out the Vial interface (needs `RC1_NKRO=1`); `RC1_NKRO=0 RC1_VIAL=0` builds the
stock descriptors.

`tools/pack_rfb.py --check FILE.rfb` checks a container's CRCs and footer.

Submodules (same commits as ikarosu): `third_party/tinyusb` at `dae3f9a366bfcddbf9dcf1b48d7500286a849539`
(0.21.0), `third_party/FreeRTOS-Kernel` at `89592801dd8b73329a7583719b7e3567b50910e5`.

## Tests

`tests/run_tests.py` runs ten groups of checks (0.7.3: 170 + 153 + 273 + 131 + 109 + 51 + 126 C checks plus the Python checks, all
passing):

1. **Host core tests** (`tests/host_core_test.c`): the vendor replies (01, 02 with the Topre version, C1 model
   rule, C3, refusals including `C2 191`, E0 on battery / failed write / accepted / repeated), **every row of
   flash-layout.md "ROM block vectors"** (blocks 0-9, 40, 45-56, 64, 80, 100, 133, 138, 177, 180, 190, 191, `02`)
   and its variants (bad or blank identity page, bank choice by sequence number and CRC, small-journal views,
   absent boot record), all 256 blocks answering 32 bytes; the calibration inputs read from the identity page and
   the bank, with their guards; the journal and boot-record format (E0 record `00 01 00 00 ... 00 03 FF`,
   checksum `0xFB`, torn slots, wrap), CRC-16/MCRF4XX and the LED patterns, including ANSI mode's cyan blink and
   its priority (ansi.md V39, V40, V42, V23).
2. **Host keys tests** (`tests/host_keys_test.c`, with `tests/scan_io.h` as a register model of GPIOA/B/C and
   ADC1): the scan sequence, calibration.md's test vectors (1-14: A0.12's rules at 4 ms, learner steps at 2 ms,
   vector 9's span table at both rates, F2-F4 and the actuation bias on a learned span of 2119), the default keymaps (keys.md 4 with 4.0's changes:
   left of A is Ctrl, right Ctrl is a second Fn, the language keys, Fn + 5 / Fn + 0 USB, Fn + ¥ play/pause, Fn +
   A/S/D/F the HHKB media keys), NKRO / boot / consumer reports, the report pipeline and a replayed fast-typing
   sequence with a mid-press dip.
3. **Host ANSI tests** (`tests/host_ansi_test.c`, through the real report pipeline in both NKRO and boot
   protocol, byte for byte): every key-engine vector of ansi.md 11.2 (V1-V29), the key side of 11.3 (V32-V35,
   edits during a press) and 11.4 (V41-V44), the 5.2 table and the exit codes.
4. **Host Vial tests** (`tests/host_vial_test.c`, a RAM model of flash page 99): every request in vial.md's test
   vectors (protocol 9, layers, get/set keycode, Vial protocol and keyboard ID, definition size and pages, unlock
   status/start/poll answering "unlocked" with no request, matrix state `02 03` refused, `FE 0D` combos,
   macros, buffer get/set, unknown commands), keymap reset (`0A`), the store (save delay, a save per change, both
   slots, the higher generation winning, CRC refusing a flipped bit, a torn write at every stage leaving the
   older slot, erase failure, generation FFFFFFFF never valid), 200 requests in a row giving 200 replies, and the built
   descriptors (five interfaces, endpoints 0x86 / 0x07 64 bytes, serial `vial:f64c2b3c`); ansi.md 11.3 (V30-V38:
   the ANSI layer and entry key, `0A`, the revision byte, the RAM-only upgrade of 0.3.x slots), the same for 0.5.0's
   battery key, and the 0.5.0 definition's size and keyboard ID.
5. **Host battery tests** (`tests/host_battery_test.c`, with `tests/gauge_io.h` as a model of I2C2 and the gauge):
   power.md 11's level vectors, POR, DNR, NACKs, a held bus, bus errors and recovery, that nothing is ever written to
   the gauge, indicators.md 7's LED vectors, and the battery key with and without ANSI mode.
6. **Host radio tests** (`tests/host_radio_test.c`, with `tests/bt_io.h` as a model of the module): bring-up and its
   failures, bluetooth.md 9's frames, pairing, connecting, reconnecting, every fallback to USB, the shutdown, what USB
   and the radio each see when the output changes, and the LED patterns.
7. **Host power tests** (`tests/host_power_test.c`): every limit of the charger, and the power button's presses and holds.
8. **Vial definition**: the generator's output decompresses to `vial/vial.json`, the size matches
   `VIAL_DEFINITION_SIZE`, the keyboard ID is the first 8 bytes of the compact JSON's MD5, matrix 8 x 16, the
   eleven custom keycodes.
9. **Packer**: the all-FF test vector (inner `0xF0B8`, outer `0xDDEC`, 131,104 bytes), the footer, the E1
   payload, and refusals for bad versions and vectors.
10. **Built image**, when `build/` exists: the vector table (including USB and TIM7), the identity string, the
   E1 payload, all sections inside the application region, and that the `.rfb` holds the `.bin`.

## Layout

```
platform/  startup, vector table, faults, clocks, GPIO/rails/LED, the EC scan (TIM7 + ADC1), I2C2 access, the Bluetooth module's SPI and pins, power-off and idle sleep, flash (E0 record and
           the Vial page only), hand-off, time/IWDG, hand-written STM32L433 register header, linker script
core/      matrix and keymap tables (defaults and the RAM keymap), scan sequence, calibration, key engine, ANSI
           mode's tables (ansi.c), battery gauge (gauge.c), Bluetooth (bt_radio.c), charging (charger.c), power button (button.c), report pipeline, Topre's settings area read-only (ROM blocks, bank choice), vendor channel, journal/boot-record
           format, CRC-16/MCRF4XX, LED patterns, main loop (all but main.c pure and host-tested)
vial/      vial.json (the definition source), gen_vial_definition.py, the VIA/Vial command handler (vial.c) and the
           keymap store in flash page 99 (vial_store.c)
usb/       descriptors, HID class driver for TinyUSB, USB glue, TinyUSB config and device-header stand-in
tools/     pack_rfb.py, fw_size.py, elf32.py
tests/     run_tests.py, host_core_test.c, host_keys_test.c, host_ansi_test.c, host_vial_test.c, host_battery_test.c,
           host_radio_test.c, host_power_test.c, scan_io.h, gauge_io.h and bt_io.h (hardware models)
```
