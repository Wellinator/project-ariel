#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
"""Reads what the first boot did to the disk of a booted ArielOS image copy
(sdk/PROPOSAL-system-image.md, point 10, judgement 2; the live layout, sdk/PROPOSAL-ssd-install.md
point 1, judgements 2 and 24).

    disk-grown.py IMAGE

Prints one line "disk=<sectors> last_usable=<lba> p2_first=<lba> p2_last=<lba> fs_bytes=<n>
p3_first=<lba> p3_last=<lba> p3_type=<guid> p3_name=<name> p3_fs=<exfat|none>" (p3_* 0 / none
when the disk has two partitions).
The GPT is read by check-image.py's own reader (UEFI 2.10, 5.3); the partition name from the
entry's bytes 56-127 (UTF-16LE, UEFI 2.10 table 5-6). The ext4 size from the superblock at 1024
bytes into partition 2, by the fields of struct ext4_super_block (linux fs/ext4/ext4.h):
s_blocks_count_lo at 0x04, s_log_block_size at 0x18, s_feature_incompat at 0x60 (INCOMPAT_64BIT =
0x80), s_blocks_count_hi at 0x150; the magic 0xEF53 at 0x38. exFAT: the boot sector's
FileSystemName "EXFAT   " at offset 3 (Microsoft exFAT specification, 3.1.2). Reads only.
"""
import importlib.util
import os
import struct
import sys

SECTOR = 512

spec = importlib.util.spec_from_file_location(
    "check_image", os.path.join(os.path.dirname(os.path.abspath(__file__)), "check-image.py"))
check_image = importlib.util.module_from_spec(spec)
spec.loader.exec_module(check_image)


def entry_name(f, index):
    """Partition entry INDEX's name, from the primary array (its LBA and entry size in the header)."""
    f.seek(SECTOR)
    hdr = f.read(92)
    array_lba, = struct.unpack_from("<Q", hdr, 72)
    esize, = struct.unpack_from("<I", hdr, 84)
    f.seek(array_lba * SECTOR + index * esize)
    e = f.read(esize)
    return e[56:128].decode("utf-16-le", "replace").split("\0")[0]


def main():
    image = sys.argv[1]
    disk = os.path.getsize(image) // SECTOR
    with open(image, "rb") as f:
        parts = check_image.gpt_partitions(f)
        if not parts or len(parts) not in (2, 3):
            print(f"no two- or three-partition GPT in {image}")
            return 1
        f.seek(SECTOR)
        hdr = f.read(92)
        last_usable = struct.unpack_from("<Q", hdr, 48)[0]
        _, first, last = parts[1]
        f.seek(first * SECTOR + 1024)
        sb = f.read(1024)
        p3 = "p3_first=0 p3_last=0 p3_type=none p3_name=none p3_fs=none"
        if len(parts) == 3:
            t3, f3, l3 = parts[2]
            f.seek(f3 * SECTOR)
            boot = f.read(SECTOR)
            fs = "exfat" if boot[3:11] == b"EXFAT   " else "none"
            name = entry_name(f, 2).replace(" ", "_") or "none"
            p3 = f"p3_first={f3} p3_last={l3} p3_type={t3} p3_name={name} p3_fs={fs}"
    if struct.unpack_from("<H", sb, 0x38)[0] != 0xEF53:
        print("partition 2: no ext4 superblock")
        return 1
    lo, = struct.unpack_from("<I", sb, 0x04)
    log_bs, = struct.unpack_from("<I", sb, 0x18)
    incompat, = struct.unpack_from("<I", sb, 0x60)
    hi = struct.unpack_from("<I", sb, 0x150)[0] if incompat & 0x80 else 0
    fs_bytes = ((hi << 32) | lo) * (1024 << log_bs)
    print(f"disk={disk} last_usable={last_usable} p2_first={first} p2_last={last} fs_bytes={fs_bytes} {p3}")
    return 0


if __name__ == "__main__":
    sys.exit(main())
