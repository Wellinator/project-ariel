#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
"""Read a PS4 or PS5 package file (.pkg) on the PC: its kind, name, icon and what Ariel can do with it.

    pkgread.py PATH...                  one row per file; a folder is searched for .pkg and .exfat files
    pkgread.py PATH... --details DIR    also write the names, the ids and the icons into DIR, which
                                        must be inside this repository's private/

Read only. No key is used and nothing is decrypted: only the parts a package keeps in clear are read.
The rows name no file, title or id (CLAUDE.md, "Limits that never move"), only a number in the sorted list.

Every offset below has its source in research/pkg-install.md, section 3. The verdicts are the state
contract of sdk/PROPOSAL-pkg-install.md. Exit: 0 every file was read, 1 a file is damaged, incomplete,
unknown or unreadable, 2 usage.
"""
import argparse
import errno
import json
import os
import re
import struct
import sys

REPO = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))

CNT, FIH, LIH = b"\x7fCNT", b"\x7fFIH", b"\x7fLIH"
PNG = b"\x89PNG\r\n\x1a\n"
HEADER = 0x1000                     # the container's header
TYPE_PS4, TYPE_PS5 = 1, 0x00020001  # the container's type word
STORE_PS5 = 0x80                    # first block, byte 5
PFS_MAGIC = 0x01332A0B              # image superblock + 8, little-endian
PFS_ENCRYPTED = 0x4                 # image superblock + 0x1C, the mode word
PFS_VERSION = {"PS4": 1, "PS5": 2}  # image superblock + 0
IMAGE_PS5 = 0x10000                 # the PS5 image's place, always
PLAIN_SEED = b"PPRPLAIN-NOAUTH!"    # image superblock + 0x370: a clear image whose mode word still says encrypted
ID_PARAM_SFO, ID_ICON, ID_PARAM_JSON = 0x1000, 0x1200, 0x2000
KIND_PS4 = {"gd": "base", "gp": "update", "ac": "add-on"}
PATCH_FLAGS = 0x40100000            # container + 0x78: first patch, subsequent patch
KIND_PS5 = {0x20: "base", 0x21: "add-on", 0x22: "add-on"}

# Ariel's own limits on what is read into memory; the files seen are far below both.
MAX_PARAM, MAX_ICON = 1 << 20, 16 << 20

REASONS = {
    "ready": "the image is in clear",
    "encrypted-store": "a PlayStation Store package",
    "encrypted-image": "the image is encrypted",
    "update-not-supported": "an update",
    "add-on-not-supported": "an add-on",
    "contents-not-read": "a disk image; its files are not listed yet (P4a)",
}


class Refused(Exception):
    """A file that is not read as a package: the verdict and why."""

    def __init__(self, verdict, why):
        super().__init__(why)
        self.verdict = verdict
        self.why = why


def damaged(why):
    return Refused("damaged", why)


class Source:
    """The file, read only at places checked against its size."""

    def __init__(self, f, size):
        self.f = f
        self.size = size

    def read(self, at, n, what):
        if at + n > self.size:
            raise damaged(f"{what} ends after the end of the file")
        self.f.seek(at)
        data = self.f.read(n)
        if len(data) != n:
            raise damaged(f"{what} could not be read whole")
        return data


def parse_sfo(b):
    """param.sfo: little-endian; a header, 16-byte rows, a key table, a value table."""
    if len(b) < 20 or b[:4] != b"\0PSF":
        raise damaged("param.sfo has no PSF signature")
    keys, values, count = struct.unpack_from("<III", b, 8)
    if 20 + 16 * count > len(b):
        raise damaged("param.sfo's table is cut")
    out = {}
    room = len(b)  # what the rows name together: overlapping rows would multiply a small file in memory
    for i in range(count):
        key_at, fmt, used, _room, at = struct.unpack_from("<HHIII", b, 20 + 16 * i)
        start = keys + key_at
        end = b.find(b"\0", start)
        if end < 0 or values + at + used > len(b):
            raise damaged("a param.sfo row points outside the file")
        room -= end - start + used
        if room < 0:
            raise damaged("param.sfo's rows overlap")
        raw = b[values + at:values + at + used]
        key = b[start:end].decode("utf-8", "replace")
        if fmt == 0x0404:
            if used != 4:
                raise damaged("a param.sfo number is not 4 bytes")
            out[key] = struct.unpack("<I", raw)[0]
        else:
            out[key] = raw.rstrip(b"\0").decode("utf-8", "replace")
    return out


