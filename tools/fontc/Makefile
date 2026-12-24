# SPDX-License-Identifier: MIT
# Project Ariel - fontc: the launcher's glyph atlas (README.md, sdk/PROPOSAL-launcher.md point 3).
#
#   make            fontc (any image: stb_truetype only)
#   make atlas      (ariel-dev) out/ui.r8 + out/ui.afn (the launcher's four styles) and out/hud.r8 +
#                   out/hud.afn (the performance HUD's 11) from the image's static Noto Sans
#   make test       (ariel-dev) the checks, the tables against the versioned ones
#   make update     (ariel-dev) rewrite shell/font/ui.afn and hud.afn from out/ (OFL.txt checked)
#   make atx        (ariel-mesa, after `make -C ../texc`) shell/font/ui.atx from out/ui.r8
#   make atx-test   (ariel-mesa) texc's .atx from out/ui.r8 against the versioned one
#
# The fonts are in ariel-dev (docker/Dockerfile, google-noto-sans-fonts) and texc is in ariel-mesa,
# so the atlas is made in two steps: the linear atlas and the table in ariel-dev, the tiled .atx
# from that linear atlas in ariel-mesa (out/ is shared through the mounted tree). The .atx is
# versioned in shell/font/ because the board is built in ariel-dev (docs/WORKFLOW/machine-traps.md: outputs
# ariel-dev cannot rebuild stay versioned); shell's `make check` compares the rebuilt table with
# the versioned one.

CC      ?= gcc
CFLAGS  ?= -O2 -g
CFLAGS  += -std=gnu11 -Wall -Wextra -Wno-unused-parameter -Wno-unused-function
# DESIGN.md, Typography: Headline 48/600, Title 32/600, Body 32/400, Label 28/400, in this order
# (the launcher's UI_HEADLINE..UI_LABEL, shell/launcher/ui.h). Noto Sans's static Regular and
# SemiBold of Fedora 44's google-noto-sans-fonts 20251201-2 (the same release as the variable font
# used before), each pinned by its SHA-256: another file is refused, not silently used.
REGULAR ?= /usr/share/fonts/google-noto/NotoSans-Regular.ttf
REGSHA  := 478c558ea716033cd60c03438f628dfa75694dcf6b5f6d505a2f05fd2b4f3823
SEMI    ?= /usr/share/fonts/google-noto/NotoSans-SemiBold.ttf
SEMISHA := a4e91fd530ac2b4ef5367240144ff37d7d65d66cf76f2e9a2187b93c676f92d0
# The fonts' licence text, shell/font/OFL.txt, is versioned and pinned here (`update` checks it, no
# longer copies it): Fedora's package carries no OFL text (its one licence file, google-noto-fonts-
# common's LICENSE, is the Apache-2.0 text of the notofonts.github.io site repository: the spec's
# `%license */LICENSE`). OFL.txt is fonts/LICENSE of that package's own source, notofonts.github.io
# at the tag noto-monthly-release-2025.12.01 (google-noto-fonts.spec of f44: Source0, srcver
# 2025.12.01), unchanged (sdk/PROPOSAL-about-data.md, 5A).
OFLSHA  := f2095b08bed08b23a6fe26112fcd679a2bee3f002eef077eb05d215ed1051bd8
STYLES  := --style 48:600:$(SEMI):$(SEMISHA) --style 32:600:$(SEMI):$(SEMISHA) \
           --style 32:400:$(REGULAR):$(REGSHA) --style 28:400:$(REGULAR):$(REGSHA)
# The performance HUD's own table (DESIGN.md "Performance HUD"; a desk-scale instrument by the
# author's choice, the one exception to the 28 Pixel Floor and Four Entries rules; the three-column
# HUD the author chose on 2026-12-18, one scale for its three roles at each of its three sizes of
# 2026-12-19, so no text is ever resampled): Lead (each column's lead value), Value (every other
# number), Unit (units, inline labels, the caption), Group (the column names). Large 40/600, 24/600,
# 24/400, 18/600; Medium 32/600, 20/600, 20/400, 14/600; Small 24/600, 16/600, 16/400, 12/600 (12 px
# the floor), Small's Lead being Large's Value (one style: fontc refuses two of one size and weight).
# In this order, 11 styles (shell/launcher/hud_draw.h hud_styles, HUD_NTABLE). Drawn on the CPU only
# (launcher/canvas.h), so it has a linear atlas and a table and no .atx.
HUD_STYLES := --style 40:600:$(SEMI):$(SEMISHA) --style 24:600:$(SEMI):$(SEMISHA) \
              --style 24:400:$(REGULAR):$(REGSHA) --style 18:600:$(SEMI):$(SEMISHA) \
              --style 32:600:$(SEMI):$(SEMISHA) --style 20:600:$(SEMI):$(SEMISHA) \
              --style 20:400:$(REGULAR):$(REGSHA) --style 14:600:$(SEMI):$(SEMISHA) \
              --style 16:600:$(SEMI):$(SEMISHA) --style 16:400:$(REGULAR):$(REGSHA) \
              --style 12:600:$(SEMI):$(SEMISHA)
