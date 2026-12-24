# SPDX-License-Identifier: MIT
# The check cache (docs/WORKFLOW/tests-and-commands.md, "The system check"): `make check` runs a test group only when
# its inputs changed since it last passed. Included by system/Makefile after CHECK_SERIAL and
# CHECK_PARALLEL; the fixture of test_check_cache.sh includes it too.
#
# Each group check-<name> is the phony alias of a stamp, .check/<name>.ok, whose rule holds the
# group's recipe between $(check_begin) and $(check_end). The stamp is written only when every line
# of the recipe exited 0, with the time the group started (an input changed during the run leaves
# it stale). Its prerequisites, in .check/deps.mk, are made by check_cache.py from the recipe as
# make expands it (`make -n`, before every `check`): every file the recipe names (the tests and
# their mutants, scripts, fixtures), the files a test's source names in a string (a fixture it
# opens), CHECK_IN_<name> (what neither shows: a script's own reads), less CHECK_OUT_<name> and
# *.log (what the group writes); .check/recipe/<name>.sh, the expanded recipe, and
# .check/recipe/<name>.inputs, the sorted input list, each rewritten only when it changed (an edited
# recipe or mutant list, an input deleted or renamed rerun the group); and .check/toolchain, the
# container's fingerprint (check_cache.py toolchain: a new image reruns every group). A program's
# headers are its own prerequisites, from the compiler (depcc.mk).
#   make check                 runs the groups whose stamp is missing or older than an input
#   make check CHECK_FORCE=1   runs every group (and writes their stamps)
#   make check-<name>          runs that group, always
# A cached group prints "[cached] <name>: passed at <time>, inputs unchanged"; the last lines count
# the groups that ran, were cached, failed and did not run.
CHECK_DIR   := .check
CHECK_NAMES := $(patsubst check-%,%,$(CHECK_SERIAL) $(CHECK_PARALLEL))
CHECK_STAMPS := $(CHECK_NAMES:%=$(CHECK_DIR)/%.ok)
CHECK_PY    := python3 -I -B check_cache.py

check_name = $(patsubst %.ok,%,$(@F))
# the first line of each group's recipe: the marker the dry run is split on (with the group's
# declared inputs and outputs), the old stamp removed (a failed run leaves none), the start time
check_begin = : check-group $(check_name) in: $(CHECK_IN_$(check_name)) out: $(CHECK_OUT_$(check_name)); \
	mkdir -p $(CHECK_DIR)/session && rm -f $@ && touch $(CHECK_DIR)/session/$(check_name).started
# the last line: reached only when every line before it exited 0
check_end = date '+%Y-%m-%d %H:%M:%S' > $@.tmp && touch -r $(CHECK_DIR)/session/$(check_name).started $@.tmp && \
	mv $@.tmp $@ && touch $(CHECK_DIR)/session/$(check_name).ran

check:
	@rm -rf $(CHECK_DIR)/session && mkdir -p $(CHECK_DIR)/session
	@$(CHECK_PY) toolchain $(CHECK_DIR) '$(CC)'
	@# the programs first, so that the input lists name them also on a first run or after a clean
	+@$(MAKE) --no-print-directory check-build || echo "[check] the build failed: the groups that need it will not run"
	@$(MAKE) --no-print-directory -n -B CHECK_DRY=1 $(CHECK_STAMPS) > $(CHECK_DIR)/session/dry.txt
	@$(CHECK_PY) deps $(CHECK_DIR) $(CHECK_DIR)/session/dry.txt $(CHECK_NAMES)
	+@$(MAKE) --no-print-directory check-groups; status=$$?; \
	$(CHECK_PY) summary $(CHECK_DIR) $(CHECK_NAMES); exit $$status
check-groups: check-serial $(CHECK_PARALLEL)
.PHONY: check check-groups

ifneq ($(CHECK_DRY),1)
-include $(CHECK_DIR)/deps.mk
# made by `check` first; this rule only for a group named by hand after the file was removed
$(CHECK_DIR)/toolchain:
	@$(CHECK_PY) toolchain $(CHECK_DIR) '$(CC)'
$(CHECK_STAMPS): | check-build
ifneq ($(filter-out 0,$(CHECK_FORCE)),)
$(CHECK_STAMPS): FORCE
endif
# a group named on the command line always runs
$(foreach n,$(CHECK_NAMES),$(if $(filter check-$(n),$(MAKECMDGOALS)),$(eval $(CHECK_DIR)/$(n).ok: FORCE)))
endif

$(foreach n,$(CHECK_NAMES),$(eval check-$(n): $(CHECK_DIR)/$(n).ok ; \
	@if [ ! -e $(CHECK_DIR)/session/$(n).ran ]; then mkdir -p $(CHECK_DIR)/session; \
	echo "[cached] $(n): passed at $$$$(cat $(CHECK_DIR)/$(n).ok), inputs unchanged"; \
	touch $(CHECK_DIR)/session/$(n).cached; fi))
