#!/usr/bin/env bash
# SPDX-License-Identifier: MIT
# The controls of os/kernel/patch-state.sh on fake trees in a temporary folder (os/build.sh
# selftest, 20). No Buildroot, no build volume: a patch dir shaped like
# os/br2-external/patches/linux (two *.patch and the linux.hash beside them) and a "linux" folder
# with the .applied_patches_list apply-patches.sh writes (line 118: one "${path}/${patch}" per
# line, in the order applied). ARIEL_PATCH_STATE points at another copy of the script (a mutation).
set -uo pipefail

ps="${ARIEL_PATCH_STATE:-$(dirname "$0")/patch-state.sh}"
t="$(mktemp -d)"; trap 'rm -rf "$t"' EXIT
bad=0; n=0
ok()   { n=$((n+1)); echo "PASS patch-state: $1"; }
fail() { n=$((n+1)); bad=$((bad+1)); echo "FAIL patch-state: $1"; }
ver=6.18.62

fresh() {          # a patch dir and a tree patched with it, the fingerprint recorded
    rm -rf "$t/p" "$t/l"; mkdir -p "$t/p" "$t/l"
    printf -- '--- a/x\n+++ b/x\n@@ -1 +1 @@\n-a\n+b\n' > "$t/p/0001-one.patch"
    printf -- '--- a/y\n+++ b/y\n@@ -1 +1 @@\n-c\n+d\n' > "$t/p/0002-two.patch"
    echo 'sha256  0000  linux-6.18.62.tar.xz' > "$t/p/linux.hash"
    printf '/work/os/br2-external/patches/linux/%s\n' 0001-one.patch 0002-two.patch > "$t/l/.applied_patches_list"
    bash "$ps" record "$t/l" "$ver" "$t/p" >/dev/null
}
decision() { bash "$ps" decide "$t/l" "$ver" "$t/p" | cut -d: -f1; }

# The base: a tree recorded with this patch set is kept.
fresh
if [ -f "$t/l/.ariel-patches.sha256" ] && [ "$(decision)" = keep ]; then ok "the same patches: keep"
else fail "the same patches were not kept"; fi

# A file Buildroot does not apply (not *.patch: linux.hash, a .patch.conditional) changes nothing.
fresh; echo changed >> "$t/p/linux.hash"; echo x > "$t/p/0003-off.patch.conditional"
if [ "$(decision)" = keep ]; then ok "control: linux.hash and a .patch.conditional changed: keep"
else fail "control: a file Buildroot does not apply forced a clean"; fi

# Controls: each change of the set, or no fingerprint, must clean.
fresh; cp "$t/p/0002-two.patch" "$t/p/0003-three.patch"
[ "$(decision)" = clean ] && ok "control: an extra patch: clean" || fail "control: an extra patch was kept"
fresh; echo '+e' >> "$t/p/0001-one.patch"
[ "$(decision)" = clean ] && ok "control: a patch's content changed: clean" || fail "control: a changed patch was kept"
fresh; mv "$t/p/0002-two.patch" "$t/p/0002-renamed.patch"
[ "$(decision)" = clean ] && ok "control: a patch renamed: clean" || fail "control: a renamed patch was kept"
fresh; rm "$t/p/0002-two.patch"
[ "$(decision)" = clean ] && ok "control: a patch removed: clean" || fail "control: a removed patch was kept"
fresh; rm "$t/l/.ariel-patches.sha256"
[ "$(decision)" = clean ] && ok "control: no fingerprint: clean" || fail "control: a tree without a fingerprint was kept"
fresh
if [ "$(bash "$ps" decide "$t/l" 6.18.63 "$t/p" | cut -d: -f1)" = clean ]; then ok "control: another kernel version: clean"
else fail "control: another kernel version was kept"; fi
fresh; rm -rf "$t/l"
[ "$(decision)" = keep ] && ok "no tree: keep (the build extracts and patches)" || fail "no tree: a clean was asked"

# The applied list: exactly the patch dir's names, in order.
fresh
bash "$ps" check-applied "$t/l" "$t/p" >/dev/null && ok "the applied list names the patches" || fail "the applied list of the base failed"
fresh; sed -i '/0002-two.patch/d' "$t/l/.applied_patches_list"
if out="$(bash "$ps" check-applied "$t/l" "$t/p")"; then fail "control: a patch not applied passed"
elif grep -qF "not applied: 0002-two.patch" <<<"$out"; then ok "control: a patch missing from the applied list fails"
else fail "control: failed, but not on the missing patch"; echo "$out"; fi
fresh; echo /opt/buildroot/linux/0009-extra.patch >> "$t/l/.applied_patches_list"
if out="$(bash "$ps" check-applied "$t/l" "$t/p")"; then fail "control: an extra applied patch passed"
elif grep -qF "not in the patch dir: 0009-extra.patch" <<<"$out"; then ok "control: an extra name in the applied list fails"
else fail "control: failed, but not on the extra name"; echo "$out"; fi
fresh; printf '/w/%s\n' 0002-two.patch 0001-one.patch > "$t/l/.applied_patches_list"
bash "$ps" check-applied "$t/l" "$t/p" >/dev/null && fail "control: patches applied in another order passed" \
    || ok "control: the applied list in another order fails"
fresh; : > "$t/l/.applied_patches_list"
bash "$ps" check-applied "$t/l" "$t/p" >/dev/null && fail "control: an empty applied list passed (the stale tree's case)" \
    || ok "control: an empty applied list fails (the tree extracted before the patches)"

# record writes the fingerprint only over a tree whose applied list holds.
fresh; rm "$t/l/.ariel-patches.sha256"; : > "$t/l/.applied_patches_list"
if bash "$ps" record "$t/l" "$ver" "$t/p" >/dev/null; then fail "control: record passed on an unpatched tree"
elif [ -e "$t/l/.ariel-patches.sha256" ]; then fail "control: record wrote a fingerprint on an unpatched tree"
else ok "control: record refuses an unpatched tree and writes no fingerprint"; fi

# Refused layouts: a series file and a version folder (the fingerprint would not see them).
fresh; echo 0001-one.patch > "$t/p/series"
bash "$ps" decide "$t/l" "$ver" "$t/p" >/dev/null 2>&1; [ $? = 2 ] && ok "control: a series file is refused" || fail "control: a series file was taken"
fresh; mkdir "$t/p/$ver"
bash "$ps" decide "$t/l" "$ver" "$t/p" >/dev/null 2>&1; [ $? = 2 ] && ok "control: a version folder is refused" || fail "control: a version folder was taken"

# record with the fingerprint taken before the build refuses a patch set changed since.
fresh; before="$(bash "$ps" fingerprint "$ver" "$t/p")"; rm "$t/l/.ariel-patches.sha256"
echo '+e' >> "$t/p/0001-one.patch"
if bash "$ps" record "$t/l" "$ver" "$t/p" "$before" >/dev/null; then fail "control: record passed with a patch changed during the build"
elif [ -e "$t/l/.ariel-patches.sha256" ]; then fail "control: record wrote a fingerprint for a patch changed during the build"
else ok "control: a patch changed during the build: record refuses, no fingerprint"; fi
fresh; before="$(bash "$ps" fingerprint "$ver" "$t/p")"
if bash "$ps" record "$t/l" "$ver" "$t/p" "$before" >/dev/null && [ "$(cat "$t/l/.ariel-patches.sha256")" = "$before" ]; then
    ok "record with an unchanged patch set writes the fingerprint taken before"
else fail "record with the fingerprint taken before failed"; fi

echo "patch-state-test: $n checks, $bad failure(s)"
[ "$bad" -eq 0 ]
