/*
 * Copyright (c) 2026 Open GameBoy Player contributors.
 *
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this
 * file, You can obtain one at https://mozilla.org/MPL/2.0/.
 */

/* Host test: files on a card that refuses to write or to read, garbles what
 * it stores, is full or loses its power, at every possible moment.
 *
 * The card is a model with the habits of the console's FAT library, on a bad
 * day:
 * - Whole sectors go to the card at once. The last piece of a file, and what
 *   the folder says about it, go to the library's cache when the file is
 *   synced or closed, and then to the card, the folder first.
 * - fsync and close do that only for a file that has changed since the last
 *   time, even if the cache couldn't be sent then. Anything else that sends
 *   the cache sends all of it.
 * - A file that can't be closed properly is locked until the next start, and
 *   so is one that is still open.
 * - A refused write leaves the library with a length for data that isn't
 *   there.
 * - Renames reach the card in two steps, and in between the file has no name.
 *   One that failed may have happened all the same, only not on the card. */
#include <errno.h>
#include <fcntl.h>
#include <setjmp.h>
#include <stdarg.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <sys/time.h>
#include <time.h>
#include <unistd.h>

static unsigned checks, failures;
static char doing[160]; /* for the message */
#define CHECK(c) do { \
	checks++; \
	if (!(c) && failures++ < 20) \
		printf("FAIL %s:%d %s (%s)\n", __FILE__, __LINE__, #c, doing); \
} while (0)

/* ---- The card ---- */

#define FILES  8
#define MOST   9000
#define PIECE  2048 /* goes to the card in one write */
#define SECTOR 512

typedef struct {
	char name[40]; /* "" is none */
	size_t size;
	time_t time;
	uint8_t data[MOST];
} file_t;

static file_t lib[FILES], card[FILES]; /* the folder, for the library and on the card */
static struct {
	size_t length; /* as an open file knows it; the folder learns of it later */
	size_t sent;   /* the card has the data up to here, */
	size_t cached; /* and the cache up to here */
	bool changed, locked;
} state[FILES];
static struct {
	int file; /* plus one */
	size_t at;
	bool writes;
} opened[16];
static time_t now;
static size_t capacity;
static bool renames; /* they are allowed */

/* Writes to the card are counted, and so are reads. */
static unsigned writes, refuse_from, refuse_until, garble_at, cut_at;
static unsigned reads, unread_from, unread_until;
static jmp_buf power_cut;

static void trouble_free(void)
{
	writes = reads = 0;
	refuse_from = refuse_until = unread_from = unread_until = 0;
	garble_at = cut_at = ~0u;
	capacity = FILES * MOST;
}

static bool write_step(void)
{
	unsigned n = writes++;
	now++;
	if (n == cut_at)
		longjmp(power_cut, 1);
	if (n >= refuse_from && n < refuse_until) {
		errno = EIO;
		return false;
	}
	return true;
}

static bool read_step(void)
{
	unsigned n = reads++;
	if (n >= unread_from && n < unread_until) {
		errno = EIO;
		return false;
	}
	return true;
}

static int fails(int why)
{
	errno = why;
	return -1;
}

static bool send_data(int i, size_t to)
{
	while (state[i].sent < to) {
		size_t from = state[i].sent, n = to - from < PIECE ? to - from : PIECE;
		if (writes == cut_at)
			memcpy(card[i].data + from, lib[i].data + from, n / 2);
		if (writes == garble_at)
			lib[i].data[from + n / 2] ^= 4;
		if (!write_step())
			return false;
		memcpy(card[i].data + from, lib[i].data + from, n);
		state[i].sent += n;
	}
	return true;
}

static bool send_entry(int i)
{
	if (!strcmp(lib[i].name, card[i].name) && lib[i].size == card[i].size && lib[i].time == card[i].time)
		return true;
	if (!write_step())
		return false;
	strcpy(card[i].name, lib[i].name);
	card[i].size = lib[i].size;
	card[i].time = lib[i].time;
	return true;
}

/* All that the cache holds. */
static bool send_all(void)
{
	bool ok = true;
	for (int i = 0; i < FILES; i++)
		ok &= send_entry(i);
	for (int i = 0; i < FILES; i++)
		ok &= send_data(i, state[i].cached);
	return ok;
}

