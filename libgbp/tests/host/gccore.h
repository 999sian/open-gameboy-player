/*
 * libgbp tests: the parts of libogc2 that gbp.c and gbp_sim.c use, for a PC.
 *
 * With GBP_SIMULATE the driver never touches the bus, so most of these do
 * nothing. The thread, the semaphore and the clock are console.c's.
 *
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this
 * file, You can obtain one at https://mozilla.org/MPL/2.0/.
 *
 * Copyright (c) 2026 Open GameBoy Player contributors.
 */

#ifndef HOST_GCCORE_H
#define HOST_GCCORE_H

#include <stdbool.h>
#include <stdint.h>
#include <time.h>

#define ATTRIBUTE_ALIGN(n) __attribute__((aligned(n)))

/* The clock runs at 40.5 MHz, as on a GameCube. */
uint64_t gettime(void);
#define ticks_to_microsecs(t)   ((uint64_t)(t) * 2 / 81)
#define ticks_to_millisecs(t)   ((uint64_t)(t) / 40500)
#define nanosecs_to_ticks(ns)   ((uint64_t)(ns) * 81 / 2000)
#define microsecs_to_ticks(us)  ((uint64_t)(us) * 81 / 2)
#define millisecs_to_ticks(ms)  ((uint64_t)(ms) * 40500)
#define secs_to_ticks(s)        ((uint64_t)(s) * 40500000)
#define diff_ticks(from, to)    ((uint64_t)(to) - (uint64_t)(from))

typedef uint32_t lwp_t, sem_t;
#define LWP_THREAD_NULL         0xFFFFFFFFu
#define LWP_SEM_NULL            0xFFFFFFFFu
#define LWP_PRIO_TIME_CRITICAL  128
int LWP_CreateThread(lwp_t *thread, void *(*entry)(void *), void *arg, void *stack, uint32_t size, uint8_t prio);
int LWP_JoinThread(lwp_t thread, void **value);
int LWP_SemInit(sem_t *sem, uint32_t start, uint32_t max);
int LWP_SemDestroy(sem_t sem);
int LWP_SemPost(sem_t sem);
int LWP_SemTimedWait(sem_t sem, const struct timespec *limit);

/* Only one of the two threads runs at a time (console.c), so there is nothing
 * to keep out. The tests just check that interrupts are off where they should
 * be (guard.c). */
extern uint32_t console_isr_off;
#define _CPU_ISR_Disable(level)  ((void)((level) = console_isr_off, console_isr_off = 1))
#define _CPU_ISR_Restore(level)  ((void)(console_isr_off = (level)))

typedef struct frame_context frame_context;
static inline void DCFlushRange(void *p, uint32_t n)      { (void)p; (void)n; }
static inline void DCInvalidateRange(void *p, uint32_t n) { (void)p; (void)n; }

#define ARQ_MRAMTOARAM 0
#define ARQ_ARAMTOMRAM 1
typedef struct { uint32_t unused; } ARQRequest;
typedef void (*ARQCallback)(ARQRequest *);
static inline bool AR_CheckInit(void)                     { return true; }
static inline uint32_t AR_Init(uint32_t *stack, uint32_t n) { (void)stack; return n; }
static inline uint32_t AR_GetInternalSize(void)           { return 16u << 20; }
static inline bool ARQ_CheckInit(void)                    { return true; }
static inline void ARQ_Init(void)                         {}
static inline void ARQ_SetChunkSize(uint32_t n)           { (void)n; }

#endif /* HOST_GCCORE_H */
