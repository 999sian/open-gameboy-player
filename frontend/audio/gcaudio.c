/*
 * libgcfrontend: sound output on the GameCube's audio DSP.
 *
 * libansnd mixes 5 ms at a time and resamples on the DSP with a windowed
 * sinc filter. (libasnd and libaesnd resample by dropping samples, which
 * folds treble back into the audible range.) It plays from ARAM, so sound
 * takes this path:
 *
 *   producer -> block in main RAM -> ARAM queue, low priority -> DSP
 *
 * A block goes to ARAM as soon as it is full. Low priority means the Game
 * Boy Player's own ARAM-bus traffic never waits for more than one chunk.
 *
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this
 * file, You can obtain one at https://mozilla.org/MPL/2.0/.
 *
 * Copyright (c) 2026 Open GameBoy Player contributors.
 */

#include <math.h>
#include <string.h>
#include <gccore.h>
#include <ogc/dsp.h>
#include <ogc/machine/processor.h>
#include <ansndlib.h>
#include "clock.h"
#include "gcaudio.h"

#define SLOTS        32              /* power of two */
/* Slots kept out of the producer's reach: the ones the DSP may still read
 * (playing, next, and the one after) and one spare. */
#define SLOTS_HELD   4
#define SLOT_BYTES   (GCAUDIO_SLOT_FRAMES * 4)
#define CYCLE        240             /* output frames per DSP mix */
#define BLOCK_SEC    .0054           /* ansnd wants at least 5 ms a block */
#define VOICE_RATE   48043u          /* nominal; the pitch does the rest */
#define MAX_TRIM     .001            /* 1.7 cents */
#define ARQ_OWNER    0x41554400u     /* "AUD" */
#define SILENCE_ADDR (GCAUDIO_ARAM_START + SLOTS * SLOT_BYTES)

_Static_assert(SILENCE_ADDR + SLOT_BYTES <= GCAUDIO_ARAM_END, "sound buffers overrun their ARAM");

static uint32_t slot_ram[SLOTS][GCAUDIO_SLOT_FRAMES] ATTRIBUTE_ALIGN(32);
static uint16_t slot_len[SLOTS];
static ARQRequest slot_req[SLOTS];

/* Running block counts. Uploads finish in order. */
static volatile unsigned written;    /* blocks handed to the ARAM queue */
static volatile unsigned uploaded;   /* blocks the DSP may play */
static volatile unsigned taken;      /* blocks given to the DSP, or dropped */

uint32_t *gcaudio_fill = slot_ram[0];
unsigned gcaudio_fill_pos, gcaudio_fill_len = 264;

static s32 voice = -1;
static volatile bool voice_dead, primed;
static volatile bool starting, started;
static volatile uint32_t given, consumed;  /* input frames */
static uint32_t consumed_frac;
static volatile uint32_t step = 0x10000;   /* input per output frame, 16.16 */
static uint32_t mix_step = 0x10000;        /* the same, for the mix under way */
static float voice_pitch = 1.f;
static volatile unsigned prime_frames = 1920, prime_ms = 40;
static double in_hz = 48000., fill_avg;
static bool fill_known;
static volatile unsigned underruns, dropped;

static timing_t out_clock = { .reset = true, .hz = 54000000. / 1124. };

/* ---- DSP interrupts --------------------------------------------------- */

/* libogc2 acknowledges the DSP interrupt before calling the task handler,
 * which then spins with interrupts masked until mail appears. An empty
 * interrupt (seen in Dolphin) would hang the program. Look first, and
 * retry late mail in GCAudioService. */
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

/* Audio DMA: once per CYCLE output frames, starting the DSP's next mix. */
static AIDCallback lib_dma;

static void dma_irq(void)
{
	ClockTick(&out_clock, CYCLE);
	if (dsp_pending)
		dispatch_mail();
	lib_dma();
}

/* DSP interrupt: a mix is done. It read exactly this much input. (Mixes the
 * DSP missed play silence, read nothing, and don't come here.) */
static void on_mixed(void *buffer, u32 bytes, void *user)
{
	(void)buffer, (void)bytes, (void)user;
	if (starting) {
		/* This one ended before the voice started. */
		starting = !started;
	} else {
		uint32_t f = consumed_frac + CYCLE * mix_step;
		consumed += f >> 16;
		consumed_frac = f & 0xFFFF;
	}
	/* ansnd has just taken any new pitch, for the next mix. */
	mix_step = step;
}

/* ---- Voice ------------------------------------------------------------ */

static int ready_blocks(void)
{
	return (int)(uploaded - taken);
}

static unsigned ready_frames(void)
{
	unsigned n = 0;
	for (unsigned i = taken; (int)(uploaded - i) > 0; i++)
		n += slot_len[i % SLOTS];
	return n;
}

