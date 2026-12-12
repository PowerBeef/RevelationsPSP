TARGET = deck
OBJS = main.o scene.o
SRC ?= ../runtime
CFLAGS = -O2 -G0 -Wall -Wextra -Werror -std=gnu11
LIBS = -lpspgum -lpspgu -lpsppower -lm
BUILD_PRX = 1
PSP_LARGE_MEMORY = 0
PSP_EBOOT_TITLE = Revelations - Deck Study
EXTRA_TARGETS = EBOOT.PBP
ifeq ($(CAPTURE),1)
CFLAGS += -DCAPTURE
PACK = ../deck.bin
else
PACK = deck.bin
endif

PSPSDK := $(shell psp-config --pspsdk-path)
include $(PSPSDK)/lib/build.mak

main.o: $(SRC)/main.c $(SRC)/controls.h $(SRC)/hud.h $(SRC)/labels.h $(SRC)/platform.h $(SRC)/psp.mk
	$(CC) $(CFLAGS) -c $< -o $@

scene.o: $(PACK)
	printf '.section .rodata\n.balign 16\n.global scene\nscene:\n.incbin "$(PACK)"\n' | $(CC) -x assembler -c -o $@ -
