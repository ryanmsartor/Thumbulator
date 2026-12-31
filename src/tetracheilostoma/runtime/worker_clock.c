// Copyright (c) Ry
// SPDX-License-Identifier: GPL-3.0-or-later

#define _POSIX_C_SOURCE 200809L
#define _DEFAULT_SOURCE
#include "worker_clock.h"
#include <stdbool.h>
#include <errno.h>
#include <pthread.h>
#include <stdatomic.h>
#include <stdint.h>
#include <time.h>
#include <unistd.h>

/* Allow three frontend ticks for scheduling jitter before treating a
 * missing resume as a pause. Normal frame waits count toward guest time. */
enum { PAUSE_THRESHOLD_NS = 50000000 };
static pthread_mutex_t lock = PTHREAD_MUTEX_INITIALIZER;
static pthread_cond_t resumed = PTHREAD_COND_INITIALIZER;
static uint64_t deadline, host_anchor, guest_time;
static _Atomic uint32_t control_generation;
static uint32_t clock_rate = TETRACHEILOSTOMA_CLOCK_ONE, fractional_ns;
static bool initialized;

int __real_clock_gettime(clockid_t clock, struct timespec *time);
int __real_nanosleep(const struct timespec *requested, struct timespec *remaining);
int __real_usleep(useconds_t usec);

static uint64_t host_ns(void)
{
    struct timespec now;
    if (__real_clock_gettime(CLOCK_MONOTONIC, &now) != 0) return 0;
    return (uint64_t)now.tv_sec * 1000000000 + now.tv_nsec;
}

/* Advance from the previous host timestamp without losing fractional ns. */
static void advance_clock(uint64_t now)
{
    uint64_t delta, scaled;
    if (!initialized) {
        initialized = true;
        host_anchor = guest_time = now;
        return;
    }
    if (now <= host_anchor) return;
    delta = now - host_anchor;
    guest_time += (delta / TETRACHEILOSTOMA_CLOCK_ONE) * clock_rate;
    scaled = (delta % TETRACHEILOSTOMA_CLOCK_ONE) * clock_rate + fractional_ns;
    guest_time += scaled / TETRACHEILOSTOMA_CLOCK_ONE;
    fractional_ns = (uint32_t)(scaled % TETRACHEILOSTOMA_CLOCK_ONE);
    host_anchor = now;
}

static uint64_t guest_duration_to_host_ns(uint64_t guest_ns, uint32_t rate)
{
    uint64_t whole, remainder, fraction;
    if (rate == 0) rate = TETRACHEILOSTOMA_CLOCK_ONE;
    whole = guest_ns / rate;
    remainder = guest_ns % rate;
    if (whole > UINT64_MAX / TETRACHEILOSTOMA_CLOCK_ONE) return UINT64_MAX;
    fraction = (remainder * TETRACHEILOSTOMA_CLOCK_ONE + rate - 1) / rate;
    whole *= TETRACHEILOSTOMA_CLOCK_ONE;
    return whole > UINT64_MAX - fraction ? UINT64_MAX : whole + fraction;
}

uint32_t tetracheilostoma_worker_clock_generation(void)
{
    return atomic_load_explicit(&control_generation, memory_order_acquire);
}

/* Wait for new frontend control, or for a guest timer deadline. The caller
 * passes the most recent generation observed with its button state so a
 * control update between the button read and this wait cannot be lost. */
uint32_t tetracheilostoma_worker_clock_idle(uint32_t generation, uint64_t timeout_ns)
{
    struct timespec absolute;
    uint32_t current;
    int error = 0;
    pthread_mutex_lock(&lock);
    current = atomic_load_explicit(&control_generation, memory_order_relaxed);
    if (current == generation && timeout_ns != 0) {
        if (timeout_ns == UINT64_MAX) {
            while (atomic_load_explicit(&control_generation, memory_order_relaxed) == generation)
                pthread_cond_wait(&resumed, &lock);
        } else if (clock_gettime(CLOCK_REALTIME, &absolute) == 0) {
            uint64_t host_ns = guest_duration_to_host_ns(timeout_ns, clock_rate);
            uint64_t seconds = host_ns / UINT64_C(1000000000);
            uint64_t nanoseconds = (uint64_t)absolute.tv_nsec + host_ns % UINT64_C(1000000000);
            absolute.tv_sec += (time_t)(seconds + nanoseconds / UINT64_C(1000000000));
            absolute.tv_nsec = (long)(nanoseconds % UINT64_C(1000000000));
            while (atomic_load_explicit(&control_generation, memory_order_relaxed) == generation &&
                   error != ETIMEDOUT && error == 0)
                error = pthread_cond_timedwait(&resumed, &lock, &absolute);
        }
    }
    current = atomic_load_explicit(&control_generation, memory_order_relaxed);
    pthread_mutex_unlock(&lock);
    return current;
}

void tetracheilostoma_worker_clock_wait(void)
{
    pthread_mutex_lock(&lock);
    uint64_t now = host_ns();
    if (deadline && now > deadline) {
        advance_clock(deadline);
        host_anchor = now;
    } else {
        advance_clock(now);
    }
    deadline = now + ((uint64_t)PAUSE_THRESHOLD_NS * TETRACHEILOSTOMA_CLOCK_ONE) / clock_rate;
    pthread_mutex_unlock(&lock);
}

void tetracheilostoma_worker_clock_resume_at_rate(uint32_t rate)
{
    pthread_mutex_lock(&lock);
    uint64_t now = host_ns();
    if (deadline && now > deadline) {
        advance_clock(deadline);
        host_anchor = now;
    } else {
        advance_clock(now);
    }
    deadline = 0;
    if (rate >= TETRACHEILOSTOMA_CLOCK_MIN)
        clock_rate = rate;
    pthread_cond_broadcast(&resumed);
    pthread_mutex_unlock(&lock);
}