DEST    := ../../shell/font
TEXC    := ../texc/texc

all: fontc

fontc: fontc.c stb_truetype.h ../../shell/launcher/afn.h
	$(CC) $(CFLAGS) -o $@ $< -lm

out/ui.r8 out/ui.afn: fontc
	@mkdir -p out
	@printf '%s  %s\n%s  %s\n' $(REGSHA) $(REGULAR) $(SEMISHA) $(SEMI) | sha256sum -c --quiet -
	./fontc $(STYLES) --width 1024 --out-raw out/ui.r8 --out-afn out/ui.afn

out/hud.r8 out/hud.afn: fontc
	@mkdir -p out
	@printf '%s  %s\n%s  %s\n' $(REGSHA) $(REGULAR) $(SEMISHA) $(SEMI) | sha256sum -c --quiet -
	./fontc $(HUD_STYLES) --width 512 --out-raw out/hud.r8 --out-afn out/hud.afn

atlas: out/ui.r8 out/ui.afn out/hud.r8 out/hud.afn

test: atlas
	./fontc $(STYLES) --width 1024 --out-raw out/again.r8 --out-afn out/again.afn > /dev/null
	cmp out/ui.r8 out/again.r8 && cmp out/ui.afn out/again.afn
	./fontc $(HUD_STYLES) --width 512 --out-raw out/again-hud.r8 --out-afn out/again-hud.afn > /dev/null
	cmp out/hud.r8 out/again-hud.r8 && cmp out/hud.afn out/again-hud.afn
	@echo "[ok] fontc is deterministic: two runs, the same bytes (both tables)"
	./fontc --check out/ui.r8 out/ui.afn
	./fontc --check out/hud.r8 out/hud.afn
	cmp out/ui.afn $(DEST)/ui.afn
	cmp out/hud.afn $(DEST)/hud.afn
	@echo "[ok] the tables equal the versioned $(DEST)/ui.afn and hud.afn"
	@echo "[next] the .atx: make -C tools/fontc atx-test in ariel-mesa"

update: atlas
	mkdir -p $(DEST)
	cp out/ui.afn $(DEST)/ui.afn
	cp out/hud.afn $(DEST)/hud.afn
	@printf '%s  %s\n' $(OFLSHA) $(DEST)/OFL.txt | sha256sum -c --quiet - || \
		{ echo "$(DEST)/OFL.txt is not the pinned OFL-1.1 text (OFLSHA)"; exit 1; }
	@echo "[next] the .atx: make -C tools/fontc atx in ariel-mesa"

# texc on the linear atlas made in ariel-dev (no font needed here).
ATX_SIZE = $$(od -An -tu4 -j8 -N4 out/ui.afn | tr -d ' ')x$$(od -An -tu4 -j12 -N4 out/ui.afn | tr -d ' ')

atx:
	@test -x $(TEXC) || { echo "build texc first: make -C ../texc (ariel-mesa)"; exit 1; }
	@test -f out/ui.r8 -a -f out/ui.afn || { echo "make atlas first (ariel-dev)"; exit 1; }
	$(TEXC) --format R8_UNORM --size $(ATX_SIZE) --levels 1 --in out/ui.r8 --out $(DEST)/ui.atx

atx-test:
	@test -x $(TEXC) || { echo "build texc first: make -C ../texc (ariel-mesa)"; exit 1; }
	@test -f out/ui.r8 -a -f out/ui.afn || { echo "make atlas first (ariel-dev)"; exit 1; }
	cmp out/ui.afn $(DEST)/ui.afn
	$(TEXC) --format R8_UNORM --size $(ATX_SIZE) --levels 1 --in out/ui.r8 --out out/ui.atx > /dev/null
	cmp out/ui.atx $(DEST)/ui.atx
	@echo "[ok] texc's atlas equals the versioned $(DEST)/ui.atx"

clean:
	$(RM) fontc
	$(RM) -r out

.PHONY: all atlas test update atx atx-test clean
