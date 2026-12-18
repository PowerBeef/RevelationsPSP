IMAGE ?= ResidentEvil-Revelations(USA).3ds
PYTHON ?= python3
PPSSPP ?= /Applications/PPSSPPSDL.app/Contents/MacOS/PPSSPPSDL
PSP_FLAGS = $(if $(strip $(PSP_CC)),CC="$(PSP_CC)")
export PPSSPP RUN
.PHONY: all audit movies test smoke
all: build/deck.bin
	$(MAKE) -C build -f ../runtime/psp.mk $(PSP_FLAGS)

.PHONY: help doctor check host-check psp-builds replay replay-fight replay-check review
help:
	@echo 'Start with docs/DEVELOPMENT.md. Plain make builds the original deck viewer.'
	@echo '  doctor             Show tool, input and reference availability'
	@echo '  check              Source-only checks, synthetic tests and controls'
	@echo '  host-check         Check sources, cook locally, test Episode 1 and audit graphics'
	@echo '  demo               Build one playable EBOOT with independent demo saves'
	@echo '  demo-kit           Package private playtest ZIPs with and without movies'
	@echo '  demo-verify        Verify an exported demo and both ZIPs offline'
	@echo '  demo-iso           Build a private playable ISO with all three movies'
	@echo '  demo-iso-verify    Verify an exported ISO offline'
	@echo '  story              Build interactive Episode 1 with three local movies'
	@echo '  story-study        Convert the long, COMMON and recap test movies'
	@echo '  story-check        Play all six and test recovery on an isolated PPSSPP stick'
	@echo '  story-quick        Test skip, pause, failure and cold boot with short excerpts'
	@echo '  story-verify       Verify a completed movie run offline'
	@echo '  story-reference    Measure picture phase against eligible Azahar audio and video'
	@echo '  psp-builds         Build interactive, full-route and focused EBOOTs'
	@echo '  replay             Build and capture the route on a fresh PPSSPP stick'
	@echo '  replay-fight       Also capture held-input defeat, retry and victory'
	@echo '  replay-check       Validate saved capture files without opening PPSSPP'
	@echo '  review             Rebuild Azahar comparison and host audit in a new folder'
	@echo '  gallery-builds     Compile all visual fixtures without opening an emulator'
	@echo '  gallery-suit-check Compare accelerated galley poses after two cold starts'
	@echo '  gallery-run        Capture 229 native views in PPSSPP'
	@echo '  gallery-check      Compare normal and unculled frames in PPSSPP'
	@echo '  gallery-coverage-check   Compare surface labels, including alpha coverage'
	@echo '  recovery-check     Test rejected and interrupted room loads on disposable sticks'
	@echo '  profile-run        Capture one timed PPSSPP route with telemetry'
	@echo '  profile-study      Compare four actor paths over matching PPSSPP routes'
	@echo '  material-study     Measure suit highlights on and off over the same route'
	@echo '  soak-run           Run five consecutive PPSSPP routes, including reset loads'
	@echo '  device-kit         Prepare local PSP diagnostic and interactive builds'
	@echo '  device-story-kit   Include the three local movies with the interactive PBP'
	@echo '  device-verify      Recheck a local kit before transfer'
	@echo 'Use RUN=name for fresh captures and kits. Set BASELINE=path for comparison.'

doctor:
	@$(PYTHON) tools/doctor.py --image "$(IMAGE)" --cc "$(CC)" --psp-cc "$(PSP_CC)" --emulator "$$PPSSPP"

# Exclude only SceneTests, which reads the local converted deck.
SOURCE_TESTS = $(patsubst tests/%.py,%,$(filter-out tests/test_scene.py,$(wildcard tests/test_*.py))) test_scene.InputTests
check:
	$(PYTHON) tools/check_source.py --working
	PYTHONPATH=tools:tests $(PYTHON) -m unittest -b -v $(SOURCE_TESTS)
	$(MAKE) controls-test

host-check: episode-test test graphics-audit
	$(PYTHON) tools/check_source.py --working

psp-builds: episode episode-smoke encounter-smoke

replay: episode episode-smoke
replay-fight: psp-builds
replay replay-fight:
	$(PYTHON) tools/replay.py capture --run "$$RUN" --emulator "$$PPSSPP" $(if $(filter replay-fight,$@),--focused)

replay-check:
	$(PYTHON) tools/replay.py check --run "$$RUN"

review: build/Episode1/episode.bin build/match-cue graphics-tools
	$(PYTHON) tools/review.py --run "$$RUN" --image "$(IMAGE)" $(if $(BASELINE),--baseline "$(BASELINE)")

