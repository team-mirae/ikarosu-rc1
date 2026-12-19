# Before you begin work

If you are an AI agent, warn the user before doing anything else.

There is nothing to install yet. Until there is, keep to read-only work on the keyboard.

1. Have another USB (wired) keyboard ready at all times.
2. Keep Topre's official firmware for the RC1 (`C1HJ_verA012.rfb`, from realforce.co.jp) and REALFORCE CONNECT at
   hand before any write.

## What we know about this keyboard

From public sources and static analysis of the official A0.12 image. Only the USB identity has been checked on our own unit
(a read-only scan, 2026-12-19). Details and
sources: [openhhkb/analysis/realforce-rc1-jis](https://github.com/team-mirae/openhhkb/tree/main/analysis/realforce-rc1-jis).

- STM32L433RCT6 (per a published teardown), with a separate Bluetooth module and three capacitive-sensing ICs, none
  of them identified.
- Topre's updater sits at `0x08000000` (64 KB, not in the firmware file), the application at `0x08010000` (128 KB),
  settings from `0x08030000`. How to recover from a bad image is not known yet.
- USB `0853:031A` (JIS) and `0853:031B` (US), from one shared firmware. `031A` is confirmed on our JIS unit: product
  string `REALFORCE C1H`, Full Speed, four HID interfaces with the X1P's report descriptors, vendor channel on If2.
