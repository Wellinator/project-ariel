#!/usr/bin/env bash
# SPDX-License-Identifier: MIT
# The controls of os/build.sh's host side (os/build.sh selftest, 24), run on the host itself: its
# git, its bash and its pids are what the rules depend on (Git Bash on Windows). No container, no
# build volume: build.sh is sourced for its definitions (ARIEL_BUILD_SH_LIB=1), docker and the
# volume are stand-ins in a temporary folder. Each part has a mutation of build.sh's own function
# or string as its control, which the same checks must catch.
#   1. the build volume's name (os_suffix, os_volume, `build.sh volume-name DIR`) on scratch
#      worktrees: main, branches, board/<date>, a detached HEAD, ARIEL_OS_BUILD_VOLUME
#   2. the one-build lock (lock_take): two concurrent takers, exactly one wins; a live owner is
#      refused; a dead owner, an old unverifiable one and an old folder without an owner record are
#      taken over; released on exit and on TERM
#   3. the ccache wrapper's rebuild check (ccache_wrapper): a wrapper without ccache is rebuilt,
#      one with it is not
#   4. cmd_test's stamp: written only on a PASS, removed on a failure
#   5. cmd_build's inputs record: written only when the tree hashed the same after the build
#   6. the commit stamp: tree_commit on a scratch tree (clean, -dirty, no git); cmd_build, cmd_hot
#      and cmd_hot_launcher pass the tree's commit to the container (ARIEL_COMMIT), refuse to start
#      without one, and remove the stamp beside the output when the commit changed during the build;
#      the image's steps write os/out's stamp from the image's /etc/arielos-commit
#   7. the packages' source lists (source_lists): only the files git does not ignore, written by
#      cmd_build, cmd_hot and cmd_hot_launcher, copied by ariel-sdk, ariel-launcher and ariel-run
set -uo pipefail
os="$(cd "$(dirname "$0")" && pwd)"
t="$(mktemp -d)"; trap 'rm -rf "$t"' EXIT
# The tally goes to files: several parts run in subshells (their stand-ins stay there).
ok()   { echo p >> "$t/tally"; echo "PASS build-test: $1"; }
fail() { echo f >> "$t/tally"; echo "FAIL build-test: $1"; }
win()  { (cd "$1" && { pwd -W 2>/dev/null || pwd; }); }   # the path as git.exe takes it

export ARIEL_BUILD_SH_LIB=1 ARIEL_OS_LOCK="$t/lock/ariel-os-build.lock"
unset ARIEL_OS_BUILD_VOLUME ARIEL_OS_LOCK_STALE
# shellcheck source=build.sh
. "$os/build.sh"
set +e
trap 'rm -rf "$t"' EXIT
os_out="$t/out"   # the stamps beside the outputs: never the real os/out

mutate() {   # FUNCTION SED: redefine FUNCTION with SED applied to its text; 1 if nothing changed
    local src mut; src="$(declare -f "$1")"; mut="$(sed "$2" <<<"$src")"
    [ "$mut" != "$src" ] || return 1
    eval "$mut"
}

