/*
 * SameBoy GC: frame interpolation (time-weighted blending of emulated frames
 * across display refreshes), after GBI notes 07 section 2.
 *
 * Copyright (c) 2026 SameBoy GC contributors.
 *
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this
 * file, You can obtain one at https://mozilla.org/MPL/2.0/.
 */

#ifndef SBGC_INTERP_H
#define SBGC_INTERP_H

#include <stdbool.h>
#include <stdint.h>

/* True while the ring is in use (interpolation or blend); everything below
 * is then in use. */
bool InterpActive(void);
/* True while interpolation's timing is on: the game runs at its own rate
 * (InterpFramesThisDraw). Off, it runs one frame per drawn frame (lockstep). */
bool InterpTiming(void);

/* GBI SR's --blend: each frame leaves the ones before it weight / 256 (a
 * one-pole IIR; tables.h TableBlendWeight), 0 for off. Like InterpEnable,
 * takes effect at the next FrontendAllocSource. */
void InterpSetBlend(unsigned weight);

/* Turns it on or off. Takes effect at the next FrontendAllocSource, which
 * the caller must do; then InterpReset with the slot of the frame shown. */
void InterpEnable(bool on);
void InterpReset(unsigned slot);

/* Per drawn frame, before emulating: how many Game Boy frames complete
 * during this display interval (0, 1 or 2, at most FRONTEND_RING_MAX - 1).
 * The source runs at its own rate (FrontendSourceRate) against the
 * measured display rate. */
unsigned InterpFramesThisDraw(void);

/* Per emulated frame: the slot its picture goes in, then (once run) its
 * completion. */
unsigned InterpNextSlot(void);
/* The slot InterpNextSlot would give, without making room for it (for a
 * frame that may not be run: run-ahead's). */
unsigned InterpPeekSlot(void);
void InterpFrameDone(void);
/* Instead, for a frame run without drawing (fast-forward between pictures). */
void InterpFrameSkipped(void);
/* The same for frames with real arrival times (Game Boy Player mode): the
 * frame covers the frames before it by weight / 256 (gbp_interp's weights;
 * 0 makes it the new base). */
void InterpFrameDoneAt(uint8_t weight);

/* Between FrontendDrawStart and FrontendDrawEnd: filters the frames
 * completed since the last draw (convert writes slot's picture into
 * FrontendSourceBuffer(slot)) and blends the display interval. */
void InterpDraw(bool faded, void (*convert)(unsigned slot));

#endif /* SBGC_INTERP_H */