static int find(const char *name)
{
	for (int i = 0; i < FILES; i++)
		if (!strcmp(lib[i].name, name))
			return i;
	return -1;
}

static size_t used(void)
{
	size_t n = 0;
	for (int i = 0; i < FILES; i++)
		n += *lib[i].name ? state[i].length : 0;
	return n;
}

static void shorten(int i, size_t to)
{
	state[i].length = to;
	if (state[i].sent > to)
		state[i].sent = to;
	if (state[i].cached > to)
		state[i].cached = to;
	state[i].changed = true;
}

static int card_open(const char *name, int flags, ...)
{
	int i = find(name), fd = 0;
	bool writing = (flags & O_ACCMODE) != O_RDONLY;
	if (!read_step())
		return -1;
	if (i >= 0) {
		for (unsigned o = 0; o < sizeof opened / sizeof *opened; o++)
			if (opened[o].file == i + 1 && (writing || opened[o].writes))
				return fails(EBUSY);
		if (state[i].locked)
			return fails(EBUSY);
		size_t size = lib[i].size; /* all that a closed file has */
		state[i].length = size;
		state[i].sent = state[i].sent < size ? state[i].sent : size;
		state[i].cached = state[i].cached < size ? state[i].cached : size;
	}
	if (i < 0) {
		if (!(flags & O_CREAT))
			return fails(ENOENT);
		i = find("");
		strcpy(lib[i].name, name);
		lib[i].size = 0;
		lib[i].time = now;
		shorten(i, 0);
	}
	if (flags & O_TRUNC) {
		lib[i].size = 0;
		lib[i].time = now;
		shorten(i, 0);
	}
	while (opened[fd].file)
		fd++;
	opened[fd].file = i + 1;
	opened[fd].at = 0;
	opened[fd].writes = writing;
	return fd + 3;
}

#define FD(fd) opened[(fd) - 3]

static int card_fsync(int fd)
{
	int i = FD(fd).file - 1;
	if (!state[i].changed)
		return 0;
	if (!write_step()) /* to make room in the cache */
		return -1;
	state[i].cached = lib[i].size = state[i].length;
	lib[i].time = now;
	state[i].changed = false;
	return send_all() ? 0 : -1;
}

static int card_close(int fd)
{
	int i = FD(fd).file - 1;
	CHECK(FD(fd).file);
	int r = card_fsync(fd);
	FD(fd).file = 0;
	state[i].locked |= r && state[i].changed;
	return r;
}

static ssize_t card_write(int fd, const void *data, size_t size)
{
	int i = FD(fd).file - 1;
	CHECK(FD(fd).writes);
	size_t *at = &FD(fd).at, room = capacity - used() + state[i].length - *at, before = state[i].sent;
	/* Always from the start to the end of an empty file. */
	CHECK(*at == state[i].length && (*at || (!lib[i].size && !card[i].size)));
	if (size > room)
		size = room;
	memcpy(lib[i].data + *at, data, size);
	state[i].length = *at += size;
	bool ok = send_data(i, *at / SECTOR * SECTOR);
	state[i].changed |= ok ? size > 0 : state[i].sent > before;
	if (!ok)
		memset(lib[i].data + state[i].sent, 0xEE, *at - state[i].sent);
	return ok ? (ssize_t)size : -1;
}

static ssize_t card_read(int fd, void *data, size_t size)
{
	int i = FD(fd).file - 1;
	size_t *at = &FD(fd).at, left = state[i].length - *at;
	if (!read_step())
		return -1;
	if (size > left)
		size = left;
	memcpy(data, lib[i].data + *at, size);
	*at += size;
	return size;
}

static off_t card_lseek(int fd, off_t to, int whence)
{
	FD(fd).at = whence == SEEK_END ? state[FD(fd).file - 1].length + to : (size_t)to;
	return FD(fd).at;
}

static int card_ftruncate(int fd, off_t to)
{
	int i = FD(fd).file - 1;
	size_t room = capacity - used() + state[i].length;
	CHECK(FD(fd).writes);
	shorten(i, (size_t)to < room ? (size_t)to : room);
	return 0;
}

static int card_fstat(int fd, struct stat *st)
{
	memset(st, 0, sizeof *st);
	st->st_size = state[FD(fd).file - 1].length;
	st->st_blksize = SECTOR;
	return 0;
}