# ---- 1. The build volume's name -------------------------------------------------------------
r="$t/Project Ariel-x"; mkdir -p "$r"; rw="$(win "$r")"
g() { git -C "$rw" "$@" >/dev/null 2>&1; }
g init -q; g checkout -q -B main; g -c user.name=t -c user.email=t@t commit -q --allow-empty -m base
vol_cases() {   # FN: FN DIR prints the name; one line per case, "desc|expected|got"
    local fn="$1"
    g checkout -q main;                    echo "main|ariel-os-build|$($fn "$r")"
    g checkout -q -B Title-D;              echo "a branch Title-D|ariel-os-build-title-d|$($fn "$r")"
    g checkout -q -B Feat/S9_a.b;          echo "a branch Feat/S9_a.b|ariel-os-build-feat-s9_a.b|$($fn "$r")"
    g checkout -q -B board/2026-12-16-f;   echo "a batch branch board/2026-12-16-f|ariel-os-build-board|$($fn "$r")"
    g checkout -q --detach;                echo "a detached HEAD|ariel-os-build-wt-project-ariel-x|$($fn "$r")"
    g checkout -q Title-D
    echo "ARIEL_OS_BUILD_VOLUME on a branch|custom-vol|$(ARIEL_OS_BUILD_VOLUME=custom-vol $fn "$r")"
    g checkout -q main
}
cmd_name() { bash "$os/build.sh" volume-name "$1"; }
judge_vol() {   # LABEL FN: the number of wrong names
    local wrong=0 desc want got
    while IFS='|' read -r desc want got; do
        if [ "$want" = "$got" ]; then [ -z "$1" ] && ok "volume: $desc: $got"
        else wrong=$((wrong+1)); [ -z "$1" ] && fail "volume: $desc: $got, not $want"; fi
    done < <(vol_cases "$2")
    echo "$wrong" > "$t/wrong"
}
judge_vol "" cmd_name
judge_vol "" os_volume
[ "$(bash "$os/build.sh" volume-name)" = "$(os_volume "$os")" ] && ok "volume: no DIR names this worktree" \
    || fail "volume: volume-name without DIR differs from this worktree's"
# Controls: main not special; the path given to git unconverted (the defect of the 2026-12-17 commit on Git Bash).
( mutate os_suffix '/^ *main)$/{n; s/b= *$/:/}' \
    && judge_vol control os_volume && [ "$(cat "$t/wrong")" -gt 0 ] ) \
    && ok "control: main named like any branch, the checks see it" || fail "control: main named like any branch passed"
if [ "$(win "$r")" != "$r" ]; then
    ( mutate os_suffix 's/pwd -W 2> \/dev\/null || pwd/pwd/' && judge_vol control os_volume && [ "$(cat "$t/wrong")" -gt 0 ] ) \
        && ok "control: the /c/... path given to git as it is, the checks see it" \
        || fail "control: the unconverted path passed"
else echo "SKIP build-test: the unconverted path control (not Git Bash: paths need no conversion)"; fi

# ---- 2. The one-build lock ------------------------------------------------------------------
L="$ARIEL_OS_LOCK"
cat > "$t/taker.sh" <<'EOF'
# NAME: source build.sh, apply MUT_FN/MUT_SED, wait for $T/go, take the lock, hold it until $T/release
. "$OS/build.sh"; set +e
if [ -n "${MUT_FN:-}" ]; then
    src="$(declare -f "$MUT_FN")"; mut="$(sed "$MUT_SED" <<<"$src")"
    [ "$mut" != "$src" ] || { echo nomut > "$T/$1.res"; exit 9; }
    eval "$mut"
fi
touch "$T/$1.ready"
while [ ! -e "$T/go" ]; do sleep 0.02; done
if lock_take "$1" > "$T/$1.msg"; then
    echo won > "$T/$1.res"
    while [ ! -e "$T/release" ]; do sleep 0.05; done
else echo refused > "$T/$1.res"; fi
EOF
export OS="$os" T="$t"
waitfor() { local i; for i in $(seq 1 400); do [ -e "$1" ] && return 0; sleep 0.05; done; return 1; }
start() { rm -f "$t/$1".*; bash "$t/taker.sh" "$1" >/dev/null 2>&1 & eval "pid_$1=$!"; waitfor "$t/$1.ready"; }
reset_lock() { rm -rf "$L" "$L.takeover" "$t/go" "$t/release"; mkdir -p "$(dirname "$L")"; }
res() { cat "$t/$1.res" 2>/dev/null; }
owner() {   # PID HOST SINCE: a lock folder with that owner record
    mkdir -p "$L"; printf 'pid=%s\nhost=%s\nworktree=x\ncommand=build\nsince=%s\n' "$1" "$2" "$3" > "$L/owner"
}
dead_pid() { local p; bash -c 'exit 0' & p=$!; wait "$p"; echo "$p"; }
now="$(date +%s)"

