/*
 * Open GameBoy Player: Game Boy Player sound to the GameCube's audio DSP.
 *
 * The GBP delivers about 65536 stereo frames per second, on the GBA's own
 * clock. As GBI does (gbi-notes/06 §7), the voice pitch follows the
 * measured input rate, corrected for the real DSP output rate
 * (54 MHz / 1124, measured), so sound neither drifts nor underruns and no
 * separate resampler is needed: ASND resamples to its output rate.
 *
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this
 * file, You can obtain one at https://mozilla.org/MPL/2.0/.
 *
 * Copyright (c) 2026 Open GameBoy Player contributors.
 */

#include <math.h>
#include <gccore.h>
#include <string.h>
#include <ogc/dsp.h>
#include <ogc/machine/processor.h>
#include <asndlib.h>
#include "audio.h"
#include "clock.h"

#define NOMINAL_HZ 65536.0
#define RING_SIZE  16384            /* stereo frames, power of two */
#define CHUNK_MS   20
/* Limit the low-latency capture backlog to about 48 ms. */
#define LOW_CHUNK_MS 12
#define LOW_CHUNKS   4

static timing_t aiclock = { .reset = true, .hz = 54000000. / 1124. };

static uint32_t ring[RING_SIZE];
static volatile unsigned ring_read, ring_write;
static uint32_t voice_buf[2][RING_SIZE] ATTRIBUTE_ALIGN(32);
static unsigned voice_index, voice_rate, chunk;
static bool low;

static unsigned chunk_size(void)
{
	/* Eight stereo frames per 32-byte cache line. */
	unsigned frames = voice_rate * (low ? LOW_CHUNK_MS : CHUNK_MS) / 1000;
	return (frames + 7) & ~7u;
}

void AudioSetLowLatency(bool on)
{
	low = on;
	chunk = chunk_size();
}

static void asnd_cb(void)
{
	ClockTick(&aiclock, 1024);
}

/* libogc2 acknowledges the DSP interrupt before calling the task handler.
 * That handler spins with interrupts masked until mail appears. An empty
 * interrupt (observed in Dolphin) can therefore stop the entire player.
 * Keep libogc2 as the only reader, and retry late mail on the next flush. */
static DSPCallback dsp_task;
static volatile bool dsp_pending;
static volatile unsigned empty_irqs;

static void dispatch_mail(void)
{
	dsp_pending = !DSP_CheckMailFrom();
	if (!dsp_pending)
		dsp_task();
}

static void dsp_irq(void)
{
	dispatch_mail();
	if (dsp_pending)
		empty_irqs++;
}

static void retry_mail(void)
{
	if (!dsp_pending)
		return;
	uint32_t level;
	_CPU_ISR_Disable(level);
	/* A real interrupt may have delivered it since the first check. */
	if (dsp_pending)
		dispatch_mail();
	_CPU_ISR_Restore(level);
}

unsigned AudioEmptyIRQs(void) { return empty_irqs; }

void AudioInit(void)
{
	ASND_Init();
	uint32_t level;
	_CPU_ISR_Disable(level);
	if (!dsp_task)
		dsp_task = DSP_RegisterCallback(dsp_irq);
	_CPU_ISR_Restore(level);
	ASND_SetCallback(asnd_cb);
	ASND_Pause(0);
	voice_rate = (unsigned)NOMINAL_HZ;
	chunk = chunk_size();
}

void AudioPush(const int16_t *lr, unsigned frames)
{
	unsigned w = ring_write;
	unsigned space = (ring_read - w - 1) & (RING_SIZE - 1);
	if (frames > space)
		frames = space;
	if (!frames)
		return;
	unsigned first = RING_SIZE - w;
	if (first > frames)
		first = frames;
	memcpy(ring + w, lr, first * sizeof *ring);
	if (frames > first)
		memcpy(ring, lr + first * 2, (frames - first) * sizeof *ring);
	__asm__ volatile("sync" ::: "memory");
	ring_write = (w + frames) & (RING_SIZE - 1);
}

static bool started;
static unsigned underruns;
unsigned AudioUnderruns(void) { return underruns; }

void AudioStop(void)
{
	started = false;
	underruns = 0;
	ASND_StopVoice(0);
	ring_read = ring_write;
}

static unsigned available(void)
{
	return (ring_write - ring_read) & (RING_SIZE - 1);
}

void AudioFlush(double input_hz)
{
	retry_mail();
	if (!(input_hz > 30000. && input_hz < 100000.))
		input_hz = NOMINAL_HZ;
	unsigned rate = lrint(input_hz * ASND_GetAudioRate() / aiclock.hz);
	if (rate > MAX_PITCH)
		rate = MAX_PITCH;
	if (rate != voice_rate) {
		voice_rate = rate;
		chunk = chunk_size();
		ASND_ChangePitchVoice(0, voice_rate);
	}

	unsigned count = available();
	if (low && count > LOW_CHUNKS * chunk) {
		ring_read = (ring_read + count - 2 * chunk) & (RING_SIZE - 1);
		count = 2 * chunk;
	}
	if (ASND_TestVoiceBufferReady(0) != SND_OK) {
		if (count >= RING_SIZE - chunk)
			ring_read = ring_write; /* backlog: drop it */
		return;
	}

	/* ASND mixes 1024 output frames at once (about 21 ms). Prime with
	 * two chunks so the first mix cannot exhaust the voice. On subsequent
	 * calls send all complete cache lines, even a partial last chunk. */
	count &= ~7u;
	if (count < chunk)
		return;

	uint32_t *dst = voice_buf[voice_index];
	unsigned r = ring_read, first = RING_SIZE - r;
	if (first > count)
		first = count;
	memcpy(dst, ring + r, first * sizeof *dst);
	if (first < count)
		memcpy(dst + first, ring, (count - first) * sizeof *dst);
	DCFlushRange(dst, count * sizeof *dst);

	/* The samples are consumed only once ASND takes the buffer: AddVoice
	 * refuses one until the DSP has picked up a voice just (re)started,
	 * and moving on anyway lost them (a gap after every start or
	 * underrun). They go next flush. */
	uint32_t level;
	_CPU_ISR_Disable(level);
	s32 ok;
	bool restart = ASND_StatusVoice(0) == SND_UNUSED;
	if (restart && count < 2 * chunk) {
		_CPU_ISR_Restore(level);
		return;
	}
	if (restart)
		ok = ASND_SetVoice(0, VOICE_STEREO_16BIT, voice_rate, 0, dst, count * 4, MAX_VOLUME, MAX_VOLUME, NULL);
	else
		ok = ASND_AddVoice(0, dst, count * 4);
	if (ok == SND_OK) {
		if (restart && started)
			underruns++;
		started = true;
		ring_read = (ring_read + count) & (RING_SIZE - 1);
		voice_index ^= 1;
	}
	_CPU_ISR_Restore(level);
}
