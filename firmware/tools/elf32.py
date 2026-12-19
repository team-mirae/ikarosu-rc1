"""Minimal little-endian ELF32 reader: section headers and the symbol table. Enough for the size report and the
image checks (tools/fw_size.py, tests/run_tests.py).

SPDX-License-Identifier: MIT
"""
import struct


class Elf32:
    def __init__(self, path):
        self.data = data = open(path, "rb").read()
        if data[:4] != b"\x7fELF" or data[4] != 1 or data[5] != 1:
            raise ValueError(f"{path}: not a little-endian ELF32 file")
        (self.e_entry, shoff, shentsize, shnum, shstrndx) = (
            struct.unpack_from("<I", data, 0x18)[0], struct.unpack_from("<I", data, 0x20)[0],
            struct.unpack_from("<H", data, 0x2E)[0], struct.unpack_from("<H", data, 0x30)[0],
            struct.unpack_from("<H", data, 0x32)[0])
        raw = [struct.unpack_from("<IIIIIIIIII", data, shoff + i * shentsize) for i in range(shnum)]
        strtab = raw[shstrndx]
        self.sections = []
        for s in raw:
            self.sections.append({"name": self._str(strtab[4], s[0]), "type": s[1], "flags": s[2], "addr": s[3],
                                  "offset": s[4], "size": s[5], "link": s[6], "entsize": s[9]})
        self.symbols = {}
        for s in self.sections:
            if s["type"] != 2:  # SHT_SYMTAB
                continue
            strsec = self.sections[s["link"]]
            for off in range(s["offset"], s["offset"] + s["size"], 16):
                name, value, size, info, _other, shndx = struct.unpack_from("<IIIBBH", data, off)
                if name:
                    self.symbols[self._str(strsec["offset"], name)] = {"value": value, "size": size,
                                                                       "info": info, "shndx": shndx}

    def _str(self, base, off):
        end = self.data.index(b"\0", base + off)
        return self.data[base + off:end].decode("ascii", "replace")

    def section(self, name):
        for s in self.sections:
            if s["name"] == name:
                return s
        return None

    def symbol(self, name):
        return self.symbols.get(name)
