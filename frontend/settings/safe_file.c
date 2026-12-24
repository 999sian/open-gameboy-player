/*
 * Copyright (c) 2026 Open GameBoy Player contributors.
 *
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this
 * file, You can obtain one at https://mozilla.org/MPL/2.0/.
 */

/* Replacing a file so that a power cut, a pulled card or one that refuses to
 * write leaves the old version or the new one, and the next try works.
 *
 * The new version goes into "<file>.new" first, with a checksum behind it, and
 * is read back. Only then is the file itself emptied, written and read back,
 * and .new deleted. If that is cut off, the next start finishes it.
 *
 * Nothing is renamed: the FAT library writes the sectors of a rename in an
 * order of its own, and a power cut could take both names. And the folder must
 * never name space that the FAT calls free: another file would get it, and
 * lose it when ours is deleted. So a file is emptied before it is deleted or
 * written again, and the folder gets its length last. */
#include "safe_file.h"
#include <errno.h>
#include <fcntl.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <sys/time.h>
#include <time.h>
#include <unistd.h>

#define MAGIC 0x4e455731u

/* Behind the data in .new */
typedef struct {
	uint32_t magic, crc;
} trailer_t;

static bool sibling(char *out, size_t cap, const char *path, const char *suffix)
{
	int n = snprintf(out, cap, "%s%s", path, suffix);
	return n > 0 && (size_t)n < cap;
}

static uint32_t checksum(const uint8_t *p, size_t n)
{
	static const uint32_t table[16] = {
		0x00000000, 0x1db71064, 0x3b6e20c8, 0x26d930ac, 0x76dc4190, 0x6b6b51f4, 0x4db26158, 0x5005713c,
		0xedb88320, 0xf00f9344, 0xd6d6a3e8, 0xcb61b38c, 0x9b64c2b0, 0x86d3d2d4, 0xa00ae278, 0xbdbdf21c,
	};
	uint32_t crc = ~0u;
	for (; n--; p++) {
		crc = table[(crc ^ *p) & 15] ^ crc >> 4;
		crc = table[(crc ^ *p >> 4) & 15] ^ crc >> 4;
	}
	return ~crc;
}

/* The library reads and writes there in one go. From other addresses it goes
 * through its cache, 4 KB at a time. */
static void *buffer(size_t size)
{
	return aligned_alloc(32, (size + 32) & ~(size_t)31);
}

/* ---- Writing ---- */

/* All that the library still holds back goes to the card. fsync does that
 * only for a file that has changed since the last one, even if that failed.
 * Setting a time always does. A driver without times (FlippyDrive's) holds
 * nothing back. */
static bool flush(const char *path)
{
	for (unsigned tries = 0; tries < 3; tries++)
		if (!utimes(path, NULL) || errno == ENOSYS)
			return true;
	return false;
}

/* Files the library couldn't close, because the card took nothing more.
 * Letting go of them would lock their names until the next start, so they
 * stay open until the card works again. Plus one: 0 is none. */
static int held[8];

static bool hold(int fd)
{
	for (unsigned i = 0; i < sizeof held / sizeof held[0]; i++) {
		int none = 0;
		if (__atomic_compare_exchange_n(&held[i], &none, fd + 1, false, __ATOMIC_ACQ_REL, __ATOMIC_ACQUIRE))
			return true;
	}
	return false;
}

static void let_go(bool anyway)
{
	for (unsigned i = 0; i < sizeof held / sizeof held[0]; i++) {
		int fd = __atomic_exchange_n(&held[i], 0, __ATOMIC_ACQ_REL) - 1;
		if (fd >= 0 && (!fsync(fd) || anyway || !hold(fd)))
			close(fd);
	}
}

void StorageForget(void)
{
	let_go(true);
}

static bool finish(int fd, const char *path)
{
	bool ok = !fsync(fd) || (!fsync(fd) && flush(path));
	if (!ok && fsync(fd) && hold(fd))
		return false;
	return !close(fd) && ok;
}

/* Makes it, or empties it. size: what it has now, or -1. If that is nothing,
 * the card may not know it yet. */
static bool empty(const char *path, off_t size)
{
	if (!size)
		return flush(path);
	int fd = open(path, O_WRONLY | O_CREAT | O_TRUNC, 0666);
	return fd >= 0 && finish(fd, path);
}

