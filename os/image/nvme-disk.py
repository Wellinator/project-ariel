#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
"""Writes the GPT of the QEMU test's emulated NVMe disk (os/image/qemu-test.sh, judgement 16;
sdk/PROPOSAL-nvme-games.md steps 1 and 3; sdk/PROPOSAL-ssd-install.md step 1): stand-ins for
the board's SSD in the states the system and its installer must tell apart.

    nvme-disk.py IMAGE [LAYOUT]

IMAGE must exist (its size is the disk's). LAYOUT (default "ariel"), 1 MiB aligned:
    ariel         1  EFI System, 1 MiB + 32 MiB    (qemu-test.sh puts FAT labelled ARIELBOOT in it)
                  2  Linux data, 33 MiB + 16 MiB   (ext4 labelled ARIEL-DATA)
                  3  Linux data, 49 MiB to 1 MiB before the end (Bazzite's place: a btrfs volume,
                     step 3, see qemu-test.sh)
    blank         no partition table: the first 34 and the last 33 sectors zero (a new SSD)
    windows       the shape of a Windows install: 1 EFI System 100 MiB, 2 Microsoft reserved
                  16 MiB, 3 Microsoft basic data (Windows' NTFS) up to 65 MiB before the end,
                  4 Windows recovery environment 64 MiB
    bazzite       the board's SSD (docs/BOARD-FACTS/sound-titles-image.md, "The board's NVMe SSD
                  as ArielOS sees it": 600 MiB vfat, 2 GiB ext4, the rest btrfs) scaled down:
                  1 EFI System 64 MiB, 2 Linux 64 MiB (ext4 /boot), 3 Linux to 1 MiB before the end
    bazzite-free  as bazzite, its third partition ending at the disk's middle: the rest is free
Sizes are the test's choices, scaled for a small disk, not measured values. The type GUIDs are
util-linux 2.40.4's (include/pt-gpt-partnames.h; libfdisk/src/gpt.c shortcuts U and L). The
board's partition 2 and 3 type GUIDs were not read (only labels and file systems): Linux data
stands in for both. Partition names: the board's p1 PARTLABEL "EFI System Partition"; the others
name what they stand for. Attributes are 0 (Windows sets some on its recovery partition: not
modelled).
Prints "p<N> <first LBA> <sectors>" per partition for the file systems' offsets, then
"free <first LBA> <sectors>" for a free region between partitions or after the last (bazzite-free
only; the 1 MiB tail left by every layout is not reported). The layout is the UEFI 2.10 one
(section 5.3.2: protective MBR, primary header at LBA 1, 128 entries of 128 bytes from LBA 2, the
backup entries and header at the disk's end; CRC32 of the header with its own CRC field zero, and
of the entry array), as os/image/check-image.py reads it. Its test: os/image/nvme-disk-test.sh.
"""
import os
import struct
import sys
import uuid
import zlib

SECTOR = 512
MIB_S = 2048   # sectors in a MiB
ESP_TYPE = uuid.UUID("c12a7328-f81f-11d2-ba4b-00a0c93ec93b")
LINUX_TYPE = uuid.UUID("0fc63daf-8483-4772-8e79-3d69d8477de4")
MSR_TYPE = uuid.UUID("e3c9e316-0b5c-4db8-817d-f92df00215ae")
BASIC_TYPE = uuid.UUID("ebd0a0a2-b9e5-4433-87c0-68b6b72699c7")
RECOVERY_TYPE = uuid.UUID("de94bba4-06d1-4d40-a16a-bfd50179d6ac")
ENTRIES, ENTRY_SIZE = 128, 128
ARRAY_S = ENTRIES * ENTRY_SIZE // SECTOR   # 32 sectors
LAYOUTS = ("ariel", "blank", "windows", "bazzite", "bazzite-free")


def header(this_lba, other_lba, first_usable, last_usable, disk_guid, entries_lba, array_crc):
    h = struct.pack("<8sIIIIQQQQ16sQIII", b"EFI PART", 0x00010000, 92, 0, 0,
                    this_lba, other_lba, first_usable, last_usable, disk_guid.bytes_le,
                    entries_lba, ENTRIES, ENTRY_SIZE, array_crc)
    h = h[:16] + struct.pack("<I", zlib.crc32(h)) + h[20:]
    return h + bytes(SECTOR - len(h))


