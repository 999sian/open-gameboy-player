/*
 * libgcfrontend: settings tables and "key = value" lines (see options.h).
 *
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this
 * file, You can obtain one at https://mozilla.org/MPL/2.0/.
 *
 * Copyright (c) 2026 Open GameBoy Player contributors.
 */

#include <ctype.h>
#include <stdio.h>
#include <string.h>
#include <strings.h>
#include "options.h"

char *OptionsTrim(char *s)
{
	while (isspace((unsigned char)*s))
		s++;
	char *end = s + strlen(s);
	while (end > s && isspace((unsigned char)end[-1]))
		*--end = '\0';
	return s;
}

bool OptionsSplit(char *line, char **key, char **value)
{
	char *eq = strchr(line, '=');
	if (!eq || line[0] == '#' || line[0] == ';')
		return false;
	*eq = '\0';
	*key = OptionsTrim(line);
	*value = OptionsTrim(eq + 1);
	return true;
}

const option_t *OptionsFind(const option_t *opts, unsigned count, const char *key)
{
	for (unsigned i = 0; i < count; i++)
		if (!strcmp(key, opts[i].key))
			return &opts[i];
	return NULL;
}

bool OptionsSet(const option_t *opts, unsigned count, const char *key, const char *value)
{
	const option_t *o = OptionsFind(opts, count, key);
	if (!o)
		return false;
	for (int v = 0; v < o->count; v++) {
		if (!strcasecmp(value, o->tokens[v])) {
			*o->value = v;
			return true;
		}
	}
	return false;
}

const char *OptionsValueName(const option_t *o)
{
	const char *name = o->value_name ? o->value_name() : NULL;
	return name ? name : o->names[*o->value];
}

int OptionsFormat(const option_t *opts, unsigned count, char *buf, size_t size)
{
	int n = 0;
	for (unsigned i = 0; i < count; i++) {
		const option_t *o = &opts[i];
		int m = snprintf(n < (int)size ? buf + n : NULL, n < (int)size ? size - n : 0, "%s = %s\n",
			o->key, o->tokens[*o->value]);
		if (m < 0)
			return m;
		n += m;
	}
	return n;
}