static void give(ansnd_pcm_data_buffer_t *out, uint32_t addr, unsigned frames)
{
	out->frame_data_ptr = addr;
	out->frame_count = frames;
	given += frames;
}

/* DSP interrupt: the voice has room for another block. The voice is never
 * allowed to run dry: short of sound, it plays silence. */
static void on_stream(void *user, ansnd_pcm_data_buffer_t *out)
{
	(void)user;
	unsigned ready = ready_frames();

	if (!primed && ready >= prime_frames)
		primed = true;
	if (primed && ready > prime_frames * (prime_ms + 24) / prime_ms) {
		while (ready > prime_frames) {
			unsigned n = slot_len[taken % SLOTS];
			ready -= n;
			dropped += n;
			taken++;
		}
	}
	if (primed && ready_blocks() > 0) {
		unsigned s = taken % SLOTS;
		give(out, GCAUDIO_ARAM_START + s * SLOT_BYTES, slot_len[s]);
		taken++;
		return;
	}

	/* Nothing to give. While two mixes' worth is still queued, wait: ansnd
	 * asks again after the next one. (on_mixed counts the mix that has just
	 * ended after this, hence three.) */
	if ((int32_t)(given - consumed) >= (int32_t)(3 * CYCLE * step >> 16))
		return;
	if (primed) {
		primed = false;
		underruns++;
	}
	give(out, SILENCE_ADDR, gcaudio_fill_len);
}

static void on_voice(void *user, s32 state)
{
	(void)user;
	if (state == ANSND_VOICE_STATE_RUNNING)
		started = true;
	else if (state == ANSND_VOICE_STATE_FINISHED || state == ANSND_VOICE_STATE_ERROR)
		voice_dead = true;
}

/* The step ansnd works out for a pitch (ansnd_update_voice_pitch), to the
 * bit, so that `consumed` never drifts. volatile keeps -ffast-math from
 * reordering it. */
static uint32_t ansnd_step(float pitch)
{
	volatile float dsp = ANSND_DSP_FREQ_48KHZ;
	volatile float rate = (float)VOICE_RATE * pitch;
	volatile float ratio = rate / dsp;
	uint32_t s = lrintf(65536.f * ratio);
	/* This close to 1:1 it doesn't resample. */
	return s > 0x10000 - 0x100 && s < 0x10000 + 0x100 ? 0x10000 : s;
}

static void start_voice(void)
{
	ansnd_pcm_voice_config_t cfg = {
		.samplerate = VOICE_RATE,
		.format = ANSND_VOICE_PCM_FORMAT_SIGNED_16_PCM,
		.channels = 2,
		.pitch = voice_pitch,
		.left_volume = 1.f, .right_volume = 1.f,
		.frame_data_ptr = SILENCE_ADDR,
		.frame_count = GCAUDIO_SLOT_FRAMES,
		.voice_callback = on_voice,
		.stream_callback = on_stream,
	};
	uint32_t level;
	_CPU_ISR_Disable(level);
	primed = false;
	voice_dead = false;
	starting = true;
	started = false;
	consumed = consumed_frac = 0;
	given = GCAUDIO_SLOT_FRAMES;
	if (ansnd_configure_pcm_voice(voice, &cfg) != ANSND_ERROR_OK ||
	    ansnd_start_voice(voice) != ANSND_ERROR_OK)
		voice_dead = true; /* tried again in GCAudioService */
	_CPU_ISR_Restore(level);
}

void GCAudioInit(void)
{
	if (voice >= 0)
		return;
	if (!AR_CheckInit())
		AR_Init(NULL, 0);
	if (!ARQ_CheckInit())
		ARQ_Init();

	static ARQRequest req;
	memset(slot_ram[0], 0, SLOT_BYTES);
	DCFlushRange(slot_ram[0], SLOT_BYTES);
	ARQ_PostRequest(&req, ARQ_OWNER, ARQ_MRAMTOARAM, ARQ_PRIO_HI, SILENCE_ADDR,
	                (uint32_t)slot_ram[0], SLOT_BYTES);

	/* This waits for the DSP, with nothing to retry late mail yet, so
	 * libogc2's own handler stays in place until it is done. */
	ansnd_initialize();
	uint32_t level;
	_CPU_ISR_Disable(level);
	dsp_task = DSP_RegisterCallback(dsp_irq);
	lib_dma = AUDIO_RegisterDMACallback(NULL);
	AUDIO_RegisterDMACallback(dma_irq);
	_CPU_ISR_Restore(level);
	ansnd_register_audio_callback(on_mixed, NULL);
	voice = ansnd_allocate_voice();
	start_voice();
}

void GCAudioService(void)
{
	uint32_t level;
	_CPU_ISR_Disable(level);
	if (dsp_pending)
		dispatch_mail();
	_CPU_ISR_Restore(level);
	if (voice_dead)
		start_voice();
}

