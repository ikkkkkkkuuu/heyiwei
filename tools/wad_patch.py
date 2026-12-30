"""Write a new WAD copy from two read-only inputs.

Strategy: keep all original data bytes, shift data offsets by the size of the
added entry records, append the mod entries' compressed blobs at EOF, update
the entry headers + header checksum.
"""
import argparse
import os
from pathlib import Path
import struct
import tempfile

import xxhash


def parse(path):
    d = path.read_bytes()
    table_off = 272
    if len(d) < table_off or d[:3] != b"RW\x03":
        raise ValueError(f"{path}: truncated or invalid header")
    cnt = struct.unpack_from("<I", d, 268)[0]
    data_start = table_off + cnt * 32
    if data_start > len(d):
        raise ValueError(f"{path}: truncated entry table")
    entries = []
    for i in range(cnt):
        start = table_off + i * 32
        offset, size = struct.unpack_from("<II", d, start + 8)
        if offset < data_start or offset + size > len(d):
            raise ValueError(f"{path}: entry {i} outside file data")
        entries.append(bytearray(d[start:start + 32]))
    return d, cnt, entries


def write_new(path, data):
    # Stage beside the destination so an interrupted write never publishes a partial file.
    stream = tempfile.NamedTemporaryFile(dir=path.parent, delete=False)
    staged = Path(stream.name)
    try:
        with stream:
            if stream.write(data) != len(data):
                raise OSError("incomplete write")
            stream.flush()
            os.fsync(stream.fileno())
        # Both operations fail if a competing writer created the destination.
        if os.name == "nt":
            os.rename(staged, path)
        else:
            os.link(staged, path)
    finally:
        staged.unlink(missing_ok=True)


def run(game, mod, output):
    if os.path.lexists(output):
        raise FileExistsError(f"{output}: output must be a new file")
    g, gcnt, gents = parse(game)
    m, mcnt, ments = parse(mod)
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

    write_new(output, out)
    print("written", len(out), "bytes, checksum", hex(chk))


def main(argv=None):
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("game", type=Path, help="read-only original file")
    parser.add_argument("mod", type=Path, help="read-only mod file")
    parser.add_argument("output", type=Path, help="new file, must not already exist")
    args = parser.parse_args(argv)
    try:
        run(args.game, args.mod, args.output)
    except (OSError, ValueError, struct.error) as error:
        parser.error(str(error))


if __name__ == "__main__":
    main()
