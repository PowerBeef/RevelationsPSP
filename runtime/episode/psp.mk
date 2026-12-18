TARGET = episode
OBJS = episode.o pack.o
SRC = ../../runtime/episode
# No fast-math. Scene tests depend on finite checks and deterministic poses.
PSP_OPT ?= -O3 -fno-math-errno
CFLAGS = $(PSP_OPT) -G0 -Wall -Wextra -Werror -std=gnu11
LIBS = -lpspgum -lpspgu -lpsppower -lpspaudio -lm
ifeq ($(CAPTURE)$(PROFILE),)
LIBS += -lpspjpeg
CFLAGS += -DEPISODE_FILMS
endif
ifeq ($(STORY_TEST),1)
CFLAGS += -DSTORY_TEST
endif
BUILD_PRX = 1
PSP_LARGE_MEMORY = 0
PSP_EBOOT_PSAR = ../Episode1/rooms.bin
PSP_EBOOT_TITLE = Revelations - Into the Depths
ifeq ($(EPISODE_DEMO),1)
ifneq ($(CAPTURE)$(PROFILE)$(STORY_TEST)$(BENCH)$(GALLERY),)
$(error The interactive demo cannot include a capture or diagnostic mode)
endif
CFLAGS += -DEPISODE_DEMO
PSP_EBOOT_TITLE = Revelations - Episode 1 Demo
SFOFLAGS += -s DISC_ID=RVEP00001
endif
ifeq ($(EPISODE_DISC),1)
ifeq ($(filter 1,$(EPISODE_DEMO) $(STORY_TEST)),)
$(error A disc build requires the playable demo or the isolated movie tests)
endif
CFLAGS += -DEPISODE_DISC
SFOFLAGS += -s CATEGORY=UG
endif
EXTRA_TARGETS = EBOOT.PBP
ifeq ($(CAPTURE),1)
CFLAGS += -DCAPTURE
endif

ifeq ($(ENCOUNTER),1)
CFLAGS += -DENCOUNTER
endif

ifeq ($(NO_SUIT),1)
CFLAGS += -DNO_SUIT
endif
ifeq ($(SIMPLE_LEAD),1)
CFLAGS += -DSIMPLE_LEAD
endif
ifeq ($(DIRECT_MAPS),1)
CFLAGS += -DDIRECT_MAPS
endif
ifeq ($(DEFER_LEAD_MAP),1)
CFLAGS += -DDEFER_LEAD_MAP
endif
ifeq ($(SMALL_MAPS),1)
CFLAGS += -DSMALL_MAPS
endif
ifeq ($(FULL_WORLD),1)
CFLAGS += -DFULL_WORLD
endif
ifeq ($(NO_RANGE_CLIP),1)
CFLAGS += -DNO_RANGE_CLIP
endif
SKIN ?= vector
ifeq ($(SKIN),vector)
CFLAGS += -DVECTOR_SKIN
ifeq ($(VERIFY_SKIN),1)
CFLAGS += -DCHECK_SKIN
endif
endif
ifeq ($(SKIN),rigid)
CFLAGS += -DRIGID_GE
endif
ifeq ($(SKIN),scalar)
CFLAGS += -DFULL_SKIN
endif
ifeq ($(GALLERY),1)
CFLAGS += -DGALLERY
endif
ifeq ($(COVERAGE),1)
CFLAGS += -DCHECK_SURFACES
endif
ifeq ($(SLOW_STORAGE),1)
CFLAGS += -DSLOW_STORAGE
endif
ifeq ($(PROFILE),1)
CFLAGS += -DPROFILE -include trace-id.h
PSP_EBOOT_TITLE = Rev - Live trace
ifeq ($(SLOW_STORAGE),1)
PSP_EBOOT_TITLE = Rev - Slow storage trial
endif
endif
ifeq ($(BENCH),1)
CFLAGS += -DBENCH
PSP_EBOOT_TITLE = Rev - Benchmark ($(SKIN))
ifeq ($(NO_SUIT),1)
PSP_EBOOT_TITLE = Rev - Matte benchmark
endif
ifeq ($(SOAK),1)
CFLAGS += -DSOAK
PSP_EBOOT_TITLE = Rev - Five routes
endif
ifeq ($(DIRECT_MAPS),1)
PSP_EBOOT_TITLE = Rev - RAM benchmark
endif
ifeq ($(SIMPLE_LEAD),1)
PSP_EBOOT_TITLE = Rev - Compact benchmark
endif
endif

PSPSDK := $(shell psp-config --pspsdk-path)
include $(PSPSDK)/lib/build.mak

# A variant change in the same output folder must replace the old code.
.PHONY: check-options
.episode-options: check-options
	@printf '%s\n' "$(CC) $(CFLAGS)" > .episode-next
	@cmp -s $@ .episode-next || cp .episode-next $@

$(PSP_EBOOT_SFO): .episode-options $(SRC)/psp.mk
ifeq ($(PROFILE),1)
PYTHON ?= python3
trace-id.h: check-options .episode-options
	$(PYTHON) ../../tools/stamp.py .
episode.o: trace-id.h
endif

episode.o: $(SRC)/main.c .episode-options $(wildcard $(SRC)/*.h) $(wildcard $(SRC)/*.inc) $(SRC)/../platform.h $(SRC)/../labels.h $(SRC)/psp.mk
	$(CC) $(CFLAGS) -c $< -o $@

EBOOT.PBP: $(PSP_EBOOT_PSAR)
pack.o: ../Episode1/resident.bin
	printf '.section .rodata\n.balign 16\n.global episode_data\nepisode_data:\n.incbin "$<"\n' | $(CC) -x assembler -c -o $@ -
