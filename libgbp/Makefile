# libgbp: Game Boy Player driver.
#
#   make            build lib/libgbp.a for the GameCube (devkitPPC + libogc2)
#   make test       build and run the host unit tests (any C compiler)
#   make clean
#
# Consumers add -I<libgbp>/include and link lib/libgbp.a. GBP_CFLAGS is
# passed through, e.g. GBP_CFLAGS=-DGBP_CHUNK_TILED=1 to try the other
# guess for a gbp_regs.h setting on hardware, or GBP_CFLAGS=-DGBP_SIMULATE=2
# for a simulated Game Boy Player in GB mode (1: GBA mode, 3: a GBA game that
# uses rumble), for emulators.
#
# This Source Code Form is subject to the terms of the Mozilla Public
# License, v. 2.0. If a copy of the MPL was not distributed with this
# file, You can obtain one at https://mozilla.org/MPL/2.0/.

.SUFFIXES:
LIBGBP   := $(dir $(abspath $(lastword $(MAKEFILE_LIST))))
GBP_BUILD ?= $(LIBGBP)build
GBP_LIBDIR ?= $(LIBGBP)lib
SRCS     := gbp_codec.c gbp_interp.c gbp_rumble.c gbp_power.c gbp_sim.c gbp.c

DEVKITPRO ?= /opt/devkitpro
DEVKITPPC ?= $(DEVKITPRO)/devkitPPC
PREFIX   := $(DEVKITPPC)/bin/powerpc-eabi-
LIBOGC   ?= $(DEVKITPRO)/libogc2/gamecube

GBP_OPT  ?= -O2
GBP_CFLAGS ?=
CFLAGS   := -g $(GBP_OPT) -std=gnu11 -Wall -Wextra -Wno-unused-parameter \
            -DGEKKO -mogc -mcpu=750 -meabi -mhard-float \
            -I$(LIBGBP)include -I$(LIBOGC)/include $(GBP_CFLAGS)

OBJS     := $(addprefix $(GBP_BUILD)/,$(SRCS:.c=.o))

.PHONY: all test clean
all: $(GBP_LIBDIR)/libgbp.a

$(GBP_LIBDIR)/libgbp.a: $(OBJS)
	@mkdir -p $(GBP_LIBDIR)
	@rm -f $@
	$(PREFIX)ar rcs $@ $^

$(GBP_BUILD)/%.o: $(LIBGBP)src/%.c $(wildcard $(LIBGBP)include/gbp/*.h $(LIBGBP)src/*.h)
	@mkdir -p $(GBP_BUILD)
	$(PREFIX)gcc $(CFLAGS) -c $< -o $@

HOSTCC     ?= cc
HOSTCFLAGS ?= -O1 -g
# The whole driver, against the simulated Game Boy Player and a stand-in for
# libogc2 (tests/host).
DRIVER_TESTS := $(basename $(notdir $(wildcard $(LIBGBP)tests/gbp_driver*_test.c)))
# The functions that tests/host/guard.c keeps an eye on. This needs a linker
# that knows --wrap, as GNU's and LLVM's do.
GUARDED      := gbp_power_request gbp_power_watch gbp_power_step gbp_power_switched gbp_power_state \
                gbp_sim_write
test:
	@mkdir -p $(GBP_BUILD)/host
	$(HOSTCC) $(HOSTCFLAGS) -std=c11 -Wall -Wextra -Werror -fsanitize=address,undefined \
		-I$(LIBGBP)include -o $(GBP_BUILD)/host/gbp_codec_test \
		$(LIBGBP)tests/gbp_codec_test.c $(LIBGBP)src/gbp_codec.c $(LIBGBP)src/gbp_interp.c -lm
	$(HOSTCC) $(HOSTCFLAGS) -std=c11 -Wall -Wextra -Werror -fsanitize=address,undefined \
		-I$(LIBGBP)include -o $(GBP_BUILD)/host/gbp_rumble_test \
		$(LIBGBP)tests/gbp_rumble_test.c $(LIBGBP)src/gbp_rumble.c
	$(HOSTCC) $(HOSTCFLAGS) -std=c11 -Wall -Wextra -Werror -fsanitize=address,undefined \
		-I$(LIBGBP)include -I$(LIBGBP)src -o $(GBP_BUILD)/host/gbp_power_test \
		$(LIBGBP)tests/gbp_power_test.c $(LIBGBP)src/gbp_power.c
	$(GBP_BUILD)/host/gbp_codec_test
	$(GBP_BUILD)/host/gbp_rumble_test
	$(GBP_BUILD)/host/gbp_power_test
	@set -e; for t in $(DRIVER_TESTS); do \
		echo "$$t"; \
		$(HOSTCC) $(HOSTCFLAGS) -std=gnu11 -Wall -Wextra -Werror -Wno-unused-parameter \
			-fsanitize=address,undefined -DGBP_SIMULATE=3 \
			-I$(LIBGBP)tests/host -I$(LIBGBP)include -I$(LIBGBP)src \
			-o $(GBP_BUILD)/host/$$t $(LIBGBP)tests/$$t.c \
			$(LIBGBP)tests/host/console.c $(LIBGBP)tests/host/guard.c \
			$(addprefix $(LIBGBP)src/,$(SRCS)) $(GUARDED:%=-Wl,--wrap=%) -lm -lpthread; \
		$(GBP_BUILD)/host/$$t; \
	done

clean:
	rm -rf $(GBP_BUILD) $(GBP_LIBDIR)
