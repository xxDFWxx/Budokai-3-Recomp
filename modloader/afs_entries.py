#!/usr/bin/env python3
"""List the entries of an AFS archive, with their numbers, or copy one out. Only reads the archive.

  afs_entries.py ARCHIVE.AFS                    number, size in bytes and the first four bytes of every entry
  afs_entries.py ARCHIVE.AFS 100-120            only those numbers
  afs_entries.py ARCHIVE.AFS --copy 100 FILE    copy entry 100 to FILE (never overwrites)

The number is what a mod uses: a file called "#100" replaces entry 100. Numbers start at 0.
What you copy out of the game is the game's data: keep it to yourself, don't share it.
"""
import struct
import sys


def entries(f):
    f.seek(0)
    head = f.read(8)
    if len(head) < 8 or head[:4] not in (b"AFS\0", b"AFS "):
        raise ValueError("not an AFS archive")
    count = struct.unpack("<I", head[4:])[0]
    table = f.read(8 * count)
    if len(table) < 8 * count:
        raise ValueError("the entry table is cut off")
    return [struct.unpack_from("<2I", table, 8 * i) for i in range(count)]


def kind(data):
    return "".join(chr(c) if 32 <= c < 127 else "." for c in data)


def main(argv):
    if len(argv) not in (2, 3, 5) or (len(argv) == 5 and argv[2] != "--copy"):
        print(__doc__.strip(), file=sys.stderr)
        return 2
    with open(argv[1], "rb") as f:
        table = entries(f)
        if len(argv) == 5:
            i = int(argv[3].lstrip("#"))
            if not 0 <= i < len(table):
                raise ValueError(f"entry {i} doesn't exist: this archive has 0 to {len(table) - 1}")
            offset, size = table[i]
            f.seek(offset)
            data = f.read(size)
            if len(data) < size:
                raise ValueError(f"entry {i} is cut off")
            with open(argv[4], "xb") as out:
                out.write(data)
            print(f"entry {i}: {size} bytes copied to {argv[4]}")
            return 0
        first, last = 0, len(table) - 1
        if len(argv) == 3:
            a, _, b = argv[2].partition("-")
            first, last = int(a), int(b or a)
        for i in range(max(first, 0), min(last, len(table) - 1) + 1):
            offset, size = table[i]
            f.seek(offset)
            print(f"#{i}\t{size}\t{kind(f.read(min(4, size))) if size else '(empty)'}")
    return 0


if __name__ == "__main__":
    try:
        sys.exit(main(sys.argv))
    except (OSError, ValueError) as e:
        sys.exit(f"afs_entries: {e}")
