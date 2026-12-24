/*
 * libgcfrontend: whole cache lines, for code that overwrites framebuffer
 * memory. dcbz makes a 32-byte line without reading the old one from memory
 * first; the memory must be cached and the line overwritten completely. The
 * FPU moves 8 bytes at a time.
 *
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this
 * file, You can obtain one at https://mozilla.org/MPL/2.0/.
 *
 * Copyright (c) 2026 Open GameBoy Player contributors.
 */

#ifndef GCF_CACHE_BLOCK_H
#define GCF_CACHE_BLOCK_H

#if defined(__PPC__) || defined(CACHE_BLOCK_TEST)
#define CACHE_WORDS 8
typedef struct { double d[4]; } __attribute__((may_alias)) block_t;

static inline void new_block(block_t *b)
{
#ifdef __PPC__
	__asm__ volatile ("dcbz 0,%1" : "=m" (*b) : "r" (b));
#else
	/* The same in a test on a PC: clears the whole line b is in. */
	__builtin_memset((char *)b - (__UINTPTR_TYPE__)b % sizeof *b, 0, sizeof *b);
#endif
}
#endif

#endif /* GCF_CACHE_BLOCK_H */
