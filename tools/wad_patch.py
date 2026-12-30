"""Apply a cslol-style mod WAD (WAD/xxx.wad.client) into the game's Rumble.wad.client.

Strategy: keep all original data bytes, shift data offsets by the size of the
added entry records, append the mod entries' compressed blobs at EOF, update
the entry headers + header checksum.
"""
import struct
import sys
import xxhash

GAME = sys.argv[1] if len(sys.argv) > 1 else r"D:\WeGameApps\英雄联盟\Game\DATA\FINAL\Champions\Rumble.wad.client"
MOD = sys.argv[2] if len(sys.argv) > 2 else r"C:\Users\Administrator\AppData\Local\Temp\sgr_fix\WAD\Super galaxy rumble.wad.client"

def parse(path):
    d = open(path, "rb").read()
    assert d[:2] == b"RW" and d[2] == 3, (path, d[:4])
    cnt = struct.unpack_from("<I", d, 268)[0]
    table_off = 272
    entries = [bytearray(d[table_off + i * 32: table_off + (i + 1) * 32]) for i in range(cnt)]
    return d, cnt, entries

g, gcnt, gents = parse(GAME)
m, mcnt, ments = parse(MOD)
print("game entries", gcnt, "mod entries", mcnt)

gdata_start = 272 + gcnt * 32
gmap = {struct.unpack_from("<Q", e, 0)[0]: i for i, e in enumerate(gents)}

mod_entries = {}
for e in ments:
    h = struct.unpack_from("<Q", e, 0)[0]
    mod_entries[h] = e

new_hashes = [h for h in mod_entries if h not in gmap]
new_count = gcnt + len(new_hashes)
shift = (new_count - gcnt) * 32
print("new entries to add:", len(new_hashes), "shift:", shift)

# shift all existing data offsets
for e in gents:
    old = struct.unpack_from("<I", e, 8)[0]
    struct.pack_into("<I", e, 8, old + shift)

out_entries = list(gents)
appendix = bytearray()
anchor = len(g) + shift  # where appendix starts in the new file

for h, me in mod_entries.items():
    moff, mcs, mus = struct.unpack_from("<III", me, 8)
    blob = m[moff:moff + mcs]
    pos = anchor + len(appendix)
    appendix += blob
    if h in gmap:
        e = gents[gmap[h]]
    else:
        e = bytearray(32)
        struct.pack_into("<Q", e, 0, h)
    struct.pack_into("<I", e, 8, pos)
    struct.pack_into("<I", e, 12, mcs)
    struct.pack_into("<I", e, 16, mus)
    e[20] = me[20]
    e[21] = me[21]
    e[22:24] = me[22:24]
    e[24:32] = me[24:32]
    if h not in gmap:
        out_entries.append(e)

assert len(out_entries) == new_count

# rebuild file
out = bytearray()
out += b"RW" + bytes([3, 4]) + g[4:260] + b"\0" * 8 + struct.pack("<I", new_count)
out += b"".join(out_entries)
out += g[gdata_start:]
out += appendix

# header checksum: xxh64 of entry headers sorted by data offset
srt = sorted(out_entries, key=lambda e: struct.unpack_from("<I", e, 8)[0])
chk = xxhash.xxh64(b"".join(bytes(e) for e in srt)).intdigest()
struct.pack_into("<Q", out, 260, chk)

open(GAME, "wb").write(out)
print("written", len(out), "bytes, checksum", hex(chk))
