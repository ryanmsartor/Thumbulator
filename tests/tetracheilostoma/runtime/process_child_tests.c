// Copyright (c) Ry
// SPDX-License-Identifier: GPL-3.0-or-later

#define _POSIX_C_SOURCE 200809L
#include "process_child.h"
#include <errno.h>
#include <signal.h>
#include <stdio.h>
#include <string.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>

#define CHECK(condition) do { \
    if (!(condition)) { \
        fprintf(stderr, "%s:%d: %s\n", __FILE__, __LINE__, #condition); \
        return 1; \
    } \
} while (0)

static unsigned long long elapsed_ms(struct timespec start, struct timespec end)
{
    long long seconds = (long long)end.tv_sec - (long long)start.tv_sec;
    long nanoseconds = end.tv_nsec - start.tv_nsec;
    return (unsigned long long)(seconds * 1000 + nanoseconds / 1000000);
}

int main(int argc, char **argv)
{
    tetracheilostoma_process_child child;
    char *args[] = { NULL, NULL };
    const struct timespec delay = { 0, 1000000 };
    unsigned i;
    bool done = false;
    char ready = 0;
    struct timespec start, end;
    CHECK(argc == 2);
    args[0] = argv[1];
    CHECK(tetracheilostoma_process_child_spawn(&child, "/no/such/thumbulator-helper", args) == ENOENT);
    CHECK(tetracheilostoma_process_child_spawn(&child, argv[1], args) == 0);
    for (i = 0; i < 3000 && ready != 'R'; ++i) {
        ssize_t n = read(child.socket_fd, &ready, 1);
        CHECK(n == 1 || (n < 0 && (errno == EAGAIN || errno == EINTR)));
        if (n < 0) nanosleep(&delay, NULL);
    }
    CHECK(ready == 'R');
    CHECK(tetracheilostoma_process_child_close(&child) == EINVAL);
    CHECK(clock_gettime(CLOCK_MONOTONIC, &start) == 0);
    CHECK(tetracheilostoma_process_child_wait_timeout(&child, 10) == ETIMEDOUT);
    CHECK(clock_gettime(CLOCK_MONOTONIC, &end) == 0);
    fprintf(stderr, "child wait timeout: elapsed=%llums result=ETIMEDOUT\n", elapsed_ms(start, end));
    CHECK(tetracheilostoma_process_child_terminate(&child) == 0);
    CHECK(clock_gettime(CLOCK_MONOTONIC, &start) == 0);
    CHECK(tetracheilostoma_process_child_wait_timeout(&child, 3000) == 0);
    CHECK(clock_gettime(CLOCK_MONOTONIC, &end) == 0);
    fprintf(stderr, "SIGKILL-to-reap: elapsed=%llums result=reaped\n", elapsed_ms(start, end));
    CHECK(child.reaped && WIFSIGNALED(child.wait_status) && WTERMSIG(child.wait_status) == SIGKILL);
    CHECK(tetracheilostoma_process_child_close(&child) == 0);
    CHECK(tetracheilostoma_process_child_spawn(&child, argv[1], args) == 0);
    CHECK(tetracheilostoma_process_child_terminate(&child) == 0);
    CHECK(tetracheilostoma_process_child_wait(&child) == 0);
    CHECK(tetracheilostoma_process_child_poll(&child, &done) == 0 && done);
    CHECK(WIFSIGNALED(child.wait_status) && WTERMSIG(child.wait_status) == SIGKILL);
    CHECK(tetracheilostoma_process_child_close(&child) == 0);
    {
        struct sigaction previous, ignored;
        memset(&ignored, 0, sizeof(ignored));
        ignored.sa_handler = SIG_IGN;
        sigemptyset(&ignored.sa_mask);
        CHECK(sigaction(SIGCHLD, NULL, &previous) == 0);
        CHECK(sigaction(SIGCHLD, &ignored, NULL) == 0);
        CHECK(tetracheilostoma_process_child_spawn(&child, argv[1], args) == 0);
        ready = 0;
        for (i = 0; i < 3000 && ready != 'R'; ++i) {
            ssize_t n = read(child.socket_fd, &ready, 1);
            CHECK(n == 1 || (n < 0 && (errno == EAGAIN || errno == EINTR)));
            if (n < 0) nanosleep(&delay, NULL);
        }
        CHECK(ready == 'R');
        CHECK(tetracheilostoma_process_child_terminate(&child) == 0);
        CHECK(tetracheilostoma_process_child_wait_timeout(&child, 3000) == ECHILD);
        fprintf(stderr, "SIGCHLD auto-reap: status=unavailable result=ECHILD\n");
        CHECK(child.reaped && child.reaped_elsewhere);
        CHECK(tetracheilostoma_process_child_close(&child) == 0);
        CHECK(sigaction(SIGCHLD, &previous, NULL) == 0);
    }
    CHECK(tetracheilostoma_process_child_spawn(&child, argv[1], args) == 0);
    CHECK(tetracheilostoma_process_child_terminate(&child) == 0);
    {
        int status;
        CHECK(waitpid(child.pid, &status, 0) == child.pid);
        done = false;
        CHECK(tetracheilostoma_process_child_poll(&child, &done) == ECHILD && done);
        CHECK(tetracheilostoma_process_child_wait(&child) == ECHILD);
        CHECK(tetracheilostoma_process_child_close(&child) == 0);
    }
    return 0;
}
