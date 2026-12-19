# ikarosu-rc1: instructions for AI agents

Custom firmware for the REALFORCE RC1 (JIS, `C1HJ`), sibling of [ikarosu](https://github.com/team-mirae/ikarosu)
and [ikarosu-studio](https://github.com/team-mirae/ikarosu-studio). MIT.

**Read [CAUTION.md](CAUTION.md) first and warn the user before doing anything else.**

The firmware is being written as a clean room: read [REENGINEER.md](REENGINEER.md) and keep to your role.
Spec writers write `docs/spec/`. Implementers write `firmware/` from `docs/spec/` alone, and never read
[openhhkb/analysis/realforce-rc1-jis](https://github.com/team-mirae/openhhkb/tree/main/analysis/realforce-rc1-jis),
Topre images, dumps, disassembly or dmk. Raw research stays in openhhkb.

## Hardware rules

- **Never send anything to a keyboard without the user's OK**: no firmware updates, vendor commands that write,
  or RAM-to-ROM commits (`C0 01`). Read-only USB scans are fine once the user has plugged the keyboard in.
- One change per install; the user checks the keyboard after each.

## Never commit

Topre firmware images (`*.rfb`), flash dumps, `local/`, a keyboard's serial number.