# Two takers at once, five rounds: exactly one wins, the other is refused; the lock goes on exit.
rounds_ok=0
for i in 1 2 3 4 5; do
    reset_lock; start A; start B; touch "$t/go"
    waitfor "$t/A.res"; waitfor "$t/B.res"
    w=$( (res A; res B) | grep -c '^won$')
    [ "$w" = 1 ] && rounds_ok=$((rounds_ok+1))
    touch "$t/release"; wait "$pid_A" "$pid_B" 2>/dev/null
    [ -d "$L" ] && rounds_ok=$((rounds_ok-100))
done
[ "$rounds_ok" = 5 ] && ok "lock: two concurrent takers, exactly one wins (5 of 5 rounds), released on exit" \
    || fail "lock: two concurrent takers: $rounds_ok of 5 rounds right"

lock_case() {   # DESC EXPECT(won|refused) SETUP...: one taker against a prepared lock
    local desc="$1" want="$2"; shift 2
    reset_lock; "$@"; start C; touch "$t/go"; waitfor "$t/C.res"
    local got; got="$(res C)"; touch "$t/release"; wait "$pid_C" 2>/dev/null
    out="$got|$(tr "\n" " " < "$t/C.msg" 2>/dev/null)"
    [ "$got" = "$want" ]
}
live_holder() { start H; touch "$t/go"; waitfor "$t/H.res"; rm -f "$t/go"; }
lock_checks() {   # LABEL: the single-taker cases; the number that went wrong in $t/wrong
    local wrong=0 out
    lock_case "live" refused live_holder || wrong=$((wrong+1))
    [ -z "$1" ] && { [ "$wrong" = 0 ] && grep -q "held by 'H'" <<<"$out" && ok "lock: a live owner is refused, named: ${out#*|}" || fail "lock: a live owner: $out"; }
    touch "$t/release"; wait "$pid_H" 2>/dev/null
    lock_case "dead" won owner "$(dead_pid)" "$(lock_host)" "$now" || wrong=$((wrong+1))
    [ -z "$1" ] && { grep -q "^won|.*took over the build lock: its owner 'build' (pid" <<<"$out" && ok "lock: an owner whose pid is gone is taken over" || fail "lock: a dead owner: $out"; }
    lock_case "other-new" refused owner 1 "elsewhere:GNU/Linux" "$now" || wrong=$((wrong+1))
    [ -z "$1" ] && { [ "${out%%|*}" = refused ] && ok "lock: an owner on another host, recent: refused" || fail "lock: another host, recent: $out"; }
    lock_case "other-old" won owner 1 "elsewhere:GNU/Linux" "$((now - 50000))" || wrong=$((wrong+1))
    [ -z "$1" ] && { [ "${out%%|*}" = won ] && ok "lock: an owner on another host older than 12 h: taken over" || fail "lock: another host, old: $out"; }
    lock_case "no-owner-new" refused mkdir -p "$L" || wrong=$((wrong+1))
    [ -z "$1" ] && { [ "${out%%|*}" = refused ] && ok "lock: a fresh folder with no owner record yet: refused" || fail "lock: no owner, fresh: $out"; }
    lock_case "no-owner-old" won eval 'mkdir -p "$L" && touch -d "2 days ago" "$L"' || wrong=$((wrong+1))
    [ -z "$1" ] && { [ "${out%%|*}" = won ] && ok "lock: a folder with no owner record, 2 days old: taken over" || fail "lock: no owner, old: $out"; }
    [ -d "$L" ] && { wrong=$((wrong+1)); [ -z "$1" ] && fail "lock: left behind after its owner exited"; }
    # TERM: the holder's EXIT trap removes it.
    reset_lock; live_holder; kill -TERM "$pid_H"; wait "$pid_H" 2>/dev/null
    if [ -d "$L" ]; then wrong=$((wrong+1)); [ -z "$1" ] && fail "lock: kept after its owner got TERM"
    else [ -z "$1" ] && ok "lock: released when its owner gets TERM"; fi
    echo "$wrong" > "$t/wrong"
}
lock_checks ""
# Controls, each a mutation in the takers: the lock made by mkdir -p (never exclusive), every
# pid taken for alive, the release removed. The checks above must see each.
for m in "lock_take|s/if mkdir \"\$lock_dir\" 2> \/dev\/null; then/if mkdir -p \"\$lock_dir\" 2> \/dev\/null; then/|mkdir -p (not exclusive)" \
         "lock_judge|s/if kill -0 \"\$pid\" 2> \/dev\/null; then/if true; then/|every pid taken for alive" \
         "lock_release|s/rm -rf \"\$lock_dir\";/:;/|the release removed"; do
    IFS='|' read -r fn sd what <<<"$m"
    ( export MUT_FN="$fn" MUT_SED="$sd"; lock_checks control; [ "$(cat "$t/wrong")" -gt 0 ] ) \
        && ok "control: the lock with $what, the checks see it" || fail "control: the lock with $what passed"