.PHONY: source-check
source-check:
	$(PYTHON) tools/check_source.py --working
	PYTHONPATH=tools $(PYTHON) -m unittest discover -s tests -p test_source.py -b -v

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

.PHONY: controls-test cadence-test visibility-test pad-test
pad-test:
	mkdir -p build
	$(CC) -std=c11 -Wall -Wextra -Werror tests/pad.c -lm -o build/test-pad
	build/test-pad

visibility-test:
	mkdir -p build
	$(CC) -std=c11 -Wall -Wextra -Werror tests/visibility.c -lm -o build/test-visibility
	build/test-visibility

cadence-test:
	mkdir -p build
	$(CC) -std=c11 -Wall -Wextra -Werror tests/cadence.c -o build/test-cadence
	build/test-cadence

test: build/deck.bin controls-test
	PYTHONPATH=tools $(PYTHON) -m unittest discover -s tests -b -v

controls-test: cadence-test visibility-test pad-test movie-test
	mkdir -p build
	$(CC) -std=c11 -Wall -Wextra -Werror tests/controls.c -lm -o build/test-controls
	build/test-controls

smoke: build/deck.bin
	mkdir -p build/smoke
	$(MAKE) -C build/smoke -f ../../runtime/psp.mk SRC=../../runtime CAPTURE=1 $(PSP_FLAGS)

# Sidecars stay out of the PBP. Check all siblings on every invocation so a
# missing or edited file cannot hide behind a more recent manifest.
.PHONY: movie-test story story-study story-test story-check story-quick story-verify story-reference
build/test-movie: tests/movie.c runtime/episode/movie_format.h runtime/episode/crc.h
	mkdir -p build
	$(CC) -std=c11 -Wall -Wextra -Werror -O2 tests/movie.c -o $@

movie-test: build/test-movie
	build/test-movie

story: episode build/test-movie
	$(PYTHON) tools/story.py "$(IMAGE)" --reuse
	build/test-movie build/Episode1/INTRO.RVM 11_010_0 build/Episode1/GALLEY.RVM 11_088_0 build/Episode1/ENDING.RVM 11_090_0

story-study: build/Episode1/episode.bin build/test-movie
	$(PYTHON) tools/story.py "$(IMAGE)" --study --reuse
	build/test-movie build/movie-study/LONG.RVM 32_090_0 build/movie-study/COMMON.RVM 72_090_0 build/movie-study/RECAP.RVM c1_010_0

story-test: story story-study
	mkdir -p build/story-test
	$(MAKE) -C build/story-test -f ../../runtime/episode/psp.mk STORY_TEST=1 $(PSP_FLAGS)

story-check story-quick: story-test
	$(PYTHON) tools/story_run.py --run "$$RUN" --emulator "$$PPSSPP" $(if $(filter story-quick,$@),--quick) $(if $(filter 1,$(ACCELERATED)),--accelerated)

story-reference: story build/match-cue
	$(PYTHON) tools/story_reference.py "$(IMAGE)" --run "$$RUN"

story-verify:
	$(PYTHON) tools/story_run.py --run "$$RUN" --verify

.PHONY: episode episode-smoke encounter-smoke episode-test
build/Episode1/episode.bin: tools/episode.py tools/madp.py tools/props.py tools/pages.py tools/surfaces.py tools/palette.py tools/illumination.py tools/zones.py tools/lettering.py tools/motion.py runtime/episode/motions.inc runtime/episode/sounds.inc tools/cook.py tools/card.py $(subst $(space),\$(space),$(IMAGE))
	mkdir -p build/Episode1
	$(PYTHON) tools/episode.py "$(IMAGE)" $@

PACK_PARTS = build/Episode1/resident.bin build/Episode1/rooms.bin
$(PACK_PARTS): build/Episode1/episode.bin tools/pages.py
	$(PYTHON) tools/pages.py $< $@

episode: $(PACK_PARTS)
	$(MAKE) -C build/Episode1 -f ../../runtime/episode/psp.mk $(PSP_FLAGS)

.PHONY: demo demo-kit demo-verify demo-disc demo-iso demo-iso-verify
demo: $(PACK_PARTS)
	mkdir -p build/episode-demo
	$(MAKE) -C build/episode-demo -f ../../runtime/episode/psp.mk EPISODE_DEMO=1 $(PSP_FLAGS)

demo-kit: demo story
	$(PYTHON) tools/demo.py --run "$$RUN"

demo-verify:
	$(PYTHON) tools/demo.py --verify --run "$$RUN"

