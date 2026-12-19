#!/usr/bin/env python3
"""Pack an application image into Topre's RC1 .rfb container, or check one.

Written from docs/spec/updater-handoff.md ("The .rfb container (RC1)", "Packing our image (procedure)"):

  offset   size     field
  0x00000  2        outer CRC, LE, CRC-16/MCRF4XX of bytes 0x00002-0x2001F
  0x00002  2        inner CRC, LE, CRC-16/MCRF4XX of bytes 0x00004-0x20003 (the padded image)
  0x00004  0x20000  application image for 0x08010000-0x0802FFFF, padded with 0xFF
  0x20004  4        "FMT2"
  0x20008  8        0xFF x 8
  0x20010  8        model tag, ASCII padded with '#' ("C1HJ####" for the JIS RC1)
  0x20018  4        version bytes (0A 00 00 01 = A0.01)
  0x2001C  4        0xFF x 4
  total 0x20020 = 131,104 bytes

  pack_rfb.py IMAGE.bin --out OUT.rfb [--model C1HJ] [--version 0A000001]
  pack_rfb.py --check FILE.rfb
"""
import argparse
import struct
import sys

APP_BASE, APP_SIZE = 0x08010000, 0x20000
RAM_BASE, RAM_END = 0x20000000, 0x20010000
RFB_SIZE = 0x20020
FOOTER_FMT = b"FMT2"
A012 = bytes([0x0A, 0x00, 0x01, 0x02])


def crc16_mcrf4xx(data, crc=0xFFFF):
    for b in data:
        crc ^= b
        for _ in range(8):
            crc = (crc >> 1) ^ 0x8408 if crc & 1 else crc >> 1
    return crc


def model_tag(model):
    m = model.encode("ascii")
    if not (1 <= len(m) <= 8) or b"#" in m or not all(0x20 < c < 0x7F for c in m):
        raise ValueError(f"model tag must be 1-8 printable ASCII characters without '#': {model!r}")
    return m + b"#" * (8 - len(m))


def version_bytes(text):
    v = bytes.fromhex(text)
    if len(v) != 4:
        raise ValueError("version must be 4 bytes, e.g. 0A000001")
    if v[0] != 0x0A or v[1] != 0x00:
        raise ValueError("version must start 0A 00 (prints A0.xy; 0x0B would read as a boot version)")
    if v > A012:
        raise ValueError("version must not be newer than A0.12 (0A 00 01 02): CONNECT could not put A0.12 back")
    return v


def check_vectors(image):
    sp, reset = struct.unpack_from("<II", image, 0)
    if not RAM_BASE < sp <= RAM_END:
        raise ValueError(f"vector word 0 (initial SP) 0x{sp:08X} is not in RAM")
    if not (reset & 1) or not APP_BASE <= (reset & ~1) < APP_BASE + APP_SIZE:
        raise ValueError(f"vector word 1 (reset) 0x{reset:08X} is not a Thumb address in the application region")


def pack(image, model="C1HJ", version="0A000001", vectors=True):
    if len(image) > APP_SIZE:
        raise ValueError(f"image is {len(image)} bytes, more than the 0x20000-byte application region")
    if vectors:
        check_vectors(image)
    padded = image + b"\xFF" * (APP_SIZE - len(image))
    footer = FOOTER_FMT + b"\xFF" * 8 + model_tag(model) + version_bytes(version) + b"\xFF" * 4
    assert len(footer) == 28
    inner = crc16_mcrf4xx(padded)
    outer_buf = struct.pack("<H", inner) + padded + footer
    outer = crc16_mcrf4xx(outer_buf)
    rfb = struct.pack("<H", outer) + outer_buf
    assert len(rfb) == RFB_SIZE
    return rfb


def check(rfb):
    """Return a dict describing a container; raise ValueError if it is malformed."""
    if len(rfb) != RFB_SIZE:
        raise ValueError(f"size {len(rfb)}, expected {RFB_SIZE}")
    outer, inner = struct.unpack_from("<HH", rfb, 0)
    if crc16_mcrf4xx(rfb[2:]) != outer:
        raise ValueError("outer CRC mismatch")
    if crc16_mcrf4xx(rfb[4:4 + APP_SIZE]) != inner:
        raise ValueError("inner CRC mismatch")
    foot = rfb[4 + APP_SIZE:]
    if foot[0:4] != FOOTER_FMT or foot[4:12] != b"\xFF" * 8 or foot[24:28] != b"\xFF" * 4:
        raise ValueError("footer is not FMT2 / FF x 8 / tag / version / FF x 4")
    return {"outer": outer, "inner": inner, "model": foot[12:20].decode("ascii", "replace"),
            "version": foot[20:24].hex().upper(),
            "e1_payload": struct.pack("<II", RFB_SIZE - 2, outer).hex(" ").upper()}


def main(argv):
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("image", nargs="?", help="raw application image (.bin), linked at 0x08010000")
    ap.add_argument("--out")
    ap.add_argument("--model", default="C1HJ")
    ap.add_argument("--version", default="0A000001")
    ap.add_argument("--check", metavar="RFB")
    a = ap.parse_args(argv)
    try:
        if a.check:
            info = check(open(a.check, "rb").read())
        else:
            if not a.image or not a.out:
                ap.error("IMAGE and --out are required to pack")
            rfb = pack(open(a.image, "rb").read(), a.model, a.version)
            open(a.out, "wb").write(rfb)
            info = check(rfb)
            print(f"wrote {a.out} ({len(rfb)} bytes)")
    except (ValueError, OSError) as e:
        print(f"error: {e}", file=sys.stderr)
        return 1
    print(f"outer CRC 0x{info['outer']:04X}, inner CRC 0x{info['inner']:04X}, model {info['model']}, "
          f"version {info['version']}, E1 payload {info['e1_payload']}")
    return 0


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