/* beside: another file on the same card, for the flush */
static bool drop(const char *path, const char *beside)
{
	struct stat st;
	if (stat(path, &st))
		return errno == ENOENT;
	return empty(path, st.st_size) && (!remove(path) || flush(beside));
}

/* A rename that failed may have happened all the same, only not on the card. */
static bool moved(const char *from, const char *to)
{
	struct stat st;
	return !rename(from, to) || (stat(from, &st) && errno == ENOENT && flush(to));
}

/* Would an empty file have room for that much, even as two files? Not every
 * driver can tell. */
static bool room(const char *path, off_t size)
{
	struct stat st;
	int fd = open(path, O_WRONLY);
	if (fd < 0)
		return false;
	if (!fstat(fd, &st))
		size += st.st_blksize;
	bool ok = ftruncate(fd, size) ? errno == ENOSYS : lseek(fd, 0, SEEK_END) == size;
	return !(ftruncate(fd, 0) && errno != ENOSYS) & finish(fd, path) & ok;
}

static bool put(int fd, const void *data, size_t size)
{
	for (const uint8_t *p = data; size;) {
		ssize_t n = write(fd, p, size);
		if (n <= 0)
			return false;
		p += n;
		size -= n;
	}
	return true;
}

/* spare: there must be room for that much more than the file takes */
static bool store(const char *path, const void *data, size_t size, const trailer_t *end, off_t spare)
{
	struct stat st;
	size_t behind = end ? sizeof *end : 0;
	if (!empty(path, stat(path, &st) ? -1 : st.st_size))
		return false;
	if (spare && !room(path, size + behind + spare))
		return false;
	int fd = open(path, O_WRONLY);
	if (fd < 0)
		return false;
	/* In one go, if there is the memory for that. */
	uint8_t *all = buffer(size + behind);
	if (all)
		memcpy(all, data, size);
	if (all && end)
		memcpy(all + size, end, behind);
	bool ok = (all ? put(fd, all, size + behind) : put(fd, data, size) && put(fd, end, behind)) && flush(path);
	free(all);
	return finish(fd, path) && ok;
}

/* ---- Reading ---- */

static bool get(int fd, void *out, size_t size)
{
	for (uint8_t *p = out; size;) {
		ssize_t n = read(fd, p, size);
		if (n <= 0)
			return false;
		p += n;
		size -= n;
	}
	return true;
}

/* All of a file, or NULL */
static uint8_t *load(const char *path, size_t *size)
{
	int fd = open(path, O_RDONLY);
	if (fd < 0)
		return NULL;
	off_t length = lseek(fd, 0, SEEK_END);
	uint8_t *data = length >= 0 ? buffer(length) : NULL;
	if (data && (lseek(fd, 0, SEEK_SET) || !get(fd, data, length))) {
		free(data);
		data = NULL;
	}
	close(fd);
	*size = length;
	return data;
}

static bool same(const char *path, const void *data, size_t size, const trailer_t *end)
{
	_Alignas(32) uint8_t block[4096];
	int fd = open(path, O_RDONLY);
	if (fd < 0)
		return false;
	bool ok = lseek(fd, 0, SEEK_END) == (off_t)(size + (end ? sizeof *end : 0)) && !lseek(fd, 0, SEEK_SET);
	for (const uint8_t *p = data; ok && size;) {
		size_t n = size < sizeof block ? size : sizeof block;
		ok = get(fd, block, n) && !memcmp(block, p, n);
		p += n;
		size -= n;
	}
	ok = ok && (!end || (get(fd, block, sizeof *end) && !memcmp(block, end, sizeof *end)));
	close(fd);
	return ok;
}

static bool store_checked(const char *path, const void *data, size_t size, const trailer_t *end, off_t spare)
{
	return store(path, data, size, end, spare) && same(path, data, size, end);
}

/* ---- Finishing what was cut off ---- */

typedef enum {
	SETTLED, /* the file is as it should be */
	CUT_OFF, /* it isn't, and that can't be changed now: .new stays, it may be the only whole version */
	NO_CARD, /* can't tell */
} settled_t;

/* Before the file is written while an older .new is still needed. Emptied
 * first, then .new gets a new time: if the writing is cut off, the next start
 * must see it. */
static bool begin_again(const char *path, const char *new)
{
	return empty(path, -1) && flush(new);
}

