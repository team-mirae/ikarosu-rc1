#!/usr/bin/env python3
"""Host tests for the ikarosu-rc1 firmware (firmware/).

1. C tests with the host compiler, against the test vectors in docs/spec/:
   - tests/host_core_test.c: vendor channel replies, journal and boot-record format, CRC, LED patterns;
   - tests/host_keys_test.c: the scan sequence against a register model (tests/scan_io.h), calibration, keys and
     the Fn layer, report bytes and the report pipeline, a replayed fast-typing sequence.
2. The .rfb packer (tools/pack_rfb.py) against updater-handoff.md's vectors.
3. If a build exists (firmware/build/), checks on it: vector table, identity string, sizes, the packed .rfb.

  python3 firmware/tests/run_tests.py
"""
import os
import struct
import subprocess
import sys
import tempfile

HERE = os.path.dirname(os.path.abspath(__file__))
FW = os.path.dirname(HERE)
sys.path.insert(0, os.path.join(FW, "tools"))
import pack_rfb  # noqa: E402

failures = []


def check(cond, msg):
    if not cond:
        failures.append(msg)
        print("FAIL", msg)


C_TESTS = {
    "host_core_test": ("vendor.c", "topre.c", "calib.c", "matrix.c", "journal.c", "crc16.c", "led.c"),
    "host_keys_test": ("scan_seq.c", "matrix.c", "calib.c", "keymap.c", "keys.c", "report.c"),
}


def host_c_tests():
    cc = os.environ.get("CC", "cc")
    for name, core in C_TESTS.items():
        srcs = [os.path.join(HERE, name + ".c")] + [os.path.join(FW, "core", f) for f in core]
        with tempfile.TemporaryDirectory() as tmp:
            exe = os.path.join(tmp, name)
            # tests/ first: its scan_io.h is the register model standing in for platform/scan_io.h
            cmd = [cc, "-std=gnu11", "-O1", "-Wall", "-Wextra", "-Werror", "-I" + HERE,
                   "-I" + os.path.join(FW, "core"), *srcs, "-o", exe]
            r = subprocess.run(cmd, capture_output=True, text=True)
            if r.returncode:
                print(r.stdout, r.stderr)
                check(False, f"{name}: compile failed")
                continue
            r = subprocess.run([exe], capture_output=True, text=True)
            print(r.stdout.rstrip())
            check(r.returncode == 0, f"{name} failed")


def packer_tests():
    check(pack_rfb.crc16_mcrf4xx(b"123456789") == 0x6F91, "CRC-16/MCRF4XX(123456789) = 0x6F91")
    rfb = pack_rfb.pack(b"\xFF" * 0x20000, "C1HJ", "0A000001", vectors=False)
    check(len(rfb) == 131104, "all-FF .rfb is 131,104 bytes")
    outer, inner = struct.unpack_from("<HH", rfb, 0)
    check(inner == 0xF0B8, f"all-FF inner CRC 0xF0B8 (got 0x{inner:04X})")
    check(outer == 0xDDEC, f"all-FF outer CRC 0xDDEC (got 0x{outer:04X})")
    foot = rfb[0x20004:]
    check(foot == b"FMT2" + b"\xFF" * 8 + b"C1HJ####" + bytes([0x0A, 0, 0, 1]) + b"\xFF" * 4, "all-FF footer")
    info = pack_rfb.check(rfb)
    check(info["e1_payload"] == "1E 00 02 00 EC DD 00 00", "E1 payload = size 0x2001E LE + outer CRC LE")
    # A short image is padded with FF to the same container.
    img = bytearray(b"\xFF" * 0x20000)
    struct.pack_into("<II", img, 0, 0x20010000, 0x08010101)
    check(pack_rfb.pack(bytes(img[:8])) == pack_rfb.pack(bytes(img)), "short image is FF-padded")
    for bad, why in (("0B000001", "boot version"), ("0A000103", "newer than A0.12"), ("0A01", "4 bytes")):
        try:
            pack_rfb.pack(bytes(img), version=bad)
            check(False, f"version {bad} must be refused ({why})")
        except ValueError:
            pass
    for vec, why in (((0x08000000, 0x08010101), "SP not in RAM"), ((0x20010000, 0x08010100), "reset not Thumb"),
                     ((0x20010000, 0x08000101), "reset outside the application")):
        try:
            pack_rfb.pack(struct.pack("<II", *vec))
            check(False, f"vector check must refuse: {why}")
        except ValueError:
            pass
    try:
        pack_rfb.pack(b"\xFF" * 0x20001, vectors=False)
        check(False, "an image over 0x20000 bytes must be refused")
    except ValueError:
        pass
    bad = bytearray(rfb)
    bad[100] ^= 1
    try:
        pack_rfb.check(bytes(bad))
        check(False, "a corrupted container must fail the check")
    except ValueError:
        pass
    print("packer tests done")


def build_tests():
    b = os.path.join(FW, "build")
    bin_path = os.path.join(b, "ikarosu-rc1.bin")
    if not os.path.exists(bin_path):
        print("no build: skipping image checks (run firmware/build.sh)")
        return
    from elf32 import Elf32
    img = open(bin_path, "rb").read()
    sp, reset = struct.unpack_from("<II", img, 0)
    check(sp == 0x20010000, f"initial SP 0x{sp:08X} = top of SRAM")
    check(reset & 1 and 0x08010000 <= reset < 0x08030000, f"reset vector 0x{reset:08X} in the application")
    vec = struct.unpack_from("<99I", img, 0)
    elf = Elf32(os.path.join(b, "ikarosu-rc1.elf"))
    check(vec[16 + 67] == elf.symbol("USB_IRQHandler")["value"] | 1, "IRQ 67 (USB FS) -> USB_IRQHandler")
    check(vec[15] == elf.symbol("SysTick_Handler")["value"] | 1, "SysTick vector")
    check(vec[16 + 55] == elf.symbol("TIM7_IRQHandler")["value"] | 1, "IRQ 55 (TIM7) -> TIM7_IRQHandler (the scan)")
    check(vec[3] == elf.symbol("HardFault_Handler")["value"] | 1, "HardFault vector")
    check(len(img) <= 0x20000, "image fits the application region")
    check(img.count(b"ikarosu-rc1|C1HJ|") == 1, "identity string once")
    rfbs = [f for f in os.listdir(b) if f.endswith("-c1hj.rfb")]
    check(len(rfbs) == 1, "one packed .rfb")
    if rfbs:
        rfb = open(os.path.join(b, rfbs[0]), "rb").read()
        info = pack_rfb.check(rfb)
        check(rfb[4:4 + len(img)] == img and set(rfb[4 + len(img):0x20004]) <= {0xFF}, ".rfb holds the image")
        check(info["model"] == "C1HJ####", "model tag C1HJ####")
        check(rfb[0x20018] == 0x0A and rfb[0x20019] == 0x00, "version prints A0.xy")
    # Nothing in the image may name an address in the updater (0x08000000-0x0800FFFF) as a flash write target:
    # the only flash writes are in platform/flash.c, which is checked by review; here we check the linked layout.
    for s in elf.sections:
        if s["flags"] & 2 and s["addr"] and s["addr"] < 0x20000000:  # SHF_ALLOC, in flash
            check(0x08010000 <= s["addr"] and s["addr"] + s["size"] <= 0x08030000,
                  f"section {s['name']} inside the application region")
    print("build checks done")


def main():
    host_c_tests()
    packer_tests()
    build_tests()
    print("ALL PASSED" if not failures else f"{len(failures)} FAILED")
    return 1 if failures else 0


if __name__ == "__main__":
    sys.exit(main())