void tetracheilostoma_worker_clock_resume(void)
{
    tetracheilostoma_worker_clock_resume_at_rate(0);
}

void tetracheilostoma_worker_clock_heartbeat(uint32_t rate)
{
    uint64_t now;
    if (rate < TETRACHEILOSTOMA_CLOCK_MIN) return;
    pthread_mutex_lock(&lock);
    now = host_ns();
    if (deadline && now > deadline) {
        advance_clock(deadline);
        host_anchor = now;
    } else {
        advance_clock(now);
    }
    clock_rate = rate;
    deadline = now + ((uint64_t)PAUSE_THRESHOLD_NS * TETRACHEILOSTOMA_CLOCK_ONE) / rate;
    atomic_fetch_add_explicit(&control_generation, 1, memory_order_release);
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
    advance_clock(now);
    now = guest_time;
    pthread_mutex_unlock(&lock);
    time->tv_sec = now / 1000000000;
    time->tv_nsec = now % 1000000000;
    return 0;
}

void tetracheilostoma_worker_clock_checkpoint(void)
{
    struct timespec ignored;
    (void)__wrap_clock_gettime(CLOCK_MONOTONIC, &ignored);
}

static struct timespec scale_duration(const struct timespec *duration, uint32_t numerator, uint32_t denominator)
{
    uint64_t seconds = (uint64_t)duration->tv_sec;
    uint64_t remainder = (seconds % denominator) * numerator;
    uint64_t whole = (seconds / denominator) * numerator + remainder / denominator;
    uint64_t ns = ((remainder % denominator) * UINT64_C(1000000000) +
                   (uint64_t)duration->tv_nsec * numerator + denominator - 1) / denominator;
    struct timespec result = { (time_t)(whole + ns / UINT64_C(1000000000)),
                               (long)(ns % UINT64_C(1000000000)) };
    return result;
}

int __wrap_nanosleep(const struct timespec *requested, struct timespec *remaining)
{
    struct timespec host, host_remaining;
    uint32_t rate;
    int result, saved_errno;
    if (requested == NULL || requested->tv_sec < 0 || requested->tv_nsec < 0 || requested->tv_nsec >= 1000000000L)
        return __real_nanosleep(requested, remaining);
    if (requested->tv_sec > 0 || requested->tv_nsec > 10000000L) {
        struct timespec now, chunk;
        uint64_t start, duration, elapsed;
        if ((uint64_t)requested->tv_sec > (UINT64_MAX - 1000000000u) / 1000000000u)
            return __real_nanosleep(requested, remaining);
        duration = (uint64_t)requested->tv_sec * UINT64_C(1000000000) + (uint64_t)requested->tv_nsec;
        (void)__wrap_clock_gettime(CLOCK_MONOTONIC, &now);
        start = (uint64_t)now.tv_sec * UINT64_C(1000000000) + (uint64_t)now.tv_nsec;
        for (;;) {
            (void)__wrap_clock_gettime(CLOCK_MONOTONIC, &now);
            elapsed = (uint64_t)now.tv_sec * UINT64_C(1000000000) + (uint64_t)now.tv_nsec - start;
            if (elapsed >= duration) return 0;
            chunk.tv_sec = 0;
            chunk.tv_nsec = (long)(duration - elapsed > UINT64_C(10000000) ?
                                   UINT64_C(10000000) : duration - elapsed);
            pthread_mutex_lock(&lock);
            rate = clock_rate;
            pthread_mutex_unlock(&lock);
            host = scale_duration(&chunk, TETRACHEILOSTOMA_CLOCK_ONE, rate);
            if (__real_nanosleep(&host, NULL) != 0) {
                saved_errno = errno;
                if (saved_errno == EINTR && remaining != NULL) {
                    (void)__wrap_clock_gettime(CLOCK_MONOTONIC, &now);
                    elapsed = (uint64_t)now.tv_sec * UINT64_C(1000000000) + (uint64_t)now.tv_nsec - start;
                    duration = elapsed < duration ? duration - elapsed : 0;
                    remaining->tv_sec = (time_t)(duration / UINT64_C(1000000000));
                    remaining->tv_nsec = (long)(duration % UINT64_C(1000000000));
                }
                errno = saved_errno;
                return -1;
            }
        }
    }
    pthread_mutex_lock(&lock);
    rate = clock_rate;
    pthread_mutex_unlock(&lock);
    if (rate == TETRACHEILOSTOMA_CLOCK_ONE) return __real_nanosleep(requested, remaining);
    host = scale_duration(requested, TETRACHEILOSTOMA_CLOCK_ONE, rate);
    result = __real_nanosleep(&host, remaining == NULL ? NULL : &host_remaining);
    saved_errno = errno;
    if (result != 0 && saved_errno == EINTR && remaining != NULL) {
        *remaining = scale_duration(&host_remaining, rate, TETRACHEILOSTOMA_CLOCK_ONE);
    }
    errno = saved_errno;
    return result;
}

int __wrap_usleep(useconds_t usec)
{
    uint32_t rate;
    if (usec > 10000) {
        const struct timespec requested = { usec / 1000000u, (long)(usec % 1000000u) * 1000L };
        return __wrap_nanosleep(&requested, NULL);
    }
    pthread_mutex_lock(&lock);
    rate = clock_rate;
    pthread_mutex_unlock(&lock);
    return __real_usleep((useconds_t)(((uint64_t)usec * TETRACHEILOSTOMA_CLOCK_ONE + rate - 1) / rate));
}
