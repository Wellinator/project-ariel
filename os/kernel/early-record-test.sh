#!/usr/bin/env bash
# SPDX-License-Identifier: MIT
# The control of the kernel fingerprint's early record (os/build.sh, patch_then_record; selftest
# 23): os/build.sh's own build steps (ARIEL_STEPS, the text `os/build.sh build` runs) run against a
# fake Buildroot output tree in a temporary folder, with a fake `make` first on PATH whose full
# build (`make -C <out>` with no target) patches the kernel tree as Buildroot would and then fails,
# as a rootfs, genimage or post-image failure does. The next build's `decide` must keep the tree.
# Control: the same steps with the first fingerprint record removed (the order before
# 2026-12-17) must leave a tree the next build cleans. The real patch dir (/work/os, read only) and
# os/kernel/patch-state.sh are used; nothing outside the temporary folder is written.
set -uo pipefail

steps="${ARIEL_STEPS:?ARIEL_STEPS: the build steps of os/build.sh}"
ver="${1:?usage: early-record-test.sh LINUX_VERSION}"
ps=/work/os/kernel/patch-state.sh
pd=/work/os/br2-external/patches/linux
t="$(mktemp -d)"; trap 'rm -rf "$t"' EXIT
bad=0; n=0
ok()   { n=$((n+1)); echo "PASS early-record: $1"; }
fail() { n=$((n+1)); bad=$((bad+1)); echo "FAIL early-record: $1"; }

mkdir -p "$t/bin"
cat > "$t/bin/make" <<'EOF'
#!/usr/bin/env bash
# The fake make: logs its call; extract+patch (apply-patches.sh's list, line 118) on linux-patch or
# on the full build; linux-dirclean removes the tree; the full build fails after the kernel.
echo "make $*" >> "$T/make.log"
dir=""; targets=()
while [ $# -gt 0 ]; do
    case "$1" in -C) dir="$2"; shift 2 ;; -s) shift ;; *=*) shift ;; *) targets+=("$1"); shift ;; esac
done
[ "$dir" = /opt/buildroot ] && exit 0
ldir="$dir/build/linux-$VER"
patch() {
    [ -f "$ldir/.stamp_patched" ] && return 0
    mkdir -p "$ldir"
    bash "$PS" list "$PD" | sed "s|^|$PD/|" > "$ldir/.applied_patches_list"
    touch "$ldir/.stamp_patched"
}
if [ "${#targets[@]}" -eq 0 ]; then
    patch; echo "fake make: the kernel built, then the root file system failed"; exit 1
fi
for g in "${targets[@]}"; do
    case "$g" in linux-dirclean) rm -rf "$ldir" ;; linux-patch) patch ;; esac
done
exit 0
EOF
chmod +x "$t/bin/make"

run() {            # STEPS: one build in a fresh fake output tree whose kernel tree has no fingerprint
    local out="$t/arielos"
    rm -rf "$out" "$t/make.log"
    mkdir -p "$out/build/linux-$ver"          # a stale tree: extracted, no fingerprint
    PATH="$t/bin:$PATH" T="$t" VER="$ver" PS="$ps" PD="$pd" \
        bash -c "${1//\/build\/arielos/$out}" > "$t/run.log" 2>&1
    echo "$?"
}
decision() { bash "$ps" decide "$t/arielos/build/linux-$ver" "$ver" "$pd" | cut -d: -f1; }

grep -q "patch-state.sh record" <<<"$steps" || { echo "FAIL early-record: the steps record no fingerprint"; exit 1; }

# The steps as built: the failure after the kernel leaves a fingerprint, the next build keeps it.
rc="$(run "$steps")"
if [ "$rc" != 0 ] && grep -q "fake make: the kernel built, then the root file system failed" "$t/run.log"; then
    ok "the build failed after the kernel (exit $rc)"
else fail "the fake build did not fail where expected (exit $rc)"; tail -5 "$t/run.log"; fi
grep -q "^kernel: clean" "$t/run.log" && ok "the stale tree without a fingerprint was cleaned first" \
    || { fail "the stale tree was not cleaned"; tail -5 "$t/run.log"; }
if [ "$(grep -n 'linux-patch' "$t/make.log" | head -1 | cut -d: -f1)" -lt "$(grep -nx "make -C $t/arielos" "$t/make.log" | head -1 | cut -d: -f1)" ] 2>/dev/null; then
    ok "linux-patch runs before the full build"
else fail "linux-patch does not run before the full build"; cat "$t/make.log"; fi
[ -f "$t/arielos/build/linux-$ver/.ariel-patches.sha256" ] && ok "the fingerprint is in the tree after the failure" \
    || fail "no fingerprint after the failure"
[ "$(decision)" = keep ] && ok "the next build keeps the kernel tree" || fail "the next build cleans the kernel tree"

# Control: the first record removed (the order before 2026-12-17).
mut="$(awk '!d && /patch-state.sh record/ {print "            true"; d=1; next} 1' <<<"$steps")"
if [ "$mut" = "$steps" ]; then fail "control: the mutation did not apply"
else
    rc="$(run "$mut")"
    [ ! -f "$t/arielos/build/linux-$ver/.ariel-patches.sha256" ] && [ "$(decision)" = clean ] \
        && ok "control: without the early record the same failure leaves a tree the next build cleans" \
        || fail "control: without the early record the tree is still kept"
fi

echo "early-record-test: $n checks, $bad failure(s)"
[ "$bad" -eq 0 ]
