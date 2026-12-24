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

/* Files that are worth keeping, on cards that may be pulled, full or refuse
 * to write. The folder must exist. */

/* Writes it. Whatever happens on the way, the old version or the new one is
 * there afterwards, and the next try works. That takes room for one more. */
bool StorageReplace(const char *path, const void *data, size_t size);
/* Before reading such a file: finishes what a power cut interrupted. True if
 * there is something to read. If not, errno is ENOENT if there is no such
 * file. Anything else: there may be one that can't be read just now, so don't
 * go on as if there were none, and don't write over it. */
bool StorageRecover(const char *path);
/* As StorageReplace, for the program's own file, which can't be finished
 * later: it is only away for the moment between two renames. The old version
 * stays as <file>.bak. */
bool StorageInstall(const char *path, const void *data, size_t size);
/* Before the card is unmounted: closes what it refused to close. */
void StorageForget(void);
#endif