/* ---- Producer --------------------------------------------------------- */

static void upload_done(ARQRequest *req)
{
	(void)req;
	uploaded++;
}

void GCAudioCommit(void)
{
	unsigned s = written % SLOTS, len = gcaudio_fill_pos;
	gcaudio_fill_pos = 0;
	if (written - taken >= SLOTS - SLOTS_HELD) {
		dropped += len; /* full: this block's space is used again */
		return;
	}
	DCStoreRange(slot_ram[s], len * 4);
	slot_len[s] = len;
	written++;
	gcaudio_fill = slot_ram[written % SLOTS];
	ARQ_PostRequestAsync(&slot_req[s], ARQ_OWNER, ARQ_MRAMTOARAM, ARQ_PRIO_LO,
	                     GCAUDIO_ARAM_START + s * SLOT_BYTES, (uint32_t)slot_ram[s],
	                     len * 4, upload_done);
}

void GCAudioPush(const int16_t *lr, unsigned frames)
{
	while (frames) {
		unsigned n = gcaudio_fill_len > gcaudio_fill_pos ? gcaudio_fill_len - gcaudio_fill_pos : 0;
		if (n > frames)
			n = frames;
		memcpy(gcaudio_fill + gcaudio_fill_pos, lr, n * 4);
		lr += n * 2;
		frames -= n;
		gcaudio_fill_pos += n;
		if (gcaudio_fill_pos >= gcaudio_fill_len)
			GCAudioCommit();
	}
}

/* ---- Rate ------------------------------------------------------------- */

static void set_stream(double hz, double ratio)
{
	/* Whole cache lines: 8 frames. */
	unsigned len = ((unsigned)(hz * BLOCK_SEC) + 7) & ~7u;
	if (len > GCAUDIO_SLOT_FRAMES)
		len = GCAUDIO_SLOT_FRAMES;
	float pitch = ratio;
	uint32_t s = ansnd_step(pitch), level;

	_CPU_ISR_Disable(level);
	in_hz = hz;
	prime_frames = hz * prime_ms / 1000.;
	/* A block already longer than this keeps its old length. */
	if (gcaudio_fill_pos < len)
		gcaudio_fill_len = len;
	if (s != step) {
		step = s;
		voice_pitch = pitch;
		ansnd_set_voice_pitch(voice, pitch);
	}
	_CPU_ISR_Restore(level);
}

void GCAudioSetRate(double hz)
{
	if (!(hz > 8000. && hz < 110000.))
		return;
	/* Both clocks are measured, so what is left to correct is tiny: 10 ms
	 * off target gives the full trim. */
	double fill = GCAudioBuffered();
	fill_avg = fill_known ? fill_avg + (fill - fill_avg) / 32. : fill;
	fill_known = true;
	double trim = primed ? (fill_avg - GCAudioTarget()) / hz * (MAX_TRIM / .010) : 0.;
	trim = trim > MAX_TRIM ? MAX_TRIM : trim < -MAX_TRIM ? -MAX_TRIM : trim;
	set_stream(hz, hz / out_clock.hz * (1. + trim));
}

void GCAudioSetUnity(void)
{
	set_stream(out_clock.hz, 1.);
}

void GCAudioSetPrime(unsigned ms)
{
	uint32_t level;
	_CPU_ISR_Disable(level);
	prime_ms = ms ? ms : 1;
	prime_frames = in_hz * prime_ms / 1000.;
	fill_known = false;
	_CPU_ISR_Restore(level);
}

void GCAudioStop(void)
{
	uint32_t level;
	_CPU_ISR_Disable(level);
	taken = written;
	gcaudio_fill_pos = 0;
	primed = false;
	fill_known = false;
	underruns = 0;
	_CPU_ISR_Restore(level);
}

/* ---- Readings --------------------------------------------------------- */

double GCAudioOutputRate(void)  { return out_clock.hz; }
unsigned GCAudioUnderruns(void) { return underruns; }
unsigned GCAudioDropped(void)   { return dropped; }
unsigned GCAudioEmptyIRQs(void) { return empty_irqs; }

unsigned GCAudioBuffered(void)
{
	uint32_t level;
	_CPU_ISR_Disable(level);
	int32_t queued = (int32_t)(given - consumed);
	unsigned n = (queued > 0 ? queued : 0) + gcaudio_fill_pos;
	for (unsigned i = taken; i != written; i++)
		n += slot_len[i % SLOTS];
	_CPU_ISR_Restore(level);
	return n;
}

unsigned GCAudioTarget(void)
{
	return prime_frames + (2 * CYCLE * step >> 16);
}

unsigned GCAudioDSPLoad(void)
{
	float load = 0.f;
	return ansnd_get_dsp_usage_percent(&load) == ANSND_ERROR_OK ? (unsigned)(load * 100.f + .5f) : 100;
}
