# ikarosu-rc1 CLI

`ikarosu-rc1` installs firmware on the REALFORCE RC1 (JIS, `C1HJ`, USB `0853:031A`) without REALFORCE CONNECT:
ikarosu-rc1 builds, or your own copy of Topre's official `C1HJ_verA012.rfb` to return to stock. It also builds
ikarosu-rc1. It mirrors [ikarosu's CLI](https://github.com/team-mirae/ikarosu/blob/main/docs/cli.md). Source:
[`cli/src/`](../cli/src/).

```sh
cargo build --release --manifest-path cli/Cargo.toml     # -> cli/target/release/ikarosu-rc1
```

`build`, and the default official file of `check` and `flash` (`vendor/C1HJ_verA012.rfb`, git-ignored), find the
repository by searching upwards from the current directory for `REENGINEER.md` and `cli/Cargo.toml` (then from
where the binary was built).

| Command | What it does |
|---|---|
| `ikarosu-rc1 list` | Lists connected RC1s: model and version (from `02`), whether Topre's stock A0.12, ikarosu-rc1 (`A0.0n`) or something else runs, the **unit number** if ROM block 2 carries one, application or Topre's updater. Read-only: sends only `01`, `02` and `C1` to an RC1 JIS. A US RC1 (`0853:031B`) and other Topre devices are listed as unsupported and get nothing. |
| `ikarosu-rc1 battery [--target <unit>]` | Battery level, current, temperature, charger state and the Bluetooth output of a keyboard running ikarosu-rc1 0.7.0 or later. Read-only: `C3` block 200 besides what `list` sends; nothing is asked of stock firmware. |
| `ikarosu-rc1 flash <file> [--target <unit>] [--yes \| --ignore-warnings] [--official <file>]` | Installs a `.rfb`. Back to stock: `ikarosu-rc1 flash vendor/C1HJ_verA012.rfb`. |
| `ikarosu-rc1 check <file> [--official <file>]` | Runs `flash`'s container checks on the file only (no keyboard, nothing sent): Topre's official A0.12, an A0.12 repack, an ikarosu-rc1 build or unknown, and the application bytes used of 128 KiB. |
| `ikarosu-rc1 build [--version <commit\|tag\|number>]` | Builds ikarosu-rc1 (below). Sends nothing to a keyboard. |
| `remap`, `reset-keymap` | Later, once the firmware has Vial ([spec/vial.md](spec/vial.md)), as in ikarosu. |

## Which file is which

By its SHA-256 and its version (the 4 bytes in the `.rfb` footer and in the `02` reply):

- **Topre's official A0.12:** SHA-256 `c959500a…ba78028` (`OFFICIAL_A012_SHA256` in `cli/src/rfb.rs`).
- **ikarosu-rc1:** version `0A 00 00 0n`, printed `A0.0n` ([REENGINEER.md](../REENGINEER.md), "Version A0.0n"):
  never newer than A0.12, so REALFORCE CONNECT will always install A0.12 over it, a second way back.
- **A0.12 repack:** version A0.12 but not Topre's file; with the official file at hand, `check` counts the changed
  application bytes (the rollout's first step, a repack with one harmless byte changed).
- Anything else is **unknown**.

## `build`

Runs `firmware/build.sh`, which builds in the `ikarosu-toolchain` Docker image as ikarosu's does and leaves
`firmware/build/ikarosu-rc1-<version>-c1hj.rfb`. The result is checked like `check` and must be an ikarosu-rc1
build (version `A0.0n`); it is copied to `build/ikarosu-rc1-<A0.0n>-<commit>-c1hj.rfb` (`-dirty` added for a
working tree with changes to tracked files), the application bytes used are printed, and so is the `flash`
command. Without `firmware/build.sh` (no firmware yet, or a version from before it), `build` says so and stops.

- **Version:** a commit, a tag, or a version number (tried as given, then as the tag `v<number>`). Omitted: the
  working tree as it is, built in place.
- **Another version** is cloned locally into `build/worktrees/<commit>` (objects hardlinked, not a `git worktree`:
  the build runs in Docker with only the checkout mounted). Every submodule that version pins and the main checkout
  has initialized is cloned from the local submodule stores at that version's pin, `vendor/` is symlinked in, and
  that version's own `firmware/build.sh` runs. The clone is removed afterwards.

## Targeting

The RC1 has no USB serial number. `list` shows a **unit number** when ROM block 2 (`C1` 2, factory data) holds
one as text: its first run of at least four letters, digits or `-`. The rest of that block is private
([spec/flash-layout.md](spec/flash-layout.md)) and is never printed; the CLI writes the unit number to no file.

- One RC1 JIS connected: `flash` uses it; `--target` is optional (if given, it must match).
- Several: `--target <unit>` is required, and only the keyboard reporting it is touched. Keyboards seen before the
  install are never candidates for the updater or for the application coming back, so a second RC1 is never sent
  anything.
- Topre's updater doesn't serve ROM reads, so it has no unit number: run `flash` without `--target`, with only that
  RC1 connected.

`list` and `flash` open every HID interface on VID `0853` with usage page `0xFF00` (interface 2, the vendor
channel) and speak only to PID `031A`.

## What `flash` checks

**Errors** (never overridable):

- not a 131,104-byte RC1 container, no `FMT2` footer, the last 4 footer bytes not FF, outer or inner CRC wrong
  (CRC-16/MCRF4XX);
- model tag not `C1HJ####` (`C1HK####` is the US RC1's: refused);
- a version starting with `B` (how Topre's updater identifies itself);
- the application's vector table: initial stack pointer not in SRAM (0x20000000-0x20010000), reset vector not a
  Thumb address inside 0x08010000-0x0802FFFF (a blank or misplaced image fails this);
- the target is a US RC1 (`0853:031B`) or another Topre device, or its `02` model doesn't start with the file's tag;
- `--official` given but not Topre's file (SHA-256).

**Warnings:** listed, then you type `yes` to go on. `--yes` (same as `--ignore-warnings`) accepts them without
asking; without a terminal and without the flag, `flash` refuses.

- not Topre's official firmware (SHA-256 differs from `C1HJ_verA012.rfb`): every ikarosu-rc1 build;
- an A0.12 repack (application bytes changed);
- neither the official A0.12 nor an ikarosu-rc1 build;
- a version newer than A0.12 (CONNECT then won't put A0.12 back), or one that doesn't start with `A`.

Topre's official file installs without questions.

## The update

openrealforce's `firmware-flash` (openhhkb, CC0), the sequence that re-flashed A0.12 on our RC1 on 2026-12-20
([spec/updater-handoff.md](spec/updater-handoff.md)):

1. `01 00`, `02` (model must start with `C1HJ`), `C1` 0. If the application answers, `E0`; it resets into Topre's
   updater about 5 s later, and `flash` waits up to 15 s for it to leave the bus. If `C1` 0 doesn't answer, the
   updater is already running (an install that stopped): no `E0`.
2. Up to 30 s for Topre's updater: a new vendor interface on `0853:031A` (where the RC1's updater stays) or on a
   Topre PID no model claims. Exactly one candidate, or nothing is sent.
3. `E1` (stream size and CRC, LE32 each), `E2` × 2,301 (block number LE16 + 57 bytes; the reply must echo the
   block number), `E3`.
4. Up to 15 s for the updater to leave, then up to 60 s for the application: `C1` 0 and `02` answering. `flash`
   prints what came back and fails if its version isn't the file's.

If an install stops after `E0`, the keyboard stays in Topre's updater (it is never written; [REENGINEER.md](../REENGINEER.md)).
The RC1 has a built-in battery, so unplugging doesn't restart it: leave it plugged in and run the same `flash`
again (with the official file to go back to stock). REALFORCE CONNECT's manual update is the other way back.

Like ikarosu's, this CLI doesn't hold the Mac awake during a transfer: it is 2,301 short round trips.

## Trying it without a keyboard

`IKAROSU_RC1_VIRTUAL` replaces USB (hidapi isn't opened):

- `builtin`, `builtin:updater`, `builtin:ikarosu`: an in-process RC1 (`cli/src/virt.rs`) running A0.12, Topre's
  updater or ikarosu-rc1 A0.01. It answers as the specs say, `E0` re-enumerates it into the updater, the updater
  checks the image as the spec's model does and restarts into it. Time is simulated.
- any other value: a command speaking openrealforce's virtual-keyboard protocol, e.g.
  `IKAROSU_RC1_VIRTUAL="python3 ../openhhkb/tools/responder/pipe.py realforce-rc1-jis --fast"`.

```sh
IKAROSU_RC1_VIRTUAL=builtin ikarosu-rc1 list
IKAROSU_RC1_VIRTUAL=builtin:ikarosu ikarosu-rc1 flash vendor/C1HJ_verA012.rfb
```

`cargo test --manifest-path cli/Cargo.toml` runs the container tests (the spec's all-FF vector; Topre's file's
vectors when `vendor/` has it) and the whole flash sequence against the fake, with faults: a slow reset, `E0`
without a reset, `E1` refused, a wrong `E2` echo, a corrupt image refused at `E3`, an application that never comes
back, a second RC1, a US RC1 and a wrong model.
