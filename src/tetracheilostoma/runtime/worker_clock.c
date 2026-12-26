// Copyright (c) Ry
// SPDX-License-Identifier: GPL-3.0-or-later

#define _POSIX_C_SOURCE 200809L
#include "worker_clock.h"
#include <pthread.h>
#include <stdint.h>
#include <time.h>

/* Allow three frontend ticks for scheduling jitter before treating a
 * missing resume as a pause. Normal frame waits count toward guest time. */
enum { PAUSE_THRESHOLD_NS = 50000000 };
static pthread_mutex_t lock = PTHREAD_MUTEX_INITIALIZER;
static pthread_cond_t resumed = PTHREAD_COND_INITIALIZER;
static uint64_t deadline, paused_ns;

int __real_clock_gettime(clockid_t clock, struct timespec *time);

static uint64_t host_ns(void)
{
    struct timespec now;
    if (__real_clock_gettime(CLOCK_MONOTONIC, &now) != 0) return 0;
    return (uint64_t)now.tv_sec * 1000000000 + now.tv_nsec;
}

void tetracheilostoma_worker_clock_wait(void)
{
    pthread_mutex_lock(&lock);
    deadline = host_ns() + PAUSE_THRESHOLD_NS;
    pthread_mutex_unlock(&lock);
}

void tetracheilostoma_worker_clock_resume(void)
{
    pthread_mutex_lock(&lock);
    uint64_t now = host_ns();
    if (now > deadline) paused_ns += now - deadline;
    deadline = 0;
    pthread_cond_broadcast(&resumed);
    pthread_mutex_unlock(&lock);
}

int __wrap_clock_gettime(clockid_t clock, struct timespec *time)
{
    if (clock != CLOCK_MONOTONIC) return __real_clock_gettime(clock, time);
    pthread_mutex_lock(&lock);
    uint64_t now = host_ns();
    while (deadline && now >= deadline) {
        pthread_cond_wait(&resumed, &lock);
        now = host_ns();
    }
    now -= paused_ns;
    pthread_mutex_unlock(&lock);
    time->tv_sec = now / 1000000000;
    time->tv_nsec = now % 1000000000;
    return 0;
}
