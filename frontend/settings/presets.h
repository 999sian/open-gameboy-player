/*
 * libgcfrontend: profiles (Standard, Speedrun, High-Fidelity) and display
 * presets, after gbi-notes/10 §8. GBI ships its Speedrunning and
 * High-Fidelity editions as separate programs and its display set-ups as
 * .cli files; here each is a bundle of ordinary settings ("key = token"
 * pairs, as in settings.ini). Choosing one sets them; changing any of them
 * afterwards makes the menu show "Custom".
 *
 * A display preset (direct HDMI, OSSC, RetroTINK-4K, ...) sets the
 * settings its display chain needs; those keys then belong to it, so a
 * profile neither changes them nor is "Custom" because of them. Keys the
 * program doesn't have are skipped, and a pair can be for one program only
 * (SameBoy GC's emulator or Open GameBoy Player's Game Boy Player).
 *
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this
 * file, You can obtain one at https://mozilla.org/MPL/2.0/.
 *
 * Copyright (c) 2026 Open GameBoy Player contributors.
 */

#ifndef GCF_PRESETS_H
#define GCF_PRESETS_H

#include <stdbool.h>
#include "options.h"

#define QUICK_COUNT 6
extern const char *const quick_names[QUICK_COUNT], *const quick_help[QUICK_COUNT];
void PresetsQuick(unsigned index);

enum { PRESET_HOST_EMU = 1, PRESET_HOST_GBP = 2 };

typedef struct {
	const char *key, *value;
	unsigned hosts; /* PRESET_HOST_*, 0 for both */
} preset_pair_t;

typedef struct {
	const char *token, *name;
	const char *source;           /* where it comes from (GBI notes, .cli file) */
	const preset_pair_t *pairs;   /* ends with a NULL key */
} preset_t;

enum { PRESET_STANDARD, PRESET_SPEEDRUN, PRESET_HIFI, PRESET_PROFILE_COUNT };
extern const preset_t preset_profiles[PRESET_PROFILE_COUNT];
extern const char *const preset_profile_tokens[PRESET_PROFILE_COUNT];
extern const char *const preset_profile_names[PRESET_PROFILE_COUNT];

/* Display presets; 0 is "none" (no bundle). */
#define PRESET_DISPLAY_COUNT 14
extern const preset_t preset_displays[PRESET_DISPLAY_COUNT];
extern const char *const preset_display_tokens[PRESET_DISPLAY_COUNT];
extern const char *const preset_display_names[PRESET_DISPLAY_COUNT];

/*
 * Registers the program's option table, which program it is, and the two
 * ints holding the chosen profile and display preset (they are options in
 * the table too, keys "profile" and "display", with value_name set to
 * PresetsProfileValueName / PresetsDisplayValueName).
 */
void PresetsInit(const option_t *opts, unsigned count, unsigned host, int *profile, int *display);

/* Sets the chosen bundle's settings. Return how many were set. */
unsigned PresetsApplyProfile(void);
unsigned PresetsApplyDisplay(void);

/* Whether every setting of the chosen bundle has its value. */
bool PresetsProfileMatches(void);
bool PresetsDisplayMatches(void);

/* After loading or changing settings: if the chosen bundle no longer
 * matches but another one does, chooses that one. */
void PresetsRefresh(void);

/* Chooses the display preset the settings match with the most pairs (0,
 * none, if none matches). Returns it. */
int PresetsMatchDisplay(void);

/* The menu text: the bundle's name, or "Custom". */
const char *PresetsProfileValueName(void);
const char *PresetsDisplayValueName(void);

/* After the menu (or a settings.ini line) changed o: sets the bundle if o
 * is the profile or display option. True if it did (many settings may have
 * changed). */
bool PresetsOptionChanged(const option_t *o);

/* For a settings.ini reader: key = value, applying the bundle when the key
 * is "profile" or "display", so lines after it override it (file order).
 * False if the key or value is unknown. */
bool PresetsSet(const char *key, const char *value);

/* The value a bundle gives key on this program, or NULL. */
const char *PresetsValue(const preset_t *p, const char *key);

#endif /* GCF_PRESETS_H */
