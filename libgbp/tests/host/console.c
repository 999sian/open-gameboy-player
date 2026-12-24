/*
 * libgbp tests: a thread, a semaphore and a clock in place of libogc2's (see
 * console.h). The driver has one of each.
 *
 * The test and the service thread hand each other the turn, so only one ever
 * runs. The thread gives it back when it waits for the semaphore, saying when
 * it wants to wake, and the test moves the clock on to that moment.
 *
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this
 * file, You can obtain one at https://mozilla.org/MPL/2.0/.
 *
 * Copyright (c) 2026 Open GameBoy Player contributors.
 */

#include <pthread.h>
#include <gccore.h>
#include "console.h"

static pthread_t thread;
static pthread_mutex_t lock = PTHREAD_MUTEX_INITIALIZER;
static pthread_cond_t changed = PTHREAD_COND_INITIALIZER;
static bool threads_turn, running;

static void *(*thread_entry)(void *);
static void *thread_arg;

static uint64_t now = 40500000, wake; /* ticks; 0 can mean "never" in the driver */
static uint32_t posted, posted_max;

uint32_t console_isr_off;

uint64_t gettime(void)
{
	return now;
}

uint64_t console_us(void)
{
	return ticks_to_microsecs(now);
}

static void wait_for_turn(bool mine)
{
	pthread_mutex_lock(&lock);
	while (threads_turn != mine)
		pthread_cond_wait(&changed, &lock);
	pthread_mutex_unlock(&lock);
}

static void hand_over(void)
{
	pthread_mutex_lock(&lock);
	threads_turn = !threads_turn;
	pthread_cond_signal(&changed);
	pthread_mutex_unlock(&lock);
}

static void run_thread_until_it_waits(void)
{
	hand_over();
	wait_for_turn(false);
}

static void *thread_main(void *unused)
{
	wait_for_turn(true);
	thread_entry(thread_arg);
	running = false;
	hand_over();
	return unused;
}

int LWP_CreateThread(lwp_t *t, void *(*entry)(void *), void *arg, void *stack, uint32_t size, uint8_t prio)
{
	(void)stack; (void)size; (void)prio;
	thread_entry = entry;
	thread_arg = arg;
	running = true;
	wake = now;
	*t = 1;
	return pthread_create(&thread, NULL, thread_main, NULL) ? -1 : 0;
}

int LWP_JoinThread(lwp_t t, void **value)
{
	(void)t;
	while (running)
		run_thread_until_it_waits();
	return pthread_join(thread, value);
}

int LWP_SemInit(sem_t *sem, uint32_t start, uint32_t max)
{
	*sem = 1;
	posted = start;
	posted_max = max;
	return 0;
}

int LWP_SemDestroy(sem_t sem)
{
	(void)sem;
	return 0;
}

int LWP_SemPost(sem_t sem)
{
	(void)sem;
	if (posted < posted_max)
		posted++;
	return 0;
}

int LWP_SemTimedWait(sem_t sem, const struct timespec *limit)
{
	(void)sem;
	if (!posted) {
		wake = now + secs_to_ticks(limit->tv_sec) + nanosecs_to_ticks(limit->tv_nsec);
		hand_over();
		wait_for_turn(true);
	}
	if (!posted)
		return -1; /* timed out */
	posted--;
	return 0;
}

void console_run_us(uint64_t us)
{
	uint64_t end = now + microsecs_to_ticks(us);
	while (running && (posted || wake <= end)) {
		if (!posted && wake > now)
			now = wake;
		run_thread_until_it_waits();
	}
	now = end;
}