static int card_stat(const char *name, struct stat *st)
{
	int i = find(name);
	if (!read_step())
		return -1;
	if (i < 0)
		return fails(ENOENT);
	memset(st, 0, sizeof *st);
	st->st_size = lib[i].size;
	st->st_mtime = lib[i].time;
	st->st_blksize = SECTOR;
	return 0;
}

static int card_utimes(const char *name, const struct timeval *when)
{
	int i = find(name);
	(void)when;
	if (i < 0)
		return fails(ENOENT);
	lib[i].time = now;
	return send_all() ? 0 : -1;
}

static int card_remove(const char *name)
{
	int i = find(name);
	if (i < 0)
		return fails(ENOENT);
	if (state[i].locked)
		return fails(EBUSY);
	/* Its space is free at once, but the folder still names it for a while. */
	CHECK(!lib[i].size && !card[i].size);
	lib[i].name[0] = '\0';
	return send_all() ? 0 : -1;
}

static int card_rename(const char *from, const char *to)
{
	int i = find(from);
	CHECK(renames);
	if (i < 0)
		return fails(ENOENT);
	if (find(to) >= 0)
		return fails(EEXIST);
	if (state[i].locked)
		return fails(EBUSY);
	if (!write_step()) /* before anything has changed */
		return -1;
	lib[i].name[0] = '\0';
	bool ok = send_all();
	strcpy(lib[i].name, to);
	return ok && send_all() ? 0 : -1;
}

/* Memory is counted, too, and given back after a power cut. */
static void *blocks[8];
static bool no_memory;

static void *card_alloc(size_t align, size_t size)
{
	unsigned i = 0;
	CHECK(align == 32 && size && !(size % 32));
	if (no_memory)
		return NULL;
	while (blocks[i])
		i++;
	return blocks[i] = aligned_alloc(align, size);
}

static void card_free(void *p)
{
	for (unsigned i = 0; i < sizeof blocks / sizeof *blocks; i++)
		if (blocks[i] == p)
			blocks[i] = NULL;
	free(p);
}

static bool leaks(void)
{
	for (unsigned i = 0; i < sizeof blocks / sizeof *blocks; i++)
		if (blocks[i])
			return true;
	return false;
}

#define open(...)           card_open(__VA_ARGS__)
#define close(fd)           card_close(fd)
#define fsync(fd)           card_fsync(fd)
#define write(fd, p, n)     card_write(fd, p, n)
#define read(fd, p, n)      card_read(fd, p, n)
#define lseek(fd, to, w)    card_lseek(fd, to, w)
#define ftruncate(fd, n)    card_ftruncate(fd, n)
#define stat(name, st)      card_stat(name, st)
#define fstat(fd, st)       card_fstat(fd, st)
#define utimes(name, t)     card_utimes(name, t)
#define remove(name)        card_remove(name)
#define rename(from, to)    card_rename(from, to)
#define aligned_alloc(a, n) card_alloc(a, n)
#define free(p)             card_free(p)
#include "../settings/safe_file.c"
#undef free

/* ---- The tests ---- */

#define GAME "GAME.sav"

/* The next start: only what is on the card is left. */
static void restart(void)
{
	memcpy(lib, card, sizeof lib);
	memset(state, 0, sizeof state);
	for (int i = 0; i < FILES; i++)
		state[i].length = state[i].sent = state[i].cached = lib[i].size;
	memset(opened, 0, sizeof opened);
	memset(held, 0, sizeof held);
	for (unsigned i = 0; i < sizeof blocks / sizeof *blocks; i++) {
		free(blocks[i]);
		blocks[i] = NULL;
	}
	trouble_free();
}

static uint8_t content[4][MOST];
static size_t size_of[4]; /* of the old version, the new one and the one after it; [0] is none */

/* Puts a file on the card as it is. */
static void place(const char *name, const void *data, size_t size, time_t time)
{
	int i = find(name);
	if (i < 0)
		i = find("");
	strcpy(lib[i].name, name);
	memcpy(lib[i].data, data, size);
	lib[i].size = state[i].length = state[i].sent = state[i].cached = size;
	lib[i].time = time;
	card[i] = lib[i];
}

static void place_new(const uint8_t *data, size_t size, time_t time, uint32_t wrong)
{
	uint8_t whole[MOST];
	trailer_t end = { MAGIC, checksum(data, size) ^ wrong };
	memcpy(whole, data, size);
	memcpy(whole + size, &end, sizeof end);
	place(GAME ".new", whole, size + sizeof end, time);
}

