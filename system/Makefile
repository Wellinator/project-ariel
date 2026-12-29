# SPDX-License-Identifier: MIT
# Project Ariel - the console's system software: the title loader (ariel-run) and the PS5
# libraries Ariel supplies (sdk/PROPOSAL-title-loader.md).
#
# Position independent: a title wants the low addresses (tests/loader/README/steps-1-3.md). The loader holds no
# TLS of its own besides the block for the title (option 3A); nothing here may use __thread.

CC      ?= gcc
CFLAGS  ?= -O2 -g
SDK     := ../sdk
PKGS    := libdrm libdrm_amdgpu libavformat libavcodec libswscale libswresample libavutil
CFLAGS  += -std=gnu11 -Wall -Wextra -Wno-unused-parameter -fPIE -fno-omit-frame-pointer -Iloader -Ilibs -I$(SDK)/include
CFLAGS  += $(shell pkg-config --cflags $(PKGS))
LDLIBS  += $(SDK)/build/libariel.a $(shell pkg-config --libs $(PKGS)) -lm
LDFLAGS += -pie
# libSceSsl's TLS (sdk/PROPOSAL-net.md 5A): the board's OpenSSL (libssl.so.3), only where ssl.c is
SSLLIBS := $(shell pkg-config --libs openssl)
CRYPTOLIB := $(shell pkg-config --libs libcrypto)
# libSceHttp2's HTTP/2 (sdk/PROPOSAL-http2.md, amendment 2): nghttp2 (libnghttp2.so.14), only where
# http_xfer.c is
H2LIBS  := $(shell pkg-config --libs libnghttp2)
CFLAGS  += $(shell pkg-config --cflags libnghttp2)
# libSceAjm's ATRAC9 decoder (sdk/PROPOSAL-ajm-atrac9.md, option B): LibAtrac9 in libs/libatrac9/
# (MIT, THIRD-PARTY.md), and for block configurations 6 and 7 (vibration) vgmstream's decoder in
# libs/vgm_atrac9/ (ISC, THIRD-PARTY.md); both built with Ariel's own flags (no warning under -Wall -Wextra)
ATRAC9_SRC := $(sort $(wildcard libs/libatrac9/*.c)) $(sort $(wildcard libs/vgm_atrac9/*.c))
ATRAC9_HDR := $(wildcard libs/libatrac9/*.h) $(wildcard libs/vgm_atrac9/*.h)

LOADER  := loader/ariel_run.c loader/image.c loader/module.c loader/trap.c loader/option_file.c loader/option_load.c libs/nid_table.c libs/kernel_rtld.c libs/kernel_sanitizer.c libs/kernel_data.c libs/libc_internal.c libs/libc_core.c libs/libc_stdio.c libs/kernel_memory.c libs/kernel_direct.c libs/pthread_sync.c libs/kernel_time.c libs/kernel_tz.c libs/kernel_process.c libs/pthread_thread.c libs/sysmodule.c libs/fiber.c libs/kernel_file.c libs/kernel_module.c libs/nid.c libs/kernel_sync.c libs/kernel_exception.c libs/kernel_signal.c libs/kernel_apr.c libs/ampr.c libs/sync_on_address.c libs/pad.c libs/pad_control.c libs/mouse.c libs/keyboard.c libs/coredump.c libs/razor_cpu.c libs/ulobjmgr.c libs/user_service.c libs/np_manager.c libs/app_content.c libs/common_dialog.c libs/signin_dialog.c libs/web_browser_dialog.c libs/np_auth_authorized_app_dialog.c libs/np_commerce.c libs/ime_dialog.c libs/np_auth.c libs/agc.c libs/agc_regdefs.c libs/videoout.c libs/kernel_equeue.c libs/savedata.c libs/system_service.c libs/agc_driver.c libs/agc_cb.c libs/agc_submit.c libs/agc_flat_slot.c libs/agc_dump.c libs/agc_submit_gpu.c libs/sys_blobs.c libs/agc_shader.c libs/ajm.c libs/acm.c libs/audio_out2.c libs/audio_out.c libs/rtc.c libs/kernel_unwind.c libs/json2.c libs/rudp.c libs/job_manager.c libs/font.c libs/font_open.c libs/font_metrics.c libs/font_draw.c libs/font_set.c libs/font_files.c libs/net.c libs/ssl.c libs/http.c libs/http_xfer.c libs/http2.c libs/http2_cookie.c libs/np_web_api2.c libs/np_game_intent.c libs/game_update.c libs/playgo.c libs/app_inst_util.c libs/voice_qos.c libs/share.c libs/game_live_streaming.c libs/share_play.c libs/system_gesture.c libs/content_export.c libs/np_entitlement_access.c libs/np_session_signaling.c libs/np_uds.c libs/np_trophy2.c libs/json_read.c libs/ime.c libs/fps_overlay.c libs/avplayer.c libs/random.c libs/remoteplay.c libs/net_ctl.c libs/audio_in.c libs/kernel_aio.c libs/ngs2.c libs/kernel_sysinfo.c libs/kernel_context.c libs/kernel_socket.c libs/call_time.c libs/text_to_speech2.c libs/tts2_espeak.c libs/system_audio.c libs/convert_keycode.c libs/msg_dialog.c libs/error_dialog.c libs/savedata_dialog.c

ALL_BINS := ariel-run ariel-savedata-migrate test_direct test_submit bench_cpumem bench_gpumem kfd_probe cq_probe vm_unmap_probe label_vis_probe pkg_outer pkg-mount pkg-check
all: $(ALL_BINS)
# libSceFont's FreeType and font files: fetched by their hashes, never versioned
include fonts.mk

# board probe (the GPU, KFD; only with the author at the board, it hung the board once):
# tests/plans/system-kfd.tests `kfd-probe`; phase 4's CPU references
# (alu_ref.h must not be contracted into fma: -ffp-contract=off, as tests/perf/Makefile)
kfd_probe: kfd_probe.c ../tests/perf/alu_ref.h ../tests/perf/lds_ref.h $(SDK)/build/libariel.a
	$(CC) $(CFLAGS) -ffp-contract=off -I../tests/perf $(LDFLAGS) -o $@ kfd_probe.c $(LDLIBS)

# board measurement (the GPU): tests/plans/system.tests `bench-gpumem`
bench_gpumem: bench_gpumem.c $(SDK)/build/libariel.a
	$(CC) $(CFLAGS) $(LDFLAGS) -o $@ bench_gpumem.c $(LDLIBS)

# board measurement (the GPU): tests/plans/system.tests `bench-cpumem`
bench_cpumem: bench_cpumem.c $(SDK)/build/libariel.a
	$(CC) $(CFLAGS) $(LDFLAGS) -o $@ bench_cpumem.c $(LDLIBS)

# board test (the GPU): tests/plans/system.tests `direct`
test_direct: test_direct.c libs/kernel_direct.c libs/kernel_memory.c libs/process.h libs/va_fit.h $(SDK)/build/libariel.a
	$(CC) $(CFLAGS) $(LDFLAGS) -o $@ test_direct.c libs/kernel_direct.c libs/kernel_memory.c $(LDLIBS)

# the system's own shaders, embedded (the DCC decompress pass, agc_submit_gpu.c): Phase 3's
# triangle, built by tools/shaderc. The blobs are made by tests/graphics/Makefile first, so a dev tree
# cannot embed a stale one (an NGG blob packed before sdk/PROPOSAL-ngg-late-alloc.md 2A is refused at
# load); the image builds make them before this (ariel-run.mk, ariel-launcher.mk), a no-op here then
../tests/graphics/tri_vs.asb ../tests/graphics/tri_fs.asb &: FORCE
	$(MAKE) -C ../tests/graphics tri_vs.asb tri_fs.asb
libs/sys_blobs.c: blob2c.py ../tests/graphics/tri_vs.asb ../tests/graphics/tri_fs.asb
	python3 blob2c.py $@ ariel_sys_tri_vs=../tests/graphics/tri_vs.asb ariel_sys_tri_fs=../tests/graphics/tri_fs.asb

# board test (the GPU): tests/plans/system.tests `submit`
SUBMIT  := libs/agc_submit.c libs/agc_flat_slot.c libs/agc_regdefs.c libs/agc_dump.c libs/agc_submit_gpu.c libs/sys_blobs.c libs/agc_cb.c libs/kernel_direct.c libs/kernel_memory.c
test_submit: test_submit.c $(SUBMIT) libs/agc_private.h libs/gpu_alloc_log.h libs/process.h $(SDK)/build/libariel.a
	$(CC) $(CFLAGS) $(LDFLAGS) -o $@ test_submit.c $(SUBMIT) $(LDLIBS)

# board probe (a title's compute queue; only with the author at the board): tests/plans/system-cq.tests
# `probe-compute` (sdk/PROPOSAL-compute-queue/amendment-1.md amendment 1, F3 A; 1B's probe); its judges run
# on the CPU in `check` (--selftest). Phase 2's two fill shaders embedded, built by tests/compute/Makefile
../tests/compute/fill.asb ../tests/compute/fill_cl.asb &: FORCE
	$(MAKE) -C ../tests/compute fill.asb fill_cl.asb
cq_probe_blobs.c: blob2c.py ../tests/compute/fill.asb ../tests/compute/fill_cl.asb
	python3 blob2c.py $@ cq_probe_fill=../tests/compute/fill.asb cq_probe_fill_cl=../tests/compute/fill_cl.asb
# AGC_CALLED_PROBE (libs/agc_submit.c): this probe, and the board-free test that walks its buffers, may let
# packets (or a rendering wait's gate) not yet shown to work there into a called IB; never a build that
# runs titles. LOGGED: the probe's cases hand over up to five buffers, each one's IB count is read
cq_probe: cq_probe.c cq_probe_cb.h ../tests/graphics/tri_ref.h ../tests/graphics/pixel_pipe_stat.h cq_probe_blobs.c $(SUBMIT) libs/agc.c libs/agc_defaults.h libs/agc_private.h libs/process.h $(SDK)/build/libariel.a
	$(CC) $(CFLAGS) -DAGC_CALLED_PROBE -DLOGGED=8 $(LDFLAGS) -o $@ cq_probe.c cq_probe_blobs.c libs/agc.c $(SUBMIT) $(LDLIBS)
test_agc_submit: private CFLAGS += -DAGC_CALLED_PROBE
test_agc_submit_m%: private CFLAGS += -DAGC_CALLED_PROBE

# board probe (title D's stall: a GPU unmap + map holding a later compute submission behind a
# running graphics job; sdk/PROPOSAL-vm-unmap-sync/proposal.md): tests/plans/system-vmunmap.tests,
# one case per run; its judge runs on the CPU in `check` (--selftest)
vm_unmap_probe: vm_unmap_probe.c $(SUBMIT) libs/agc_private.h libs/process.h $(SDK)/build/libariel.a
	$(CC) $(CFLAGS) $(LDFLAGS) -o $@ vm_unmap_probe.c $(SUBMIT) $(LDLIBS)

# board probe (title F's cross-queue wait: whether a GPU WRITE_DATA through the GL2 made by a graphics
# job still waiting reaches a CPU read, and whether another queue's job makes it; TODO/part3-title-f.md):
# tests/plans/system-labelvis.tests, one case per run; its packet words and judge checked in `check`
# (--selftest)
label_vis_probe: label_vis_probe.c $(SUBMIT) libs/agc_private.h libs/process.h $(SDK)/build/libariel.a
	$(CC) $(CFLAGS) $(LDFLAGS) -o $@ label_vis_probe.c $(SUBMIT) $(LDLIBS)

TESTS   := test_kmem test_trap test_sync test_threads test_files test_soa test_pad test_user test_nid test_ksync test_agc test_videoout test_equeue test_savedata test_savedata_migrate test_system_service test_agc_driver test_agc_cb test_agc_submit test_agc_shader test_ajm test_acm test_audio_out2 test_audio_out test_rtc test_unwind test_json2 test_json2_title_i test_rudp test_job_manager test_font test_font_open test_font_metrics test_font_draw test_net test_http test_http2 test_np_game_intent test_game_update test_playgo test_appinstutil test_voice_qos test_share test_np_entitlement_access test_np_session_signaling test_np_uds test_np_trophy2 test_title_options test_option_load test_signin_dialog test_web_browser_dialog test_np_auth_authorized_app_dialog test_np_commerce test_ime_dialog test_np_auth test_ime test_ime_panel test_tz test_fps test_avplayer test_kbatch2 test_ngs2 test_kbatch3 test_fiber test_libc_internal test_libc_core test_libc_heap test_stdio test_ksocket test_call_time test_va_fit test_rbtree test_kd_blocks test_kd_maps test_kd_choose_va test_text_to_speech2 test_tts2_engine test_audio_in test_convert_keycode test_msg_dialog test_error_dialog test_savedata_dialog test_vclock test_game_live_streaming test_share_play test_content_export test_system_gesture test_wgp_var test_wgp_boot test_wgp_map test_gpu_clock test_build_stamp test_ampr test_pkg_image test_kraken test_pkg_files

# always asked of the SDK's own Makefile (it rebuilds only what changed), so a change in sdk/src
# reaches every program here (without it the library was built once and kept, 2026-11-10)
$(SDK)/build/libariel.a: FORCE
	$(MAKE) -C $(SDK)
.PHONY: FORCE
FORCE:

# LibAtrac9's objects are made in a directory of their own for each link and never left in the tree
# (the image's recipe copies the tree, os/br2-external/package/ariel-run/ariel-run.mk), with hidden
# visibility so that -rdynamic does not export its generic names (Decode, Round, Min ...)
ariel-run: $(LOADER) $(ATRAC9_SRC) $(ATRAC9_HDR) loader/image.h loader/module.h loader/trap.h loader/option_file.h loader/option_load.h libs/process.h libs/savedata_param.h libs/title_id_rule.h libs/frame_ring.h libs/va_fit.h libs/pad_ps5.h libs/pad_control.h libs/agc_defaults.h libs/tls.h libs/convert_keycode_base.h libs/gpu_alloc_log.h libs/build_stamp.h libs/font.h libs/font_files.h $(FT_LIB) $(SDK)/build/libariel.a
	d=$$(mktemp -d) && for f in $(ATRAC9_SRC); do $(CC) $(CFLAGS) -fvisibility=hidden -c -o $$d/$$(basename $$f .c).o $$f || { rm -rf $$d; exit 1; }; done; \
	$(CC) $(CFLAGS) $(FT_CPPFLAGS) $(LDFLAGS) -rdynamic -o $@ $(LOADER) $$d/*.o $(FT_LDLIBS) $(LDLIBS) $(SSLLIBS) $(H2LIBS); s=$$?; rm -rf $$d; exit $$s   # -rdynamic: dladdr names Ariel's functions in thread samples

# the rwlock controls: RW_MUTATION 1 (a reader ignores the writer that owns the lock), 2 (the last
# read unlock does not wake a waiting writer), 3 (a writer reads the word before it sets the waiters
# bit), 4 (destroy does not wait for a last reader's wake in flight), 5 (an attribute's destroy leaves
# the slot's value), 6 (it answers 0 for a foreign value), run on the parts that must see them
# (`test_sync rw-stress`, `rw-wake`, `rw-order`, `rw-free`, `rw-attr` twice); `check` requires all six to fail.
# RW_TEST_HOOKS: the test's hooks in pthread_sync.c's windows (test_sync only)
test_sync: test_sync.c test_no_cancel.h libs/pthread_sync.c libs/process.h
	$(CC) $(CFLAGS) -DRW_TEST_HOOKS $(LDFLAGS) -o $@ test_sync.c libs/pthread_sync.c
	for m in 1 2 3 4 5 6; do $(CC) $(CFLAGS) -DRW_TEST_HOOKS -DRW_MUTATION=$$m $(LDFLAGS) -o test_sync_m$$m test_sync.c libs/pthread_sync.c || exit 1; done

# the library controls of thread cancellation: the same test against pthread_thread.c with
# PTHREAD_CANCEL_MUTATION 1 (a pending cancel never acted on) and 2 (the target never woken), run on
# the cancellation checks alone (`test_threads cancel`); `check` requires both to fail. The title
# stack's control: PTHREAD_TITLE_STACK_MUTATION 1 (a thread on a title's stack keeps the attribute's guard
# size), run on `test_threads setstack` (test_threads_m4). The condition variable's controls: COND_MUTATION 1 to 7 (the list
# in pthread_sync.c), test_threads_m5 to _m11, run on `test_threads signalto`
# SEM_TEST_HOOKS: the test's hook in a cancelled sem_wait (pthread_sync.c), to post there
# COND_TEST_HOOKS: the count of wakeups given (pthread_sync.c), for the cond stress
THREADS_CANCEL_MUTANTS := test_threads_m1 test_threads_m2 test_threads_m4 test_threads_m5 test_threads_m6 test_threads_m7 test_threads_m8 test_threads_m9 test_threads_m10 test_threads_m11
THREADS_SRC := test_threads.c libs/pthread_thread.c libs/pthread_sync.c libs/kernel_signal.c libs/kernel_time.c
test_threads: $(THREADS_SRC) libs/process.h
	$(CC) $(CFLAGS) -DSEM_TEST_HOOKS -DCOND_TEST_HOOKS $(LDFLAGS) -o $@ $(THREADS_SRC)
	for m in 1 2; do $(CC) $(CFLAGS) -DSEM_TEST_HOOKS -DCOND_TEST_HOOKS -DPTHREAD_CANCEL_MUTATION=$$m $(LDFLAGS) -o test_threads_m$$m $(THREADS_SRC) || exit 1; done
	$(CC) $(CFLAGS) -DSEM_TEST_HOOKS -DCOND_TEST_HOOKS -DPTHREAD_TITLE_STACK_MUTATION=1 $(LDFLAGS) -o test_threads_m4 $(THREADS_SRC)
	for m in 1 2 3 4 5 6 7; do $(CC) $(CFLAGS) -DSEM_TEST_HOOKS -DCOND_TEST_HOOKS -DCOND_MUTATION=$$m $(LDFLAGS) -o test_threads_m$$((m + 4)) $(THREADS_SRC) || exit 1; done

test_files: test_files.c libs/kernel_file.c libs/kernel_socket.c libs/app_content.c libs/kernel_apr.c libs/ampr.c libs/kernel_aio.c libs/kernel_equeue.c libs/apr_cmd.h libs/process.h libs/root_rule.h libs/title_id_rule.h
	$(CC) $(CFLAGS) $(LDFLAGS) -Wl,--wrap=sync -o $@ test_files.c libs/kernel_file.c libs/kernel_socket.c libs/app_content.c libs/kernel_apr.c libs/ampr.c libs/kernel_aio.c libs/kernel_equeue.c

# libSceAmpr's recording calls and measures, libkernel's path calls (research/clean-room/lot5-ampr.md),
# and the library controls: the same test against ampr.c with AMPR_MUTATION 1..19 (_m) and
# kernel_apr.c with APR_PATH_MUTATION 1..13 (_p) and APR_QUEUE_MUTATION 1..11 (_q), each breaking one rule (their headers); `check`
# requires every one of them to fail the check that names it (10: a read through a closed number brings
# another file or stops the case, so one check or the other)
AMPR_MUTANTS := test_ampr_m1 test_ampr_m2 test_ampr_m3 test_ampr_m4 test_ampr_m5 test_ampr_m6 test_ampr_m7 test_ampr_m8 test_ampr_m9 test_ampr_m10 test_ampr_m11 test_ampr_m12 test_ampr_m13 test_ampr_m14 test_ampr_m15 test_ampr_m16 test_ampr_m17 test_ampr_m18 test_ampr_m19 test_ampr_p1 test_ampr_p2 test_ampr_p3 test_ampr_p4 test_ampr_p5 test_ampr_p6 test_ampr_p7 test_ampr_p8 test_ampr_p9 test_ampr_p10 test_ampr_p11 test_ampr_p12 test_ampr_p13 test_ampr_q1 test_ampr_q2 test_ampr_q3 test_ampr_q4 test_ampr_q5 test_ampr_q6 test_ampr_q7 test_ampr_q8 test_ampr_q9 test_ampr_q10 test_ampr_q11
AMPR_SRC := test_ampr.c libs/ampr.c libs/kernel_apr.c libs/kernel_file.c libs/kernel_socket.c libs/app_content.c libs/kernel_aio.c libs/kernel_equeue.c
# the test sees the path each call looks up, stands in for an exFAT drive and a slow one, and raises the
# title's exception with a lock held
AMPR_WRAP := -Wl,--wrap=ariel_file_open_ro -Wl,--wrap=ariel_file_open_host_ro -Wl,--wrap=fstatfs -Wl,--wrap=statx -Wl,--wrap=pread -Wl,--wrap=pthread_mutex_lock
test_ampr: $(AMPR_SRC) libs/apr_cmd.h libs/process.h libs/root_rule.h libs/title_id_rule.h
	$(CC) $(CFLAGS) $(LDFLAGS) $(AMPR_WRAP) -o $@ $(AMPR_SRC)
	for m in 1 2 3 4 5 6 7 8 9 10 11 12 13 14 15 16 17 18 19; do $(CC) $(CFLAGS) -DAMPR_MUTATION=$$m $(LDFLAGS) $(AMPR_WRAP) -o test_ampr_m$$m $(AMPR_SRC) || exit 1; done
	for m in 1 2 3 4 5 6 7 8 9 10 11 12 13; do $(CC) $(CFLAGS) -DAPR_PATH_MUTATION=$$m $(LDFLAGS) $(AMPR_WRAP) -o test_ampr_p$$m $(AMPR_SRC) || exit 1; done
	for m in 1 2 3 4 5 6 7 8 9 10 11; do $(CC) $(CFLAGS) -DAPR_QUEUE_MUTATION=$$m $(LDFLAGS) $(AMPR_WRAP) -o test_ampr_q$$m $(AMPR_SRC) || exit 1; done

# batch 2c, the POSIX sockets on loopback (research/libkernel-spec/sockets.md)
test_ksocket: test_ksocket.c libs/kernel_socket.c libs/kernel_file.c libs/app_content.c libs/kernel_apr.c libs/ampr.c libs/kernel_aio.c libs/kernel_equeue.c libs/apr_cmd.h libs/process.h libs/title_id_rule.h
	$(CC) $(CFLAGS) $(LDFLAGS) -o $@ test_ksocket.c libs/kernel_socket.c libs/kernel_file.c libs/app_content.c libs/kernel_apr.c libs/ampr.c libs/kernel_aio.c libs/kernel_equeue.c

test_soa: test_soa.c libs/sync_on_address.c libs/process.h
	$(CC) $(CFLAGS) $(LDFLAGS) -o $@ test_soa.c libs/sync_on_address.c

# the library controls of --pad-control (sdk/PROPOSAL-scripted-input.md step 1; step 2's `frame` is
# checked in the same test against a stub, its videoout.c side in test_videoout): the same test with
# PAD_CONTROL_MUTATION 1 (the hook disabled), 2 (the idle timeout disabled), 3 ("until read" cut to
# time only), 4 (the cleanup's second pass cut: a frame written in its window stays), 5 (note()'s
# [pad] sticks lines disabled), 6 (the device's dead zone in the controller information); and of
# --pad-script: 7 (every `wait` met at once), 8 (a failed line does not stop the script); 10 (`home`
# taken in a title run); `check` requires each to fail its own checks. 11 to 34 (PAD_RULE_MUTANTS)
# each break one rule of libs/pad.c's ports, reads, other calls, SDK pad or log (the list: its head).
# PAD_WRAP: the test counts the library's calls into the SDK's pad
PAD_CONTROL_MUTANTS := test_pad_m1 test_pad_m2 test_pad_m3 test_pad_m4 test_pad_m5 test_pad_m6 test_pad_m7 test_pad_m8 test_pad_m9 test_pad_m10
PAD_RULE_MUTATIONS := 11 12 13 14 15 16 17 18 19 20 21 22 23 24 25 26 27 28 29 30 31 32 33 34
PAD_WRAP := -Wl,--wrap=ariel_pad_open,--wrap=ariel_pad_close,--wrap=ariel_pad_read_state,--wrap=ariel_pad_read
PAD_RULE_MUTANTS := $(PAD_RULE_MUTATIONS:%=test_pad_m%)
PAD_SRC := test_pad.c libs/pad.c libs/pad_control.c libs/mouse.c libs/keyboard.c
test_pad: $(PAD_SRC) libs/pad_ps5.h libs/pad_control.h libs/process.h $(SDK)/build/libariel.a
	$(CC) $(CFLAGS) $(LDFLAGS) $(PAD_WRAP) -o $@ $(PAD_SRC) $(SDK)/build/libariel.a -lpthread
	for m in 1 2 3 4 5 6 7 8 9 10 $(PAD_RULE_MUTATIONS); do $(CC) $(CFLAGS) -DPAD_CONTROL_MUTATION=$$m $(LDFLAGS) $(PAD_WRAP) -o test_pad_m$$m $(PAD_SRC) $(SDK)/build/libariel.a -lpthread || exit 1; done

test_user: test_user.c libs/user_service.c libs/np_manager.c libs/common_dialog.c libs/process.h
	$(CC) $(CFLAGS) $(LDFLAGS) -o $@ test_user.c libs/user_service.c libs/np_manager.c libs/common_dialog.c

# the controls of a title's handler that ends its thread inside a wait (process.h, "Waits"):
# ARIEL_WAIT_MUTATION 1 (the raise is never deferred) and 2 (the ended thread's record stays in the
# object), run on `test_ksync exit`; `check` requires 1 to fail, and 2 for each object alone (a sleep has
# no object that could keep the record)
KSYNC_SRC := test_ksync.c libs/kernel_sync.c libs/kernel_exception.c libs/pthread_thread.c libs/pthread_sync.c libs/sync_on_address.c libs/kernel_equeue.c libs/kernel_time.c
test_ksync: $(KSYNC_SRC) libs/process.h libs/clock_seam.h
	$(CC) $(CFLAGS) $(LDFLAGS) -o $@ $(KSYNC_SRC)
	for m in 1 2; do $(CC) $(CFLAGS) -DARIEL_WAIT_MUTATION=$$m $(LDFLAGS) -o test_ksync_m$$m $(KSYNC_SRC) || exit 1; done

# the library controls of the context list's trinity patch: test_agc against agc.c with
# AGC_CTX_MUTATION 1..5, each breaking one rule; `check` requires every one to fail
AGC_CTX_MS := 1 2 3 4 5
AGC_CTX_MUTANTS := $(addprefix test_agc_m,$(AGC_CTX_MS))
test_agc: test_agc.c agc_regdefs_tsv.h libs/agc.c libs/agc_regdefs.c libs/agc_defaults.h libs/agc_private.h libs/process.h
	$(CC) $(CFLAGS) $(LDFLAGS) -o $@ test_agc.c libs/agc.c libs/agc_regdefs.c
	for m in 1 2 3 4 5 6 7; do $(CC) $(CFLAGS) -DAGC_SEM_MUTATION=$$m $(LDFLAGS) -o test_agc_s$$m test_agc.c libs/agc.c libs/agc_regdefs.c || exit 1; done
	for m in $(AGC_CTX_MS); do $(CC) $(CFLAGS) -DAGC_CTX_MUTATION=$$m $(LDFLAGS) -o test_agc_m$$m test_agc.c libs/agc.c libs/agc_regdefs.c || exit 1; done

# the controls of the register defaults (research/clean-room/agc-defaults.md section 10): test_agc linked with
# a defective agc_regdefs.c. test_agc_flat has data in which versions 10 and 11 differ and must pass
# `flat12`; test_agc_flat_m1 is the same with AGC_FLAT_MUTATION 1 and must fail. The files are named one
# by one: as a pattern rule, make would also try to remake ../tools/agc_regdefs_test.py through it when the data is newer
AGC_DATA_MS := value v7-value slots dual-blend control-points htile-last
AGC_DATA_MUTANTS := $(AGC_DATA_MS:%=test_agc_data_%) test_agc_flat test_agc_flat_m1
$(AGC_DATA_MS:%=agc_regdefs_%.c) agc_regdefs_v10-apart.c: agc_regdefs_%.c: ../tools/agc_regdefs.py ../tools/agc_regdefs_test.py ../research/clean-room/agc-defaults.tsv
	python3 -I ../tools/agc_regdefs_test.py --mutant $* $@
$(AGC_DATA_MS:%=test_agc_data_%): test_agc_data_%: agc_regdefs_%.c test_agc.c agc_regdefs_tsv.h libs/agc.c libs/agc_defaults.h libs/agc_private.h libs/process.h
	$(CC) $(CFLAGS) $(LDFLAGS) -o $@ test_agc.c libs/agc.c $<
test_agc_flat: agc_regdefs_v10-apart.c test_agc.c agc_regdefs_tsv.h libs/agc.c libs/agc_defaults.h libs/agc_private.h libs/process.h
	$(CC) $(CFLAGS) $(LDFLAGS) -o $@ test_agc.c libs/agc.c $<
test_agc_flat_m1: agc_regdefs_v10-apart.c test_agc.c agc_regdefs_tsv.h libs/agc.c libs/agc_defaults.h libs/agc_private.h libs/process.h
	$(CC) $(CFLAGS) -DAGC_FLAT_MUTATION=1 $(LDFLAGS) -o $@ test_agc.c libs/agc.c $<
# the virtual clock (libs/vclock.c behind libs/clock_seam.h, ARIEL_VCLOCK in this test only) and its
# library controls: VCLOCK_MUTATION 1 (a woken waiter takes its mutex before it is queued for the
# baton), 2 (every waiter of the earliest deadline fired at once), 3 (no reset in a fork's child),
# 4 (a broadcast's wakees run without the baton), 5 (a sleep rounded down to microseconds); `check`
# requires each to fail its own check (2 wake, 1 determinism, 5 fork, 11 tie, 7 leak)
VCLOCK_MS := 1 2 3 4 5
VCLOCK_MUTANTS := $(addprefix test_vclock_m,$(VCLOCK_MS))
test_vclock: test_vclock.c libs/vclock.c libs/clock_seam.h
	$(CC) $(CFLAGS) -DARIEL_VCLOCK $(LDFLAGS) -o $@ test_vclock.c libs/vclock.c -lpthread
	for m in $(VCLOCK_MS); do $(CC) $(CFLAGS) -DARIEL_VCLOCK -DVCLOCK_MUTATION=$$m $(LDFLAGS) -o test_vclock_m$$m test_vclock.c libs/vclock.c -lpthread || exit 1; done

# ariel_display_place() on a fake KMS and IN_FENCE_FD's additions (sdk/PROPOSAL-display-hotplug.md amendment 2)
VO_TEST_WRAPS := -Wl,--wrap=drmModeAtomicAddProperty,--wrap=drmSetClientCap,--wrap=drmModeGetResources \
	-Wl,--wrap=drmModeGetPlaneResources,--wrap=drmModeGetPlane,--wrap=drmModeObjectGetProperties \
	-Wl,--wrap=drmModeGetProperty,--wrap=drmModeCreatePropertyBlob,--wrap=drmSyncobjCreate \
	-Wl,--wrap=drmSyncobjExportSyncFile,--wrap=drmSyncobjDestroy
test_videoout: test_videoout.c libs/gpu_alloc_log.h libs/videoout.c libs/kernel_equeue.c libs/fps_overlay.c libs/process.h libs/frame_ring.h libs/clock_seam.h libs/vclock.c $(SDK)/build/libariel.a
	@# the SDK's first commit checked on its real ariel_display_flip(): libdrm's atomic commit and CRTC read
	@# wrapped by the test (sdk/PROPOSAL-display-hotplug.md, amendment 1)
	@# ARIEL_VO_TEST: the test's hooks on the flip worker's path (videoout.c), not in ariel-run
	@# ARIEL_VCLOCK: the test on the virtual clock (libs/vclock.c; tools/README.md, "The virtual clock")
	$(CC) $(CFLAGS) -DARIEL_VO_TEST -DARIEL_VCLOCK $(LDFLAGS) -Wl,--wrap=drmModeAtomicCommit -Wl,--wrap=drmModeGetCrtc \
		$(VO_TEST_WRAPS) -o $@ test_videoout.c \
		libs/videoout.c libs/kernel_equeue.c libs/fps_overlay.c libs/vclock.c $(LDLIBS) -lpthread
	@# VO_SIG_MUTATION 1: --pad-control's signature over the lit count, not the pixels (step 3's control)
	$(CC) $(CFLAGS) -DARIEL_VO_TEST -DARIEL_VCLOCK -DVO_SIG_MUTATION=1 $(LDFLAGS) -Wl,--wrap=drmModeAtomicCommit \
		-Wl,--wrap=drmModeGetCrtc $(VO_TEST_WRAPS) -o test_videoout_sig_m1 test_videoout.c \
		libs/videoout.c libs/kernel_equeue.c libs/fps_overlay.c libs/vclock.c $(LDLIBS) -lpthread
	@# VO_SIG_MUTATION 2: the flip worker no longer stores the sample's signature (status's sig stale)
	$(CC) $(CFLAGS) -DARIEL_VO_TEST -DARIEL_VCLOCK -DVO_SIG_MUTATION=2 $(LDFLAGS) -Wl,--wrap=drmModeAtomicCommit \
		-Wl,--wrap=drmModeGetCrtc $(VO_TEST_WRAPS) -o test_videoout_sig_m2 test_videoout.c \
		libs/videoout.c libs/kernel_equeue.c libs/fps_overlay.c libs/vclock.c $(LDLIBS) -lpthread
	@# VO_OPTION_MUTATION 1: word 0 of the output options not checked (sceVideoOutIsOutputSupported)
	$(CC) $(CFLAGS) -DARIEL_VO_TEST -DARIEL_VCLOCK -DVO_OPTION_MUTATION=1 $(LDFLAGS) -Wl,--wrap=drmModeAtomicCommit \
		-Wl,--wrap=drmModeGetCrtc $(VO_TEST_WRAPS) -o test_videoout_opt_m1 test_videoout.c \
		libs/videoout.c libs/kernel_equeue.c libs/fps_overlay.c libs/vclock.c $(LDLIBS) -lpthread

# the controls of the descriptor events (EQUEUE_MUTATION 1..16, libs/kernel_equeue.c): `check` requires
# each to fail the check of the rule named beside it (research/clean-room/lot6-tests.md, section 2)
EQUEUE_MS := 1 2 3 4 5 6 7 8 9 10 11 12 13 14 15 16
EQUEUE_MUTANTS := $(addprefix test_equeue_m,$(EQUEUE_MS))
test_equeue: test_equeue.c libs/kernel_equeue.c libs/process.h
	$(CC) $(CFLAGS) $(LDFLAGS) -o $@ test_equeue.c libs/kernel_equeue.c
	for m in $(EQUEUE_MS); do $(CC) $(CFLAGS) -DEQUEUE_MUTATION=$$m $(LDFLAGS) -o test_equeue_m$$m test_equeue.c libs/kernel_equeue.c || exit 1; done

test_savedata: test_savedata.c libs/savedata.c libs/savedata_param.h libs/process.h
	$(CC) $(CFLAGS) $(LDFLAGS) -o $@ test_savedata.c libs/savedata.c

# the one-time move of the pre-clean-room save data (savedata_migrate.c; installed by the image's
# ariel-run package, run once by the author); its test is built again with each broken rule 1..5
SDM_MUTANTS := test_savedata_migrate_m1 test_savedata_migrate_m2 test_savedata_migrate_m3 test_savedata_migrate_m4 test_savedata_migrate_m5
ariel-savedata-migrate: savedata_migrate.c libs/savedata_param.h
	$(CC) $(CFLAGS) $(LDFLAGS) -o $@ savedata_migrate.c
test_savedata_migrate: test_savedata_migrate.c savedata_migrate.c libs/savedata_param.h
	$(CC) $(CFLAGS) $(LDFLAGS) -o $@ test_savedata_migrate.c
	for m in 1 2 3 4 5; do $(CC) $(CFLAGS) -DSDM_MUTATION=$$m $(LDFLAGS) -o test_savedata_migrate_m$$m test_savedata_migrate.c || exit 1; done
$(SDM_MUTANTS): test_savedata_migrate

test_system_service: test_system_service.c libs/system_service.c libs/process.h
	$(CC) $(CFLAGS) $(LDFLAGS) -o $@ test_system_service.c libs/system_service.c

test_agc_driver: test_agc_driver.c libs/agc_driver.c libs/kernel_equeue.c libs/agc_private.h libs/process.h
	$(CC) $(CFLAGS) $(LDFLAGS) -o $@ test_agc_driver.c libs/agc_driver.c libs/kernel_equeue.c
	$(CC) $(CFLAGS) -DAGC_EOS_MUTATION=2 $(LDFLAGS) -o test_agc_driver_m2 test_agc_driver.c libs/agc_driver.c libs/kernel_equeue.c

# the controls of the wait, DMA_DATA and COPY_DATA writers (AGC_PKT_MUTATION 1..17) and of two
# packets of test_own_packets (18, 19) and the occlusion dump's (20, 21), libs/agc_cb.c:
# `check` requires each to fail the check named beside it
AGC_CB_RULES := 1 2 3 4 5 6 7 8 9 10 11 12 13 14 15 16 17 18 19 20 21
AGC_CB_MUTANTS := $(addprefix test_agc_cb_r,$(AGC_CB_RULES))
# rows that are not in the repository, compared with when they are on the PC (test_agc_cb.c, its header)
AGC_CB_LOCAL_ROWS := $(wildcard ../private/prosper-rows/*.inc)
test_agc_cb: test_agc_cb.c libs/agc_cb.c libs/process.h $(AGC_CB_LOCAL_ROWS)
	$(CC) $(CFLAGS) $(LDFLAGS) -o $@ test_agc_cb.c libs/agc_cb.c
	$(CC) $(CFLAGS) -DAGC_RANGE_MUTATION=1 $(LDFLAGS) -o test_agc_cb_m1 test_agc_cb.c libs/agc_cb.c
	for m in $(AGC_CB_RULES); do $(CC) $(CFLAGS) -DAGC_PKT_MUTATION=$$m $(LDFLAGS) -o test_agc_cb_r$$m test_agc_cb.c libs/agc_cb.c || exit 1; done

test_agc_submit: test_agc_submit.c cq_probe_cb.h ../tests/graphics/pixel_pipe_stat.h libs/gpu_alloc_log.h libs/mem_peek.h libs/agc_submit.c libs/agc_flat_slot.c libs/agc_dump.c libs/agc_cb.c libs/agc_regdefs.c libs/sys_blobs.c libs/agc_defaults.h libs/agc_private.h libs/process.h $(SDK)/build/libariel.a
	$(CC) $(CFLAGS) $(LDFLAGS) -o $@ test_agc_submit.c libs/agc_submit.c libs/agc_flat_slot.c libs/agc_dump.c libs/agc_cb.c libs/agc_regdefs.c libs/sys_blobs.c $(LDLIBS)
	$(CC) $(CFLAGS) -DAGC_PLACE_MUTATION=1 -DAGC_WRITES_MUTATION=1 $(LDFLAGS) -o test_agc_submit_m1 test_agc_submit.c libs/agc_submit.c libs/agc_flat_slot.c libs/agc_dump.c libs/agc_cb.c libs/agc_regdefs.c libs/sys_blobs.c $(LDLIBS)
	$(CC) $(CFLAGS) -DAGC_EOS_MUTATION=1 $(LDFLAGS) -o test_agc_submit_m2 test_agc_submit.c libs/agc_submit.c libs/agc_flat_slot.c libs/agc_dump.c libs/agc_cb.c libs/agc_regdefs.c libs/sys_blobs.c $(LDLIBS)
	$(CC) $(CFLAGS) -DAGC_ISEL3_MUTATION=1 $(LDFLAGS) -o test_agc_submit_m3 test_agc_submit.c libs/agc_submit.c libs/agc_flat_slot.c libs/agc_dump.c libs/agc_cb.c libs/agc_regdefs.c libs/sys_blobs.c $(LDLIBS)
	$(CC) $(CFLAGS) -DAGC_MARK_MUTATION=1 $(LDFLAGS) -o test_agc_submit_m4 test_agc_submit.c libs/agc_submit.c libs/agc_flat_slot.c libs/agc_dump.c libs/agc_cb.c libs/agc_regdefs.c libs/sys_blobs.c $(LDLIBS)
	$(CC) $(CFLAGS) -DAGC_NAMES_MUTATION=1 $(LDFLAGS) -o test_agc_submit_m5 test_agc_submit.c libs/agc_submit.c libs/agc_flat_slot.c libs/agc_dump.c libs/agc_cb.c libs/agc_regdefs.c libs/sys_blobs.c $(LDLIBS)
	$(CC) $(CFLAGS) -DAGC_NAMES_MUTATION=2 $(LDFLAGS) -o test_agc_submit_m6 test_agc_submit.c libs/agc_submit.c libs/agc_flat_slot.c libs/agc_dump.c libs/agc_cb.c libs/agc_regdefs.c libs/sys_blobs.c $(LDLIBS)
	$(CC) $(CFLAGS) -DAGC_PEEK_MUTATION=1 $(LDFLAGS) -o test_agc_submit_m17 test_agc_submit.c libs/agc_submit.c libs/agc_flat_slot.c libs/agc_dump.c libs/agc_cb.c libs/agc_regdefs.c libs/sys_blobs.c $(LDLIBS)
	$(CC) $(CFLAGS) -DAGC_WB_MUTATION=1 $(LDFLAGS) -o test_agc_submit_m7 test_agc_submit.c libs/agc_submit.c libs/agc_flat_slot.c libs/agc_dump.c libs/agc_cb.c libs/agc_regdefs.c libs/sys_blobs.c $(LDLIBS)

# the control of ariel-run --dump-shaders: AGC_DUMP_MUTATION 1 dumps the header after relocation;
# `check` requires both "header as passed" checks to fail. The control of the GFX10 VERT_GRP_SIZE
# rule (sdk/PROPOSAL-ge-cntl-vert-grp.md): AGC_VERT_GRP_MUTATION 1 leaves GE_CNTL unchanged
# (test_agc_shader_m35, numbered after the agc controls' m34); `check` requires the "vert grp:"
# checks of the rewritten values to fail
# The controls of the primitive state, the payload, the oversubscription's waves, the interpolant
# mapping, sceAgcLinkShaders and the fusion (AGC_SHADER_MUTATION 1..33): `check` requires each to fail the check named beside it
AGC_SHADER_RULES := 1 2 3 4 5 6 7 8 9 10 11 12 13 14 15 16 17 18 19 20 21 22 23 24 25 26 27 28 29 30 31 32 33
AGC_SHADER_MUTANTS := $(addprefix test_agc_shader_r,$(AGC_SHADER_RULES))
test_agc_shader: test_agc_shader.c libs/agc_shader.c libs/process.h
	$(CC) $(CFLAGS) $(LDFLAGS) -o $@ test_agc_shader.c libs/agc_shader.c
	$(CC) $(CFLAGS) -DAGC_DUMP_MUTATION=1 $(LDFLAGS) -o test_agc_shader_m1 test_agc_shader.c libs/agc_shader.c
	$(CC) $(CFLAGS) -DAGC_VERT_GRP_MUTATION=1 $(LDFLAGS) -o test_agc_shader_m35 test_agc_shader.c libs/agc_shader.c
	for m in $(AGC_SHADER_RULES); do $(CC) $(CFLAGS) -DAGC_SHADER_MUTATION=$$m $(LDFLAGS) -o test_agc_shader_r$$m test_agc_shader.c libs/agc_shader.c || exit 1; done

AJM_LIBS = $(shell pkg-config --libs libavcodec libavutil) -lm
test_ajm: test_ajm.c libs/ajm.c libs/process.h $(ATRAC9_SRC) $(ATRAC9_HDR)
	$(CC) $(CFLAGS) $(LDFLAGS) -o $@ test_ajm.c libs/ajm.c $(ATRAC9_SRC) $(AJM_LIBS)

# the controls of the ATRAC9 path (sdk/PROPOSAL-ajm-atrac9.md), each a target of its own and a
# prerequisite of check (as the avplayer controls), each run on the whole test, which must fail:
# AJM_MUTATION 1 a frame counted as the superframe's bytes / its frames (not the decoder's count),
# 2 NOT_ENOUGH_ROOM not reported when the input ran out too, 3 one frame per job, 4 the gapless total
# not applied to ATRAC9, 5 ClearContext keeping the decoder, 6 the decoded total counting the skipped
# samples, 7 a batch record's size not checked at Start, 8 Start refusing a priority below 20, 9 block
# configurations 6 and 7 (vibration) sent to LibAtrac9 instead of vgmstream's decoder; ATRAC9_GUARD_MUTATION 1-6: 1-5 each of Ariel's guards in libs/libatrac9/ undone, 6 its sign
# extension with the sign left out (the undefined shift itself gives the same values on GCC)
AJM_MUTANTS := test_ajm_m1 test_ajm_m2 test_ajm_m3 test_ajm_m4 test_ajm_m5 test_ajm_m6 test_ajm_m7 test_ajm_m8 test_ajm_m9 test_ajm_g1 test_ajm_g2 test_ajm_g3 test_ajm_g4 test_ajm_g5 test_ajm_g6
test_ajm_m%: test_ajm.c libs/ajm.c libs/process.h $(ATRAC9_SRC) $(ATRAC9_HDR)
	$(CC) $(CFLAGS) -DAJM_MUTATION=$* $(LDFLAGS) -o $@ test_ajm.c libs/ajm.c $(ATRAC9_SRC) $(AJM_LIBS)
test_ajm_g%: test_ajm.c libs/ajm.c libs/process.h $(ATRAC9_SRC) $(ATRAC9_HDR)
	$(CC) $(CFLAGS) -DATRAC9_GUARD_MUTATION=$* $(LDFLAGS) -o $@ test_ajm.c libs/ajm.c $(ATRAC9_SRC) $(AJM_LIBS)

test_acm: test_acm.c libs/acm.c libs/process.h
	@# the wrap: the test sees the wait really block (its gate, test_acm.c)
	$(CC) $(CFLAGS) $(LDFLAGS) -pthread -Wl,--wrap=pthread_cond_wait -o $@ test_acm.c libs/acm.c

test_audio_out2: test_audio_out2.c libs/audio_out2.c libs/system_audio.c libs/system_audio.h libs/process.h $(SDK)/build/libariel.a
	$(CC) $(CFLAGS) $(LDFLAGS) -Wl,--wrap=ariel_audio_out_output -o $@ test_audio_out2.c libs/audio_out2.c libs/system_audio.c $(SDK)/build/libariel.a -lm
	@# AO2_MUTATION 1: the speaker report's arguments checked before the initialisation; 2: 8 bits for a port's slot in its
	@# handle; 3: the object ports' side not applied (libs/audio_out2.c)
	for m in 1 2 3; do $(CC) $(CFLAGS) -DAO2_MUTATION=$$m $(LDFLAGS) -Wl,--wrap=ariel_audio_out_output -o test_audio_out2_m$$m test_audio_out2.c libs/audio_out2.c libs/system_audio.c $(SDK)/build/libariel.a -lm || exit 1; done

test_audio_out: test_audio_out.c libs/audio_out.c libs/audio_in.c libs/system_audio.c libs/system_audio.h libs/audio_trace.h libs/process.h $(SDK)/build/libariel.a
	$(CC) $(CFLAGS) $(LDFLAGS) -o $@ test_audio_out.c libs/audio_out.c libs/audio_in.c libs/system_audio.c $(SDK)/build/libariel.a -lm
	@# AO_MUTATION 1: the pad speaker's default mix level not unity (libs/audio_out.c, its header)
	$(CC) $(CFLAGS) -DAO_MUTATION=1 $(LDFLAGS) -o test_audio_out_m1 test_audio_out.c libs/audio_out.c libs/audio_in.c libs/system_audio.c $(SDK)/build/libariel.a -lm

test_audio_in: test_audio_in.c libs/audio_in.c libs/process.h
	$(CC) $(CFLAGS) $(LDFLAGS) -o $@ test_audio_in.c libs/audio_in.c
	@# AUDIO_IN_MUTATION 1: HqOpen takes what Open takes; 2: a ninth handle; 3: twice the block; 4, 5: IsPadEmbeddedMic with no handle rule, answering 1 (libs/audio_in.c)
	for m in 1 2 3 4 5; do $(CC) $(CFLAGS) -DAUDIO_IN_MUTATION=$$m $(LDFLAGS) -o test_audio_in_m$$m test_audio_in.c libs/audio_in.c || exit 1; done

test_convert_keycode: test_convert_keycode.c libs/convert_keycode.c libs/convert_keycode_base.h libs/process.h
	$(CC) $(CFLAGS) $(LDFLAGS) -o $@ test_convert_keycode.c libs/convert_keycode.c

test_rtc: test_rtc.c libs/rtc.c libs/kernel_tz.c libs/kernel_process.c libs/process.h
	$(CC) $(CFLAGS) $(LDFLAGS) -o $@ test_rtc.c libs/rtc.c libs/kernel_tz.c libs/kernel_process.c

test_unwind: test_unwind.c libs/kernel_unwind.c libs/process.h
	$(CC) $(CFLAGS) $(LDFLAGS) -o $@ test_unwind.c libs/kernel_unwind.c

test_json2: test_json2.c libs/json2.c libs/process.h
	$(CC) $(CFLAGS) $(LDFLAGS) -o $@ test_json2.c libs/json2.c

# title I's rows; the controls are json2.c with JSON2_MUTATION 1..7 and rudp.c with RUDP_MUTATION 1..3
JSON2_I_MUTANTS := test_json2_title_i_m1 test_json2_title_i_m2 test_json2_title_i_m3 test_json2_title_i_m4 test_json2_title_i_m5 test_json2_title_i_m6 test_json2_title_i_m7
test_json2_title_i: test_json2_title_i.c libs/json2.c libs/process.h
	$(CC) $(CFLAGS) $(LDFLAGS) -o $@ test_json2_title_i.c libs/json2.c -lm
	for m in 1 2 3 4 5 6 7; do $(CC) $(CFLAGS) -DJSON2_MUTATION=$$m $(LDFLAGS) -o test_json2_title_i_m$$m test_json2_title_i.c libs/json2.c -lm || exit 1; done

RUDP_MUTANTS := test_rudp_m1 test_rudp_m2 test_rudp_m3
test_rudp: test_rudp.c libs/rudp.c libs/process.h
	$(CC) $(CFLAGS) $(LDFLAGS) -o $@ test_rudp.c
	for m in 1 2 3; do $(CC) $(CFLAGS) -DRUDP_MUTATION=$$m $(LDFLAGS) -o test_rudp_m$$m test_rudp.c || exit 1; done

# worker threads for real: with the title's thread and semaphore code; the controls are JOBMGR_MUTATION 1..3
JOBMGR_MUTANTS := test_job_manager_m1 test_job_manager_m2 test_job_manager_m3
JOBMGR_SRC := test_job_manager.c libs/job_manager.c libs/kernel_sync.c libs/kernel_exception.c libs/pthread_thread.c libs/pthread_sync.c libs/kernel_time.c
test_job_manager: $(JOBMGR_SRC) libs/process.h
	$(CC) $(CFLAGS) $(LDFLAGS) -o $@ $(JOBMGR_SRC)
	for m in 1 2 3; do $(CC) $(CFLAGS) -DJOBMGR_MUTATION=$$m $(LDFLAGS) -o test_job_manager_m$$m $(JOBMGR_SRC) || exit 1; done

# the controls: font.c with FONT_MUTATION 1 (a field moved by 8), 2 (malloc in place of the title's interface) and
# 3 (a write at +0x30 of the descriptor); font_open.c, font_set.c and font_files.c with FONT_OPEN_MUTATION 1 (the Arabic
# flag ignored), 2 (a file's hash not judged), 3 (the count of external fonts not kept), 4 (a system face kept
# after its last set closes), 5 (a JG2 set in the wrong weight) and 6 (the system's writing of the CJK files not waited for); font_metrics.c with FONT_METRICS_MUTATION 1 (points for pixels), 2 (the top bearing's
# sign), 3 (ascent and descent exchanged), 4 (width and height exchanged), 5 (the font's scale in place of the
# drawing's) and 6 (the lock given back before the glyph is read); font_draw.c with FONT_DRAW_MUTATION 1 (one pixel lower), 2 (one
# pixel past the right edge), 3 (w and h exchanged), 4 (coverage written, not added), 5 (the lock given back before the outline is
# drawn) and 6 (the pen's fraction dropped)
FONT_MUTANTS := test_font_m1 test_font_m2 test_font_m3 test_font_open_m1 test_font_open_m2 test_font_open_m3 test_font_open_m4 test_font_open_m5 test_font_open_m6 \
	test_font_metrics_m1 test_font_metrics_m2 test_font_metrics_m3 test_font_metrics_m4 test_font_metrics_m5 test_font_metrics_m6 \
	test_font_draw_m1 test_font_draw_m2 test_font_draw_m3 test_font_draw_m4 test_font_draw_m5 test_font_draw_m6
test_font: test_font.c libs/font.c libs/font.h libs/process.h
	$(CC) $(CFLAGS) $(LDFLAGS) -o $@ test_font.c
	for m in 1 2 3; do $(CC) $(CFLAGS) -DFONT_MUTATION=$$m $(LDFLAGS) -o test_font_m$$m test_font.c || exit 1; done
# where boot-fonts leaves its lock and its copies: a folder of the test's
FONT_OPEN_RUN := '-DFONT_RUN_DIR="$(FONT_DIR)/run"'
FONT_OPEN := test_font_open.c libs/font.c libs/font_open.c libs/font_set.c libs/font_files.c
test_font_open: $(FONT_OPEN) libs/font.h libs/font_state.h libs/font_files.h libs/process.h $(FT_LIB)
	$(CC) $(CFLAGS) $(FT_CPPFLAGS) $(FONT_OPEN_RUN) $(LDFLAGS) -o $@ $(FONT_OPEN) $(FT_LDLIBS) $(SSLLIBS)
	for m in 1 2 3 4 5 6; do $(CC) $(CFLAGS) $(FT_CPPFLAGS) $(FONT_OPEN_RUN) -DFONT_OPEN_MUTATION=$$m $(LDFLAGS) -o test_font_open_m$$m $(FONT_OPEN) $(FT_LDLIBS) $(SSLLIBS) || exit 1; done
FONT_METRICS := test_font_metrics.c libs/font_metrics.c $(filter libs/%,$(FONT_OPEN))
test_font_metrics: $(FONT_METRICS) test_font_tables.h libs/font.h libs/font_state.h libs/font_files.h libs/process.h $(FT_LIB)
	$(CC) $(CFLAGS) $(FT_CPPFLAGS) $(LDFLAGS) -o $@ $(FONT_METRICS) $(FT_LDLIBS) $(SSLLIBS) -lm
	for m in 1 2 3 4 5 6; do $(CC) $(CFLAGS) $(FT_CPPFLAGS) -DFONT_METRICS_MUTATION=$$m $(LDFLAGS) -o test_font_metrics_m$$m $(FONT_METRICS) $(FT_LDLIBS) $(SSLLIBS) -lm || exit 1; done
FONT_DRAW := test_font_draw.c libs/font_draw.c $(filter libs/%,$(FONT_METRICS))
test_font_draw: $(FONT_DRAW) test_font_tables.h ../tools/fontc/stb_truetype.h libs/font.h libs/font_state.h libs/font_files.h libs/process.h $(FT_LIB)
	$(CC) $(CFLAGS) $(FT_CPPFLAGS) $(LDFLAGS) -o $@ $(FONT_DRAW) $(FT_LDLIBS) $(SSLLIBS) -lm
	for m in 1 2 3 4 5 6; do $(CC) $(CFLAGS) $(FT_CPPFLAGS) -DFONT_DRAW_MUTATION=$$m $(LDFLAGS) -o test_font_draw_m$$m $(FONT_DRAW) $(FT_LDLIBS) $(SSLLIBS) -lm || exit 1; done
# one line of text drawn as title I draws its first, to look at
font-picture: test_font_draw $(FONT_DIR)/.fetched
	ARIEL_FONTS=$(FONT_DIR) ./test_font_draw picture build/font-first-text.pgm
.PHONY: font-picture

NETK := libs/kernel_socket.c libs/kernel_file.c libs/app_content.c libs/kernel_apr.c libs/ampr.c libs/kernel_aio.c libs/kernel_equeue.c
# the controls of sceHttpUriEscape: the same test against http.c with HTTP_URI_MUTATION 1 ("/" kept)
# and 2 (lower-case hexadecimal digits), run on the escape checks alone (`test_http escape`);
# `check` requires each to fail
HTTP_URI_MUTANTS := test_http_m1 test_http_m2
test_http: test_http.c libs/http.c libs/http_xfer.c libs/http_xfer.h libs/net.c libs/ssl.c libs/tls.h $(NETK) libs/process.h libs/title_id_rule.h
	$(CC) $(CFLAGS) $(LDFLAGS) -o $@ test_http.c libs/http.c libs/http_xfer.c libs/net.c libs/ssl.c $(NETK) -lpthread $(SSLLIBS) $(H2LIBS)
	for m in 1 2; do $(CC) $(CFLAGS) -DHTTP_URI_MUTATION=$$m $(LDFLAGS) -o test_http_m$$m test_http.c libs/http.c libs/http_xfer.c libs/net.c libs/ssl.c $(NETK) -lpthread $(SSLLIBS) $(H2LIBS) || exit 1; done

# the library controls of the WebApi2 requests: the same test against np_web_api2.c with
# WEBAPI2_MUTATION 1..4, each breaking one answer (libs/np_web_api2.c, its header), run on the
# request block alone (`test_net webapi2`); `check` requires every one of them to fail
WEBAPI2_MUTANTS := test_net_m1 test_net_m2 test_net_m3 test_net_m4
# the control of the NetCtl callback slots: net_ctl.c with NET_CTL_MUTATION 1 (a removed callback still
# called), run on that block alone (`test_net netctl`); `check` requires its events check to fail
NET_CTL_MUTANTS := test_net_m5 test_net_m6
test_net: test_net.c libs/net.c libs/ssl.c libs/tls.h libs/http2.c libs/http2_cookie.c libs/http2_cookie.h libs/http_xfer.c libs/http_xfer.h libs/np_web_api2.c libs/net_ctl.c libs/random.c libs/remoteplay.c $(NETK) libs/process.h libs/title_id_rule.h
	$(CC) $(CFLAGS) $(LDFLAGS) -o $@ test_net.c libs/net.c libs/ssl.c libs/http2.c libs/http2_cookie.c libs/http_xfer.c libs/np_web_api2.c libs/net_ctl.c libs/random.c libs/remoteplay.c $(NETK) $(SSLLIBS) $(H2LIBS)
	for m in 1 2 3 4; do $(CC) $(CFLAGS) -DNET_TEXT_MUTATION=$$m $(LDFLAGS) -o test_net_t$$m test_net.c libs/net.c libs/ssl.c libs/http2.c libs/http2_cookie.c libs/http_xfer.c libs/np_web_api2.c libs/net_ctl.c libs/random.c libs/remoteplay.c $(NETK) $(SSLLIBS) $(H2LIBS) || exit 1; done
	for m in 1 2 3 4; do $(CC) $(CFLAGS) -DWEBAPI2_MUTATION=$$m $(LDFLAGS) -o test_net_m$$m test_net.c libs/net.c libs/ssl.c libs/http2.c libs/http2_cookie.c libs/http_xfer.c libs/np_web_api2.c libs/net_ctl.c libs/random.c libs/remoteplay.c $(NETK) $(SSLLIBS) $(H2LIBS) || exit 1; done
	$(CC) $(CFLAGS) -DNET_CTL_MUTATION=1 $(LDFLAGS) -o test_net_m5 test_net.c libs/net.c libs/ssl.c libs/http2.c libs/http2_cookie.c libs/http_xfer.c libs/np_web_api2.c libs/net_ctl.c libs/random.c libs/remoteplay.c $(NETK) $(SSLLIBS) $(H2LIBS)
	$(CC) $(CFLAGS) -DNET_CTL_MUTATION=2 $(LDFLAGS) -o test_net_m6 test_net.c libs/net.c libs/ssl.c libs/http2.c libs/http2_cookie.c libs/http_xfer.c libs/np_web_api2.c libs/net_ctl.c libs/random.c libs/remoteplay.c $(NETK) $(SSLLIBS) $(H2LIBS)

# the library controls of the WebSocket calls: the same test against http2.c with HTTP2_WS_MUTATION
# 1..5, each breaking one answer (libs/http2.c, its header), run on the WebSocket checks alone
# (`test_http2 ws`); `check` requires every one of them to fail
HTTP2_WS_MUTANTS := test_http2_m1 test_http2_m2 test_http2_m3 test_http2_m4 test_http2_m5
# and of the cookie store (HTTP2_COOKIE_MUTATION 1..14, libs/http2_cookie.c's header, run on
# `test_http2 cookies`) and the HTTP/2 engine (HTTP2_ENGINE_MUTATION 1..3, libs/http_xfer.c, run
# on `test_http2 h2`); `check` requires every one of them to fail
HTTP2_COOKIE_MUTANTS := $(foreach m,1 2 3 4 5 6 7 8 9 10 11 12 13 14,test_http2_c$(m))
HTTP2_ENGINE_MUTANTS := test_http2_e1 test_http2_e2 test_http2_e3
HTTP2_SRC := test_http2.c libs/http2.c libs/http2_cookie.c libs/http_xfer.c libs/net.c libs/ssl.c $(NETK)
test_http2: test_http2.c libs/http2.c libs/http2_cookie.c libs/http2_cookie.h libs/http_xfer.c libs/http_xfer.h libs/net.c libs/ssl.c libs/tls.h $(NETK) libs/process.h
	$(CC) $(CFLAGS) $(LDFLAGS) -o $@ $(HTTP2_SRC) -lpthread $(SSLLIBS) $(H2LIBS)
	for m in 1 2 3 4 5; do $(CC) $(CFLAGS) -DHTTP2_WS_MUTATION=$$m $(LDFLAGS) -o test_http2_m$$m $(HTTP2_SRC) -lpthread $(SSLLIBS) $(H2LIBS) || exit 1; done
	for m in 1 2 3 4 5 6 7 8 9 10 11 12 13 14; do $(CC) $(CFLAGS) -DHTTP2_COOKIE_MUTATION=$$m $(LDFLAGS) -o test_http2_c$$m $(HTTP2_SRC) -lpthread $(SSLLIBS) $(H2LIBS) || exit 1; done
	for m in 1 2 3; do $(CC) $(CFLAGS) -DHTTP2_ENGINE_MUTATION=$$m $(LDFLAGS) -o test_http2_e$$m $(HTTP2_SRC) -lpthread $(SSLLIBS) $(H2LIBS) || exit 1; done

test_np_game_intent: test_np_game_intent.c libs/np_game_intent.c libs/process.h
	$(CC) $(CFLAGS) $(LDFLAGS) -o $@ test_np_game_intent.c libs/np_game_intent.c

test_game_update: test_game_update.c libs/game_update.c libs/process.h
	$(CC) $(CFLAGS) $(LDFLAGS) -o $@ test_game_update.c libs/game_update.c

test_appinstutil: test_appinstutil.c libs/app_inst_util.c libs/process.h
	$(CC) $(CFLAGS) $(LDFLAGS) -o $@ test_appinstutil.c libs/app_inst_util.c

test_playgo: test_playgo.c libs/playgo.c libs/process.h
	$(CC) $(CFLAGS) $(LDFLAGS) -o $@ test_playgo.c libs/playgo.c

test_voice_qos: test_voice_qos.c libs/voice_qos.c libs/process.h
	$(CC) $(CFLAGS) $(LDFLAGS) -o $@ test_voice_qos.c libs/voice_qos.c -lm

test_share: test_share.c libs/share.c libs/process.h
	$(CC) $(CFLAGS) $(LDFLAGS) -o $@ test_share.c libs/share.c

test_game_live_streaming: test_game_live_streaming.c libs/game_live_streaming.c libs/process.h
	$(CC) $(CFLAGS) $(LDFLAGS) -o $@ test_game_live_streaming.c libs/game_live_streaming.c

test_share_play: test_share_play.c libs/share_play.c libs/process.h
	$(CC) $(CFLAGS) $(LDFLAGS) -o $@ test_share_play.c libs/share_play.c

test_content_export: test_content_export.c libs/content_export.c libs/process.h
	$(CC) $(CFLAGS) $(LDFLAGS) -o $@ test_content_export.c libs/content_export.c
test_system_gesture: test_system_gesture.c libs/system_gesture.c libs/process.h libs/pad_ps5.h
	$(CC) $(CFLAGS) $(LDFLAGS) -o $@ test_system_gesture.c libs/system_gesture.c

test_np_entitlement_access: test_np_entitlement_access.c libs/np_entitlement_access.c libs/process.h
	$(CC) $(CFLAGS) $(LDFLAGS) -o $@ test_np_entitlement_access.c libs/np_entitlement_access.c

# the library controls: the same test against np_session_signaling.c with SIGNALING_MUTATION 1..8, each
# breaking one rule (its header); `check` requires every one of them to fail the check that names it
SIGNALING_MUTANTS := test_np_session_signaling_m1 test_np_session_signaling_m2 test_np_session_signaling_m3 test_np_session_signaling_m4 test_np_session_signaling_m5 test_np_session_signaling_m6 test_np_session_signaling_m7 test_np_session_signaling_m8
test_np_session_signaling: test_np_session_signaling.c libs/np_session_signaling.c libs/process.h
	$(CC) $(CFLAGS) $(LDFLAGS) -o $@ test_np_session_signaling.c libs/np_session_signaling.c
	for m in 1 2 3 4 5 6 7 8; do $(CC) $(CFLAGS) -DSIGNALING_MUTATION=$$m $(LDFLAGS) -o test_np_session_signaling_m$$m test_np_session_signaling.c libs/np_session_signaling.c || exit 1; done

# the library controls: the same test against np_uds.c with NP_UDS_MUTATION 1..5, each breaking one
# rule (libs/np_uds.c, its header); `check` requires every one of them to fail
NP_UDS_MS := 1 2 3 4 5
NP_UDS_MUTANTS := $(addprefix test_np_uds_m,$(NP_UDS_MS))
test_np_uds: test_np_uds.c libs/np_uds.c libs/np_trophy2.h libs/process.h
	$(CC) $(CFLAGS) $(LDFLAGS) -o $@ test_np_uds.c libs/np_uds.c
	for m in $(NP_UDS_MS); do $(CC) $(CFLAGS) -DNP_UDS_MUTATION=$$m $(LDFLAGS) -o test_np_uds_m$$m test_np_uds.c libs/np_uds.c || exit 1; done

# a title's option file, read by loader/option_file.c and by tools/title_options.py (the same cases, tools/title_options_test.py);
# loader/image.c gives the made-up modules' segments. The controls: TITLE_OPTIONS_MUTATION 1..21 (the list in option_file.c)
TITLE_OPTIONS_MS := 1 2 3 4 5 6 7 8 9 10 11 12 13 14 15 16 17 18 19 20 21
TITLE_OPTIONS_MUTANTS := $(addprefix test_title_options_m,$(TITLE_OPTIONS_MS))
TITLE_OPTIONS := test_title_options.c loader/option_file.c loader/image.c libs/json_read.c
test_title_options: $(TITLE_OPTIONS) loader/option_file.h loader/image.h libs/json_read.h
	$(CC) $(CFLAGS) $(LDFLAGS) -o $@ $(TITLE_OPTIONS) -lm
	for m in $(TITLE_OPTIONS_MS); do $(CC) $(CFLAGS) -DTITLE_OPTIONS_MUTATION=$$m $(LDFLAGS) -o test_title_options_m$$m $(TITLE_OPTIONS) -lm || exit 1; done

# the options written into the title's modules (loader/option_load.c, tools/title_option_load_test.py); the controls:
# OPTION_LOAD_MUTATION 1..16 (the list in option_load.c; 10 is option_file.c's own 22)
OPTION_LOAD_MS := 1 2 3 4 5 6 7 8 9 10 11 12 13 14 15 16
OPTION_LOAD_MUTANTS := $(addprefix test_option_load_m,$(OPTION_LOAD_MS))
OPTION_LOAD := test_option_load.c loader/option_load.c loader/option_file.c loader/module.c loader/image.c libs/json_read.c
test_option_load: $(OPTION_LOAD) loader/option_load.h loader/option_file.h loader/module.h loader/image.h loader/trap.h libs/json_read.h libs/title_id_rule.h
	$(CC) $(CFLAGS) $(LDFLAGS) -o $@ $(OPTION_LOAD) $(SSLLIBS) -lm
	for m in $(OPTION_LOAD_MS); do $(CC) $(CFLAGS) -DOPTION_LOAD_MUTATION=$$m $$([ $$m = 10 ] && echo -DTITLE_OPTIONS_MUTATION=22) $(LDFLAGS) -o test_option_load_m$$m $(OPTION_LOAD) $(SSLLIBS) -lm || exit 1; done

# the same for np_trophy2.c with NP_TROPHY2_MUTATION 1..21
NP_TROPHY2_MS := $(shell seq 1 21)
NP_TROPHY2_MUTANTS := $(addprefix test_np_trophy2_m,$(NP_TROPHY2_MS))
test_np_trophy2: test_np_trophy2.c libs/np_trophy2.c libs/np_trophy2.h libs/json_read.c libs/json_read.h libs/process.h
	$(CC) $(CFLAGS) $(LDFLAGS) -o $@ test_np_trophy2.c libs/np_trophy2.c libs/json_read.c
	for m in $(NP_TROPHY2_MS); do $(CC) $(CFLAGS) -DNP_TROPHY2_MUTATION=$$m $(LDFLAGS) -o test_np_trophy2_m$$m test_np_trophy2.c libs/np_trophy2.c libs/json_read.c || exit 1; done

test_ime: test_ime.c libs/ime.c libs/ime_dialog.c libs/dialog_page.h libs/dialog_share.h libs/process.h
	$(CC) $(CFLAGS) $(LDFLAGS) -pthread -o $@ test_ime.c libs/ime.c libs/ime_dialog.c

# libSceIme's panel on the dialog page, and its controls: the same test against ime.c with
# IME_MUTATION 1..19, each breaking one rule (libs/ime.c, its header); `check` requires every one
# of them to fail
IME_MUTANTS := test_ime_panel_m1 test_ime_panel_m2 test_ime_panel_m3 test_ime_panel_m4 test_ime_panel_m5 test_ime_panel_m6 test_ime_panel_m7 test_ime_panel_m8 test_ime_panel_m9 test_ime_panel_m10 test_ime_panel_m11 test_ime_panel_m12 test_ime_panel_m13 test_ime_panel_m14 test_ime_panel_m15 test_ime_panel_m16 test_ime_panel_m17 test_ime_panel_m18 test_ime_panel_m19
test_ime_panel: test_ime_panel.c libs/ime.c libs/ime_dialog.c libs/dialog_page.h libs/dialog_share.h libs/process.h ../shell/launcher/dialog_host.h ../shell/launcher/osk.h
	$(CC) $(CFLAGS) $(LDFLAGS) -pthread -o $@ test_ime_panel.c libs/ime.c libs/ime_dialog.c
	for m in 1 2 3 4 5 6 7 8 9 10 11 12 13 14 15 16 17 18 19; do $(CC) $(CFLAGS) -DIME_MUTATION=$$m $(LDFLAGS) -pthread -o test_ime_panel_m$$m test_ime_panel.c libs/ime.c libs/ime_dialog.c || exit 1; done

# the library controls: the same test against signin_dialog.c with SIGNIN_MUTATION 1..8, each breaking
# one rule (its header); `check` requires every one of them to fail the check that names it
SIGNIN_MUTANTS := test_signin_dialog_m1 test_signin_dialog_m2 test_signin_dialog_m3 test_signin_dialog_m4 test_signin_dialog_m5 test_signin_dialog_m6 test_signin_dialog_m7 test_signin_dialog_m8
test_signin_dialog: test_signin_dialog.c libs/signin_dialog.c libs/process.h
	$(CC) $(CFLAGS) $(LDFLAGS) -pthread -o $@ test_signin_dialog.c libs/signin_dialog.c
	for m in 1 2 3 4 5 6 7 8; do $(CC) $(CFLAGS) -DSIGNIN_MUTATION=$$m $(LDFLAGS) -pthread -o test_signin_dialog_m$$m test_signin_dialog.c libs/signin_dialog.c || exit 1; done

test_web_browser_dialog: test_web_browser_dialog.c libs/web_browser_dialog.c libs/process.h
	$(CC) $(CFLAGS) $(LDFLAGS) -o $@ test_web_browser_dialog.c libs/web_browser_dialog.c
test_np_auth_authorized_app_dialog: test_np_auth_authorized_app_dialog.c libs/np_auth_authorized_app_dialog.c libs/user_service.c libs/process.h
	$(CC) $(CFLAGS) $(LDFLAGS) -o $@ test_np_auth_authorized_app_dialog.c libs/np_auth_authorized_app_dialog.c libs/user_service.c
# the library controls: the same test against np_commerce.c with NP_COMMERCE_MUTATION 1..8, each
# breaking one answer (libs/np_commerce.c, its header); `check` requires every one of them to fail
NP_COMMERCE_MUTANTS := test_np_commerce_m1 test_np_commerce_m2 test_np_commerce_m3 test_np_commerce_m4 test_np_commerce_m5 test_np_commerce_m6 test_np_commerce_m7 test_np_commerce_m8
test_np_commerce: test_np_commerce.c libs/np_commerce.c libs/np_commerce.h libs/user_service.c libs/process.h
	$(CC) $(CFLAGS) $(LDFLAGS) -o $@ test_np_commerce.c libs/np_commerce.c libs/user_service.c
	for m in 1 2 3 4 5 6 7 8; do $(CC) $(CFLAGS) -DNP_COMMERCE_MUTATION=$$m $(LDFLAGS) -o test_np_commerce_m$$m test_np_commerce.c libs/np_commerce.c libs/user_service.c || exit 1; done
# the library controls: the same test against ime_dialog.c with IME_DIALOG_MUTATION 1..17, each
# breaking one rule (listed in test_ime_dialog.c); `check` requires each to fail that rule's check
IME_DIALOG_MS := 1 2 3 4 5 6 7 8 9 10 11 12 13 14 15 16 17
IME_DIALOG_MUTANTS := $(addprefix test_ime_dialog_m,$(IME_DIALOG_MS))
test_ime_dialog: test_ime_dialog.c libs/ime_dialog.c libs/dialog_page.h libs/dialog_share.h libs/process.h
	$(CC) $(CFLAGS) $(LDFLAGS) -pthread -o $@ test_ime_dialog.c libs/ime_dialog.c
	for m in $(IME_DIALOG_MS); do $(CC) $(CFLAGS) -DIME_DIALOG_MUTATION=$$m $(LDFLAGS) -pthread -o test_ime_dialog_m$$m test_ime_dialog.c libs/ime_dialog.c || exit 1; done
# the library controls: the same test against text_to_speech2.c with TTS2_MUTATION 1..22, each
# breaking one rule (libs/text_to_speech2.c, its header); `check` requires every one of them to fail
TTS2_MUTANTS := test_text_to_speech2_m1 test_text_to_speech2_m2 test_text_to_speech2_m3 test_text_to_speech2_m4 test_text_to_speech2_m5 test_text_to_speech2_m6 test_text_to_speech2_m7 test_text_to_speech2_m8 test_text_to_speech2_m9 test_text_to_speech2_m10 test_text_to_speech2_m11 test_text_to_speech2_m12 test_text_to_speech2_m13 test_text_to_speech2_m14 test_text_to_speech2_m15 test_text_to_speech2_m16 test_text_to_speech2_m17 test_text_to_speech2_m18 test_text_to_speech2_m19 test_text_to_speech2_m20 test_text_to_speech2_m21 test_text_to_speech2_m22
TTS2_ENGINE := libs/tts2_espeak.c libs/system_audio.c
test_text_to_speech2: test_text_to_speech2.c libs/text_to_speech2.c libs/text_to_speech2.h $(TTS2_ENGINE) libs/tts2_espeak.h libs/system_audio.h libs/process.h
	$(CC) $(CFLAGS) $(LDFLAGS) -pthread -o $@ test_text_to_speech2.c libs/text_to_speech2.c $(TTS2_ENGINE) -lm
	for m in 1 2 3 4 5 6 7 8 9 10 11 12 13 14 15 16 17 18 19 20 21 22; do $(CC) $(CFLAGS) -DTTS2_MUTATION=$$m $(LDFLAGS) -pthread -o test_text_to_speech2_m$$m test_text_to_speech2.c libs/text_to_speech2.c $(TTS2_ENGINE) -lm || exit 1; done

# libSceTextToSpeech2 step 2 (sdk/PROPOSAL-text-to-speech.md amendment 1): the system audio source,
# the espeak-ng engine (a fake espeak-ng: the test itself) and the hooks in both audio libraries,
# through the SDK's port on a fake device. The controls: SPEECH_MUTATION 1..17 each break one rule
# (libs/system_audio.c, libs/tts2_espeak.c, libs/audio_out2.c, libs/audio_out.c, their headers);
# `check` requires every one of them to fail
SPEECH_MS := 1 2 3 4 5 6 7 8 9 10 11 12 13 14 15 16 17
SPEECH_MUTANTS := $(foreach m,$(SPEECH_MS),test_tts2_engine_m$(m))
SPEECH_SRC := test_tts2_engine.c libs/text_to_speech2.c $(TTS2_ENGINE) libs/audio_out2.c libs/audio_out.c
test_tts2_engine: $(SPEECH_SRC) libs/text_to_speech2.h libs/tts2_espeak.h libs/system_audio.h libs/audio_trace.h libs/process.h $(SDK)/build/libariel.a
	$(CC) $(CFLAGS) $(LDFLAGS) -pthread -Wl,--wrap=ariel_tts2_speech_done -o $@ $(SPEECH_SRC) $(SDK)/build/libariel.a -lm
	for m in $(SPEECH_MS); do $(CC) $(CFLAGS) -DSPEECH_MUTATION=$$m $(LDFLAGS) -pthread -Wl,--wrap=ariel_tts2_speech_done -o test_tts2_engine_m$$m $(SPEECH_SRC) $(SDK)/build/libariel.a -lm || exit 1; done
# the library controls: the same test against msg_dialog.c with MSG_DIALOG_MUTATION over
# MSG_DIALOG_MS, each breaking one rule (libs/msg_dialog.c, its header); `check` requires every one
# of them to fail
MSG_DIALOG_MS := $(shell seq 1 54)
MSG_DIALOG_MUTANTS := $(addprefix test_msg_dialog_m,$(MSG_DIALOG_MS))
test_msg_dialog: test_msg_dialog.c libs/msg_dialog.c libs/ime_dialog.c libs/dialog_page.h libs/dialog_share.h libs/process.h ../shell/launcher/dialog_host.h ../shell/launcher/osk.h
	$(CC) $(CFLAGS) $(LDFLAGS) -pthread -o $@ test_msg_dialog.c libs/msg_dialog.c libs/ime_dialog.c
	for m in $(MSG_DIALOG_MS); do $(CC) $(CFLAGS) -DMSG_DIALOG_MUTATION=$$m $(LDFLAGS) -pthread -o test_msg_dialog_m$$m test_msg_dialog.c libs/msg_dialog.c libs/ime_dialog.c || exit 1; done
# the same for error_dialog.c with ERROR_DIALOG_MUTATION 1..19
ERROR_DIALOG_MS := $(shell seq 1 19)
ERROR_DIALOG_MUTANTS := $(addprefix test_error_dialog_m,$(ERROR_DIALOG_MS))
test_error_dialog: test_error_dialog.c libs/error_dialog.c libs/ime_dialog.c libs/dialog_page.h libs/dialog_share.h libs/process.h ../shell/launcher/dialog_host.h ../shell/launcher/osk.h
	$(CC) $(CFLAGS) $(LDFLAGS) -pthread -o $@ test_error_dialog.c libs/error_dialog.c libs/ime_dialog.c
	for m in $(ERROR_DIALOG_MS); do $(CC) $(CFLAGS) -DERROR_DIALOG_MUTATION=$$m $(LDFLAGS) -pthread -o test_error_dialog_m$$m test_error_dialog.c libs/error_dialog.c libs/ime_dialog.c || exit 1; done
# the same for savedata_dialog.c with SAVEDATA_DIALOG_MUTATION 1..100 (47..73: mode 3, amendment 4; 74..100 and 22, 33, 72 re-scoped: amendment 5)
SAVEDATA_DIALOG_MS := $(shell seq 1 100)
SAVEDATA_DIALOG_MUTANTS := $(addprefix test_savedata_dialog_m,$(SAVEDATA_DIALOG_MS))
test_savedata_dialog: test_savedata_dialog.c libs/savedata_dialog.c libs/ime_dialog.c libs/dialog_page.h libs/dialog_share.h libs/process.h libs/savedata_param.h ../shell/launcher/dialog_host.h ../shell/launcher/osk.h ../shell/launcher/save_list.h
	$(CC) $(CFLAGS) $(LDFLAGS) -pthread -o $@ test_savedata_dialog.c libs/savedata_dialog.c libs/ime_dialog.c
	for m in $(SAVEDATA_DIALOG_MS); do $(CC) $(CFLAGS) -DSAVEDATA_DIALOG_MUTATION=$$m $(LDFLAGS) -pthread -o test_savedata_dialog_m$$m test_savedata_dialog.c libs/savedata_dialog.c libs/ime_dialog.c || exit 1; done
# the library controls: the same test against np_auth.c with NP_AUTH_MUTATION 1..7, each breaking
# one answer (libs/np_auth.c, its header); `check` requires every one of them to fail
NP_AUTH_MUTANTS := test_np_auth_m1 test_np_auth_m2 test_np_auth_m3 test_np_auth_m4 test_np_auth_m5 test_np_auth_m6 test_np_auth_m7
test_np_auth: test_np_auth.c libs/np_auth.c libs/process.h
	$(CC) $(CFLAGS) $(LDFLAGS) -pthread -o $@ test_np_auth.c libs/np_auth.c
	for m in 1 2 3 4 5 6 7; do $(CC) $(CFLAGS) -DNP_AUTH_MUTATION=$$m $(LDFLAGS) -pthread -o test_np_auth_m$$m test_np_auth.c libs/np_auth.c || exit 1; done

test_tz: test_tz.c libs/kernel_tz.c libs/kernel_process.c libs/process.h
	$(CC) $(CFLAGS) $(LDFLAGS) -o $@ test_tz.c libs/kernel_tz.c libs/kernel_process.c

KBATCH2 := libs/kernel_time.c libs/kernel_signal.c libs/sync_on_address.c libs/kernel_equeue.c libs/kernel_module.c libs/kernel_process.c
test_kbatch2: test_kbatch2.c test_no_cancel.h $(KBATCH2) libs/process.h
	$(CC) $(CFLAGS) $(LDFLAGS) -o $@ test_kbatch2.c $(KBATCH2)
KBATCH3 := libs/kernel_sysinfo.c libs/kernel_signal.c libs/kernel_context.c libs/sync_on_address.c libs/kernel_time.c libs/pthread_sync.c libs/kernel_module.c libs/kernel_process.c libs/coredump.c libs/razor_cpu.c libs/ulobjmgr.c
# the barriers' control: BARRIER_MUTATION 1 (every released thread answers serial), run as
# test_kbatch3_m1; `check` requires its "one serial thread per generation" checks to fail
test_kbatch3: test_kbatch3.c test_no_cancel.h $(KBATCH3) libs/process.h libs/build_stamp.h
	$(CC) $(CFLAGS) $(LDFLAGS) -o $@ test_kbatch3.c $(KBATCH3)
	for m in 1 2 3 4; do $(CC) $(CFLAGS) -DMAKECONTEXT_MUTATION=$$m $(LDFLAGS) -o test_kbatch3_c$$m test_kbatch3.c $(KBATCH3) || exit 1; done
	$(CC) $(CFLAGS) -DBARRIER_MUTATION=1 $(LDFLAGS) -o test_kbatch3_m1 test_kbatch3.c $(KBATCH3)
# libSceFiber (research/clean-room/title-i-fiber.md) and its controls: FIBER_MUTATION 1 to 4 (the list
# in fiber.c), each run on the group that must see it; with pthread_thread.c for the stops and
# scePthreadExit inside a fiber
FIBER_MUTANTS := test_fiber_m1 test_fiber_m2 test_fiber_m3 test_fiber_m4
FIBER_SRC := test_fiber.c libs/fiber.c libs/pthread_thread.c libs/pthread_sync.c libs/kernel_signal.c libs/kernel_time.c
test_fiber: $(FIBER_SRC) libs/process.h
	$(CC) $(CFLAGS) $(LDFLAGS) -o $@ $(FIBER_SRC)
	for m in 1 2 3 4; do $(CC) $(CFLAGS) -DFIBER_MUTATION=$$m $(LDFLAGS) -o test_fiber_m$$m $(FIBER_SRC) || exit 1; done
LIBCI := libs/libc_internal.c libs/kernel_sanitizer.c libs/kernel_file.c libs/kernel_socket.c libs/app_content.c libs/kernel_apr.c libs/ampr.c libs/kernel_aio.c libs/kernel_equeue.c
test_libc_internal: test_libc_internal.c $(LIBCI) libs/apr_cmd.h libs/process.h libs/title_id_rule.h
	$(CC) $(CFLAGS) $(LDFLAGS) -o $@ test_libc_internal.c $(LIBCI)
	for m in 1 2 3 4; do $(CC) $(CFLAGS) -DLIBCI_MUTATION=$$m $(LDFLAGS) -o test_libc_internal_m$$m test_libc_internal.c $(LIBCI) || exit 1; done
# the two libc instances' heaps (research/libkernel-spec/libc-heap-params.md): a stand-in libc.prx, its
# symbols given their "<NID>#<library>#<module>" names, loaded twice by loader/module.c; m1 the title's
# process parameters given to both, as before, m2 the title's heap settings kept
LIBCHEAP_SRC := test_libc_heap.c loader/module.c loader/image.c libs/kernel_rtld.c
test_libc_heap_mod.so: test_libc_heap_mod.c
	$(CC) -O2 -std=gnu11 -Wall -Wextra -fPIC -ffreestanding -fno-stack-protector -c -o test_libc_heap_mod.o test_libc_heap_mod.c
	objcopy --redefine-sym 'sceKernelGetProcParam=959qrazPIrg#B#B' \
		--redefine-sym 'sceKernelMapNamedFlexibleMemory=mL8NDH86iQI#B#B' \
		--redefine-sym 'mod_malloc=gQX+4GDQjpM#A#A' --redefine-sym 'mod_free=tIhsqj0qsFE#A#A' test_libc_heap_mod.o
	$(CC) -shared -nostdlib -Wl,-init,mod_init,-soname,libc,--auxiliary,libkernel,--hash-style=sysv,-z,max-page-size=0x4000 \
		-o $@ test_libc_heap_mod.o
	rm -f test_libc_heap_mod.o
test_libc_heap: $(LIBCHEAP_SRC) loader/module.h loader/image.h libs/process.h test_libc_heap_mod.so
	$(CC) $(CFLAGS) $(LDFLAGS) -o $@ $(LIBCHEAP_SRC)
	for m in 1 2; do $(CC) $(CFLAGS) -DRTLD_MUTATION=$$m $(LDFLAGS) -o test_libc_heap_m$$m $(LIBCHEAP_SRC) || exit 1; done
test_libc_core: test_libc_core.c libs/libc_core.c libs/process.h
	$(CC) $(CFLAGS) $(LDFLAGS) -o $@ test_libc_core.c libs/libc_core.c -lm
test_stdio: test_stdio.c libs/libc_stdio.c libs/libc_core.c libs/process.h
	$(CC) $(CFLAGS) $(LDFLAGS) -o $@ test_stdio.c libs/libc_stdio.c libs/libc_core.c -lm
# the library controls: the same test against ngs2.c with NGS2_MUTATION 1..15, each breaking one rule
# (libs/ngs2.c, its header); `check` requires each to fail in the check that names its rule
NGS2_MS := 1 2 3 4 5 6 7 8 9 10 11 12 13 14 15
NGS2_MUTANTS := $(NGS2_MS:%=test_ngs2_m%)
test_ngs2: test_ngs2.c libs/ngs2.c libs/audio_trace.h libs/process.h
	$(CC) $(CFLAGS) $(LDFLAGS) -o $@ test_ngs2.c libs/ngs2.c -lm
	for m in $(NGS2_MS); do $(CC) $(CFLAGS) -DNGS2_MUTATION=$$m $(LDFLAGS) -o test_ngs2_m$$m test_ngs2.c libs/ngs2.c -lm || exit 1; done

test_fps: test_fps.c libs/fps_overlay.c libs/fps_overlay.h
	$(CC) $(CFLAGS) $(LDFLAGS) -o $@ test_fps.c libs/fps_overlay.c
	@# FPS_MUTATION 1: the 8 without its middle bar; 2: the upper verticals swapped (libs/fps_overlay.c)
	for m in 1 2; do $(CC) $(CFLAGS) -DFPS_MUTATION=$$m $(LDFLAGS) -o test_fps_m$$m test_fps.c libs/fps_overlay.c || exit 1; done

# the test clip: 1 s of solid red H.264 with a 440 Hz AAC sine, made here (no title data)
avplayer_clip.mp4:
	ffmpeg -hide_banner -loglevel error -f lavfi -i color=c=red:size=320x180:rate=30 -f lavfi \
		-i sine=frequency=440:sample_rate=48000 -t 1 -pix_fmt yuv420p -c:v libopenh264 -c:a aac -y $@

# the second clip: the same picture with two audio streams (440 Hz English, 880 Hz French), for
# ChangeStream and Init's default language
avplayer_clip2.mp4:
	ffmpeg -hide_banner -loglevel error -f lavfi -i color=c=red:size=320x180:rate=30 -f lavfi \
		-i sine=frequency=440:sample_rate=48000 -f lavfi -i sine=frequency=880:sample_rate=48000 \
		-t 1 -map 0:v -map 1:a -map 2:a -metadata:s:a:0 language=eng -metadata:s:a:1 language=fra -pix_fmt yuv420p -c:v libopenh264 -c:a aac -y $@

# the library controls of AddSource's type: AVPLAYER_SOURCE_MUTATION 1 (the extension compared
# case-sensitively) and 2 (a URI's query kept), run on `test_avplayer . addsource`; the controls of
# GetStreamInfo / DisableStream: AVPLAYER_STREAM_MUTATION 1 (shadPS4's 40-byte record, test_avplayer_m3) and
# 2 (DisableStream OK with nothing disabled, test_avplayer_m4), run on `test_avplayer . streaminfo`;
# the controls of playback: AVPLAYER_PLAY_MUTATION 1 (a looping pass's length counted from where it
# began, test_avplayer_m5), 2 (the start position kept for every Start, m6) and 3 (only the last
# frame handed out kept, m7), run on `test_avplayer . play`; Init's AVPLAYER_INIT_MUTATION 1
# (the language read past the block, m8) and SetTrickSpeed's AVPLAYER_SPEED_MUTATION 1 (every speed OK,
# m9), run on `test_avplayer . init`; `check` requires all nine to fail
AVPLAYER_MUTANTS := test_avplayer_m1 test_avplayer_m2 test_avplayer_m3 test_avplayer_m4 test_avplayer_m5 \
	test_avplayer_m6 test_avplayer_m7 test_avplayer_m8 test_avplayer_m9
AVPLAYER_LIBS = $(shell pkg-config --libs libavformat libavcodec libswscale libswresample libavutil) -lpthread
test_avplayer: test_avplayer.c libs/avplayer.c libs/process.h avplayer_clip.mp4 avplayer_clip2.mp4
	$(CC) $(CFLAGS) $(LDFLAGS) -o $@ test_avplayer.c libs/avplayer.c $(AVPLAYER_LIBS)

# each control a target of its own (a test_avplayer left from an earlier build no longer skips them)
AVPLAYER_MUT_1 := -DAVPLAYER_SOURCE_MUTATION=1
AVPLAYER_MUT_2 := -DAVPLAYER_SOURCE_MUTATION=2
AVPLAYER_MUT_3 := -DAVPLAYER_STREAM_MUTATION=1
AVPLAYER_MUT_4 := -DAVPLAYER_STREAM_MUTATION=2
AVPLAYER_MUT_5 := -DAVPLAYER_PLAY_MUTATION=1
AVPLAYER_MUT_6 := -DAVPLAYER_PLAY_MUTATION=2
AVPLAYER_MUT_7 := -DAVPLAYER_PLAY_MUTATION=3
AVPLAYER_MUT_8 := -DAVPLAYER_INIT_MUTATION=1
AVPLAYER_MUT_9 := -DAVPLAYER_SPEED_MUTATION=1
$(AVPLAYER_MUTANTS): test_avplayer_m%: test_avplayer.c libs/avplayer.c libs/process.h
	$(CC) $(CFLAGS) $(AVPLAYER_MUT_$*) $(LDFLAGS) -o $@ test_avplayer.c libs/avplayer.c $(AVPLAYER_LIBS)

# AGC_WB_MUTATION=2 (sdk/PROPOSAL-compute-queue/amendment-4.md): the GL2 write-back handed to the held
# queue's own context (amendment 3's path) instead of the system's own VM; a target of its own, a
# prerequisite of check (as the avplayer controls: one built inside test_agc_submit's recipe is
# skipped when an earlier test_agc_submit is up to date)
AGC_SUBMIT_SRC := test_agc_submit.c libs/agc_submit.c libs/agc_flat_slot.c libs/agc_dump.c libs/agc_cb.c libs/agc_regdefs.c libs/sys_blobs.c
test_agc_submit_m8: $(AGC_SUBMIT_SRC) cq_probe_cb.h libs/agc_defaults.h libs/agc_private.h libs/process.h $(SDK)/build/libariel.a
	$(CC) $(CFLAGS) -DAGC_WB_MUTATION=2 $(LDFLAGS) -o $@ $(AGC_SUBMIT_SRC) $(LDLIBS)
# the initial context with its last register left out (sdk/src/draw.c INITIAL_CTX_MUTATION), linked
# before the library's draw.o
test_agc_submit_m46: $(SDK)/src/draw.c $(SDK)/src/initial_ctx.h $(AGC_SUBMIT_SRC) agc_regdefs_tsv.h cq_probe_cb.h libs/agc_defaults.h libs/agc_private.h libs/process.h $(SDK)/build/libariel.a
	$(CC) $(CFLAGS) -DINITIAL_CTX_MUTATION=1 $(LDFLAGS) -o $@ $(AGC_SUBMIT_SRC) $(SDK)/src/draw.c $(LDLIBS)
# AGC_STOP_MUTATION 1-7 (research/teardown-freeze.md, fixes A and B): m9 no settle at a stop, m10 a
# worker's stop waits for its own queue too, m11 the worker's own last fence not waited for, m12 the
# process not marked ending (gates left closed), m13 the exit does not wait for the kernel to time a
# hung job out (fix B), m14 a submission in flight not waited for, m15 the wait entered with nothing
# open (the fast path skipped), m16 the bound never re-armed after a reset
# AGC_TESS_MUTATION=1: a walked buffer's second tessellated draw dropped from its list unsaid (the
# report of a buffer that does not finish, print_tess); AGC_TESS_MUTATION=2: the fence-wait-failed
# stops without the list; AGC_TESS_MUTATION=3: the worker never gives a job's list back;
# AGC_TESS_MUTATION=4: the full table's line without the draws' count; ARIEL_GPU_ALLOC_LOG_MUTATION=1: the size left
# out of the "[gpu-alloc]" line (libs/gpu_alloc_log.h)
test_agc_submit_m18: $(AGC_SUBMIT_SRC) cq_probe_cb.h libs/gpu_alloc_log.h libs/agc_defaults.h libs/agc_private.h libs/process.h $(SDK)/build/libariel.a
	$(CC) $(CFLAGS) -DAGC_TESS_MUTATION=1 $(LDFLAGS) -o $@ $(AGC_SUBMIT_SRC) $(LDLIBS)
test_agc_submit_m20: $(AGC_SUBMIT_SRC) cq_probe_cb.h libs/gpu_alloc_log.h libs/agc_defaults.h libs/agc_private.h libs/process.h $(SDK)/build/libariel.a
	$(CC) $(CFLAGS) -DAGC_TESS_MUTATION=2 $(LDFLAGS) -o $@ $(AGC_SUBMIT_SRC) $(LDLIBS)
test_agc_submit_m22: $(AGC_SUBMIT_SRC) cq_probe_cb.h libs/gpu_alloc_log.h libs/agc_defaults.h libs/agc_private.h libs/process.h $(SDK)/build/libariel.a
	$(CC) $(CFLAGS) -DAGC_TESS_MUTATION=3 $(LDFLAGS) -o $@ $(AGC_SUBMIT_SRC) $(LDLIBS)
test_agc_submit_m23: $(AGC_SUBMIT_SRC) cq_probe_cb.h libs/gpu_alloc_log.h libs/agc_defaults.h libs/agc_private.h libs/process.h $(SDK)/build/libariel.a
	$(CC) $(CFLAGS) -DAGC_TESS_MUTATION=4 $(LDFLAGS) -o $@ $(AGC_SUBMIT_SRC) $(LDLIBS)
test_agc_submit_m19: $(AGC_SUBMIT_SRC) cq_probe_cb.h libs/gpu_alloc_log.h libs/agc_defaults.h libs/agc_private.h libs/process.h $(SDK)/build/libariel.a
	$(CC) $(CFLAGS) -DARIEL_GPU_ALLOC_LOG_MUTATION=1 $(LDFLAGS) -o $@ $(AGC_SUBMIT_SRC) $(LDLIBS)
# AGC_JUMPS_MUTATION=1 (m28): a stopped graphics buffer's calls (unchained jumps) neither listed nor traced to
# the draws in their targets (print_jumps, print_tess); AGC_TESS_DUMP_MUTATION=1: the first tessellated
# draw's dump reads a V#'s number of records from word 3 (tess_dump); AGC_TESS_DUMP_MUTATION=2: a tessellated
# indirect draw's arguments read at SET_BASE without the packet's offset (tess_indirect). m24 and m25 are title F's
test_agc_submit_m28: $(AGC_SUBMIT_SRC) cq_probe_cb.h libs/gpu_alloc_log.h libs/mem_peek.h libs/agc_defaults.h libs/agc_private.h libs/process.h $(SDK)/build/libariel.a
	$(CC) $(CFLAGS) -DAGC_JUMPS_MUTATION=1 $(LDFLAGS) -o $@ $(AGC_SUBMIT_SRC) $(LDLIBS)
test_agc_submit_m26: $(AGC_SUBMIT_SRC) cq_probe_cb.h libs/gpu_alloc_log.h libs/mem_peek.h libs/agc_defaults.h libs/agc_private.h libs/process.h $(SDK)/build/libariel.a
	$(CC) $(CFLAGS) -DAGC_TESS_DUMP_MUTATION=1 $(LDFLAGS) -o $@ $(AGC_SUBMIT_SRC) $(LDLIBS)
test_agc_submit_m27: $(AGC_SUBMIT_SRC) cq_probe_cb.h libs/gpu_alloc_log.h libs/mem_peek.h libs/agc_defaults.h libs/agc_private.h libs/process.h $(SDK)/build/libariel.a
	$(CC) $(CFLAGS) -DAGC_TESS_DUMP_MUTATION=2 $(LDFLAGS) -o $@ $(AGC_SUBMIT_SRC) $(LDLIBS)
# AGC_FLAT_ORIG_MUTATION=1 (sdk/PROPOSAL-flat-slot.md, the 3A stop's record): the original slot of a
# rewritten read not kept; a target of its own, as m8
test_agc_submit_m21: $(AGC_SUBMIT_SRC) cq_probe_cb.h libs/gpu_alloc_log.h libs/agc_defaults.h libs/agc_private.h libs/process.h $(SDK)/build/libariel.a
	$(CC) $(CFLAGS) -DAGC_FLAT_ORIG_MUTATION=1 $(LDFLAGS) -o $@ $(AGC_SUBMIT_SRC) $(LDLIBS)
# AGC_FLAT_PASS_MUTATION=1 (sdk/PROPOSAL-flat-slot-amendment1.md): FLAT_SHADE alone counts as flat, a
# passthrough input with it; a target of its own, as m21
test_agc_submit_m24: $(AGC_SUBMIT_SRC) cq_probe_cb.h libs/gpu_alloc_log.h libs/agc_defaults.h libs/agc_private.h libs/process.h $(SDK)/build/libariel.a
	$(CC) $(CFLAGS) -DAGC_FLAT_PASS_MUTATION=1 $(LDFLAGS) -o $@ $(AGC_SUBMIT_SRC) $(LDLIBS)
# AGC_FLAT_DEFAULT_MUTATION=1 (sdk/PROPOSAL-flat-slot-amendment1.md, 6A): every default input at a
# rewritten read stops, its constant not looked at; a target of its own, as m21
test_agc_submit_m25: $(AGC_SUBMIT_SRC) cq_probe_cb.h libs/gpu_alloc_log.h libs/agc_defaults.h libs/agc_private.h libs/process.h $(SDK)/build/libariel.a
	$(CC) $(CFLAGS) -DAGC_FLAT_DEFAULT_MUTATION=1 $(LDFLAGS) -o $@ $(AGC_SUBMIT_SRC) $(LDLIBS)
# AGC_FLAT_SCAN_MUTATION (libs/agc_flat_slot.c, the scan's end): m67 (1) the 64 KiB bound back, m68 (2)
# memory with no program not seen, m69 (3) the program of a failed scan not kept
test_agc_submit_m67 test_agc_submit_m68 test_agc_submit_m69: $(AGC_SUBMIT_SRC) cq_probe_cb.h libs/gpu_alloc_log.h libs/mem_peek.h libs/agc_defaults.h libs/agc_private.h libs/process.h $(SDK)/build/libariel.a
	$(CC) $(CFLAGS) -DAGC_FLAT_SCAN_MUTATION=$$(( $(@:test_agc_submit_m%=%) - 66 )) $(LDFLAGS) -o $@ $(AGC_SUBMIT_SRC) $(LDLIBS)
# AGC_STOPDUMP_MUTATION (libs/agc_dump.c, the stop dump): m29 (1) a stopped buffer's jump targets
# not written, m30 (2) the title's memory read directly (no memfd), m31 (3) links followed on the
# folder's path, m33 (5) the time bound not looked at between a file's chunks, m34 (6) a second stop
# not waiting for the dump in progress (AGC_STOPDUMP_MUTATION is the number less 28); targets of
# their own, as m21
STOPDUMP_MUTANTS := test_agc_submit_m29 test_agc_submit_m30 test_agc_submit_m31 test_agc_submit_m33 test_agc_submit_m34
$(STOPDUMP_MUTANTS): test_agc_submit_m%: $(AGC_SUBMIT_SRC) cq_probe_cb.h libs/gpu_alloc_log.h libs/agc_defaults.h libs/agc_private.h libs/process.h libs/mem_peek.h $(SDK)/build/libariel.a
	$(CC) $(CFLAGS) -DAGC_STOPDUMP_MUTATION=$$(($* - 28)) $(LDFLAGS) -o $@ $(AGC_SUBMIT_SRC) $(LDLIBS)
# AGC_STOPDUMP_MUTATION 7 (m38): the stopped window not written first (the order before
# 2026-12-16); 8 (m39): a program marked written before its file is (a skipped one said "again");
# numbered after m37, targets of their own
test_agc_submit_m38: $(AGC_SUBMIT_SRC) cq_probe_cb.h libs/gpu_alloc_log.h libs/agc_defaults.h libs/agc_private.h libs/process.h libs/mem_peek.h $(SDK)/build/libariel.a
	$(CC) $(CFLAGS) -DAGC_STOPDUMP_MUTATION=7 $(LDFLAGS) -o $@ $(AGC_SUBMIT_SRC) $(LDLIBS)
test_agc_submit_m39: $(AGC_SUBMIT_SRC) cq_probe_cb.h libs/gpu_alloc_log.h libs/agc_defaults.h libs/agc_private.h libs/process.h libs/mem_peek.h $(SDK)/build/libariel.a
	$(CC) $(CFLAGS) -DAGC_STOPDUMP_MUTATION=8 $(LDFLAGS) -o $@ $(AGC_SUBMIT_SRC) $(LDLIBS)
# AGC_STOPDUMP_MUTATION 9 (m42): no narrowed window pass (the window from S only, 2026-12-18)
test_agc_submit_m42: $(AGC_SUBMIT_SRC) cq_probe_cb.h libs/gpu_alloc_log.h libs/agc_defaults.h libs/agc_private.h libs/process.h libs/mem_peek.h $(SDK)/build/libariel.a
	$(CC) $(CFLAGS) -DAGC_STOPDUMP_MUTATION=9 $(LDFLAGS) -o $@ $(AGC_SUBMIT_SRC) $(LDLIBS)
# AGC_STOPDUMP_MUTATION 10 (m44): the window's files fsynced one by one (no single syncfs, 2026-12-18)
test_agc_submit_m44: $(AGC_SUBMIT_SRC) cq_probe_cb.h libs/gpu_alloc_log.h libs/agc_defaults.h libs/agc_private.h libs/process.h libs/mem_peek.h $(SDK)/build/libariel.a
	$(CC) $(CFLAGS) -DAGC_STOPDUMP_MUTATION=10 $(LDFLAGS) -o $@ $(AGC_SUBMIT_SRC) $(LDLIBS)
# AGC_WAITOP_MUTATION 1 (m45): a wait with operation bits not 0 does not stop (2026-12-22)
test_agc_submit_m45: $(AGC_SUBMIT_SRC) cq_probe_cb.h libs/gpu_alloc_log.h libs/agc_defaults.h libs/agc_private.h libs/process.h libs/mem_peek.h $(SDK)/build/libariel.a
	$(CC) $(CFLAGS) -DAGC_WAITOP_MUTATION=1 $(LDFLAGS) -o $@ $(AGC_SUBMIT_SRC) $(LDLIBS)
# AGC_SETBASE_MUTATION 1 (m43): one SET_BASE indirect base for both shader types (2026-12-18)
test_agc_submit_m43: $(AGC_SUBMIT_SRC) cq_probe_cb.h libs/gpu_alloc_log.h libs/agc_defaults.h libs/agc_private.h libs/process.h libs/mem_peek.h $(SDK)/build/libariel.a
	$(CC) $(CFLAGS) -DAGC_SETBASE_MUTATION=1 $(LDFLAGS) -o $@ $(AGC_SUBMIT_SRC) $(LDLIBS)
# AGC_SLOT_MUTATION=1 (m40): the system's slots numbered by the buffer's cut again (not per part);
# AGC_SLOT_MUTATION=2 (m41): every part's marks write the buffer's serial (not one value per part)
test_agc_submit_m40: $(AGC_SUBMIT_SRC) cq_probe_cb.h libs/gpu_alloc_log.h libs/agc_defaults.h libs/agc_private.h libs/process.h libs/mem_peek.h $(SDK)/build/libariel.a
	$(CC) $(CFLAGS) -DAGC_SLOT_MUTATION=1 $(LDFLAGS) -o $@ $(AGC_SUBMIT_SRC) $(LDLIBS)
test_agc_submit_m41: $(AGC_SUBMIT_SRC) cq_probe_cb.h libs/gpu_alloc_log.h libs/agc_defaults.h libs/agc_private.h libs/process.h libs/mem_peek.h $(SDK)/build/libariel.a
	$(CC) $(CFLAGS) -DAGC_SLOT_MUTATION=2 $(LDFLAGS) -o $@ $(AGC_SUBMIT_SRC) $(LDLIBS)
# AGC_CUTS_MUTATION=1 (m50): a full compute job's buffer goes on without its registers' IB; 2 (m51): the
# runs of a graphics job past the kernel's IB limit chained, not called; 3 (m52): the registers of a further
# job from the title's memory after the earlier one; 4 (m53): from that memory at the hand-over; 5 (m54):
# no stop for a packet not shown to work in a called IB; 6 (m55): a stop's report reads the buffers'
# tables without the queues' lock; 7 (m56): no new compute run after an EVENT_WRITE or ACQUIRE_MEM; 8 (m57):
# four opcodes refused in a called IB, any other taken; 9 (m58): a nested COND_EXEC ends the outer range;
# 10 (m59): an EVENT_WRITE or a wait let into a called IB whatever its words
AGC_CUTS_MUTANTS := test_agc_submit_m50 test_agc_submit_m51 test_agc_submit_m52 test_agc_submit_m53 test_agc_submit_m54 test_agc_submit_m55 test_agc_submit_m56 test_agc_submit_m57 test_agc_submit_m58 test_agc_submit_m59
$(AGC_CUTS_MUTANTS): test_agc_submit_m%: $(AGC_SUBMIT_SRC) cq_probe_cb.h libs/gpu_alloc_log.h libs/agc_defaults.h libs/agc_private.h libs/process.h libs/mem_peek.h $(SDK)/build/libariel.a
	$(CC) $(CFLAGS) -DAGC_CUTS_MUTATION=$$(($* - 49)) $(LDFLAGS) -o $@ $(AGC_SUBMIT_SRC) $(LDLIBS)
# AGC_NOW_MUTATION=1 (m32): now_of's callers' buffers back at 32 bytes, which cut the 62-byte "not
# readable: EIO, ..." text of a report line; gcc's -Wformat-truncation sees that cut, so this target
# alone builds without that warning (the cut is the defect it carries); a target of its own, as m21
test_agc_submit_m32: $(AGC_SUBMIT_SRC) cq_probe_cb.h libs/gpu_alloc_log.h libs/agc_defaults.h libs/agc_private.h libs/process.h libs/mem_peek.h $(SDK)/build/libariel.a
	$(CC) $(CFLAGS) -Wno-format-truncation -DAGC_NOW_MUTATION=1 $(LDFLAGS) -o $@ $(AGC_SUBMIT_SRC) $(LDLIBS)
# AGC_NOP_DRAWS_MUTATION=1 (m36): ARIEL_AGC_NOP_DRAWS counts the draws in its range and leaves their
# headers as they are; a target of its own, as m21
test_agc_submit_m36: $(AGC_SUBMIT_SRC) cq_probe_cb.h libs/gpu_alloc_log.h libs/agc_defaults.h libs/agc_private.h libs/process.h libs/mem_peek.h $(SDK)/build/libariel.a
	$(CC) $(CFLAGS) -DAGC_NOP_DRAWS_MUTATION=1 $(LDFLAGS) -o $@ $(AGC_SUBMIT_SRC) $(LDLIBS)
# AGC_NOP_WORK_MUTATION (libs/agc_submit.c): 1 (m47) ARIEL_AGC_NOP_WORK leaves the dispatches, 2 (m48) the jump targets,
# 3 (m49) compares no part with what the walk accepted
AGC_NOP_WORK_MUTANTS := test_agc_submit_m47 test_agc_submit_m48 test_agc_submit_m49
$(AGC_NOP_WORK_MUTANTS): test_agc_submit_m%: $(AGC_SUBMIT_SRC) cq_probe_cb.h libs/gpu_alloc_log.h libs/agc_defaults.h libs/agc_private.h libs/process.h libs/mem_peek.h $(SDK)/build/libariel.a
	$(CC) $(CFLAGS) -DAGC_NOP_WORK_MUTATION=$$(($* - 46)) $(LDFLAGS) -o $@ $(AGC_SUBMIT_SRC) $(LDLIBS)
# AGC_REZ_MUTATION=1 (m37): a title's Z_ORDER RE_Z is counted and left as it is
test_agc_submit_m37: $(AGC_SUBMIT_SRC) cq_probe_cb.h libs/gpu_alloc_log.h libs/agc_defaults.h libs/agc_private.h libs/process.h libs/mem_peek.h $(SDK)/build/libariel.a
	$(CC) $(CFLAGS) -DAGC_REZ_MUTATION=1 $(LDFLAGS) -o $@ $(AGC_SUBMIT_SRC) $(LDLIBS)
AGC_STOP_MUTANTS := test_agc_submit_m9 test_agc_submit_m10 test_agc_submit_m11 test_agc_submit_m12 test_agc_submit_m13 test_agc_submit_m14 test_agc_submit_m15 test_agc_submit_m16
$(AGC_STOP_MUTANTS): test_agc_submit_m%: $(AGC_SUBMIT_SRC) cq_probe_cb.h libs/agc_defaults.h libs/agc_private.h libs/process.h $(SDK)/build/libariel.a
	$(CC) $(CFLAGS) -DAGC_STOP_MUTATION=$$(($* - 8)) $(LDFLAGS) -o $@ $(AGC_SUBMIT_SRC) $(LDLIBS)
# AGC_HELD_MUTATION (libs/agc_submit.c settle_held, hold_poll): 1 (m60) no early end of a settle, 2 (m61) the jobs in
# flight ignored, 3 (m62) ends on the first look, 4 (m63) a part still running taken as finished, 5 (m64) a write-back being
# handed over not waited for, 6 (m65) one on the queue's own context with no job before it missed, 7 (m66) two write-backs, not 3
AGC_HELD_MUTANTS := test_agc_submit_m60 test_agc_submit_m61 test_agc_submit_m62 test_agc_submit_m63 test_agc_submit_m64 test_agc_submit_m65 test_agc_submit_m66
$(AGC_HELD_MUTANTS): test_agc_submit_m%: $(AGC_SUBMIT_SRC) cq_probe_cb.h libs/agc_defaults.h libs/agc_private.h libs/process.h $(SDK)/build/libariel.a
	$(CC) $(CFLAGS) -DAGC_HELD_MUTATION=$$(($* - 59)) $(LDFLAGS) -o $@ $(AGC_SUBMIT_SRC) $(LDLIBS)

test_nid: test_nid.c libs/nid.c libs/process.h
	$(CC) $(CFLAGS) $(LDFLAGS) -o $@ test_nid.c libs/nid.c

test_call_time: test_call_time.c libs/call_time.c libs/process.h
	$(CC) $(CFLAGS) $(LDFLAGS) -o $@ test_call_time.c libs/call_time.c -lpthread
	$(CC) $(CFLAGS) -DARIEL_CALL_TIME_MUTATION=1 $(LDFLAGS) -o test_call_time_m1 test_call_time.c libs/call_time.c -lpthread

KMEM_MUTANTS := test_kmem_m1 test_kmem_m2 test_kmem_m3 test_kmem_m4 test_kmem_m5 test_kmem_m6 test_kmem_m7 test_kmem_m8 test_kmem_m9 test_kmem_m10 test_kmem_m11 test_kmem_m12 test_kmem_m13 test_kmem_m14 test_kmem_m15 test_kmem_m16 test_kmem_m17 test_kmem_m18 test_kmem_m19 test_kmem_m20 test_kmem_m21 test_kmem_m22 test_kmem_m23 test_kmem_m24 test_kmem_m25 test_kmem_m26 test_kmem_m27 test_kmem_m28 test_kmem_m29 test_kmem_m30 test_kmem_m31 test_kmem_m32 test_kmem_m33 test_kmem_m34
test_kmem: test_kmem.c libs/kernel_direct.c libs/kernel_memory.c libs/process.h libs/va_fit.h libs/agc_private.h libs/kd_blocks.h libs/kd_maps.h libs/kd_rbtree.h
	$(CC) $(CFLAGS) -DKMEM_TEST_HOOKS $(LDFLAGS) -o $@ test_kmem.c libs/kernel_direct.c libs/kernel_memory.c -lpthread
	for m in 1 2; do $(CC) $(CFLAGS) -DKMEM_TEST_HOOKS -DKMR_MUTATION=$$((m + 3)) $(LDFLAGS) -o test_kmem_m$$m test_kmem.c libs/kernel_direct.c libs/kernel_memory.c -lpthread || exit 1; done
	for m in 1 2; do $(CC) $(CFLAGS) -DKMEM_TEST_HOOKS -DKMEM_QUARANTINE_MUTATION=$$m $(LDFLAGS) -o test_kmem_m$$((m + 2)) test_kmem.c libs/kernel_direct.c libs/kernel_memory.c -lpthread || exit 1; done
	for m in 1 2 3; do $(CC) $(CFLAGS) -DKMEM_TEST_HOOKS -DKMEM_ZERO_MUTATION=$$m $(LDFLAGS) -o test_kmem_m$$((m + 4)) test_kmem.c libs/kernel_direct.c libs/kernel_memory.c -lpthread || exit 1; done
	for m in 1 2; do $(CC) $(CFLAGS) -DKMEM_TEST_HOOKS -DKMEM_LOG_MUTATION=$$m $(LDFLAGS) -o test_kmem_m$$((m + 7)) test_kmem.c libs/kernel_direct.c libs/kernel_memory.c -lpthread || exit 1; done
	$(CC) $(CFLAGS) -DKMEM_TEST_HOOKS -DKMEM_OVERLAY_MUTATION=1 $(LDFLAGS) -o test_kmem_m10 test_kmem.c libs/kernel_direct.c libs/kernel_memory.c -lpthread
	$(CC) $(CFLAGS) -DKMEM_TEST_HOOKS -DKMEM_PRINT_MUTATION=1 $(LDFLAGS) -o test_kmem_m11 test_kmem.c libs/kernel_direct.c libs/kernel_memory.c -lpthread
	$(CC) $(CFLAGS) -DKMEM_TEST_HOOKS -DKMEM_PRINT_MUTATION=2 $(LDFLAGS) -o test_kmem_m12 test_kmem.c libs/kernel_direct.c libs/kernel_memory.c -lpthread
	for m in 1 2; do $(CC) $(CFLAGS) -DKMEM_TEST_HOOKS -DKMEM_FLUSH_MUTATION=$$m $(LDFLAGS) -o test_kmem_m$$((m + 12)) test_kmem.c libs/kernel_direct.c libs/kernel_memory.c -lpthread || exit 1; done
	for m in 1 2; do $(CC) $(CFLAGS) -DKMEM_TEST_HOOKS -DKMEM_DEFER_MUTATION=$$m $(LDFLAGS) -o test_kmem_m$$((m + 14)) test_kmem.c libs/kernel_direct.c libs/kernel_memory.c -lpthread || exit 1; done
	$(CC) $(CFLAGS) -DKMEM_TEST_HOOKS -DKDB_MUTATION=5 $(LDFLAGS) -o test_kmem_m17 test_kmem.c libs/kernel_direct.c libs/kernel_memory.c -lpthread
	$(CC) $(CFLAGS) -DKMEM_TEST_HOOKS -DKMEM_OVERLAP_MUTATION=1 $(LDFLAGS) -o test_kmem_m18 test_kmem.c libs/kernel_direct.c libs/kernel_memory.c -lpthread
	$(CC) $(CFLAGS) -DKMEM_TEST_HOOKS -DKMEM_NAME_MUTATION=1 $(LDFLAGS) -o test_kmem_m19 test_kmem.c libs/kernel_direct.c libs/kernel_memory.c -lpthread
	$(CC) $(CFLAGS) -DKMEM_TEST_HOOKS -DKMEM_RESV_MUTATION=1 $(LDFLAGS) -o test_kmem_m20 test_kmem.c libs/kernel_direct.c libs/kernel_memory.c -lpthread
	$(CC) $(CFLAGS) -DKMEM_TEST_HOOKS -DKMEM_CUT_MUTATION=1 $(LDFLAGS) -o test_kmem_m21 test_kmem.c libs/kernel_direct.c libs/kernel_memory.c -lpthread
	$(CC) $(CFLAGS) -DKMEM_TEST_HOOKS -DKMEM_EXCL_MUTATION=1 $(LDFLAGS) -o test_kmem_m22 test_kmem.c libs/kernel_direct.c libs/kernel_memory.c -lpthread
	$(CC) $(CFLAGS) -DKMEM_TEST_HOOKS -DKMEM_LOG_MUTATION=3 $(LDFLAGS) -o test_kmem_m23 test_kmem.c libs/kernel_direct.c libs/kernel_memory.c -lpthread
	$(CC) $(CFLAGS) -DKMEM_TEST_HOOKS -DKMEM_LOG_MUTATION=4 $(LDFLAGS) -o test_kmem_m24 test_kmem.c libs/kernel_direct.c libs/kernel_memory.c -lpthread
	$(CC) $(CFLAGS) -DKMEM_TEST_HOOKS -DKMEM_TBL_MUTATION=1 $(LDFLAGS) -o test_kmem_m25 test_kmem.c libs/kernel_direct.c libs/kernel_memory.c -lpthread
	$(CC) $(CFLAGS) -DKMEM_TEST_HOOKS -DKMEM_TBL_MUTATION=2 $(LDFLAGS) -o test_kmem_m26 test_kmem.c libs/kernel_direct.c libs/kernel_memory.c -lpthread
	$(CC) $(CFLAGS) -DKMEM_TEST_HOOKS -DKMEM_END_MUTATION=1 $(LDFLAGS) -o test_kmem_m27 test_kmem.c libs/kernel_direct.c libs/kernel_memory.c -lpthread
	$(CC) $(CFLAGS) -DKMEM_TEST_HOOKS -DKMEM_CLEAR_MUTATION=1 $(LDFLAGS) -o test_kmem_m28 test_kmem.c libs/kernel_direct.c libs/kernel_memory.c -lpthread
	$(CC) $(CFLAGS) -DKMEM_TEST_HOOKS -DKMEM_CLEAR_MUTATION=2 $(LDFLAGS) -o test_kmem_m29 test_kmem.c libs/kernel_direct.c libs/kernel_memory.c -lpthread
	$(CC) $(CFLAGS) -DKMEM_TEST_HOOKS -DKMEM_WAIT_MUTATION=1 $(LDFLAGS) -o test_kmem_m30 test_kmem.c libs/kernel_direct.c libs/kernel_memory.c -lpthread
	$(CC) $(CFLAGS) -DKMEM_TEST_HOOKS -DKMEM_VRAM_MUTATION=1 $(LDFLAGS) -o test_kmem_m31 test_kmem.c libs/kernel_direct.c libs/kernel_memory.c -lpthread
	$(CC) $(CFLAGS) -DKMEM_TEST_HOOKS -DKMEM_WAIT_MUTATION=2 $(LDFLAGS) -o test_kmem_m32 test_kmem.c libs/kernel_direct.c libs/kernel_memory.c -lpthread
	$(CC) $(CFLAGS) -DKMEM_TEST_HOOKS -DKMEM_NAMED_MUTATION=1 $(LDFLAGS) -o test_kmem_m33 test_kmem.c libs/kernel_direct.c libs/kernel_memory.c -lpthread
	$(CC) $(CFLAGS) -DKMEM_TEST_HOOKS -DKMEM_NAMED_MUTATION=2 $(LDFLAGS) -o test_kmem_m34 test_kmem.c libs/kernel_direct.c libs/kernel_memory.c -lpthread

test_trap: test_trap.c loader/trap.c loader/trap.h libs/kernel_exception.c libs/process.h $(SDK)/include/ariel/title_end.h
	$(CC) $(CFLAGS) $(LDFLAGS) -rdynamic -o $@ test_trap.c loader/trap.c libs/kernel_exception.c -lpthread   # -rdynamic: as ariel-run (dladdr names)

test_va_fit: test_va_fit.c libs/va_fit.h
	$(CC) $(CFLAGS) $(LDFLAGS) -o $@ test_va_fit.c

# the ordered tree for kernel_direct.c's tables (S2 of the direct-memory churn work), and its seven
# controls: 1 no augment after a rotation, 2 erase's successor case not re-augmenting, 3 a recolour
# skipped in insert, 4 the first fit as a full walk, 5 no augment walk when the successor is the
# erased node's right child, 6 a rotation augmenting the upper node first, 7 insert augmenting the
# whole tree
RB_MUTANTS := test_rbtree_m1 test_rbtree_m2 test_rbtree_m3 test_rbtree_m4 test_rbtree_m5 test_rbtree_m6 test_rbtree_m7
test_rbtree: test_rbtree.c libs/kd_rbtree.h
	$(CC) $(CFLAGS) $(LDFLAGS) -o $@ test_rbtree.c -lm
	for m in 1 2 3 4 5 6 7; do $(CC) $(CFLAGS) -DKD_RB_MUTATION=$$m $(LDFLAGS) -o test_rbtree_m$$m test_rbtree.c -lm || exit 1; done

# kernel_direct.c's allocations on the tree (kd_blocks.h, S3 of the direct-memory churn work) against
# the sorted array it replaced (kd_linear.h, test only), and five controls: 1 the search ignores
# start, 2 alignment by mask, 3 the successor's gap not updated on remove, 4 the first fit as an
# in-order walk, 5 the overflow guard removed
KDB_MUTANTS := test_kd_blocks_m1 test_kd_blocks_m2 test_kd_blocks_m3 test_kd_blocks_m4 test_kd_blocks_m5
test_kd_blocks: test_kd_blocks.c libs/kd_blocks.h libs/kd_linear.h libs/kd_rbtree.h
	$(CC) $(CFLAGS) $(LDFLAGS) -o $@ test_kd_blocks.c -lm
	for m in 1 2 3 4 5; do $(CC) $(CFLAGS) -DKDB_MUTATION=$$m $(LDFLAGS) -o test_kd_blocks_m$$m test_kd_blocks.c -lm || exit 1; done

# kernel_direct.c's mapping records on the trees (kd_maps.h, S4 of the direct-memory churn work)
# against the array and index they replaced (kd_maps_linear.h, test only), and seven controls: 1 the
# VA tree not re-augmented at a cut, 2 the view tree not given a cut's upper part, 3 the serial ring
# not split at a cut, 4 the lookup without its end check, 5 the lookup as an in-order walk, 9 and
# 10 the running block count wrong at a link and at a removal
KMR_MUTANTS := test_kd_maps_m1 test_kd_maps_m2 test_kd_maps_m3 test_kd_maps_m4 test_kd_maps_m5 test_kd_maps_m9 test_kd_maps_m10
test_kd_maps: test_kd_maps.c libs/kd_maps.h libs/kd_maps_linear.h libs/kd_rbtree.h
	$(CC) $(CFLAGS) $(LDFLAGS) -o $@ test_kd_maps.c -lm
	for m in 1 2 3 4 5 9 10; do $(CC) $(CFLAGS) -DKMR_MUTATION=$$m $(LDFLAGS) -o test_kd_maps_m$$m test_kd_maps.c -lm || exit 1; done

# kernel_direct.c's choose_va search on the VA tree's gap augment (kd_maps.h kmr_choose_va, S5 of the
# direct-memory churn work) against the busy list it replaced (kd_choose_va_linear.h, test only),
# and three controls: 6 the gap fields not updated at a cut, 7 a collision with the reservations,
# the low 64 KiB and the hole ignored, 8 the search as an in-order walk
KCV_MUTANTS := test_kd_choose_va_m6 test_kd_choose_va_m7 test_kd_choose_va_m8
test_kd_choose_va: test_kd_choose_va.c libs/kd_maps.h libs/kd_choose_va_linear.h libs/va_fit.h libs/kd_rbtree.h
	$(CC) $(CFLAGS) $(LDFLAGS) -o $@ test_kd_choose_va.c -lm
	for m in 6 7 8; do $(CC) $(CFLAGS) -DKMR_MUTATION=$$m $(LDFLAGS) -o test_kd_choose_va_m$$m test_kd_choose_va.c -lm || exit 1; done

# the user's WGP map record (wgp_var.h, a file since amendment 1: layout, parser, the boot's decision
# and user space's operations; sdk/PROPOSAL-cu-map-boot.md step 1, Checks 1-2), and ten controls: 1
# a pending / one-shot map never marked tried, 2 a validated map never demoted at 3 boots, 3
# clear_counter ignoring the boot's source, 4 an empty SA skipped by the validity check, 5 the CRC
# not checked, 6 end_oneshot ignoring the boot's source and the entry's state, 7 a dropped tried
# entry not counting the validated boot, 8 a failed tried-write falling back to the validated map,
# 9 restore_factory leaving the pending entry, 10 reject ignoring the boot's source and the entry's
# state
WGPV_MUTANTS := test_wgp_var_m1 test_wgp_var_m2 test_wgp_var_m3 test_wgp_var_m4 test_wgp_var_m5 test_wgp_var_m6 test_wgp_var_m7 test_wgp_var_m8 test_wgp_var_m9 test_wgp_var_m10
test_wgp_var: test_wgp_var.c libs/wgp_var.h
	$(CC) $(CFLAGS) $(LDFLAGS) -o $@ test_wgp_var.c
	for m in 1 2 3 4 5 6 7 8 9 10; do $(CC) $(CFLAGS) -DWGPV_MUTATION=$$m $(LDFLAGS) -o test_wgp_var_m$$m test_wgp_var.c || exit 1; done

# wgp-boot, amdgpu loaded by the bring-up with the user's WGP map from a file (os/init/wgp_boot.h;
# sdk/PROPOSAL-cu-map-boot.md amendment 1, "Checks and board cases", CPU): the file states, the
# durable write's failures, the ESP switch, the command line, no data, board ids, not-applied and
# the gates, the test crash of ARIEL/wgp-test-crash (board case V3b), on a temporary folder with a
# fake modprobe, a fake CU count and a fake crash; the check at the end of the bring-up ("Step 3 as
# built", point 4: reject, health-record, factory-record with a fake cu_bitmap); and eight
# controls: 1 modprobe before the needed write, 2 the file read when the command line has a mask, 3
# a gate ignoring not-applied, 4 a placeholder product_uuid taken as the board id, 5 the crash fired
# after any needed write, 6 reject ignoring the boot's source, 7 factory-record after a non-fused
# boot, 8 health-record writing "promoted" whatever the outcome; the board batch's commands (point
# 10: status, set-pending, cancel-pending, restore-factory) and five more controls: 9 set-pending
# reporting a refusal as written, 10 a failed write as a refusal, 11 cancel-pending doing nothing,
# 12 restore-factory only cancelling, 13 status printing the map shown as what runs now, 14
# health-record ignoring a failed WGP off the map (wgp_health_test --judge-wgp)
WGPB_MUTANTS := test_wgp_boot_m1 test_wgp_boot_m2 test_wgp_boot_m3 test_wgp_boot_m4 test_wgp_boot_m5 test_wgp_boot_m6 test_wgp_boot_m7 test_wgp_boot_m8 test_wgp_boot_m9 test_wgp_boot_m10 test_wgp_boot_m11 test_wgp_boot_m12 test_wgp_boot_m13 test_wgp_boot_m14
test_wgp_boot: test_wgp_boot.c ../os/init/wgp_boot.h libs/wgp_var.h libs/wgp_file.h libs/wgp_map.h
	$(CC) $(CFLAGS) $(LDFLAGS) -o $@ test_wgp_boot.c
	for m in 1 2 3 4 5 6 7 8 9 10 11 12 13 14; do $(CC) $(CFLAGS) -DWGPB_MUTATION=$$m $(LDFLAGS) -o test_wgp_boot_m$$m test_wgp_boot.c || exit 1; done

# the launcher's WGP map library (libs/wgp_map.h; sdk/PROPOSAL-cu-map-boot.md, "Step 3 as built",
# points 1-3): the health record wgp-health, the state for the UI, the rules and the actions (apply,
# cancel, restore factory) through wgp_file.h's durable write, on a temporary folder; and twelve
# controls: 1 a toggle empties an SA, 2 apply skips the validity check, 3 the health CRC not
# checked, 4 restore factory leaves the pending entry, 5 the validated map shown while one is
# pending, 6 a failed WGP switched on without confirmation, 7 apply after a not-applied boot, 8
# another board's health record taken, 9 a restore after a failure not shown, 10 apply of the
# validated map sets it pending instead of cancelling, 11 the factory map held to the common-WGP
# rule, 12 what runs now taken from the file
WGPM_MUTANTS := test_wgp_map_m1 test_wgp_map_m2 test_wgp_map_m3 test_wgp_map_m4 test_wgp_map_m5 test_wgp_map_m6 test_wgp_map_m7 test_wgp_map_m8 test_wgp_map_m9 test_wgp_map_m10 test_wgp_map_m11 test_wgp_map_m12
test_wgp_map: test_wgp_map.c libs/wgp_map.h libs/wgp_file.h libs/wgp_var.h
	$(CC) $(CFLAGS) $(LDFLAGS) -o $@ test_wgp_map.c
	for m in 1 2 3 4 5 6 7 8 9 10 11 12; do $(CC) $(CFLAGS) -DWGPM_MUTATION=$$m $(LDFLAGS) -o test_wgp_map_m$$m test_wgp_map.c || exit 1; done

# the GPU clock chosen by the user (libs/gpu_clock.h; sdk/PROPOSAL-manual-gpu-clock.md, step 1);
# the writer is the image's real gpu-clock-set on a fake /sys. Controls: gpu_clock.h's list
GCLK_MUTANTS := test_gpu_clock_m1 test_gpu_clock_m2 test_gpu_clock_m3 test_gpu_clock_m4 test_gpu_clock_m5 test_gpu_clock_m6 test_gpu_clock_m7 test_gpu_clock_m8 test_gpu_clock_m9 test_gpu_clock_m10 test_gpu_clock_m11 test_gpu_clock_m12 test_gpu_clock_m13 test_gpu_clock_m14 test_gpu_clock_m15 test_gpu_clock_m16
# the commit line of ariel-run's log and stop.txt (libs/build_stamp.h; docs/DECISIONS.md 2026-12-17,
# the board only moves forward, step A): its cases on the test's own files, the missing and
# malformed stamps as controls; ariel-run's own first line is judged in its check group
test_build_stamp: test_build_stamp.c libs/build_stamp.h
	$(CC) $(CFLAGS) $(LDFLAGS) -o $@ test_build_stamp.c

# a community package's outer image (libs/pkg_image.c, research/pkg-image-format.md): the program that prints one
# package's verdict, and the test on packages it builds itself, the controls of the document's section 9 inside it
# (PKG_CONTROLS: the switches that break one rule, never in pkg_outer). libcrypto alone, already ariel-run's
pkg_outer: pkg_outer.c libs/pkg_files.c libs/pkg_files.h libs/pkg_image.c libs/pkg_image.h libs/kraken.c libs/kraken.h
	$(CC) $(CFLAGS) $(LDFLAGS) -o $@ pkg_outer.c libs/pkg_files.c libs/pkg_image.c libs/kraken.c $(CRYPTOLIB) -lz
# a package mounted read only while its title runs (sdk/PROPOSAL-pkg-install.md, P4b): the image's program, run by
# usr/lib/arielos/image-mount; tested in QEMU, os/image/pkg-mount-test.sh
PKG_MOUNT_SRC := pkg_mount.c libs/pkg_entries.c libs/pkg_files.c libs/pkg_image.c libs/kraken.c
pkg-mount: $(PKG_MOUNT_SRC) libs/pkg_entries.h libs/pkg_files.h libs/pkg_image.h libs/kraken.h
	$(CC) $(CFLAGS) $(LDFLAGS) -o $@ $(PKG_MOUNT_SRC) $(CRYPTOLIB) -lz -lpthread
# a package looked at before it is installed and checked while it is copied, run by shell/ariel_copy (P4c); tested by
# shell/copy_test.sh, section 13, and os/image/image-install-test.sh
PKG_CHECK_SRC := pkg_check.c libs/pkg_kind.c libs/pkg_entries.c libs/pkg_files.c libs/pkg_image.c libs/kraken.c
pkg-check: $(PKG_CHECK_SRC) libs/pkg_check.h libs/pkg_kind.h libs/pkg_entries.h libs/pkg_files.h libs/pkg_image.h libs/kraken.h
	$(CC) $(CFLAGS) $(LDFLAGS) -o $@ $(PKG_CHECK_SRC) $(CRYPTOLIB) -lz
test_pkg_image: test_pkg_image.c test_pkg_writer.h libs/pkg_image.c libs/pkg_image.h pkg_outer
	$(CC) $(CFLAGS) -DPKG_CONTROLS $(LDFLAGS) -o $@ test_pkg_image.c libs/pkg_image.c $(CRYPTOLIB)
# one Kraken block of a PS5 package (libs/kraken.c, research/kraken-spec.md), on blocks the test encodes, its
# controls inside it (KRAKEN_CONTROLS: the switches that break one rule, never in a program of the image)
test_kraken: test_kraken.c libs/kraken.c libs/kraken.h
	$(CC) $(CFLAGS) -DKRAKEN_CONTROLS $(LDFLAGS) -o $@ test_kraken.c libs/kraken.c
# the game's files inside a package (libs/pkg_files.c), on packages it builds itself: the outer writer of test_pkg_image, the
# encoder of test_kraken (that file without its main). zlib: the image's own (BR2_PACKAGE_ZLIB), for PS4 packages
test_pkg_files: test_pkg_files.c test_pkg_writer.h test_kraken.c libs/pkg_files.c libs/pkg_files.h libs/pkg_image.c libs/pkg_image.h libs/kraken.c libs/kraken.h pkg_outer
	$(CC) $(CFLAGS) -DPKGF_CONTROLS -DKRAKEN_CONTROLS -DTEST_KRAKEN_ENCODER -Wno-unused-function $(LDFLAGS) -o $@ test_pkg_files.c test_kraken.c libs/pkg_files.c libs/pkg_image.c libs/kraken.c $(CRYPTOLIB) -lz

test_gpu_clock: test_gpu_clock.c libs/gpu_clock.h libs/wgp_file.h libs/wgp_var.h ../os/br2-external/board/arielos/rootfs-overlay/usr/lib/arielos/gpu-clock-set
	$(CC) $(CFLAGS) $(LDFLAGS) -o $@ test_gpu_clock.c
	for m in 1 2 3 4 5 6 7 8 9 10 11 12 13 14 15 16; do $(CC) $(CFLAGS) -DGCLK_MUTATION=$$m $(LDFLAGS) -o test_gpu_clock_m$$m test_gpu_clock.c || exit 1; done

# `check`: every CPU test and its controls, one phony target per test group (check-<name>: the
# test, then its controls, exactly as one serial recipe ran them). `make -j8 -k -C system check`
# runs the groups at once after the build (check-build); -k runs every group even after a failure
# and make still exits non-zero; --output-sync keeps each group's lines together. A group writes
# only files of its own (test_<name>*.log, /tmp names from mkstemp or the pid).
# CHECK_SERIAL is one chain, run one group at a time in its order (.NOTPARALLEL) beside the other
# groups: the tests that judge wall-clock windows, wait on sleeps for another thread, or measure
# (test_videoout's two runs compared, the virtual clock's real stalls, the pad's timeouts, the
# avplayer's playback windows, kmem's waits and "under 1 s" lookups, call_time's spans, the net
# and audio clocks, the thread and lock tests). Nothing keeps the chain apart from the parallel
# groups: in the 2026-12-08 runs the pad ran beside about 55 of them for its first ~25 s and kmem
# overlapped kd_maps; their windows held (3 of 3), the order only puts the least sensitive groups
# first. .NOTPARALLEL with prerequisites needs GNU make 4.4 or later (the image's ariel-dev has
# 4.4.1): make 4.3 ignores the list and runs the whole makefile one job at a time (correct, slow).
# kd_maps, kd_choose_va, rbtree and kd_blocks
# judge cost by visits, not time, and run in parallel. A new test: add a .check/<name>.ok rule below
# (its recipe between @$(check_begin) and @$(check_end), check_cache.mk) and check-<name> to
# CHECK_SERIAL (anything with a time window or a sleep: when unsure, serial) or CHECK_PARALLEL
# (docs/WORKFLOW/tests-and-commands.md, "The system check"). A group runs only when an input changed since it passed.
MAKEFLAGS += --output-sync=target
CHECK_SERIAL := check-pad check-tts2-engine check-kmem check-agc-submit check-vclock check-videoout \
	check-avplayer check-threads check-sync check-call-time check-net check-http check-http2 \
	check-audio-out2 check-audio-out check-equeue check-kbatch3 check-soa check-ksync check-files \
	check-trap check-ksocket check-text-to-speech2 check-rtc
CHECK_PARALLEL := check-ampr check-nids check-tls check-cq-probe check-vm-unmap-probe check-label-vis-probe \
	check-user check-nid check-va-fit check-rbtree check-kd-blocks check-kd-maps check-kd-choose-va check-wgp-var check-wgp-boot check-wgp-map check-gpu-clock check-build-stamp check-pkg-image check-kraken check-pkg-files \
	check-agc check-savedata check-savedata-migrate check-system-service check-agc-driver check-agc-cb check-agc-shader \
	check-ajm check-acm check-audio-in check-convert-keycode check-unwind check-json2 check-json2-title-i check-rudp check-job-manager check-font check-font-open check-font-metrics check-font-draw \
	check-np-game-intent check-game-update check-playgo check-appinstutil check-voice-qos check-share \
	check-game-live-streaming check-share-play check-content-export check-system-gesture \
	check-np-entitlement-access check-np-session-signaling check-np-uds check-np-trophy2 check-title-options check-option-load check-ime \
	check-ime-panel check-signin-dialog check-web-browser-dialog check-np-auth-authorized-app-dialog \
	check-np-commerce check-ime-dialog check-msg-dialog check-error-dialog check-savedata-dialog \
	check-np-auth check-tz check-fps check-kbatch2 check-ngs2 check-libc-internal check-libc-core check-libc-heap \
	check-stdio check-fiber check-cache
# inputs the recipe text does not show (check_cache.mk): a script's own reads; outputs a test
# writes under a name its source holds
CHECK_IN_agc := ../research/clean-room/agc-defaults.tsv ../sdk/src/initial_ctx.h libs/agc_regdefs.c
CHECK_IN_agc-submit := ../research/clean-room/agc-defaults.tsv
CHECK_IN_nids := libs/nid_table.c ../tools/ps5scan/ps5scan.py
CHECK_IN_pkg-image := pkg_outer
CHECK_IN_pkg-files := pkg_outer
CHECK_IN_title-options := ../tools/title_options.py ../tools/title_option_load_test.py loader/option_file.c $(wildcard title-options/*)
CHECK_IN_option-load := ../tools/title_options.py
CHECK_IN_cache := check_cache.mk depcc.mk depcc.sh
CHECK_OUT_videoout := test_videoout_perf.csv test_videoout_gpu.csv
include check_cache.mk
.NOTPARALLEL: check-serial
check-serial: $(CHECK_SERIAL)
CHECK_BINS := $(TESTS) $(AGC_DATA_MUTANTS) test_agc_submit_m46 test_agc_submit_m67 test_agc_submit_m68 test_agc_submit_m69 $(AVPLAYER_MUTANTS) $(AJM_MUTANTS) test_agc_submit_m8 test_agc_submit_m18 test_agc_submit_m19 test_agc_submit_m20 test_agc_submit_m21 test_agc_submit_m22 test_agc_submit_m23 test_agc_submit_m24 test_agc_submit_m25 test_agc_submit_m26 test_agc_submit_m27 test_agc_submit_m28 test_agc_submit_m32 test_agc_submit_m36 test_agc_submit_m37 test_agc_submit_m38 test_agc_submit_m39 test_agc_submit_m40 test_agc_submit_m41 test_agc_submit_m42 test_agc_submit_m43 test_agc_submit_m44 test_agc_submit_m45 $(AGC_CUTS_MUTANTS) $(AGC_NOP_WORK_MUTANTS) $(STOPDUMP_MUTANTS) $(AGC_STOP_MUTANTS) $(AGC_HELD_MUTANTS) $(SDM_MUTANTS)
check-build: all $(CHECK_BINS)
# every program built here: its headers from the compiler (depcc.mk)
DEP_BINS := $(ALL_BINS) $(CHECK_BINS)
include depcc.mk
$(CHECK_SERIAL) $(CHECK_PARALLEL): check-build
.PHONY: check-serial check-build $(CHECK_SERIAL) $(CHECK_PARALLEL)

.check/nids.ok:
	@$(check_begin)
	python3 check_nids.py
	@$(check_end)

# the check cache's own controls (a fixture of three groups) and the check that every test, script
# and mutant a recipe names is among its group's prerequisites (.check/deps.mk, made by `check`)
.check/cache.ok:
	@$(check_begin)
	bash test_check_cache.sh
	$(CHECK_PY) verify Makefile $(CHECK_DIR)/deps.mk $(CHECK_NAMES)
	@$(check_end)

.check/tls.ok:
	@$(check_begin)
	@# the loader's only TLS is the title's block (tests/loader/README/steps-1-3.md, "Step 2"): a __thread anywhere
	@# else in ariel-run moves the block off the thread pointer and every run is refused
	@n=$$(readelf -sW ariel-run | awk '$$4 == "TLS"' | wc -l); \
	if [ "$$n" != 1 ] || ! readelf -sW ariel-run | awk '$$4 == "TLS"' | grep -q ' g_title_tls$$'; then \
		echo "[bad] ariel-run has $$n TLS symbols; only g_title_tls may be one:"; \
		readelf -sW ariel-run | awk '$$4 == "TLS"'; exit 1; fi; \
	echo "[tls] ariel-run: one TLS symbol, g_title_tls"
	@$(check_end)

.check/cq-probe.ok:
	@$(check_begin)
	./cq_probe --selftest
	@$(check_end)

.check/vm-unmap-probe.ok:
	@$(check_begin)
	./vm_unmap_probe --selftest > vm_unmap_probe.log; status=$$?; grep -v '^\[call\]' vm_unmap_probe.log; exit $$status
	@$(check_end)

# $(call MUTANT_FAILS,<binary and its arguments>,<log>,<pattern>,<what is broken>): a mutant that must
# exit non-zero with at least one "[bad] <pattern>" line, the check that names the broken rule (basic
# regular expression; '.' for a comma or a parenthesis, which make would read)
MUTANT_FAILS = ./$(1) > $(2); status=$$?; bad=$$(grep -c '^\[bad\] $(3)' $(2)); \
	if [ $$status -eq 0 ] || [ $$bad -eq 0 ]; then echo "[bad] $(1), $(4): the check that names it did not see it"; exit 1; fi; \
	echo "[mutant] $(1), $(4): $$bad bad check(s) naming it, failed as it must"
# a mutant of a test with case groups (test_agc_submit.c, test_kmem.c, test_pad.c: g_groups; with no
# names the test runs them all) runs only the groups its checks read and those whose state they need:
# $(call CASE_ONLY,<binary>,<groups>,<log>[,<prefix>]) runs [<prefix>] <binary> <groups> into <log>,
# sets status and stops the recipe unless each group named printed its "[case] <group> ran" line once
# (a name mistyped is refused by the test and runs nothing); the control's own [bad] count follows
CASE_ONLY = $(4) ./$(1) $(2) > $(3); status=$$?; for g in $(2); do [ "$$(grep -cx "\[case\] $$g ran" $(3))" = 1 ] || \
	{ echo "[bad] $(1) $(2): the case group $$g did not run (the selector's guard)"; exit 1; }; done;

.check/label-vis-probe.ok:
	@$(check_begin)
	./label_vis_probe --selftest > label_vis_probe.log; status=$$?; grep -v '^\[call\]' label_vis_probe.log; exit $$status
	@$(check_end)

.check/kmem.ok:
	@$(check_begin)
	./test_kmem > test_kmem.log; status=$$?; grep -v -e '^\[call\]' -e '^\[case\]' test_kmem.log; exit $$status
	@# the selector's controls (m10 reads "13o", the child 13o): a mistyped group must stop the guard,
	@# and a selector that leaves 13o out must fail m10's check (no "13o" line)
	@if ( $(call CASE_ONLY,test_kmem_m10,init 13oo,test_kmem_sel.log) ) > /dev/null; then \
	echo "[bad] selector control 1: a mistyped group passed the guard"; exit 1; fi; \
	echo "[kmem] selector control 1: a mistyped group (13oo) stopped by the guard"
	@if ( $(call CASE_ONLY,test_kmem_m10,init 13p,test_kmem_sel.log) bad=$$(grep -c '^\[bad\] 13o' test_kmem_sel.log); \
	[ $$status -ne 0 ] && [ $$bad -ne 0 ] ); then echo "[bad] selector control 2: m10 passed without its case group"; exit 1; fi; \
	echo "[kmem] selector control 2: m10 run without the 13o group fails its check (no 13o line)"
	@for m in 1 2; do $(call CASE_ONLY,test_kmem_m$$m,init seq,test_kmem_m.log,timeout 300) bad=$$(grep -c '^\[bad\] 11:' test_kmem_m.log); \
	if [ $$status -eq 0 ] || [ $$bad -eq 0 ]; then echo "[bad] map lookup mutation $$m (KMR_MUTATION $$((m + 3))): case 11 did not see the broken lookup"; exit 1; fi; \
	echo "[kmem] map lookup mutation $$m (KMR_MUTATION $$((m + 3))): $$bad bad in case 11, failed as it must"; done
	@for m in 3 4; do $(call CASE_ONLY,test_kmem_m$$m,init seq,test_kmem_m.log) bad=$$(grep -c '^\[bad\] 12' test_kmem_m.log); \
	if [ $$status -eq 0 ] || [ $$bad -eq 0 ]; then echo "[bad] quarantine mutation $$m: case 12 did not see the broken quarantine"; exit 1; fi; \
	echo "[kmem] quarantine mutation $$m: $$bad bad in case 12, failed as it must"; done
	@for m in 5 6 7; do $(call CASE_ONLY,test_kmem_m$$m,init 10g 10k,test_kmem_m.log) bad=$$(grep -c '^\[bad\] 10[gk]' test_kmem_m.log); \
	if [ $$status -eq 0 ] || [ $$bad -eq 0 ]; then echo "[bad] clearing view mutation $$m: cases 10g / 10k did not see the broken clear"; exit 1; fi; \
	echo "[kmem] clearing view mutation $$m: $$bad bad in cases 10g / 10k, failed as it must"; done
	@for m in 8 9; do $(call CASE_ONLY,test_kmem_m$$m,init 13a,test_kmem_m.log) bad=$$(grep -c '^\[bad\] 13a' test_kmem_m.log); \
	if [ $$status -eq 0 ] || [ $$bad -eq 0 ]; then echo "[bad] memory log mutation $$m: case 13a did not see the broken cap"; exit 1; fi; \
	echo "[kmem] memory log mutation $$m: $$bad bad in case 13a, failed as it must"; done
	@$(call CASE_ONLY,test_kmem_m10,init 13o,test_kmem_m.log) bad=$$(grep -c '^\[bad\] 13o' test_kmem_m.log); \
	if [ $$status -eq 0 ] || [ $$bad -eq 0 ]; then echo "[bad] overlay loop mutation: case 13o did not see the inverted range test"; exit 1; fi; \
	echo "[kmem] overlay loop mutation: $$bad bad in case 13o, failed as it must"
	@$(call CASE_ONLY,test_kmem_m11,init 13p,test_kmem_m.log) ba=$$(grep -c '^\[bad\] 13p (a)' test_kmem_m.log); bb=$$(grep -c '^\[bad\] 13p (b)' test_kmem_m.log); \
	if [ $$status -eq 0 ] || [ $$ba -eq 0 ] || [ $$bb -eq 0 ]; then echo "[bad] memory log mutation 11: case 13p (a) and (b) did not both see lines written under the lock"; exit 1; fi; \
	echo "[kmem] memory log mutation 11: $$ba bad in 13p (a), $$bb in 13p (b), failed as it must"
	@$(call CASE_ONLY,test_kmem_m12,init 13r,test_kmem_m.log) bad=$$(grep -c '^\[bad\] 13r' test_kmem_m.log); \
	if [ $$status -eq 0 ] || [ $$bad -eq 0 ]; then echo "[bad] memory log mutation 12: case 13r did not see the in-place format"; exit 1; fi; \
	echo "[kmem] memory log mutation 12: $$bad bad in case 13r, failed as it must"
	@$(call CASE_ONLY,test_kmem_m13,init 13p,test_kmem_m.log) bad=$$(grep -c '^\[bad\] 13p (c)' test_kmem_m.log); \
	if [ $$status -eq 0 ] || [ $$bad -eq 0 ]; then echo "[bad] memory log mutation 13: case 13p (c) did not see the lines written twice"; exit 1; fi; \
	echo "[kmem] memory log mutation 13: $$bad bad in case 13p (c), failed as it must"
	@$(call CASE_ONLY,test_kmem_m14,init 13s,test_kmem_m.log) bad=$$(grep -c "^\[bad\] 13s: it wrote nothing" test_kmem_m.log); \
	if [ $$status -eq 0 ] || [ $$bad -eq 0 ]; then echo "[bad] memory log mutation 14: case 13s did not see another thread's flush"; exit 1; fi; \
	echo "[kmem] memory log mutation 14: $$bad bad in case 13s (another thread's flush), failed as it must"
	@for m in 15 16; do $(call CASE_ONLY,test_kmem_m$$m,init 13d,test_kmem_m.log) bad=$$(grep -c '^\[bad\] 13d' test_kmem_m.log); \
	if [ $$status -eq 0 ] || [ $$bad -eq 0 ]; then echo "[bad] memory lock deferral mutation $$m: case 13d did not see the raise inside the lock"; exit 1; fi; \
	echo "[kmem] memory lock deferral mutation $$m: $$bad bad in case 13d, failed as it must"; done
	@$(call CASE_ONLY,test_kmem_m17,init 14,test_kmem_m.log) bad=$$(grep -c '^\[bad\] 14o' test_kmem_m.log); \
	if [ $$status -eq 0 ] || [ $$bad -eq 0 ]; then echo "[bad] allocation overflow mutation 17: case 14o did not see the guard removed"; exit 1; fi; \
	echo "[kmem] allocation overflow mutation 17: $$bad bad in case 14o, failed as it must"
	@$(call CASE_ONLY,test_kmem_m18,init 15,test_kmem_m.log) ba=$$(grep -c '^\[bad\] 15a' test_kmem_m.log); bb=$$(grep -c '^\[bad\] 15b' test_kmem_m.log); \
	if [ $$status -eq 0 ] || [ $$ba -eq 0 ] || [ $$bb -eq 0 ]; then echo "[bad] overlap mutation 18: cases 15a and 15b did not both see the skipped overlap check"; exit 1; fi; \
	echo "[kmem] overlap mutation 18: $$ba bad in 15a, $$bb in 15b, failed as it must"
	@$(call CASE_ONLY,test_kmem_m19,init 15,test_kmem_m.log) bad=$$(grep -c '^\[bad\] 15n' test_kmem_m.log); \
	if [ $$status -eq 0 ] || [ $$bad -eq 0 ]; then echo "[bad] name mutation 19: case 15n did not see the names kept by address"; exit 1; fi; \
	echo "[kmem] name mutation 19: $$bad bad in case 15n, failed as it must"
	@$(call CASE_ONLY,test_kmem_m20,init 15,test_kmem_m.log) bad=$$(grep -c '^\[bad\] 15r' test_kmem_m.log); \
	if [ $$status -eq 0 ] || [ $$bad -eq 0 ]; then echo "[bad] reservation mutation 20: case 15r did not see the covered reservation removed"; exit 1; fi; \
	echo "[kmem] reservation mutation 20: $$bad bad in case 15r, failed as it must"
	@$(call CASE_ONLY,test_kmem_m21,init 15,test_kmem_m.log) bad=$$(grep -c '^\[bad\] 15c' test_kmem_m.log); \
	if [ $$status -eq 0 ] || [ $$bad -eq 0 ]; then echo "[bad] flexible cut mutation 21: case 15c did not see the stop"; exit 1; fi; \
	echo "[kmem] flexible cut mutation 21: $$bad bad in case 15c, failed as it must"
	@$(call CASE_ONLY,test_kmem_m22,init 15,test_kmem_m.log) bad=$$(grep -c '^\[bad\] 15x' test_kmem_m.log); \
	if [ $$status -eq 0 ] || [ $$bad -eq 0 ]; then echo "[bad] MAP_EXCL mutation 22: case 15x did not see MAP_EXCL dropped"; exit 1; fi; \
	echo "[kmem] MAP_EXCL mutation 22: $$bad bad in case 15x, failed as it must"
	@$(call CASE_ONLY,test_kmem_m23,init 13w,test_kmem_m.log) bad=$$(grep -c '^\[bad\] 13w' test_kmem_m.log); \
	if [ $$status -eq 0 ] || [ $$bad -eq 0 ]; then echo "[bad] memory log mutation 23: case 13w did not see the lock wait left uncharged"; exit 1; fi; \
	echo "[kmem] memory log mutation 23: $$bad bad in case 13w, failed as it must"
	@$(call CASE_ONLY,test_kmem_m24,init 13t,test_kmem_m.log) bad=$$(grep -c '^\[bad\] 13t' test_kmem_m.log); \
	if [ $$status -eq 0 ] || [ $$bad -eq 0 ]; then echo "[bad] memory log mutation 24: case 13t did not see the GPU range checks' wait left uncharged"; exit 1; fi; \
	echo "[kmem] memory log mutation 24: $$bad bad in case 13t, failed as it must"
	@$(call CASE_ONLY,test_kmem_m25,init 13w,test_kmem_m.log) bad=$$(grep -c '^\[bad\] 13w' test_kmem_m.log); \
	if [ $$status -eq 0 ] || [ $$bad -eq 0 ]; then echo "[bad] table lock mutation 25: case 13w did not see the check wait for the memory lock"; exit 1; fi; \
	echo "[kmem] table lock mutation 25: $$bad bad in case 13w, failed as it must"
	@$(call CASE_ONLY,test_kmem_m26,init 13x,test_kmem_m.log) bad=$$(grep -c '^\[bad\] 13x' test_kmem_m.log); \
	if [ $$status -eq 0 ] || [ $$bad -eq 0 ]; then echo "[bad] table lock mutation 26: case 13x did not see the writers change the table without g_tbl"; exit 1; fi; \
	echo "[kmem] table lock mutation 26: $$bad bad in case 13x, failed as it must"
	@$(call CASE_ONLY,test_kmem_m27,init 16,test_kmem_m.log) bad=$$(grep -c '^\[bad\] 16 (4 MiB): the run, its length rounded down' test_kmem_m.log); \
	if [ $$status -eq 0 ] || [ $$bad -eq 0 ]; then echo "[bad] direct end mutation 27: case 16 did not see the told size left unrounded (title F's 4 MiB allocation)"; exit 1; fi; \
	echo "[kmem] direct end mutation 27: $$bad bad in case 16's 4 MiB allocation, failed as it must"
	@$(call CASE_ONLY,test_kmem_m28,init 10l,test_kmem_m.log) bad=$$(grep -c '^\[bad\] 10l: ' test_kmem_m.log); \
	if [ $$status -eq 0 ] || [ $$bad -eq 0 ]; then echo "[bad] clear mutation 28: case 10l did not see the clear made under the memory lock"; exit 1; fi; \
	echo "[kmem] clear mutation 28: $$bad bad in case 10l, failed as it must"
	@$(call CASE_ONLY,test_kmem_m29,init 10l,test_kmem_m.log) bad=$$(grep -c '^\[bad\] 10l: B reads zero' test_kmem_m.log); \
	if [ $$status -eq 0 ] || [ $$bad -eq 0 ]; then echo "[bad] clear mutation 29: case 10l did not see a moved chunk keep a pending clear's stale bytes"; exit 1; fi; \
	echo "[kmem] clear mutation 29: $$bad bad in case 10l, failed as it must"
	@$(call CASE_ONLY,test_kmem_m30,init 17a,test_kmem_m.log) bad=$$(grep -c '^\[bad\] 17a: ' test_kmem_m.log); \
	if [ $$status -eq 0 ] || [ $$bad -eq 0 ]; then echo "[bad] wait mutation 30: case 17a did not see the 2 s wait before an unmap"; exit 1; fi; \
	echo "[kmem] wait mutation 30: $$bad bad in case 17a, failed as it must"
	@$(call CASE_ONLY,test_kmem_m31,init 17c,test_kmem_m.log) bad=$$(grep -c '^\[bad\] 17c: ' test_kmem_m.log); \
	if [ $$status -eq 0 ] || [ $$bad -eq 0 ]; then echo "[bad] vram mutation 31: case 17c did not see the mark judged before the memory lock"; exit 1; fi; \
	echo "[kmem] vram mutation 31: $$bad bad in case 17c, failed as it must"
	@$(call CASE_ONLY,test_kmem_m32,init 17c,test_kmem_m.log) bad=$$(grep -c '^\[bad\] 17c: at once' test_kmem_m.log); \
	if [ $$status -eq 0 ] || [ $$bad -eq 0 ]; then echo "[bad] wait mutation 32: case 17c did not see the 2 s wait before a display buffer's move"; exit 1; fi; \
	echo "[kmem] wait mutation 32: $$bad bad in case 17c, failed as it must"
	@$(call CASE_ONLY,test_kmem_m33,init 17d,test_kmem_m.log) bad=$$(grep -c '^\[bad\] 17d: a release' test_kmem_m.log); \
	if [ $$status -eq 0 ] || [ $$bad -eq 0 ]; then echo "[bad] named mutation 33: case 17d did not see the release's B1 check left out"; exit 1; fi; \
	echo "[kmem] named mutation 33: $$bad bad in case 17d, failed as it must"
	@$(call CASE_ONLY,test_kmem_m34,init 17d,test_kmem_m.log) bad=$$(grep -c '^\[bad\] 17d: a fixed reservation' test_kmem_m.log); \
	if [ $$status -eq 0 ] || [ $$bad -eq 0 ]; then echo "[bad] named mutation 34: case 17d did not see the reservation's B1 check left out"; exit 1; fi; \
	echo "[kmem] named mutation 34: $$bad bad in case 17d, failed as it must"
	@$(check_end)

.check/trap.ok:
	@$(check_begin)
	./test_trap > test_trap.log; status=$$?; grep -v '^\[call\]' test_trap.log; exit $$status
	@$(check_end)

.check/sync.ok:
	@$(check_begin)
	./test_sync > test_sync.log; status=$$?; grep -v '^\[call\]' test_sync.log; exit $$status
	@./test_sync_m1 rw-stress > test_sync_m.log; status=$$?; bad=$$(grep -c '^\[bad\] rw stress: no \(reader\|writer\) saw' test_sync_m.log); \
	if [ $$status -eq 0 ] || [ $$bad -eq 0 ]; then echo "[bad] rwlock mutation 1 (a reader ignores the owning writer): the stress test did not see it"; exit 1; fi; \
	echo "[sync] rwlock mutation 1 (a reader ignores the owning writer): $$bad bad rw stress check(s), failed as it must"
	@./test_sync_m2 rw-wake > test_sync_m.log; status=$$?; bad=$$(grep -c '^\[bad\] rw wake: ' test_sync_m.log); \
	if [ $$status -eq 0 ] || [ $$bad -eq 0 ]; then echo "[bad] rwlock mutation 2 (no wake on the last read unlock): the wake test did not see it"; exit 1; fi; \
	echo "[sync] rwlock mutation 2 (no wake on the last read unlock): $$bad bad rw wake check(s), failed as it must"
	@./test_sync_m3 rw-order > test_sync_m.log; status=$$?; bad=$$(grep -c '^\[bad\] rw order: ' test_sync_m.log); \
	if [ $$status -eq 0 ] || [ $$bad -eq 0 ]; then echo "[bad] rwlock mutation 3 (the count read before the waiters bit): the order test did not see it"; exit 1; fi; \
	echo "[sync] rwlock mutation 3 (the count read before the waiters bit): $$bad bad rw order check(s), failed as it must"
	@./test_sync_m4 rw-free > test_sync_m.log; status=$$?; bad=$$(grep -c '^\[bad\] rw free: destroy waits' test_sync_m.log); \
	if [ $$status -eq 0 ] || [ $$bad -eq 0 ]; then echo "[bad] rwlock mutation 4 (destroy under a wake in flight): the free test did not see it"; exit 1; fi; \
	echo "[sync] rwlock mutation 4 (destroy under a wake in flight): $$bad bad rw free check(s), failed as it must"
	@./test_sync_m5 rw-attr > test_sync_m.log; status=$$?; bad=$$(grep -c '^\[bad\] rw attr: destroy clears the slot' test_sync_m.log); \
	if [ $$status -eq 0 ] || [ $$bad -eq 0 ]; then echo "[bad] rwlock mutation 5 (the attribute's slot kept after destroy): the attribute test did not see it"; exit 1; fi; \
	echo "[sync] rwlock mutation 5 (the attribute's slot kept after destroy): $$bad bad rw attr check(s), failed as it must"
	@./test_sync_m6 rw-attr > test_sync_m.log; status=$$?; bad=$$(grep -c '^\[bad\] rw attr: a foreign value' test_sync_m.log); \
	if [ $$status -eq 0 ] || [ $$bad -eq 0 ]; then echo "[bad] rwlock mutation 6 (a foreign attribute's destroy answers 0): the attribute test did not see it"; exit 1; fi; \
	echo "[sync] rwlock mutation 6 (a foreign attribute's destroy answers 0): $$bad bad rw attr check(s), failed as it must"
	@$(check_end)

.check/threads.ok:
	@$(check_begin)
	./test_threads > test_threads.log; status=$$?; grep -v '^\[call\]' test_threads.log; exit $$status
	@for m in 1 2; do ./test_threads_m$$m cancel > test_threads_m.log; status=$$?; bad=$$(grep -c '^\[bad\]' test_threads_m.log); \
	if [ $$status -eq 0 ] || [ $$bad -eq 0 ]; then echo "[bad] cancel mutation $$m: the test did not see the broken library"; exit 1; fi; \
	echo "[threads] cancel mutation $$m: $$bad bad, failed as it must"; done
	@./test_threads_m4 setstack > test_threads_m.log; status=$$?; bad=$$(grep -c "^\[bad\] setstack: the thread's guard size is 0" test_threads_m.log); \
	if [ $$status -eq 0 ] || [ $$bad -eq 0 ]; then echo "[bad] guard mutation 1 (the attribute's guard kept on a title's stack): the test did not see it"; exit 1; fi; \
	echo "[threads] guard mutation 1 (the attribute's guard kept on a title's stack): $$bad bad, failed as it must"
	@for p in "1 the others sleep on" "2 the target ([123] of 3) woke" "3 unknown thread ESRCH" "4 again after Signalto, the target not run yet" \
		"5 woken by Signalto, then cancelled: its wait returned 0" "6 timed out: the signal went to the thread still waiting" "7 exit in a wait: nobody waits: destroy"; do \
	m=$${p%% *}; want=$${p#* }; ./test_threads_m$$((m + 4)) signalto > test_threads_m.log; status=$$?; \
	bad=$$(grep -c "^\[bad\] \(signalto: \)\?$$want" test_threads_m.log); \
	if [ $$status -eq 0 ] || [ $$bad -eq 0 ]; then echo "[bad] cond mutation $$m: no [bad] line for \"$$want\""; exit 1; fi; \
	echo "[threads] cond mutation $$m ($$want): $$bad bad, failed as it must"; done
	@$(check_end)

.check/files.ok:
	@$(check_begin)
	./test_files > test_files.log; status=$$?; grep -v '^\[call\]' test_files.log; exit $$status
	@$(check_end)

.check/ampr.ok:
	@$(check_begin)
	./test_ampr > test_ampr.log; status=$$?; grep -v '^\[call\]\|^\[file\]\|^\[apr\]' test_ampr.log; exit $$status
	@$(call MUTANT_FAILS,test_ampr_m1,test_ampr_m.log,size: wait on address. reference 0: measure,WaitOnAddress measured a word short)
	@$(call MUTANT_FAILS,test_ampr_m2,test_ampr_m.log,order: WriteAddress. a bad argument in a map:,the open map looked at before the arguments)
	@$(call MUTANT_FAILS,test_ampr_m3,test_ampr_m.log,map: WriteAddress on completion refused:,a write on completion accepted in a map)
	@$(call MUTANT_FAILS,test_ampr_m4,test_ampr_m.log,reads: gather after a read: recorded,the read flag not set by ReadFile)
	@$(call MUTANT_FAILS,test_ampr_m5,test_ampr_m.log,reads: gather after the reset:,the reset leaving the read flag)
	@$(call MUTANT_FAILS,test_ampr_m6,test_ampr_m.log,range: WriteAddress. an address off 8 by 4:,an unaligned address accepted)
	@$(call MUTANT_FAILS,test_ampr_m7,test_ampr_m.log,size: write counter. cut to 32 bits: 2^32 + 5: measure,the value of WriteCounter not cut)
	@$(call MUTANT_FAILS,test_ampr_m8,test_ampr_m.log,marker: set of 60 bytes. 2 record.s.: commands,a split marker counted once)
	@$(call MUTANT_FAILS,test_ampr_m9,test_ampr_m.log,map: a second end:,MapEnd leaving the map open)
	@$(call MUTANT_FAILS,test_ampr_m10,test_ampr_m.log,order: Nop of 0 words with no memory:,Nop looking at its count first)
	@$(call MUTANT_FAILS,test_ampr_m11,test_ampr_m.log,record: read: the offset:,ReadFile's offset kept in 32 bits)
	@$(call MUTANT_FAILS,test_ampr_m12,test_ampr_m.log,record: read: the file id:,ReadFile's file id kept in 16 bits)
	@$(call MUTANT_FAILS,test_ampr_m13,test_ampr_m.log,record: event: the data:,an event's data kept in 32 bits)
	@$(call MUTANT_FAILS,test_ampr_m14,test_ampr_m.log,record: event: the ident:,an event's ident kept in 16 bits)
	@$(call MUTANT_FAILS,test_ampr_m15,test_ampr_m.log,size: wait on counter. 32 bits. 0xFF: the reference kept:,a one-word WaitOnCounter without its reference)
	@$(call MUTANT_FAILS,test_ampr_m16,test_ampr_m.log,record: map direct: the size:,MapDirectBegin's size a page short)
	@$(call MUTANT_FAILS,test_ampr_m17,test_ampr_m.log,order: WriteAddressFromTimeCounter. at_start 2^32 counts as 1:,at_start looked at in 32 bits by the time counter's write)
	@$(call MUTANT_FAILS,test_ampr_m17,test_ampr_m.log,order: WriteAddressFromCounter. at_start 2^32 counts as 1:,at_start looked at in 32 bits by the counter's write)
	@$(call MUTANT_FAILS,test_ampr_m17,test_ampr_m.log,stop: event at start 2^32:,at_start looked at in 32 bits by the event)
	@$(call MUTANT_FAILS,test_ampr_m18,test_ampr_m.log,stop: event. null buffer:,an event at start stopping with a null buffer)
	@$(call MUTANT_FAILS,test_ampr_m19,test_ampr_m.log,stop: offset. no memory:,a direct offset of 2^63 stopping with no memory)
	@$(call MUTANT_FAILS,test_ampr_p1,test_ampr_m.log,paths: ToIds. missing at 1: the failed slot. and those after it untouched,a plain path call going on after a failure)
	@$(call MUTANT_FAILS,test_ampr_p2,test_ampr_m.log,paths: ToIdsForEach. missing at 1: returns how many resolved,ForEach returning the count asked)
	@$(call MUTANT_FAILS,test_ampr_p3,test_ampr_m.log,paths: a prefix that ends inside a name,the prefix ignored)
	@$(call MUTANT_FAILS,test_ampr_p4,test_ampr_m.log,file size: an unknown id: errno 45:,an unknown id answering EINVAL)
	@$(call MUTANT_FAILS,test_ampr_p5,test_ampr_m.log,paths: a joined path of 2047 characters: looked up whole:,the joined path's buffer a byte short)
	@$(call MUTANT_FAILS,test_ampr_p6,test_ampr_m.log,paths: a joined path of 2048 characters: never looked up cut:,a joined path too long looked up cut)
	@$(call MUTANT_FAILS,test_ampr_p7,test_ampr_m.log,file stat: an unknown id: errno 45 before the pointer:,the stat's pointer looked at before the id)
	@$(call MUTANT_FAILS,test_ampr_p8,test_ampr_m.log,descriptors: 3000 files resolved and read with 256:,every resolved file kept open)
	@$(call MUTANT_FAILS,test_ampr_p9,test_ampr_m.log,changed: another file in its place: a stop:,a file opened again not compared)
	@$(call MUTANT_FAILS,test_ampr_p9,test_ampr_m.log,exfat: another file in its place: a stop:,a file opened again not compared)
	@$(call MUTANT_FAILS,test_ampr_p10,test_ampr_m.log,descriptors: \(8 threads. every read and stat\|3000 files resolved and read\),a file in use closed)
	@$(call MUTANT_FAILS,test_ampr_p11,test_ampr_m.log,handler: 300 threads ended,the size of an id looked at with the raise not deferred)
	@$(call MUTANT_FAILS,test_ampr_p12,test_ampr_m.log,slow open: the other threads,a file opened with the lock held)
	@$(call MUTANT_FAILS,test_ampr_p13,test_ampr_m.log,exfat: inode numbers made up at each open. times cut,a creation time on exFAT compared as read)
	@$(call MUTANT_FAILS,test_ampr_p13,test_ampr_m.log,exfat: an empty file with its entry,the times of an empty exFAT file compared)
	@$(call MUTANT_FAILS,test_ampr_q1,test_ampr_m.log,queues: an urgent buffer runs with another priority.s held,one APR queue for every priority)
	@$(call MUTANT_FAILS,test_ampr_q2,test_ampr_m.log,queues: the next buffer of the same priority waits its turn,an APR queue for each submission)
	@$(call MUTANT_FAILS,test_ampr_q3,test_ampr_m.log,queues: the wait for a held buffer goes on,a wait answered by the last buffer of any priority)
	@$(call MUTANT_FAILS,test_ampr_q4,test_ampr_m.log,queues: two priorities add to one counter,a counter changed without its lock)
	@$(call MUTANT_FAILS,test_ampr_q5,test_ampr_m.log,queues: a pair of counters is read whole,a pair of counters read one at a time)
	@$(call MUTANT_FAILS,test_ampr_q6,test_ampr_m.log,queues: the wait behind goes on,a wait that returns when any buffer of its queue ends)
	@$(call MUTANT_FAILS,test_ampr_q7,test_ampr_m.log,queues: so does the wait for the one behind,a wait that finds only the buffer that runs)
	@$(call MUTANT_FAILS,test_ampr_q8,test_ampr_m.log,full: the submission past the bound waits,an APR queue without a bound)
	@$(call MUTANT_FAILS,test_ampr_q9,test_ampr_m.log,full: a queue held by a wait command takes more,a submission waiting for room in a held queue)
	@$(call MUTANT_FAILS,test_ampr_q10,test_ampr_m.log,raised: so does one that waits for a buffer,a title handler run with the APR queues locked)
	@$(call MUTANT_FAILS,test_ampr_q11,test_ampr_m.log,full: the hold lets in the submission that slept,a hold that wakes no waiting submission)
	@$(check_end)

.check/soa.ok:
	@$(check_begin)
	./test_soa > test_soa.log; status=$$?; grep -v '^\[call\]' test_soa.log; exit $$status
	@$(check_end)

.check/pad.ok:
	@$(check_begin)
	./test_pad > test_pad.log; status=$$?; grep -v -e '^\[call\]' -e '^\[case\]' test_pad.log; exit $$status
	@# the selector's controls (m10 reads "pc home", the pc_home group): a mistyped group must stop the
	@# guard, and a selector that leaves pc_home out must fail m10's check (no "pc home" line)
	@if ( $(call CASE_ONLY,test_pad_m10,api pc_start pc_hom,test_pad_sel.log) ) > /dev/null; then \
	echo "[bad] selector control 1: a mistyped group passed the guard"; exit 1; fi; \
	echo "[pad] selector control 1: a mistyped group (pc_hom) stopped by the guard"
	@if ( $(call CASE_ONLY,test_pad_m10,api pc_start pc_press,test_pad_sel.log) bad=$$(grep -c '^\[bad\] pc home' test_pad_sel.log); \
	[ $$status -ne 0 ] && [ $$bad -ne 0 ] ); then echo "[bad] selector control 2: m10 passed without its case group"; exit 1; fi; \
	echo "[pad] selector control 2: m10 run without the pc_home group fails its check (no pc home line)"
	@# PAD_CONTROL_MUTATION 1: the hook disabled; the press must not be read
	@$(call CASE_ONLY,test_pad_m1,api pc_start pc_press,test_pad_m.log) bad=$$(grep -c '^\[bad\] pc press' test_pad_m.log); \
	if [ $$status -eq 0 ] || [ $$bad -eq 0 ]; then echo "[bad] pad-control mutation 1 (hook disabled): the press checks did not see it"; exit 1; fi; \
	echo "[pad] pad-control mutation 1 (hook disabled): $$bad bad pc press check(s), failed as it must"
	@# PAD_CONTROL_MUTATION 2: the idle timeout disabled; the pad must not stay held
	@$(call CASE_ONLY,test_pad_m2,api pc_start pc_idle,test_pad_m.log) bad=$$(grep -c '^\[bad\] pc idle' test_pad_m.log); \
	if [ $$status -eq 0 ] || [ $$bad -eq 0 ]; then echo "[bad] pad-control mutation 2 (no idle timeout): the idle checks did not see it"; exit 1; fi; \
	echo "[pad] pad-control mutation 2 (no idle timeout): $$bad bad pc idle check(s), failed as it must"
	@# PAD_CONTROL_MUTATION 3: "until read" cut to time only; the delayed and not-read checks must fail
	@$(call CASE_ONLY,test_pad_m3,api pc_start pc_delayed pc_not_read,test_pad_m.log) bad=$$(grep -c '^\[bad\] pc \(delayed\|not-read\)' test_pad_m.log); \
	if [ $$status -eq 0 ] || [ $$bad -eq 0 ]; then echo "[bad] pad-control mutation 3 (time only): the delayed / not-read checks did not see it"; exit 1; fi; \
	echo "[pad] pad-control mutation 3 (time only): $$bad bad pc delayed / not-read check(s), failed as it must"
	@# PAD_CONTROL_MUTATION 4: the cleanup's second pass cut; the directory must be seen left behind
	@$(call CASE_ONLY,test_pad_m4,api pc_start pc_end,test_pad_m.log) bad=$$(grep -c '^\[bad\] pc cleanup: the directory removed' test_pad_m.log); \
	if [ $$status -eq 0 ] || [ $$bad -eq 0 ]; then echo "[bad] pad-control mutation 4 (one cleanup pass): the cleanup check did not see it"; exit 1; fi; \
	echo "[pad] pad-control mutation 4 (one cleanup pass): $$bad bad pc cleanup check(s), failed as it must"
	@# PAD_CONTROL_MUTATION 5: note()'s [pad] sticks lines disabled; the sticks log checks must fail
	@$(call CASE_ONLY,test_pad_m5,api pc_start pc_sticks,test_pad_m.log) bad=$$(grep -c '^\[bad\] pc sticks log' test_pad_m.log); \
	if [ $$status -eq 0 ] || [ $$bad -eq 0 ]; then echo "[bad] pad-control mutation 5 (no stick lines): the sticks log checks did not see it"; exit 1; fi; \
	echo "[pad] pad-control mutation 5 (no stick lines): $$bad bad pc sticks log check(s), failed as it must"
	@# PAD_CONTROL_MUTATION 6: the device's dead zone (0) reported; the dead zone checks must fail
	@$(call CASE_ONLY,test_pad_m6,api pc_start pc_read_state,test_pad_m.log) bad=$$(grep -c '^\[bad\] .*dead zone' test_pad_m.log); \
	if [ $$status -eq 0 ] || [ $$bad -eq 0 ]; then echo "[bad] pad mutation 6 (device dead zone): the dead zone checks did not see it"; exit 1; fi; \
	echo "[pad] pad mutation 6 (device dead zone): $$bad bad dead zone check(s), failed as it must"
	@# PAD_CONTROL_MUTATION 7: every --pad-script wait met at once; the wait checks must fail
	@$(call CASE_ONLY,test_pad_m7,api pc_start pc_end script,test_pad_m.log) bad=$$(grep -c '^\[bad\] ps wait' test_pad_m.log); \
	if [ $$status -eq 0 ] || [ $$bad -eq 0 ]; then echo "[bad] pad-script mutation 7 (wait met at once): the wait checks did not see it"; exit 1; fi; \
	echo "[pad] pad-script mutation 7 (wait met at once): $$bad bad ps wait check(s), failed as it must"
	@# PAD_CONTROL_MUTATION 8: a failed --pad-script line does not stop the script; the stop checks must fail
	@$(call CASE_ONLY,test_pad_m8,api pc_start pc_end script,test_pad_m.log) bad=$$(grep -c '^\[bad\] ps stop' test_pad_m.log); \
	if [ $$status -eq 0 ] || [ $$bad -eq 0 ]; then echo "[bad] pad-script mutation 8 (no stop): the stop checks did not see it"; exit 1; fi; \
	echo "[pad] pad-script mutation 8 (no stop): $$bad bad ps stop check(s), failed as it must"
	@# PAD_CONTROL_MUTATION 9: the stop does not put the pad at rest; the rest check must fail
	@$(call CASE_ONLY,test_pad_m9,api pc_start pc_end script,test_pad_m.log) bad=$$(grep -c '^\[bad\] ps stop: the pad at rest' test_pad_m.log); \
	if [ $$status -eq 0 ] || [ $$bad -eq 0 ]; then echo "[bad] pad-script mutation 9 (no rest on stop): the rest check did not see it"; exit 1; fi; \
	echo "[pad] pad-script mutation 9 (no rest on stop): $$bad bad rest check(s), failed as it must"
	@# PAD_CONTROL_MUTATION 10: `home` taken in a title run; the home checks must fail
	@$(call CASE_ONLY,test_pad_m10,api pc_start pc_home,test_pad_m.log) bad=$$(grep -c '^\[bad\] pc home' test_pad_m.log); \
	if [ $$status -eq 0 ] || [ $$bad -eq 0 ]; then echo "[bad] pad-control mutation 10 (home in a title run): the home checks did not see it"; exit 1; fi; \
	echo "[pad] pad-control mutation 10 (home in a title run): $$bad bad pc home check(s), failed as it must"
	@# PAD_CONTROL_MUTATION 11 to 34: one rule of libs/pad.c each, on the group that checks it
	@$(call MUTANT_FAILS,test_pad_m11 ports,test_pad_m.log,.* port: a stale handle closed again,a closed handle still accepted)
	@$(call MUTANT_FAILS,test_pad_m12 ports,test_pad_m.log,.* a handle never given before,a port's handle given again)
	@$(call MUTANT_FAILS,test_pad_m13 reads,test_pad_m.log,ReadState. handle .* not open: the default record left,ReadState checking the handle before the default record)
	@$(call MUTANT_FAILS,test_pad_m14 reads,test_pad_m.log,Read. arguments before the handle: num 65,Read checking the handle before its arguments)
	@$(call MUTANT_FAILS,test_pad_m15 ports,test_pad_m.log,.* port: opened twice,an open port opened again)
	@$(call MUTANT_FAILS,test_pad_m16 calls,test_pad_m.log,trigger mask 0x2. modes 0xdeadbeef and 0x6:,an unselected trigger command read)
	@$(call MUTANT_FAILS,test_pad_m17 ports,test_pad_m.log,open: type 0. user 0x10000001. index 0,another user's port opened)
	@$(call MUTANT_FAILS,test_pad_m18 reads,test_pad_m.log,Read bounds: standard port. num 65,a num above 64 cut to 64)
	@$(call MUTANT_FAILS,test_pad_m19 ports,test_pad_m.log,open: type 3 refused first .user 0xffffffff. index 1,the user checked before the port type)
	@$(call MUTANT_FAILS,test_pad_m20 open_log,test_pad_m.log,open log: 400 refusals. 8 lines,every refused open logged)
	@$(call MUTANT_FAILS,test_pad_m21 calls,test_pad_m.log,SetVibration on the remote handle:,the remote handle taken by the settings)
	@$(call MUTANT_FAILS,test_pad_m22 calls,test_pad_m.log,vibration mode 0 on a handle that is not open,the vibration mode checked after the handle)
	@$(call MUTANT_FAILS,test_pad_m23 ports,test_pad_m.log,open: type 0. user 0xffffffff. index 1:,the index checked before the user)
	@$(call MUTANT_FAILS,test_pad_m24 calls,test_pad_m.log,GetControllerInformation on a stale handle. a null pointer: the handle first,a pointer checked before its handle)
	@$(call MUTANT_FAILS,test_pad_m25 reads,test_pad_m.log,reads before Init. handle,the reads let through before Init)
	@$(call MUTANT_FAILS,test_pad_m26 ports,test_pad_m.log,open: type 4 refused first .user 0x10000000. index 0,a VR controller's port opened)
	@$(call MUTANT_FAILS,test_pad_m27 queue,test_pad_m.log,device drained. input injected: Read,the device not read while input is injected)
	@$(call MUTANT_FAILS,test_pad_m28 sdk_pad,test_pad_m.log,SDK pad: not closed with it,the SDK's pad closed by scePadClose)
	@$(call MUTANT_FAILS,test_pad_m29 sdk_pad,test_pad_m.log,SDK pad: opened once in the process,the SDK's pad opened again at each open)
	@$(call MUTANT_FAILS,test_pad_m30 sdk_pad,test_pad_m.log,record time: Read. since the process start,the process start left out of the records' time)
	@$(call MUTANT_FAILS,test_pad_m31 setting_log,test_pad_m.log,setting log: the special port. lines of,a no-effect line for the special port)
	@$(call MUTANT_FAILS,test_pad_m32 open_log,test_pad_m.log,open log: code 0x80920001 after them. 20 refusals. 8 lines,one bound for the refused opens of every code)
	@$(call MUTANT_FAILS,test_pad_m33 sdk_pad,test_pad_m.log,one record: the device.s newest,a one-record read given the oldest)
	@$(call MUTANT_FAILS,test_pad_m33 queue,test_pad_m.log,one record: the channel.s newest,a one-record read of the channel given the oldest)
	@$(call MUTANT_FAILS,test_pad_m34 sdk_pad,test_pad_m.log,one record: the device.s older ones used up,a one-record read leaving the older ones queued)
	@$(call MUTANT_FAILS,test_pad_m34 queue,test_pad_m.log,one record: the channel.s older ones used up,a one-record read leaving the older ones in the channel)
	@# ariel-run --pad-control without --run-for is refused (exit 1); --send with no socket exits 3
	@./ariel-run --until-trap --pad-control /nonexistent > test_pad_m.log 2>&1; status=$$?; \
	if [ $$status -ne 1 ] || ! grep -q 'requires --until-trap and --run-for' test_pad_m.log; then echo "[bad] ariel-run --pad-control without --run-for: exit $$status"; cat test_pad_m.log; exit 1; fi; \
	./ariel-run --send /tmp/ariel-ctl-none/sock status > test_pad_m.log 2>&1; status=$$?; \
	if [ $$status -ne 3 ]; then echo "[bad] ariel-run --send with no socket: exit $$status"; exit 1; fi; \
	echo "[pad] ariel-run: --pad-control without --run-for refused, --send with no socket exits 3"
	@# ariel-run --pad-script: without --run-for, with --pad-control refused; a bad line refused by its number before the load
	@printf 'press cross\nfly away\n' > test_pad_script.txt; \
	./ariel-run --until-trap --pad-script test_pad_script.txt /nonexistent > test_pad_m.log 2>&1; status=$$?; \
	if [ $$status -ne 1 ] || ! grep -q 'pad-script requires --until-trap and --run-for' test_pad_m.log; then echo "[bad] ariel-run --pad-script without --run-for: exit $$status"; cat test_pad_m.log; exit 1; fi; \
	./ariel-run --until-trap --run-for 5 --pad-control --pad-script test_pad_script.txt /nonexistent > test_pad_m.log 2>&1; status=$$?; \
	if [ $$status -ne 1 ] || ! grep -q 'exclusive' test_pad_m.log; then echo "[bad] ariel-run --pad-script with --pad-control: exit $$status"; cat test_pad_m.log; exit 1; fi; \
	./ariel-run --until-trap --run-for 5 --pad-script test_pad_script.txt /nonexistent > test_pad_m.log 2>&1; status=$$?; \
	if [ $$status -ne 1 ] || ! grep -q '^\[error\] --pad-script test_pad_script.txt:2: unknown command fly$$' test_pad_m.log || grep -q nonexistent test_pad_m.log; then \
	echo "[bad] ariel-run --pad-script with a bad line: exit $$status"; cat test_pad_m.log; exit 1; fi; \
	echo "[pad] ariel-run: --pad-script without --run-for or with --pad-control refused, a bad line refused by its number before the load"
	@$(check_end)

.check/user.ok:
	@$(check_begin)
	./test_user > test_user.log; status=$$?; grep -v '^\[call\]' test_user.log; exit $$status
	@$(check_end)

.check/nid.ok:
	@$(check_begin)
	./test_nid
	@$(check_end)

.check/call-time.ok:
	@$(check_begin)
	./test_call_time > test_call_time.log; status=$$?; grep -v '^\[call\]' test_call_time.log; exit $$status
	@./test_call_time_m1 > test_call_time_m.log; status=$$?; bad=$$(grep -c '^\[bad\] off: ' test_call_time_m.log); \
	if [ $$status -eq 0 ] || [ $$bad -eq 0 ]; then echo "[bad] call time mutation 1: the off checks did not see every call counted"; exit 1; fi; \
	echo "[calltime] mutation 1 (every call counted and timed): $$bad bad off check(s), failed as it must"
	@$(check_end)

.check/va-fit.ok:
	@$(check_begin)
	./test_va_fit > test_va_fit.log; status=$$?; cat test_va_fit.log; exit $$status
	@$(check_end)

.check/rbtree.ok:
	@$(check_begin)
	./test_rbtree > test_rbtree.log; status=$$?; cat test_rbtree.log; exit $$status
	@for m in 1 2 5 6; do ./test_rbtree_m$$m > test_rbtree_m.log; status=$$?; bad=$$(grep -c '^\[bad\] aug:' test_rbtree_m.log); \
	if [ $$status = 0 ] || [ $$bad = 0 ]; then echo "[bad] rbtree augment mutation $$m was not caught (exit $$status, $$bad aug lines)"; exit 1; fi; \
	echo "[rbtree] augment mutation $$m: $$bad bad aug lines, failed as it must"; done
	@./test_rbtree_m3 > test_rbtree_m.log; status=$$?; bad=$$(grep -c '^\[bad\] rb:' test_rbtree_m.log); \
	if [ $$status = 0 ] || [ $$bad = 0 ]; then echo "[bad] rbtree recolour mutation 3 was not caught (exit $$status, $$bad rb lines)"; exit 1; fi; \
	echo "[rbtree] recolour mutation 3: $$bad bad rb line, failed as it must"
	@for m in 4 7; do ./test_rbtree_m$$m 100000 > test_rbtree_m.log; status=$$?; cost=$$(grep -c '^\[bad\] cost:' test_rbtree_m.log); \
	other=$$(grep '^\[bad\]' test_rbtree_m.log | grep -vc '^\[bad\] cost:'); \
	if [ $$status = 0 ] || [ $$cost = 0 ] || [ $$other != 0 ]; then \
	echo "[bad] rbtree O(n) mutation $$m: exit $$status, $$cost cost lines, $$other other bad lines (want cost lines only)"; exit 1; fi; \
	echo "[rbtree] O(n) mutation $$m: the same answers, $$cost bad cost lines, failed as it must"; done
	@$(check_end)

.check/kd-blocks.ok:
	@$(check_begin)
	./test_kd_blocks > test_kd_blocks.log; status=$$?; cat test_kd_blocks.log; exit $$status
	@for m in 1 2; do ./test_kd_blocks_m$$m 100000 > test_kd_blocks_m.log; status=$$?; bad=$$(grep -c '^\[bad\] diff:' test_kd_blocks_m.log); \
	if [ $$status = 0 ] || [ $$bad = 0 ]; then echo "[bad] kd_blocks search mutation $$m was not caught (exit $$status, $$bad diff lines)"; exit 1; fi; \
	echo "[kd_blocks] search mutation $$m: $$bad bad diff line(s), failed as it must"; done
	@./test_kd_blocks_m3 100000 > test_kd_blocks_m.log; status=$$?; bad=$$(grep -c '^\[bad\] aug:' test_kd_blocks_m.log); \
	if [ $$status = 0 ] || [ $$bad = 0 ]; then echo "[bad] kd_blocks successor-gap mutation 3 was not caught (exit $$status, $$bad aug lines)"; exit 1; fi; \
	echo "[kd_blocks] successor-gap mutation 3: $$bad bad aug line(s), failed as it must"
	@./test_kd_blocks_m4 100000 > test_kd_blocks_m.log; status=$$?; cost=$$(grep -c '^\[bad\] cost:' test_kd_blocks_m.log); \
	other=$$(grep '^\[bad\]' test_kd_blocks_m.log | grep -vc '^\[bad\] cost:'); \
	if [ $$status = 0 ] || [ $$cost = 0 ] || [ $$other != 0 ]; then \
	echo "[bad] kd_blocks O(n) mutation 4: exit $$status, $$cost cost lines, $$other other bad lines (want cost lines only)"; exit 1; fi; \
	echo "[kd_blocks] O(n) mutation 4: the same answers, $$cost bad cost line(s), failed as it must"
	@./test_kd_blocks_m5 100000 > test_kd_blocks_m.log; status=$$?; bad=$$(grep -c '^\[bad\] overflow:' test_kd_blocks_m.log); \
	if [ $$status = 0 ] || [ $$bad = 0 ]; then echo "[bad] kd_blocks overflow mutation 5 was not caught (exit $$status, $$bad overflow lines)"; exit 1; fi; \
	echo "[kd_blocks] overflow mutation 5: $$bad bad overflow line(s), failed as it must"
	@$(check_end)

.check/kd-maps.ok:
	@$(check_begin)
	@echo "./test_kd_maps beside ./test_kd_maps_m5 100000 (the longest control, its own log)"; \
	./test_kd_maps_m5 100000 > test_kd_maps_m5.log 2>&1 & m5=$$!; \
	./test_kd_maps > test_kd_maps.log; status=$$?; cat test_kd_maps.log; \
	if [ $$status != 0 ]; then kill $$m5; wait $$m5; exit $$status; fi; \
	for p in "1 aug" "2 view" "3 serial" "4 diff" "9 diff" "10 diff"; do set -- $$p; ./test_kd_maps_m$$1 100000 > test_kd_maps_m.log; status=$$?; \
	bad=$$(grep -c "^\[bad\] $$2:" test_kd_maps_m.log); \
	if [ $$status = 0 ] || [ $$bad = 0 ]; then echo "[bad] kd_maps mutation $$1 was not caught (exit $$status, $$bad $$2 lines)"; kill $$m5; wait $$m5; exit 1; fi; \
	echo "[kd_maps] mutation $$1: $$bad bad $$2 line(s), failed as it must"; done; \
	wait $$m5; status=$$?; cost=$$(grep -c '^\[bad\] cost:' test_kd_maps_m5.log); \
	other=$$(grep '^\[bad\]' test_kd_maps_m5.log | grep -vc '^\[bad\] cost:'); \
	if [ $$status = 0 ] || [ $$cost = 0 ] || [ $$other != 0 ]; then \
	echo "[bad] kd_maps O(n) mutation 5: exit $$status, $$cost cost lines, $$other other bad lines (want cost lines only)"; exit 1; fi; \
	echo "[kd_maps] O(n) mutation 5: the same answers, $$cost bad cost line(s), failed as it must"
	@$(check_end)

.check/kd-choose-va.ok:
	@$(check_begin)
	./test_kd_choose_va > test_kd_choose_va.log; status=$$?; cat test_kd_choose_va.log; exit $$status
	@for p in "6 aug" "7 diff"; do set -- $$p; ./test_kd_choose_va_m$$1 100000 > test_kd_choose_va_m.log; status=$$?; \
	bad=$$(grep -c "^\[bad\] $$2:" test_kd_choose_va_m.log); \
	if [ $$status = 0 ] || [ $$bad = 0 ]; then echo "[bad] kd_choose_va mutation $$1 was not caught (exit $$status, $$bad $$2 lines)"; exit 1; fi; \
	echo "[kd_choose_va] mutation $$1: $$bad bad $$2 line(s), failed as it must"; done
	@./test_kd_choose_va_m8 100000 > test_kd_choose_va_m.log; status=$$?; cost=$$(grep -c '^\[bad\] cost:' test_kd_choose_va_m.log); \
	other=$$(grep '^\[bad\]' test_kd_choose_va_m.log | grep -vc '^\[bad\] cost:'); \
	if [ $$status = 0 ] || [ $$cost = 0 ] || [ $$other != 0 ]; then \
	echo "[bad] kd_choose_va O(n) mutation 8: exit $$status, $$cost cost lines, $$other other bad lines (want cost lines only)"; exit 1; fi; \
	echo "[kd_choose_va] O(n) mutation 8: the same answers, $$cost bad cost line(s), failed as it must"
	@$(check_end)

.check/wgp-var.ok:
	@$(check_begin)
	./test_wgp_var > test_wgp_var.log; status=$$?; cat test_wgp_var.log; exit $$status
	@for p in "1 tried" "2 demote" "3 gate" "4 valid" "5 crc" "6 gate" "7 demote" "8 fallback" "9 restore" "10 reject"; do set -- $$p; ./test_wgp_var_m$$1 > test_wgp_var_m.log; status=$$?; \
	bad=$$(grep -c "^\[bad\] $$2:" test_wgp_var_m.log); \
	if [ $$status = 0 ] || [ $$bad = 0 ]; then echo "[bad] wgp_var mutation $$1 was not caught (exit $$status, $$bad $$2 lines)"; exit 1; fi; \
	echo "[wgp_var] mutation $$1: $$bad bad $$2 line(s), failed as it must"; done
	@$(check_end)

.check/wgp-boot.ok:
	@$(check_begin)
	./test_wgp_boot > test_wgp_boot.log; status=$$?; cat test_wgp_boot.log; exit $$status
	@for p in "1 order" "2 cmdline" "3 gate" "4 boardid" "5 crash" "6 reject" "7 factory" "8 outcome" "9 refuse" "10 writefail" "11 cancel" "12 restore" "13 status" "14 place"; do set -- $$p; ./test_wgp_boot_m$$1 > test_wgp_boot_m.log; status=$$?; \
	bad=$$(grep -c "^\[bad\] $$2:" test_wgp_boot_m.log); \
	if [ $$status = 0 ] || [ $$bad = 0 ]; then echo "[bad] wgp_boot mutation $$1 was not caught (exit $$status, $$bad $$2 lines)"; exit 1; fi; \
	echo "[wgp_boot] mutation $$1: $$bad bad $$2 line(s), failed as it must"; done
	@$(check_end)

.check/build-stamp.ok:
	@$(check_begin)
	./test_build_stamp > test_build_stamp.log; status=$$?; cat test_build_stamp.log; exit $$status
	@# ariel-run's log, its first line (the run then refused: no title folder)
	./ariel-run --load-only /nonexistent-title > test_build_stamp_run.log 2>&1; ./test_build_stamp run test_build_stamp_run.log ariel-run
	@$(check_end)

.check/gpu-clock.ok:
	@$(check_begin)
	./test_gpu_clock > test_gpu_clock.log; status=$$?; cat test_gpu_clock.log; exit $$status
	@for p in "1 value" "2 missing" "3 latch" "4 reap" "5 latched" "6 keep" "7 start" "8 ceiling" "9 raise" "10 failstart" "11 hyster" "12 hold" "13 back" "14 retry" "15 userlimit" "16 limit"; do set -- $$p; ./test_gpu_clock_m$$1 > test_gpu_clock_m.log; status=$$?; \
	bad=$$(grep -c "^\[bad\] $$2:" test_gpu_clock_m.log); \
	if [ $$status = 0 ] || [ $$bad = 0 ]; then echo "[bad] gpu_clock mutation $$1 was not caught (exit $$status, $$bad $$2 lines)"; exit 1; fi; \
	echo "[gpu_clock] mutation $$1: $$bad bad $$2 line(s), failed as it must"; done
	@$(check_end)

.check/wgp-map.ok:
	@$(check_begin)
	./test_wgp_map > test_wgp_map.log; status=$$?; cat test_wgp_map.log; exit $$status
	@for p in "1 toggle" "2 apply" "3 crc" "4 restore" "5 shown" "6 confirm" "7 gate" "8 board" "9 status" "10 cancel" "11 factory" "12 now"; do set -- $$p; ./test_wgp_map_m$$1 > test_wgp_map_m.log; status=$$?; \
	bad=$$(grep -c "^\[bad\] $$2:" test_wgp_map_m.log); \
	if [ $$status = 0 ] || [ $$bad = 0 ]; then echo "[bad] wgp_map mutation $$1 was not caught (exit $$status, $$bad $$2 lines)"; exit 1; fi; \
	echo "[wgp_map] mutation $$1: $$bad bad $$2 line(s), failed as it must"; done
	@$(check_end)

.check/pkg-image.ok:
	@$(check_begin)
	./test_pkg_image > test_pkg_image.log; status=$$?; cat test_pkg_image.log; exit $$status
	@$(check_end)

.check/kraken.ok:
	@$(check_begin)
	./test_kraken > test_kraken.log; status=$$?; cat test_kraken.log; exit $$status
	@$(check_end)

.check/pkg-files.ok:
	@$(check_begin)
	./test_pkg_files > test_pkg_files.log; status=$$?; cat test_pkg_files.log; exit $$status
	@$(check_end)

.check/ksync.ok:
	@$(check_begin)
	@# the logs in /tmp, copied here after: "woken first" needs two calls before the other thread runs, and the second one's log
	@# line waits for the disk; on a Windows folder's mount 3 of 6 runs did not get their rounds, in /tmp 0 of 6 (2026-12-28)
	@t=$$(mktemp) || exit 1; ./test_ksync > $$t; status=$$?; cat $$t > test_ksync.log; rm -f $$t; grep -v '^\[call\]' test_ksync.log; exit $$status
	@t=$$(mktemp) || exit 1; for p in "1 random random" "2 sema exit: semaphore" "2 evf exit: event flag" "2 sem exit: sem_wait" "2 addr exit: address" \
		"2 cond exit: cond" "2 rw exit: rwlock" "2 barrier exit: barrier" "2 equeue exit: event queue" \
		"2 mutex exit: mutex, woken first" "2 join exit: join"; do \
	m=$${p%% *}; want=$${p#* }; only=$${want%% *}; want=$${want#* }; ./test_ksync_m$$m exit $$only > $$t; status=$$?; cat $$t > test_ksync_m.log; \
	bad=$$(grep -c "^\[bad\] $$want: " test_ksync_m.log); \
	if [ $$status -eq 0 ] || [ $$bad -eq 0 ]; then echo "[bad] wait mutation $$m: no [bad] line for \"$$want\""; rm -f $$t; exit 1; fi; \
	echo "[ksync] wait mutation $$m ($$want): $$bad bad, failed as it must"; done; rm -f $$t
	@$(check_end)

.check/agc.ok:
	@$(check_begin)
	./test_agc > test_agc.log; status=$$?; grep -v '^\[call\]' test_agc.log; exit $$status
	@for m in $(AGC_CTX_MS); do ./test_agc_m$$m > test_agc_m.log; status=$$?; bad=$$(grep -c '^\[bad\] ctx' test_agc_m.log); \
	if [ $$status -eq 0 ] || [ $$bad -eq 0 ]; then echo "[bad] context list mutation $$m: the test did not see it"; exit 1; fi; \
	echo "[agc] context list mutation $$m: $$bad bad, failed as it must"; done
	@for mp in "1:sem: nothing zeroed past it" "2:sem: every byte of the range zeroed" "3:sem: the limit before the memory's alignment" "4:sem: no limit on the AMM call" "5:sem: labels are 32 bytes apart" "6:sem: the index past the last" "7:sem: an empty registration is not kept"; do m=$${mp%%:*}; want=$${mp#*:}; \
	./test_agc_s$$m > test_agc_m.log; status=$$?; bad=$$(grep -F -c "[bad] $$want" test_agc_m.log); \
	if [ $$status -eq 0 ] || [ $$bad -eq 0 ]; then echo "[bad] agc semaphore mutation $$m: the check \"$$want\" did not see it"; exit 1; fi; \
	echo "[agc semaphore] mutation $$m: \"$$want\" failed as it must"; done
	@# the register defaults: the generated files are the data's, the generator refuses bad data, and
	@# each defective table fails the check that names it
	python3 -I ../tools/agc_regdefs.py --check
	python3 -I ../tools/agc_regdefs_test.py
	@$(call MUTANT_FAILS,test_agc_data_value,test_agc_m.log,TSV: ,one value changed)
	@$(call MUTANT_FAILS,test_agc_data_v7-value,test_agc_m.log,TSV: version 7,one value of version 7 changed)
	@$(call MUTANT_FAILS,test_agc_data_slots,test_agc_m.log,order: ,two groups swapped)
	@$(call MUTANT_FAILS,test_agc_data_dual-blend,test_agc_m.log,one value: ,0x1e0 changed in one group)
	@$(call MUTANT_FAILS,test_agc_data_control-points,test_agc_m.log,FSR reach: ,the control points at 0x44)
	@$(call MUTANT_FAILS,test_agc_data_htile-last,test_agc_m.log,depth group: ,0x2af appended at the end)
	./test_agc_flat flat12 > test_agc_m.log; status=$$?; grep -v '^\[call\]' test_agc_m.log; exit $$status
	@$(call MUTANT_FAILS,test_agc_flat_m1 flat12,test_agc_m.log,flat version: 12 ,version 12 given version 11 data)
	@$(check_end)

.check/vclock.ok:
	@$(check_begin)
	./test_vclock > test_vclock.log; status=$$?; cat test_vclock.log; exit $$status
	@for mp in "1:2 wake" "2:1 determinism" "3:5 fork" "4:11 tie" "5:7 leak"; do m=$${mp%%:*}; want=$${mp#*:}; \
	./test_vclock_m$$m > test_vclock_m.log; status=$$?; bad=$$(grep -c "^\[bad\] $$want" test_vclock_m.log); \
	if [ $$status -eq 0 ] || [ $$bad -eq 0 ]; then echo "[bad] vclock mutation $$m: check $$want did not see it"; cat test_vclock_m.log; exit 1; fi; \
	echo "[vclock] mutation $$m: $$bad bad in check $$want, failed as it must"; done
	@$(check_end)

.check/videoout.ok:
	@$(check_begin)
	@# test_videoout's log goes to the container's /tmp first: its flip worker printfs on the timed
	@# away path, and a flush to the Windows-mounted folder blocked 300-600 ms (ebusy bound missed,
	@# 2 of 5 runs; /tmp and a pipe 5 of 5), so the log is copied here after the run (removed, then written by cat: a cp of mktemp's 0600 file made a log the image build's rsync could not read, and cat keeps an old file's mode)
	log=$$(mktemp /tmp/test_videoout.XXXXXX); ./test_videoout > $$log; status=$$?; rm -f test_videoout.log; cat $$log > test_videoout.log; \
	rm -f $$log; grep -v '^\[call\]' test_videoout.log; exit $$status
	@# --pad-control's frame (sdk/PROPOSAL-scripted-input.md step 2): its control, the next slot's buffer
	@# copied instead of the shown one, must have failed the byte checks inside test_videoout
	@if ! grep -q '^\[videoout\] frame control (the next slot.s buffer copied): [1-9][0-9]* of its [0-9]* checks bad, failed as it must$$' test_videoout.log; then echo "[bad] frame control: the next slot's buffer copied was not caught"; exit 1; fi
	@# the virtual clock's determinism: a second run's log equals the first. Changed before the diff
	@# only: a stack pointer in a [call] line (0x7f..., ASLR) becomes PTR, the rest of the line kept;
	@# the SDK's first-commit time (sdk/src/display.c, the real clock, not through the seam) becomes
	@# N; the frame dump's 2 lines (mkdtemp's directory) are removed. The control: one timing line
	@# changed must be seen
	@log=$$(mktemp /tmp/test_videoout.XXXXXX); ./test_videoout > $$log; status=$$?; rm -f test_videoout_2.log; cat $$log > test_videoout_2.log; \
	rm -f $$log; if [ $$status -ne 0 ]; then echo "[bad] test_videoout's second run failed"; \
	grep '^\[bad\]' test_videoout_2.log; exit 1; fi; \
	for f in test_videoout test_videoout_2; do grep -v -E '^\[videoout\] frame dump: /tmp/' $$f.log | \
	sed -E '/^\[call\] /s/0x7f[0-9a-f]{10}/PTR/g; /^\[kms\] the first commit: /s/ in [0-9]+\.[0-9]+ ms$$/ in N ms/' \
	> $${f}_flt.log; done; \
	if ! diff test_videoout_flt.log test_videoout_2_flt.log > test_videoout_diff.log; then \
	echo "[bad] test_videoout: two runs on the virtual clock printed different logs"; head -40 test_videoout_diff.log; exit 1; fi; \
	sed -E '/^\[videoout\] ebusy: the refused flip shown on the clock after/s/after [0-9]+ ms/after 1 ms/' \
	test_videoout_2_flt.log > test_videoout_ctl_flt.log; \
	if diff -q test_videoout_flt.log test_videoout_ctl_flt.log > /dev/null; then echo "[bad] determinism control: a changed line not seen"; exit 1; fi; \
	echo "[videoout] two runs on the virtual clock: the same log ($$(wc -l < test_videoout_flt.log) lines compared); control seen"
	@# step 3's control: the signature over the count must fail the one-pixel check
	@log=$$(mktemp /tmp/test_videoout.XXXXXX); ./test_videoout_sig_m1 > $$log; status=$$?; \
	bad=$$(grep -c '^\[bad\] sig: one sampled pixel changed, another signature' $$log); rm -f $$log; \
	if [ $$status -eq 0 ] || [ $$bad -eq 0 ]; then echo "[bad] signature mutation 1 (over the count) was not caught"; exit 1; fi; \
	echo "[videoout] signature mutation 1 (over the count): $$bad bad sig check(s), failed as it must"
	@log=$$(mktemp /tmp/test_videoout.XXXXXX); ./test_videoout_sig_m2 > $$log; status=$$?; \
	bad=$$(grep -c '^\[bad\] status sample: buffer [01].s lit and sig stored' $$log); rm -f $$log; \
	if [ $$status -eq 0 ] || [ $$bad -eq 0 ]; then echo "[bad] signature mutation 2 (not stored) was not caught"; exit 1; fi; \
	echo "[videoout] signature mutation 2 (not stored): $$bad bad status sample check(s), failed as it must"
	@log=$$(mktemp /tmp/test_videoout.XXXXXX); ./test_videoout_opt_m1 > $$log; status=$$?; \
	bad=$$(grep -c '^\[bad\] options word 0 of' $$log); rm -f test_videoout_opt_m.log; cat $$log > test_videoout_opt_m.log; rm -f $$log; \
	if [ $$status -eq 0 ] || [ $$bad -eq 0 ]; then echo "[bad] output options mutation 1 (word 0 not checked) was not caught"; exit 1; fi; \
	echo "[videoout] output options mutation 1 (word 0 not checked): $$bad bad option check(s), failed as it must"
	@# the --perf-csv check on the CSV test_videoout drained from its shared ring; the control: a row cut out
	bash perf_csv_check.sh test_videoout_perf.csv
	@sed '20d' test_videoout_perf.csv > test_videoout_perf_cut.csv; \
	if bash perf_csv_check.sh test_videoout_perf_cut.csv; then echo "[bad] perf-csv control: a missing row not seen"; exit 1; \
	else echo "[perf-csv] control failed as it must (a row cut out)"; fi
	@# --gpu (sdk/PROPOSAL-gpu-frame-time.md step 3's check) on test_videoout's GPU rows; the control:
	@# the pacing CSV, with no GPU time, must fail it
	bash perf_csv_check.sh --gpu test_videoout_gpu.csv
	@if bash perf_csv_check.sh --gpu test_videoout_perf.csv; then echo "[bad] perf-csv --gpu control: no GPU row not seen"; exit 1; \
	else echo "[perf-csv] --gpu control failed as it must (no row with a GPU time)"; fi
	@$(check_end)

.check/equeue.ok:
	@$(check_begin)
	./test_equeue > test_equeue.log; status=$$?; grep -v '^\[call\]' test_equeue.log; exit $$status
	@for m in 1 2 3 4 5 6 7 8 9 10 11 12 13 14 15 16; do case $$m in \
	1) w='E4: an empty pipe' ;; \
	2) w='E6: no writer, .*: flags' ;; \
	3) w='E6: no writer, .* left: data' ;; \
	4) w='E8: data is the size less the position: data' ;; \
	5) w='E9: past the end' ;; \
	6) w='E10: .*: data' ;; \
	7) w='E11: three connections wait: data' ;; \
	8) w='E12: data, the send room' ;; \
	9) w='E14: read side shut, .*: data' ;; \
	10) w='E15: the peer closed: flags' ;; \
	11) w='E15: the peer closed: fflags' ;; \
	12) w='E16: delete it again' ;; \
	13) w='E2: GetEventUserData' ;; \
	14) w='E20: the add wakes the waiter' ;; \
	15) w='E18: closed, delete READ' ;; \
	16) w='E12: a larger send buffer' ;; \
	esac; ./test_equeue_m$$m > test_equeue_m.log; status=$$?; bad=$$(grep -c "^\[bad\] $$w" test_equeue_m.log); \
	if [ $$status -eq 0 ] || [ $$bad -eq 0 ]; then echo "[bad] equeue mutation $$m: the test did not see it ($$w)"; exit 1; fi; \
	echo "[equeue] mutation $$m: failed as it must ($$w)"; done
	@$(check_end)

.check/savedata.ok:
	@$(check_begin)
	./test_savedata > test_savedata.log; status=$$?; grep -v '^\[call\]' test_savedata.log; exit $$status
	@$(check_end)

.check/savedata-migrate.ok:
	@$(check_begin)
	./test_savedata_migrate
	@for m in 1 2 3 4 5; do ./test_savedata_migrate_m$$m > test_savedata_migrate_m.log 2>&1; status=$$?; bad=$$(grep -c '^\[bad\]' test_savedata_migrate_m.log); \
	if [ $$status -eq 0 ] || [ $$bad -eq 0 ]; then echo "[bad] savedata_migrate mutation $$m: the test did not see the broken rule"; exit 1; fi; \
	echo "[savedata_migrate] mutation $$m: $$bad bad, failed as it must"; done
	@$(check_end)

.check/system-service.ok:
	@$(check_begin)
	./test_system_service > test_system_service.log; status=$$?; grep -v '^\[call\]' test_system_service.log; exit $$status
	@$(check_end)

.check/agc-driver.ok:
	@$(check_begin)
	./test_agc_driver > test_agc_driver.log; status=$$?; grep -v '^\[call\]' test_agc_driver.log; exit $$status
	@# AGC_EOS_MUTATION=2: the end-of-submission event overwrites a pending title context; both "pending" checks must fail
	@./test_agc_driver_m2 > test_agc_driver_m2.log; status=$$?; bad=$$(grep -c '^\[bad\] end of submission: pending' test_agc_driver_m2.log); \
	if [ $$status -eq 0 ] || [ $$bad -ne 2 ]; then echo "[bad] end-of-submission mutation 2: the test did not see the title's context overwritten"; exit 1; fi; \
	echo "[agcdriver] end-of-submission mutation 2 (the pending context overwritten): $$bad bad, failed as it must"
	@$(check_end)

.check/agc-cb.ok:
	@$(check_begin)
	./test_agc_cb > test_agc_cb.log; status=$$?; grep -v '^\[call\]' test_agc_cb.log; exit $$status
	@./test_agc_cb_m1 > test_agc_cb_m1.log; status=$$?; bad=$$(grep -c '^\[bad\] range: the one-dword NOP left as written' test_agc_cb_m1.log); \
	if [ $$status -eq 0 ] || [ $$bad -eq 0 ]; then echo "[bad] range mutation 1: the test did not see the one-dword NOP marked"; exit 1; fi; \
	echo "[agc_cb] range mutation 1: $$bad bad, failed as it must"
	@# AGC_PKT_MUTATION: 1..17 each breaks one rule of research/clean-room/av-agc.md, 18 to 21 one field of a packet; the check named must fail
	@for m in $(AGC_CB_RULES); do case $$m in \
	1) w='wait: size 2 is null' ;; \
	2) w='wait: operation 1, size 1' ;; \
	3) w='wait: the 64-bit poll address has its low bits cleared' ;; \
	4) w='wait: the 64-bit tag keeps the address as given' ;; \
	5) w='wait: the 32-bit tag:' ;; \
	6) w='wait: poll in units of 40, 40 cycles' ;; \
	7) w='wait: poll held at 0xffff, 2621440 cycles' ;; \
	8) w='wait: the compute closing tag has no RESET_FILTER_CAM' ;; \
	9) w='wait: operation 8 stops' ;; \
	10) w='wait: compare function 7 stops on the compute queue' ;; \
	11) w='dma: dst bit 2 is DAS' ;; \
	12) w='dma: a byte count past 26 bits stops' ;; \
	13) w='dma: waitForPrevious is RAW_WAIT' ;; \
	14) w='dma: blockEngine is CP_SYNC' ;; \
	15) w='DcbCopyData: item size 2 stops' ;; \
	16) w='copy: a graphics immediate past 32 bits, whole' ;; \
	17) w='copy: graphics src bit 0 is the engine' ;; \
	18) w='packet: DcbSetPredication:' ;; \
	19) w='packet: AcbSetWorkloadComplete:' ;; \
	20|21) w='packet: DcbEventWrite PIXEL_PIPE_STAT_DUMP:' ;; \
	esac; ./test_agc_cb_r$$m > test_agc_cb_r.log; status=$$?; bad=$$(grep -c "^\[bad\] $$w" test_agc_cb_r.log); \
	if [ $$status -eq 0 ] || [ $$bad -eq 0 ]; then echo "[bad] agc_cb rule mutation $$m: the test did not see it ($$w)"; exit 1; fi; \
	echo "[agc_cb] rule mutation $$m: failed as it must ($$w)"; done
	@$(check_end)

.check/agc-submit.ok:
	@$(check_begin)
	./test_agc_submit > test_agc_submit.log; status=$$?; grep -v -e '^\[call\]' -e '^\[case\]' test_agc_submit.log; exit $$status
	@# the selector's controls (m37 reads "rez:", in the context group): a mistyped group must stop the
	@# guard, and a selector that leaves the context group out must fail m37's check (no "rez:" line)
	@if ( $(call CASE_ONLY,test_agc_submit_m37,contxt,test_agc_submit_sel.log) ) > /dev/null; then \
	echo "[bad] selector control 1: a mistyped group passed the guard"; exit 1; fi; \
	echo "[agcsubmit] selector control 1: a mistyped group (contxt) stopped by the guard"
	@if ( $(call CASE_ONLY,test_agc_submit_m37,peek,test_agc_submit_sel.log) bad=$$(grep -c '^\[bad\] rez: ' test_agc_submit_sel.log); \
	[ $$status -ne 0 ] && [ $$bad -eq 2 ] ); then echo "[bad] selector control 2: m37 passed without its case group"; exit 1; fi; \
	echo "[agcsubmit] selector control 2: m37 run without the context group fails its check (no rez: line)"
	@$(call CASE_ONLY,test_agc_submit_m1,gpu_time writes,test_agc_submit_m.log) bad=$$(grep -c '^\[bad\] GPU time, the worker' test_agc_submit_m.log); \
	if [ $$status -eq 0 ] || [ $$bad -eq 0 ]; then echo "[bad] GPU place mutation 1: the test did not see the waits counted"; exit 1; fi; \
	echo "[agcsubmit] GPU place mutation 1 (waits not taken out): $$bad bad, failed as it must"; \
	bad=$$(grep -c '^\[bad\] writes: the repeated location' test_agc_submit_m.log); \
	if [ $$bad -eq 0 ]; then echo "[bad] writes mutation 1: the test did not see the first write kept"; exit 1; fi; \
	echo "[agcsubmit] writes mutation 1 (the first write kept): $$bad bad, failed as it must"
	@# INITIAL_CTX_MUTATION=1: the initial context without its last register
	@$(call CASE_ONLY,test_agc_submit_m46,context,test_agc_submit_m46.log) bad=$$(grep -c '^\[bad\] initial context: the 92 written' test_agc_submit_m46.log); \
	if [ $$status -eq 0 ] || [ $$bad -ne 1 ]; then echo "[bad] initial context mutation 1: the test did not see a register left out"; exit 1; fi; \
	echo "[agcsubmit] initial context mutation 1 (one register left out): $$bad bad, failed as it must"
	@# AGC_EOS_MUTATION=1: the end-of-submission event left out; both end-of-submission checks must fail
	@$(call CASE_ONLY,test_agc_submit_m2,eos,test_agc_submit_m2.log) bad=$$(grep -c '^\[bad\] end of submission:' test_agc_submit_m2.log); \
	if [ $$status -eq 0 ] || [ $$bad -ne 2 ]; then echo "[bad] end-of-submission mutation 1: the test did not see the event left out"; exit 1; fi; \
	echo "[agcsubmit] end-of-submission mutation 1 (the event left out): $$bad bad, failed as it must"
	@# AGC_ISEL3_MUTATION=1: a RELEASE_MEM with INT_SEL 3 taken as an interrupt again; both INT_SEL 3 checks must fail
	@$(call CASE_ONLY,test_agc_submit_m3,eos,test_agc_submit_m3.log) bad=$$(grep -c '^\[bad\] INT_SEL 3:' test_agc_submit_m3.log); \
	if [ $$status -eq 0 ] || [ $$bad -ne 2 ]; then echo "[bad] INT_SEL 3 mutation 1: the test did not see INT_SEL 3 taken as an interrupt"; exit 1; fi; \
	echo "[agcsubmit] INT_SEL 3 mutation 1 (taken as an interrupt): $$bad bad, failed as it must"
	@# AGC_MARK_MUTATION=1: the quarantine's mark judges only the graphics queue; both "not finished" checks must fail
	@$(call CASE_ONLY,test_agc_submit_m4,mark,test_agc_submit_m4.log) bad=$$(grep -c '^\[bad\] mark:' test_agc_submit_m4.log); \
	if [ $$status -eq 0 ] || [ $$bad -ne 2 ]; then echo "[bad] mark mutation 1: the test did not see the compute queues left out"; exit 1; fi; \
	echo "[agcsubmit] mark mutation 1 (only the graphics queue judged): $$bad bad, failed as it must"
	@# AGC_NAMES_MUTATION=1: the names read the running buffer from its first cut (next_hold ignored); the "past" check must fail
	@$(call CASE_ONLY,test_agc_submit_m5,wa_b1,test_agc_submit_m5.log) bad=$$(grep -c '^\[bad\] B1 past:' test_agc_submit_m5.log); \
	if [ $$status -eq 0 ] || [ $$bad -ne 1 ]; then echo "[bad] names mutation 1: the test did not see a passed wait's label named"; exit 1; fi; \
	echo "[agcsubmit] names mutation 1 (next_hold ignored): $$bad bad, failed as it must"
	@# AGC_NAMES_MUTATION=2: the names read only the head buffer of each queue; the "behind" check must fail
	@$(call CASE_ONLY,test_agc_submit_m6,wa_b1,test_agc_submit_m6.log) bad=$$(grep -c '^\[bad\] B1 behind:' test_agc_submit_m6.log); \
	if [ $$status -eq 0 ] || [ $$bad -ne 1 ]; then echo "[bad] names mutation 2: the test did not see a buffer behind the head left out"; exit 1; fi; \
	echo "[agcsubmit] names mutation 2 (only the head buffer): $$bad bad, failed as it must"
	@# AGC_PEEK_MUTATION=1: the reports read memory directly again; the five "peek" checks of a page gone must fail (a
	@# label PROT_NONE and unmapped, a record ending in an unmapped page, a stopped indirect draw's arguments and count)
	@$(call CASE_ONLY,test_agc_submit_m17,peek tess_jump,test_agc_submit_m17.log) bad=$$(grep -c '^\[bad\] peek:' test_agc_submit_m17.log); \
	if [ $$status -eq 0 ] || [ $$bad -ne 5 ]; then echo "[bad] peek mutation 1: the test did not see a report read a label the title unmapped"; exit 1; fi; \
	echo "[agcsubmit] peek mutation 1 (the direct read): $$bad bad, failed as it must"
	@# AGC_TESS_MUTATION=1: a buffer's second tessellated draw left out of its list; the two "tess list:" checks
	@# of a buffer that does not finish (its cut, its fence, its fence wait failed in run_job and in a hold) must fail
	@$(call CASE_ONLY,test_agc_submit_m18,tess_list,test_agc_submit_m18.log) bad=$$(grep -c '^\[bad\] tess list:' test_agc_submit_m18.log); \
	if [ $$status -eq 0 ] || [ $$bad -ne 4 ]; then echo "[bad] tess list mutation 1: the test did not see a tessellated draw left out ($$bad bad)"; exit 1; fi; \
	echo "[agcsubmit] tess list mutation 1 (the second draw left out): $$bad bad, failed as it must"
	@# AGC_TESS_MUTATION=2: the fence-wait-failed stops without the list; their two "tess list:" checks must fail
	@$(call CASE_ONLY,test_agc_submit_m20,tess_list,test_agc_submit_m20.log) bad=$$(grep -c '^\[bad\] tess list:' test_agc_submit_m20.log); \
	if [ $$status -eq 0 ] || [ $$bad -ne 2 ]; then echo "[bad] tess list mutation 2: the test did not see the fence-wait-failed stop without the list ($$bad bad)"; exit 1; fi; \
	echo "[agcsubmit] tess list mutation 2 (no list at a failed fence wait): $$bad bad, failed as it must"
	@# AGC_TESS_MUTATION=3: the worker never gives a job's list back; the "tess table:" check must fail
	@$(call CASE_ONLY,test_agc_submit_m22,tess_list,test_agc_submit_m22.log) bad=$$(grep -c '^\[bad\] tess table:' test_agc_submit_m22.log); \
	if [ $$status -eq 0 ] || [ $$bad -ne 1 ]; then echo "[bad] tess list mutation 3: the test did not see the lists never given back ($$bad bad)"; exit 1; fi; \
	echo "[agcsubmit] tess list mutation 3 (lists never given back): $$bad bad, failed as it must"
	@# AGC_TESS_MUTATION=4: the full table's line without the draws' count; the "tess full:" check must fail
	@$(call CASE_ONLY,test_agc_submit_m23,tess_list,test_agc_submit_m23.log) bad=$$(grep -c '^\[bad\] tess full:' test_agc_submit_m23.log); \
	if [ $$status -eq 0 ] || [ $$bad -ne 1 ]; then echo "[bad] tess list mutation 4: the test did not see the full table's line without its count ($$bad bad)"; exit 1; fi; \
	echo "[agcsubmit] tess list mutation 4 (the full table's line without the count): $$bad bad, failed as it must"
	@# AGC_JUMPS_MUTATION=1: calls neither listed nor traced; the call's two "tess jumps:" checks of each of the three stops must fail
	@$(call CASE_ONLY,test_agc_submit_m28,tess_jump,test_agc_submit_m28.log) bad=$$(grep -c '^\[bad\] tess jumps:' test_agc_submit_m28.log); \
	if [ $$status -eq 0 ] || [ $$bad -ne 6 ]; then echo "[bad] tess jumps mutation 1: the test did not see the call left out ($$bad bad)"; exit 1; fi; \
	echo "[agcsubmit] tess jumps mutation 1 (calls not listed): $$bad bad, failed as it must"
	@# AGC_TESS_DUMP_MUTATION=1: a V#'s number of records from word 3; the four "tess dump V#:" checks must fail
	@$(call CASE_ONLY,test_agc_submit_m26,tess_jump tess_dump,test_agc_submit_m26.log) bad=$$(grep -c '^\[bad\] tess dump V#:' test_agc_submit_m26.log); \
	if [ $$status -eq 0 ] || [ $$bad -ne 4 ]; then echo "[bad] tess dump mutation 1: the test did not see the records misread ($$bad bad)"; exit 1; fi; \
	echo "[agcsubmit] tess dump mutation 1 (records from word 3): $$bad bad, failed as it must"
	@# AGC_TESS_DUMP_MUTATION=2: the indirect arguments read without the offset; the two "tess dump state:" checks (walk time, stop) must fail
	@$(call CASE_ONLY,test_agc_submit_m27,tess_jump tess_dump,test_agc_submit_m27.log) bad=$$(grep -c '^\[bad\] tess dump state:' test_agc_submit_m27.log); \
	if [ $$status -eq 0 ] || [ $$bad -ne 2 ]; then echo "[bad] tess dump mutation 2: the test did not see the arguments misread ($$bad bad)"; exit 1; fi; \
	echo "[agcsubmit] tess dump mutation 2 (arguments without the offset): $$bad bad, failed as it must"
	@# ARIEL_GPU_ALLOC_LOG_MUTATION=1: the size left out of the [gpu-alloc] line; the two "gpu-alloc:" line checks must fail
	@$(call CASE_ONLY,test_agc_submit_m19,alloc_log,test_agc_submit_m19.log) bad=$$(grep -c '^\[bad\] gpu-alloc:' test_agc_submit_m19.log); \
	if [ $$status -eq 0 ] || [ $$bad -ne 2 ]; then echo "[bad] gpu-alloc mutation 1: the test did not see the size left out ($$bad bad)"; exit 1; fi; \
	echo "[agcsubmit] gpu-alloc mutation 1 (the size left out): $$bad bad, failed as it must"
	@# AGC_FLAT_ORIG_MUTATION=1: the 3A stop's record keeps the rewritten slot, not the original; the reads' and the
	@# files' "flat slot 3A:" checks (smooth and default, 4) must fail
	@$(call CASE_ONLY,test_agc_submit_m21,flat_slot,test_agc_submit_m21.log) bad=$$(grep -c '^\[bad\] flat slot 3A: ' test_agc_submit_m21.log); \
	if [ $$status -eq 0 ] || [ $$bad -ne 4 ]; then echo "[bad] flat slot 3A mutation 1: the test did not see the original slot dropped ($$bad bad)"; exit 1; fi; \
	echo "[agcsubmit] flat slot 3A mutation 1 (the original slot not kept): $$bad bad, failed as it must"
	@# AGC_FLAT_PASS_MUTATION=1: FLAT_SHADE alone counts as flat (a passthrough input flat); the "flat slot passthrough:"
	@# checks (6) must fail
	@$(call CASE_ONLY,test_agc_submit_m24,flat_slot,test_agc_submit_m24.log) bad=$$(grep -c '^\[bad\] flat slot passthrough: ' test_agc_submit_m24.log); \
	if [ $$status -eq 0 ] || [ $$bad -ne 6 ]; then echo "[bad] flat slot passthrough mutation 1: the test did not see a passthrough input counted flat ($$bad bad)"; exit 1; fi; \
	echo "[agcsubmit] flat slot passthrough mutation 1 (FLAT_SHADE alone counted flat): $$bad bad, failed as it must"
	@# AGC_FLAT_DEFAULT_MUTATION=1: every default input at a rewritten read stops; the "flat slot default:" checks of a
	@# constant 0 (.x / .y under 0x120, .w under 0x220: 2) must fail
	@$(call CASE_ONLY,test_agc_submit_m25,flat_slot,test_agc_submit_m25.log) bad=$$(grep -c '^\[bad\] flat slot default: ' test_agc_submit_m25.log); \
	if [ $$status -eq 0 ] || [ $$bad -ne 2 ]; then echo "[bad] flat slot default mutation 1: the test did not see a zero default constant stop ($$bad bad)"; exit 1; fi; \
	echo "[agcsubmit] flat slot default mutation 1 (every default input stops): $$bad bad, failed as it must"
	@$(call MUTANT_FAILS,test_agc_submit_m67 flat_scan,test_agc_submit_m67.log,flat scan: a program of 100 KiB passes,the 64 KiB bound back)
	@$(call MUTANT_FAILS,test_agc_submit_m68 flat_scan,test_agc_submit_m68.log,flat scan empty: memory of zeros stops by its name,memory with no program not seen)
	@$(call MUTANT_FAILS,test_agc_submit_m69 flat_scan,test_agc_submit_m69.log,flat scan kept: the file holds,the program of a failed scan not kept)
	@# AGC_STOPDUMP_MUTATION=1: the stop dump writes no jump target; the two "stop dump: the jump target" checks (the
	@# called one, the end of the chains) must fail (the "stop dump late:" check fails too, its file being a jump target)
	@$(call CASE_ONLY,test_agc_submit_m29,stop_dump,test_agc_submit_m29.log) bad=$$(grep -c '^\[bad\] stop dump: the jump target' test_agc_submit_m29.log); \
	if [ $$status -eq 0 ] || [ $$bad -ne 2 ]; then echo "[bad] stop dump mutation 1: the test did not see the jump targets left out ($$bad bad)"; exit 1; fi; \
	echo "[agcsubmit] stop dump mutation 1 (no jump target written): $$bad bad, failed as it must"
	@# AGC_STOPDUMP_MUTATION=2: the title's memory read directly; the unmapped case's child must die by SIGSEGV (11) and
	@# its check (1) fail
	@$(call CASE_ONLY,test_agc_submit_m30,stop_dump,test_agc_submit_m30.log) bad=$$(grep -c '^\[bad\] stop dump unmapped: ' test_agc_submit_m30.log); \
	sig=$$(grep -c '^\[agcsubmit\] stop dump unmapped: the child ended by signal 11$$' test_agc_submit_m30.log); \
	if [ $$status -eq 0 ] || [ $$bad -ne 1 ] || [ $$sig -ne 1 ]; then echo "[bad] stop dump mutation 2: the test did not see the direct read fault ($$bad bad, $$sig SIGSEGV)"; exit 1; fi; \
	echo "[agcsubmit] stop dump mutation 2 (direct reads): SIGSEGV, $$bad bad, failed as it must"
	@# AGC_STOPDUMP_MUTATION=3: the folder's path opened following links; the symbolic-link check (1) must fail
	@$(call CASE_ONLY,test_agc_submit_m31,stop_dump,test_agc_submit_m31.log) bad=$$(grep -c '^\[bad\] stop dump: a symbolic link' test_agc_submit_m31.log); \
	if [ $$status -eq 0 ] || [ $$bad -ne 1 ]; then echo "[bad] stop dump mutation 3: the test did not see the link followed ($$bad bad)"; exit 1; fi; \
	echo "[agcsubmit] stop dump mutation 3 (links followed): $$bad bad, failed as it must"
	@# AGC_STOPDUMP_MUTATION=5: the time bound not looked at between a file's chunks; the "stop dump late:" check (1)
	@# must fail
	@$(call CASE_ONLY,test_agc_submit_m33,sd_late,test_agc_submit_m33.log) bad=$$(grep -c '^\[bad\] stop dump late: ' test_agc_submit_m33.log); \
	if [ $$status -eq 0 ] || [ $$bad -ne 1 ]; then echo "[bad] stop dump mutation 5: the test did not see the file written past the bound ($$bad bad)"; exit 1; fi; \
	echo "[agcsubmit] stop dump mutation 5 (the bound not looked at between chunks): $$bad bad, failed as it must"
	@# AGC_STOPDUMP_MUTATION=6: a second stop does not wait for the dump in progress; the "stop dump two stops:" check
	@# (1) must fail
	@$(call CASE_ONLY,test_agc_submit_m34,sd_two,test_agc_submit_m34.log) bad=$$(grep -c '^\[bad\] stop dump two stops: ' test_agc_submit_m34.log); \
	if [ $$status -eq 0 ] || [ $$bad -ne 1 ]; then echo "[bad] stop dump mutation 6: the test did not see the second stop return early ($$bad bad)"; exit 1; fi; \
	echo "[agcsubmit] stop dump mutation 6 (the second stop does not wait): $$bad bad, failed as it must"
	@# AGC_STOPDUMP_MUTATION=7 (m38): the stopped window not written first; the "stop dump window: the window's" check
	@# (1) must fail
	@$(call CASE_ONLY,test_agc_submit_m38,sd_window,test_agc_submit_m38.log) bad=$$(grep -c '^\[bad\] stop dump window: the window' test_agc_submit_m38.log); \
	if [ $$status -eq 0 ] || [ $$bad -ne 1 ]; then echo "[bad] stop dump mutation 7 (m38): the test did not see the window written late ($$bad bad)"; exit 1; fi; \
	echo "[agcsubmit] stop dump mutation 7 (m38, the window not first): $$bad bad, failed as it must"
	@# AGC_STOPDUMP_MUTATION=8 (m39): a program marked written before its file is; the "stop dump window: no again"
	@# check (1) must fail
	@$(call CASE_ONLY,test_agc_submit_m39,sd_window,test_agc_submit_m39.log) bad=$$(grep -c '^\[bad\] stop dump window: no again' test_agc_submit_m39.log); \
	if [ $$status -eq 0 ] || [ $$bad -ne 1 ]; then echo "[bad] stop dump mutation 8 (m39): the test did not see an unwritten program said again ($$bad bad)"; exit 1; fi; \
	echo "[agcsubmit] stop dump mutation 8 (m39, marked before written): $$bad bad, failed as it must"
	@# AGC_SLOT_MUTATION=1 (m40): slots by the buffer's cut; the two 40-wait buffers (compute, graphics)
	@# must use slots past their parts' (2 checks), the three "parts: gates:" checks fail (the gates
	@# and the flip of a later part in slots 1, 3, 4), and so do the two of the lost mark (it is lost in
	@# slot 0 of the third part, which has none there: nothing is lost); these 7 and no other
	@$(call CASE_ONLY,test_agc_submit_m40,parts,test_agc_submit_m40.log) bad=$$(grep -c '^\[bad\] parts: \(compute\|graphics\): no slot past' test_agc_submit_m40.log); \
	gates=$$(grep -c '^\[bad\] parts: gates: ' test_agc_submit_m40.log); \
	lost=$$(grep -c "^\[bad\] parts: \(graphics: a mark lost in the third part\|the stop is the third part's cut\)" test_agc_submit_m40.log); \
	all=$$(grep -c '^\[bad\]' test_agc_submit_m40.log); \
	if [ $$lost -ne 2 ] || [ $$all -ne 7 ]; then echo "[bad] slot mutation 1 (m40): $$lost bad of the lost mark's 2, $$all bad in all of 7"; exit 1; fi; \
	if [ $$status -eq 0 ] || [ $$bad -ne 2 ] || [ $$gates -ne 3 ]; then echo "[bad] slot mutation 1 (m40): the gates' and the flip's slots in a later part not seen ($$gates bad of 3)"; exit 1; fi; \
	if [ $$status -eq 0 ] || [ $$bad -ne 2 ]; then echo "[bad] slot mutation 1 (m40): the test did not see the slots numbered by the buffer ($$bad bad)"; exit 1; fi; \
	echo "[agcsubmit] slot mutation 1 (m40, slots by the buffer's cut): $$all bad, failed as it must"
	@# AGC_CUTS_MUTATION=1 (m50): the registers' checks of the eight compute buffers of more than one job
	@# (63 and 300 cuts, the board probe's 100, the three saved ones, the two of a flush); 2 (m51): the call's words of the two
	@# graphics buffers past the limit whose words are checked (96 and 300 cuts); 3 (m52): the title's reuse
	@# at an event; 4 (m53): the four writes made after the hand-over; 5 (m54): the thirteen stops in a called
	@# run; 6 (m55): the report without the lock; 7 (m56): the two packets a dispatch wrote and the flush in a
	@# COND_EXEC's range; 8 (m57): the stops of the two packets past the four and of the six forms of an
	@# EVENT_WRITE or a wait; 10 (m59): those six. Each its own checks and no other
	@for m in "50|8|\(compute: [0-9]* cuts: the registers\|the probe's 100 events\|\(saved\|flush\): .*: the registers at each\)" \
	"51|2|graphics: [0-9]* cuts: each call" "52|1|saved: the title rewrites" \
	"53|4|\(saved: the buffer writes the array\|saved: another queue writes\|flush: .*: the registers at each\)" "54|13|called: " "55|1|report: without the lock" \
	"56|3|flush: " "57|8|called: the packet \(COND_WRITE\|DRAW_INDEX_MULTI_INST\|EVENT_WRITE\|WAIT_REG_MEM\)" \
	"59|6|called: the packet \(EVENT_WRITE\|WAIT_REG_MEM\)"; do \
	n=$${m%%|*}; pat=$${m#*|}; want=$${pat%%|*}; pat=$${pat#*|}; \
	$(call CASE_ONLY,test_agc_submit_m$$n,cuts,test_agc_submit_m$$n.log) bad=$$(grep -c "^\[bad\] cuts: $$pat" test_agc_submit_m$$n.log); \
	all=$$(grep -c '^\[bad\]' test_agc_submit_m$$n.log); \
	if [ $$status -eq 0 ] || [ $$bad -ne $$want ] || [ $$all -ne $$want ]; then echo "[bad] cuts mutation m$$n: $$bad of $$want checks naming it, $$all bad in all"; exit 1; fi; \
	echo "[agcsubmit] cuts mutation m$$n: $$bad bad, its own check alone, failed as it must"; done
	@# 9 (m58): the register packet and the jump behind a nested COND_EXEC, one check in each group
	@$(call CASE_ONLY,test_agc_submit_m58,cuts jumps,test_agc_submit_m58.log) bad=$$(grep -c '^\[bad\] .*nested COND_EXEC' test_agc_submit_m58.log); \
	all=$$(grep -c '^\[bad\]' test_agc_submit_m58.log); \
	if [ $$status -eq 0 ] || [ $$bad -ne 2 ] || [ $$all -ne 2 ]; then echo "[bad] cuts mutation m58: $$bad of 2 checks naming it, $$all bad in all"; exit 1; fi; \
	echo "[agcsubmit] cuts mutation m58: $$bad bad, its own checks alone, failed as it must"
	@# AGC_SLOT_MUTATION=2 (m41): the serial in every part; the mark lost in the third part must read as
	@# reached (the expect of its stop, 1), and the two gates open with one value (1)
	@$(call CASE_ONLY,test_agc_submit_m41,parts,test_agc_submit_m41.log) bad=$$(grep -c '^\[bad\] parts: graphics: a mark lost in the third part' test_agc_submit_m41.log); \
	gates=$$(grep -c '^\[bad\] parts: gates: each part' test_agc_submit_m41.log); \
	if [ $$status -eq 0 ] || [ $$gates -ne 1 ]; then echo "[bad] slot mutation 2 (m41): the gates opened with one value in two parts not seen ($$gates bad)"; exit 1; fi; \
	if [ $$status -eq 0 ] || [ $$bad -ne 1 ]; then echo "[bad] slot mutation 2 (m41): the test did not see a slot read as reached with an earlier part's value ($$bad bad)"; exit 1; fi; \
	echo "[agcsubmit] slot mutation 2 (m41, the serial in every part): $$bad bad, failed as it must"
	@# AGC_STOPDUMP_MUTATION=9 (m42): no narrowed window pass; the "stop dump narrowed window" check (1) must fail
	@$(call CASE_ONLY,test_agc_submit_m42,sd_window,test_agc_submit_m42.log) bad=$$(grep -c '^\[bad\] stop dump narrowed window' test_agc_submit_m42.log); \
	if [ $$status -eq 0 ] || [ $$bad -ne 1 ]; then echo "[bad] stop dump mutation 9 (m42): the test did not see the narrowed pass missing ($$bad bad)"; exit 1; fi; \
	echo "[agcsubmit] stop dump mutation 9 (m42, no narrowed pass): $$bad bad, failed as it must"
	@# AGC_SETBASE_MUTATION=1 (m43): one indirect base for both shader types; the walk's two "after only
	@# a ...-type SET_BASE stops" checks (2) and the stop dump window's arguments check (1) must fail
	@$(call CASE_ONLY,test_agc_submit_m43,compute sd_window,test_agc_submit_m43.log) bad=$$(grep -c '^\[bad\] compute: a \(graphics DISPATCH_INDIRECT after only a graphics-type\|DRAW_INDIRECT after only a compute-type\) SET_BASE stops' test_agc_submit_m43.log); \
	win=$$(grep -c '^\[bad\] stop dump window: the window.s two programs' test_agc_submit_m43.log); \
	if [ $$status -eq 0 ] || [ $$bad -ne 2 ] || [ $$win -ne 1 ]; then echo "[bad] setbase mutation 1 (m43): one base not seen ($$bad walk, $$win dump)"; exit 1; fi; \
	echo "[agcsubmit] setbase mutation 1 (m43, one base): $$bad walk and $$win dump bad, failed as it must"
	@# AGC_STOPDUMP_MUTATION=10 (m44): the window's files fsynced one by one; the "one fsync ... one syncfs" check (1) must fail
	@$(call CASE_ONLY,test_agc_submit_m44,sd_window,test_agc_submit_m44.log) bad=$$(grep -c '^\[bad\] stop dump window: one fsync' test_agc_submit_m44.log); \
	if [ $$status -eq 0 ] || [ $$bad -ne 1 ]; then echo "[bad] stop dump mutation 10 (m44): the window's fsyncs not seen ($$bad bad)"; exit 1; fi; \
	echo "[agcsubmit] stop dump mutation 10 (m44, the window fsynced per file): $$bad bad, failed as it must"
	@# AGC_WAITOP_MUTATION=1 (m45): no stop for operation bits; the six "wait operation:" checks must fail
	@$(call CASE_ONLY,test_agc_submit_m45,wa,test_agc_submit_m45.log) bad=$$(grep -c '^\[bad\] wait operation: ' test_agc_submit_m45.log); \
	if [ $$status -eq 0 ] || [ $$bad -ne 6 ]; then echo "[bad] wait operation mutation 1 (m45): the missing stop not seen ($$bad bad)"; exit 1; fi; \
	echo "[agcsubmit] wait operation mutation 1 (m45, no stop for operation bits): $$bad bad, failed as it must"
	@# AGC_NOW_MUTATION=1: now_of's buffers at 32 bytes; the "now unreadable:" check (1) must fail
	@$(call CASE_ONLY,test_agc_submit_m32,compute,test_agc_submit_m32.log) bad=$$(grep -c '^\[bad\] now unreadable: ' test_agc_submit_m32.log); \
	if [ $$status -eq 0 ] || [ $$bad -ne 1 ]; then echo "[bad] now mutation 1: the test did not see the text cut ($$bad bad)"; exit 1; fi; \
	echo "[agcsubmit] now mutation 1 (32-byte buffers): $$bad bad, failed as it must"
	@# AGC_NOP_DRAWS_MUTATION=1 (m36): ARIEL_AGC_NOP_DRAWS leaves the draws' headers; the two "nop draws:" checks
	@# that want a NOP must fail
	@$(call CASE_ONLY,test_agc_submit_m36,context,test_agc_submit_m36.log) bad=$$(grep -c '^\[bad\] nop draws: ' test_agc_submit_m36.log); \
	if [ $$status -eq 0 ] || [ $$bad -ne 2 ]; then echo "[bad] nop draws mutation (m36): the test did not see the draws left in place ($$bad bad)"; exit 1; fi; \
	echo "[agcsubmit] nop draws mutation (m36, the draws left in place): $$bad bad, failed as it must"
	@# AGC_NOP_WORK_MUTATION=1 (m47), the dispatches left, and 2 (m48), the jump targets left: the "nop work: a ..."
	@# checks (3: the graphics buffer, the same handed over twice, the compute buffer) must fail
	@for m in 47 48; do \
	$(call CASE_ONLY,test_agc_submit_m$$m,nop_work,test_agc_submit_m$$m.log) bad=$$(grep -c '^\[bad\] nop work: a ' test_agc_submit_m$$m.log); \
	if [ $$status -eq 0 ] || [ $$bad -ne 3 ]; then echo "[bad] nop work mutation (m$$m): the test did not see the work left in place ($$bad bad)"; exit 1; fi; \
	echo "[agcsubmit] nop work mutation (m$$m): $$bad bad, failed as it must"; done
	@# AGC_NOP_WORK_MUTATION=3 (m49), no comparison: the 24 "nop work: changed: " checks (12 on each queue) must fail
	@# (anywhere in a line: a child its alarm ends can leave half a line before the [bad])
	@$(call CASE_ONLY,test_agc_submit_m49,nop_work,test_agc_submit_m49.log) bad=$$(grep -c '\[bad\] nop work: changed: ' test_agc_submit_m49.log); \
	if [ $$status -eq 0 ] || [ $$bad -ne 24 ]; then echo "[bad] nop work mutation (m49): the test did not see the comparison left out ($$bad bad)"; exit 1; fi; \
	echo "[agcsubmit] nop work mutation (m49, no comparison): $$bad bad, failed as it must"
	@# AGC_REZ_MUTATION=1 (m37): RE_Z left in the title's array; the two "rez: " value checks must fail
	@$(call CASE_ONLY,test_agc_submit_m37,context,test_agc_submit_m37.log) bad=$$(grep -c '^\[bad\] rez: ' test_agc_submit_m37.log); \
	if [ $$status -eq 0 ] || [ $$bad -ne 2 ]; then echo "[bad] rez mutation (m37): the test did not see RE_Z left in place ($$bad bad)"; exit 1; fi; \
	echo "[agcsubmit] rez mutation (m37, RE_Z left in place): $$bad bad, failed as it must"
	@# AGC_WB_MUTATION=1: no GL2 write-back job while a hold misses; the three "reaches the GPU" write-back checks must fail
	@$(call CASE_ONLY,test_agc_submit_m7,wb,test_agc_submit_m7.log) bad=$$(grep -c '^\[bad\] write-back: .*reaches the GPU' test_agc_submit_m7.log); \
	if [ $$status -eq 0 ] || [ $$bad -ne 3 ]; then echo "[bad] write-back mutation 1: the test did not see the label left hidden"; exit 1; fi; \
	echo "[agcsubmit] write-back mutation 1 (no write-back job): $$bad bad, failed as it must"
	@# AGC_WB_MUTATION=2: the write-back on the held queue's own context (amendment 3's path), not the system's own VM;
	@# the five "write-back VM:" checks must fail
	@$(call CASE_ONLY,test_agc_submit_m8,wb_vm,test_agc_submit_m8.log) bad=$$(grep -c '^\[bad\] write-back VM: ' test_agc_submit_m8.log); \
	if [ $$status -eq 0 ] || [ $$bad -ne 5 ]; then echo "[bad] write-back mutation 2: the test did not see the write-back on the title's VM ($$bad bad)"; exit 1; fi; \
	echo "[agcsubmit] write-back mutation 2 (on the held queue's own context): $$bad bad, failed as it must"
	@# AGC_STOP_MUTATION 1-8: each stop-settle control fails its own "stop settle:" checks (number:bad wanted:case groups)
	@for m in 9:12:stop_settle+stop_kernel 10:2:stop_settle 11:1:stop_settle 12:1:stop_settle 13:6:stop_kernel 14:1:stop_kernel 15:1:stop_settle 16:1:stop_kernel; do \
	n=$${m%%:*}; want=$${m#*:}; want=$${want%%:*}; grp=$$(echo $${m##*:} | tr + " "); \
	$(call CASE_ONLY,test_agc_submit_m$$n,$$grp,test_agc_submit_m$$n.log) \
	bad=$$(grep -c '^\[bad\] stop settle:' test_agc_submit_m$$n.log); \
	if [ $$status -eq 0 ] || [ $$bad -ne $$want ]; then echo "[bad] stop settle mutation $$((n - 8)): $$bad bad, want $$want"; exit 1; fi; \
	echo "[agcsubmit] stop settle mutation $$((n - 8)): $$bad bad, failed as it must"; done
	@# AGC_HELD_MUTATION 1-7: each control of the settle's early end fails its own check (number:the check)
	@for m in "60:cut at its wait, the first part's fence signaled" "61:a graphics job in flight releases it" \
	"62:the value left in the GL2" "63:cut at its wait, the first part still running" \
	"64:a write-back being handed over" "65:a write-back on the queue's own context, no job before" \
	"66:the value shown at the second write-back's end"; do n=$${m%%:*}; want=$${m#*:}; \
	$(call CASE_ONLY,test_agc_submit_m$$n,held_settle,test_agc_submit_m$$n.log) \
	bad=$$(grep -c "^\[bad\] held settle: $$want" test_agc_submit_m$$n.log); \
	if [ $$status -eq 0 ] || [ $$bad -ne 1 ]; then echo "[bad] held settle mutation $$((n - 59)): not seen by \"$$want\""; exit 1; fi; \
	echo "[agcsubmit] held settle mutation $$((n - 59)): \"$$want\" failed as it must"; done
	@$(check_end)

.check/agc-shader.ok:
	@$(check_begin)
	./test_agc_shader > test_agc_shader.log; status=$$?; grep -v '^\[call\]' test_agc_shader.log; exit $$status
	@# AGC_DUMP_MUTATION=1: --dump-shaders writes the relocated header; both "header as passed" checks must fail
	@./test_agc_shader_m1 > test_agc_shader_m1.log; status=$$?; bad=$$(grep -c '^\[bad\] dump: t[23] .hdr is the header as passed' test_agc_shader_m1.log); \
	if [ $$status -eq 0 ] || [ $$bad -ne 2 ]; then echo "[bad] shader dump mutation 1: the test did not see the relocated header dumped"; exit 1; fi; \
	echo "[agc_shader] shader dump mutation 1 (the relocated header dumped): $$bad bad, failed as it must"
	@# the GFX10 VERT_GRP_SIZE rule's line: once per distinct (old, new) pair; title F's pair is made three times
	@n=$$(grep -c '^\[agc\] GE_CNTL 0x8040 -> 0x7640: VERT_GRP_SIZE = ES_VERTS_PER_SUBGRP - 5, the GFX10 rule' test_agc_shader.log); \
	if [ $$n -ne 1 ]; then echo "[bad] vert grp: title F's rewrite logged $$n times, want 1"; exit 1; fi
	@# AGC_VERT_GRP_MUTATION=1 (m35): GE_CNTL left as the shader has it; the "vert grp:" checks of the rewritten
	@# values (3 rows x value and count, the second call, sceAgcLinkShaders: 8) must fail
	@./test_agc_shader_m35 > test_agc_shader_m35.log; status=$$?; bad=$$(grep -c '^\[bad\] vert grp: ' test_agc_shader_m35.log); \
	if [ $$status -eq 0 ] || [ $$bad -ne 8 ]; then echo "[bad] vert grp mutation (m35): the test did not see GE_CNTL left unchanged ($$bad bad)"; exit 1; fi; \
	echo "[agc_shader] vert grp mutation (m35, GE_CNTL left unchanged): $$bad bad, failed as it must"
	@# the result lines: the first 8 fusions and the first 8 refusals, no more (the test makes more of both)
	@n=$$(grep -c '^\[agc\] fusion [0-7]: types \(4 + 6 -> 2\|5 + 7 -> 3\), front code .*, scratch [0-9]* dwords$$' test_agc_shader.log); \
	r=$$(grep -c '^\[agc\] fusion refused [0-7]: sceAgc.*, types [0-9] + [0-9]: ' test_agc_shader.log); \
	a=$$(grep -c '^\[agc\] fusion ' test_agc_shader.log); \
	if [ $$n -ne 8 ] || [ $$r -ne 8 ] || [ $$a -ne 16 ]; then echo "[bad] fusion log: $$n fusions and $$r refusals in $$a lines, want 8 and 8 in 16"; exit 1; fi
	@# AGC_SHADER_MUTATION=1..33: each breaks one rule of research/clean-room/av-agc.md or agc-shader-facts.md; the check named must fail
	@for m in 1 2 3 4 5 6 7 8 9 10 11 12 13 14 15 16 17 18 19 20 21 22 23 24 25 26 27 28 29 30 31 32 33; do case $$m in \
	1) w='oversubscription, wave32, the primitives are the larger: GE_PC_ALLOC' ;; \
	2) w='oversubscription, wave64, 3 halved to 1: GE_PC_ALLOC' ;; \
	3) w='oversubscription, wave64, 1 halved to 0, still one wave: GE_PC_ALLOC' ;; \
	4) w='interpolant, _10000: 32 bits, the first of two outputs' ;; \
	5) w='interpolant, _10000: 32 bits, custom: the default and the slot' ;; \
	6) w='interpolant, _10000: the low half alone, both produced' ;; \
	7) w='interpolant, _10000: the high half alone, both produced, flat' ;; \
	8) w='interpolant, _10000: the low half alone, both produced' ;; \
	9) w='interpolant, _10000: 32 bits, unmatched: no flat' ;; \
	10) w='update interpolants: no tail' ;; \
	11) w='link: a compute shader as the pixel shader refused' ;; \
	12) w='link: a reserved pointer refused' ;; \
	13) w='link, a pixel shader: context.2-33. the _0100 mapping' ;; \
	14) w='fuse geometry 2: RSRC1_GS' ;; \
	15) w='fuse geometry 2: USER_SGPR and its MSB the front half.s' ;; \
	16) w='fuse geometry 2: OC_LDS_EN the front half.s' ;; \
	17) w='fuse geometry: RSRC2_GS' ;; \
	18) w='fuse geometry: PGM_LO_ES and MEM_BASE are the front half.s code' ;; \
	19) w='fuse geometry: user data null' ;; \
	20) w='fuse geometry 2: the larger scratch' ;; \
	21) w='fuse geometry: wave sizes differ -> 0x8a6c0008' ;; \
	22) w='type 5: no program register written' ;; \
	23) w='fuse hull, the front.s USER_SGPR smaller: RSRC2_HS' ;; \
	24) w='an output count without a table stops with no inputs too' ;; \
	25) w='fuse geometry: a front half alone with SCRATCH_EN stops' ;; \
	26) w='fuse hull: a front half alone with SCRATCH_EN stops' ;; \
	27) w='fuse hull: scratch 12 and 5, the larger' ;; \
	28) w='gs prim payload: a repeated register, the last write is 2' ;; \
	29) w='hull: GS_EN only in the hull.s stages stops' ;; \
	30) w='create: primitive type 8 stops' ;; \
	31) w='update prim state: the whole 6-bit field of cx' ;; \
	32) w='first form, hull: user data the front half.s' ;; \
	33) w='rect list: create with PRIMGEN_EN: the output is rectangles' ;; \
	esac; ./test_agc_shader_r$$m > test_agc_shader_r.log; status=$$?; bad=$$(grep -c "^\[bad\] $$w" test_agc_shader_r.log); \
	if [ $$status -eq 0 ] || [ $$bad -eq 0 ]; then echo "[bad] agc_shader rule mutation $$m: the test did not see it ($$w)"; exit 1; fi; \
	echo "[agc_shader] rule mutation $$m: failed as it must ($$w)"; done
	@$(check_end)

.check/ajm.ok:
	@$(check_begin)
	./test_ajm > test_ajm.log; status=$$?; grep -v '^\[call\]' test_ajm.log; exit $$status
	@# the jobs' own numbers on the log (sdk/PROPOSAL-ajm-atrac9.md, plan step 1): an ATRAC9 initialize job's
	@# parameter bytes and a run job's buffer sizes and answer, as the test gave them
	@grep -q '^\[ajm\] job: instance 0x[0-9a-f]* (codec 1, flags 0x1088) initialize, 8 parameter bytes: fe 70 15 d0 00 00 00 00, sideband 8 bytes$$' test_ajm.log && \
	grep -q '^\[ajm\] job: instance 0x[0-9a-f]* (codec 1, flags 0x1010) run, job flags 0x800000000000, 1 inputs of 2400 bytes (2400), 1 outputs of 6144 bytes (6144), sideband 24 bytes$$' test_ajm.log && \
	grep -q '^\[ajm\] job: instance 0x[0-9a-f]* run: 2400 input bytes, 6144 bytes of room -> result 0x18, 6 frames, consumed 2400, produced 6144, 1536 samples since the reset$$' test_ajm.log || \
	{ echo "[bad] test_ajm.log: the jobs' log lines are not the test's numbers"; exit 1; }; echo "[ajm] the jobs' log lines carry the test's numbers"
	@# the ATRAC9 controls (AJM_MUTANTS above, m9 in its own exact-count block below): each broken build
	@# must fail the test on a check that is not one of the test's own controls (those print "[bad] control"
	@# when they work)
	@for m in $(filter-out test_ajm_m9,$(AJM_MUTANTS)); do ./$$m > test_ajm_m.log; status=$$?; bad=$$(grep '^\[bad\]' test_ajm_m.log | grep -vc '^\[bad\] control'); \
	if [ $$status -eq 0 ] || [ $$bad -eq 0 ]; then echo "[bad] $$m: the test did not see the broken library"; exit 1; fi; \
	echo "[ajm] control $$m: $$bad bad, failed as it must"; done
	@# m9 (vibration back to LibAtrac9, whose guard 1 refuses it): exactly the vibration checks fail
	@./test_ajm_m9 > test_ajm_m.log; status=$$?; bad=$$(grep '^\[bad\]' test_ajm_m.log | grep -vc '^\[bad\] control'); \
	vib=$$(grep -c '^\[bad\] vibration' test_ajm_m.log); \
	if [ $$status -eq 0 ] || [ $$vib -ne 24 ] || [ $$bad -ne $$vib ]; then \
	echo "[bad] test_ajm_m9: $$vib vibration checks failed of $$bad bad, want 24 of 24"; exit 1; fi; \
	echo "[ajm] control test_ajm_m9 (vibration sent to LibAtrac9): $$vib vibration checks failed, as they must"
	@$(check_end)

.check/acm.ok:
	@$(check_begin)
	./test_acm > test_acm.log; status=$$?; grep -v '^\[call\]' test_acm.log; exit $$status
	@$(check_end)

.check/audio-out2.ok:
	@$(check_begin)
	./test_audio_out2 > test_audio_out2.log; status=$$?; grep -v '^\[call\]' test_audio_out2.log; exit $$status
	@./test_audio_out2_m1 > test_audio_out2_m.log; status=$$?; bad=$$(grep -c '^\[bad\] A1: GetSpeakerInfo' test_audio_out2_m.log); \
	if [ $$status -eq 0 ] || [ $$bad -eq 0 ]; then echo "[bad] audio_out2 mutation 1 (the report's arguments before the initialisation) was not caught"; exit 1; fi; \
	echo "[audioout2] mutation 1 (the report's arguments before the initialisation): $$bad bad, failed as it must"
	@for m in 2:handles 3:side; do ./test_audio_out2_m$${m%%:*} > test_audio_out2_m.log; status=$$?; bad=$$(grep -c "^\[bad\] title I: .*$${m#*:}" test_audio_out2_m.log); \
	if [ $$status -eq 0 ] || [ $$bad -eq 0 ]; then echo "[bad] audio_out2 mutation $$m was not caught"; exit 1; fi; \
	echo "[audioout2] mutation $$m: $$bad bad, failed as it must"; done
	@$(check_end)

.check/audio-out.ok:
	@$(check_begin)
	./test_audio_out > test_audio_out.log; status=$$?; grep -v '^\[call\]' test_audio_out.log; exit $$status
	@./test_audio_out_m1 > test_audio_out_m.log; status=$$?; bad=$$(grep -c '^\[bad\] pad speaker: the default mix level' test_audio_out_m.log); \
	if [ $$status -eq 0 ] || [ $$bad -eq 0 ]; then echo "[bad] audio_out mutation 1 (the pad speaker's default level) was not caught"; exit 1; fi; \
	echo "[audioout] mutation 1 (the pad speaker's default level): $$bad bad, failed as it must"
	@$(check_end)

.check/audio-in.ok:
	@$(check_begin)
	./test_audio_in > test_audio_in.log; status=$$?; grep -v '^\[call\]' test_audio_in.log; exit $$status
	@for c in '1:HqOpen: other arguments stop' "2:HqOpen: the ports are Open's" "3:HqOpen: title I's thread" \
	'4:IsPadEmbeddedMic: 0 on an open port' '5:IsPadEmbeddedMic: 0 on an open port'; do \
	./test_audio_in_m$${c%%:*} > test_audio_in_m.log; status=$$?; \
	if [ $$status -ne 1 ] || [ "$$(grep -c '^\[bad\]' test_audio_in_m.log)" -ne 1 ] || ! grep -qF "[bad] $${c#*:}" test_audio_in_m.log; then echo "[bad] audio_in mutation $${c%%:*}: not seen by its own check alone"; exit 1; fi; \
	echo "[audioin] mutation $${c%%:*} ($${c#*:}): failed as it must"; done
	@$(check_end)

.check/convert-keycode.ok:
	@$(check_begin)
	./test_convert_keycode > test_convert_keycode.log; status=$$?; grep -v '^\[call\]' test_convert_keycode.log; exit $$status
	@$(check_end)

.check/rtc.ok:
	@$(check_begin)
	./test_rtc > test_rtc.log; status=$$?; grep -v '^\[call\]' test_rtc.log; exit $$status
	@$(check_end)

.check/unwind.ok:
	@$(check_begin)
	./test_unwind > test_unwind.log; status=$$?; grep -v '^\[call\]' test_unwind.log; exit $$status
	@$(check_end)

.check/json2.ok:
	@$(check_begin)
	./test_json2 > test_json2.log; status=$$?; grep -v '^\[call\]' test_json2.log; exit $$status
	@$(check_end)

# each mutant must fail, and only in its own row's checks
.check/json2-title-i.ok:
	@$(check_begin)
	./test_json2_title_i > test_json2_title_i.log; status=$$?; grep -v '^\[call\]' test_json2_title_i.log; exit $$status
	@for c in '1:global callback' '2:initialize(InitParameter)' '3:set(double)' '4:Value(const Value &)' '5:referValue(key)' '6:toString' '7:Array::iterator'; do \
	./test_json2_title_i_m$${c%%:*} > test_json2_title_i_m.log; status=$$?; \
	if [ $$status -ne 1 ] || ! grep -qF "[bad] $${c#*:}" test_json2_title_i_m.log || grep '^\[bad\]' test_json2_title_i_m.log | grep -qvF "[bad] $${c#*:}"; then echo "[bad] json2 mutation $${c%%:*}: not seen by its own checks alone"; exit 1; fi; \
	echo "[json2-title-i] mutation $${c%%:*} ($${c#*:}): failed as it must"; done
	@$(check_end)

.check/rudp.ok:
	@$(check_begin)
	./test_rudp > test_rudp.log; status=$$?; grep -v '^\[call\]' test_rudp.log; exit $$status
	@for c in '1:a second Init stops' '2:the handler is kept' '3:a second EnableInternalIOThread stops'; do \
	./test_rudp_m$${c%%:*} > test_rudp_m.log; status=$$?; \
	if [ $$status -ne 1 ] || [ "$$(grep -c '^\[bad\]' test_rudp_m.log)" -ne 1 ] || ! grep -qF "[bad] $${c#*:}" test_rudp_m.log; then echo "[bad] rudp mutation $${c%%:*}: not seen by its own check alone"; exit 1; fi; \
	echo "[rudp] mutation $${c%%:*} ($${c#*:}): failed as it must"; done
	@$(check_end)

.check/job-manager.ok:
	@$(check_begin)
	./test_job_manager > test_job_manager.log; status=$$?; grep -v '^\[call\]\|^\[thread\]' test_job_manager.log; exit $$status
	@for c in '1:a barrier holds the jobs after it' '2:the wait returns after the jobs' '3:every element runs once'; do \
	./test_job_manager_m$${c%%:*} > test_job_manager_m.log; status=$$?; \
	if [ $$status -ne 1 ] || [ "$$(grep -c '^\[bad\]' test_job_manager_m.log)" -ne 1 ] || ! grep -qF "[bad] $${c#*:}" test_job_manager_m.log; then echo "[bad] job manager mutation $${c%%:*}: not seen by its own check alone"; exit 1; fi; \
	echo "[job-manager] mutation $${c%%:*} ($${c#*:}): failed as it must"; done
	@$(check_end)

.check/font.ok:
	@$(check_begin)
	./test_font > test_font.log; status=$$?; grep -v '^\[call\]' test_font.log; exit $$status
	@for c in '1:the interface at +0x18' '2:the library is one block of the title'"'"'s interface' '3:the descriptor from +0x28 is untouched'; do \
	./test_font_m$${c%%:*} > test_font_m.log; status=$$?; \
	if [ $$status -ne 1 ] || [ "$$(grep -c '^\[bad\]' test_font_m.log)" -ne 1 ] || ! grep -qF "[bad] $${c#*:}" test_font_m.log; then echo "[bad] font mutation $${c%%:*}: not seen by its own check alone"; exit 1; fi; \
	echo "[font] mutation $${c%%:*} ($${c#*:}): failed as it must"; done
	@$(check_end)

.check/font-open.ok: $(FONT_DIR)/.fetched
.check/font-open.ok:
	@$(check_begin)
	ARIEL_FONTS=$(FONT_DIR) ./test_font_open > test_font_open.log; status=$$?; grep -v '^\[call\]' test_font_open.log; exit $$status
	@for c in '1:8:the Arabic letter alef' '2:1:a system font with one byte changed stops' '3:1:a 17th external font stops' '4:1:the closed sets are freed, their faces too' '5:10:the weight of' '6:1:a CJK font asked for while the system writes its fonts is waited for'; do m=$${c%%:*}; c=$${c#*:}; n=$${c%%:*}; \
	ARIEL_FONTS=$(FONT_DIR) ./test_font_open_m$$m > test_font_open_m.log; status=$$?; \
	if [ $$status -ne 1 ] || [ "$$(grep -c '^\[bad\]' test_font_open_m.log)" -ne $$n ] || [ "$$(grep '^\[bad\]' test_font_open_m.log | grep -cF "$${c#*:}")" -ne $$n ]; then echo "[bad] font open mutation $$m: not seen by its own check alone"; exit 1; fi; \
	echo "[font] open mutation $$m ($${c#*:}): failed as it must"; done
	@$(check_end)

.check/font-metrics.ok: $(FONT_DIR)/.fetched
.check/font-metrics.ok:
	@$(check_begin)
	ARIEL_FONTS=$(FONT_DIR) ./test_font_metrics > test_font_metrics.log; status=$$?; grep -v '^\[call\]' test_font_metrics.log; exit $$status
	@for c in '1:7:, in pixels' '2:1:the top bearing' '3:1:the baseline' "4:2:the glyph's " "5:1:the drawing's scale is the metrics'" '6:1:threads over a shared face'; do m=$${c%%:*}; c=$${c#*:}; n=$${c%%:*}; \
	ARIEL_FONTS=$(FONT_DIR) ./test_font_metrics_m$$m > test_font_metrics_m.log; status=$$?; \
	if [ $$status -ne 1 ] || [ "$$(grep -c '^\[bad\]' test_font_metrics_m.log)" -ne $$n ] || [ "$$(grep '^\[bad\]' test_font_metrics_m.log | grep -cF "$${c#*:}")" -ne $$n ]; then echo "[bad] font metrics mutation $$m: not seen by its own checks alone"; exit 1; fi; \
	echo "[font] metrics mutation $$m ($${c#*:}): failed as it must"; done
	@$(check_end)

.check/font-draw.ok: $(FONT_DIR)/.fetched
.check/font-draw.ok:
	@$(check_begin)
	ARIEL_FONTS=$(FONT_DIR) ./test_font_draw > test_font_draw.log; status=$$?; grep -v '^\[call\]\|^\[stop\]' test_font_draw.log; exit $$status
	@for c in '1:8:the coverage against' '2:1:no byte outside the surface' '3:3:w apart from h' '4:2:two glyphs in one pixel' '5:1:threads draw' '6:3:at a fraction of a pixel'; do m=$${c%%:*}; c=$${c#*:}; n=$${c%%:*}; \
	ARIEL_FONTS=$(FONT_DIR) ./test_font_draw_m$$m > test_font_draw_m.log; status=$$?; \
	if [ $$status -ne 1 ] || [ "$$(grep -c '^\[bad\]' test_font_draw_m.log)" -ne $$n ] || [ "$$(grep '^\[bad\]' test_font_draw_m.log | grep -cF "$${c#*:}")" -ne $$n ]; then echo "[bad] font draw mutation $$m: not seen by its own checks alone"; exit 1; fi; \
	echo "[font] draw mutation $$m ($${c#*:}): failed as it must"; done
	@$(check_end)

.check/net.ok:
	@$(check_begin)
	./test_net > test_net.log; status=$$?; grep -v '^\[call\]' test_net.log; exit $$status
	@for m in 1 2 3 4; do ./test_net_m$$m webapi2 > test_net_m.log; status=$$?; bad=$$(grep -c '^\[bad\]' test_net_m.log); \
	if [ $$status -eq 0 ] || [ $$bad -eq 0 ]; then echo "[bad] webapi2 mutation $$m: the test did not see the broken library"; exit 1; fi; \
	echo "[webapi2] mutation $$m: $$bad bad, failed as it must"; done
	@for mp in "1:text: ended by VT: answer" "2:text: a space before: answer" "3:text: three parts: errno left alone" "4:text: ntop 198.51.100.23 one byte short: ENOSPC"; do m=$${mp%%:*}; want=$${mp#*:}; \
	./test_net_t$$m text > test_net_m.log; status=$$?; bad=$$(grep -F -c "[bad] $$want" test_net_m.log); \
	if [ $$status -eq 0 ] || [ $$bad -eq 0 ]; then echo "[bad] net text mutation $$m: the check \"$$want\" did not see it"; exit 1; fi; \
	echo "[net text] mutation $$m: \"$$want\" failed as it must"; done
	@./test_net_m5 netctl > test_net_m.log; status=$$?; bad=$$(grep -c '^\[bad\] slots: one event for each callback' test_net_m.log); \
	if [ $$status -eq 0 ] || [ $$bad -ne 1 ]; then echo "[bad] netctl mutation 1: the test did not see a removed callback called"; exit 1; fi; \
	echo "[netctl] mutation 1 (a removed callback still called): failed as it must"
	@./test_net_m6 netctl > test_net_m.log; status=$$?; bad=$$(grep -c '^\[bad\]' test_net_m.log); \
	if [ $$status -eq 0 ] || [ $$bad -ne 1 ] || ! grep -q '^\[bad\] a second Init with no Term stops' test_net_m.log; then echo "[bad] netctl mutation 2: the test did not see a second Init answered"; exit 1; fi; \
	echo "[netctl] mutation 2 (a second Init answered 0): failed as it must"
	@$(check_end)

.check/http.ok:
	@$(check_begin)
	./test_http > test_http.log; status=$$?; grep -v '^\[call\]' test_http.log; exit $$status
	@for m in 1 2; do ./test_http_m$$m escape > test_http_m.log; status=$$?; bad=$$(grep -c '^\[bad\]' test_http_m.log); \
	if [ $$status -eq 0 ] || [ $$bad -eq 0 ]; then echo "[bad] UriEscape mutation $$m: the test did not see the broken library"; exit 1; fi; \
	echo "[http] UriEscape mutation $$m: $$bad bad, failed as it must"; done
	@$(check_end)

.check/http2.ok:
	@$(check_begin)
	./test_http2 > test_http2.log; status=$$?; grep -v '^\[call\]' test_http2.log; exit $$status
	@for m in 1 2 3 4 5; do ./test_http2_m$$m ws > test_http2_m.log; status=$$?; bad=$$(grep -c '^\[bad\]' test_http2_m.log); \
	if [ $$status -eq 0 ] || [ $$bad -eq 0 ]; then echo "[bad] http2 WebSocket mutation $$m: the test did not see the broken library"; exit 1; fi; \
	echo "[http2] WebSocket mutation $$m: $$bad bad, failed as it must"; done
	@for m in 1 2 3 4 5 6 7 8 9 10 11 12 13 14; do ./test_http2_c$$m cookies > test_http2_m.log; status=$$?; bad=$$(grep -c '^\[bad\]' test_http2_m.log); \
	if [ $$status -eq 0 ] || [ $$bad -eq 0 ]; then echo "[bad] http2 cookie mutation $$m: the test did not see the broken store"; exit 1; fi; \
	echo "[http2] cookie mutation $$m: $$bad bad, failed as it must"; done
	@for m in 1 2 3; do ./test_http2_e$$m h2 > test_http2_m.log; status=$$?; bad=$$(grep -c '^\[bad\]' test_http2_m.log); \
	if [ $$status -eq 0 ] || [ $$bad -eq 0 ]; then echo "[bad] http2 engine mutation $$m: the test did not see the broken engine"; exit 1; fi; \
	echo "[http2] engine mutation $$m: $$bad bad, failed as it must"; done
	@$(check_end)

.check/np-game-intent.ok:
	@$(check_begin)
	./test_np_game_intent > test_np_game_intent.log; status=$$?; grep -v '^\[call\]' test_np_game_intent.log; exit $$status
	@$(check_end)

.check/game-update.ok:
	@$(check_begin)
	./test_game_update > test_game_update.log; status=$$?; grep -v '^\[call\]' test_game_update.log; exit $$status
	@$(check_end)

.check/playgo.ok:
	@$(check_begin)
	./test_playgo > test_playgo.log; status=$$?; grep -v '^\[call\]' test_playgo.log; exit $$status
	@$(check_end)

.check/appinstutil.ok:
	@$(check_begin)
	./test_appinstutil > test_appinstutil.log; status=$$?; grep -v '^\[call\]' test_appinstutil.log; exit $$status
	@$(check_end)

.check/voice-qos.ok:
	@$(check_begin)
	./test_voice_qos > test_voice_qos.log; status=$$?; grep -v '^\[call\]' test_voice_qos.log; exit $$status
	@$(check_end)

.check/share.ok:
	@$(check_begin)
	./test_share > test_share.log; status=$$?; grep -v '^\[call\]' test_share.log; exit $$status
	@$(check_end)

.check/game-live-streaming.ok:
	@$(check_begin)
	./test_game_live_streaming > test_game_live_streaming.log; status=$$?; grep -v '^\[call\]' test_game_live_streaming.log; exit $$status
	@$(check_end)

.check/share-play.ok:
	@$(check_begin)
	./test_share_play > test_share_play.log; status=$$?; grep -v '^\[call\]' test_share_play.log; exit $$status
	@$(check_end)

.check/content-export.ok:
	@$(check_begin)
	./test_content_export > test_content_export.log; status=$$?; grep -v '^\[call\]' test_content_export.log; exit $$status
	@$(check_end)

.check/system-gesture.ok:
	@$(check_begin)
	./test_system_gesture > test_system_gesture.log; status=$$?; grep -v '^\[call\]' test_system_gesture.log; exit $$status
	@$(check_end)

.check/np-entitlement-access.ok:
	@$(check_begin)
	./test_np_entitlement_access > test_np_entitlement_access.log; status=$$?; grep -v '^\[call\]' test_np_entitlement_access.log; exit $$status
	@$(check_end)

.check/np-session-signaling.ok:
	@$(check_begin)
	./test_np_session_signaling > test_np_session_signaling.log; status=$$?; grep -v '^\[call\]' test_np_session_signaling.log; exit $$status
	@$(call MUTANT_FAILS,test_np_session_signaling_m1,test_np_session_signaling_m.log,.*an id not given before Terminate,an id given again)
	@$(call MUTANT_FAILS,test_np_session_signaling_m2,test_np_session_signaling_m.log,ActivateUser on an id never given. pointer 1 null: the pointer first,the context checked before the pointers)
	@$(call MUTANT_FAILS,test_np_session_signaling_m3,test_np_session_signaling_m.log,a second context for the same user,a second context for one user)
	@$(call MUTANT_FAILS,test_np_session_signaling_m4,test_np_session_signaling_m.log,a user.s context after Terminate,Terminate leaving the contexts live)
	@$(call MUTANT_FAILS,test_np_session_signaling_m5,test_np_session_signaling_m.log,an eleventh user:,eleven contexts)
	@$(call MUTANT_FAILS,test_np_session_signaling_m6,test_np_session_signaling_m.log,GetLocalNetInfo on a destroyed context,GetLocalNetInfo looking at the context)
	@$(call MUTANT_FAILS,test_np_session_signaling_m7,test_np_session_signaling_m.log,ActivateSession mode 2. option 0:,the session's mode and option not checked)
	@$(call MUTANT_FAILS,test_np_session_signaling_m8,test_np_session_signaling_m.log,.*an id not given before Terminate,the ids counted again after Terminate)
	@$(check_end)

.check/np-uds.ok:
	@$(check_begin)
	./test_np_uds > test_np_uds.log; status=$$?; grep -v '^\[call\]' test_np_uds.log; exit $$status
	@for m in $(NP_UDS_MS); do ./test_np_uds_m$$m > test_np_uds_m.log; status=$$?; bad=$$(grep -c '^\[bad\]' test_np_uds_m.log); \
	if [ $$status -eq 0 ] || [ $$bad -eq 0 ]; then echo "[bad] np_uds mutation $$m: the test did not see the broken library"; exit 1; fi; \
	echo "[np_uds] mutation $$m: $$bad bad, failed as it must"; done
	@$(check_end)

.check/title-options.ok:
	@$(check_begin)
	@python3 -I ../tools/title_options_test.py ./test_title_options
	@for m in $(TITLE_OPTIONS_MS); do python3 -I ../tools/title_options_test.py --mutant $$m ./test_title_options_m$$m || exit 1; done
	@$(check_end)

.check/option-load.ok:
	@$(check_begin)
	@python3 -I ../tools/title_option_load_test.py ./test_option_load ./ariel-run
	@for m in $(OPTION_LOAD_MS); do python3 -I ../tools/title_option_load_test.py --mutant $$m ./test_option_load_m$$m || exit 1; done
	@$(check_end)

.check/np-trophy2.ok:
	@$(check_begin)
	./test_np_trophy2 > test_np_trophy2.log; status=$$?; grep -v '^\[call\]' test_np_trophy2.log; exit $$status
	@for m in $(NP_TROPHY2_MS); do ./test_np_trophy2_m$$m > test_np_trophy2_m.log; status=$$?; bad=$$(grep -c '^\[bad\]' test_np_trophy2_m.log); \
	if [ $$status -eq 0 ] || [ $$bad -eq 0 ]; then echo "[bad] np_trophy2 mutation $$m: the test did not see the broken library"; exit 1; fi; \
	echo "[np_trophy2] mutation $$m: $$bad bad, failed as it must"; done
	@$(check_end)

.check/ime.ok:
	@$(check_begin)
	./test_ime > test_ime.log; status=$$?; grep -v '^\[call\]' test_ime.log; exit $$status
	@$(check_end)

.check/ime-panel.ok:
	@$(check_begin)
	./test_ime_panel > test_ime_panel.log; status=$$?; grep -v '^\[call\]' test_ime_panel.log; exit $$status
	@for m in 1 2 3 4 5 6 7 8 9 10 11 12 13 14 15 16 17 18 19; do ./test_ime_panel_m$$m > test_ime_panel_m.log 2>&1; status=$$?; bad=$$(grep -c '^\[bad\]' test_ime_panel_m.log); \
	if [ $$status -eq 0 ] || [ $$bad -eq 0 ]; then echo "[bad] ime mutation $$m: the test did not see the broken library"; exit 1; fi; \
	echo "[ime_panel] mutation $$m: $$bad bad, failed as it must"; done
	@$(check_end)

.check/signin-dialog.ok:
	@$(check_begin)
	./test_signin_dialog > test_signin_dialog.log; status=$$?; grep -v '^\[call\]' test_signin_dialog.log; exit $$status
	@$(call MUTANT_FAILS,test_signin_dialog_m1,test_signin_dialog_m.log,title E. the result word,the result 0)
	@$(call MUTANT_FAILS,test_signin_dialog_m2,test_signin_dialog_m.log,title E. bytes 4 to 15 not zero,4 bytes of the result written)
	@$(call MUTANT_FAILS,test_signin_dialog_m3,test_signin_dialog_m.log,initialised. GetResult.null.,the argument checked before the status)
	@$(call MUTANT_FAILS,test_signin_dialog_m4,test_signin_dialog_m.log,finished by Open. the status after Terminate,Terminate leaving FINISHED)
	@$(call MUTANT_FAILS,test_signin_dialog_m5,test_signin_dialog_m.log,initialised. the status after Open:,Open leaving INITIALIZED)
	@$(call MUTANT_FAILS,test_signin_dialog_m6,test_signin_dialog_m.log,two threads. rounds,Initialize in two steps)
	@$(call MUTANT_FAILS,test_signin_dialog_m7,test_signin_dialog_m.log,initialised. GetResult:,a result before the dialog is finished)
	@$(call MUTANT_FAILS,test_signin_dialog_m8,test_signin_dialog_m.log,unmapped parameter. Open faults,the parameter not read)
	@$(check_end)

.check/web-browser-dialog.ok:
	@$(check_begin)
	./test_web_browser_dialog > test_web_browser_dialog.log; status=$$?; grep -v '^\[call\]' test_web_browser_dialog.log; exit $$status
	@$(check_end)

.check/np-auth-authorized-app-dialog.ok:
	@$(check_begin)
	./test_np_auth_authorized_app_dialog > test_np_auth_authorized_app_dialog.log; status=$$?; grep -v '^\[call\]' test_np_auth_authorized_app_dialog.log; exit $$status
	@$(check_end)

.check/np-commerce.ok:
	@$(check_begin)
	./test_np_commerce > test_np_commerce.log; status=$$?; grep -v '^\[call\]' test_np_commerce.log; exit $$status
	@for m in 1 2 3 4 5 6 7 8; do ./test_np_commerce_m$$m > test_np_commerce_m.log; status=$$?; bad=$$(grep -c '^\[bad\]' test_np_commerce_m.log); \
	if [ $$status -eq 0 ] || [ $$bad -eq 0 ]; then echo "[bad] np_commerce mutation $$m: the test did not see the broken library"; exit 1; fi; \
	echo "[np_commerce] mutation $$m: $$bad bad, failed as it must"; done
	@$(check_end)

.check/ime-dialog.ok:
	@$(check_begin)
	./test_ime_dialog > test_ime_dialog.log; status=$$?; grep -v '^\[call\]' test_ime_dialog.log; exit $$status
	@for m in 1 2 3 4 5 6 7 8 9 10 11 12 13 14 15 16 17; do case $$m in \
	1) w='I8: .*: the text, its NUL' ;; \
	2) w='I13: cancelled: the buffer kept' ;; \
	3) w='I4: max 2049, the first' ;; \
	4) w='I7: unanswered, every poll' ;; \
	5) w='I14: Abort tells the launcher' ;; \
	6) w='I12: Term tells the launcher' ;; \
	7) w='I5: the enter label' ;; \
	8) w='no ARIEL_DIALOG_FD: Init stops' ;; \
	9) w='end 3, refused: GetStatus stops' ;; \
	10) w='I2: no dialog, GetResult' ;; \
	11) w='I8: .*: the text, its NUL' ;; \
	12) w='I5: units after the NUL' ;; \
	13) w='I4: max 0 and a null buffer' ;; \
	14) w='I8: .*: the reserved bytes' ;; \
	15) w='I9: GetResult takes the answer' ;; \
	16) w="I16: an older request's answer" ;; \
	17) w='I6: answered OK, Init' ;; \
	esac; ./test_ime_dialog_m$$m > test_ime_dialog_m.log; status=$$?; bad=$$(grep -c "^\[bad\] $$w" test_ime_dialog_m.log); \
	if [ $$status -eq 0 ] || [ $$bad -eq 0 ]; then echo "[bad] ime_dialog mutation $$m: the test did not see it ($$w)"; exit 1; fi; \
	echo "[ime_dialog] mutation $$m: failed as it must ($$w)"; done
	@$(check_end)

.check/text-to-speech2.ok:
	@$(check_begin)
	./test_text_to_speech2 > test_text_to_speech2.log; status=$$?; grep -v '^\[call\]' test_text_to_speech2.log; exit $$status
	@for m in 1 2 3 4 5 6 7 8 9 10 11 12 13 14 15 16 17 18 19 20 21 22; do ./test_text_to_speech2_m$$m > test_text_to_speech2_m.log; status=$$?; bad=$$(grep -c '^\[bad\]' test_text_to_speech2_m.log); \
	if [ $$status -eq 0 ] || [ $$bad -eq 0 ]; then echo "[bad] text_to_speech2 mutation $$m: the test did not see the broken library"; exit 1; fi; \
	echo "[text_to_speech2] mutation $$m: $$bad bad, failed as it must"; done
	@$(check_end)

.check/tts2-engine.ok:
	@$(check_begin)
	./test_tts2_engine > test_tts2_engine.log; status=$$?; grep -v '^\[call\]' test_tts2_engine.log; exit $$status
	@for m in $(SPEECH_MS); do ./test_tts2_engine_m$$m > test_tts2_engine_m.log; status=$$?; bad=$$(grep -c '^\[bad\]' test_tts2_engine_m.log); \
	if [ $$status -eq 0 ] || [ $$bad -eq 0 ]; then echo "[bad] speech mutation $$m: the test did not see the broken library"; exit 1; fi; \
	echo "[tts2_engine] speech mutation $$m: $$bad bad, failed as it must"; done
	@$(check_end)

.check/msg-dialog.ok:
	@$(check_begin)
	./test_msg_dialog > test_msg_dialog.log; status=$$?; grep -v '^\[call\]' test_msg_dialog.log; exit $$status
	@for m in $(MSG_DIALOG_MS); do ./test_msg_dialog_m$$m > test_msg_dialog_m.log; status=$$?; bad=$$(grep -c '^\[bad\]' test_msg_dialog_m.log); \
	if [ $$status -eq 0 ] || [ $$bad -eq 0 ]; then echo "[bad] msg_dialog mutation $$m: the test did not see the broken library"; exit 1; fi; \
	echo "[msg_dialog] mutation $$m: $$bad bad, failed as it must"; done
	@$(check_end)

.check/error-dialog.ok:
	@$(check_begin)
	./test_error_dialog > test_error_dialog.log; status=$$?; grep -v '^\[call\]' test_error_dialog.log; exit $$status
	@for m in $(ERROR_DIALOG_MS); do ./test_error_dialog_m$$m > test_error_dialog_m.log; status=$$?; bad=$$(grep -c '^\[bad\]' test_error_dialog_m.log); \
	if [ $$status -eq 0 ] || [ $$bad -eq 0 ]; then echo "[bad] error_dialog mutation $$m: the test did not see the broken library"; exit 1; fi; \
	echo "[error_dialog] mutation $$m: $$bad bad, failed as it must"; done
	@$(check_end)

.check/savedata-dialog.ok:
	@$(check_begin)
	./test_savedata_dialog > test_savedata_dialog.log; status=$$?; grep -v '^\[call\]' test_savedata_dialog.log; exit $$status
	@for m in $(SAVEDATA_DIALOG_MS); do ./test_savedata_dialog_m$$m > test_savedata_dialog_m.log; status=$$?; bad=$$(grep -c '^\[bad\]' test_savedata_dialog_m.log); \
	if [ $$status -eq 0 ] || [ $$bad -eq 0 ]; then echo "[bad] savedata_dialog mutation $$m: the test did not see the broken library"; exit 1; fi; \
	echo "[savedata_dialog] mutation $$m: $$bad bad, failed as it must"; done
	@$(check_end)

.check/np-auth.ok:
	@$(check_begin)
	./test_np_auth > test_np_auth.log; status=$$?; grep -v '^\[call\]' test_np_auth.log; exit $$status
	@for m in 1 2 3 4 5 6 7; do ./test_np_auth_m$$m > test_np_auth_m.log; status=$$?; bad=$$(grep -c '^\[bad\]' test_np_auth_m.log); \
	if [ $$status -eq 0 ] || [ $$bad -eq 0 ]; then echo "[bad] np_auth mutation $$m: the test did not see the broken library"; exit 1; fi; \
	echo "[np_auth] mutation $$m: $$bad bad, failed as it must"; done
	@$(check_end)

.check/tz.ok:
	@$(check_begin)
	./test_tz > test_tz.log; status=$$?; grep -v '^\[call\]' test_tz.log; exit $$status
	@$(check_end)

.check/fps.ok:
	@$(check_begin)
	./test_fps > test_fps.log; status=$$?; cat test_fps.log; exit $$status
	@for m in 1 2; do ./test_fps_m$$m > test_fps_m.log; status=$$?; bad=$$(grep -c '^\[FAIL\]' test_fps_m.log); \
	if [ $$status -ne 3 ] || [ $$bad -eq 0 ]; then echo "[bad] fps mutation $$m: the test did not see it"; exit 1; fi; \
	echo "[fps] mutation $$m: $$bad failed, as it must"; done
	@$(check_end)

.check/kbatch2.ok:
	@$(check_begin)
	./test_kbatch2 > test_kbatch2.log; status=$$?; grep -v '^\[call\]' test_kbatch2.log; exit $$status
	@$(check_end)

.check/kbatch3.ok:
	@$(check_begin)
	./test_kbatch3 > test_kbatch3.log; status=$$?; grep -v '^\[call\]' test_kbatch3.log; exit $$status
	@./test_kbatch3_m1 > test_kbatch3_m.log; status=$$?; bad=$$(grep -c '^\[bad\] .*one serial thread per generation' test_kbatch3_m.log); \
	if [ $$status -eq 0 ] || [ $$bad -eq 0 ]; then echo "[bad] barrier mutation 1 (every released thread serial): the barrier checks did not see it"; exit 1; fi; \
	echo "[kbatch3] barrier mutation 1 (every released thread serial): $$bad bad barrier check(s), failed as it must"
	@for mp in "1:makecontext: the entry is 16-byte aligned" "2:makecontext: the sixth argument" "3:makecontext: the link resumes" "4:makecontext: argc -1 clears the length"; do m=$${mp%%:*}; want=$${mp#*:}; \
	./test_kbatch3_c$$m makecontext > test_kbatch3_m.log; status=$$?; bad=$$(grep -F -c "[bad] $$want" test_kbatch3_m.log); \
	if [ $$status -eq 0 ] || [ $$bad -eq 0 ]; then echo "[bad] makecontext mutation $$m: the check \"$$want\" did not see it"; exit 1; fi; \
	echo "[makecontext] mutation $$m: \"$$want\" failed as it must"; done
	@$(check_end)

.check/fiber.ok:
	@$(check_begin)
	./test_fiber > test_fiber.log; status=$$?; grep -v '^\[call\]' test_fiber.log; exit $$status
	@$(call MUTANT_FAILS,test_fiber_m1 registers,test_fiber_m.log,registers: rbx.*kept by every call,r15 not saved)
	@$(call MUTANT_FAILS,test_fiber_m2 states,test_fiber_m.log,states: two threads that run one fiber,the state taken with a load and a store)
	@$(call MUTANT_FAILS,test_fiber_m3 stops,test_fiber_m.log,stops: a changed check word at Switch,the check word not looked at)
	@$(call MUTANT_FAILS,test_fiber_m4 states,test_fiber_m.log,states: a fiber is offered only once,a fiber offered before it left its stack)
	@$(check_end)

.check/ngs2.ok:
	@$(check_begin)
	./test_ngs2 > test_ngs2.log; status=$$?; grep -v '^\[call\]' test_ngs2.log; exit $$status
	@for mp in "1:7.1 into 5.1: Ls + Lb" "2:mastering gains: the LFE channel" "3:a volume past the ports, then PLAY" \
	"4:two voices patched to each other" "5:exit loop: ended" "6:VAG: a block that follows on" \
	"7:0x40010009 to a custom sampler" "8:a voice patched to itself" "9:no source: output 3 of 1" \
	"10:a refused volume batch applies none" "11:the first non-zero answer" "12:custom submixer: 1 buffer for 2" \
	"13:a gain change over a silent grain" "14:a volume past the ports in the skipped rest" "15:2^60 commands"; do m=$${mp%%:*}; want=$${mp#*:}; \
	./test_ngs2_m$$m > test_ngs2_m.log; status=$$?; bad=$$(grep -F -c "[bad] $$want" test_ngs2_m.log); \
	if [ $$status -eq 0 ] || [ $$bad -eq 0 ]; then echo "[bad] ngs2 mutation $$m: the check \"$$want\" did not see it"; exit 1; fi; \
	echo "[ngs2] mutation $$m: \"$$want\" failed as it must ($$(grep -c '^\[bad\]' test_ngs2_m.log) bad in all)"; done
	@$(check_end)

.check/libc-internal.ok:
	@$(check_begin)
	./test_libc_internal > test_libc_internal.log; status=$$?; grep -v '^\[call\]' test_libc_internal.log; exit $$status
	@for mp in "1:heap: no reason for error 2" "2:heap: a reason for error 1, no number at 0" "3:heap: a name that fills its field" "4:utime set the times"; do m=$${mp%%:*}; want=$${mp#*:}; \
	./test_libc_internal_m$$m > test_libc_internal_m.log; status=$$?; bad=$$(grep -F -c "[bad] $$want" test_libc_internal_m.log); \
	if [ $$status -eq 0 ] || [ $$bad -eq 0 ]; then echo "[bad] libc_internal mutation $$m: the check \"$$want\" did not see it"; exit 1; fi; \
	echo "[libc_internal] mutation $$m: \"$$want\" failed as it must"; done
	@$(check_end)

.check/libc-core.ok:
	@$(check_begin)
	./test_libc_core > test_libc_core.log; status=$$?; grep -v '^\[call\]' test_libc_core.log; exit $$status
	@$(check_end)

.check/libc-heap.ok:
	@$(check_begin)
	./test_libc_heap ./test_libc_heap_mod.so > test_libc_heap.log; status=$$?; grep -v '^\[call\]' test_libc_heap.log; exit $$status
	@for mp in "1:the title's initialiser after both" "2:libSceLibcInternal allocates"; do m=$${mp%%:*}; want=$${mp#*:}; \
	./test_libc_heap_m$$m ./test_libc_heap_mod.so > test_libc_heap_m.log; status=$$?; bad=$$(grep -F -c "[bad] $$want" test_libc_heap_m.log); \
	if [ $$status -eq 0 ] || [ $$bad -eq 0 ]; then echo "[bad] libc_heap mutation $$m: the check \"$$want\" did not see it"; exit 1; fi; \
	echo "[libc_heap] mutation $$m: \"$$want\" failed as it must"; done
	@$(check_end)

.check/stdio.ok:
	@$(check_begin)
	./test_stdio > test_stdio.log; status=$$?; grep -v '^\[call\]' test_stdio.log; exit $$status
	@$(check_end)

.check/ksocket.ok:
	@$(check_begin)
	./test_ksocket > test_ksocket.log; status=$$?; grep -v '^\[call\]' test_ksocket.log; exit $$status
	@$(check_end)

.check/avplayer.ok:
	@$(check_begin)
	./test_avplayer . > test_avplayer.log; status=$$?; grep -v '^\[call\]' test_avplayer.log; exit $$status
	@for m in 1 2; do ./test_avplayer_m$$m . addsource > test_avplayer_m.log; status=$$?; bad=$$(grep -c '^\[bad\]' test_avplayer_m.log); \
	if [ $$status -eq 0 ] || [ $$bad -eq 0 ]; then echo "[bad] AddSource mutation $$m: the test did not see the broken library"; exit 1; fi; \
	echo "[avplayer] AddSource mutation $$m: $$bad bad, failed as it must"; done
	@for m in 3 4; do ./test_avplayer_m$$m . streaminfo > test_avplayer_m.log; status=$$?; bad=$$(grep -c '^\[bad\]' test_avplayer_m.log); \
	if [ $$status -eq 0 ] || [ $$bad -eq 0 ]; then echo "[bad] GetStreamInfo / DisableStream mutation $$m: the test did not see the broken library"; exit 1; fi; \
	echo "[avplayer] GetStreamInfo / DisableStream mutation $$m: $$bad bad, failed as it must"; done
	@for m in 5 6 7; do ./test_avplayer_m$$m . play > test_avplayer_m.log; status=$$?; bad=$$(grep -c '^\[bad\]' test_avplayer_m.log); \
	if [ $$status -eq 0 ] || [ $$bad -eq 0 ]; then echo "[bad] playback mutation $$m: the test did not see the broken library"; exit 1; fi; \
	echo "[avplayer] playback mutation $$m: $$bad bad, failed as it must"; done
	@for m in 8 9; do ./test_avplayer_m$$m . init > test_avplayer_m.log; status=$$?; bad=$$(grep -c '^\[bad\]' test_avplayer_m.log); \
	if [ $$status -eq 0 ] || [ $$bad -eq 0 ]; then echo "[bad] Init / SetTrickSpeed mutation $$m: the test did not see the broken library"; exit 1; fi; \
	echo "[avplayer] Init / SetTrickSpeed mutation $$m: $$bad bad, failed as it must"; done
	@$(check_end)

clean:
	rm -f pkg-mount pkg-check libs/sys_blobs.c cq_probe_blobs.c cq_probe vm_unmap_probe vm_unmap_probe.log label_vis_probe label_vis_probe.log ariel-run test_direct test_submit bench_cpumem bench_gpumem kfd_probe pkg_outer test_pkg_image.log test_kraken.log test_pkg_files.log $(TESTS) test_sync.log test_sync_m1 test_sync_m2 test_sync_m3 test_sync_m4 test_sync_m5 test_sync_m6 test_sync_m.log test_threads.log test_threads_m.log $(THREADS_CANCEL_MUTANTS) test_files.log test_soa.log test_pad.log test_pad_m.log test_pad_sel.log $(PAD_CONTROL_MUTANTS) $(PAD_RULE_MUTANTS) test_user.log test_ksync.log test_ksync_m1 test_ksync_m2 test_ksync_m.log test_agc.log test_agc_m.log $(AGC_CTX_MUTANTS) test_videoout.log test_videoout_sig_m1 test_videoout_sig_m2 test_videoout_2.log test_videoout_flt.log test_videoout_2_flt.log test_videoout_ctl_flt.log test_videoout_diff.log test_vclock.log test_vclock_m.log $(VCLOCK_MUTANTS) test_equeue.log test_savedata.log test_system_service.log test_agc_driver.log test_agc_driver_m2 test_agc_driver_m2.log test_agc_cb.log test_agc_cb_m1 test_agc_cb_m1.log test_agc_submit.log test_agc_submit_m.log test_agc_submit_m1 test_agc_submit_m2.log test_agc_submit_m2 test_agc_submit_m3.log test_agc_submit_m3 test_agc_shader.log test_agc_shader_m1 test_agc_shader_m1.log test_ajm.log test_ajm_m.log $(AJM_MUTANTS) test_acm.log test_audio_out2.log test_audio_out.log test_rtc.log test_unwind.log test_json2.log test_net.log test_net_m.log $(WEBAPI2_MUTANTS) test_http.log test_http2.log test_http2_m.log $(HTTP2_WS_MUTANTS) test_np_game_intent.log test_game_update.log test_playgo.log test_appinstutil.log test_voice_qos.log test_share.log test_np_entitlement_access.log test_np_session_signaling.log test_np_session_signaling_m.log $(SIGNALING_MUTANTS) test_np_uds.log test_np_uds_m.log $(NP_UDS_MUTANTS) test_np_trophy2.log test_np_trophy2_m.log $(NP_TROPHY2_MUTANTS) test_signin_dialog.log test_signin_dialog_m.log $(SIGNIN_MUTANTS) test_web_browser_dialog.log test_np_auth_authorized_app_dialog.log test_np_commerce.log test_np_commerce_m.log $(NP_COMMERCE_MUTANTS) test_ime_dialog.log test_ime_dialog_m.log $(IME_DIALOG_MUTANTS) test_np_auth.log test_np_auth_m.log $(NP_AUTH_MUTANTS) test_ime.log test_ime_panel.log test_ime_panel_m.log $(IME_MUTANTS) test_tz.log test_fps.log test_fps_m1 test_fps_m2 test_fps_m.log test_avplayer.log test_avplayer_m.log $(AVPLAYER_MUTANTS) avplayer_clip.mp4 avplayer_clip2.mp4 test_kbatch2.log test_ngs2.log test_kbatch3.log test_kbatch3_m1 test_kbatch3_m.log test_libc_internal.log test_libc_core.log test_libc_heap.log test_libc_heap_m.log test_libc_heap_m[12] test_libc_heap_mod.so test_libc_heap_mod.o test_stdio.log test_ksocket.log test_call_time.log test_call_time_m.log test_call_time_m1 test_va_fit.log test_rbtree.log test_rbtree_m.log $(RB_MUTANTS) test_kd_blocks.log test_kd_blocks_m.log $(KDB_MUTANTS) test_kd_maps.log test_kd_maps_m.log test_kd_maps_m5.log $(KMR_MUTANTS) test_kd_choose_va.log test_kd_choose_va_m.log $(KCV_MUTANTS) test_wgp_var.log test_wgp_var_m.log $(WGPV_MUTANTS) test_wgp_boot.log test_wgp_boot_m.log $(WGPB_MUTANTS) test_wgp_map.log test_wgp_map_m.log $(WGPM_MUTANTS) test_gpu_clock.log test_gpu_clock_m.log $(GCLK_MUTANTS) test_kmem.log test_kmem_m.log test_kmem_sel.log $(KMEM_MUTANTS) test_trap.log test_videoout_perf.csv test_videoout_perf_cut.csv test_videoout_gpu.csv test_text_to_speech2.log test_text_to_speech2_m.log $(TTS2_MUTANTS) test_tts2_engine.log test_tts2_engine_m.log $(SPEECH_MUTANTS) test_audio_in.log test_audio_in_m.log test_audio_in_m[1-5] test_convert_keycode.log test_msg_dialog.log test_msg_dialog_m.log $(MSG_DIALOG_MUTANTS) test_error_dialog.log test_error_dialog_m.log $(ERROR_DIALOG_MUTANTS) test_savedata_dialog.log test_savedata_dialog_m.log $(SAVEDATA_DIALOG_MUTANTS) test_agc_submit_m4 test_agc_submit_m4.log test_agc_submit_m5 test_agc_submit_m5.log test_agc_submit_m6 test_agc_submit_m6.log test_agc_submit_m17 test_agc_submit_m17.log test_agc_submit_m18 test_agc_submit_m18.log test_agc_submit_m19 test_agc_submit_m19.log test_agc_submit_m20 test_agc_submit_m20.log test_agc_submit_m21 test_agc_submit_m21.log test_agc_submit_m24 test_agc_submit_m24.log test_agc_submit_m25 test_agc_submit_m25.log $(STOPDUMP_MUTANTS) test_agc_submit_m29.log test_agc_submit_m30.log test_agc_submit_m31.log test_agc_submit_m33.log test_agc_submit_m34.log test_agc_submit_m22 test_agc_submit_m22.log test_agc_submit_m23 test_agc_submit_m23.log test_agc_submit_m26 test_agc_submit_m26.log test_agc_submit_m27 test_agc_submit_m27.log test_agc_submit_m28 test_agc_submit_m28.log test_agc_submit_m32 test_agc_submit_m32.log test_agc_submit_m7 test_agc_submit_m7.log test_agc_submit_m8 test_agc_submit_m8.log $(AGC_STOP_MUTANTS) $(AGC_HELD_MUTANTS) test_agc_submit_m9.log test_agc_submit_m10.log test_agc_submit_m11.log test_agc_submit_m12.log test_agc_submit_m13.log test_agc_submit_m14.log test_agc_submit_m15.log test_agc_submit_m16.log test_game_live_streaming.log test_share_play.log test_content_export.log test_system_gesture.log test_agc_shader_m35 test_agc_shader_m35.log test_agc_submit_m36 test_agc_submit_m37 test_agc_submit_m36.log test_agc_submit_m37.log test_agc_submit_m38 test_agc_submit_m39 test_agc_submit_m38.log test_agc_submit_m39.log test_agc_submit_m40 test_agc_submit_m41 test_agc_submit_m42 test_agc_submit_m40.log test_agc_submit_m41.log test_agc_submit_m42.log test_agc_submit_m43 test_agc_submit_m43.log test_agc_submit_m44 test_agc_submit_m44.log test_agc_submit_sel.log test_http_m.log $(HTTP_URI_MUTANTS) $(HTTP2_COOKIE_MUTANTS) $(HTTP2_ENGINE_MUTANTS) test_agc_cb_r.log $(AGC_CB_MUTANTS) test_agc_shader_r.log $(AGC_SHADER_MUTANTS) test_agc_submit_m45 test_agc_submit_m45.log $(AGC_CUTS_MUTANTS) test_agc_submit_m5[0-9].log test_videoout_opt_m1 test_videoout_opt_m.log test_audio_out_m1 test_audio_out_m.log test_ngs2_m.log $(NGS2_MUTANTS) test_net_t[1-4] test_kbatch3_c[1-4] test_libc_internal_m[1-4] test_libc_internal_m.log test_agc_s[1-7] $(AGC_DATA_MUTANTS) agc_regdefs_*.c test_agc_submit_m46 test_agc_submit_m46.log test_ampr.log test_ampr_m.log $(AMPR_MUTANTS) test_equeue_m.log $(EQUEUE_MUTANTS) test_audio_out2_m1 test_audio_out2_m2 test_audio_out2_m3 test_audio_out2_m.log $(NET_CTL_MUTANTS) test_json2_title_i.log test_json2_title_i_m.log $(JSON2_I_MUTANTS) test_rudp.log test_rudp_m.log test_job_manager.log test_job_manager_m.log $(JOBMGR_MUTANTS) $(RUDP_MUTANTS) test_font.log test_font_m.log $(FONT_MUTANTS) test_agc_submit_m67 test_agc_submit_m67.log test_agc_submit_m68 test_agc_submit_m68.log test_agc_submit_m69 test_agc_submit_m69.log
	rm -rf .check .dep
	rm -f test_fiber.log test_fiber_m.log $(FIBER_MUTANTS) $(TITLE_OPTIONS_MUTANTS) $(OPTION_LOAD_MUTANTS)

.PHONY: all check clean
