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
/* The menu held the picture up, for the SD card say: the speed check starts
 * over, as that isn't the game's usual speed or ours. */
void SessionSpeedRestart(void);

void SessionReset(void);
/* The power switch as GBI has it: off while held (console Reset button or
 * B+X+Start); on release the GBA cold-boots. */
void SessionPowerSwitch(bool held);
void SessionTogglePower(void);
/* The program's own switch. The GBA can still be off: while Reset is held,
 * during a restart, or because the cartridge was taken out. */
bool SessionPowered(void);
/* The GBA is switched on (if held in reset), and not known to be in Game Boy
 * mode: L and R are a game's. */
bool SessionPlayingGBA(void);
/* What the game wants the controllers' motors to do. */
gbp_motors_t SessionMotors(void);
/* For the menu's first line: "Game Boy Advance Game Pak, power on", or why
 * there is no picture. */
void SessionDescribe(char *out, unsigned size);
/* For under its title: whether the game goes on behind the menu. */
const char *SessionSubtitle(void);
/* Driver counters, for checking a real Game Boy Player: frame and audio
 * rates, interrupts per second (passes per second without interrupts),
 * sleeps answered, and how often a cartridge change cut the power. */
void SessionDiagnostics(char *out, unsigned size);
void SessionCounters(char *out, unsigned size);
/* How often the console saw the cartridge as taken out while the GBA was on,
 * for how long at most, and how many interrupts said so. False if never. */
bool SessionCartridge(char *out, unsigned size);
/* The cartridge watch has stopped until the next start: the cartridge's
 * signal can't be trusted. */
bool SessionCartUnsteady(void);
/* How unevenly pictures and draws have come lately, for the speed check. */
void SessionJitter(char *out, unsigned size);

#endif /* OGBP_SESSION_H */
