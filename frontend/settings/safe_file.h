/*
 * Copyright (c) 2026 Open GameBoy Player contributors.
 *
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this
 * file, You can obtain one at https://mozilla.org/MPL/2.0/.
 */

#ifndef GCF_SAFE_FILE_H
#define GCF_SAFE_FILE_H
#include <stdbool.h>
#include <stddef.h>

/* Parent directory must exist. Keep one verified prior generation on FAT. */
bool StorageReplace(const char *path, const void *data, size_t size);
bool StorageRecover(const char *path);
#endif
