/*
 * Copyright (c) 2026 Open GameBoy Player contributors.
 *
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this
 * file, You can obtain one at https://mozilla.org/MPL/2.0/.
 */

/* FAT does not reliably support replacing a file with rename(). The new
 * copy is written and verified as .tmp, the old one moved to .bak, then
 * .tmp renamed into place and .bak removed. */
#include "safe_file.h"
#include <unistd.h>
#include <errno.h>
#include <stdio.h>
#include <string.h>
#include <sys/stat.h>

static bool sibling(char *out, size_t cap, const char *path, const char *suffix)
{
	int n = snprintf(out, cap, "%s%s", path, suffix);
	return n > 0 && (size_t)n < cap;
}

/* Only an interrupted StorageReplace leaves both siblings: the main file
 * was moved to .bak only after .tmp was written and verified, so .tmp is
 * the newest complete copy. Anything else missing was deleted on purpose
 * (a fresh start, settings reset) and stays so. */
bool StorageRecover(const char *path)
{
	struct stat st;
	char backup[1152], tmp[1152];
	if (!stat(path, &st))
		return true;
	if (errno != ENOENT || !sibling(backup, sizeof backup, path, ".bak") ||
	    !sibling(tmp, sizeof tmp, path, ".tmp"))
		return false;
	if (stat(backup, &st) || stat(tmp, &st))
		return false;
	if (!rename(tmp, path)) {
		remove(backup);
		return true;
	}
	return rename(backup, path) == 0;
}

static bool matches(const char *path, const unsigned char *data, size_t size)
{
	FILE *f = fopen(path, "rb");
	if (!f)
		return false;
	unsigned char block[1024];
	while (size) {
		size_t n = size < sizeof block ? size : sizeof block;
		if (fread(block, 1, n, f) != n || memcmp(block, data, n))
			break;
		size -= n;
		data += n;
	}
	bool ok = !size && fgetc(f) == EOF && !ferror(f);
	return fclose(f) == 0 && ok;
}

static bool write_temp(const char *path, const void *data, size_t size)
{
	FILE *f = fopen(path, "wb");
	if (!f)
		return false;
	bool ok = fwrite(data, 1, size, f) == size && fflush(f) == 0 && fsync(fileno(f)) == 0;
	return fclose(f) == 0 && ok;
}

bool StorageReplace(const char *path, const void *data, size_t size)
{
	char tmp[1152], backup[1152];
	if (!sibling(tmp, sizeof tmp, path, ".tmp") ||
	    !sibling(backup, sizeof backup, path, ".bak"))
		return false;
	if (!write_temp(tmp, data, size) || !matches(tmp, data, size)) {
		remove(tmp);
		return false;
	}
	struct stat st;
	bool existing = stat(path, &st) == 0;
	if (existing) {
		if ((remove(backup) && errno != ENOENT) || rename(path, backup))
			goto fail;
	} else if (errno != ENOENT)
		goto fail;
	if (!rename(tmp, path)) {
		remove(backup); /* done with: the new copy is whole */
		return true;
	}
	if (existing)
		rename(backup, path);
fail:
	remove(tmp);
	return false;
}