/* An evening before the trouble: the old version, if there is one, and
 * another file. */
static void begin(void)
{
	restart();
	memset(lib, 0, sizeof lib);
	memset(card, 0, sizeof card);
	restart();
	now = 1800000000;
	renames = no_memory = false;
	place("OTHER.sav", content[3], 700, now);
	if (size_of[1])
		place(GAME, content[1], size_of[1], now);
	now += 1000;
}

/* Which version is it? 0: none or an empty one, -1: something else */
static int version(const char *name)
{
	int i = find(name);
	if (i < 0 || !lib[i].size)
		return 0;
	for (int v = 1; v < 4; v++)
		if (size_of[v] && lib[i].size == size_of[v] && !memcmp(lib[i].data, content[v], size_of[v]))
			return v;
	return -1;
}

static bool old_or(int v)
{
	int is = version(GAME);
	return is == v || is == (size_of[1] ? 1 : 0);
}

/* Only the file and its neighbour, and that one as it was. */
static bool tidy(void)
{
	unsigned n = 0;
	for (int i = 0; i < FILES; i++)
		n += *lib[i].name != '\0';
	int other = find("OTHER.sav");
	return n <= 2 && other >= 0 && lib[other].size == 700 && !memcmp(lib[other].data, content[3], 700);
}

static bool all_closed(void)
{
	for (unsigned i = 0; i < sizeof opened / sizeof *opened; i++)
		if (opened[i].file)
			return false;
	return true;
}

static bool replace(int v)
{
	return StorageReplace(GAME, content[v], size_of[v]);
}

static bool install(int v)
{
	return StorageInstall(GAME, content[v], size_of[v]);
}

static bool recover(int unused)
{
	(void)unused;
	return StorageRecover(GAME);
}

typedef bool action_t(int);
static action_t *const save[2] = { replace, install };

/* false: the power went */
static bool powered(action_t *what, int v, bool *result)
{
	if (setjmp(power_cut))
		return false;
	bool r = what(v);
	if (result)
		*result = r;
	return true;
}

/* The program is there, or away for the moment between the two renames. */
static bool startable(unsigned *away)
{
	if (old_or(2))
		return true;
	++*away;
	return version(GAME) == 0 && (version(GAME ".bak") == 1 || version(GAME ".next") == 2);
}

/* After whatever happened: the next start finds the old version or the new
 * one, and can save. */
static void next_evening(void)
{
	restart();
	errno = 0;
	bool there = StorageRecover(GAME);
	CHECK(old_or(2) && tidy());
	CHECK(there == (version(GAME) != 0) && (there || errno == ENOENT));
	restart(); /* and that wasn't only the library's opinion */
	CHECK(old_or(2) && tidy());
	CHECK(replace(3));
	restart();
	CHECK(version(GAME) == 3 && tidy());
}

/* Trouble while saving or installing. Then the card works again: once the
 * next try follows at once, once the power goes before. */
enum { REFUSED, UNREAD, GARBLED };

static void trouble(bool installs, int kind, unsigned length)
{
	static const char *const names[] = { "writes refused", "reads refused", "writes garbled" };
	for (unsigned at = 0, more = 1; more && failures < 20; at++) {
		for (int again = 0; again < 2; again++) {
			snprintf(doing, sizeof doing, "%s %zu over %zu, %u %s from %u%s%s", installs ? "install" : "save", size_of[2],
			         size_of[1], length, names[kind], at, no_memory ? ", no memory" : "", again ? "" : ", then off");
			bool poor = no_memory;
			begin();
			no_memory = poor;
			renames = installs;
			if (kind == REFUSED) {
				refuse_from = at;
				refuse_until = length ? at + length : ~0u;
			} else if (kind == UNREAD) {
				unread_from = at;
				unread_until = length ? at + length : ~0u;
			} else
				garble_at = at;
			bool ok = save[installs](2);
			more = (kind == UNREAD ? reads : writes) > at;
			CHECK(!leaks());
			CHECK(!ok || version(GAME) == 2);
			CHECK(more || ok);
			if (again) {
				trouble_free();
				CHECK(save[installs](3) && version(GAME) == 3);
				StorageForget();
				CHECK(all_closed());
				restart();
				CHECK(version(GAME) == 3 && (installs || tidy()));
			} else if (installs) {
				unsigned away = 0;
				restart();
				CHECK(startable(&away));
				/* Two refused writes are no reason for that yet. */
				CHECK(!away || (!ok && kind == REFUSED && (!length || length > 2)));
				CHECK(install(3) && version(GAME) == 3);
			} else {
				no_memory = false;
				next_evening();
			}
			no_memory = poor;
		}
	}
}