static settled_t settle(const char *path, const char *new)
{
	struct stat is, was;
	if (stat(new, &is))
		return errno == ENOENT ? SETTLED : NO_CARD;
	bool there = !stat(path, &was);
	if (!there && errno != ENOENT)
		return NO_CARD;

	/* Was the file cut off while .new was being put in its place? Then it
	 * is missing, empty, or of the same moment, whatever is in it: the
	 * length can arrive before the last of the data, or before the list of
	 * its clusters. Any other is whole, the old version or one put there
	 * since. A drive without times has only the one moment. */
	double later = there && was.st_size ? difftime(was.st_mtime, is.st_mtime) : 0;
	if (later >= 0 && later <= 120 && is.st_size >= (off_t)sizeof(trailer_t)) {
		trailer_t end;
		size_t size;
		uint8_t *data = load(new, &size);
		if (!data)
			return CUT_OFF;
		size -= sizeof end;
		memcpy(&end, data + size, sizeof end);
		bool whole = end.magic == MAGIC && end.crc == checksum(data, size);
		bool ok = !whole || same(path, data, size, NULL) ||
		          (begin_again(path, new) && store_checked(path, data, size, NULL, 0));
		free(data);
		if (!ok)
			return CUT_OFF;
	}
	drop(new, path);
	return SETTLED;
}

/* Up to version 0.2.0 the file was renamed to .bak, then .tmp to the file.
 * Both there and no file: that was cut off, and .tmp is whole. */
static bool recover_old(const char *path, const char *new)
{
	struct stat st;
	size_t size;
	char backup[1152], tmp[1152];
	if (!sibling(backup, sizeof backup, path, ".bak") || !sibling(tmp, sizeof tmp, path, ".tmp") ||
	    stat(backup, &st) || stat(tmp, &st))
		return false;
	uint8_t *data = load(tmp, &size);
	trailer_t end = { MAGIC, data ? checksum(data, size) : 0 };
	bool ok = data && store_checked(new, data, size, &end, 0);
	free(data);
	if (ok) {
		drop(tmp, new);
		drop(backup, new);
		ok = settle(path, new) == SETTLED;
	} else
		drop(new, tmp);
	if (!ok)
		errno = EIO;
	return ok;
}

/* ---- What the programs call ---- */

bool StorageRecover(const char *path)
{
	struct stat st;
	char new[1152];
	let_go(false);
	if (!sibling(new, sizeof new, path, ".new")) {
		errno = ENAMETOOLONG;
		return false;
	}
	if (settle(path, new) != SETTLED) {
		errno = EIO;
		return false;
	}
	if (stat(path, &st))
		return errno == ENOENT && recover_old(path, new);
	if (!st.st_size)
		errno = ENOENT;
	return st.st_size;
}

bool StorageReplace(const char *path, const void *data, size_t size)
{
	char new[1152];
	struct stat st;
	let_go(false);
	if (!sibling(new, sizeof new, path, ".new"))
		return false;
	settled_t before = settle(path, new);
	if (before == NO_CARD)
		return false;

	if (before == SETTLED) {
		/* Once the file is emptied there is no way back, so what the new
		 * version needs beyond its space must be free as well. */
		off_t had = stat(path, &st) ? 0 : st.st_size, spare = (off_t)size > had ? (off_t)size - had : 0;
		trailer_t end = { MAGIC, checksum(data, size) };
		if (!store_checked(new, data, size, &end, spare)) {
			drop(new, path);
			return false;
		}
	} else if (!begin_again(path, new)) /* straight to the file: it can only get better */
		return false;
	/* From here on .new counts, even if this fails. */
	if (!store_checked(path, data, size, NULL, 0))
		return false;
	drop(new, path);
	return true;
}

bool StorageInstall(const char *path, const void *data, size_t size)
{
	struct stat st;
	char next[1152], backup[1152];
	let_go(false);
	if (!sibling(next, sizeof next, path, ".next") || !sibling(backup, sizeof backup, path, ".bak"))
		return false;
	bool ok = store_checked(next, data, size, NULL, 0);
	bool there = ok && !stat(path, &st);
	ok = ok && (there || errno == ENOENT) && (!there || (drop(backup, path) && moved(path, backup))) && moved(next, path);
	for (unsigned tries = 0; there && stat(path, &st) && tries < 3; tries++)
		moved(backup, path); /* better the old one than none */
	if (!ok)
		drop(next, path);
	return ok;
}