done
reset_lock

# ---- 3. The ccache wrapper's rebuild check --------------------------------------------------
mkdir -p "$t/bin"; printf '#!/usr/bin/env bash\necho "make $*" >> "$T/make.log"\n' > "$t/bin/make"; chmod +x "$t/bin/make"
cw_case() {   # STRING CONFIG WRAPPER(none|plain|ccache): 1 when the wrapper was rebuilt
    local o="$t/br/arielos"; rm -rf "$t/br" "$t/make.log"; mkdir -p "$o/host/bin"
    printf '%s\n' "$2" > "$o/.config"
    case "$3" in plain) echo "gcc wrapper" > "$o/host/bin/toolchain-wrapper" ;;
                 ccache) printf 'gcc wrapper\0BR2_USE_CCACHE\0' > "$o/host/bin/toolchain-wrapper" ;; esac
    PATH="$t/bin:$PATH" bash -c "${1//\/build\/arielos/$o}" >/dev/null 2>&1
    grep -q 'host-gcc-final-rebuild' "$t/make.log" 2>/dev/null && echo 1 || echo 0
}
cw_checks() {   # LABEL STRING
    local wrong=0 d c w want got
    for c in "a wrapper without ccache|BR2_CCACHE=y|plain|1" "a wrapper with ccache|BR2_CCACHE=y|ccache|0" \
             "no BR2_CCACHE|# BR2_CCACHE is not set|plain|0" "no wrapper built yet|BR2_CCACHE=y|none|0"; do
        IFS='|' read -r d c w want <<<"$c"; got="$(cw_case "$2" "$c" "$w")"
        if [ "$got" = "$want" ]; then [ -z "$1" ] && ok "ccache wrapper: $d: $([ "$want" = 1 ] && echo rebuilt || echo kept)"
        else wrong=$((wrong+1)); [ -z "$1" ] && fail "ccache wrapper: $d: rebuilt=$got, want $want"; fi
    done
    echo "$wrong" > "$t/wrong"
}
cw_checks "" "$ccache_wrapper"
mut="${ccache_wrapper/! grep -q BR2_USE_CCACHE/grep -q BR2_USE_CCACHE}"
[ "$mut" != "$ccache_wrapper" ] && cw_checks control "$mut" && [ "$(cat "$t/wrong")" -gt 0 ] \
    && ok "control: the check with its '!' dropped, the checks see it" || fail "control: the ccache check's mutation passed or did not apply"

