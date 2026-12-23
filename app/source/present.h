/*
 * Open GameBoy Player: the thin interface between the app and the
 * presentation layer, libgcfrontend (../frontend, shared with SameBoy GC).
 * Only this file and present.c call into it for drawing the picture.
 *
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this
 * file, You can obtain one at https://mozilla.org/MPL/2.0/.
 *
 * Copyright (c) 2026 Open GameBoy Player contributors.
 */

#ifndef OGBP_PRESENT_H
#define OGBP_PRESENT_H

#include <stdbool.h>
#include <stdint.h>

/* Frames kept for interpolation, including the base. */
#define PRESENT_HISTORY 4

/* Sets up the VI mode from settings, GX and the menu font. */
void PresentInit(void);

/* (Re)allocates surfaces for a w x h picture if the size, or (force) any
 * picture setting, changed. */
void PresentSetSource(unsigned w, unsigned h, bool force);
/* Applies the picture settings (filter, scaler, dither, profile, screen
 * size, colour output) and the live ones. */
void PresentApplySettings(void);
/* Applies only the settings that need no new surfaces (strobe, buffering,
 * copy filter, polling, the on-screen display). Call after InputInit. */
void PresentApplyLive(void);

/* Per displayed frame: Begin (waits for the retrace), any number of
 * Upload+Push, one Draw, optional overlay drawing, End. */
void PresentBegin(void);
/* Copies a w x h area at (x, y) of a 240-wide RGB555 frame into the source
 * texture; then Push filters it into the history. */
void PresentUpload(const uint16_t *frame, unsigned x, unsigned y);
void PresentPush(void);
/* Composites the newest `count` pushed frames, oldest first (see
 * FrontendComposite). */
void PresentDraw(const uint8_t *weights, unsigned count, bool faded);
void PresentEnd(void);

/* gettime() of the last flip and the interval before it. */
void PresentFlipTime(uint64_t *time, uint64_t *delta);
/* Retraces between draws (2 in 120 Hz modes). */
unsigned PresentRetracesPerDraw(void);

#endif /* OGBP_PRESENT_H */
