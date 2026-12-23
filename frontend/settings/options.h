/*
 * libgcfrontend: the settings machinery shared by Open GameBoy Player and
 * SameBoy GC. A program describes its settings as a table of options, each
 * an int that takes one of `count` values with a settings.ini token and a
 * menu name. This file reads and writes "key = token" lines against such a
 * table; the program keeps its own storage, menus and apply rules.
 *
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this
 * file, You can obtain one at https://mozilla.org/MPL/2.0/.
 *
 * Copyright (c) 2026 Open GameBoy Player contributors.
 */

#ifndef GCF_OPTIONS_H
#define GCF_OPTIONS_H

#include <stdbool.h>
#include <stddef.h>

typedef struct {
	const char *key;              /* settings.ini key */
	const char *label;            /* menu label */
	const char *section;          /* menu section */
	int *value;
	int count;
	const char *const *tokens;    /* settings.ini values */
	const char *const *names;     /* menu values */
	int apply;                    /* the program's own APPLY_* */
	bool (*available)(void);      /* NULL, or false to hide it from the menu */
	const char *(*value_name)(void); /* NULL, or the menu text for the value
	                                  * instead of names[*value] (presets.h:
	                                  * "Custom") */
} option_t;

/* Strips leading and trailing white space, in place. */
char *OptionsTrim(char *s);

/* Splits a "key = value" line, in place. False for comments ('#' or ';'
 * first) and lines without '='. */
bool OptionsSplit(char *line, char **key, char **value);

/* The option with this key, or NULL. */
const option_t *OptionsFind(const option_t *opts, unsigned count, const char *key);

/* Sets the option `key` to the value whose token is `value` (case
 * ignored). False if there is no such option or token. */
bool OptionsSet(const option_t *opts, unsigned count, const char *key, const char *value);

/* The menu text for the option's value: value_name() if set, else
 * names[*value]. */
const char *OptionsValueName(const option_t *o);

/* Writes one "key = token" line per option into buf. Returns the length it
 * needed, as snprintf does. */
int OptionsFormat(const option_t *opts, unsigned count, char *buf, size_t size);

#endif /* GCF_OPTIONS_H */
