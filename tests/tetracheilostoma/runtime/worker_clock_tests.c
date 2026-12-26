// Copyright (c) Ry
// SPDX-License-Identifier: GPL-3.0-or-later

#define _POSIX_C_SOURCE 200809L
#include "worker_clock.h"
#include <pthread.h>
#include <semaphore.h>
#include <stdatomic.h>
#include <stdint.h>
#include <stdio.h>
#include <time.h>

#define CHECK(condition) do { \
    if (!(condition)) { \
        fprintf(stderr, "%s:%d: %s\n", __FILE__, __LINE__, #condition); \
        return 1; \
    } \
} while (0)

static _Atomic int64_t host_ms = 990;
static sem_t parked;

int __real_clock_gettime(clockid_t clock, struct timespec *time)
{
    if (clock != CLOCK_MONOTONIC) return -1;
    int64_t ms = host_ms;
    time->tv_sec = ms / 1000;
    time->tv_nsec = ms % 1000 * 1000000;
    return 0;
}

/* Signal under the clock mutex so resume cannot race ahead of the wait. */
int __real_pthread_cond_wait(pthread_cond_t *condition, pthread_mutex_t *mutex);
int __wrap_pthread_cond_wait(pthread_cond_t *condition, pthread_mutex_t *mutex)
{
    sem_post(&parked);
    return __real_pthread_cond_wait(condition, mutex);
}

int __wrap_clock_gettime(clockid_t clock, struct timespec *time);
static int64_t guest_ms(void)
{
    struct timespec now;
    if (__wrap_clock_gettime(CLOCK_MONOTONIC, &now) != 0) return -1;
    return (int64_t)now.tv_sec * 1000 + now.tv_nsec / 1000000;
}

static void *read_clock(void *result)
{
    *(int64_t *)result = guest_ms();
    return NULL;
}

int main(void)
{
    pthread_t reader;
    int64_t resumed_ms;
    CHECK(sem_init(&parked, 0, 0) == 0);
    CHECK(guest_ms() == 990);
    tetracheilostoma_worker_clock_wait();
    host_ms += 17;
    CHECK(guest_ms() == 1007);
    host_ms += 16;
    tetracheilostoma_worker_clock_resume();
    CHECK(guest_ms() == 1023);

    tetracheilostoma_worker_clock_wait();
    host_ms += 49;
    CHECK(guest_ms() == 1072);
    host_ms++;
    CHECK(pthread_create(&reader, NULL, read_clock, &resumed_ms) == 0);
    CHECK(sem_wait(&parked) == 0);
    host_ms += 2000;
    tetracheilostoma_worker_clock_resume();
    CHECK(pthread_join(reader, NULL) == 0);
    CHECK(resumed_ms == 1073);

    tetracheilostoma_worker_clock_wait();
    host_ms += 33;
    tetracheilostoma_worker_clock_resume();
    CHECK(guest_ms() == 1106);
    CHECK(sem_destroy(&parked) == 0);
    return 0;
}
