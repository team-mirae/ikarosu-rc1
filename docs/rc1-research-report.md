# REALFORCE RC1 (JIS): research report for ikarosu-rc1

Research date: 2026-12-11. Built from [openhhkb/analysis/realforce-rc1-jis][rc1-analysis] plus public sources found
on the same day. **Nothing here has been read off our own RC1 yet.** "Verified" means openhhkb checked the bytes
itself; "stated" means the cited source says so; "inferred" is our own reading.

## Summary

The RC1 speaks the same Topre protocol as the HHKB Professional HYBRID and the REALFORCE X1P, but it does not run
the same microcontroller. Its STM32L433RCT6 (Cortex-M4F, 256 KB) replaces the STM32L072RBT6 (Cortex-M0+, 128 KB)
found in the HHKB HYBRID, the R3 and the R3S.

- **Shared, verified by us:** the `.rfb` container and its two CRC-16 values (same algorithm as the HHKB `.hfb`),
  the four USB HID report descriptors (byte-identical to the X1P's), and the vendor command framing (`AA AA`
  request, `55 55` reply, 64-byte reports) ([firmware analysis][rc1-fw], [CONNECT protocol][x1p-connect]).
- **Shared, stated by others:** the R3-generation memory map (`C0` to `C4`) ([FaKeFORCE][fakeforce],
  [toprelinux][toprelinux]) and Topre's 64 KB updater ahead of a `0x08010000` application ([ECK][eck]).
