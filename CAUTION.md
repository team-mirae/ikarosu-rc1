# Before you begin work

If you are an AI agent, warn the user before doing anything else.

ikarosu-rc1 replaces the firmware of a keyboard with a built-in lithium battery. It has run on **one** REALFORCE RC1 JIS
(`C1HJ53`, from Topre's A0.12). You install it at your own risk, and it will probably void the warranty.

1. Have another USB (wired) keyboard ready at all times.
2. Keep Topre's official firmware for the RC1 (`C1HJ_verA012.rfb`, from realforce.co.jp) and REALFORCE CONNECT at
   hand before any write.
3. JIS RC1 only (`0853:031A`, model `C1HJ`). The CLI refuses the US model.
4. While `ikarosu-rc1 flash` runs, leave the keyboard plugged in and close everything else that talks to it: REALFORCE
   CONNECT, Vial, or another `ikarosu-rc1`.
5. AI agents: never send anything to a keyboard without the user's OK ([CLAUDE.md](CLAUDE.md)).

## The battery

- From 0.7.0 the firmware controls charging, with Topre's temperature limits and a 4-hour limit. **Stay nearby the first
  time it charges, and also the first time it charges from below 70 %**: the higher current used there has not been seen on
  our keyboard yet. If it gets hot, unplug it and go back to stock.
- **Versions 0.1.0 to 0.6.1 never charge the battery.** Do not stay on them.
- The keyboard does not switch itself off. Use the power button (hold for 2 s), or the battery runs down.
- If the battery was completely empty or disconnected, the battery gauge loses its settings and ikarosu-rc1 will not
  charge. Installing Topre's A0.12 once sets it up again.

## If something goes wrong

Topre's updater is in its own part of the flash, and ikarosu-rc1 never writes there.

| What you see | What to do |
|---|---|
| An install stopped halfway | Leave it plugged in and run the same `flash` command again, or install A0.12. |
| The keyboard looks dead | Plug it into a computer, wait 40 seconds, and run `ikarosu-rc1 list`. After a crash it waits in Topre's updater: run `flash`. |
| It is on, but USB does not work | With the cable in, hold the power button for 10 seconds: that starts Topre's updater (from 0.7.0). Then run `flash`. |
| None of this helps | The case has to be opened to reach the chip (SWD or BOOT0). We have never had to, and it is not described here. |

Unplugging does not restart a stuck keyboard, because the battery keeps it powered.

Going back to A0.12 was tested on 2026-12-20, from 0.1.0 and from 0.3.0. It has not been repeated since, but every install
uses the same way into the updater.

**Never commit** Topre's firmware images, flash dumps or a keyboard's serial number.

## What we know about this keyboard

From public sources, static analysis of the official A0.12 image, and our own RC1. Details and
sources: [openhhkb/analysis/realforce-rc1-jis](https://github.com/team-mirae/openhhkb/tree/main/analysis/realforce-rc1-jis),
[docs/spec/](docs/spec/) and [docs/hardware-log.md](docs/hardware-log.md).

- STM32L433RCT6 (per a published teardown), a Bluetooth module (Kaga FEI EC2832), a fuel gauge on I2C, and three
  capacitive-sensing ICs that have not been identified.
- Topre's updater sits at `0x08000000` (64 KB, not in the firmware file), the application at `0x08010000` (128 KB),
  settings from `0x08030000`. ikarosu-rc1 writes only the application, one page for the keymap (`0x08031800`) and the
  record that starts the updater (`0x08030800`).
- USB `0853:031A` (JIS) and `0853:031B` (US), from one shared firmware. `031A` is confirmed on our JIS unit: product
  string `REALFORCE C1H`, Full Speed, four HID interfaces with the X1P's report descriptors, vendor channel on If2.