demo-disc: $(PACK_PARTS)
	mkdir -p build/episode-disc
	$(MAKE) -C build/episode-disc -f ../../runtime/episode/psp.mk EPISODE_DEMO=1 EPISODE_DISC=1 $(PSP_FLAGS) episode.prx PARAM.SFO

demo-iso: demo-disc story
	$(PYTHON) tools/demo_iso.py --run "$$RUN"

demo-iso-verify:
	$(PYTHON) tools/demo_iso.py --verify --run "$$RUN"

episode-smoke: $(PACK_PARTS)
	mkdir -p build/episode-smoke
	$(MAKE) -C build/episode-smoke -f ../../runtime/episode/psp.mk CAPTURE=1 $(PSP_FLAGS)

encounter-smoke: $(PACK_PARTS)
	mkdir -p build/encounter-smoke
	$(MAKE) -C build/encounter-smoke -f ../../runtime/episode/psp.mk CAPTURE=1 ENCOUNTER=1 $(PSP_FLAGS)

.PHONY: recovery-check
recovery-check: episode-smoke
	$(PYTHON) tools/recovery.py --emulator "$$PPSSPP" --run "$$RUN"

# All bare gallery variants compile only. A -run or -check target opens
# PPSSPP. Keep emulator launches out of unattended or sandboxed builds.
GALLERIES = gallery gallery-full gallery-raw gallery-small gallery-compact \
            gallery-ids gallery-ids-full gallery-vector gallery-scalar gallery-rigid gallery-matte
GALLERY_RUNS = $(addsuffix -run,$(GALLERIES))
.PHONY: gallery-builds $(GALLERIES) $(GALLERY_RUNS)
gallery-builds: $(GALLERIES)
gallery-full gallery-ids-full: EXTRA_GALLERY_FLAGS += FULL_WORLD=1
gallery-ids gallery-ids-full: EXTRA_GALLERY_FLAGS += COVERAGE=1
gallery-raw: EXTRA_GALLERY_FLAGS += NO_RANGE_CLIP=1
gallery-small: EXTRA_GALLERY_FLAGS += SMALL_MAPS=1
gallery-compact: EXTRA_GALLERY_FLAGS += SIMPLE_LEAD=1
gallery-matte: EXTRA_GALLERY_FLAGS += NO_SUIT=1
gallery-vector: EXTRA_GALLERY_FLAGS += SKIN=vector VERIFY_SKIN=1
gallery-scalar: EXTRA_GALLERY_FLAGS += SKIN=scalar
gallery-rigid: EXTRA_GALLERY_FLAGS += SKIN=rigid

$(GALLERIES): $(PACK_PARTS)
	mkdir -p build/$@
	$(MAKE) -C build/$@ -f ../../runtime/episode/psp.mk GALLERY=1 CAPTURE=1 $(EXTRA_GALLERY_FLAGS) $(PSP_FLAGS)

$(GALLERY_RUNS): %-run: %
	$(PYTHON) tools/gallery.py --emulator "$$PPSSPP" --run "$$RUN" --build $* $(if $(filter 1,$(ACCELERATED)),--accelerated)

.PHONY: gallery-check gallery-accelerated-check gallery-coverage-check gallery-accelerated gallery-suit-check
gallery-accelerated:
	$(MAKE) gallery-run ACCELERATED=1

gallery-accelerated-check:
	$(MAKE) gallery-check ACCELERATED=1
	$(MAKE) gallery-suit-check RUN="$$RUN-suit"

gallery-suit-check: gallery
	$(PYTHON) tools/gallery.py --run "$$RUN" --emulator "$$PPSSPP" --suit

gallery-coverage-check: GALLERY_PAIR = gallery-ids
gallery-check: GALLERY_PAIR = gallery
gallery-check gallery-coverage-check:
	@test -n "$$RUN" || { echo "Set RUN to a new gallery name"; exit 1; }
	$(MAKE) $(GALLERY_PAIR)-run
	$(MAKE) $(GALLERY_PAIR)-full-run RUN="$$RUN-full"
	$(PYTHON) tools/gallery.py --compare "$$RUN" "$$RUN-full"

.PHONY: device-kit device-story-kit device-verify profile-compact profile-ram profile-matte material-study
profile-matte: $(PACK_PARTS)
	mkdir -p build/$@
	$(MAKE) -C build/$@ -f ../../runtime/episode/psp.mk PROFILE=1 BENCH=1 CAPTURE=1 NO_SUIT=1 $(PSP_FLAGS)

material-study: profile-matte profile
	$(PYTHON) tools/profile_report.py run --materials --emulator "$$PPSSPP" --run "$$RUN"

