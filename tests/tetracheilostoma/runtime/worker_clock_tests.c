// Copyright (c) Ry
// SPDX-License-Identifier: GPL-3.0-or-later

#define _POSIX_C_SOURCE 200809L
#include "worker_clock.h"
#include "guest_registers.h"
#include <pthread.h>
#include <semaphore.h>
#include <stdatomic.h>
#include <stdint.h>
#include <stdio.h>
#include <time.h>
#include <unistd.h>

#define CHECK(condition) do { \
    if (!(condition)) { \
        fprintf(stderr, "%s:%d: %s\n", __FILE__, __LINE__, #condition); \
        return 1; \
    } \
} while (0)

static _Atomic int64_t host_ms = 990;
static sem_t parked;
static struct timespec last_sleep;
static unsigned last_usleep;

int __real_nanosleep(const struct timespec *requested, struct timespec *remaining)
{
    (void)remaining;
    last_sleep = *requested;
    return 0;
}

int __real_usleep(unsigned usec)
{
    last_usleep = usec;
    return 0;
}

int __wrap_nanosleep(const struct timespec *requested, struct timespec *remaining);
int __wrap_usleep(unsigned usec);

int clock_gettime(clockid_t clock, struct timespec *time)
{
    if (clock == CLOCK_REALTIME) return timespec_get(time, TIME_UTC) == TIME_UTC ? 0 : -1;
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

typedef struct {
    uint64_t generation;
    uint64_t timeout_ns;
    uint64_t result;
} idle_wait_state;

static void *wait_for_idle_wake(void *opaque)
{
    idle_wait_state *state = opaque;
    state->result = tetracheilostoma_worker_clock_idle(state->generation, state->timeout_ns);
    return NULL;
}

int main(void)
{
    pthread_t reader;
    int64_t resumed_ms;
    CHECK(sem_init(&parked, 0, 0) == 0);
    CHECK(guest_ms() == 990);
    uint32_t timer;
    CHECK(tetracheilostoma_guest_read32(TETRACHEILOSTOMA_TIMERAWL, &timer) && timer == 990000);
    CHECK(!tetracheilostoma_guest_read32(TETRACHEILOSTOMA_TIMERAWL + 4, &timer));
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
    CHECK(tetracheilostoma_guest_read32(TETRACHEILOSTOMA_TIMERAWL, &timer) && timer == 1073000);

    tetracheilostoma_worker_clock_wait();
    host_ms += 33;
    tetracheilostoma_worker_clock_resume();
    CHECK(guest_ms() == 1106);
    tetracheilostoma_worker_clock_resume_at_rate(4 * TETRACHEILOSTOMA_CLOCK_ONE);
    const struct timespec request = { 0, 8000000 };
    CHECK(__wrap_nanosleep(&request, NULL) == 0 && last_sleep.tv_sec == 0 && last_sleep.tv_nsec == 2000000);
    CHECK(__wrap_usleep(500) == 0 && last_usleep == 125);
    host_ms += 10;
    CHECK(guest_ms() == 1146);
    CHECK(tetracheilostoma_guest_read32(TETRACHEILOSTOMA_TIMERAWL, &timer) && timer == 1146000);
    tetracheilostoma_worker_clock_wait();
    host_ms += 100;
    tetracheilostoma_worker_clock_resume_at_rate(TETRACHEILOSTOMA_CLOCK_ONE);
    CHECK(guest_ms() == 1196);
    host_ms += 10;
    CHECK(guest_ms() == 1206);
    tetracheilostoma_worker_clock_resume(); /* A duplicate resume cannot jump the clock. */
    CHECK(guest_ms() == 1206);
    tetracheilostoma_worker_clock_resume_at_rate(TETRACHEILOSTOMA_CLOCK_ONE + TETRACHEILOSTOMA_CLOCK_ONE / 2);
    host_ms += 2;
    CHECK(guest_ms() == 1209);
    tetracheilostoma_worker_clock_heartbeat(4 * TETRACHEILOSTOMA_CLOCK_ONE);
    host_ms += 13;
    CHECK(pthread_create(&reader, NULL, read_clock, &resumed_ms) == 0);
    CHECK(sem_wait(&parked) == 0);
    host_ms += 1000;
    tetracheilostoma_worker_clock_heartbeat(TETRACHEILOSTOMA_CLOCK_ONE);
    CHECK(pthread_join(reader, NULL) == 0);
    CHECK(resumed_ms == 1259);
    host_ms += 10;
    CHECK(guest_ms() == 1269);
    tetracheilostoma_worker_clock_resume_at_rate(8 * TETRACHEILOSTOMA_CLOCK_ONE);
    CHECK(__wrap_nanosleep(&request, NULL) == 0 && last_sleep.tv_nsec == 1000000);
    host_ms += 10;
    CHECK(guest_ms() == 1349);
    host_ms += 1000000;
    CHECK(tetracheilostoma_guest_read32(TETRACHEILOSTOMA_TIMERAWL, &timer) &&
          timer == (uint32_t)((uint64_t)guest_ms() * 1000));
    uint64_t generation = tetracheilostoma_worker_clock_generation();
    idle_wait_state idle = { .generation = generation, .timeout_ns = UINT64_MAX };
    CHECK(pthread_create(&reader, NULL, wait_for_idle_wake, &idle) == 0);
    CHECK(sem_wait(&parked) == 0);
    tetracheilostoma_worker_clock_heartbeat(TETRACHEILOSTOMA_CLOCK_ONE);
    CHECK(pthread_join(reader, NULL) == 0 && idle.result == generation + 1);
    CHECK(tetracheilostoma_worker_clock_idle(generation, UINT64_MAX) == idle.result);
    CHECK(tetracheilostoma_worker_clock_idle(idle.result, 1000000) == idle.result);
    CHECK(sem_destroy(&parked) == 0);
    return 0;
}
