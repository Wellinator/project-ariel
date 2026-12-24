#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
"""Reads or replaces one GPT partition's unique GUID in a disk image (os/image/qemu-test.sh,
judgement 22: the EFI stub's ariel.bootpart, kernel patch 0006).

    part-guid.py get IMAGE N          prints partition N's unique GUID as blkid prints PARTUUID
    part-guid.py get-backup IMAGE N   the same from the backup array (the header at AlternateLBA)
    part-guid.py set IMAGE N GUID     writes GUID into entry N of the primary and the backup array
                                      and fixes both headers' CRCs, then prints it as `get` would

The layout is UEFI 2.10 section 5.3 (as os/image/nvme-disk.py writes it): the primary header at
LBA 1 (signature "EFI PART" at 0, HeaderSize at 12, HeaderCRC32 at 16, AlternateLBA at 32,
PartitionEntryLBA at 72, NumberOfPartitionEntries at 80, SizeOfPartitionEntry at 84,
PartitionEntryArrayCRC32 at 88), each entry's UniquePartitionGUID at byte 16 of the entry, stored
as an EFI_GUID (the first three fields little endian: Python's uuid bytes_le). The header's CRC32
is taken over HeaderSize bytes with its own field zero. `set` refuses an image whose backup header
is not at AlternateLBA (a copy grown at its end before the guest moved the backup).
"""
import struct
import sys
import uuid
import zlib

SECTOR = 512


def read_header(f, lba):
    f.seek(lba * SECTOR)
    h = f.read(SECTOR)
    if h[:8] != b"EFI PART":
        raise SystemExit(f"no GPT header at LBA {lba}")
    size = struct.unpack_from("<I", h, 12)[0]
    crc = struct.unpack_from("<I", h, 16)[0]
    if zlib.crc32(h[:16] + b"\0\0\0\0" + h[20:size]) != crc:
        raise SystemExit(f"the GPT header at LBA {lba} fails its CRC")
    return bytearray(h), size


def fields(h):
    alt = struct.unpack_from("<Q", h, 32)[0]
    entries_lba, count, esize = struct.unpack_from("<QII", h, 72)
    return alt, entries_lba, count, esize


def entry_offset(h, n):
    _, entries_lba, count, esize = fields(h)
    if not 1 <= n <= count:
        raise SystemExit(f"no entry {n} (the array has {count})")
    return entries_lba * SECTOR + (n - 1) * esize


def get(path, n, backup=False):
    with open(path, "rb") as f:
        h, _ = read_header(f, 1)
        if backup:
            h, _ = read_header(f, fields(h)[0])
        f.seek(entry_offset(h, n) + 16)
        return str(uuid.UUID(bytes_le=f.read(16)))


def rewrite(f, lba, n, guid):
    h, size = read_header(f, lba)
    _, entries_lba, count, esize = fields(h)
    f.seek(entry_offset(h, n) + 16)
    f.write(guid.bytes_le)
    f.seek(entries_lba * SECTOR)
    struct.pack_into("<I", h, 88, zlib.crc32(f.read(count * esize)))
    struct.pack_into("<I", h, 16, 0)
    struct.pack_into("<I", h, 16, zlib.crc32(bytes(h[:size])))
    f.seek(lba * SECTOR)
    f.write(h)


def set_guid(path, n, text):
    guid = uuid.UUID(text)
    with open(path, "r+b") as f:
        primary, _ = read_header(f, 1)
        alt = fields(primary)[0]
        read_header(f, alt)   # refuses a missing or broken backup before anything is written
        rewrite(f, 1, n, guid)
        rewrite(f, alt, n, guid)
    return get(path, n)


def main():
    if len(sys.argv) == 4 and sys.argv[1] in ("get", "get-backup"):
        print(get(sys.argv[2], int(sys.argv[3]), sys.argv[1] == "get-backup"))
    elif len(sys.argv) == 5 and sys.argv[1] == "set":
        print(set_guid(sys.argv[2], int(sys.argv[3]), sys.argv[4]))
    else:
        raise SystemExit(__doc__)


if __name__ == "__main__":
    main()
