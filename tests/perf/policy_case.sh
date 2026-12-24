#!/bin/sh
# SPDX-License-Identifier: MIT
# Project Ariel - power track S9 step 1: one case of tests/plans/perf-policy.tests around kernel
# patch 0004's debugfs files (research/bc250-power-policy/step1-design.md sections 3, 5 and 6;
# os/br2-external/patches/linux/0004-*.patch). busybox sh (ArielOS has no bash).
#
#   sh tests/perf/policy_case.sh FDINFO VERB [MODE] NAME [-- CMD [ARGS...]]
#
# FDINFO is tests/perf/char_fdinfo.sh, named by the case's own command line (on ArielOS `ariel test`
# ships only what a case's command names, tools/ariel.py os_data_files). Every output goes to
# $ARIEL_TESTS_DIR/NAME.*. The files are found under /sys/kernel/debug/dri/*/ (debugfs mounted by
# the run's dbg-mount case, tests/perf/smuread_dbg.sh); exactly one real directory must hold
# amdgpu_smu_clock_policy. Verbs:
#
#   check          the two files exist, one real path each, modes 0600 and 0400 (stat only)
#   boot           the status block read (NAME.status): mode fixed, periods 0, ring written 0,
#                  probe none, `kiq none` when the block has a kiq line (amendment 2: none in runs P
#                  and P2's 0004), `gfx none` and `gfx ib none` when it has gfx lines (amendment 5's
#                  0004, run P6), and no `clock policy` line in dmesg (section 6, p1-boot: nothing
#                  of 0004 ran since boot)
#   gfxoff         one 4-byte read of amdgpu_gfxoff (dd bs=4 count=1: the file never ends) to
#                  NAME.gfxoff, raw (amdgpu_debugfs.c: adev->gfx.gfx_off_state as a u32)
#   fixed          `fixed` written whatever the mode (from fixed, with no exit pending, the kernel
#                  writes nothing); the mode printed before and after; the status block to
#                  NAME.status. A runner SIGKILL skips obs's trap: this case restores fixed
#   probe MODE [-- CMD]  MODE the probe word written: `probe` (runs P and P2's 0004, CPU samples;
#                  refused with -EINVAL by amendment 2's), `probe-kiq` (V1, run P3) or `probe-kiq-event`
#                  (V2, built, not run in P3: step1-amendment-2.md section 2), both refused with -EINVAL
#                  by amendment 3's 0004, or `probe-cp` (runs P4 and P5: step1-amendment-3.md section 2,
#                  the CP samples and reads through the KIQ), refused with -EINVAL by amendment 5's
#                  0004, or `probe-gfx` (run P6: step1-amendment-5.md section 1.4, every sample and
#                  read a kernel IB on the GFX ring carrying S7's span); the mode must be fixed;
#                  CMD (if any) started in the background, 1 s later MODE written, CMD waited for; the
#                  status block to NAME.status, also when MODE is refused (section 5.1)
#   ref -- CMD     a reference case: the mode must be fixed (else exit 1, section 4c); FDINFO before
#                  (NAME.fd0) and after (NAME.fd1); CMD run
#   obs MODE -- CMD  an observe session, MODE observe (V1 under amendment 2), observe-event (V2) or
#                  observe-control: FDINFO before; the mode
#                  must be fixed; MODE written; a trap writes `fixed` on every exit; 0.5 s idle; the
#                  load's start (CLOCK_MONOTONIC ns, /proc/timer_list "now at") to NAME.start; CMD;
#                  0.5 s idle; `fixed` written; NAME.status and NAME.samples copied; FDINFO after
#
# Exit: CMD's code if not 0; else 0. 1 a usage error, no or more than one real path, the mode not
# fixed before a ref / obs / probe, a snapshot or copy not written; 31 a write to the mode file
# refused (the kernel's errno is printed; obs and probe still save NAME.status); 32 boot: the status
# block is not the boot's.

fdinfo=$1
verb=$2
[ -n "$fdinfo" ] && [ -n "$verb" ] ||
	{ echo "policy_case: usage: FDINFO VERB [MODE] NAME [-- CMD]" >&2; exit 1; }
shift 2
mode=""
if [ "$verb" = obs ]; then
	mode=$1
	case $mode in observe|observe-event|observe-control) ;; *) echo "policy_case: obs MODE: observe, observe-event or observe-control" >&2; exit 1 ;; esac
	shift
elif [ "$verb" = probe ]; then
	mode=$1
	case $mode in probe|probe-kiq|probe-kiq-event|probe-cp|probe-gfx) ;; *) echo "policy_case: probe MODE: probe, probe-kiq, probe-kiq-event, probe-cp or probe-gfx" >&2; exit 1 ;; esac
	shift
