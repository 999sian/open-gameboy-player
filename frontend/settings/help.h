/*
 * libgcfrontend: one-line explanations of the settings, by settings.ini
 * key, for the menus' help line; and the pages (sections) of an option
 * table.
 *
 * Copyright (c) 2026 Open GameBoy Player contributors.
 *
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this
 * file, You can obtain one at https://mozilla.org/MPL/2.0/.
 */

#ifndef GCF_HELP_H
#define GCF_HELP_H

#include "options.h"

typedef struct {
	const char *key;
	const char *text;   /* at most 70 characters */
} options_help_t;

extern const options_help_t options_help[];
extern const unsigned options_help_count;

/* The sentence for a settings.ini key, or NULL. */
const char *OptionsHelp(const char *key);

/* The distinct sections of the options shown (available() true), in
 * order of first appearance. Returns how many were written to out. */
unsigned OptionsSections(const option_t *opts, unsigned n, const char **out, unsigned max);

#endif /* GCF_HELP_H */