# ---- 4. cmd_test's stamp --------------------------------------------------------------------
vol="$t/vol/arielos"
stub_build() {   # stand-ins for docker, the volume and the inputs (in a subshell)
    one_build() { :; }; ccache_ready() { :; }; sha256sum() { :; }
    run_in() { bash -c "${1//\/build\/arielos/$vol}"; }
    test_inputs() { cat "$t/cur"; }
    docker() {
        case "$*" in
            *"/dev/kvm "*"test -w /dev/kvm"*) return 1 ;;
            *"--name $test_ctr "*) echo qemu >> "$t/docker.log"; return "${QEMU_RC:-0}" ;;
            *"--name $kernel_ctr "*) echo build >> "$t/docker.log"
                                     [ -z "${EDIT_DURING:-}" ] || echo "$EDIT_DURING" > "$t/cur"; return "${BUILD_RC:-0}" ;;
        esac
        echo "unexpected docker $*" >> "$t/docker.log"; return 99
    }
}
H=aaaa1111aaaa1111aaaa1111aaaa1111aaaa1111aaaa1111aaaa1111aaaa1111
st="$vol/ariel-test-pass"
test_checks() {   # LABEL: the cases; the number that went wrong in $t/wrong
    local wrong=0 rc
    tcase() {     # DESC COND...: one check
        local d="$1"; shift
        if "$@"; then [ -z "$label" ] && ok "test stamp: $d"
        else wrong=$((wrong+1)); [ -z "$label" ] && fail "test stamp: $d"; fi
    }
    local label="$1"
    rm -rf "$t/vol" "$t/docker.log"; mkdir -p "$vol/images"; : > "$vol/images/$img_name"
    echo "$H" > "$vol/images/$img_name.inputs"; echo "$H" > "$t/cur"
    QEMU_RC=1 cmd_test >/dev/null 2>&1; rc=$?
    tcase "a FAIL (exit $rc) with no stamp writes none" eval '[ "$rc" = 1 ] && [ ! -f "$st" ]'
    QEMU_RC=0 cmd_test >/dev/null 2>&1; rc=$?
    tcase "a PASS writes the image's inputs" eval '[ "$rc" = 0 ] && [ "$(cat "$st" 2>/dev/null)" = "$H" ]'
    rm -f "$t/docker.log"; cmd_test >/dev/null 2>&1; rc=$?
    tcase "the next run is skipped (no QEMU)" eval '[ "$rc" = 0 ] && [ ! -s "$t/docker.log" ]'
    QEMU_RC=1 cmd_test --force >/dev/null 2>&1; rc=$?
    tcase "a FAIL under --force removes the stamp" eval '[ "$rc" = 1 ] && [ ! -f "$st" ]'
    echo "$wrong" > "$t/wrong"
}
( stub_build; test_checks "" )
for m in 's/\[ "\$rc" != 0 \] || s="\$(bash/s="$(bash/#the PASS gate dropped' \
         's/run_in "rm -f \$test_stamp";/:;/#the removal on a failure dropped'; do
    IFS='#' read -r sd what <<<"$m"
    ( stub_build; mutate cmd_test "$sd" && test_checks control && [ "$(cat "$t/wrong")" -gt 0 ] ) \
        && ok "control: cmd_test with $what, the checks see it" || fail "control: cmd_test with $what passed or did not apply"
done

# ---- 5. cmd_build's inputs record -----------------------------------------------------------
grep -q ARIEL_TEST_INPUTS <<<"$build_steps" && fail "inputs record: the build steps still write a record" \
    || ok "inputs record: one writer (cmd_build after the build), not the build steps"
