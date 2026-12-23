/*
 * Open GameBoy Player: Game Boy Player sound to the GameCube's audio DSP.
 *
 * The GBP delivers about 65536 stereo frames per second, on the GBA's own
 * clock. The DSP resamples them to its output rate by the ratio of the two
 * measured rates, so sound neither drifts nor runs out. The buffering and
 * the DSP are libgcfrontend's (frontend/audio/gcaudio.c).
 *
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this
 * file, You can obtain one at https://mozilla.org/MPL/2.0/.
 *
 * Copyright (c) 2026 Open GameBoy Player contributors.
 */

#include <stdio.h>
#include "audio.h"
#include "gcaudio.h"

#define NOMINAL_HZ 65536.0
#define PRIME_MS     32
#define PRIME_LOW_MS 16

static double rate = NOMINAL_HZ;

void AudioInit(void)
{
	GCAudioInit();
	GCAudioSetPrime(PRIME_MS);
	GCAudioSetRate(NOMINAL_HZ);
}

void AudioSetLowLatency(bool on)
{
	GCAudioSetPrime(on ? PRIME_LOW_MS : PRIME_MS);
}

#ifdef OGBP_TEST_TONE
/* Test builds: a sine of this many Hz at half of full scale in place of the
 * cartridge's sound, to listen to or measure the output path alone. */
#include <math.h>
void AudioPush(const int16_t *lr, unsigned frames)
{
	(void)lr;
	static double phase;
	while (frames--) {
		int16_t s = lrint(16384. * sin(phase));
		phase += 2. * M_PI * (OGBP_TEST_TONE) / NOMINAL_HZ;
		if (phase > 2. * M_PI)
			phase -= 2. * M_PI;
		GCAudioPushFrame((uint32_t)(uint16_t)s << 16 | (uint16_t)s);
	}
}
#else
void AudioPush(const int16_t *lr, unsigned frames)
{
	GCAudioPush(lr, frames);
}
#endif

void AudioFlush(double input_hz)
{
	rate = input_hz > 30000. && input_hz < 100000. ? input_hz : NOMINAL_HZ;
	GCAudioService();
	GCAudioSetRate(rate);
}

void AudioStop(void)
{
	GCAudioStop();
}

void AudioStatus(char *out, unsigned size)
{
	snprintf(out, size, "Gaps %u Buf %.0fms DSP %u%% E%u", GCAudioUnderruns(),
	         GCAudioBuffered() * 1000. / rate, GCAudioDSPLoad(), GCAudioEmptyIRQs());
}