def layout(name, sectors):
    """(type, first LBA, last LBA, partition name) per partition, in table order."""
    end = sectors - MIB_S - 1   # the last LBA every layout may use: 1 MiB left at the end
    if name == "ariel":
        return [(ESP_TYPE, 1 * MIB_S, 33 * MIB_S - 1, "ARIELBOOT stand-in"),
                (LINUX_TYPE, 33 * MIB_S, 49 * MIB_S - 1, "ARIEL-DATA stand-in"),
                (LINUX_TYPE, 49 * MIB_S, end, "Bazzite stand-in")]
    if name == "windows":
        return [(ESP_TYPE, 1 * MIB_S, 101 * MIB_S - 1, "EFI system partition"),
                (MSR_TYPE, 101 * MIB_S, 117 * MIB_S - 1, "Microsoft reserved partition"),
                (BASIC_TYPE, 117 * MIB_S, end - 64 * MIB_S, "Basic data partition"),
                (RECOVERY_TYPE, end - 64 * MIB_S + 1, end, "Windows recovery stand-in")]
    if name in ("bazzite", "bazzite-free"):
        last = end if name == "bazzite" else (sectors // 2 // MIB_S) * MIB_S - 1
        return [(ESP_TYPE, 1 * MIB_S, 65 * MIB_S - 1, "EFI System Partition"),
                (LINUX_TYPE, 65 * MIB_S, 129 * MIB_S - 1, "Bazzite /boot stand-in"),
                (LINUX_TYPE, 129 * MIB_S, last, "Bazzite btrfs stand-in")]
    return []


def main():
    if len(sys.argv) not in (2, 3) or (len(sys.argv) == 3 and sys.argv[2] not in LAYOUTS):
        raise SystemExit(__doc__)
    path = sys.argv[1]
    name = sys.argv[2] if len(sys.argv) == 3 else "ariel"
    sectors = os.path.getsize(path) // SECTOR
    if name == "blank":
        with open(path, "r+b") as f:
            f.write(bytes(34 * SECTOR))
            f.seek((sectors - 33) * SECTOR)
            f.write(bytes(33 * SECTOR))
        return
    last_usable = sectors - 1 - ARRAY_S - 1
    parts = layout(name, sectors)
    array = b""
    prev = 33
    for ptype, first, last, pname in parts:
        if not (prev < first <= last <= last_usable and first % MIB_S == 0):
            raise SystemExit(f"{name}: the disk ({sectors} sectors) is too small for '{pname}'")
        prev = last
        array += struct.pack("<16s16sQQQ72s", ptype.bytes_le, uuid.uuid4().bytes_le, first, last, 0,
                             pname.encode("utf-16-le"))
    array += bytes(ENTRIES * ENTRY_SIZE - len(array))
    array_crc = zlib.crc32(array)
    disk_guid = uuid.uuid4()
    mbr = bytearray(SECTOR)
    mbr[446:462] = struct.pack("<B3sB3sII", 0, b"\x00\x02\x00", 0xEE, b"\xff\xff\xff", 1,
                               min(sectors - 1, 0xFFFFFFFF))
    mbr[510:512] = b"\x55\xaa"
    with open(path, "r+b") as f:
        f.write(mbr)
        f.write(header(1, sectors - 1, 34, last_usable, disk_guid, 2, array_crc))
        f.write(array)
        f.seek((sectors - 1 - ARRAY_S) * SECTOR)
        f.write(array)
        f.write(header(sectors - 1, 1, 34, last_usable, disk_guid, sectors - 1 - ARRAY_S, array_crc))
    for i, (_, first, last, _) in enumerate(parts, 1):
        print(f"p{i} {first} {last - first + 1}")
    if name == "bazzite-free":
        first = parts[-1][2] + 1
        print(f"free {first} {sectors - MIB_S - first}")


if __name__ == "__main__":
    main()