def parse_param_json(b):
    try:
        j = json.loads(b.decode("utf-8-sig"))
    except (ValueError, RecursionError):
        raise damaged("param.json is not valid JSON") from None
    if not isinstance(j, dict):
        raise damaged("param.json is not an object")
    return j


def text(v):
    return v if isinstance(v, str) else None


def ps5_name(j):
    """The launcher's own rule (shell/launcher/param.h): the default language's name, else en-US's."""
    loc = j.get("localizedParameters")
    if not isinstance(loc, dict):
        return None
    for lang in (loc.get("defaultLanguage"), "en-US"):
        one = loc.get(lang) if isinstance(lang, str) else None
        if isinstance(one, dict) and isinstance(one.get("titleName"), str):
            return one["titleName"]
    return None


class Container:
    """The \\x7FCNT container: its header and its entry table, each place checked."""

    def __init__(self, src, base):
        self.src, self.base = src, base
        h = src.read(base, HEADER, "the package header")
        if h[:4] != CNT:
            raise damaged("the container has the wrong magic")
        self.type, = struct.unpack_from(">I", h, 0x04)
        count, = struct.unpack_from(">I", h, 0x10)
        again, = struct.unpack_from(">H", h, 0x16)
        table, = struct.unpack_from(">I", h, 0x18)
        body, body_size = struct.unpack_from(">QQ", h, 0x20)
        self.content_id = h[0x40:0x64].rstrip(b"\0").decode("ascii", "replace")
        self.content_type, = struct.unpack_from(">I", h, 0x74)
        self.end = base + body + body_size
        self.flags, = struct.unpack_from(">I", h, 0x78)
        self.image, self.image_size = struct.unpack_from(">QQ", h, 0x410)
        self.package_size, = struct.unpack_from(">Q", h, 0x430)
        if count != again:
            raise damaged("the two entry counts differ")
        end = body + body_size
        if base + end > src.size:
            raise damaged("the entries' area ends after the end of the file")
        if table < body or table + 32 * count > end:
            raise damaged("the entry table is cut: it ends after the entries' area")
        rows = src.read(base + table, 32 * count, "the entry table")
        self.entries = {}
        for i in range(count):
            ident, _name, flags, _flags2, at, size = struct.unpack_from(">6I", rows, 32 * i)
            if at + size > end:
                raise damaged(f"entry {ident:#06x} ends after the entries' area")
            if ident in self.entries:
                raise damaged(f"entry {ident:#06x} is there twice")
            self.entries[ident] = (flags, at, size)

    def entry(self, ident, limit):
        """An entry's bytes; None when it is absent or encrypted."""
        flags, at, size = self.entries.get(ident, (1 << 31, 0, 0))
        if flags >> 31:
            return None
        if size > limit:
            raise damaged(f"entry {ident:#06x} is larger than Ariel reads")
        return self.src.read(self.base + at, size, f"entry {ident:#06x}")


def image_state(src, c, superblock, platform):
    """clear, encrypted, or unreadable (no image superblock where one belongs)."""
    if not c.image <= superblock <= c.image + c.image_size - 0x380:
        raise damaged("the image's superblock is outside the image")
    b = src.read(superblock, 0x380, "the image's superblock")
    if struct.unpack_from("<Q", b, 8)[0] != PFS_MAGIC:
        return "unreadable"
    version, = struct.unpack_from("<Q", b, 0)
    if version != PFS_VERSION[platform]:
        raise Refused("unknown-format", f"image version {version} is not known on the {platform}")
    if not struct.unpack_from("<H", b, 0x1C)[0] & PFS_ENCRYPTED or platform == "PS5" and b[0x370:0x380] == PLAIN_SEED:
        return "clear"
    return "encrypted"


def read_icon(c, row):
    icon = c.entry(ID_ICON, MAX_ICON)
    if icon is None:
        return
    if icon[:8] != PNG or icon[12:16] != b"IHDR" or len(icon) < 24:
        raise damaged("the icon is not a PNG")
    row["icon"] = "%dx%d" % struct.unpack_from(">II", icon, 16)
    row["private"]["icon"] = icon


def whole(src, c, base_name):
    """The file holds the whole package, or it is refused as one part of a split one or as cut."""
    need = max(c.package_size, c.image + c.image_size)
    if need > src.size:
        raise cut(base_name, "the file is smaller than its package")


