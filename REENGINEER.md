# Clean-room plan for the RC1

Status (2026-12-26): firmware 0.7.2 runs on our RC1 with features 1, 2, 4 and 5 (NKRO, Vial, ANSI mode, power and
Bluetooth). Feature 6 is not started, and the specs still have to catch up with 0.5.0-0.7.2 (`firmware/QUESTIONS.md`,
entries 51-85). Same method as
[ikarosu's REENGINEER.md](https://github.com/team-mirae/ikarosu/blob/main/REENGINEER.md), with one difference:
the protected source here is Topre's own A0.12 application (proprietary), as well as dmk.

## Roles

- **Spec writers** may read Topre's A0.12 image and its disassembly, the analysis in
  [openhhkb/analysis/realforce-rc1-jis](https://github.com/team-mirae/openhhkb/tree/main/analysis/realforce-rc1-jis),
  passthrough captures, read-only dumps, the manual and dmk (aroum, MIT). They write `docs/spec/` only.
- **Implementers** read only `docs/spec/`, ST's documents for the STM32L433 (RM0394, the datasheet, the Cortex-M4
  manuals), public datasheets of parts the specs name, and ikarosu's clean `firmware/` tree. They never read
  openhhkb's analysis, `*.rfb` files, dumps, disassembly, Topre binaries, dmk or dmk-derived code, and never share an
  agent or a context with a spec writer.
- Specs describe behaviour, timings, registers, pins and byte formats in prose and tables. They never quote
  disassembly or decompiled code. Where a spec is unsure, it says so under "Open questions"; implementers ask
  instead of guessing.

## Phases

1. **Evidence** (spec writers; nothing is sent to the keyboard). Static analysis of A0.12, the captures and the
   emulator (`openhhkb/tools/rc1-emu`).
2. **Specs** in `docs/spec/`, one file per area, each with test vectors and open questions.
3. **Clean-room implementation** in `firmware/`. The base comes first: the platform, scanning, the JIS keymap and
   Fn layer, wired USB, the status LED, the vendor channel and the hand-off to Topre's updater. Then the features,
   in this order (decided 2026-12-20):
   1. NKRO.
   2. Vial without a definition file (the definition is embedded, as in ikarosu's main build).
   3. Support in [ikarosu.teammirae.com](https://ikarosu.teammirae.com), the remap app in the ikarosu repo.
   4. US ANSI compatibility (ANSI mode on the JIS board; [docs/spec/ansi.md](docs/spec/ansi.md)). Done in 0.4.0.
   5. The rest: power and Bluetooth (no eco mode, see "Decided"). First slice: **battery level on request** (Fn + F10, one
      solid colour for 1 s: green ≥ 70 %, yellow 30-69 %, red < 30 %; read-only gauge access;
      [docs/spec/power.md](docs/spec/power.md) 4.5, [docs/spec/indicators.md](docs/spec/indicators.md) 5.1), done in
      0.5.0. Bluetooth: 0.6.0 and 0.6.1. Charging, battery operation and the power button: 0.7.0-0.7.2.
   6. [bada-tide](https://github.com/team-mirae/bada/blob/dev-latest/docs/bada-tide-v1.md) compatibility, low
      priority (added 2026-12-20). This is the keyboard side of bada-tide v1 on the vendor channel, as dmk's
      `HHKB_TIDE` does it on the Hybrid. An input method holds a RAM-only lease, receives the language keys as
      events and may take them out of the USB report while the lease holds. The lease fails open: when it runs out,
      nothing is taken and nothing stays behind in flash. bada-tide is our own protocol, so spec writers work from
      its document, not from dmk's code.
4. **Rollout** on the real RC1, one change per install, each with the user's OK, logged in
   `docs/hardware-log.md`:
   1. A0.12 repacked with one harmless byte changed, which proves the updater accepts a repacked image.
   2. A bring-up image that enumerates, shows the LED and hands off to the updater. A0.12 is then flashed back to
      prove the way back works from our code.
   3. Scanning, keys and calibration, then each feature above in order, one at a time.

## Decided

- **No eco mode** (2026-12-26, the user's call). The keyboard never switches itself off for being idle, whatever setting
  Topre's firmware stored. It is switched off with the power button, on battery and with USB power.
- **The power button only switches on and off** (2026-12-26, the user's call): a press switches on (green for 0.5 s,
  then a silent reconnect), a 2 s hold switches off, and a short press while on does nothing.
- **The LED is off unless the user needs to act or the keyboard is in a special temporary state** (2026-12-20,
  the user's call), such as ANSI mode. Every LED pattern in future specs follows this rule
  (`docs/spec/indicators.md` 1.1, 5.2). Two decisions of the same day apply it: the keyboard shows its battery
  only when asked (no low-battery alert, no automatic battery LEDs), and there is no charging indicator (USB
  plugged in means charging). The charging LED is a separate matter from whether the firmware enables the
  charger (`docs/spec/power.md` open question 12; answered on hardware 2026-12-26: it has to, and does from 0.7.0).

- **Topre's updater stays** (2026-12-20). It is at `0x08000000` and is never written. Our application lives where
  A0.12's does and must always be able to hand off to the updater, so `openrealforce firmware-flash` can put A0.12
  back.
- **No recovery step before the first custom install** (2026-12-20, the user's call). If an install fails, the
  fallback is opening the case for SWD/BOOT0.
- **Equivalence for intended behaviour, not for bugs**, as in ikarosu.
- **Version `A0.0n`** (2026-12-20). Our firmware reports `0A 00 00 0n` in `02` and in its `.rfb` footer: never newer
  than A0.12, so REALFORCE CONNECT will always install A0.12 over it (a second way back besides our CLI).
- **No physical second factor (no A S D F chord) on the RC1** (2026-12-20, the user's call). Anything that fails
  closed needs a way out; the RC1 has no DIP switch, so a stuck gate would need the case opened. Future decisions on
  this keyboard: nothing may fail closed in a way that only disassembly undoes (`docs/spec/vial.md` section 6).
- **Conservative scan rate** (2026-12-20, the user's call). Low latency is not a goal: one pass per 2 ms, never
  faster, with release confirmation (`docs/spec/ec-scan.md`, "Our scan rate"). This was first written as "no faster
  than A0.12" when A0.12 was thought to scan every 2 ms. The corrected emulator shows 4 ms, and the 2 ms pass stays
  (next entry).
- **Keep 0.3.2's feel** (2026-12-20, the user's call). 0.3.2 feels steadier and better to type on than stock, and
  that feel stays. The 2 ms scan, two consecutive reads to press and release confirmation are kept on purpose. The
  earlier actuation that came from 0.3.2's per-sample span learner stays as a named actuation bias, while the
  learners themselves go back to A0.12's 4 ms step (`docs/spec/calibration.md`, "ikarosu-rc1 feel").

## Side study: dmk on a virtual RC1

A separate agent ports aroum/dmk `dev` to the RC1 inside the emulator, to learn what dmk needs. That agent reads
dmk, so its report is input for spec writers only. Implementers never see it or its patches.
