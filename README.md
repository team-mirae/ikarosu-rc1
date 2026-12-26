<p align="center"><img src="docs/logo/ikarosu-rc1-icon.svg" width="150" alt="ikarosu-rc1"></p>

# イカロスRC1

**ikarosu-rc1** is a custom firmware for the **REALFORCE RC1** (JIS layout, `C1HJ`), the sibling of
[ikarosu](https://github.com/team-mirae/ikarosu) for the HHKB Professional HYBRID and
[ikarosu-studio](https://github.com/team-mirae/ikarosu-studio) for the HHKB Studio.

**Status:** works as a daily keyboard firmware on our own RC1 (version 0.7.3, 2026-12-26). It has been tested on that one
JIS keyboard only. The US RC1 (`C1HK`) is not supported. There are no ready-made downloads yet: build it yourself.

**Read [CAUTION.md](CAUTION.md) before installing anything.**

## What it does

- **USB**: every key at once (NKRO), media keys, Topre's own USB identity.
- **Bluetooth**: four slots, reconnects by itself, six keys at once.
- **Battery**: charging with Topre's temperature limits, typing unplugged, the power button. It never switches itself off
  for being idle.
- **[Vial](https://get.vial.today)**: remap keys with no definition file; the keymap is stored in the keyboard.
- **ANSI mode**: types the symbols printed on the JIS keycaps on a computer set to a US layout.
- **Way back**: Topre's updater is never touched, so the official A0.12 can be installed again.

Not in it: an eco mode (left out on purpose), Topre's keymaps and actuation settings from the keyboard, macros and
combos (Vial stores them, but they do nothing).

## Keys

| Keys | What they do |
|---|---|
| Fn + 1 to 4 | Bluetooth slot 1 to 4: connect, or pair if the slot is empty |
| Fn + 5 or Fn + 0 | USB (two green blinks) |
| Fn + P, then Fn + 1 to 4 | Pair a new device on that slot, **replacing its pairing** |
| Fn + Esc | Cancel pairing or connecting |
| Fn + P, then Fn + Delete | **Delete all pairings** |
| Fn + F9 | Show the output: blue blinks for the slot number, green for USB |
| Fn + F10 | Show the battery: green from 70 %, yellow from 30 %, red below |
| Fn + right Shift | ANSI mode (cyan blinks while on); any Fn press leaves it |
| Power button | A press switches on, holding it for 2 s switches off |

The LED is off in normal use. Slow blue blinks mean waiting to pair, fast ones connecting; the number of blinks is the
slot. Everything else, including the default keymap, is in [firmware/README.md](firmware/README.md).

## Build and install

You need Rust, Docker with the `ikarosu-toolchain` image that [ikarosu](https://github.com/team-mirae/ikarosu) uses, and
the submodules.

```sh
git submodule update --init firmware/third_party/tinyusb
cargo build --release --manifest-path cli/Cargo.toml
firmware/build.sh
cli/target/release/ikarosu-rc1 list                                              # read-only: which RC1 is connected
cli/target/release/ikarosu-rc1 flash firmware/build/ikarosu-rc1-0.7.3-c1hj.rfb
```

Back to stock, with your own copy of Topre's firmware:

```sh
cli/target/release/ikarosu-rc1 flash vendor/C1HJ_verA012.rfb
```

## CLI

[`ikarosu-rc1`](docs/cli.md) (`cli/`, Rust) lists RC1s, checks `.rfb` files, builds ikarosu-rc1, installs it or Topre's
official A0.12, and shows battery and charger state (`ikarosu-rc1 battery`). `IKAROSU_RC1_VIRTUAL=builtin` tries it on a
virtual RC1.

## How it is made

The firmware is a clean room: it is written from the specs in [docs/spec/](docs/spec/) by people and agents who have not
read Topre's firmware ([REENGINEER.md](REENGINEER.md)). Every install on real hardware is in
[docs/hardware-log.md](docs/hardware-log.md). Research on the RC1 lives in
[openhhkb/analysis/realforce-rc1-jis](https://github.com/team-mirae/openhhkb/tree/main/analysis/realforce-rc1-jis).

## License

[MIT](LICENSE).

## Logo

[docs/logo/](docs/logo/): the ikarosu melting keycap with a honeycomb cut into its top, after the RC1's honeycomb back
cover (light, dark and adaptive SVGs; PNGs from 16 to 1024 px) and the social preview image.
