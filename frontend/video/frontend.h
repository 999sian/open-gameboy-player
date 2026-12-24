/*
 * Copyright (c) 2015-2025, Extrems' Corner.org
 *
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this
 * file, You can obtain one at https://mozilla.org/MPL/2.0/.
 *
 * Modified for SameBoy GC: interface to the drawing code split out of
 * emgba's main.c (see frontend.c). Moved into Open GameBoy Player's shared
 * frontend (libgcfrontend), with the source rate and flip clock.
 */

#ifndef GCF_FRONTEND_H
#define GCF_FRONTEND_H

#include <stdbool.h>
#include <stdint.h>

/* Most frames one display interval can blend (GBI uses 8; at Game Boy
 * rates no interval holds more than 3). */
#define FRONTEND_RING_MAX 4

/* Call once, after VideoSetup(). */
void FrontendInit(void);

/* Allocates the GX surfaces for a width x height source image. Returns the
 * RGB5A3 texture buffer the emulator's frame must be written into. */
void *FrontendAllocSource(unsigned width, unsigned height);

/* Frees the surfaces from FrontendAllocSource, so it can be called again
 * (for a new source size, filter or scaler). */
void FrontendFreeSource(void);

/* SM_DEFAULT, SM_NORMAL, SM_FULL or SM_STRETCH (see state.h). */
void FrontendSetScreenMode(unsigned mode);
/* The most whole lines per source pixel, up to `want`, that show all of the
 * picture in this video mode. */
unsigned FrontendWholeScale(unsigned want);

/* Per frame: DrawStart, write the source texture, DrawFrame, DrawEnd. */
void FrontendDrawStart(void);
void FrontendDrawFrame(bool faded);
void FrontendDrawEnd(void);

/*
 * Frame interpolation. FrontendSetFrameRing(n) asks the next
 * FrontendAllocSource for n slots, each with its own source texture
 * (FrontendSourceBuffer) and filtered frame. Between DrawStart and DrawEnd,
 * FrontendFilterFrame(slot) filters a slot's source texture, and
 * FrontendComposite blends count slots, oldest first: frame i covers the
 * frames before it by 1 - weights[i]/256 (weights[0] is ignored). With one
 * slot, DrawFrame is FilterFrame(0) then Composite of slot 0 alone.
 */
void FrontendSetFrameRing(unsigned slots);
unsigned FrontendFrameRing(void);
/* Immediately after allocation, drop slots the caller cannot back. */
void FrontendTrimRing(unsigned slots);

/* Marks the surfaces as needing FrontendAllocSource again (their colour
 * tables are out of date); true until then, or while the ring size differs
 * from the one asked for. */
void FrontendInvalidateSource(void);
bool FrontendSourceStale(void);
void *FrontendSourceBuffer(unsigned slot);
void FrontendFilterFrame(unsigned slot);
void FrontendComposite(const uint8_t *slots, const uint8_t *weights, unsigned count, bool faded);

/* The source's own frame rate (emulated frames, or a capture's measured
 * rate), for interpolation and the OSD's speed readout. */
void FrontendSetSourceRate(double hz);
double FrontendSourceRate(void);

/* The time base (gettime) of the last flip and the interval before it. */
void FrontendFlipTime(uint64_t *time, uint64_t *delta);

/*
 * The display lock, for a source with its own clock (the Game Boy Player):
 * the display's timing follows the source's frames, a line at a time, and
 * drawing starts when a frame arrives. Needs a mode at the source's rate
 * (Available). FrontendFrameArrived is called from any thread as each frame
 * completes, once it can be drawn; time is gettime()'s. Buffering must be 1.
 */
bool FrontendLockAvailable(void);
bool FrontendSetLock(bool on);
bool FrontendLocked(void);
void FrontendFrameArrived(uint64_t time);
/* For a status line: the error, how early frames arrive, lines changed. */
void FrontendLockStatus(char *out, unsigned size);

/* Black frame insertion: blanks every other retrace (120 Hz modes). */
void FrontendSetStrobe(bool on);

/* The EFB copy's vertical filter, tables.h VFILTER_* (GBI's --vfilter and
 * --gamma; two copies a frame when the line parities differ). Call after
 * the colour profile is set (hybrid follows its output gamma). */
void FrontendSetVFilter(int vfilter);
/* Whether the display copy honours frame-to-field (the two-pass copy); false
 * in Dolphin, where per-parity filters fall back to the even lines' taps. */
bool FrontendTwoPassCopyAvailable(void);

/* The controller sampling rate, tables.h POLL_* (field-locked). Call after
 * VideoSetup and InputInit. */
void FrontendSetPoll(int poll);

/* CPU-written pictures: between DrawStart and DrawEnd, claims this frame's
 * XFB and returns it through the cache (fbWidth x xfbHeight YCbCr 4:2:2);
 * DrawEnd then flushes and shows it instead of copying the EFB. Nothing
 * drawn with GX in that frame is shown. */
void *FrontendCPUFrame(void);
bool FrontendCPUFrameActive(void);

/* Optional, between DrawStart and DrawEnd: records an overlay display list
 * drawn over the game image (or alone, if DrawFrame wasn't called). The
 * caller emits all GX state it needs between Begin and End. */
void FrontendOverlayBegin(void);
void FrontendOverlayEnd(void);

#endif /* GCF_FRONTEND_H */
