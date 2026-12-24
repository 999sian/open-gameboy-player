/*
 * Open GameBoy Player: entry point and main loop.
 *
 * A free and open-source program for the Game Boy Player, in the spirit of
 * Game Boy Interface: the cartridge runs on the real hardware, and Open GameBoy Player
 * shows its picture through emgba's video pipeline, plays its sound and
 * sends it the controllers' keys.
 *
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this
 * file, You can obtain one at https://mozilla.org/MPL/2.0/.
 *
 * Copyright (c) 2026 Open GameBoy Player contributors.
 */

#include <stdlib.h>
#include <gccore.h>
#include <ogc/timesupp.h>
#include "audio.h"
#include "keys.h"
#include "display.h"
#include "present.h"
#include "session.h"
#include "settings.h"
#include "state.h"
#include "ui.h"
#include "reset_hold.h"
#include "tables.h"

#ifdef OGBP_PROBE_SELFTEST
#include <stdio.h>
#include <string.h>
#include <ogc/aram.h>
#include <gbp/gbp.h>
#include "ui.h"

/* Test builds: checks that probing leaves internal ARAM alone, also where
 * an emulator mirrors the expansion addresses onto it. Fills the first
 * 64 KB with a pattern, probes 10 times, and compares. */
static void probe_selftest(void)
{
	static uint8_t pat[0x10000] ATTRIBUTE_ALIGN(32), back[0x10000] ATTRIBUTE_ALIGN(32);
	if (!AR_CheckInit())
		AR_Init(NULL, 0);
	for (unsigned i = 0; i < sizeof pat; i++)
		pat[i] = (uint8_t)(i * 7 + (i >> 8));
	DCFlushRange(pat, sizeof pat);
	AR_StartDMA(AR_MRAMTOARAM, (uint32_t)pat, 0, sizeof pat);
	while (AR_GetDMAStatus());

	int found = 0;
	for (int i = 0; i < 10; i++)
		found += gbp_probe();

	DCInvalidateRange(back, sizeof back);
	AR_StartDMA(AR_ARAMTOMRAM, (uint32_t)back, 0, sizeof back);
	while (AR_GetDMAStatus());
	snprintf(ui_test_note, sizeof ui_test_note, "ARAM %s, GBP %d/10, %uK+%uK",
		memcmp(pat, back, sizeof pat) ? "CHANGED" : "intact", found,
		(unsigned)(AR_GetInternalSize() >> 10), (unsigned)(AR_GetExpansionSize() >> 10));
}
#endif

int main(int argc, char **argv)
{
	DisplayNoteBootVideo();
	VIDEO_Init();
	SettingsLoad(argc > 0 ? argv[0] : NULL);
	PresentInit();
	KeysInit();
	PresentApplyLive(); /* the poll rate, once the SI is set up */
	AudioInit();

#ifdef OGBP_PROBE_SELFTEST
	probe_selftest();
#endif
	if (!SessionStartTimed())
		UIOpenNotFound();

	uint16_t suppress = 0; /* keys held when the menu closed */
	bool was_menu = false;
	reset_hold_t hold = {0};
	bool reset_was = false;

	for (;;) {
		keys_t k = KeysPoll(UIActive(), SessionPlayingGBA());

		if (state.quit & KEY_POWEROFF) {
			SessionStop();
			SettingsSave();
			SYS_ResetSystem(SYS_POWEROFF, 0, 0);
		}

		if (UIActive()) {
			state.reset = false;
			/* Longer than drawing a menu takes, as for saving to the SD card:
			 * the refreshes missed meanwhile are no fault in the picture. */
			uint64_t before = gettime();
			UIUpdate(k.menu);
			if (ticks_to_millisecs(diff_ticks(before, gettime())) >= 5)
				SessionSpeedRestart();
			SessionUpdate(0);
			was_menu = true;
		} else if (k.menu) {
			UIOpenMenu();
			SessionUpdate(0);
		} else {
			if (was_menu)
				suppress = k.keys;
			was_menu = false;
			suppress &= k.keys;

			/* The console's Reset button or B+X+Start: the GBA's power
			 * switch, off while held, and with a reset hold (GBI's
			 * --delay-reset) for at least that many frames. Held
			 * B+X+Start for half a second leaves. */
			bool reset = k.power_hold || SYS_ResetButtonDown();
			if ((reset && !reset_was) || state.reset)
				ResetHoldPress(&hold, TableResetHoldFrames(settings.reset_hold));
			reset_was = reset;
			state.reset = false;
			SessionPowerSwitch(ResetHoldTick(&hold, reset));
			if (k.exit) {
				SessionStop();
				SettingsSave();
				exit(0);
			}
			SessionUpdate(k.power_hold ? 0 : k.keys & ~suppress);
		}

		/* No shaking behind the menu. */
		KeysRumble(UIActive() ? (gbp_motors_t){0} : SessionMotors());

		PresentBegin();
		/* UIDrawBegin draws directly into CPU frames, including in High-Fidelity. */
		SessionDraw(false);
		UIDraw();
		PresentEnd();
	}
	return 0;
}
