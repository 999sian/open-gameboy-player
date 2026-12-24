#---------------------------------------------------------------------------------
# SameBoy GC: the GBA controller program (needs devkitARM), now part of
# Open GameBoy Player's shared frontend. frontend/Makefile runs this with
# OUT=<dir>, TITLE=<title line> and MENU=<line that says how to open the menu>
# and links $(OUT)/gba_controller.bin into libgcfrontend.a; the GameCube
# multiboots it to any GBA on the link cable.
#---------------------------------------------------------------------------------

DEVKITPRO ?= /opt/devkitpro
DEVKITARM ?= $(DEVKITPRO)/devkitARM
PREFIX    := $(DEVKITARM)/bin/arm-none-eabi-

OUT ?= build
TITLE ?= GameCube controller
MENU ?= L + R: menu
SRC := $(dir $(abspath $(lastword $(MAKEFILE_LIST))))

CFLAGS  := -mcpu=arm7tdmi -mthumb -mthumb-interwork -Os -std=gnu11 -Wall -Wextra \
           -ffreestanding -fno-common -ffunction-sections -fdata-sections
ASFLAGS := -mcpu=arm7tdmi
LDFLAGS := -nostdlib -nostartfiles -T $(SRC)gba.ld -Wl,--gc-sections -Wl,--no-warn-rwx-segments

.PHONY: all
all: $(OUT)/gba_controller.bin

# The BIOS checks the header complement (0xBD) against 0xA0-0xBC.
$(OUT)/gba_controller.bin: $(OUT)/gba_controller.elf
	@$(PREFIX)objcopy -O binary $< $@
	@od -An -tu1 -v -j 160 -N 30 $@ | awk '{ for (i = 1; i <= NF; i++) if (++n <= 29) s += $$i; else c = $$i } \
		END { exit !((((-s - 25) % 256) + 256) % 256 == c) }' \
		|| { echo "gba/crt0.s: wrong header complement" >&2; rm -f $@; exit 1; }

$(OUT)/gba_controller.elf: $(OUT)/crt0.o $(OUT)/main.o $(SRC)gba.ld
	@echo gba_controller.elf
	@$(PREFIX)gcc $(CFLAGS) $(LDFLAGS) -o $@ $(OUT)/crt0.o $(OUT)/main.o -lgcc

$(OUT)/crt0.o: $(SRC)crt0.s
	@mkdir -p $(OUT)
	@$(PREFIX)as $(ASFLAGS) -o $@ $<

# The two lines are part of the program: rebuild it when they change.
$(OUT)/title.txt: FORCE
	@mkdir -p $(OUT)
	@echo '$(TITLE), $(MENU)' | cmp -s - $@ || echo '$(TITLE), $(MENU)' > $@

$(OUT)/main.o: $(SRC)main.c $(SRC)link.h $(SRC)font8x8.h $(OUT)/title.txt
	@$(PREFIX)gcc $(CFLAGS) -DGBA_TITLE='"$(TITLE)"' -DGBA_MENU='"$(MENU)"' -c -o $@ $<

.PHONY: FORCE
FORCE:
