/*
 * libgcfrontend: sound output on the GameCube's audio DSP.
 *
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this
 * file, You can obtain one at https://mozilla.org/MPL/2.0/.
 *
 * Copyright (c) 2026 Open GameBoy Player contributors.
 */

#ifndef GCAUDIO_H
#define GCAUDIO_H

#include <stdbool.h>
#include <stdint.h>

/* Internal ARAM the sound buffers use. Anything else in ARAM goes after it. */
#define GCAUDIO_ARAM_START 0x4000u
#define GCAUDIO_ARAM_END   0x20000u

/* Longest block, in stereo frames (5.4 ms of a 100 kHz stream). */
#define GCAUDIO_SLOT_FRAMES 640

/* Starts the DSP and a silent voice. Sets up ARAM and its queue if needed. */
void GCAudioInit(void);

/* Producer side, one thread at a time: interleaved 16-bit left, right. */
void GCAudioPush(const int16_t *lr, unsigned frames);

/* One frame, left in the high half. For callers that make single samples. */
extern uint32_t *gcaudio_fill;
extern unsigned gcaudio_fill_pos, gcaudio_fill_len;
void GCAudioCommit(void);
static inline void GCAudioPushFrame(uint32_t lr)
{
	gcaudio_fill[gcaudio_fill_pos] = lr;
	if (++gcaudio_fill_pos >= gcaudio_fill_len)
		GCAudioCommit();
}

/* Main loop, once per displayed frame: late DSP mail and voice recovery. */
void GCAudioService(void);

/* The stream's measured rate. The DSP resamples it to the output rate, and
 * a small trim (at most 0.1%) holds the buffer at its target. Call often. */
void GCAudioSetRate(double hz);
/* The stream is made at GCAudioOutputRate() exactly: no resampling. */
void GCAudioSetUnity(void);

/* Sound to have ready before playback starts or restarts. The DSP's own
 * queue adds up to 16 ms. A backlog 24 ms over this is dropped. */
void GCAudioSetPrime(unsigned ms);

/* Drops everything buffered and plays silence until primed again. */
void GCAudioStop(void);

double GCAudioOutputRate(void);    /* measured, about 48043 Hz */
unsigned GCAudioBuffered(void);    /* frames not yet played */
unsigned GCAudioTarget(void);      /* frames GCAudioBuffered() should be near */
unsigned GCAudioUnderruns(void);   /* since GCAudioStop */
unsigned GCAudioDropped(void);     /* frames dropped as backlog, since start */
unsigned GCAudioEmptyIRQs(void);   /* DSP interrupts with no mail ready */
unsigned GCAudioDSPLoad(void);     /* percent */

#endif /* GCAUDIO_H */
