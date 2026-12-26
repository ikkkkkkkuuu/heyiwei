"""Offline signature check: match memory.hpp patterns against League of Legends.exe.

Usage: py -3 sigcheck.py [path\to\League of Legends.exe]
"""
import re
import struct
import sys

EXE = sys.argv[1] if len(sys.argv) > 1 else r"D:\WeGameApps\英雄联盟\Game\League of Legends.exe"
HPP = r"src\dll\memory.hpp"

data = open(EXE, "rb").read()
e_lfanew = struct.unpack_from("<I", data, 0x3C)[0]
if data[e_lfanew:e_lfanew + 4] != b"PE\0\0":
    sys.exit("not a PE file")

coff = e_lfanew + 4
opt_size = struct.unpack_from("<H", data, coff + 16)[0]
opt = coff + 20
sect = opt + opt_size
name = data[sect:sect + 8].rstrip(b"\0")
vsize, vaddr, rawsize, rawptr = struct.unpack_from("<IIII", data, sect + 8)
text = data[rawptr:rawptr + rawsize]
print(f"section={name.decode()} rva=0x{vaddr:x} rawsize=0x{rawsize:x}")

src = open(HPP, encoding="utf-8").read()
raw = re.findall(r'"([0-9A-Fa-f? ]{8,})"', src)
pats = [p.strip() for p in raw if " " in p and all(c in "0123456789ABCDEFabcdef? " for c in p)]

found = 0
for p in pats:
    parts = []
    for t in p.split():
        if "?" in t:
            parts.append(b".")
        else:
            parts.append(re.escape(bytes([int(t, 16)])))
    rx = re.compile(b"".join(parts))
    m = rx.search(text)
    if m:
        found += 1
        print(f"[OK ] {hex(m.start())}  {p[:60]}")
    else:
        print(f"[MISS]           {p}")

print(f"\nmatched {found} / {len(pats)} patterns")