build_checks() {   # LABEL
    local wrong=0 rc rec
    bcase() { if eval "$2"; then [ -z "$label" ] && ok "inputs record: $1"
              else wrong=$((wrong+1)); [ -z "$label" ] && fail "inputs record: $1"; fi; }
    local label="$1"
    rm -rf "$t/vol"; mkdir -p "$vol/images"; echo "$H" > "$t/cur"
    ( set -e; cmd_build ) > "$t/build.out" 2>&1; rc=$?; rec="$(cat "$vol/images/$img_name.inputs" 2>/dev/null)"
    bcase "the tree unchanged during the build: recorded" '[ "$rc" = 0 ] && [ "$rec" = "$H" ]'
    rm -rf "$t/vol"; mkdir -p "$vol/images"; echo "$H" > "$t/cur"
    ( set -e; EDIT_DURING=bbbb2222 cmd_build ) > "$t/build.out" 2>&1; rc=$?
    bcase "an input edited during the build: no record, said" \
        '[ "$rc" = 0 ] && [ ! -f "$vol/images/$img_name.inputs" ] && grep -q "the tree changed during the build" "$t/build.out"'
    rm -rf "$t/vol"; mkdir -p "$vol/images"; echo "$H" > "$t/cur"
    ( set -e; BUILD_RC=1 cmd_build ) > "$t/build.out" 2>&1; rc=$?
    bcase "a failed build: no record" '[ "$rc" != 0 ] && [ ! -f "$vol/images/$img_name.inputs" ]'
    echo "$wrong" > "$t/wrong"
}
( stub_build; build_checks "" )
for m in 'record_inputs|s/if \[ "\$after" != "\$1" \]; then/if false; then/|the re-hash ignored' \
         'cmd_build|s/record_inputs "\$inputs"/:/|the record never written'; do
    IFS='|' read -r fn sd what <<<"$m"
    ( stub_build; mutate "$fn" "$sd" && build_checks control && [ "$(cat "$t/wrong")" -gt 0 ] ) \
        && ok "control: cmd_build with $what, the checks see it" || fail "control: cmd_build with $what passed or did not apply"
done

# ---- 6. The commit stamp ----------------------------------------------------------------------
c0="$(git -C "$rw" describe --always 2>/dev/null)"
commit_checks() {   # LABEL: tree_commit on the scratch tree; the number wrong in $t/wrong
    local wrong=0 got label="$1"
    ccase() { if eval "$2"; then [ -z "$label" ] && ok "commit: $1"
              else wrong=$((wrong+1)); [ -z "$label" ] && fail "commit: $1"; fi; }
    g checkout -q main; echo a > "$r/f"; g add f; g -c user.name=t -c user.email=t@t commit -q -m f
    c0="$(git -C "$rw" describe --always)"
    got="$(tree_commit "$rw")"
    ccase "a clean tree: its describe name ($got)" '[ -n "$got" ] && [ "$got" = "$c0" ]'
    echo b > "$r/f"; got="$(tree_commit "$rw")"
    ccase "a tracked file edited: -dirty ($got)" '[ "$got" = "$c0-dirty" ]'
    g checkout -q -- f
    mkdir -p "$t/nogit"; got="$(tree_commit "$(win "$t/nogit")")"; local rc=$?
    ccase "not a git tree: refused, nothing printed" '[ "$rc" != 0 ] && [ -z "$got" ]'
    echo "$wrong" > "$t/wrong"
}
commit_checks ""
( mutate tree_commit 's/ --dirty//' && commit_checks control && [ "$(cat "$t/wrong")" -gt 0 ] ) \
    && ok "control: tree_commit without --dirty, the checks see it" || fail "control: tree_commit without --dirty passed or did not apply"
# the image's steps: the stamp beside the outputs removed before them, then copied from the image's
steps_stamp() {   # STEPS: 0 when they remove os/out's stamp before the first output, then copy the image's
    local s1 s2
    s1="$(grep -nF "rm -f /work/out/${img_name%.img}.commit" <<<"$1" | head -1 | cut -d: -f1)"
    s2="$(grep -n "xz -T0" <<<"$1" | head -1 | cut -d: -f1)"
    [ -n "$s1" ] && [ -n "$s2" ] && [ "$s1" -lt "$s2" ] \
        && grep -qF "cp $br_out/target/etc/arielos-commit /work/out/${img_name%.img}.commit" <<<"$1"
}
steps_stamp "$build_steps" && ok "commit: the image's steps remove os/out's stamp first and copy the image's /etc/arielos-commit" \
    || fail "commit: the image's steps do not remove, then copy, the image's stamp"
