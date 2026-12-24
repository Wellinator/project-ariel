# SPDX-License-Identifier: MIT
# Header dependencies made by the compiler (docs/WORKFLOW/tests-and-commands.md, "The system check"). Included by
# system/Makefile after DEP_BINS (every program a rule here builds with $(CC): tests, their mutants,
# ariel-run, the probes); the fixture of test_check_cache.sh includes it too.
#
# Each compile of a rule for a target in DEP_BINS runs through depcc.sh, which records the headers
# of every source of that command in .dep/<target>/<output>.d (a mutant built inside the rule with
# -D flags has its own file, made for the rule's target). The files are included here, so a changed
# header remakes the program, and the check cache then reruns its group (the program is among the
# group's inputs). A program with no file yet (built before this, or never) is remade once.
# A CC given on the command line (the image's cross build, ariel-run.mk) replaces this one: no files.
DEP_DIR := .dep
DEP_CC  := $(CC)
$(DEP_BINS): private CC = sh depcc.sh $@ $(DEP_CC)
DEP_FILES := $(wildcard $(DEP_DIR)/*/*.d)
# made only by depcc.sh: an empty rule each, so make never looks for one to remake them (a pattern
# rule such as test_ajm_m% matches .dep/test_ajm/test_ajm_m1.d by its file name, and make runs the
# rules of included files even under -n)
$(DEP_FILES): ;
-include $(DEP_FILES)
ifneq ($(origin CC),command line)
$(foreach b,$(DEP_BINS),$(if $(wildcard $(DEP_DIR)/$(b)/*.d),,$(eval $(b): FORCE)))
endif
