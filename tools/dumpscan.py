"""Scan an in-memory image dump with pattern sets.

Usage: py -3 dumpscan.py [dump.bin]
"""
import re
import sys
from pathlib import Path

DUMP = sys.argv[1] if len(sys.argv) > 1 else str(Path.home() / "AppData/Local/Temp/sh_dump.bin")
data = open(DUMP, "rb").read()
print(f"dump {DUMP} size=0x{len(data):x}")

def to_regex(pat: str) -> bytes:
    parts = []
    for t in pat.split():
        if "?" in t:
            parts.append(b".")
        else:
            parts.append(re.escape(bytes([int(t, 16)])))
    return b"".join(parts)

def hits(pat: str, limit: int = 6):
    rx = re.compile(to_regex(pat))
    out = []
    for m in rx.finditer(data):
        out.append(m.start())
        if len(out) >= limit:
            break
    return out

# 1) patterns currently in memory.hpp
src = Path("src/dll/memory.hpp").read_text(encoding="utf-8")
raw = re.findall(r'"([0-9A-Fa-f? ]{8,})"', src)
local = [p.strip() for p in raw if " " in p and all(c in "0123456789abcdefABCDEF? " for c in p)]

print("\n== memory.hpp (16.23) ==")
for p in local:
    h = hits(p)
    print(f"[{'OK' if h else '--'}] {len(h)} hits  {p[:70]}  {[hex(x) for x in h[:3]]}")

# 2) China-server fork patterns (2094016541/R3nzSkin, 16.23)
cn = {
    "GameClient_CN": "48 8B 05 ? ? ? ? 4C 8B FA 83 78 0C 02",
    "Player_CN": "48 8B 3D ? ? ? ? 48 85 FF 74 15 48 81 C7",
    "HeroList_CN": "48 8B 05 ? ? ? ? 48 8B 78 08 8B 40 10 4C 8D 3C C7 49 3B FF",
    "ChampionManager_CN": "48 8B 0D ? ? ? ? 48 69 D0 ? ? 00 00 48 8B 05",
    "MinionList_CN": "48 8B 0D ? ? ? ? E8 ? ? ? ? E8 ? ? ? ? E8 ? ? ? ? 48 8B C8 48 8B 10",
    "TurretList_CN": "48 8B 1D ? ? ? ? 48 8B 5B 28 48 85 DB",
    "g_window_CN": "48 8B 0D ? ? ? ? FF 15 ? ? ? ? 48 8B 05 ? ? ? ?",
    "CharacterDataStack_CN": "48 8D 8D ? ? 00 00 44 8B 8C 24 ? ? 00 00",
    "SkinId_CN": "40 38 BB ? ? 00 00 0F 85 ? ? 00 00 66 C7 83 ? ? ? ? ? ? 0F 31 48 C1 E2 20 4C 8D 83 ? ? 00 00 48 0B C2 44 8B CF 48 89 44 24 38 8B D7",
    "SwapChain_CN": "48 8D BB ? ? ? ? C6 83 ? ? ? ? ? 0F 84",
    "Push_CN": "E8 ? ? ? ? 48 8D 8D ? ? 00 00 E8 ? ? ? ? 48 85 C0 74 ? 48 85 ED",
    "Update_CN": "88 54 24 10 55 53 56 57 41 54 41 55 41 56 41",
    "Update_CN2": "88 54 24 10 53 55 56 57 41 54 41 55 41 56 41",
    "MatReg_CN": "E8 ? ? ? ? 8B 57 44",
    "TranslateStr_CN": "E8 ? ? ? ? 0F 57 DB 4C 8B C0 F3 0F 5A DE",
    "GoldRedirect_CN": "E8 ? ? ? ? 4C 3B F8 0F 94 C0",
}
print("\n== CN fork patterns (16.23) ==")
for name, p in cn.items():
    h = hits(p)
    print(f"[{'OK' if h else '--'}] {name}: {len(h)} hits  {[hex(x) for x in h[:3]]}")

# 3) find old GameClient-like structure variants
print("\n== explore: cmp eax,1 / jne sites ==")
for m in re.finditer(rb"\x83\xF8\x01\x75", data):
    off = m.start()
    seg = data[off:off+48]
    print(hex(off), seg.hex(" "))
