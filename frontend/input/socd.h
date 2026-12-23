/*
 * libgcfrontend: opposite-direction (SOCD) cancelling, as GBI's
 * Speedrunning and High-Fidelity editions do it (gbi-notes/10 §3.D.2,
 * "relaxed U+D/L+R cancelling"): once every source is merged (D-pads,
 * sticks, other controllers), Left with Right gives neither, and Up with
 * Down gives neither (neutral, not last-wins). Only conflicts made by
 * combining sources are cancelled: if one D-pad itself reports both
 * directions of a pair, the pair reaches the game.
 *
 * Key masks are the caller's own (Game Boy or GBA bits).
 *
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this
 * file, You can obtain one at https://mozilla.org/MPL/2.0/.
 *
 * Copyright (c) 2026 Open GameBoy Player contributors.
 */

#ifndef GCF_SOCD_H
#define GCF_SOCD_H

typedef struct {
	unsigned left, right, up, down;
} socd_keys_t;

/* The pairs one D-pad's own keys hold both halves of (to pass through). */
unsigned SOCDBothPairs(unsigned dpad, const socd_keys_t *k);

/* Cancels the opposite pairs in keys, except those in relaxed (from
 * SOCDBothPairs of each D-pad). */
unsigned SOCDCancel(unsigned keys, unsigned relaxed, const socd_keys_t *k);

#endif /* GCF_SOCD_H */
