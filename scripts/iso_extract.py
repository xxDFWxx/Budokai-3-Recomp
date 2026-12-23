#!/usr/bin/env python3
"""Extract every file from an ISO 9660 image (PS2 DVD images use it) without extra tools.

Usage: iso_extract.py IMAGE.iso OUT_DIR      (OUT_DIR must not exist yet or be empty)
       iso_extract.py IMAGE.iso --list       (list files and sizes only)
Reads the image only; never writes outside OUT_DIR. Multi-extent files are refused (PS2 discs don't use them).
"""
import os
import struct
import sys

SECTOR = 2048


def read_at(f, lba, size):
    f.seek(lba * SECTOR)
    return f.read(size)


def records(f, lba, size):
    data = read_at(f, lba, size)
    pos = 0
    while pos < len(data):
        n = data[pos]
        if n == 0:  # rest of this sector is padding
            pos = (pos // SECTOR + 1) * SECTOR
            continue
        rec = data[pos:pos + n]
        pos += n
        ext = struct.unpack_from('<I', rec, 2)[0]
        length = struct.unpack_from('<I', rec, 10)[0]
        flags = rec[25]
        nlen = rec[32]
        name = rec[33:33 + nlen]
        if name in (b'\x00', b'\x01'):
            continue
        name = name.decode('ascii', 'replace').split(';')[0]
        if name.endswith('.') and not (flags & 2):
            name = name[:-1]
        if flags & 0x80:
            raise SystemExit(f'multi-extent file {name}: not supported')
        yield name, ext, length, bool(flags & 2)


def walk(f, lba, size, prefix=''):
    for name, ext, length, is_dir in records(f, lba, size):
        if '/' in name or name in ('', '.', '..'):
            raise SystemExit(f'bad name in image: {name!r}')
        path = prefix + name
        if is_dir:
            yield from walk(f, ext, length, path + '/')
        else:
            yield path, ext, length


def main():
    if len(sys.argv) != 3:
        raise SystemExit(__doc__)
    img, out = sys.argv[1], sys.argv[2]
    with open(img, 'rb') as f:
        pvd = read_at(f, 16, SECTOR)
        if pvd[0] != 1 or pvd[1:6] != b'CD001':
            raise SystemExit('no ISO 9660 primary volume descriptor at sector 16')
        root = pvd[156:156 + 34]
        root_lba = struct.unpack_from('<I', root, 2)[0]
        root_len = struct.unpack_from('<I', root, 10)[0]
        files = list(walk(f, root_lba, root_len))
        if out == '--list':
            for p, _, n in files:
                print(f'{n:12d}  {p}')
            return
        if os.path.exists(out) and os.listdir(out):
            raise SystemExit(f'{out} exists and is not empty')
        total = 0
        for p, ext, n in files:
            dst = os.path.join(out, p)
            os.makedirs(os.path.dirname(dst), exist_ok=True)
            f.seek(ext * SECTOR)
            left = n
            with open(dst, 'wb') as g:
                while left:
                    chunk = f.read(min(left, 8 << 20))
                    if not chunk:
                        raise SystemExit(f'image ends early in {p}')
                    g.write(chunk)
                    left -= len(chunk)
            total += n
        print(f'{len(files)} files, {total} bytes -> {out}')


if __name__ == '__main__':
    main()
