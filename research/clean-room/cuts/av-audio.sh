#!/usr/bin/env bash
# SPDX-License-Identifier: MIT
# Clean-room cut for research/clean-room/av-audio.md. Run from the repository root WITHOUT opening this
# file or the lines it removes: bash research/clean-room/cuts/av-audio.sh
# It removes, from libSceNgs2, libSceAudioOut2, libSceAudioOut and one test, the definitions listed in
# the spec's section 1 by role, and prints only counts.
set -euo pipefail
spec=research/clean-room/av-audio.md

guard() {
	local f=$1 want=$2 have
	if [ ! -f "$f" ]; then
		echo "cuts/av-audio.sh: $f not found (run from the repository root)" >&2
		exit 2
	fi
	have=$(python -I -c "import hashlib,sys;print(hashlib.sha256(open(sys.argv[1],'rb').read()).hexdigest())" "$f")
	if [ "$have" != "$want" ]; then
		echo "cuts/av-audio.sh: $f is not the file this cut was written for (it changed since the spec); ask the main session" >&2
		exit 1
	fi
}

ngs2=system/libs/ngs2.c
ao2=system/libs/audio_out2.c
ao=system/libs/audio_out.c
t_ao2=system/test_audio_out2.c
guard "$ngs2" 66f864058a92f0f2ade0417aa04c83446524d3215a57e960b0fafc62c5906dfa
guard "$ao2" 1f14ff090004f2f10f35c45bd91cea8102bb097c9c81c2bf13ecbb9339e22e86
guard "$ao" fc69f69b14712165c788e389a3c773708e9bf07677c859254746c7f0035c09f0
guard "$t_ao2" 2dd60c2bb06bb0e87ad639bdc6c65d71e007505c754e7875b414b674d4a23466

cut() {
	local f=$1
	shift
	local before after
	before=$(wc -l < "$f")
	if ! python -I tools/clean_room_cut.py "$f" "$@" --spec "$spec" > /dev/null 2>&1; then
		echo "cuts/av-audio.sh: the cut of $f failed; nothing more was cut after it; ask the main session" >&2
		exit 1
	fi
	after=$(wc -l < "$f")
	echo "$f: $# definitions or spans removed, $before lines before, $after after"
}

cut "$ngs2" \
	define:HP struct:map_row R_C R_FL R_FR R_LFE R_SL5 R_SR5 R_SL7 R_SR7 R_BL7 R_BR7 MAP1 MAP2 MAP6 MAP8 \
	mapped default_level master_level write_output \
	valid_grain valid_rate check_system_option rack_shape custom_shape \
	sampler_replay finish_block read_frame render_voice render_sample_bytes \
	define:NEED port_at clampf set_matrix set_port_matrix patch module_param apply_param \
	sceNgs2VoiceControl sceNgs2VoiceRunCommands sceNgs2VoiceGetState sceNgs2SystemRender \
	vec_ok cross unit sceNgs2GeomCalcListener sceNgs2GeomApply
cut "$ao2" define:G3 define:G6 k_fold
cut "$ao" k_std k_l8 k_r8 sceAudioOutGetPortState
cut "$t_ao2" lines:992-1025