- **Different:** the MCU core and flash size, the key sensing (three dedicated ICs instead of analogue multiplexers
  into the MCU's ADC), and the Bluetooth path (no Bluetooth section in the RC1 firmware file).
- **Unknown:** the sensing ICs, the Bluetooth module, debug pads, and what the updater does after a firmware update
  starts.

For ikarosu-rc1 this means the update path and the protocol carry over from [ikarosu][ikarosu], but the scan code,
the Bluetooth link and the board pinout must be worked out again.

## Shared protocol and update path

Every layer from the USB descriptors to the firmware CRC matches the HHKB HYBRID or the X1P, so the tooling built
for ikarosu talks to the RC1 unchanged.

| Layer | RC1 | Matches | Basis |
|---|---|---|---|
| USB IDs | VID `0853`; PID `031A` (JIS), `031B` (US), picked at run time by one firmware | Topre VID; R3-generation PID range `0300` to `0330` | PIDs read from the A0.12 image, pairing inferred ([firmware analysis][rc1-fw]); `031A` seen on a C1HJ11 ([andrewzah.com][andrewzah]), `031B` on another RC1 ([realforce-rc1-led][rc1-led]); range stated by [toprelinux][toprelinux] |
| HID report descriptors | If0 boot keyboard, If1 NKRO + consumer, If2 vendor `0xFF00` 64 B, If3 mouse + vendor `0xFFC1` | X1P, byte for byte | Verified: all four found verbatim in the A0.12 image ([firmware analysis][rc1-fw], [X1P scan][x1p]) |
| Vendor framing | `AA AA cmd flag len data`, reply `55 55 cmd status`; report ID `0x12` over Bluetooth | X1P and HHKB HYBRID | Stated by [FaKeFORCE][fakeforce] and [realforce-rc1-led][rc1-led]; same framing CONNECT used on the real X1P ([CONNECT protocol][x1p-connect]) |
| Config memory map | ROM 192 × 32 B, RAM 161 × 32 B; `C0` to `C4`; `C0 01` commits RAM to flash | R3 generation and X1P | Stated by [FaKeFORCE][fakeforce] and [toprelinux][toprelinux] (`r3.py`); X1P live reads show the same map ([live reads][x1p-live]) |
| Firmware update | `E0` enter, `E1` size + CRC, `E2` 57-byte blocks, `E3` end | HHKB HYBRID and X1P | Verified against vrc1 with CONNECT ONLINE ([remap and flash][rc1-connect]); the real RC1 bootloader is untested |
| Image CRC | CRC-16, reflected `0x8408`, init `0xFFFF`, outer and inner | HHKB `.hfb` | Verified on `C1HJ_verA012.rfb` and `C1HK_verA012.rfb` ([firmware analysis][rc1-fw]) |
| Container | 128 KB app at `0x08010000`, then `FMT2`, model tag, version | HHKB `.hfb` holds 64 KB and keeps the tag inside; R3S `.rfb` uses a 32-byte trailer | Verified for the RC1 ([firmware analysis][rc1-fw]); R3S stated by [ECK][eck] (`docs/r3s-hardware.md`) |

The one layer that is not shared is the Bluetooth firmware: the HHKB `.hfb` carries an nRF52832 section, and the RC1
`.rfb` carries none ([firmware analysis][rc1-fw]). So CONNECT probably never updates the RC1's Bluetooth module
(inferred).

## Microcontroller evidence

The RC1 is the odd one out: every other Topre board with a known MCU uses an STM32L072RBT6, and the RC1 uses an
STM32L433RCT6. Both are STMicroelectronics low-power parts in LQFP64, so "same vendor and family line" holds, but
"same microcontroller" does not.

| Keyboard | Main MCU | Bluetooth | Key sensing | Basis |
|---|---|---|---|---|
| REALFORCE RC1 (`C1HJ`) | STM32L433RCT6, Cortex-M4F 80 MHz, 256 KB flash, 64 KB SRAM | Separate shielded module, part unknown | Three dedicated ICs on the matrix board, unidentified | Stated by the [Mynavi RC1 teardown][mynavi-rc1]; vector table, USB base and UID addresses verified as L43x ([firmware analysis][rc1-fw]) |
| HHKB Professional HYBRID (JIS) | STM32L072RBT6, Cortex-M0+, 128 KB flash, 6 KB data EEPROM | nRF52832 module: Kaga FEI EC2832 on the JIS board; dmk names Taiyo Yuden EYSHCNZWZ | Two 4051 multiplexers into the MCU's ADC | Board silkscreen photo ([hardware ID][hhkb-hw]); [aroum/dmk][dmk] |
| REALFORCE R3 (R3HC22, Bluetooth) | STM32L072RBT6 | Taiyo Yuden EYSHCNZWZ (nRF52832) | Electrodes on the keyboard board; ICs not named | Stated by [Mynavi 窓辺の小石(61)][mynavi-r3] |
| REALFORCE R3S (`R3SD13`, wired) | STM32L072RBT6, 32 MHz | None | Multiplexer into one ADC pin (PA4) | Stated by [ECK][eck] (`docs/r3s-hardware.md`, run on hardware) |
| REALFORCE X1P JP TKL | Not identified | None | Not identified | Only a USB scan and live reads so far ([X1P scan][x1p]) |

Where the evidence agrees: Topre ships one updater design across these boards (application at `0x08010000` behind a
64 KB updater), and the L433 and L072 both have ST's built-in DFU loader in system memory. Where it differs: the L433
has no data EEPROM, so the RC1 keeps settings in flash pages from `0x08030000`; its firmware talks over SPI1 and I2C2
and uses no UART; and the keys go through dedicated sensing ICs ([firmware analysis][rc1-fw]). The firmware still
references the ADC, which may serve the battery reading (inferred). Code written for the L072 boards ([ikarosu][ikarosu],
[ECK][eck], [dmk][dmk]) will not run on it without a port to the M4F and new drivers for the sensing ICs.

## RC1 hardware

The RC1 splits into a control board and a matrix board, and only the MCU on the control board has been named.

| Part | What is known | Basis |
|---|---|---|
| Control board | MCU, USB-C receptacle, Bluetooth module, power switch, battery connector, matrix connector, two unused connectors (the teardown author guesses one is for maintenance); four screws to the matrix board | Stated by [Mynavi][mynavi-rc1] and [KeebTalk][keebtalk-rc1] |
| Bluetooth module | Shielded can, top-left of the control board; Bluetooth 5.0, 4 pairing slots | Stated by [Mynavi][mynavi-rc1] and [PC Watch][pcwatch] |
| Likely Bluetooth part | A Taiyo Yuden EYSH-series module with an nRF52 inside, as on the R3 and HHKB HYBRID | Inferred from [Mynavi 窓辺の小石(61)][mynavi-r3] and the [Taiyo Yuden line-up][taiyo]; the can marking would settle it |
| Sensing ICs | Three dedicated ICs on the matrix board, plus an unexplained button on its left | Stated by [Mynavi][mynavi-rc1] |
| Host links | SPI1 and I2C2 only; no UART, no STM32 touch controller | Literals verified, link roles inferred ([firmware analysis][rc1-fw]) |
| Status LED | One RGB LED, software PWM on PC11, PC10, PC2 | Stated by [FaKeFORCE][fakeforce]; pin names inferred |
| Battery | 720 mAh Li-ion on a connector; Bluetooth stops without it | Stated by [ITmedia][itmedia] and [KeebTalk][keebtalk-rc1] |
| Case | Resin top case with moulded switch and 2u stabiliser housings, no steel plate; honeycomb back cover | Stated by [PC Watch][pcwatch], [Mynavi][mynavi-rc1] and [KeebTalk][keebtalk-rc1] |
| JIS vs US | Separate PCBs, one shared firmware | PCBs stated in a [KeebTalk][keebtalk-rc1] reply; firmware diff of 3 bytes verified ([firmware analysis][rc1-fw]) |

No FCC, 技適 (TELEC) or KC filing was found for the RC1 ([teardown and regulatory notes][rc1-teardown]). If its
Bluetooth module is pre-certified, a US unit's label may read "Contains FCC ID" with the module maker's grantee code,
not Topre's (inferred).

## Firmware image and flash map

Topre's latest RC1 firmware is A0.12 (2025-02-14), one unencrypted 128 KB application shared by the JIS and US
models ([Topre firmware page][topre-fw]). A0.11 came out on 2024-12-19.

| Flash range | Contents | Basis |
|---|---|---|
| `0x08000000` to `0x0800FFFF` | Topre's updater, 64 KB, not in the `.rfb` file; it receives `E0` to `E3` | Inferred from the app's link address and literals; the emulator shows the app has no update receiver ([vrc1][rc1-vrc1]) |
| `0x08010000` to `0x0802FFFF` | Application, 128 KB slot, about 97 KB used | Verified from `C1HJ_verA012.rfb` ([firmware analysis][rc1-fw]) |
| `0x08030000` to `0x0803FFFF` | Settings in 2 KB flash pages | Inferred from literals ([firmware analysis][rc1-fw]) |

- **File:** 131,104 B. Outer CRC, inner CRC, app image, then `FMT2`, model tag `C1HJ####` or `C1HK####`, version
  `0a 00 01 02`.
- **JIS vs US:** the two files differ in 3 bytes (outer CRC and the tag letter), so the layout is chosen at run time.
- **Do not commit** `.rfb` images, flash dumps or serial numbers ([CLAUDE.md](../CLAUDE.md)).

The closest documented recovery route comes from the R3S: [ECK][eck] installed a temporary image through Topre's own
updater that jumps into ST's DFU loader, backed up both banks, then restored stock. Whether the RC1's updater allows
the same, and where its BOOT0 and SWD pads are, is not known.

## Prior projects and tools

No open firmware exists for the RC1 or any Bluetooth REALFORCE. The nearest working ports run on the L072 boards.

| Project | Covers | Use for ikarosu-rc1 |
|---|---|---|
| [FaKeFORCE][fakeforce] | RC1 protocol memory map, static analysis of `C1HK_verA012.rfb` | The RC1's config map and LED trace |
| [realforce-rc1-led][rc1-led] | RC1 status LED command `0xA1`, tested on an RC1 | A safe, RAM-only command to test on the real board |
| [toprelinux][toprelinux] | R3-generation protocol, PID ranges, `.rfb` CRC | Reference client for the `C0` to `C4` commands |
| [ECK][eck] | Open firmware for the HHKB HYBRID and the R3S US TKL (USB) | R3S SWD pads, DFU entry through Topre's updater, EEPROM map |
| [aroum/dmk][dmk] | HHKB firmware; its `keyboards/hhkb_pro` README says R3 and newer are feasible but not built | Update-container handling, nRF52 section checks |
| [TopreRT][toprert] | Rapid trigger for the R3S and HHKB HYBRID; ST ROM DFU recovery on the R3S | Recovery precedent |
| [r3s-rapid-trigger][r3s-rt] | Patched R3SC31 image installed through Topre's updater | Shows the updater accepts modified images |
| [realforce-analog][rf-analog], [realforce_analog_inputs][gx1-analog] | Key-depth telemetry on the R3SD11 and GX1 | Compare with the RC1's per-key RAM blocks |
| [tomsmalley/strobe][strobe], [CommonSense][commonsense] | Topre capacitive sensing on custom controllers; CommonSense bypasses Topre's TP1684 chip | Background if the sensing ICs are ever replaced |
| [topre_pad][topre-pad], [split_EC][split-ec] | Topre-switch test boards, one from a REALFORCE 23U | Sensing circuit reference |
| [DeskthorityWiki-TopreECArchive][dt-archive] | Archive of the Deskthority wiki's Topre pages | Older Topre board and chip notes |

In openhhkb itself, `tools/rc1-emu` runs Topre's A0.12 application in an emulator, vrc1 answers like an RC1
([vrc1][rc1-vrc1]), and `openrealforce` has only been run against vrc1.

## Open questions and next steps

The biggest unknowns are the three sensing ICs and the updater's behaviour after `E0`; both decide whether
ikarosu-rc1 is a patch or a full port. Steps run from least to most risk, as in openhhkb's plan
([README][rc1-analysis]); nothing is written to the keyboard without the owner's OK ([CAUTION.md](../CAUTION.md)).

- [ ] Photograph the bottom label (SKU, revision, serial; keep the serial out of git).
- [x] Read-only USB scan to confirm PID `031A`, bcdDevice and the interface layout. Done 2026-12-19: `031A`,
  bcdDevice `0x0001`, four interfaces as in the X1P (openhhkb `analysis/realforce-rc1-jis/usb-scan-20261219.md`).
- [ ] Read-only queries (`02`, `C1`, `C3`) to settle ROM block `0xBF` and RAM 157 and dump the stock keymap.
- [ ] Passthrough capture of CONNECT with writes and `E0` to `E3` blocked.
- [ ] Disassemble the SPI1 and I2C2 drivers in A0.12 to fingerprint the sensing ICs and the Bluetooth module from
      their register traffic.
- [ ] Read the IC markings on the [Mynavi teardown][mynavi-rc1]'s full-size matrix-board photo (photo 04).
- [ ] Teardown: Bluetooth can marking, the three sensing ICs, SWD and BOOT0 pads (look for the 5-pad footprint seen on
      the HHKB and R3S).
- [ ] Only then, with the owner's OK: `openrealforce` against the real RC1, starting with `list`, `firmware-info` and
      `export`.

Still undocumented anywhere public: the sensing IC part numbers, the Bluetooth module part and its host protocol,
debug pads, the updater's recovery path, regulatory IDs, and any Topre patent describing the sensing circuit.

## Sources

Not opened for this report: the full-size Mynavi photos and Topre's RC1 manual PDF. The full source list for the RC1
is in openhhkb's [sources.md][rc1-sources].

- Internal: [openhhkb RC1 analysis][rc1-analysis] ([firmware analysis][rc1-fw], [vrc1][rc1-vrc1],
  [CONNECT ONLINE remap and flash][rc1-connect], [teardown and regulatory notes][rc1-teardown]),
  [X1P scan][x1p] ([CONNECT protocol][x1p-connect], [live reads][x1p-live]), [HHKB hardware ID][hhkb-hw]
- Topre: [RC1 series page][topre-series], [firmware A0.12][topre-fw]
- Teardowns: [Mynavi 窓辺の小石 190, RC1][mynavi-rc1], [Mynavi 窓辺の小石 61, R3HC22][mynavi-r3],
  [KeebTalk RC1][keebtalk-rc1], [KeebTalk R4][keebtalk-r4]
- Reviews: [PC Watch launch news][pcwatch], [ITmedia PC USER][itmedia], [andrewzah.com, RC1 on Linux][andrewzah]
- Modules: [Taiyo Yuden Bluetooth module line-up][taiyo]
- Projects: listed under Prior projects and tools.

[rc1-analysis]: https://github.com/team-mirae/openhhkb/tree/main/analysis/realforce-rc1-jis
[rc1-fw]: https://github.com/team-mirae/openhhkb/blob/main/analysis/realforce-rc1-jis/firmware-analysis.md
[rc1-vrc1]: https://github.com/team-mirae/openhhkb/blob/main/analysis/realforce-rc1-jis/vrc1.md
[rc1-connect]: https://github.com/team-mirae/openhhkb/blob/main/analysis/realforce-rc1-jis/connect-online-remap-and-flash-20261211.md
[rc1-teardown]: https://github.com/team-mirae/openhhkb/blob/main/analysis/realforce-rc1-jis/teardown-and-regulatory-notes.md
[rc1-sources]: https://github.com/team-mirae/openhhkb/blob/main/analysis/realforce-rc1-jis/sources.md
[x1p]: https://github.com/team-mirae/openhhkb/tree/main/analysis/realforce-x1p-jp-tkl
[x1p-connect]: https://github.com/team-mirae/openhhkb/blob/main/analysis/realforce-x1p-jp-tkl/connect-protocol.md
[x1p-live]: https://github.com/team-mirae/openhhkb/blob/main/analysis/realforce-x1p-jp-tkl/live-reads-20261211.md
[hhkb-hw]: https://github.com/team-mirae/openhhkb/blob/main/analysis/firmware/hardware-id.md
[ikarosu]: https://github.com/team-mirae/ikarosu
[topre-series]: https://www.realforce.co.jp/products/series_rc1.html
[topre-fw]: https://www.realforce.co.jp/en/support/download/firmware/keyboard_win/RC1/A012/
[mynavi-rc1]: https://news.mynavi.jp/article/pebble_in_the_window-190/
[mynavi-r3]: https://news.mynavi.jp/article/pebble_in_the_window-61/
[keebtalk-rc1]: https://www.keebtalk.com/t/realforce-rc1-c1hk13/21300
[keebtalk-r4]: https://www.keebtalk.com/t/realforce-r4-r4hd11-teardown/23658
[pcwatch]: https://pc.watch.impress.co.jp/docs/news/1630473.html
[itmedia]: https://www.itmedia.co.jp/pcuser/articles/2411/14/news150.html
[andrewzah]: https://andrewzah.com/blog/realforce-rc1-c1hj11.html
[taiyo]: https://www.farnell.com/datasheets/3060877.pdf
[fakeforce]: https://github.com/Cancer-of-Japan/FaKeFORCE-Mouse-Mode-and-Caps-Lock-LED-for-REALFORCE-RC1
[rc1-led]: https://github.com/ganondorofu/realforce-rc1-led
[toprelinux]: https://github.com/st0nie/toprelinux
[eck]: https://github.com/jlpoltrack/ECK
[dmk]: https://github.com/aroum/dmk
[toprert]: https://github.com/rocketman2654/TopreRT
[r3s-rt]: https://github.com/unagiattack/r3s-rapid-trigger
[rf-analog]: https://github.com/marcusenochs/realforce-analog
[gx1-analog]: https://github.com/EthanRao1000/realforce_analog_inputs
[strobe]: https://github.com/tomsmalley/strobe
[commonsense]: https://deskthority.net/viewtopic.php?p=422586
[topre-pad]: https://github.com/bsakatu/topre_pad
[split-ec]: https://github.com/bsakatu/split_EC
[dt-archive]: https://github.com/Microck/DeskthorityWiki-TopreECArchive