/* Files can't be closed, and the card is pulled. */
static void forget(void)
{
	strcpy(doing, "forgetting");
	unsigned open_ones = 0;
	for (unsigned at = 0; at < 12; at++) {
		begin();
		refuse_from = at;
		refuse_until = ~0u;
		replace(2);
		open_ones += !all_closed();
		StorageForget();
		CHECK(all_closed());
	}
	CHECK(open_ones);
}

static void power(bool installs)
{
	bool more = true;
	unsigned away = 0;
	for (unsigned at = 0; more && failures < 20; at++) {
		snprintf(doing, sizeof doing, "%s %zu over %zu, power cut at write %u", installs ? "install" : "save", size_of[2],
		         size_of[1], at);
		begin();
		renames = installs;
		cut_at = at;
		more = !powered(save[installs], 2, NULL);
		if (installs) {
			restart();
			CHECK(startable(&away));
			CHECK(install(3) && version(GAME) == 3);
		} else
			next_evening();
	}
	CHECK(away <= 4); /* in the renames only */
}

/* Something goes wrong unnoticed or not, and then the power goes, too. */
static void two_faults(int kind)
{
	for (unsigned at = 0, further = 1; further && failures < 20; at++)
		for (unsigned cut = 0, more = 1; more && failures < 20; cut++) {
			snprintf(doing, sizeof doing, "save %zu over %zu, %s %u %s, power cut at write %u", size_of[2], size_of[1],
			         kind == UNREAD ? "read" : "write", at, kind == UNREAD ? "refused" : "garbled", cut);
			begin();
			if (kind == UNREAD) {
				unread_from = at;
				unread_until = at + 1;
			} else
				garble_at = at;
			cut_at = cut;
			more = !powered(replace, 2, NULL);
			further = more || (kind == UNREAD ? reads : writes) > at;
			next_evening();
		}
}

/* After a power cut, the next start is disturbed as well, while it looks for
 * the file or while it saves. */
static file_t after[FILES];

static void look_again(bool saves)
{
	restart();
	bool there = StorageRecover(GAME);
	CHECK(old_or(2) || (saves && version(GAME) == 3));
	CHECK(there == (version(GAME) != 0) && tidy());
	CHECK(replace(3) && version(GAME) == 3);
}

static void disturbed(unsigned first, bool saves)
{
	for (int kind = 0; kind < 6; kind++) {
		bool again = true;
		for (unsigned at = 0; again && failures < 20; at++) {
			snprintf(doing, sizeof doing, "save %zu over %zu, power cut at write %u, then %s with trouble %d at %u",
			         size_of[2], size_of[1], first, saves ? "saving" : "looking", kind, at);
			memcpy(card, after, sizeof card);
			restart();
			switch (kind) {
				case 0: cut_at = at; break;
				case 1: refuse_from = at; refuse_until = at + 1; break;
				case 2: refuse_from = at; refuse_until = ~0u; break;
				case 3: unread_from = at; unread_until = at + 1; break;
				case 4: unread_from = at; unread_until = ~0u; break;
				case 5: no_memory = true; break;
			}
			bool ok = false, on = powered(saves ? replace : recover, 3, &ok);
			again = kind == 0 ? !on : kind < 3 ? writes > at : kind < 5 && reads > at;
			/* It must not say that there is no file if there is one. */
			CHECK(saves || !on || ok || !size_of[1] || errno != ENOENT);
			CHECK(!on || !ok || (saves ? version(GAME) == 3 : old_or(2)));
			CHECK(!on || !leaks());
			no_memory = false;
			look_again(saves);
		}
	}
	/* .new can't be read, but the game saves, and the power goes again: what
	 * there was mustn't get lost. */
	memcpy(card, after, sizeof card);
	restart();
	bool something = StorageRecover(GAME);
	for (unsigned at = 0, further = something; further && failures < 20; at++)
		for (unsigned cut = 0, more = 1; more && failures < 20; cut++) {
			snprintf(doing, sizeof doing, "save %zu over %zu, power cut at write %u, read %u refused, power cut at write %u",
			         size_of[2], size_of[1], first, at, cut);
			memcpy(card, after, sizeof card);
			restart();
			unread_from = at;
			unread_until = at + 1;
			cut_at = cut;
			more = !powered(replace, 3, NULL);
			further = more || reads > at;
			look_again(true);
		}
}

