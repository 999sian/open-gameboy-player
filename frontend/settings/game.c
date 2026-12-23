/*
 * libgcfrontend: per-game settings (see game.h).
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
#include "game.h"

#define MAX_KEYS 32

static const option_t *table;
static unsigned table_count, own_count;
static struct {
	const option_t *option;
	int normal;
} own[MAX_KEYS];
static bool active;

void GameInit(const option_t *opts, unsigned count, const char *const *keys)
{
	table = opts;
	table_count = count;
	own_count = 0;
	active = false;
	for (; *keys && own_count < MAX_KEYS; keys++) {
		const option_t *o = OptionsFind(opts, count, *keys);
		if (o)
			own[own_count++].option = o;
	}
}

static int find(const option_t *o)
{
	for (unsigned i = 0; i < own_count; i++)
		if (own[i].option == o)
			return (int)i;
	return -1;
}

bool GameHas(const option_t *o)
{
	return find(o) >= 0;
}

void GameOpen(void)
{
	if (active)
		GameClose();
	for (unsigned i = 0; i < own_count; i++)
		own[i].normal = *own[i].option->value;
	active = true;
}

void GameClose(void)
{
	if (!active)
		return;
	for (unsigned i = 0; i < own_count; i++)
		*own[i].option->value = own[i].normal;
	active = false;
}

bool GameActive(void)
{
	return active;
}

bool GameSet(const char *key, const char *value)
{
	return GameHas(OptionsFind(table, table_count, key)) && OptionsSet(table, table_count, key, value);
}

static int format(char *buf, size_t size, bool game)
{
	int n = 0;
	for (unsigned i = 0; i < table_count; i++) {
		const option_t *o = &table[i];
		int k = find(o);
		if (game && k < 0)
			continue;
		int value = !game && active && k >= 0 ? own[k].normal : *o->value;
		size_t room = (size_t)n < size ? size - n : 0;
		int m = snprintf(room ? buf + n : NULL, room, "%s = %s\n", o->key, o->tokens[value]);
		if (m < 0)
			return m;
		n += m;
	}
	return n;
}

int GameFormat(char *buf, size_t size)       { return format(buf, size, true); }
int GameFormatNormal(char *buf, size_t size) { return format(buf, size, false); }

static const char letters[] = " ABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789-";

bool GameNameValid(const char *name)
{
	size_t n = strlen(name);
	if (!n || n > GAME_NAME_MAX || name[0] == ' ' || name[n - 1] == ' ')
		return false;
	for (; *name; name++)
		if (!strchr(letters, toupper((unsigned char)*name)))
			return false;
	return true;
}

void GameNameStep(char *name, unsigned pos, int dir)
{
	size_t len = strlen(name);
	int count = (int)sizeof letters - 1;
	if (pos >= GAME_NAME_MAX || pos > len)
		return;
	if (pos == len) {
		name[pos] = ' ';
		name[pos + 1] = '\0';
	}
	const char *at = strchr(letters, toupper((unsigned char)name[pos]));
	int i = at ? (int)(at - letters) : 0;
	name[pos] = letters[(i + dir + count) % count];
}

void GameNameTrim(char *name)
{
	char *start = OptionsTrim(name);
	memmove(name, start, strlen(start) + 1);
}
