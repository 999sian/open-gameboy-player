# This Source Code Form is subject to the terms of the Mozilla Public
# License, v. 2.0. If a copy of the MPL was not distributed with this
# file, You can obtain one at https://mozilla.org/MPL/2.0/.
# libgcfrontend host tests (any C compiler, no devkitPPC): make -C frontend/tests
CC     ?= cc
CFLAGS ?= -O1 -g
CFLAGS += -std=c11 -D_DEFAULT_SOURCE -Wall -Wextra -Wno-missing-field-initializers -Werror -fsanitize=address,undefined -I../settings -I../input -I../ui -I../video

SRC := ../settings/game.c ../settings/help.c ../settings/options.c ../settings/presets.c ../settings/tables.c ../settings/cli.c ../input/socd.c ../input/reset_hold.c ../video/display_auto.c

.PHONY: test clean
test: settings_test menu_test trigger_test vi_lock_test fit_scale_test menu_chord_test profile_test preview_matrix_test cpu_draw_test safe_file_test
	./settings_test
	./menu_test
	./trigger_test
	./vi_lock_test
	./fit_scale_test
	./menu_chord_test
	./profile_test
	./preview_matrix_test
	./cpu_draw_test
	./safe_file_test
	./check_passes.sh
	./check_help.sh ../../app/source/settings.c

settings_test: settings_test.c $(SRC) $(wildcard ../settings/*.h ../input/socd.h ../input/reset_hold.h)
	$(CC) $(CFLAGS) -o $@ settings_test.c $(SRC) -lm

menu_test: menu_test.c ../ui/menu.c ../ui/icons.c ../ui/menu.h ../ui/icons.h ../ui/ui_input.h
	$(CC) $(CFLAGS) -o $@ menu_test.c ../ui/menu.c ../ui/icons.c

trigger_test: trigger_test.c ../input/trigger.h
	$(CC) $(CFLAGS) -o $@ trigger_test.c

vi_lock_test: vi_lock_test.c ../video/vi_lock.c ../video/vi_lock.h
	$(CC) $(CFLAGS) -o $@ vi_lock_test.c ../video/vi_lock.c

fit_scale_test: fit_scale_test.c ../video/fit_scale.h
	$(CC) $(CFLAGS) -o $@ fit_scale_test.c -lm

menu_chord_test: menu_chord_test.c ../input/menu_chord.h
	$(CC) $(CFLAGS) -I../../libgbp/include -o $@ menu_chord_test.c

profile_test: profile_test.c ../video/profile.c ../video/state.c ../video/profile.h ../video/state.h
	$(CC) $(CFLAGS) -o $@ profile_test.c ../video/profile.c ../video/state.c -lm

preview_matrix_test: preview_matrix_test.c ../video/preview_matrix.h ../video/profile.c ../video/state.c ../video/profile.h ../video/state.h
	$(CC) $(CFLAGS) -o $@ preview_matrix_test.c ../video/profile.c ../video/state.c -lm

# With the console's way of filling whole cache lines.
cpu_draw_test: cpu_draw_test.c ../ui/cpu_draw.c ../ui/cpu_draw.h ../video/cache_block.h
	$(CC) $(CFLAGS) -DCACHE_BLOCK_TEST -o $@ cpu_draw_test.c ../ui/cpu_draw.c

# It takes the source in, to put a card of its own under it.
safe_file_test: safe_file_test.c ../settings/safe_file.c ../settings/safe_file.h
	$(CC) $(CFLAGS) -o $@ safe_file_test.c

clean:
	rm -f settings_test menu_test trigger_test vi_lock_test fit_scale_test menu_chord_test profile_test preview_matrix_test cpu_draw_test safe_file_test
