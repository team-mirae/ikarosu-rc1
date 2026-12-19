<p align="center"><img src="docs/logo/ikarosu-rc1-icon.svg" width="150" alt="ikarosu-rc1"></p>

# イカロスRC1

**ikarosu-rc1** is a custom firmware for the **REALFORCE RC1** (JIS layout, `C1HJ`), the sibling of
[ikarosu](https://github.com/team-mirae/ikarosu) for the HHKB Professional HYBRID and
[ikarosu-studio](https://github.com/team-mirae/ikarosu-studio) for the HHKB Studio.

**Status:** stub. Nothing here is a keyboard firmware yet. Research on the RC1 lives in
[openhhkb/analysis/realforce-rc1-jis](https://github.com/team-mirae/openhhkb/tree/main/analysis/realforce-rc1-jis).

Read [CAUTION.md](CAUTION.md) before installing anything.

## CLI

[`ikarosu-rc1`](docs/cli.md) (`cli/`, Rust) lists RC1s, checks `.rfb` files, builds ikarosu-rc1 and installs it, or
Topre's official A0.12 to return to stock (`ikarosu-rc1 flash vendor/C1HJ_verA012.rfb`), with the update sequence
openrealforce used on our RC1. `IKAROSU_RC1_VIRTUAL=builtin` tries it on a virtual RC1.

## License

[MIT](LICENSE).

## Logo

[docs/logo/](docs/logo/): the ikarosu melting keycap with a honeycomb cut into its top, after the RC1's honeycomb back
cover (light, dark and adaptive SVGs; PNGs from 16 to 1024 px) and the social preview image.
