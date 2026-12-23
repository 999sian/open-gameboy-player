/*
 * Open GameBoy Player: Game Boy Player sound to the GameCube's audio DSP.
 *
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this
 * file, You can obtain one at https://mozilla.org/MPL/2.0/.
 *
 * Copyright (c) 2026 Open GameBoy Player contributors.
 */

#ifndef OGBP_AUDIO_H
#define OGBP_AUDIO_H

#include <stdbool.h>
#include <stdint.h>

void AudioInit(void);
/* For the status line: gaps, buffered ms, DSP load, empty DSP interrupts. */
void AudioStatus(char *out, unsigned size);
/* From the GBP service thread: interleaved stereo frames. */
void AudioPush(const int16_t *lr, unsigned frames);
/* Main loop, once per frame: input_hz is the measured GBP PCM rate. */
void AudioFlush(double input_hz);
void AudioStop(void);

/* How much sound to hold ready: 16 ms, or 32 ms. */
void AudioSetLowLatency(bool on);

#endif /* OGBP_AUDIO_H */
