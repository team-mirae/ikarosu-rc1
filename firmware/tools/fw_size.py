#!/usr/bin/env python3
"""Print the flash and RAM budget of a build and fail if a limit is broken.

Limits (docs/spec/flash-layout.md, platform.md): the image must fit the 128 KB application region
(0x08010000-0x0802FFFF); RAM is 64 KB (0x20000000-0x2000FFFF) with at least 4096 B left above .bss for the main
stack.
"""
import os
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from elf32 import Elf32  # noqa: E402

APP_SIZE = 0x20000
RAM_BASE, RAM_SIZE, MSP_RESERVE = 0x20000000, 0x10000, 4096


def main(elf_path, bin_path):
    elf = Elf32(elf_path)
    used = os.path.getsize(bin_path)
    data, bss = elf.section(".data"), elf.section(".bss")
    ebss = elf.symbol("_ebss")["value"]
    ram_used = ebss - RAM_BASE
    stack = RAM_BASE + RAM_SIZE - ebss
    print(f"flash: {used} of {APP_SIZE} bytes ({100.0 * used / APP_SIZE:.1f} %), {APP_SIZE - used} free")
    print(f"RAM: {ram_used} of {RAM_SIZE} bytes static (.data {data['size'] if data else 0}, "
          f".bss {bss['size'] if bss else 0}), main stack {stack} bytes (reserve {MSP_RESERVE})")
    ok = True
    if used > APP_SIZE:
        print(f"error: application region overflow by {used - APP_SIZE} bytes", file=sys.stderr)
        ok = False
    if stack < MSP_RESERVE:
        print(f"error: main stack {stack} bytes < {MSP_RESERVE}", file=sys.stderr)
        ok = False
    if open(bin_path, "rb").read().count(b"ikarosu-rc1|C1HJ|") != 1:
        print("error: the identity string must occur exactly once", file=sys.stderr)
        ok = False
    return 0 if ok else 1


if __name__ == "__main__":
    sys.exit(main(sys.argv[1], sys.argv[2]))
