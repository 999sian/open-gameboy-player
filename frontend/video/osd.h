/*
 * SameBoy GC: on-screen display over the running game: the frame rate,
 * the speed and short messages ("State saved", "Movie playing").
 *
 * Copyright (c) 2026 SameBoy GC contributors.
 *
 * Moved from SameBoy GC into Open GameBoy Player's shared frontend: the
 * modes are defined here, the speed is against FrontendSourceRate(), and the
 * program sets the second readout line (OSDSetInfo). Later, the input viewer
 * and frame counter of the Speedrun profile.
 *
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this
 * file, You can obtain one at https://mozilla.org/MPL/2.0/.
 */

#ifndef SBGC_OSD_H
#define SBGC_OSD_H

#include <stdbool.h>
#include <stdint.h>

/* Modes: off shows only hotkey feedback and the status lines. */
enum { OSD_OFF, OSD_MESSAGES, OSD_FPS, OSD_COUNT };

void OSDSetMode(int mode);

/* Shows a message for about two seconds of play. Ignored while the OSD is off. */
void OSDMessage(const char *fmt, ...) __attribute__((format(printf, 1, 2)));
/* The same, shown even with the OSD off: feedback for a hotkey the player
 * pressed (screenshot saved, recording started). */
void OSDNotify(const char *fmt, ...) __attribute__((format(printf, 1, 2)));

/* Persistent lines, shown whatever the setting while set (empty or NULL
 * clears): the status at the bottom (rewind, fast-forward, slow motion) and
 * a top-right corner tag (REC 0:42). */
void OSDSetStatus(const char *text);
void OSDSetCorner(const char *text);

/* Call once per source frame (emulated, or captured; cheap: it counts for
 * the speed readout). */
void OSDFrameRun(void);
/* Account for multiple source frames even when only the last was shown. */
void OSDFramesRun(unsigned n);

/* A line under the frame-rate readout, shown with it (e.g. "movie 42%");
 * NULL or empty for none. */
void OSDSetInfo(const char *text);

/* Two more lines under those (Open GameBoy Player's speed check), shown
 * whatever the setting while the first is set. */
void OSDSetReport(const char *first, const char *second);

/*
 * Input viewer (GBI SR's --osd-input, gbi-notes/10 §2.6): where it goes
 * (tables.h VIEWER_*), and per source frame the keys that frame got, after
 * all mapping, cancelling and turbo (or a movie's), as GBP KEYPAD bits:
 * A B Select Start Right Left Up Down L R from bit 0. It is drawn into the
 * frame before the EFB copy, so a capture shows each frame's keys.
 * shoulders: draw L and R (GBA games).
 */
void OSDSetInputViewer(int position);
void OSDSetInput(unsigned gba_keys, bool shoulders);

/* Frame counter: frames since reset (or power-on) and the time they make
 * at the source's rate, under the frame-rate readout. */
void OSDSetFrameCounter(bool on);
void OSDSetFrameCount(unsigned frames);

/* Between FrontendDrawStart and FrontendDrawEnd, after the game picture.
 * Records the overlay display list, so it goes before any menu's. */
void OSDDraw(void);

#endif /* SBGC_OSD_H */
