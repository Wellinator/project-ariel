#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
"""Write the payload of an RPM package (the compressed cpio archive) to a file.

The RPM v4 file layout (rpm's own docs/manual/format.md): a 96-byte lead; the signature
header; padding to a multiple of 8; the main header; then the payload. Each header starts with
the 8-byte magic 8e ad e8 01 00 00 00 00, then the index entry count and the data size (both
32-bit big endian), then 16 bytes per index entry and the data.

Used by the package ariel-font, so the Buildroot builder needs no rpm2cpio. The payload's
compression is named from its first bytes (zstd, xz or gzip) and printed; anything else is
refused. Usage: rpm-payload.py PACKAGE.rpm OUT
"""
import struct
import sys

LEAD_MAGIC = b"\xed\xab\xee\xdb"
HEADER_MAGIC = b"\x8e\xad\xe8\x01\x00\x00\x00\x00"
PAYLOADS = ((b"\x28\xb5\x2f\xfd", "zstd"), (b"\xfd7zXZ\x00", "xz"), (b"\x1f\x8b", "gzip"))


def header_end(data, off, what):
    if data[off:off + 8] != HEADER_MAGIC:
        sys.exit(f"rpm-payload: no {what} header magic at offset {off}")
    nindex, hsize = struct.unpack(">II", data[off + 8:off + 16])
    return off + 16 + 16 * nindex + hsize


def main():
    if len(sys.argv) != 3:
        sys.exit("usage: rpm-payload.py PACKAGE.rpm OUT")
    data = open(sys.argv[1], "rb").read()
    if data[:4] != LEAD_MAGIC:
        sys.exit("rpm-payload: not an RPM file (lead magic)")
    off = header_end(data, 96, "signature")
    off = (off + 7) & ~7
    off = header_end(data, off, "main")
    payload = data[off:]
    kind = next((name for magic, name in PAYLOADS if payload.startswith(magic)), None)
    if kind is None:
        sys.exit(f"rpm-payload: unknown payload compression (first bytes {payload[:6].hex()})")
    open(sys.argv[2], "wb").write(payload)
    print(f"rpm-payload: {len(payload)} bytes of {kind}-compressed cpio at offset {off}")


if __name__ == "__main__":
    main()
