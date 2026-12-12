TARGET = episode
OBJS = episode.o pack.o
SRC = ../../runtime/episode
CFLAGS = -O2 -G0 -Wall -Wextra -Werror -std=gnu11
LIBS = -lpspgum -lpspgu -lpsppower -lpspaudio -lm
BUILD_PRX = 1
PSP_LARGE_MEMORY = 0
PSP_EBOOT_TITLE = Revelations - Into the Depths
EXTRA_TARGETS = EBOOT.PBP
ifeq ($(CAPTURE),1)
CFLAGS += -DCAPTURE
endif

ifeq ($(ENCOUNTER),1)
CFLAGS += -DENCOUNTER
endif

PSPSDK := $(shell psp-config --pspsdk-path)
include $(PSPSDK)/lib/build.mak

episode.o: $(SRC)/main.c $(wildcard $(SRC)/*.h) $(wildcard $(SRC)/*.inc) $(SRC)/../platform.h $(SRC)/../labels.h $(SRC)/psp.mk
	$(CC) $(CFLAGS) -c $< -o $@

pack.o: ../Episode1/episode.bin
	printf '.section .rodata\n.balign 16\n.global episode_data\nepisode_data:\n.incbin "$<"\n' | $(CC) -x assembler -c -o $@ -
