#!/usr/bin/env bash
# SPDX-License-Identifier: MIT
# The SDK built by Buildroot's toolchain (package ariel-sdk), checked in the builder:
#
#   1. every object of libariel.a links (--whole-archive) against the image's own libdrm,
#      libdrm_amdgpu and glibc, into a program with an empty main: an SDK call the image's
#      libdrm 2.4.124 lacks (the SDK is developed on Bazzite against 2.4.134) is an undefined
#      reference here. The libdrm / libdrm_amdgpu names libariel.a asks for are counted, and each
#      is looked up in the target's .so (nm -D --defined-only).
#   2. controls: the same link with one more object calling a function no library defines
#      (amdgpu_ariel_control_absent) must fail, on that name only; the name lookup must report
#      that name missing, and only it.
#   3. sdk/test_display_flip (built by the package) runs under the target's own loader and
#      libraries and exits 0 (its expectations: sdk/PROPOSAL-display-flip-bound.md).
#
# Usage (os/build.sh selftest): sdk-test.sh <Buildroot output dir>. Prints PASS / FAIL lines;
# exit 0 when none failed. Writes only under a temporary directory.
set -uo pipefail
out="${1:?usage: sdk-test.sh <buildroot output dir>}"
cc="$out/host/bin/x86_64-buildroot-linux-gnu-gcc"
nm="$out/host/bin/x86_64-buildroot-linux-gnu-nm"
lib="$out/staging/usr/lib/libariel.a"
t="$out/target"
flip="$out/build/ariel-sdk/build/test_display_flip"
bad=0
pass() { echo "PASS sdk: $*"; }
fail() { echo "FAIL sdk: $*"; bad=$((bad+1)); }

for f in "$cc" "$nm" "$lib" "$flip"; do
    [ -e "$f" ] || { echo "FAIL sdk: $f missing (run 'os/build.sh build' first)"; exit 1; }
done
tmp="$(mktemp -d)"; trap 'rm -rf "$tmp"' EXIT
echo 'int main(void) { return 0; }' > "$tmp/main.c"
echo 'void amdgpu_ariel_control_absent(void); void ariel_control_call(void) { amdgpu_ariel_control_absent(); }' > "$tmp/control.c"
link() {   # link() <extra objects...>: libariel.a whole, the image's libraries, as the launcher does
    "$cc" -o "$tmp/a.out" "$tmp/main.c" "$@" -Wl,--whole-archive "$lib" -Wl,--no-whole-archive \
          -ldrm_amdgpu -ldrm -lm 2>&1
}

# 1. The whole archive links; the libdrm names it asks for are in the target's libraries.
if msg="$(link)"; then
    pass "libariel.a ($(ar t "$lib" | wc -l) objects) links whole against the image's libdrm, libdrm_amdgpu, libm, libc"
else
    fail "libariel.a does not link against the image's libraries"; echo "$msg" | head -20
fi
want="$("$nm" -u "$lib" | awk '{print $2}' | grep -E '^(amdgpu_|drm)' | sort -u)"
have="$( { "$nm" -D --defined-only "$t/usr/lib/libdrm.so.2"; "$nm" -D --defined-only "$t/usr/lib/libdrm_amdgpu.so.1"; } \
         | awk '{print $3}' | sed 's/@.*//' | sort -u)"
missing="$(comm -23 <(echo "$want") <(echo "$have"))"
n_amd="$(grep -c '^amdgpu_' <<<"$want")"; n_drm="$(grep -c '^drm' <<<"$want")"
if [ -n "$want" ] && [ -z "$missing" ]; then
    pass "the $n_amd libdrm_amdgpu and $n_drm libdrm names libariel.a calls are defined by the target's .so files"
else
    fail "names libariel.a calls that the target's libdrm lacks: $(echo $missing)"
fi

# 2. Controls: a call no library defines must fail the link, on that name only; and the name
#    lookup must report that name missing, and only it.
miss_ctl="$(comm -23 <(printf '%s\namdgpu_ariel_control_absent\n' "$want" | sort -u) <(echo "$have"))"
if [ "$miss_ctl" = amdgpu_ariel_control_absent ]; then
    pass "control: the lookup reports amdgpu_ariel_control_absent missing, and only it"
else
    fail "control: the lookup gave '$(echo $miss_ctl)', not amdgpu_ariel_control_absent alone"
fi
"$cc" -c -o "$tmp/control.o" "$tmp/control.c"
if msg="$(link "$tmp/control.o")"; then
    fail "control: a call to amdgpu_ariel_control_absent linked"
elif grep -q "undefined reference to .amdgpu_ariel_control_absent'" <<<"$msg" \
     && [ "$(grep -c 'undefined reference' <<<"$msg")" = 1 ]; then
    pass "control: a call to amdgpu_ariel_control_absent fails the link (the only undefined name)"
else
    fail "control: the link failed, but not only on amdgpu_ariel_control_absent"; echo "$msg" | head -20
fi

# 3. The board-free test, under the target's own loader and libraries (no DRM device needed).
if msg="$("$t/lib/ld-linux-x86-64.so.2" --library-path "$t/lib:$t/usr/lib" "$flip" 2>&1)"; then
    pass "test_display_flip exits 0 under the target's loader ($(sed -n 's/^test_display_flip: //p' <<<"$msg"))"
else
    fail "test_display_flip under the target's loader"; echo "$msg" | tail -20
fi

echo "sdk-test: $bad failure(s)"
[ "$bad" -eq 0 ]