def cut(base_name, why):
    if re.search(r"_\d+\.pkg$", base_name, re.I):
        return Refused("incomplete-split", "one part of a split package")
    return damaged(why)


def read_ps4(src, c, base_name, row):
    whole(src, c, base_name)
    param = c.entry(ID_PARAM_SFO, MAX_PARAM)
    if param is None:
        raise damaged("no readable param.sfo")
    sfo = parse_sfo(param)
    row["kind"] = KIND_PS4.get(sfo.get("CATEGORY"), "unknown")
    # APP_VER is the application's own version (an update's is the new one); an add-on has VERSION only.
    row["version"] = text(sfo.get("APP_VER")) or text(sfo.get("VERSION"))
    row["private"].update(name=sfo.get("TITLE"), title_id=sfo.get("TITLE_ID"))
    read_icon(c, row)
    if c.image < c.end:
        raise damaged("the image starts inside the entries' area")
    row["image"] = image_state(src, c, c.image, "PS4")


def read_ps5(src, first, base_name, row):
    if first[5] == STORE_PS5:
        row["store"] = True
    elif first[5]:
        raise Refused("unknown-format", f"first block byte 5 is {first[5]:#04x}, a value no source names")
    image, image_size, superblock = struct.unpack_from("<QQQ", first, 0x10)
    at, = struct.unpack_from("<Q", first, 0x58)
    if at + HEADER > src.size:
        raise cut(base_name, "the container is after the end of the file")
    c = Container(src, at)
    if c.type != TYPE_PS5:
        raise Refused("unknown-format", f"container type {c.type:#x} in a PS5 package")
    if (image, image_size) != (c.image, c.image_size):
        raise damaged("the first block and the container disagree on the image's place or size")
    if image != IMAGE_PS5:
        raise damaged(f"the image is at {image:#x}, not right after the first block")
    if image + image_size > at:
        raise damaged("the image does not end before the container")
    row["private"]["content_id"] = c.content_id
    row["kind"] = KIND_PS5.get(c.content_type, "unknown")
    if row["kind"] == "base" and c.flags & PATCH_FLAGS:
        row["kind"] = "update"
    whole(src, c, base_name)
    param = c.entry(ID_PARAM_JSON, MAX_PARAM)
    if param is None:
        raise damaged("no readable param.json")
    j = parse_param_json(param)
    row["version"] = text(j.get("contentVersion"))
    row["private"].update(name=ps5_name(j), title_id=j.get("titleId"))
    read_icon(c, row)
    row["image"] = image_state(src, c, superblock, "PS5")


def read_exfat(src, row):
    """The boot sector only. Microsoft, "exFAT file system specification", section 3.1."""
    b = src.read(0, 512, "the boot sector")
    row.update(platform="-", kind="disk image")
    if b[510:] != b"\x55\xaa" or not 9 <= b[108] <= 12:
        raise damaged("the exFAT boot sector is not valid")
    if struct.unpack_from("<Q", b, 72)[0] << b[108] > src.size:
        raise damaged("the file is smaller than its exFAT volume")
    row["verdict"] = "contents-not-read"


def verdict(row):
    if row["image"] != "clear":
        return "encrypted-image"
    if row["kind"] in ("update", "add-on"):
        return row["kind"] + "-not-supported"
    if row["kind"] == "unknown":
        raise Refused("unknown-format", "a kind of package Ariel does not know")
    return "ready"