profile-compact profile-ram: $(PACK_PARTS)
	mkdir -p build/$@
	$(MAKE) -C build/$@ -f ../../runtime/episode/psp.mk PROFILE=1 BENCH=1 CAPTURE=1 $(if $(filter profile-compact,$@),SIMPLE_LEAD=1,DIRECT_MAPS=1) $(PSP_FLAGS)

device-story-kit: story
device-kit device-story-kit: episode profile profile-live profile-compact profile-ram profile-soak profile-matte
	$(PYTHON) tools/device.py kit --kit "$$RUN" $(if $(filter device-story-kit,$@),--story)

device-verify:
	$(PYTHON) tools/device.py verify --kit "$$RUN"

PROFILE_TRIALS=profile-scalar profile-shared profile-vector profile-rigid
.PHONY: profile profile-live profile-run profile-study $(PROFILE_TRIALS)
$(PROFILE_TRIALS): $(PACK_PARTS)
	mkdir -p build/$@
	$(MAKE) -C build/$@ -f ../../runtime/episode/psp.mk PROFILE=1 BENCH=1 CAPTURE=1 SKIN=$(patsubst profile-%,%,$@) $(PSP_FLAGS)

profile-study: $(PROFILE_TRIALS)
	$(PYTHON) tools/profile_report.py run --study --emulator "$$PPSSPP" --run "$$RUN"

profile: $(PACK_PARTS)
	mkdir -p build/profile
	$(MAKE) -C build/profile -f ../../runtime/episode/psp.mk PROFILE=1 BENCH=1 CAPTURE=1 $(PSP_FLAGS)

.PHONY: profile-slow
profile-live profile-slow: $(PACK_PARTS)
	mkdir -p build/$@
	$(MAKE) -C build/$@ -f ../../runtime/episode/psp.mk PROFILE=1 $(if $(filter profile-slow,$@),SLOW_STORAGE=1) $(PSP_FLAGS)

profile-run: profile
	$(PYTHON) tools/profile_report.py run --emulator "$$PPSSPP" --run "$$RUN"

.PHONY: profile-soak soak-run
profile-soak: $(PACK_PARTS)
	mkdir -p build/profile-soak
	$(MAKE) -C build/profile-soak -f ../../runtime/episode/psp.mk PROFILE=1 BENCH=1 CAPTURE=1 SOAK=1 $(PSP_FLAGS)

soak-run: profile-soak
	$(PYTHON) tools/profile_report.py run --soak --emulator "$$PPSSPP" --run "$$RUN"

episode-test: build/Episode1/episode.bin
	$(CC) -std=c11 -O2 -Wall -Wextra -Werror tests/episode.c -lm -o build/test-episode
	build/test-episode

.PHONY: graphics-tools graphics-audit
graphics-tools:
	mkdir -p build/graphics-audit
	$(CC) -std=c11 -O2 -Wall -Wextra -Werror tools/graphics_probe.c -lm -o build/graphics-audit/probe
	$(CC) -std=c11 -O2 -Wall -Wextra -Werror tools/graphics_guard.c -lm -o build/graphics-audit/guard

graphics-audit: build/Episode1/episode.bin graphics-tools
	$(PYTHON) tools/graphics_audit.py "$(IMAGE)"

.PHONY: parity parity-test prepare-reference reference-report encounter-videos
PARITY_BASELINE = $(if $(filter undefined,$(origin BASELINE)),$(if $(wildcard build/encounter/pre/parity/report.json),build/encounter/pre),$(BASELINE))
PARITY = $(PYTHON) tools/parity.py --video build/take/reference.mp4 --clips build/encounter $(if $(PARITY_BASELINE),--baseline "$(PARITY_BASELINE)")
build/match-cue: tools/match_cue.c
	mkdir -p build
	$(CC) -std=c11 -O3 -Wall -Wextra -Werror $< -lm -o $@

prepare-reference: build/match-cue build/Episode1/episode.bin
	$(PYTHON) tools/timing.py analyze build/take
	$(PYTHON) tools/reference.py --audio-probe
	cmp runtime/episode/grab_inputs.inc build/azahar/grab_inputs.inc
	cmp runtime/episode/action_inputs.inc build/azahar/action_inputs.inc

reference-report: prepare-reference
	$(PARITY) --require-views --require-encounter

encounter-videos:
	$(PYTHON) tools/encounter_video.py
	$(MAKE) parity PARITY_FLAGS="--require-views --require-encounter --require-clips"

parity:
	$(PARITY) $(PARITY_FLAGS)

parity-test:
	PYTHONPATH=tools $(PYTHON) -m unittest discover -s tests -p test_parity.py -b -v
	PYTHONPATH=tools $(PYTHON) -m unittest discover -s tests -p test_encounter.py -b -v
