#!/usr/bin/env bash
# SPDX-License-Identifier: MIT
# Clean-room cut for research/clean-room/lot6-tests.md. Run from the repository root, once, WITHOUT
# opening this file or the lines it removes:
#     bash research/clean-room/cuts/lot6.sh
# Each block is found by its own hash, not by a hash of the whole file: other lots change other parts
# of some of these files, and line numbers may have moved. Every block is found first; if one is
# missing or found twice, nothing is changed (exit 1): ask the main session. Only file names and
# counts are printed.
set -euo pipefail
if [ ! -f tools/clean_room_cut.py ] || [ ! -d system ]; then
	echo "lot6 cut: run from the repository root" >&2
	exit 2
fi
python -I - <<'PY'
import hashlib
import subprocess
import sys

SPEC = "research/clean-room/lot6-tests.md"
# file, first and last line on 2026-12-22 (for the length; the place is searched), sha256 of the lines
# joined by a line feed
BLOCKS = """
system/test_equeue.c 120 140 8b6c1fb5b8cbef3525c7b6a2e9b807f7c57c597858536a087fa674f5ca144cc3
system/test_equeue.c 184 335 c7c52c61aebcef10711457b724fcab19b97bbd5922fe07cd7b05e34767d4e3e5
system/test_equeue.c 399 408 bb294cbd9e2fa6b677e83c15a12e4b924c2c7d96db1970a7ee13809645503a60
system/test_equeue.c 419 423 189b779d4eb6d876b2b9a715a404da789e70ce2e602b446ecdbf35dbe75c013b
system/test_equeue.c 431 431 b549f1e30d46f47cee4fff7294de71f2d194067ff3b6c5ba776c02f2903ba389
system/test_agc_driver.c 233 270 431ea472a7b3331588e3883dc1d651b89cba092f635dd7c4ba434792fb5bcf99
system/test_agc_driver.c 272 287 74d801ba28f059c25fcb95c7be7fa6991159c3c6b99cebed2b08a5024d352517
system/test_agc_driver.c 308 311 fae35ee7c48eaf729d5d8737edcb2db8ef07d0bed382003dfdfee23f61c790e0
system/test_ime_dialog.c 159 170 1280d5048f19d21017d9b2c83f69e1bd93b83a5ab729f0b30a841d8f9220bcdb
system/test_ime_dialog.c 188 196 b751808a4d119ab0d12ee43438950803f58a18df1a23393fd08513357f11139c
system/test_ime_dialog.c 221 221 6fee9ddc8e9438c72ed13838dca3c9286d9d4e99338e5c09b0a8c2cd5a015227
system/test_ime_dialog.c 225 227 bc3a08de8bb261be3d1abf119d03bc565d3aa12cc981c1c898cdb2d1fe6fe268
system/test_ime_dialog.c 236 355 56c1d0288b4c41c1f01c95c6789e880c7d099572bfe9e1877fe2a5fb8c14db87
system/test_audio_out2.c 72 81 bd2ed25d4fd75897c917b9a0627d35815f001a2320848a35362058cf79ee4bbf
system/test_audio_out2.c 850 864 955fd578d5966d1bf86f6f8e696802dd9b890ea30c618323a366494067d2b94b
system/test_audio_out2.c 945 955 2bf2ed6487e786b81bb79b45071a05cc62b290b3f2d53817352ae72b89a60db7
system/test_audio_out2.c 992 1015 7eb73be829c698167a5011a84b5ce9423ac63628d6fc280988f261e25f3cee86
system/test_audio_out.c 253 258 e15cd0f74ac12db3627527538b03df658d2a0e7b43b2bc15e6da4e5234b72a88
system/test_rtc.c 100 109 3f9708868e116ee619b5c510e6827200b79b793ba541363bc21707fb02f762cd
system/test_rtc.c 169 198 0f9511afb9021a790aa0306948fdaf270cf13c3cb95bdb7ad1bf90d4c0f59c49
system/test_net.c 546 555 23994314ae644be1936a02bc7995d7f86690e035c50cb3f884d970d81544c878
system/test_net.c 902 926 644bfb9ed9aa3209116222c820094fa8d7ac7010a40f372c6dd8e4baf23791a9
system/test_net.c 2636 2644 6bea5e19fde52c1d516749128dab3cc3f329b5fe7960251b051481a7d1c4a0ba
system/test_files.c 1834 1838 32534c5cec9bffd9e13974e7e43ef363e2542739fd442e2a06de7f29f6e101c8
"""

lines, spans = {}, {}
for row in BLOCKS.split("\n"):
    if not row:
        continue
    name, a, b, want = row.split()
    size = int(b) - int(a) + 1
    if name not in lines:
        with open(name, "rb") as f:
            lines[name] = f.read().replace(b"\r\n", b"\n").split(b"\n")
    text = lines[name]
    at = [i for i in range(len(text) - size + 1)
          if hashlib.sha256(b"\n".join(text[i:i + size])).hexdigest() == want]
    if len(at) != 1:
        sys.exit(f"lot6 cut: a block of {name} was found {len(at)} times (it changed since the spec, or "
                 "the cut already ran); nothing changed; ask the main session")
    spans.setdefault(name, []).append((at[0] + 1, at[0] + size))

for name, ranges in spans.items():
    done = subprocess.run([sys.executable, "-I", "tools/clean_room_cut.py", name]
                          + [f"lines:{a}-{b}" for a, b in ranges] + ["--spec", SPEC],
                          stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
    if done.returncode:
        sys.exit(f"lot6 cut: FAILED on {name} (that file is unchanged; the ones printed above are cut); "
                 "give this to the spec writer")
    print(f"lot6 cut: {name}: {len(ranges)} ranges, {sum(b - a + 1 for a, b in ranges)} lines removed")
PY
echo "lot6 cut: done; write the new checks from research/clean-room/lot6-tests.md"