static void twice(void)
{
	bool more = true;
	for (unsigned first = 0; more && failures < 20; first++) {
		begin();
		cut_at = first;
		more = !powered(replace, 2, NULL);
		memcpy(after, card, sizeof after);
		disturbed(first, false);
		disturbed(first, true);
	}
}

static void full(bool installs)
{
	for (size_t left = 0; left <= 2 * MOST && failures < 20; left += 171) {
		snprintf(doing, sizeof doing, "%s %zu over %zu, %zu left", installs ? "install" : "save", size_of[2], size_of[1],
		         left);
		begin();
		size_t had = used();
		renames = installs;
		capacity = had + left;
		bool ok = save[installs](2);
		CHECK(version(GAME) == (ok ? 2 : size_of[1] ? 1 : 0));
		CHECK(ok || left < 2 * size_of[2] + 2 * SECTOR);
		CHECK(ok || used() == had); /* nothing half written takes more of it */
		restart();
		CHECK(installs || StorageRecover(GAME) == (version(GAME) != 0));
		CHECK(version(GAME) == (ok ? 2 : size_of[1] ? 1 : 0));
		CHECK(installs || tidy());
	}
}

/* What StorageRecover finds. None: version 0. Whatever read fails, the result
 * is the same as soon as they work. */
static void finds(int v)
{
	static file_t before[FILES];
	bool there = false;
	memcpy(before, card, sizeof before);
	for (unsigned at = 0, more = 1; more && failures < 20; at++) {
		memcpy(card, before, sizeof card);
		restart();
		unread_from = at;
		unread_until = at + 1;
		errno = 0;
		there = StorageRecover(GAME);
		more = reads > at;
		CHECK(there ? version(GAME) == v : v ? errno != ENOENT : errno);
		trouble_free();
		errno = 0;
		there = StorageRecover(GAME);
		CHECK(there == (v != 0) && version(GAME) == v && (there || errno == ENOENT));
	}
	CHECK(tidy());
	restart();
	CHECK(version(GAME) == v && tidy());
}

static void gone(const char *name)
{
	int i = find(name);
	lib[i].name[0] = card[i].name[0] = '\0';
}

