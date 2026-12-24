#---------------------------------------------------------------------------------
# libgcfrontend: the GameCube presentation layer shared by Open GameBoy Player
# and SameBoy GC (devkitPPC + libogc2; devkitARM for the GBA controller
# program in gba/).
#
#   make            build lib/libgcfrontend.a
#   make clean
#
# Consumers add -I<dir> for each of video, input, ui, settings, audio and gba, and
# link -lgcfrontend before -logc. Variables a consumer can set:
#
#   GCF_BUILD    object directory (default build/)
#   GCF_LIBDIR   where libgcfrontend.a goes (default lib/)
#   GCF_OPT      optimisation flags (default -O2). With -flto the archive is
#                made with gcc-ar, so the consumer's link can inline it.
#   GCF_CFLAGS   extra compiler flags
#   GBA_TITLE    the first line the GBA controller program shows
#   GBA_MENU     its line about the menu (up to 29 characters)
#
# This Source Code Form is subject to the terms of the Mozilla Public
# License, v. 2.0. If a copy of the MPL was not distributed with this
# file, You can obtain one at https://mozilla.org/MPL/2.0/.
# Files derived from other projects keep their own licence (see README.md).
#---------------------------------------------------------------------------------
.SUFFIXES:
GCF        := $(patsubst %/,%,$(dir $(abspath $(lastword $(MAKEFILE_LIST)))))

DEVKITPRO ?= /opt/devkitpro
DEVKITPPC ?= $(DEVKITPRO)/devkitPPC
export DEVKITPRO DEVKITPPC
include $(DEVKITPRO)/libogc2/gamecube_rules

GCF_BUILD  ?= $(GCF)/build
GCF_LIBDIR ?= $(GCF)/lib
GCF_OPT    ?= -O2
GCF_CFLAGS ?=
GBA_TITLE  ?= GameCube controller
GBA_MENU   ?= L + R: menu

DIRS       := video input ui settings audio
SRCS       := $(foreach d,$(DIRS),$(wildcard $(GCF)/$(d)/*.c))
OBJS       := $(patsubst $(GCF)/%.c,$(GCF_BUILD)/%.o,$(SRCS)) $(GCF_BUILD)/gba_controller.bin.o

GCF_INCLUDE := $(foreach d,$(DIRS) gba,-I$(GCF)/$(d))

CFLAGS     := -g $(GCF_OPT) -std=gnu11 -D_GNU_SOURCE -Wall -Wno-multichar -Wno-missing-braces \
              -Wno-unused-result -Wno-format-truncation -Wno-maybe-uninitialized \
              $(MACHDEP) $(GCF_INCLUDE) -I$(GCF_BUILD) -I$(LIBOGC_INC) \
              $(foreach dir,$(PORTLIBS),-I$(dir)/include) $(GCF_CFLAGS)

AR_TOOL    := $(DEVKITPPC)/bin/powerpc-eabi-$(if $(findstring -flto,$(GCF_OPT)),gcc-ar,ar)

.PHONY: all gba clean FORCE
all: $(GCF_LIBDIR)/libgcfrontend.a

# Rewritten when the flags change, so changing GCF_OPT rebuilds everything.
$(GCF_BUILD)/flags.txt: FORCE
	@mkdir -p $(GCF_BUILD)
	@echo '$(CFLAGS)' | cmp -s - $@ || echo '$(CFLAGS)' > $@

$(GCF_LIBDIR)/libgcfrontend.a: $(OBJS)
	@mkdir -p $(GCF_LIBDIR)
	@rm -f $@
	@$(AR_TOOL) rcs $@ $^
	@echo libgcfrontend.a

# The GBA controller program, multibooted to a GBA on the link cable.
gba:
	@$(MAKE) --no-print-directory -C $(GCF)/gba OUT=$(GCF_BUILD)/gba TITLE='$(GBA_TITLE)' MENU='$(GBA_MENU)'

$(GCF_BUILD)/gba/gba_controller.bin: gba
	@:

$(GCF_BUILD)/gba_controller.bin: $(GCF_BUILD)/gba/gba_controller.bin
	@cmp -s $< $@ || cp $< $@

$(GCF_BUILD)/gba_controller_bin.h: $(GCF_BUILD)/gba_controller.bin
	@cd $(GCF_BUILD) && $(DEVKITPRO)/tools/bin/bin2s -a 32 -H gba_controller_bin.h gba_controller.bin > gba_controller.bin.s

$(GCF_BUILD)/gba_controller.bin.o: $(GCF_BUILD)/gba_controller_bin.h
	@$(CC) -x assembler-with-cpp $(MACHDEP) -c $(GCF_BUILD)/gba_controller.bin.s -o $@

$(GCF_BUILD)/input/gba.o: $(GCF_BUILD)/gba_controller_bin.h

$(GCF_BUILD)/%.o: $(GCF)/%.c $(GCF_BUILD)/flags.txt
	@mkdir -p $(dir $@)
	@echo $(notdir $<)
	@$(CC) -MMD -MP $(CFLAGS) -c $< -o $@

clean:
	rm -rf $(GCF_BUILD) $(GCF_LIBDIR)

-include $(OBJS:.o=.d)