fi
name=$1
[ -n "$name" ] || { echo "policy_case: no NAME" >&2; exit 1; }
shift
if [ $# -gt 0 ]; then
	[ "$1" = "--" ] || { echo "policy_case: unknown argument $1" >&2; exit 1; }
	shift
fi
D=${ARIEL_TESTS_DIR:?ARIEL_TESTS_DIR not set}
root="${DBG_ROOT:-/sys/kernel/debug}"

# The one real directory that holds NAME_FILE.
real_path() {
	real=""
	for f in "$root"/dri/*/"$1"; do
		[ -e "$f" ] || continue
		d="$(cd "$(dirname "$f")" && pwd -P)" || continue
		case " $real " in *" $d/$1 "*) ;; *) real="$real $d/$1" ;; esac
	done
	set -- $real
	[ $# -eq 1 ] || { echo "[error] $# real paths of $1 under $root/dri/*/ (exactly one expected):$real" >&2; return 1; }
	echo "$1"
}

pol=$(real_path amdgpu_smu_clock_policy) || exit 1
smp=$(real_path amdgpu_smu_clock_policy_samples) || exit 1

mode_of() { sed -n 's/^mode //p' "$pol" | head -n 1; }

write_mode() {
	if ! echo "$1" > "$pol"; then
		echo "[error] write '$1' to $pol refused" >&2
		return 31
	fi
	echo "policy_case: wrote $1"
	return 0
}

need_fixed() {
	m=$(mode_of)
	[ "$m" = fixed ] || { echo "[error] mode '$m', fixed expected before $name" >&2; exit 1; }
}

half_sleep() { sleep 0.5 2> /dev/null || sleep 1; }

mono_ns() { sed -n 's/^now at \([0-9]*\) nsecs$/\1/p' /proc/timer_list | head -n 1; }

save_status() {
	cat "$pol" > "$D/$name.status" || { echo "[error] $name.status not written" >&2; return 1; }
	cat "$D/$name.status"
}

case $verb in
check)
	for p in "-rw------- $pol" "-r-------- $smp"; do
		want=${p%% *}
		f=${p#* }
		got="$(ls -lL "$f" | cut -c1-10)"
		[ "$got" = "$want" ] || { echo "[error] $f: mode $got, $want expected" >&2; exit 1; }
		echo "[ok] $f: mode $got"
	done
	exit 0
	;;
boot)
	save_status || exit 1
	bad=""
	grep -qx "mode fixed" "$D/$name.status" || bad="$bad mode"
	grep -q "^periods 0 skips 0$" "$D/$name.status" || bad="$bad periods"
	grep -q "^ring size [0-9]* written 0 lost 0$" "$D/$name.status" || bad="$bad ring"
	grep -qx "probe none" "$D/$name.status" || bad="$bad probe"
	if grep -q "^kiq" "$D/$name.status"; then grep -qx "kiq none" "$D/$name.status" || bad="$bad kiq"; fi
	if grep -q "^gfx" "$D/$name.status"; then
		grep -qx "gfx none" "$D/$name.status" || bad="$bad gfx"
		grep -qx "gfx ib none" "$D/$name.status" || bad="$bad gfx-ib"
	fi
	dmesg | grep -q "clock policy" && bad="$bad kernel-log"
	[ -z "$bad" ] || { echo "[error] not the boot's status:$bad" >&2; exit 32; }
	echo "[ok] boot: mode fixed, no period, ring empty, no probe, no 'clock policy' line since boot"
	exit 0
	;;
gfxoff)
	g="$(dirname "$pol")/amdgpu_gfxoff"
	dd if="$g" of="$D/$name.gfxoff" bs=4 count=1 2> /dev/null || { echo "[error] $g not read" >&2; exit 1; }
	[ "$(wc -c < "$D/$name.gfxoff")" -eq 4 ] || { echo "[error] $name.gfxoff not 4 bytes" >&2; exit 1; }
	echo "[ok] amdgpu_gfxoff: 4 bytes to $name.gfxoff"
	exit 0
	;;
fixed)
	echo "policy_case: mode before: $(mode_of)"
	write_mode fixed
	w=$?
	echo "policy_case: mode after: $(mode_of)"
	save_status > /dev/null || exit 1
	exit "$w"
	;;
probe)
	need_fixed
	cp=""
	if [ $# -gt 0 ]; then
		"$@" &
		cp=$!
		sleep 1
	fi
	write_mode "$mode"
	w=$?
	r=0
	if [ -n "$cp" ]; then
		wait "$cp"
		r=$?
	fi
	save_status || exit 1
	[ "$r" -ne 0 ] && exit "$r"
	exit "$w"
	;;
ref)
	[ $# -gt 0 ] || { echo "policy_case: ref: no command" >&2; exit 1; }
	sh "$fdinfo" "$D/$name.fd0" || exit 1
	need_fixed
	"$@"
	r=$?
	sh "$fdinfo" "$D/$name.fd1" || exit 1
	echo "policy_case: $name: command exit $r"
	exit "$r"
	;;
obs)
	[ $# -gt 0 ] || { echo "policy_case: obs: no command" >&2; exit 1; }
	sh "$fdinfo" "$D/$name.fd0" || exit 1
	need_fixed
	trap 'echo fixed > "$pol"' EXIT
	trap 'exit 130' INT TERM
	# an entry refused (under 8A also by its IB: amendment 1 section 5) keeps the status block,
	# whose `ib` line the judge reads (ENTRY IB FAILED)
	write_mode "$mode" || { save_status > /dev/null; exit 31; }
	half_sleep
	mono_ns > "$D/$name.start"
	"$@"
	r=$?
	half_sleep
	write_mode fixed
	w=$?
	trap - EXIT
	save_status || exit 1
	cat "$smp" > "$D/$name.samples" || { echo "[error] $name.samples not written" >&2; exit 1; }
	sh "$fdinfo" "$D/$name.fd1" || exit 1
	echo "policy_case: $name: command exit $r, $(wc -l < "$D/$name.samples") sample lines"
	[ "$r" -ne 0 ] && exit "$r"
	exit "$w"
	;;
*)
	echo "policy_case: unknown verb $verb" >&2
	exit 1
	;;
esac