def read_package(f, size, base_name=""):
    """One file's row. row["private"] holds what may only be written under private/."""
    row = dict(platform="?", kind="?", version=None, icon=None, image="?", size=size, store=False,
               verdict=None, why=None, private={})
    src = Source(f, size)
    try:
        if size < 4:
            raise Refused("unknown-format", "too small to be a package")
        magic = src.read(0, min(size, 11), "the magic")
        if magic[3:] == b"EXFAT   ":
            read_exfat(src, row)
        elif magic[:4] == FIH:
            row["platform"] = "PS5"
            read_ps5(src, src.read(0, 0x100, "the first block"), base_name, row)
        elif magic[:4] == LIH:
            # a PS5 update made of the changed blocks only: recognised, not read further
            row.update(platform="PS5", kind="update", verdict="update-not-supported")
            if struct.unpack_from("<Q", src.read(0, 0x20, "the first block"), 0x18)[0] > size:
                raise cut(base_name, "the file is smaller than its package")
        elif magic[:4] == CNT:
            c = Container(src, 0)
            row["private"]["content_id"] = c.content_id
            if c.type == TYPE_PS5:
                row["platform"] = "PS5"
                raise Refused("incomplete-split", "a PS5 container alone, without its image")
            if c.type != TYPE_PS4:
                raise Refused("unknown-format", f"container type {c.type:#x} is not known")
            row["platform"] = "PS4"
            read_ps4(src, c, base_name, row)
        else:
            if re.search(r"_[1-9]\d*\.pkg$", base_name, re.I):
                raise Refused("incomplete-split", "named as a later part of a split package")
            raise Refused("unknown-format", "wrong magic: not a package")
        row["verdict"] = row["verdict"] or verdict(row)
        row["why"] = REASONS[row["verdict"]]
        if row["image"] == "unreadable":
            row["why"] = "no image superblock in clear: a store package, or damaged"
    except Refused as e:
        row["verdict"], row["why"] = e.verdict, e.why
    except OSError as e:
        # the number only: the system's text would carry the file's name
        row["verdict"], row["why"] = "io " + errno.errorcode.get(e.errno, str(e.errno)), "the file could not be read"
    if row["store"]:
        # whatever else is wrong with it, a store package is refused as one
        row["verdict"], row["why"] = "encrypted-store", REASONS["encrypted-store"]
    return row


def find(paths):
    """The files, sorted, and how many folders could not be read."""
    out, failed = set(), []
    for p in paths:
        if os.path.isdir(p):
            for folder, _dirs, files in os.walk(p, onerror=failed.append):
                out.update(os.path.join(folder, n) for n in files if n.lower().endswith((".pkg", ".exfat")))
        else:
            out.add(p)
    return sorted(out), len(failed)


def inside(path, root):
    path, root = (os.path.normcase(os.path.realpath(p)) for p in (path, root))
    return path == root or path.startswith(root.rstrip(os.sep) + os.sep)


def write_details(folder, number, path, row):
    p = row["private"]
    icon = p.pop("icon", None)
    if icon:
        with open(os.path.join(folder, f"{number}-icon.png"), "wb") as o:
            o.write(icon)
    with open(os.path.join(folder, f"{number}.json"), "w", encoding="utf-8", errors="replace", newline="\n") as o:
        json.dump(dict(file=path, **row), o, ensure_ascii=False, indent=1)
        o.write("\n")


def main(argv=None, private=os.path.join(REPO, "private")):
    ap = argparse.ArgumentParser(description="Kind, name, icon and verdict of PS4 and PS5 packages; read only.")
    ap.add_argument("path", nargs="+")
    ap.add_argument("--details", metavar="DIR", help="write names, ids and icons here (inside private/ only)")
    a = ap.parse_args(argv)
    if a.details:
        if not inside(a.details, private):
            print("pkgread: --details holds title names and ids: it must be a folder inside private/", file=sys.stderr)
            return 2
        os.makedirs(a.details, exist_ok=True)
    files, unread = find(a.path)
    if unread:
        print(f"pkgread: {unread} folder(s) could not be read", file=sys.stderr)
    if not files:
        print("pkgread: no package found", file=sys.stderr)
        return 2
    print(f"{'#':>3}  {'size':>14}  {'system':6}  {'kind':11}  {'version':10}  {'icon':9}  {'image':10}  verdict")
    bad = unread > 0
    for number, path in enumerate(files, 1):
        try:
            with open(path, "rb") as f:
                row = read_package(f, os.fstat(f.fileno()).st_size, os.path.basename(path))
        except OSError as e:
            print(f"{number:>3}  could not be opened: {errno.errorcode.get(e.errno, e.errno)}")
            bad = True
            continue
        bad |= row["verdict"] in ("damaged", "unknown-format", "incomplete-split") or row["verdict"].startswith("io ")
        # a version is printed only in the form of one: it comes from the file and could hold anything
        version = row["version"] if re.fullmatch(r"[0-9.]{1,10}", row["version"] or "") else "-"
        print(f"{number:>3}  {row['size']:>14}  {row['platform']:6}  {row['kind']:11}  {version:10}  "
              f"{row['icon'] or '-':9}  {row['image']:10}  {row['verdict']}: {row['why']}")
        if a.details:
            write_details(a.details, number, path, row)
    return 1 if bad else 0


if __name__ == "__main__":
    sys.exit(main())
