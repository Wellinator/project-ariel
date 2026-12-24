#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
"""Project Ariel - an .atx with another image's bytes (sdk/include/ariel/texture.h, v1).

    atx_with_data.py IN.atx DATA.bin OUT.atx

Keeps IN.atx's header (format, size, levels, SW_MODE, the level table), replaces the data with
DATA.bin (which must be exactly size_bytes long) and rewrites the data and header CRC-32s. Used to
put the bytes of RADV's host image copy (tools/radv_desc_ref --hic, ARIEL_HIC_DUMP) into a blob the
SDK loads, so the board can say which of the two layouts the texture unit reads (tests/graphics/tex_test
--atx) where texc and RADV's host image copy disagree.
"""
import struct
import sys
import zlib

HEADER = 432        # sizeof(struct ariel_atx_header)
DATA_OFFSET = 512   # ARIEL_ATX_DATA_OFFSET
SIZE_AT = 48        # offsetof(size_bytes)
DATA_CRC_AT = 56    # offsetof(data_crc32)


def main():
    src, data_path, out = sys.argv[1:4]
    blob = bytearray(open(src, 'rb').read())
    data = open(data_path, 'rb').read()
    magic, version = struct.unpack_from('<II', blob, 0)
    size = struct.unpack_from('<Q', blob, SIZE_AT)[0]
    if magic != 0x31585441 or version != 1:
        sys.exit('%s: not an .atx v1' % src)
    if len(data) != size:
        sys.exit('%s: %d bytes, the .atx holds %d' % (data_path, len(data), size))
    blob[DATA_OFFSET:DATA_OFFSET + size] = data
    struct.pack_into('<I', blob, DATA_CRC_AT, zlib.crc32(data) & 0xFFFFFFFF)
    struct.pack_into('<I', blob, HEADER - 4, zlib.crc32(bytes(blob[:HEADER - 4])) & 0xFFFFFFFF)
    open(out, 'wb').write(blob)


if __name__ == '__main__':
    main()