mut="$(grep -vF "rm -f /work/out/${img_name%.img}.commit" <<<"$build_steps")"
[ "$mut" != "$build_steps" ] && ! steps_stamp "$mut" && ok "control: the steps without the early removal, the check sees it" \
    || fail "control: the steps without the early removal passed or did not apply"
stub_commit() {   # stand-ins for one build: the container writes the stamp its ARIEL_COMMIT names
    one_build() { :; }; ccache_ready() { :; }; source_lists() { :; }; sha256sum() { :; }; record_inputs() { :; }; test_inputs() { :; }
    tree_commit() { [ -s "$t/tc" ] && cat "$t/tc"; }
    docker() {
        local a c="" f; a="$*"
        case "$a" in *"-e ARIEL_COMMIT="*) c="${a#*-e ARIEL_COMMIT=}"; c="${c%% *}" ;; esac
        echo "docker ${c:-no-commit}" >> "$t/docker.log"
        case "$1:$a" in
            run:*"--name $kernel_ctr "*) f="$t/out/$STAMP"; mkdir -p "$(dirname "$f")"
                [ -z "$c" ] || echo "$c" > "$f"
                [ -z "${COMMIT_DURING:-}" ] || echo "$COMMIT_DURING" > "$t/tc"; return 0 ;;
        esac
        return 99
    }
}
build_commit_checks() {   # LABEL: each command's cases; the number wrong in $t/wrong
    local wrong=0 label="$1" cmd st rc
    bc() { if eval "$2"; then [ -z "$label" ] && ok "commit: $1"
           else wrong=$((wrong+1)); [ -z "$label" ] && fail "commit: $1"; fi; }
    for cmd in "cmd_build|${img_name%.img}.commit" "cmd_hot|hot/COMMIT" "cmd_hot_launcher|hot/launcher/COMMIT"; do
        IFS='|' read -r cmd st <<<"$cmd"; export STAMP="$st"
        rm -rf "$t/out" "$t/docker.log"; echo abc1234-dirty > "$t/tc"
        ( set -e; $cmd ) > "$t/c.out" 2>&1; rc=$?
        bc "$cmd: the tree's commit passed to the container, its stamp beside the output" \
            '[ "$rc" = 0 ] && grep -qx "docker abc1234-dirty" "$t/docker.log" && [ "$(cat "$t/out/$st" 2>/dev/null)" = abc1234-dirty ]'
        rm -rf "$t/out" "$t/docker.log"; echo abc1234 > "$t/tc"
        ( set -e; COMMIT_DURING=def5678 $cmd ) > "$t/c.out" 2>&1; rc=$?
        bc "$cmd: a commit made during the build: the stamp removed, said" \
            '[ "$rc" = 0 ] && [ ! -f "$t/out/$st" ] && grep -q "commit changed during the build (abc1234 before, def5678 after)" "$t/c.out"'
        rm -rf "$t/out" "$t/docker.log"; : > "$t/tc"
        ( set -e; $cmd ) > "$t/c.out" 2>&1; rc=$?
        bc "$cmd: no commit readable: refused before the container" \
            '[ "$rc" != 0 ] && [ ! -s "$t/docker.log" ] && grep -q "cannot be read: nothing is built without it" "$t/c.out"'
    done
    echo "$wrong" > "$t/wrong"
}
( stub_commit; build_commit_checks "" )
for m in 'cmd_build|s/-e ARIEL_COMMIT="\$commit" //|the commit not passed to the image build' \
         'cmd_hot|s/-e ARIEL_COMMIT="\$commit" //|the commit not passed to the hot build' \
         'record_commit|s/if \[ "\$after" != "\$2" \]; then/if false; then/|the re-read ignored' \
         'cmd_hot_launcher|s/need_commit hot-launcher/echo/|a missing commit not refused'; do
    IFS='|' read -r fn sd what <<<"$m"
    ( stub_commit; mutate "$fn" "$sd" && build_commit_checks control && [ "$(cat "$t/wrong")" -gt 0 ] ) \
        && ok "control: $fn with $what, the checks see it" || fail "control: $fn with $what passed or did not apply"
