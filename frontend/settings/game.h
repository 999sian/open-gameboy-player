/*
 * libgcfrontend: per-game settings. While a game is open, some of the
 * program's options (the ones named to GameInit) belong to that game: they
 * are kept in a file of its own, and the normal values are put back when it
 * is closed. All other options stay shared.
 *
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this
 * file, You can obtain one at https://mozilla.org/MPL/2.0/.
 *
 * Copyright (c) 2026 Open GameBoy Player contributors.
 */

#ifndef GCF_GAME_H
#define GCF_GAME_H

#include <stdbool.h>
#include <stddef.h>
#include "options.h"

#define GAME_NAME_MAX 24

/* keys ends with NULL. Keys the program doesn't have are ignored. */
void GameInit(const option_t *opts, unsigned count, const char *const *keys);
/* Whether option o is one a game can have its own value of. */
bool GameHas(const option_t *o);

/* Remembers the normal values. Set the game's own with GameSet afterwards. */
void GameOpen(void);
/* Puts the normal values back. */
void GameClose(void);
bool GameActive(void);
/* A line of a game's file. False if a game can't have that setting. */
bool GameSet(const char *key, const char *value);

/* As OptionsFormat: the game's file, and the normal settings (every option,
 * with the remembered values while a game is open). */
int GameFormat(char *buf, size_t size);
int GameFormatNormal(char *buf, size_t size);

/* Names are file names: letters, digits, space and '-'. GameNameValid
 * also wants no space at either end and at most GAME_NAME_MAX characters. */
bool GameNameValid(const char *name);
/* Editing with a D-pad: the character at pos goes dir (+1 or -1) steps
 * through the list. name has GAME_NAME_MAX + 1 bytes; pos may be its end. */
void GameNameStep(char *name, unsigned pos, int dir);
/* Trims the spaces at both ends, in place. */
void GameNameTrim(char *name);

#endif /* GCF_GAME_H */
