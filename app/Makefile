#---------------------------------------------------------------------------------
# Open GameBoy Player: the standalone Game Boy Player program (devkitPPC + libogc2).
#
#   make              build open-gameboy-player.dol (and ../libgbp/lib/libgbp.a)
#   make clean
#
# This Source Code Form is subject to the terms of the Mozilla Public
# License, v. 2.0. If a copy of the MPL was not distributed with this
# file, You can obtain one at https://mozilla.org/MPL/2.0/.
#---------------------------------------------------------------------------------
.SUFFIXES:

DEVKITPRO ?= /opt/devkitpro
DEVKITPPC ?= $(DEVKITPRO)/devkitPPC
export DEVKITPRO DEVKITPPC
include $(DEVKITPRO)/libogc2/gamecube_rules

TARGET   := open-gameboy-player
BUILD    := build
LIBGBP   ?= $(abspath $(CURDIR)/../libgbp)
# The presentation layer: libgcfrontend, shared with SameBoy GC.
GCF      ?= $(abspath $(CURDIR)/../frontend)
SOURCES  := source

OPT      ?= -O2
EXTRA_CFLAGS ?=

CFLAGS    = -g $(OPT) -std=gnu11 -D_GNU_SOURCE -Wall -Wno-multichar -Wno-missing-braces \
            $(MACHDEP) $(INCLUDE) $(EXTRA_CFLAGS)
LDFLAGS   = -g $(OPT) $(MACHDEP) -Wl,-Map,$(notdir $@).map
LIBS     := -lgbp -lgcfrontend -lfat -ldvm -lansnd -logc -lm

ifneq ($(BUILD),$(notdir $(CURDIR)))
#---------------------------------------------------------------------------------
export OUTPUT   := $(CURDIR)/$(TARGET)
export VPATH    := $(foreach dir,$(SOURCES),$(CURDIR)/$(dir))
export DEPSDIR  := $(CURDIR)/$(BUILD)
export LD       := $(CC)
export OFILES   := $(foreach dir,$(SOURCES),$(patsubst %.c,%.o,$(notdir $(wildcard $(dir)/*.c))))
export INCLUDE  := $(foreach dir,$(SOURCES),-I$(CURDIR)/$(dir)) -I$(LIBGBP)/include \
                   $(foreach dir,video input ui settings audio gba,-I$(GCF)/$(dir)) -I$(LIBOGC_INC) \
                   $(foreach dir,$(PORTLIBS),-I$(dir)/include)
export LIBPATHS := -L$(LIBGBP)/lib -L$(CURDIR)/$(BUILD)/gcfrontend -L$(LIBOGC_LIB) $(foreach dir,$(PORTLIBS),-L$(dir)/lib)
export OPT EXTRA_CFLAGS LIBGBP

.PHONY: $(BUILD) libgbp gcfrontend test clean

$(BUILD): libgbp gcfrontend
	@mkdir -p $(BUILD)
	@$(MAKE) --no-print-directory -C $(BUILD) -f $(CURDIR)/Makefile

libgbp:
	@$(MAKE) --no-print-directory -C $(LIBGBP)

gcfrontend:
	@$(MAKE) --no-print-directory -C $(GCF) GCF_BUILD=$(CURDIR)/$(BUILD)/gcfrontend/obj \
		GCF_LIBDIR=$(CURDIR)/$(BUILD)/gcfrontend GCF_OPT='$(OPT)' GBA_TITLE='Open GameBoy Player' \
		GBA_MENU='L + R: menu (GB/GBC games)'

HOSTCC ?= cc
test:
	@mkdir -p $(BUILD)/host
	$(HOSTCC) -O1 -g -std=c11 -Wall -Wextra -Werror -fsanitize=address,undefined \
		-Isource -I$(LIBGBP)/include -o $(BUILD)/host/frame_queue_test tests/frame_queue_test.c
	$(BUILD)/host/frame_queue_test
	$(HOSTCC) -O1 -g -std=c11 -Wall -Wextra -Werror -fsanitize=address,undefined \
		-Isource -o $(BUILD)/host/speed_check_test tests/speed_check_test.c
	$(BUILD)/host/speed_check_test
	$(HOSTCC) -O1 -g -std=c11 -D_DEFAULT_SOURCE -Wall -Wextra -Wno-missing-field-initializers -Werror \
		-fsanitize=address,undefined -Itests/console -Isource -I$(LIBGBP)/include \
		$(foreach dir,video input ui settings gba,-I$(GCF)/$(dir)) -o $(BUILD)/host/keys_test \
		tests/keys_test.c source/keys.c $(GCF)/input/socd.c
	$(BUILD)/host/keys_test
	$(HOSTCC) -O1 -g -std=c11 -D_DEFAULT_SOURCE -Wall -Wextra -Wno-missing-field-initializers -Wno-multichar \
		-Wno-unused-parameter -Werror -fsanitize=address,undefined -Itests/console -Isource -I$(LIBGBP)/include \
		$(foreach dir,video input ui settings gba,-I$(GCF)/$(dir)) -o $(BUILD)/host/pads_test \
		tests/pads_test.c source/keys.c $(GCF)/input/input.c $(GCF)/input/gba.c $(GCF)/input/socd.c \
		$(GCF)/video/state.c
	$(BUILD)/host/pads_test
	$(HOSTCC) -O1 -g -std=c11 -D_DEFAULT_SOURCE -Wall -Wextra -Wno-missing-field-initializers -Werror \
		-fsanitize=address,undefined -Itests/console -Isource -I$(LIBGBP)/include \
		$(foreach dir,video input ui settings audio,-I$(GCF)/$(dir)) -o $(BUILD)/host/session_test \
		tests/session_test.c source/session.c $(GCF)/settings/tables.c \
		$(LIBGBP)/src/gbp_codec.c $(LIBGBP)/src/gbp_interp.c -lm
	$(BUILD)/host/session_test
	$(HOSTCC) -O1 -g -std=c11 -Wall -Wextra -Werror -fsanitize=address,undefined \
		-Isource -I$(LIBGBP)/include -o $(BUILD)/host/pad_motors_test tests/pad_motors_test.c
	$(BUILD)/host/pad_motors_test
	$(HOSTCC) -O1 -g -std=gnu11 -Wall -Wextra -Werror -Wno-unused-parameter -fsanitize=address,undefined \
		-DGBP_SIMULATE=1 -Itests/host -Isource $(foreach dir,video ui settings audio,-I$(GCF)/$(dir)) \
		-I$(LIBGBP)/tests/host -I$(LIBGBP)/include -I$(LIBGBP)/src \
		-o $(BUILD)/host/session_power_test tests/session_power_test.c source/session.c $(GCF)/settings/tables.c \
		$(LIBGBP)/tests/host/console.c $(wildcard $(LIBGBP)/src/*.c) -lm -lpthread
	$(BUILD)/host/session_power_test

clean:
	@echo clean ...
	@rm -fr $(BUILD) $(OUTPUT).elf $(OUTPUT).dol $(OUTPUT).elf.map
	@$(MAKE) --no-print-directory -C $(LIBGBP) clean

#---------------------------------------------------------------------------------
else
#---------------------------------------------------------------------------------
DEPENDS := $(OFILES:.o=.d)

$(OUTPUT).dol: $(OUTPUT).elf
$(OUTPUT).elf: $(OFILES) $(LIBGBP)/lib/libgbp.a gcfrontend/libgcfrontend.a

-include $(DEPENDS)
#---------------------------------------------------------------------------------
endif
#---------------------------------------------------------------------------------