done

# ---- 7. The packages' source lists ------------------------------------------------------------
# source_lists on a scratch tree: tracked and untracked files listed, the ignored ones (the system
# check's stamps, depcc's .d files, a build folder) left out; cmd_build, cmd_hot and
# cmd_hot_launcher write them; the three packages copy only them.
src="$t/src"; mkdir -p "$src/os" "$src/sdk/build" "$src/system/.check" "$src/system/.dep/x" "$src/tools"
printf '/system/.check/\n*.d\n/sdk/build/\n' > "$src/.gitignore"
for f in system/Makefile system/a.c tools/t.py sdk/Makefile sdk/s.c; do echo x > "$src/$f"; done
sw="$(win "$src")"   # git.exe takes D:/... paths (Git Bash)
git -C "$sw" init -q && git -C "$sw" -c core.autocrlf=false add -A && git -C "$sw" -c user.name=t -c user.email=t@t commit -qm t
for f in system/new.c system/.check/g.ok system/.dep/x/x.d sdk/build/s.o; do echo x > "$src/$f"; done
lists_checks() {   # LABEL: the lists' cases; the number wrong in $t/wrong
    local wrong=0 label="$1" tree sdk
    lc() { if eval "$2"; then [ -z "$label" ] && ok "source lists: $1"
           else wrong=$((wrong+1)); [ -z "$label" ] && fail "source lists: $1"; fi; }
    rm -rf "$src/os/out"
    ( here="$src/os"; host_sdk="$(win "$src/sdk")"; set -e; source_lists ) > "$t/l.out" 2>&1
    tree="$(tr '\0' '\n' < "$src/os/out/src-lists/tree" 2>/dev/null | sort | tr '\n' ' ')"
    sdk="$(tr '\0' '\n' < "$src/os/out/src-lists/sdk" 2>/dev/null | sort | tr '\n' ' ')"
    lc "the tree's tracked and untracked files, none ignored" '[ "$tree" = "system/Makefile system/a.c system/new.c tools/t.py " ]'
    lc "sdk/'s files relative to sdk/, its build/ left out" '[ "$sdk" = "Makefile s.c " ]'
    echo "$wrong" > "$t/wrong"
}
lists_checks ""
( mutate source_lists 's/ --exclude-standard//g' && lists_checks control && [ "$(cat "$t/wrong")" -gt 0 ] ) \
    && ok "control: source_lists with the ignored files listed, the checks see it" \
    || fail "control: source_lists' mutation passed or did not apply"
for fn in cmd_build cmd_hot cmd_hot_launcher; do
    declare -f "$fn" | grep -qx '    source_lists;\?' && ok "source lists: $fn writes them" \
        || fail "source lists: $fn does not write them"
done
for p in ariel-sdk:sdk ariel-launcher:tree ariel-run:tree; do
    pk="${p%%:*}"; li="${p#*:}"
    grep -qE "^[[:space:]]*--files-from=\\\$\(BR2_EXTERNAL_ARIELOS_PATH\)/\.\./out/src-lists/$li --from0 --ignore-missing-args\$" \
        "$os/br2-external/package/$pk/$pk.mk" && ok "source lists: $pk copies only the $li list" \
        || fail "source lists: $pk does not copy the $li list"
done

n="$(wc -l < "$t/tally")"; bad="$(grep -c f "$t/tally")"
echo "build-test: $n checks, $bad failure(s)"
[ "$bad" -eq 0 ]