static void found(void)
{
	const time_t t = 1800000000;
	size_of[1] = 0;
	strcpy(doing, "no file");
	begin();
	finds(0);
	strcpy(doing, "an empty file");
	begin();
	place(GAME, "", 0, t);
	finds(0);
	strcpy(doing, "an empty file and a broken .new");
	begin();
	place(GAME, "", 0, t);
	place_new(content[2], size_of[2], t, 1);
	finds(0);

	/* Cut off: missing, empty, begun, or something of the same moment. */
	size_of[1] = 500;
	for (unsigned i = 0; i < 6; i++) {
		static const char *const names[] = { "missing", "empty", "begun", "of the same moment", "a wrong end", "too long" };
		snprintf(doing, sizeof doing, "cut off: %s", names[i]);
		begin();
		place_new(content[2], size_of[2], t, 0);
		if (i < 3)
			place(GAME, content[2], i == 2 ? 100 : 0, i == 2 ? t + 1 : t - 5000);
		else if (i == 3)
			place(GAME, content[1], size_of[1], t + 120);
		else if (i == 4) {
			uint8_t wrong[MOST];
			memcpy(wrong, content[2], size_of[2]);
			wrong[size_of[2] - 1] ^= 1;
			place(GAME, wrong, size_of[2], t);
		} else
			place(GAME, content[2], size_of[2] + 1, t);
		if (!i)
			gone(GAME);
		finds(2);
	}
	strcpy(doing, "finished, only .new is still there");
	begin();
	place_new(content[2], size_of[2], t, 0);
	place(GAME, content[2], size_of[2], t + 3);
	CHECK(StorageRecover(GAME) && version(GAME) == 2 && tidy());
	CHECK(lib[find(GAME)].time == t + 3); /* nobody touched it */
	strcpy(doing, "begun, on a drive without times");
	begin();
	place_new(content[2], size_of[2], 0, 0);
	place(GAME, content[2], 100, 0);
	finds(2);
	strcpy(doing, "the old version, and the new one is whole");
	begin();
	place_new(content[2], size_of[2], t + 1, 0);
	finds(1);
	strcpy(doing, "one that was put there since");
	begin();
	place_new(content[2], size_of[2], t, 0);
	place(GAME, content[3], size_of[3], t + 121);
	finds(3);
	for (int i = 0; i < 4; i++) {
		snprintf(doing, sizeof doing, "a .new that isn't one (%d)", i);
		begin();
		if (!i)
			place_new(content[2], size_of[2], t, 1);
		else
			place(GAME ".new", content[2], i == 1 ? size_of[2] : i == 2 ? 5 : 0, t);
		finds(1);
	}

	strcpy(doing, "version 0.2.0 between its renames");
	begin();
	gone(GAME);
	place(GAME ".bak", content[1], size_of[1], t);
	place(GAME ".tmp", content[2], size_of[2], t);
	finds(2);
	/* Only one of the two: the file was deleted on purpose. */
	for (int i = 0; i < 2; i++) {
		snprintf(doing, sizeof doing, "only a %s of version 0.2.0", i ? ".tmp" : ".bak");
		begin();
		gone(GAME);
		place(i ? GAME ".tmp" : GAME ".bak", content[1], size_of[1], t);
		finds(0);
		CHECK(version(i ? GAME ".tmp" : GAME ".bak") == 1);
	}
	strcpy(doing, "both of version 0.2.0, and the file");
	begin();
	place(GAME ".bak", content[3], size_of[3], t);
	place(GAME ".tmp", content[2], size_of[2], t);
	CHECK(StorageRecover(GAME) && version(GAME) == 1);

	strcpy(doing, "a name that is too long");
	char name[1200];
	memset(name, 'n', sizeof name);
	name[sizeof name - 1] = '\0';
	CHECK(!StorageRecover(name) && errno != ENOENT);
	CHECK(!StorageReplace(name, "x", 1));
	CHECK(!StorageInstall(name, "x", 1));
}

/* The program is installed over and over: the version before stays. */
static void backups(void)
{
	strcpy(doing, "installing");
	begin();
	renames = true;
	CHECK(install(2) && version(GAME) == 2 && version(GAME ".bak") == 1);
	CHECK(install(3) && version(GAME) == 3 && version(GAME ".bak") == 2);
	CHECK(install(2) && version(GAME) == 2 && version(GAME ".bak") == 3);
	restart();
	CHECK(version(GAME) == 2 && version(GAME ".bak") == 3 && find(GAME ".next") < 0);
}

int main(void)
{
	for (int v = 1; v < 4; v++)
		for (size_t i = 0; i < MOST; i++)
			content[v][i] = i * (2 * v + 5) + (i >> 8) * v + v;

	static const size_t sizes[][2] = { { 0, 1200 }, { 1200, 1200 }, { 1024, 1024 }, { 600, 3000 }, { 3000, 600 }, { 1, 1 } };
	for (unsigned i = 0; i < sizeof sizes / sizeof *sizes; i++) {
		size_of[1] = sizes[i][0];
		size_of[2] = sizes[i][1];
		size_of[3] = 800;
		for (int poor = 0; poor < 2; poor++)
			for (int installs = 0; installs < 2; installs++) {
				static const unsigned lengths[] = { 1, 2, 3, 5, 0 }; /* 0: from then on */
				no_memory = poor;
				for (unsigned n = 0; n < sizeof lengths / sizeof *lengths; n++)
					trouble(installs, REFUSED, lengths[n]);
				trouble(installs, GARBLED, 1);
				if (!poor) /* it needs some to look at .new */
					trouble(installs, UNREAD, 1);
			}
		for (int installs = 0; installs < 2; installs++) {
			power(installs);
			full(installs);
		}
		two_faults(UNREAD);
		two_faults(GARBLED);
		twice();
		forget();
	}
	size_of[2] = 1200;
	found();
	size_of[1] = 500;
	backups();
	restart();

	printf("safe files: %u checks, %u failures\n", checks, failures);
	return failures != 0;
}
