IMAGE ?= ResidentEvil-Revelations(USA).3ds
PYTHON ?= python3
.PHONY: all audit movies test smoke
all: build/deck.bin
	$(MAKE) -C build -f ../runtime/psp.mk

.PHONY: source-check
source-check:
	$(PYTHON) tools/check_source.py
	PYTHONPATH=tools $(PYTHON) -m unittest discover -s tests -p test_source.py -v

empty :=
space := $(empty) $(empty)
build/deck.bin: tools/cook.py tools/card.py $(subst $(space),\$(space),$(IMAGE))
	mkdir -p build
	$(PYTHON) tools/cook.py "$(IMAGE)" $@

audit:
	mkdir -p build
	$(PYTHON) tools/audit.py "$(IMAGE)" > build/inventory.json
	diff -u docs/inventory.json build/inventory.json
	$(PYTHON) tools/stages.py "$(IMAGE)" > build/stages.csv
	diff -u docs/stages.csv build/stages.csv

movies:
	mkdir -p build
	$(PYTHON) tools/movies.py "$(IMAGE)" --full > build/movies.json
	diff -u docs/movies.json build/movies.json

test: build/deck.bin
	PYTHONPATH=tools $(PYTHON) -m unittest discover -s tests -v
	$(CC) -std=c11 -Wall -Wextra -Werror tests/controls.c -lm -o build/test-controls
	build/test-controls

smoke: build/deck.bin
	mkdir -p build/smoke
	$(MAKE) -C build/smoke -f ../../runtime/psp.mk SRC=../../runtime CAPTURE=1

.PHONY: episode episode-smoke encounter-smoke episode-test
build/Episode1/episode.bin: tools/episode.py tools/motion.py runtime/episode/motions.inc runtime/episode/sounds.inc tools/cook.py tools/card.py $(subst $(space),\$(space),$(IMAGE))
	mkdir -p build/Episode1
	$(PYTHON) tools/episode.py "$(IMAGE)" $@

episode: build/Episode1/episode.bin
	$(MAKE) -C build/Episode1 -f ../../runtime/episode/psp.mk

episode-smoke: build/Episode1/episode.bin
	mkdir -p build/episode-smoke
	$(MAKE) -C build/episode-smoke -f ../../runtime/episode/psp.mk CAPTURE=1

encounter-smoke: build/Episode1/episode.bin
	mkdir -p build/encounter-smoke
	$(MAKE) -C build/encounter-smoke -f ../../runtime/episode/psp.mk CAPTURE=1 ENCOUNTER=1

episode-test: build/Episode1/episode.bin
	$(CC) -std=c11 -Wall -Wextra -Werror tests/episode.c -lm -o build/test-episode
	build/test-episode

.PHONY: graphics-audit
graphics-audit: build/Episode1/episode.bin
	mkdir -p build/graphics-audit
	$(CC) -std=c11 -O2 -Wall -Wextra -Werror tools/graphics_probe.c -lm -o build/graphics-audit/probe
	$(CC) -std=c11 -O2 -Wall -Wextra -Werror tools/graphics_guard.c -lm -o build/graphics-audit/guard
	$(PYTHON) tools/graphics_audit.py "$(IMAGE)"

.PHONY: parity parity-test reference-report encounter-videos
BASELINE ?= $(if $(wildcard build/encounter/pre/parity/report.json),build/encounter/pre)
PARITY = $(PYTHON) tools/parity.py --video build/take/reference.mp4 --clips build/encounter $(if $(BASELINE),--baseline "$(BASELINE)")
build/match-cue: tools/match_cue.c
	mkdir -p build
	$(CC) -std=c11 -O3 -Wall -Wextra -Werror $< -lm -o $@

reference-report: build/match-cue build/Episode1/episode.bin
	$(PYTHON) tools/timing.py analyze build/take
	$(PYTHON) tools/reference.py --audio-probe
	cmp runtime/episode/grab_inputs.inc build/azahar/grab_inputs.inc
	cmp runtime/episode/action_inputs.inc build/azahar/action_inputs.inc
	$(PARITY) --require-views --require-encounter

encounter-videos:
	$(PYTHON) tools/encounter_video.py
	$(MAKE) parity PARITY_FLAGS="--require-views --require-encounter --require-clips"

parity:
	$(PARITY) $(PARITY_FLAGS)

parity-test:
	PYTHONPATH=tools $(PYTHON) -m unittest discover -s tests -p test_parity.py -v
	PYTHONPATH=tools $(PYTHON) -m unittest discover -s tests -p test_encounter.py -v
