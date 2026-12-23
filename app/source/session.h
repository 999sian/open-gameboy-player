/*
 * Open GameBoy Player: a running Game Boy Player session (capture, timing, keys).
 *
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this
 * file, You can obtain one at https://mozilla.org/MPL/2.0/.
 *
 * Copyright (c) 2026 Open GameBoy Player contributors.
 */

#ifndef OGBP_SESSION_H
#define OGBP_SESSION_H

#include <stdbool.h>
#include <stdint.h>
#include <gbp/gbp_rumble.h>

/* Probes and, if found, starts the Game Boy Player. */
bool SessionStart(void);
/* SessionStart, noting how long detection took in ui_probe_note. */
bool SessionStartTimed(void);
void SessionStop(void);
bool SessionRunning(void);

/* Per frame, between PresentBegin and PresentEnd: takes the frames that
 * arrived and draws the picture. */
void SessionDraw(bool faded);
/* Per frame: the GBA key mask, sound, and settings that changed. */
void SessionUpdate(uint16_t keys);
void SessionSettingsChanged(void);

void SessionReset(void);
/* The power switch as GBI has it: off while held (console Reset button or
 * B+X+Start); on release the GBA cold-boots. */
void SessionPowerSwitch(bool held);
void SessionTogglePower(void);
bool SessionPowered(void);
/* What the game wants the controller's motor to do. */
gbp_motor_t SessionMotor(void);
/* "Game Boy Advance Game Pak, power on, 59.73 fps" etc. */
void SessionDescribe(char *out, unsigned size);
/* Driver counters, for checking a real Game Boy Player: frame and audio
 * rates, interrupts per second (passes per second without interrupts), and
 * sleeps answered. */
void SessionDiagnostics(char *out, unsigned size);
void SessionCounters(char *out, unsigned size);

#endif /* OGBP_SESSION_H */
